"""What OWL takes for a Steam Deck: a Valve board named Jupiter (the Deck LCD) or Galileo (the Deck OLED). Being
Valve's is not enough: Valve makes other machines, and a strong PC of theirs must not start at the Deck profile's
720p and 30 FPS. KZSF_DECK_PROFILE=0 says "not a Deck", KZSF_DECK_PROFILE=1 says "a Deck", whatever the board.

Three places ask, and they must agree: steam_deck() in launcher/kzsf_platform.py (the Auto preset, Check my setup,
Tune my PC) and is_steam_deck in the two start scripts (the profile at the first start). The boards are faked as
folders of dmi files. What is known about the real ones: on a Deck LCD, board_vendor and sys_vendor "Valve" and
product_name and board_name "Jupiter" were read on 2026-12-28; "Galileo" is from the Linux kernel's own list
(drm_panel_orientation_quirks.c), not seen here. The names of Valve's other machines are not known here: the ones
below are made up."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path; the no-window guard for the bash started here)
import re
import shlex
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_platform  # noqa: E402
import kzsf_tune as kt  # noqa: E402
from test_bench import Base  # noqa: E402
from test_linux_package_version import bash  # noqa: E402

SCRIPTS = ('packaging/deck/kzsf.sh', 'packaging/linux/kzsf-folder/kzsf.sh')
# name: (board_vendor, product_name, board_name, a Deck?); None = the file is not there
BOARDS = {
    'deck_lcd': ('Valve', 'Jupiter', 'Jupiter', True),              # as read on a Deck LCD on 2026-12-28
    'deck_lcd_without_board_name': ('Valve', 'Jupiter', None, True),
    'deck_oled': ('Valve', 'Galileo', 'Galileo', True),
    'deck_named_by_its_board_only': ('Valve', 'Default string', 'Galileo', True),
    'another_valve_machine': ('Valve', 'Fremont', 'Fremont', False),  # a made-up name
    'valve_board_without_a_name': ('Valve', None, None, False),
    'valve_board_with_a_similar_name': ('Valve', 'Jupiter 2', 'Galileo-B', False),  # the exact names only
    'handheld_pc': ('ASUSTeK COMPUTER INC.', 'ROG Ally RC71L_RC71L', 'RC71L', False),
    'desktop_pc': ('Micro-Star International Co., Ltd.', 'MS-7E12', 'MAG X870 TOMAHAWK WIFI (MS-7E12)', False),
    'another_maker_s_jupiter': ('Example Computers', 'Jupiter', 'Jupiter', False),  # made up: the name without Valve
    'nothing_readable': (None, None, None, False),
}
# KZSF_DECK_PROFILE: None = not set; anything but 0 and 1 leaves the board to decide.
OVERRIDES = (None, '0', '1', '', 'yes', '2', '01')
DECK_CHIP = ('AMD Custom GPU 0405 (RADV VANGOGH)', 1024)
STRONG_RADEON = ('AMD Radeon RX 9070 XT (RADV GFX1201)', 16304)


def expected(board, override):
    return {'0': False, '1': True}.get(override, BOARDS[board][3])


def make_boards(root):
    """The fake dmi folders; returns {name: folder}. Unix line ends, as the kernel writes them."""
    folders = {}
    for name, (vendor, product, board, _) in BOARDS.items():
        folder = Path(root) / name
        folder.mkdir()
        for file, text in (('board_vendor', vendor), ('product_name', product), ('board_name', board)):
            if text is not None:
                (folder / file).write_bytes(text.encode('utf-8') + b'\n')
        folders[name] = folder
    folders['no_such_folder'] = Path(root) / 'no_such_folder'
    return folders


def function_text(script):
    """is_steam_deck() { ... } as the script has it."""
    text = (ROOT / script).read_text(encoding='utf-8')
    found = re.findall(r'^is_steam_deck\(\) \{\n.*?^\}\n', text, re.M | re.S)
    assert len(found) == 1, (script, len(found))
    return found[0]


class LauncherTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folders = make_boards(self.tmp.name)
        patcher = mock.patch.object(kzsf_platform, 'native_linux', return_value=True)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_only_the_deck_s_own_boards_are_a_deck(self):
        for name, (_, _, _, deck) in BOARDS.items():
            self.assertIs(kzsf_platform.steam_deck(self.folders[name], {}), deck, name)
        self.assertIs(kzsf_platform.steam_deck(self.folders['no_such_folder'], {}), False)
        self.assertEqual(kzsf_platform.DECK_BOARDS, ('Jupiter', 'Galileo'))

    def test_the_variable_decides_by_hand(self):
        for name in BOARDS:
            for override in OVERRIDES:
                environ = {} if override is None else {'KZSF_DECK_PROFILE': override}
                self.assertIs(kzsf_platform.steam_deck(self.folders[name], environ), expected(name, override),
                              (name, override))
        self.assertEqual([kzsf_platform.deck_override({'KZSF_DECK_PROFILE': v}) for v in ('0', '1', '', 'yes', ' 1')],
                         ['0', '1', '', '', ''])
        self.assertEqual(kzsf_platform.deck_override({}), '')

    def test_the_real_folder_and_the_real_variable_are_the_defaults(self):
        with mock.patch.object(kzsf_platform, 'DMI_DIR', str(self.folders['deck_oled'])), \
                mock.patch.dict('os.environ'):
            kzsf_platform.os.environ.pop('KZSF_DECK_PROFILE', None)
            self.assertTrue(kzsf_platform.steam_deck())
            kzsf_platform.os.environ['KZSF_DECK_PROFILE'] = '0'
            self.assertFalse(kzsf_platform.steam_deck())
        self.assertEqual(kzsf_platform.DMI_DIR, '/sys/devices/virtual/dmi/id')

    def test_never_outside_the_linux_build(self):
        """The Windows build, also under Proton on a Deck, keeps the Windows choices; the variable does not change that."""
        with mock.patch.object(kzsf_platform, 'native_linux', return_value=False):
            self.assertFalse(kzsf_platform.steam_deck(self.folders['deck_lcd'], {}))
            self.assertFalse(kzsf_platform.steam_deck(self.folders['deck_lcd'], {'KZSF_DECK_PROFILE': '1'}))


class StartScriptTests(unittest.TestCase):
    def test_both_scripts_ask_the_same_way(self):
        texts = [function_text(script) for script in SCRIPTS]
        self.assertEqual(texts[0], texts[1])
        for name in kzsf_platform.DECK_BOARDS:
            self.assertIn(name, texts[0])
        for script in SCRIPTS:
            text = (ROOT / script).read_text(encoding='utf-8')
            outside = text.replace(function_text(script), '')
            # The profile is applied where is_steam_deck says so, and nowhere on the vendor's name alone.
            self.assertEqual(len(re.findall(r'^if .*\bis_steam_deck\b.*; then\n +.*apply-profile\.py', outside, re.M)), 1,
                             script)
            self.assertNotIn('board_vendor', outside, script)
            self.assertNotIn('KZSF_DECK_PROFILE:-1', text, script)
        self.assertIn('! -e $KZSF_USER_DIR/deck-profile.applied', (ROOT / SCRIPTS[1]).read_text(encoding='utf-8'))

    def test_the_scripts_answer_as_the_launcher_does(self):
        """Each script's own is_steam_deck, run by a real bash under the scripts' `set -euo pipefail`, on every fake
        board and every value of the variable."""
        shell = bash()
        if not shell:
            self.skipTest('no bash here')
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(kzsf_platform, 'native_linux', return_value=True):
            folders = make_boards(tmp)
            cases = [(name, override) for name in folders for override in OVERRIDES]
            lines = ['set -euo pipefail', '%s',
                     'answer() { if is_steam_deck "$1"; then echo deck; else echo pc; fi; }']
            for name, override in cases:
                lines.append('unset KZSF_DECK_PROFILE' if override is None
                             else f'export KZSF_DECK_PROFILE={shlex.quote(override)}')
                lines.append(f'answer {shlex.quote(folders[name].as_posix())}')
            lines += ['unset KZSF_DECK_PROFILE', f'is_steam_deck {shlex.quote(folders["desktop_pc"].as_posix())} || echo survived']
            launcher = ['deck' if kzsf_platform.steam_deck(folders[name], {} if override is None
                                                           else {'KZSF_DECK_PROFILE': override}) else 'pc'
                        for name, override in cases]
            wanted = ['deck' if (expected(name, override) if name in BOARDS else override == '1') else 'pc'
                      for name, override in cases]
            self.assertEqual(launcher, wanted)
            for script in SCRIPTS:
                driver = Path(tmp) / 'driver.sh'
                driver.write_bytes(('\n'.join(lines) % function_text(script) + '\n').encode('utf-8'))
                run = subprocess.run([shell, driver.as_posix()], capture_output=True, text=True, timeout=120)
                self.assertEqual((run.returncode, run.stderr), (0, ''), script)
                answers = run.stdout.split()
                self.assertEqual(answers[-1], 'survived', script)  # a "no" outside an `if` does not end the script
                self.assertEqual(dict(zip(cases, answers[:-1])), dict(zip(cases, wanted)), script)


class WholePathTests(Base):
    """From the board's files to what Auto, "Use the automatic preset" and Tune my PC give."""

    def setUp(self):
        super().setUp()
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folders = make_boards(self.tmp.name)
        for patcher in (mock.patch.object(kzsf_platform, 'native_linux', return_value=True),
                        mock.patch.dict('os.environ')):
            patcher.start()
            self.addCleanup(patcher.stop)
        kzsf_platform.os.environ.pop('KZSF_DECK_PROFILE', None)

    def on(self, board, override=None):
        if override is None:
            kzsf_platform.os.environ.pop('KZSF_DECK_PROFILE', None)
        else:
            kzsf_platform.os.environ['KZSF_DECK_PROFILE'] = override
        return mock.patch.object(kzsf_platform, 'DMI_DIR', str(self.folders[board]))

    def three_paths(self, card):
        """{'auto' | 'check my setup' | 'tune my pc': (launcher settings, graphics settings)} as each leaves them."""
        out = {}
        settings = {'res_method': 'upscale', 'upscale_quality': 'quality', 'frame_gen': 'fsr3'}
        values, _ = core.apply_preset('auto', settings, card)
        out['auto'] = (settings, values)
        settings = {'graphics_preset': 'ultra', 'upscale_quality': 'quality', 'frame_gen': 'fsr3'}
        graphics = {'render_resolution': 'native', 'fps_limit': '60', 'fsr1': '0'}
        with mock.patch.object(core, 'graphics_card', lambda: card):
            health.perform(core, 'apply_auto_preset', settings, graphics)
        out['check my setup'] = (settings, graphics)
        the_pc = kt.pc(core, card, hz=60, desktop=(1920, 1080))
        rec = kt.recommend(core, the_pc, {'frame_gen': 'fsr3'}, None, (), '0', kt.test_setup(core, the_pc, {}))
        out['tune my pc'] = (rec['settings'], rec['graphics'])
        return out

    def assert_profile(self, board, card, override=None):
        with self.on(board, override):
            self.assertTrue(core.on_steam_deck(), (board, override))
            for path, (settings, graphics) in self.three_paths(card).items():
                where = (board, override, path)
                for key, value in core.DECK_GRAPHICS.items():
                    self.assertEqual(graphics.get(key), value, (where, key))
                self.assertEqual((settings.get('upscale_quality'), settings.get('frame_gen')), ('native', 'off'), where)

    def assert_a_pc(self, board, card, override=None):
        with self.on(board, override):
            self.assertFalse(core.on_steam_deck(), (board, override))
            for path, (settings, graphics) in self.three_paths(card).items():
                where = (board, override, path)
                self.assertNotEqual(graphics.get('render_resolution'), '720p', where)
                self.assertNotEqual(graphics.get('fps_limit'), '30', where)
                self.assertNotEqual(graphics.get('fsr1'), '1', where)

    def test_a_deck_lcd_and_a_deck_oled_get_the_profile(self):
        for board in ('deck_lcd', 'deck_lcd_without_board_name', 'deck_oled', 'deck_named_by_its_board_only'):
            self.assert_profile(board, DECK_CHIP)

    def test_another_valve_machine_is_set_up_like_a_pc(self):
        self.assert_a_pc('another_valve_machine', STRONG_RADEON)
        self.assert_a_pc('valve_board_without_a_name', STRONG_RADEON)
        with self.on('another_valve_machine'):  # frame generation is left as the player had it
            settings = {'frame_gen': 'fsr3'}
            core.apply_preset('auto', settings, STRONG_RADEON)
            self.assertEqual(settings['frame_gen'], 'fsr3')

    def test_a_pc_that_is_not_valve_s_is_unchanged(self):
        for board in ('handheld_pc', 'desktop_pc', 'another_maker_s_jupiter', 'nothing_readable'):
            self.assert_a_pc(board, STRONG_RADEON)

    def test_the_variable_wins_over_the_board(self):
        self.assert_profile('another_valve_machine', STRONG_RADEON, '1')  # a Deck this build does not know yet
        self.assert_profile('desktop_pc', STRONG_RADEON, '1')
        self.assert_a_pc('deck_lcd', DECK_CHIP, '0')
        self.assert_a_pc('deck_oled', DECK_CHIP, '0')


class TextTests(unittest.TestCase):
    def test_the_deck_readme_names_the_boards_and_both_values(self):
        text = ' '.join((ROOT / 'packaging' / 'deck' / 'README-Deck.md').read_text(encoding='utf-8').split())
        for words in ('`Jupiter` (the Deck LCD)', '`Galileo` (the Deck OLED)', 'Any other Valve machine is set up like a PC',
                      '`KZSF_DECK_PROFILE=0`', '`KZSF_DECK_PROFILE=1`', 'was not tried on an OLED'):
            self.assertIn(words, text)


if __name__ == '__main__':
    unittest.main()
