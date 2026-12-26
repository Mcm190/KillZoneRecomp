from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_bench as kb  # noqa: E402
import kzsf_fps  # noqa: E402
import kzsf_web  # noqa: E402
from graphics_options import read_ini, write_keys  # noqa: E402

RTX4060 = ('NVIDIA GeForce RTX 4060 Laptop GPU', 8188)


def pacing(ms, p99, draws=2100, presents=None, limit=60):
    flips = round(5000 / ms)
    shown = presents or flips
    extra = f' ({shown / flips:.2f} shown per game frame)' if presents else ''
    return (f'Pacing: pacer on, limit {limit} FPS; flips {flips}: mean {ms:.2f} ms, stdev 1.00, p99 {p99:.2f}, max '
            f'{p99 + 5:.2f}; presents {shown}: mean {5000 / shown:.2f} ms, stdev 1.0, p99 {p99:.2f}, max {p99:.2f}'
            f'{extra}; {draws} draws/frame, disk 0.0 MB/s')


class Base(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        user = self.root / 'user'
        (user / 'ps4' / 'savedata' / '1' / 'CUSA00190').mkdir(parents=True)
        (user / 'ps4' / 'savedata' / '1' / 'CUSA00190' / 'save.bin').write_bytes(b'checkpoint')
        patches = [mock.patch.object(core, 'USER_DIR', user), mock.patch.object(core, 'LOGS_DIR', user / 'logs'),
                   mock.patch.object(core, 'PS4_DIR', user / 'ps4'),
                   mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'),
                   mock.patch.object(core, 'LAUNCHER_FILE', user / 'launcher.json'),
                   mock.patch.object(core, 'LANG', 'en'),
                   mock.patch.object(core, 'graphics_card', lambda: RTX4060),
                   mock.patch.object(kzsf_fps, '_windows_refresh', lambda: 144),
                   mock.patch.dict('os.environ', clear=False)]
        for patcher in patches:
            patcher.start()
            self.addCleanup(patcher.stop)
        os.environ.pop('KZSF_BENCH', None)
        kzsf_fps._cached.clear()
        write_keys(core.SETTINGS_FILE, {'fps_limit': '60', 'display_mode': 'borderless', 'cheat_chapters': '0'})
        core.write_launcher_file({'language': 'en', 'res_method': 'dlss', 'fov': 110})
        self.ini_before = core.SETTINGS_FILE.read_bytes()
        self.json_before = core.LAUNCHER_FILE.read_bytes()


@mock.patch('kzsf_platform.native_linux', new=lambda: False)  # the Windows choices (Linux: test_linux_platform)
class SetupTests(Base):
    def ids(self, card, **kw):
        found, skipped = kb.setups(core, card, core.load_launcher(), **kw)
        return [s['id'] for s in found], skipped, found

    def test_rtx_40_dlss_with_dlss_frame_generation(self):
        ids, skipped, found = self.ids(RTX4060, mb=8188)
        self.assertEqual(ids, ['recommended', 'lighter', 'framegen'])
        self.assertEqual(found[0]['settings']['res_method'], 'dlss')
        self.assertEqual(found[1]['settings']['upscale_quality'], 'performance')
        self.assertEqual(found[2]['settings']['frame_gen'], 'dlss')
        self.assertEqual(found[2]['settings']['base_fps'], '0')  # measures what the game holds
        self.assertEqual(found[0]['settings']['frame_gen'], 'off')
        self.assertEqual(skipped, [])

    def test_rtx_50_tries_4x(self):
        _, _, found = self.ids(('NVIDIA GeForce RTX 5080', 16303), mb=16303)
        self.assertEqual(found[2]['settings']['frame_gen_multiplier'], '4')

    def test_rtx_30_gets_fsr_frame_generation(self):
        ids, skipped, found = self.ids(('NVIDIA GeForce RTX 3060', 12288), mb=12288)
        self.assertEqual(found[2]['settings']['frame_gen'], 'fsr3')
        self.assertIn('RTX 40 or 50', skipped[0])

    def test_rdna2_no_fsr(self):
        ids, skipped, found = self.ids(('AMD Radeon RX 6700 XT', 12272), mb=12272)
        self.assertEqual(ids, ['recommended', 'lighter'])
        self.assertEqual(found[1]['graphics']['render_resolution'], '720p')
        self.assertIn('Radeon', skipped[0])

    def test_gtx_frame_generation_needs_40(self):
        ids, _, found = self.ids(('NVIDIA GeForce GTX 1070', 8192), mb=8192)
        self.assertEqual(ids, ['recommended', 'lighter', 'framegen'])
        self.assertEqual(found[2]['needs'], 40)
        self.assertEqual(found[1]['graphics']['render_resolution'], '720p')

    def test_first_setup_runs_two(self):
        ids, _, _ = self.ids(RTX4060, mb=8188, full=False)
        self.assertEqual(ids, ['recommended', 'lighter'])
        self.assertLessEqual(kb.minutes(3), 10)

    def test_video_memory_greys_a_setup(self):
        import kzsf_vram

        def state(group, value, mb, source, lang='en', override=False, table=None):
            off = group == 'frame_gen' and value != 'off'
            return {'off': off, 'why': 'needs 10 GB, this card has 8' if off else ''}
        with mock.patch.object(kzsf_vram, 'option_state', state):
            ids, skipped, _ = self.ids(RTX4060, mb=8188)
        self.assertEqual(ids, ['recommended', 'lighter'])
        self.assertIn('With frame generation: needs 10 GB', skipped[-1])


class SixtyHzTests(Base):
    def test_no_frame_generation_on_60_hz(self):
        found, skipped = kb.setups(core, RTX4060, core.load_launcher(), mb=8188, hz=60)
        self.assertEqual([s['id'] for s in found], ['recommended', 'lighter'])
        self.assertIn('60 Hz screen', skipped[-1])
        found, _ = kb.setups(core, RTX4060, core.load_launcher(), mb=8188, hz=144)
        self.assertEqual(len(found), 3)

    def test_frame_generation_needs_a_40_base(self):
        fg = result('framegen', 45, 38, settings={'frame_gen': 'dlss', 'frame_gen_multiplier': '2', 'base_fps': '0'})
        pick = kb.choose(core, [result('recommended', 40, 30), result('lighter', 50, 36), fg], 144)
        self.assertEqual(pick['id'], 'lighter')

class MeasureTests(unittest.TestCase):
    def test_numbers_of_a_window(self):
        lines = [pacing(16.67, 16.9), 'GPU busy: 4.19 ms per frame (39% of 5.1 s, 479 frames, 990 submissions)',
                 pacing(20.0, 40.0), 'GPU busy: 6.00 ms per frame (61% of 5.0 s, 250 frames, 900 submissions)',
                 'Compile wait: pipeline 0x1234 for 30 ms', pacing(16.67, 17.0, draws=3)]  # a menu window: left out
        m = kb.measure(lines)
        self.assertAlmostEqual(m['fps'], 550 / ((300 * 16.67 + 250 * 20.0) / 1000), places=1)
        self.assertEqual(m['low1'], round(1000 / 28.45, 1))
        self.assertEqual(m['gpu_busy'], 50)
        self.assertEqual((m['waits'], m['vram'], m['lost'], m['windows']), (1, 0, False, 2))

    def test_frame_generation_counts_shown_frames(self):
        line = ('Pacing: pacer on, limit 30 FPS; flips 150: mean 33.40 ms, stdev 0.75, p99 34.10, max 42.47; presents '
                '282: mean 17.71 ms, stdev 4.32, p99 33.50, max 50.76 (1.88 shown per game frame); 2703 draws/frame, '
                'disk 0.1 MB/s')
        m = kb.measure([line])
        self.assertAlmostEqual(m['fps'], 29.9, places=1)
        self.assertAlmostEqual(m['shown'], 56.3, places=1)

    def test_failures_and_empty(self):
        m = kb.measure(['VRAM: image 4096x4096 refused by the budget', 'Vulkan: ErrorDeviceLost'])
        self.assertIsNone(m['fps'])
        self.assertEqual((m['vram'], m['lost']), (1, True))


def result(setup_id, fps=None, low1=None, busy=95, failure=None, settings=None):
    setup = {'id': setup_id, 'settings': settings or {'frame_gen': 'off'}, 'graphics': {'render_resolution': 'native'}}
    m = None if fps is None else {'fps': fps, 'low1': low1, 'gpu_busy': busy, 'vram': 0, 'lost': False}
    return {'setup': setup, 'measure': m, 'failure': failure}


class ChooseTests(unittest.TestCase):
    core = mock.Mock(LANG='en')

    def test_first_setup_that_holds_60(self):
        pick = kb.choose(self.core, [result('recommended', 75, 58), result('lighter', 110, 90)], 144)
        self.assertEqual(pick['id'], 'recommended')
        self.assertIn('holds 60 FPS with "Recommended for your PC" (Auto, native)', pick['why'][0])

    def test_lighter_when_recommended_drops(self):
        pick = kb.choose(self.core, [result('recommended', 55, 41), result('lighter', 80, 62)], 144)
        self.assertEqual(pick['id'], 'lighter')

    def test_frame_generation_sets_the_base(self):
        fg = result('framegen', 47, 43, settings={'frame_gen': 'dlss', 'frame_gen_multiplier': '2', 'base_fps': '0'})
        pick = kb.choose(self.core, [result('recommended', 40, 30), result('lighter', 50, 44), fg], 144)
        self.assertEqual(pick['id'], 'framegen')
        self.assertEqual(pick['settings']['base_fps'], '40')
        self.assertIn('about 40 FPS and you see 80', pick['why'][0])

    def test_slow_pc_gets_a_steady_30(self):
        pick = kb.choose(self.core, [result('recommended', 30, 22), result('lighter', 41, 33, busy=55)], 60)
        self.assertEqual(pick['id'], 'lighter')
        self.assertEqual(pick['graphics']['fps_limit'], '30')
        self.assertTrue(any('processor is the limit' in w for w in pick['why']))

    def test_screen_under_60_lowers_the_target(self):
        pick = kb.choose(self.core, [result('recommended', 50, 46)], 50)
        self.assertEqual(pick['id'], 'recommended')

    def test_failed_setups_are_out(self):
        bad = result('recommended', 90, 80)
        bad['measure']['vram'] = 3
        pick = kb.choose(self.core, [bad, result('lighter', failure='closed')], 144)
        self.assertIsNone(pick['id'])
        self.assertEqual(kb.verdict(bad, 60), 'vram')


class FakeDriver:
    """A game on a fake clock: the menu is ready 20 s after the start, the level draws 30 s after the last
    'cross' press (with level=False never), and every 5 s writes a Pacing line."""

    def __init__(self, test, level=True, fps=(60.0,), focus=True, crash=False):
        self.test, self.level, self.fps, self.focus, self.crash = test, level, list(fps), focus, crash
        self.now = 0.0
        self.starts = []
        self.presses = []
        self.running = False
        self.stop_flag = False

    def sleep(self, s):
        self.now += s

    def clock(self):
        return self.now

    def start(self, user, setup):
        self.starts.append((user, setup['id'], (user / 'settings.ini').read_text(encoding='utf-8')))
        self.t0, self.crosses, self.running = self.now, None, True
        self.rate = self.fps[min(len(self.starts) - 1, len(self.fps) - 1)]
        return True

    def lines(self):
        t = self.now - self.t0
        out = ['GPU: vblank follows the display refresh rate, 144 Hz']
        if t >= 20:
            out.append('Overlay: menu ready')
        level_at = None if not self.level or self.crosses is None else self.crosses + 30
        for w in range(int(t // 5)):
            at = (w + 1) * 5
            draws = 2100 if level_at is not None and at >= level_at else 3
            out.append(pacing(1000 / self.rate, 1000 / self.rate + 2, draws=draws))
        return out

    def alive(self):
        if self.crash and self.crosses is not None and self.now - self.crosses > 5:
            self.running = False
        return self.running

    def press(self, token):
        if token and not self.focus:
            return False
        self.presses.append(token)
        if token == 'cross':
            self.crosses = self.now - self.t0
        return True

    def stop_requested(self):
        return self.stop_flag

    def stop(self):
        self.running = False

    def exit_code(self):
        return 3 if self.crash else None


@mock.patch('kzsf_platform.native_linux', new=lambda: False)  # the Windows choices (Linux: test_linux_platform)
class RunnerTests(Base):
    def runner(self, driver, ids=('recommended', 'lighter', 'framegen')):
        found, _ = kb.setups(core, RTX4060, core.load_launcher(), mb=8188)
        found = [s for s in found if s['id'] in ids]
        return kb.Runner(core, driver, found, core.load_launcher(), core.load_graphics(), sleep=driver.sleep,
                         clock=driver.clock)

    def assert_player_files_untouched(self):
        self.assertEqual(core.SETTINGS_FILE.read_bytes(), self.ini_before)
        self.assertEqual(core.LAUNCHER_FILE.read_bytes(), self.json_before)
        self.assertEqual((core.PS4_DIR / 'savedata' / '1' / 'CUSA00190' / 'save.bin').read_bytes(), b'checkpoint')
        self.assertFalse(kb.sandbox(core).exists())

    def test_three_setups_measured(self):
        driver = FakeDriver(self, fps=(50.0, 75.0, 45.0))
        results = self.runner(driver).run()
        self.assertEqual([r['setup']['id'] for r in results], ['recommended', 'lighter', 'framegen'])
        self.assertEqual([round(r['measure']['fps']) for r in results], [50, 75, 45])
        user, _, ini = driver.starts[0]
        self.assertEqual(user, kb.sandbox(core))
        self.assertIn('cheat_chapters=1', ini)
        self.assertIn('display_mode=borderless', ini)  # the player's window stays
        self.assertIn('rx=255', driver.presses)
        self.assert_player_files_untouched()

    def test_sandbox_has_copies_and_the_real_cache(self):
        setup = kb.setups(core, RTX4060, core.load_launcher(), mb=8188)[0][2]
        user = kb.prepare(core, core.load_launcher(), core.load_graphics(), setup)
        options = json.loads((user / 'launcher.json').read_text(encoding='utf-8'))
        self.assertEqual(options['cache_dir'], str(core.cache_root()))
        self.assertEqual(options['frame_gen'], 'dlss')
        self.assertEqual(options['fov'], 110)
        self.assertEqual((user / 'ps4' / 'savedata' / '1' / 'CUSA00190' / 'save.bin').read_bytes(), b'checkpoint')
        self.assertEqual(read_ini(user / 'settings.ini')['cheat_god'], '1')
        kb.clean(core)
        self.assert_player_files_untouched()

    def test_missed_menu_gets_one_retry(self):
        driver = FakeDriver(self, level=False)
        results = self.runner(driver, ids=('recommended',)).run()
        self.assertEqual(len(driver.starts), 2)
        self.assertEqual(results[0]['failure'], 'missed')
        self.assert_player_files_untouched()

    def test_window_not_in_front(self):
        results = self.runner(FakeDriver(self, focus=False), ids=('recommended',)).run()
        self.assertEqual(results[0]['failure'], 'focus')

    def test_two_closes_end_the_run(self):
        driver = FakeDriver(self, crash=True)
        results = self.runner(driver).run()
        self.assertEqual([r['failure'] for r in results], ['closed', 'closed'])
        self.assertEqual(results[0]['code'], 3)
        self.assert_player_files_untouched()

    def test_stop_button(self):
        driver = FakeDriver(self)
        runner = self.runner(driver)
        real_sleep = driver.sleep

        def sleep(s):
            real_sleep(s)
            if driver.now > 60:
                driver.stop_flag = True
        runner.sleep = sleep
        results = runner.run()
        self.assertEqual(results[-1]['failure'], 'stopped')
        self.assert_player_files_untouched()

    def test_frame_generation_waits_for_40_on_slow_cards(self):
        driver = FakeDriver(self, fps=(30.0, 35.0))
        runner = self.runner(driver)
        runner.setups[2]['needs'] = 40
        results = runner.run()
        self.assertEqual([r['setup']['id'] for r in results], ['recommended', 'lighter'])


class HistoryTests(Base):
    def entry(self, fps=60.0, owl=None, gpu='NVIDIA GeForce RTX 4060 Laptop GPU, driver 591.0'):
        setup = {'id': 'recommended', 'preset': 'medium', 'settings': {'res_method': 'dlss', 'upscale_quality': 'quality'},
                 'graphics': {'render_resolution': 'native'}}
        results = [{'setup': setup, 'measure': kb.measure([pacing(1000 / fps, 1000 / fps + 1)]), 'failure': None}]
        pick = kb.choose(core, results, 144)
        with mock.patch.object(core, 'OWL_VERSION', owl or core.OWL_VERSION):
            return kb.record(core, results, pick, {'gpu': gpu, 'cpu': 'AMD Ryzen 7 5800X3D', 'windows': 'Windows 11'},
                             144, skipped=['Frame generation: not tried'])

    def test_saved_newest_first_and_capped(self):
        self.assertEqual(kb.history(core), [])
        self.entry(50.0, owl='1.3.0')
        self.entry(70.0)
        entries = kb.history(core)
        self.assertEqual([round(e['runs'][0]['fps']) for e in entries], [70, 50])
        self.assertEqual(entries[0]['apply']['settings']['res_method'], 'dlss')
        self.assertEqual(entries[0]['runs'][0]['settings'], 'Medium, DLSS quality')
        with mock.patch.object(kb, 'HISTORY_MAX', 3):
            for _ in range(4):
                self.entry()
            self.assertEqual(len(json.loads(kb.history_path(core).read_text(encoding='utf-8'))['runs']), 3)

    def test_changes_since_last_run(self):
        old = self.entry(owl='1.3.0', gpu='NVIDIA GeForce RTX 3060, driver 580.0')
        new = self.entry(owl='1.4.0')
        self.assertEqual(kb.changes(new, old), ['OWL 1.3.0 → 1.4.0',
                                                'NVIDIA GeForce RTX 3060, driver 580.0 → '
                                                'NVIDIA GeForce RTX 4060 Laptop GPU, driver 591.0'])

    def test_export_is_plain_and_scrubbed(self):
        entry = self.entry()
        entry['why'].append(r'C:\Users\someone\Games\x')
        text = kb.export_text(entry)
        self.assertIn('benchmark,', text)
        self.assertIn('recommended: Medium, DLSS quality: 60.', text)
        self.assertNotIn('someone', text)
        path = kb.save_export(core, entry)
        self.assertTrue(path.name.startswith('benchmark-') and path.suffix == '.txt')


class PageTests(Base):
    def test_view_and_run_gate(self):
        api = kzsf_web.Api(core)
        view = api.bench_view()
        self.assertIsNone(view['last'])
        self.assertFalse(view['can_run'])
        self.assertEqual(view['plan']['setups'], ['Recommended for your PC', 'Lighter', 'With frame generation'])
        self.assertIn('error', api.bench_run())  # off until a real run has passed (KZSF_BENCH=1)

    def test_apply_last_pick(self):
        HistoryTests.entry(self)
        api = kzsf_web.Api(core)
        r = api.bench_apply()
        self.assertEqual(r['values']['res_method'], 'dlss')
        self.assertEqual(r['values']['upscale_quality'], 'quality')
        self.assertEqual(json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8'))['graphics_preset'], 'custom')
        self.assertEqual(read_ini(core.SETTINGS_FILE)['render_resolution'], 'native')

    def test_apply_then_undo(self):
        write_keys(core.SETTINGS_FILE, {'render_resolution': '720p'})
        core.write_launcher_file({'language': 'en', 'res_method': 'dlss', 'upscale_quality': 'performance', 'fov': 110,
                                   'graphics_preset': 'high'})
        HistoryTests.entry(self)
        api = kzsf_web.Api(core)
        self.assertFalse(api.bench_view()['can_undo'])
        self.assertIn('error', api.bench_undo())  # nothing to undo yet
        r = api.bench_apply()
        self.assertTrue(r['undo'])
        self.assertIn('Undo', r['text'])
        self.assertEqual(read_ini(core.SETTINGS_FILE)['render_resolution'], 'native')
        view = api.bench_view()
        self.assertTrue(view['can_undo'])
        self.assertEqual(view['texts']['apply'], 'Apply recommended settings')
        api.bench_offer_answer(False)  # a launcher-only key (kzsf_undo.KEPT_LAUNCHER) stays as it is now
        r = api.bench_undo()
        self.assertTrue(r['ok'])
        saved = json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8'))
        self.assertEqual(saved['upscale_quality'], 'performance')
        self.assertEqual(saved.get('graphics_preset'), 'high')
        self.assertTrue(saved['bench_offered'])
        self.assertEqual(read_ini(core.SETTINGS_FILE)['render_resolution'], '720p')
        self.assertEqual(r['state']['values']['upscale_quality'], 'performance')
        self.assertFalse(api.bench_view()['can_undo'])
        self.assertEqual(r['text'], 'Your settings from before are back.')

    def test_apply_and_undo_wait_for_the_game(self):
        HistoryTests.entry(self)
        api = kzsf_web.Api(core)
        api._process = mock.Mock()
        self.assertEqual(api.bench_apply(), {'error': 'Close the game first.'})
        self.assertEqual(self.json_before, core.LAUNCHER_FILE.read_bytes())

    def test_first_run_offer(self):
        ready = mock.patch.object(core, 'check_game', lambda *a: (True, '', False))
        with ready:
            api = kzsf_web.Api(core)
            self.assertIsNone(api.get_state()['bench_offer'])  # gated: no run, no question
            os.environ['KZSF_BENCH'] = '1'
            offer = api.get_state()['bench_offer']
            self.assertEqual(offer['title'], 'Run a quick benchmark?')
            self.assertIn('3 setups', offer['text'])
            self.assertEqual((offer['no'], offer['yes']), ('Not now', 'Run the benchmark'))
            self.assertEqual(api.bench_offer_answer(False), {'ok': True, 'run': False})
            self.assertIsNone(api._bench_thread)  # answering never starts a run
            self.assertIsNone(api.get_state()['bench_offer'])  # never asked twice
            self.assertTrue(kzsf_web.Api(core).get_state()['bench_offer'] is None)
        with mock.patch.object(core, 'check_game', lambda *a: (False, 'no game', False)):
            core.write_launcher_file({'language': 'en'})
            self.assertIsNone(kzsf_web.Api(core).get_state()['bench_offer'])  # no game folder yet
        with ready:
            HistoryTests.entry(self)
            self.assertIsNone(kzsf_web.Api(core).get_state()['bench_offer'])  # already ran once

    def test_offer_and_undo_in_the_page(self):
        bench_js = (ROOT / 'launcher' / 'web' / 'bench.js').read_text(encoding='utf-8')
        self.assertIn('async function owlBenchOffer', bench_js)
        self.assertIn("case 'undo':", bench_js)
        self.assertIn("if (S.bench_offer) owlBenchOffer();",
                      (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8'))
        self.assertIn('function owlBenchOffer', kzsf_web.page_html())

    def test_export_button_writes_a_scrubbed_text_file(self):
        HistoryTests.entry(self)
        api = kzsf_web.Api(core)
        with mock.patch.object(core, 'open_folder') as opened:
            r = api.bench_export(0)
        self.assertTrue(r['text'].startswith('Saved: '))
        opened.assert_called_once()
        name = r['text'][len('Saved: '):]
        text = (opened.call_args[0][0] / name).read_text(encoding='utf-8')
        self.assertIn('RTX 4060', text)
        self.assertNotIn(str(self.root), text)

    def test_launcher_start_removes_a_left_sandbox(self):
        (kb.sandbox(core) / 'ps4').mkdir(parents=True)
        kzsf_web.Api(core)
        self.assertFalse(kb.sandbox(core).exists())

    def test_page_script(self):
        html = kzsf_web.page_html()
        self.assertIn('function owlBenchPage', html)
        node = shutil.which('node')
        if not node:
            self.skipTest('node not on PATH')
        script = self.root / 'bench.js'
        script.write_text((ROOT / 'launcher' / 'web' / 'bench.js').read_text(encoding='utf-8'), encoding='utf-8')
        self.assertEqual(subprocess.run([node, '--check', str(script)], capture_output=True).returncode, 0)

    def test_no_dialogs_for_driven_runs(self):
        source = (ROOT / 'launcher' / 'kzsf_launcher.py').read_text(encoding='utf-8')
        self.assertIn("not os.environ.get('KZSF_NO_DIALOGS')", source)


if __name__ == '__main__':
    unittest.main()
