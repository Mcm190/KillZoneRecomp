# SPDX-License-Identifier: GPL-2.0-or-later
"""The Best texture pack on a PC with little system RAM (launcher/kzsf_packram.py): the note next to the pack
choice, the confirm before Best builds, the game.log line and the bug report's line. The RAM is injected, so
8, 16, 24 and 32 GB are tried on any machine; nothing here builds a pack or starts the game."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import os
import sys
import tempfile
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_packram  # noqa: E402
import kzsf_report  # noqa: E402
import kzsf_web  # noqa: E402

# What Windows reports as installed RAM (ullTotalPhys) on 8, 16, 24 and 32 GB PCs: a little under the label.
GB8, GB16, GB24, GB32 = 7987, 16179, 24371, 32665


class Threshold(unittest.TestCase):
    def test_one_named_constant(self):
        self.assertEqual(kzsf_packram.BEST_MIN_RAM_GB, 24)

    def test_best_gets_the_note_under_24_gb_only(self):
        for ram, gb in ((GB8, 8), (GB16, 16), (GB24, 0), (GB32, 0), (None, 0), (0, 0)):
            self.assertEqual(kzsf_packram.low_ram('best', ram), gb, ram)

    def test_quick_and_balanced_never(self):
        for preset in ('quick', 'balanced', '', None):
            for ram in (GB8, GB16, GB24, GB32):
                self.assertEqual(kzsf_packram.low_ram(preset, ram), 0, (preset, ram))
                self.assertEqual(kzsf_packram.note('en', preset, ram), '')

    def test_what_windows_really_reports(self):
        # Windows reports 0.3-0.5 GB less than installed; integrated graphics can take more. Decided on the MiB.
        for reported_gb, warned_gb in ((15.7, 16), (23.4, 0), (23.6, 0), (31.8, 0), (22.1, 0), (21.9, 22),
                                       (19.8, 20), (11.8, 12), (7.8, 8), (0.4, 1)):
            self.assertEqual(kzsf_packram.low_ram('best', int(reported_gb * 1024)), warned_gb, reported_gb)
        self.assertIn('This PC has 16 GB.', kzsf_packram.note('en', 'best', int(15.7 * 1024)))
        self.assertEqual(kzsf_packram.note('en', 'best', int(23.4 * 1024)), '')

    def test_follows_the_constant(self):
        with mock.patch.object(kzsf_packram, 'BEST_MIN_RAM_GB', 34):
            self.assertEqual(kzsf_packram.low_ram('best', GB32), 32)
        with mock.patch.object(kzsf_packram, 'REPORTED_SLACK_GB', 0):
            self.assertEqual(kzsf_packram.low_ram('best', int(23.6 * 1024)), 24)


class Texts(unittest.TestCase):
    def test_english_note_says_the_ram_and_recommends_balanced(self):
        text = kzsf_packram.note('en', 'best', GB16)
        self.assertTrue(text.startswith('Warning: Best needs about 21 GB of memory at 4K (measured peak 20-21 GB).'), text)
        self.assertIn('This PC has 16 GB.', text)
        self.assertIn('out-of-memory', text)
        self.assertIn('Balanced is recommended.', text)
        self.assertIn('(Best has not been tested with 16 GB of RAM or less.)', text)

    def test_spanish_note_uses_the_launcher_names(self):
        text = kzsf_packram.note('es', 'best', GB8)
        self.assertTrue(text.startswith('Aviso: Máximo necesita'), text)
        self.assertIn('Este PC tiene 8 GB.', text)
        self.assertIn('Máximo', text)        # the launcher's Spanish name of Best (texpack_best)
        self.assertIn('Equilibrado', text)   # and of Balanced
        self.assertEqual(kzsf_packram.tr('es', 'confirm'), 'Usar Máximo de todos modos')

    def test_unknown_language_falls_back_to_english(self):
        self.assertEqual(kzsf_packram.tr('de', 'confirm'), 'Use Best anyway')

    def test_help_line_names_the_threshold(self):
        for lang in ('en', 'es'):
            self.assertIn('24 GB', kzsf_packram.tr(lang, 'help', min=kzsf_packram.BEST_MIN_RAM_GB))


class RamSource(unittest.TestCase):
    def test_linux_reads_memtotal(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'meminfo'
            path.write_text('MemTotal:       16337456 kB\nMemFree:  1000 kB\nMemAvailable: 2000 kB\n', encoding='utf-8')
            nosys = str(Path(tmp) / 'no-sysfs')
            self.assertEqual(kzsf_packram.total_ram_mb('linux', str(path), nosys), 16337456 >> 10)
            path.write_text('MemFree: 1 kB\n', encoding='utf-8')
            self.assertIsNone(kzsf_packram.total_ram_mb('linux', str(path), nosys))
            self.assertIsNone(kzsf_packram.total_ram_mb('linux', str(Path(tmp) / 'missing'), nosys))

    @staticmethod
    def sysfs(root, block_mb, states):
        root.mkdir(parents=True, exist_ok=True)
        (root / 'block_size_bytes').write_text(f'{block_mb << 20:x}\n', encoding='ascii')
        for i, state in enumerate(states):
            (root / f'memory{i}').mkdir()
            (root / f'memory{i}' / 'state').write_text(state + '\n', encoding='ascii')
        return root

    def test_linux_counts_the_online_memory_blocks_first(self):
        with tempfile.TemporaryDirectory() as tmp:
            meminfo = Path(tmp) / 'meminfo'
            meminfo.write_text(f'MemTotal: {int(23.4 * 1024 * 1024)} kB\n', encoding='utf-8')   # 24 GB PC, MemTotal 23.4
            pc = self.sysfs(Path(tmp) / 'pc', 128, ['online'] * 192)                            # 192 x 128 MiB = 24 GB
            ram = kzsf_packram.total_ram_mb('linux', str(meminfo), str(pc))
            self.assertEqual(ram, 24576)
            self.assertEqual(kzsf_packram.low_ram('best', ram), 0)
            deck = self.sysfs(Path(tmp) / 'deck', 128, ['online'] * 120 + ['offline'] * 8)      # Deck: 15360 MiB
            ram = kzsf_packram.total_ram_mb('linux', str(meminfo), str(deck))
            self.assertEqual(ram, 15360)
            self.assertEqual(kzsf_packram.low_ram('best', ram), 15)
            self.assertIn('This PC has 15 GB.', kzsf_packram.note('en', 'best', ram))
            desktop = self.sysfs(Path(tmp) / 'desk', 128, ['online'] * 256)                     # BuserMachine
            self.assertEqual(kzsf_packram.total_ram_mb('linux', str(meminfo), str(desktop)), 32768)

    def test_linux_falls_back_to_memtotal(self):
        with tempfile.TemporaryDirectory() as tmp:
            meminfo = Path(tmp) / 'meminfo'
            meminfo.write_text('MemTotal: 16337456 kB\n', encoding='utf-8')
            for broken in ('missing', 'bad', 'none_online'):
                root = Path(tmp) / broken
                if broken == 'bad':
                    root.mkdir()
                    (root / 'block_size_bytes').write_text('zz\n', encoding='ascii')
                elif broken == 'none_online':
                    self.sysfs(root, 128, ['offline'] * 4)
                self.assertEqual(kzsf_packram.total_ram_mb('linux', str(meminfo), str(root)), 16337456 >> 10, broken)

    def test_windows_asks_global_memory_status(self):
        fake = SimpleNamespace(physical_memory_mb=lambda: GB16)
        with mock.patch.dict(sys.modules, {'guest_memory': fake}):
            self.assertEqual(kzsf_packram.total_ram_mb('win32'), GB16)
        broken = SimpleNamespace(physical_memory_mb=mock.Mock(side_effect=OSError('no')))
        with mock.patch.dict(sys.modules, {'guest_memory': broken}):
            self.assertIsNone(kzsf_packram.total_ram_mb('win32'))

    def test_other_systems_say_nothing(self):
        self.assertIsNone(kzsf_packram.total_ram_mb('darwin'))


class ConfirmAndLogLine(unittest.TestCase):
    def test_confirm_is_kept_for_the_ram_it_was_given(self):
        self.assertTrue(kzsf_packram.confirmed({kzsf_packram.SETTING: 16}, GB16))
        self.assertFalse(kzsf_packram.confirmed({kzsf_packram.SETTING: 16}, GB8))   # RAM changed: ask again
        for bad in ({}, {kzsf_packram.SETTING: 0}, {kzsf_packram.SETTING: 'x'}, {kzsf_packram.SETTING: None}, None):
            self.assertFalse(kzsf_packram.confirmed(bad, GB16), bad)

    def test_log_line(self):
        ok = {kzsf_packram.SETTING: 16}
        self.assertEqual(kzsf_packram.log_line('best', GB16, ok),
                         'Texture pack Best chosen with 16 GB RAM (the launcher warned; the player confirmed)')
        self.assertEqual(kzsf_packram.log_line('best', GB16, {}),
                         'Texture pack Best chosen with 16 GB RAM (no confirm recorded in the launcher)')
        for preset, ram in (('best', GB24), ('best', GB32), ('balanced', GB8), ('', GB8), ('best', None)):
            self.assertEqual(kzsf_packram.log_line(preset, ram, ok), '', (preset, ram))


class Launcher(unittest.TestCase):
    def setUp(self):
        patcher = mock.patch.dict('os.environ')
        patcher.start()
        self.addCleanup(patcher.stop)
        os.environ.pop('KZSF_PACK_RAM_LINE', None)

    def line(self, preset, ram, settings):
        with mock.patch.object(core.kzsf_health, 'active_texture_pack', return_value=('pack', preset)):
            return core.texture_pack_ram_line(settings, ram)

    def test_line_for_best_only(self):
        self.assertIn('16 GB RAM', self.line('best', GB16, {kzsf_packram.SETTING: 16}))
        self.assertEqual(self.line('balanced', GB16, {}), '')
        self.assertEqual(self.line('best', GB32, {}), '')
        with mock.patch.object(core.kzsf_health, 'active_texture_pack', side_effect=OSError('bad ini')):
            self.assertEqual(core.texture_pack_ram_line({}, GB16), '')

    def env(self, preset, ram):
        values = {**core.LAUNCHER_DEFAULTS, 'game_dir': 'x', kzsf_packram.SETTING: 16}
        with mock.patch.object(core.kzsf_health, 'active_texture_pack', return_value=('pack', preset)), \
                mock.patch.object(kzsf_packram, 'total_ram_mb', return_value=ram):
            return core.game_env(values, dict(core.GRAPHICS_DEFAULTS), False)

    def test_game_env_carries_the_line_and_keeps_the_settings_line_one_line(self):
        env = self.env('best', GB16)
        self.assertEqual(env['KZSF_PACK_RAM_LINE'],
                         'Texture pack Best chosen with 16 GB RAM (the launcher warned; the player confirmed)')
        self.assertNotIn('\n', env['KZSF_SETTINGS_LINE'])
        self.assertNotIn('KZSF_PACK_RAM_LINE', self.env('best', GB32))
        self.assertNotIn('KZSF_PACK_RAM_LINE', self.env('balanced', GB8))

    def test_run_py_prints_it_after_the_settings_line(self):
        src = (ROOT / 'run.py').read_text(encoding='utf-8')
        settings = src.index("print(env['KZSF_SETTINGS_LINE']")
        pack = src.index("print(env['KZSF_PACK_RAM_LINE']")
        self.assertLess(settings, pack)


class Report(unittest.TestCase):
    def fake_core(self, line):
        return SimpleNamespace(OWL_VERSION='1.4.0', VERSION='x', load_launcher=lambda: {},
                               texture_pack_ram_line=lambda settings: line)

    def test_system_text_has_the_line_when_there_is_one(self):
        with mock.patch.object(kzsf_report, 'gpu_list', return_value=['GPU']), \
                mock.patch.object(kzsf_report, 'windows_version', return_value='11'), \
                mock.patch.object(kzsf_report, 'cpu_name', return_value='CPU'):
            text = kzsf_report.system_text(self.fake_core('Texture pack Best chosen with 16 GB RAM (x)'))
            self.assertTrue(text.endswith('GPU: GPU\nTexture pack Best chosen with 16 GB RAM (x)\n'), text)
            self.assertNotIn('Texture pack', kzsf_report.system_text(self.fake_core('')))
            broken = SimpleNamespace(OWL_VERSION='1.4.0', VERSION='x', load_launcher=mock.Mock(side_effect=OSError))
            self.assertIn('GPU: GPU', kzsf_report.system_text(broken))


class BuildApi(unittest.TestCase):
    """kzsf_web.Api.texpack_build: Best with little RAM asks first; the answer is saved; the rest is unchanged."""

    def api(self, ram):
        saved = []
        started = []
        texpack = SimpleNamespace(PRESETS=('quick', 'balanced', 'best'), Stopped=type('Stopped', (Exception,), {}))

        def build(core_, game_dir, preset, progress, stop):
            started.append(preset)
            raise texpack.Stopped()
        texpack.build = build
        c = SimpleNamespace(kzsf_texpack=texpack, kzsf_packram=kzsf_packram, LANG='en',
                            save_launcher=lambda s: saved.append(dict(s)), tr=lambda key, **k: key)
        api = SimpleNamespace(_core=c, _texpack_stop=None, _process=None, _settings={'game_dir': 'g'},
                              _emit=lambda *a: None)
        api._texpack_view = None
        patcher = mock.patch.object(kzsf_packram, 'total_ram_mb', return_value=ram)
        patcher.start()
        self.addCleanup(patcher.stop)
        return api, saved, started

    def build(self, api, preset, confirmed=False):
        result = kzsf_web.Api.texpack_build(api, preset, confirmed)
        if api._texpack_stop is not None:   # wait for the (fake) build thread
            for _ in range(200):
                if api._texpack_stop is None:
                    break
                time.sleep(0.01)
        return result

    def test_best_with_16_gb_asks_first_and_builds_nothing(self):
        api, saved, started = self.api(GB16)
        r = self.build(api, 'best')
        self.assertEqual(r['confirm']['yes'], 'Use Best anyway')
        self.assertIn('This PC has 16 GB.', r['confirm']['text'])
        self.assertEqual((saved, started), ([], []))

    def test_confirmed_best_saves_the_answer_and_builds(self):
        api, saved, started = self.api(GB16)
        self.assertIsNone(self.build(api, 'best', True))
        self.assertEqual(saved[-1][kzsf_packram.SETTING], 16)
        self.assertEqual(started, ['best'])

    def test_balanced_and_enough_ram_are_unchanged(self):
        for preset, ram in (('balanced', GB8), ('quick', GB16), ('best', GB32), ('best', None)):
            api, saved, started = self.api(ram)
            self.assertIsNone(self.build(api, preset), (preset, ram))
            self.assertEqual((saved, started), ([], [preset]), (preset, ram))


class Page(unittest.TestCase):
    def test_web_page_shows_the_note_for_best_and_asks_with_the_two_buttons(self):
        src = (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8')
        self.assertIn("item.type === 'texpack' && item.ram_note", src)
        self.assertIn('api().texpack_build(ui.texpackPreset, true)', src)
        self.assertIn('r.confirm.yes', src)
        self.assertIn('r.confirm.cancel', src)

    def test_one_bold_red_warning_style_in_both_looks(self):
        app = (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8')
        self.assertIn("h('div.warning-text.row-span', { role: 'alert' }, item.ram_note)", app)
        self.assertIn("h('div.ask-line.warning-text', { role: 'alert' }, r.confirm.text)", app)
        for sheet in ('style.css', 'style2.css'):
            css = (ROOT / 'launcher' / 'web' / sheet).read_text(encoding='utf-8')
            self.assertIn('.warning-text, .ask-line.warning-text { color: var(--error); font-weight: 700; }', css)

    def test_warning_red_contrast_is_at_least_4_5_to_1(self):
        def lum(hex_):
            c = [int(hex_[i:i + 2], 16) / 255 for i in (1, 3, 5)]
            c = [x / 12.92 if x <= 0.04045 else ((x + 0.055) / 1.055) ** 2.4 for x in c]
            return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]

        def ratio(a, b):
            hi, lo = sorted((lum(a), lum(b)), reverse=True)
            return (hi + 0.05) / (lo + 0.05)
        for red, background in (('#e46060', '#121a20'), ('#e46060', '#110e0c'),   # classic look, both themes
                                ('#f07676', '#0e1419'), ('#f07676', '#110d0b'), ('#f07676', '#18222b')):   # new look
            self.assertGreaterEqual(ratio(red, background), 4.5, (red, background))
        for sheet, red in (('style.css', '#e46060'), ('style2.css', '#f07676')):
            css = (ROOT / 'launcher' / 'web' / sheet).read_text(encoding='utf-8')
            self.assertIn(f'--error: {red};', css)


    def test_texture_pack_row_columns_win_over_the_wide_row_rule(self):
        # .row.wide comes later in both sheets with the same weight: the texture pack rule must be heavier, or the
        # classic look gives the controls all the width and the label column shrinks to nothing (seen 2026-12-29).
        for sheet in ('style.css', 'style2.css'):
            css = (ROOT / 'launcher' / 'web' / sheet).read_text(encoding='utf-8')
            self.assertIn('.row.wide { grid-template-columns: minmax(0, 1fr) auto; }', css)
            self.assertIn('.row.texpack-row, .row.wide.texpack-row { grid-template-columns: minmax(0, 1fr) '
                          'minmax(0, 460px); }', css)
        classic = (ROOT / 'launcher' / 'web' / 'style.css').read_text(encoding='utf-8')
        self.assertIn('.texpack-row .control { flex-wrap: wrap; }', classic)
        self.assertIn('.texpack-row .control .status-chip { order: 3; flex: 1 1 100%; text-align: right; }', classic)


if __name__ == '__main__':
    unittest.main()
