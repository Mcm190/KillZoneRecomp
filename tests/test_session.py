# SPDX-License-Identifier: GPL-2.0-or-later
"""'Your last session' (launcher/kzsf_session.py, web/session.js): made-up game.log files in the game's own line
formats, one per verdict, plus no logs, an empty log, an old one, menus left out, and the page wiring. Also the
Advanced 'Graphics card for the game' section (kzsf_web._gpu_pick_section, B05)."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_session as ks  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402

WEB = ROOT / 'launcher' / 'web'


def pacing(fps, limit=120, worst=None, draws=300, loading=False, shown=None):
    mean = 1000 / fps
    worst = mean * 1.3 if worst is None else worst
    extra = f' ({shown:.2f} shown per game frame)' if shown else ''
    return (f'Pacing: pacer on, limit {limit} FPS; flips {int(fps * 5)}: mean {mean:.2f} ms, stdev 0.50, p99 '
            f'{mean * 1.2:.2f}, max {worst:.2f}; presents {int(fps * 5)}: mean {mean:.2f} ms, stdev 0.50, p99 '
            f'{mean * 1.2:.2f}, max {worst:.2f}{extra}; {draws} draws/frame, disk 3.0 MB/s'
            + (' (loading screen)' if loading else ''))


MEMORY_OK = ('Memory: RAM 32679 MiB (17372 free), commit limit 67495 MiB (28651 free), page file about 34816 MiB; '
             'the guest pool needs 4096 MiB')
MEMORY_LOW = ('Memory: RAM 16000 MiB (3000 free), commit limit 20000 MiB (4200 free), page file about 4000 MiB; '
              'the guest pool needs 4096 MiB')


def shaders(waits, ms, worst):
    return (f'Shaders: 12 draws skipped while compiling (live targets), {waits} waits for a compile ({ms} ms in all, '
            f'worst {worst} ms, 3 jobs run while waiting)')


class Verdicts(unittest.TestCase):
    core = SimpleNamespace(LANG='en')

    def verdict(self, *lines, errors=''):
        return ks.verdict(self.core, ks.parse('\n'.join(lines) + '\n', errors))

    def test_capped_is_smooth(self):
        tone, text, hint = self.verdict(MEMORY_OK, *[pacing(119.5)] * 10)
        self.assertEqual(tone, 'ok')
        self.assertIn('limit of 120 FPS', text)
        self.assertIn('raise the frame rate limit', hint)

    def test_below_the_limit_names_the_pc_and_what_to_try(self):
        tone, text, hint = self.verdict(MEMORY_OK, *[pacing(66, limit=144)] * 10)
        self.assertIn('about 66 FPS, below your limit of 144 FPS', text)
        self.assertIn('Recommended for your PC', hint)

    def test_shader_waits(self):
        tone, text, hint = self.verdict(MEMORY_OK, *[pacing(119)] * 5, shaders(40, 2500, 300), shaders(10, 900, 120))
        self.assertEqual(tone, 'warn')
        self.assertIn('waited 3.4 s', text)
        self.assertIn('worst' if False else 'longest wait 300 ms', text)
        self.assertIn('SSD', hint)
        long_waits = [f'Shaders: waited {ms} ms for a compile: target 0x1, 1920 px wide, drawn 0 frames in a row'
                      for ms in (150, 160, 170, 180, 190)]
        self.assertIn('Shader compiles', self.verdict(*[pacing(119)] * 5, *long_waits)[1])

    def test_vram_and_device_lost_come_first(self):
        refused = 'VRAM: image 4096x4096 refused by the budget; over it by 12 MiB'
        self.assertIn('Video memory ran out: 1 times', self.verdict(*[pacing(119)] * 5, refused, shaders(90, 9000, 900))[1])
        lost = self.verdict(*[pacing(119)] * 5, refused, errors='Assertion failed: Device lost during submit')
        self.assertIn('lost the graphics card', lost[1])
        self.assertIn('driver', lost[2])

    def test_low_memory(self):
        self.assertIn('short of memory: only 4.1 GB', self.verdict(MEMORY_LOW, *[pacing(119)] * 5)[1])

    def test_frame_generation_that_adds_little(self):
        text = self.verdict(MEMORY_OK, *[pacing(58, shown=1.02)] * 6)[1]
        self.assertIn('Frame generation added few frames: 1.02', text)

    def test_hitches(self):
        lines = [pacing(110, worst=180)] * 4 + [pacing(110)] * 4
        tone, text, hint = self.verdict(MEMORY_OK, *lines)
        self.assertIn('short hitches (single frames of 180 ms)', text)
        self.assertEqual(tone, 'warn')
        # One hitch in a long session is not a pattern.
        self.assertEqual(self.verdict(MEMORY_OK, pacing(119, worst=200), *[pacing(119)] * 20)[0], 'ok')

    def test_menus_loading_and_short_sessions_are_left_out(self):
        menu = ['Menu FPS cap: on (a game menu is open: the game runs at 60 FPS)', *[pacing(60, limit=60)] * 30,
                "Menu FPS cap: off (the player's frame limit)"]
        self.assertIn('limit of 144 FPS', self.verdict(*menu, *[pacing(143, limit=144)] * 5)[1])
        self.assertIn('too short', self.verdict(*[pacing(60, loading=True)] * 20, pacing(1, draws=3))[1])
        self.assertIn('too short', self.verdict(pacing(119), pacing(119))[1])  # 10 s of play
        self.assertIn('too short', self.verdict(*[pacing(2000)] * 9)[1])  # a black screen at 2000 FPS

    def test_real_log_lines_parse(self):
        """Lines copied from game.log of the RTX 4090 PC (owl-test-14menu, 2026-12-24) parse as play."""
        line = ('Pacing: pacer on, limit 144 FPS; flips 336: mean 14.92 ms, stdev 0.51, p99 17.74, max 17.85; '
                'presents 336: mean 14.91 ms, stdev 0.52, p99 17.76, max 17.80; 313 draws/frame, disk 0.0 MB/s')
        numbers = ks.parse(line + '\n')
        self.assertEqual(len(numbers['play']), 1)
        self.assertAlmostEqual(numbers['play'][0]['fps'], 67.0, places=0)
        self.assertEqual(numbers['play'][0]['limit'], 144)


class Summary(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.logs = Path(self.temp.name) / 'logs'
        self.core = SimpleNamespace(LANG='en', LOGS_DIR=self.logs)
        ks._cache.clear()

    def run_dir(self, name, game='', errors=None):
        folder = self.logs / name
        folder.mkdir(parents=True)
        (folder / 'game.log').write_text(game, encoding='utf-8')
        if errors is not None:
            (folder / 'errors.log').write_text(errors, encoding='utf-8')
        return folder

    def test_no_logs_yet(self):
        self.assertIn('No session yet', ks.summary(self.core)['text'])
        self.logs.mkdir()
        (self.logs / '2026-12-01_10-00-00').mkdir()  # a folder without a game.log
        self.assertIn('No session yet', ks.summary(self.core)['text'])

    def test_an_empty_log(self):
        self.run_dir('2026-12-24_09-00-00')
        result = ks.summary(self.core)
        self.assertIn('empty log', result['text'])
        self.assertEqual(result['when'], '2026-12-24 09:00')

    def test_the_newest_run_its_length_and_age(self):
        self.run_dir('2026-12-01_10-00-00', '\n'.join([pacing(30, limit=60)] * 10))
        newest = self.run_dir('2026-12-24_21-15-07', '\n'.join([MEMORY_OK] + [pacing(119.5)] * 24))
        result = ks.summary(self.core)
        self.assertEqual(result['tone'], 'ok')
        self.assertEqual(result['when'], '2026-12-24 21:15 · 2:00 of play')
        self.assertEqual(result['old'], '')
        old = os.path.getmtime(newest / 'game.log') + 20 * 86400
        self.assertIn('20 days ago', ks.summary(self.core, now=old)['old'])

    def test_read_again_only_when_the_log_changes(self):
        folder = self.run_dir('2026-12-24_21-15-07', '\n'.join([pacing(119.5)] * 10))
        with mock.patch.object(ks, 'parse', wraps=ks.parse) as parse:
            ks.summary(self.core)
            ks.summary(self.core)
            self.assertEqual(parse.call_count, 1)
            (folder / 'errors.log').write_text('Device lost during submit\n', encoding='utf-8')
            later = time.time() + 5
            os.utime(folder / 'errors.log', (later, later))
            self.assertIn('lost the graphics card', ks.summary(self.core)['text'])
            self.assertEqual(parse.call_count, 2)

    def test_a_long_log_is_read_from_its_end(self):
        with mock.patch.object(ks, 'READ_TAIL', 4096):
            self.run_dir('2026-12-24_21-15-07', '\n'.join(['x' * 100] * 200 + [pacing(119.5)] * 10))
            self.assertEqual(ks.summary(self.core)['tone'], 'ok')


class Page(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        user = Path(self.temp.name) / 'user'
        user.mkdir()
        self.probe = {'error': '', 'devices': [
            {'name': 'Intel(R) Arc(TM) Graphics', 'type': 1, 'api': (1 << 22) | (3 << 12), 'vendor': 0x8086,
             'driver': 0, 'vram_mb': 2048, 'budget_mb': 0, 'missing': []},
            {'name': 'NVIDIA GeForce RTX 4060 Laptop GPU', 'type': 2, 'api': (1 << 22) | (3 << 12), 'vendor': 0x10de,
             'driver': 0, 'vram_mb': 8188, 'budget_mb': 0, 'missing': []}]}
        patches = [mock.patch.object(core, 'USER_DIR', user), mock.patch.object(core, 'LOGS_DIR', user / 'logs'),
                   mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'),
                   mock.patch.object(core, 'LAUNCHER_FILE', user / 'launcher.json'),
                   mock.patch.object(core, 'LANG', 'en'),
                   mock.patch.object(core, 'graphics_card', lambda: ('NVIDIA GeForce RTX 4060 Laptop GPU', 8188)),
                   mock.patch.object(kzsf_web.kzsf_health, 'probe_result', lambda: self.probe),
                   mock.patch.object(kzsf_web.kzsf_health, 'gpu_info', lambda core, fresh=False: self.probe)]
        for patcher in patches:
            patcher.start()
            self.addCleanup(patcher.stop)
        ks._cache.clear()

    def advanced_items(self, api):
        page = next(p for p in api.get_state()['pages'] if p['id'] == 'advanced')
        return {i.get('key'): i for s in page['sections'] for i in s['items']}

    def test_the_state_carries_the_last_session(self):
        state = kzsf_web.Api(core).get_state()
        self.assertIn('No session yet', state['last_session']['text'])
        self.assertEqual(state['last_session']['title'], 'Your last session')

    def test_gpu_picker_only_with_two_cards(self):
        api = kzsf_web.Api(core)
        item = self.advanced_items(api)['gpu_index']
        self.assertEqual([o[0] for o in item['options']], ['auto', '0', '1'])
        self.assertIn('Automatic (NVIDIA GeForce RTX 4060 Laptop GPU)', item['options'][0][1])
        self.assertIn('(integrated)', item['options'][1][1])
        api.set('gpu_index', '1')
        self.assertEqual(api.get_state()['values']['gpu_index'], '1')
        api.set('gpu_index', 'bad')
        self.assertEqual(api.get_state()['values']['gpu_index'], 'auto')
        self.probe['devices'] = self.probe['devices'][1:]
        self.assertNotIn('gpu_index', self.advanced_items(kzsf_web.Api(core)))

    def test_the_page_script(self):
        html = kzsf_web.page_html()
        self.assertIn('function lastSessionCard()', html)
        self.assertIn('lastSessionCard()', (WEB / 'app.js').read_text(encoding='utf-8'))
        self.assertIn('lastSessionCard()', (WEB / 'app2.js').read_text(encoding='utf-8'))
        node = shutil.which('node') or (r'C:\Program Files\nodejs\node.exe'
                                        if Path(r'C:\Program Files\nodejs\node.exe').is_file() else None)
        if node:
            done = subprocess.run([node, '--check', str(WEB / 'session.js')], capture_output=True, text=True)
            self.assertEqual(done.returncode, 0, done.stderr)


if __name__ == '__main__':
    unittest.main()
