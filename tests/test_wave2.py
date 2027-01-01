"""First setup, the 60-second test and the previous version (launcher/kzsf_tune.py, kzsf_wizard.py, kzsf_keep.py,
kzsf_wave2_api.py, web/wave2.js). Everything but the game: the rules on made-up measurements, the runner with a
scripted game.log, the history files, the update / go-back scripts run for real on a temp folder (Windows)."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_bench  # noqa: E402
import kzsf_keep  # noqa: E402
import kzsf_tune as kt  # noqa: E402
import kzsf_update  # noqa: E402
import kzsf_web  # noqa: E402
import kzsf_wizard as kw  # noqa: E402
from graphics_options import read_ini  # noqa: E402
from test_bench import Base, pacing  # noqa: E402
import no_windows  # noqa: E402

RTX4090 = ('NVIDIA GeForce RTX 4090', 24564)
RTX4060 = ('NVIDIA GeForce RTX 4060 Laptop GPU', 8188)
RTX3060 = ('NVIDIA GeForce RTX 3060', 12288)
RTX5080 = ('NVIDIA GeForce RTX 5080', 16303)
GTX1060 = ('NVIDIA GeForce GTX 1060 6GB', 6144)
RX6600 = ('AMD Radeon RX 6600', 8176)
RX9070 = ('AMD Radeon RX 9070 XT', 16304)


def m(fps, low, busy, vram=0):
    return {'fps': fps, 'low1': low, 'gpu_busy': busy, 'vram': vram, 'waits': 0, 'lost': False, 'windows': 12}


def run(card, hz, desktop, measured, settings=None, packs=(), active='0'):
    the_pc = kt.pc(core, card, hz=hz, desktop=desktop)
    settings = settings or {'res_method': 'upscale'}
    setup = kt.test_setup(core, the_pc, settings)
    return kt.recommend(core, the_pc, settings, measured, packs, active, setup), setup


class TuneRuleTests(Base):
    def test_card_classes(self):
        self.assertEqual(kt.card_class(core, RTX4090[0]), 'rtx_fg')
        self.assertEqual(kt.card_class(core, RTX5080[0]), 'rtx_fg')
        self.assertEqual(kt.card_class(core, RTX3060[0]), 'rtx')
        self.assertEqual(kt.card_class(core, RX9070[0]), 'rx9000')
        self.assertEqual(kt.card_class(core, RX6600[0]), 'rdna12')
        self.assertEqual(kt.card_class(core, GTX1060[0]), 'other')
        self.assertEqual(kt.card_class(core, 'Intel(R) Arc(TM) B580 Graphics'), 'other')

    def test_scene_size_matches_what_a_start_passes(self):
        # The rules' scene sizes must be the ones kzsf_launcher.game_env gives the game (GOW3_RENDER_RES).
        for res in ('native', '1440p', '1800p', '4K'):
            for quality in kt.QUALITY_LADDER:
                graphics = {**core.GRAPHICS_DEFAULTS, 'render_resolution': res}
                env = core.game_env({**core.LAUNCHER_DEFAULTS, 'res_method': 'dlss', 'upscale_quality': quality},
                                    graphics, False)
                want = env.get('GOW3_RENDER_RES', '1920x1080')
                self.assertEqual(kt.scene_size(core, res, quality, 'dlss'), want, (res, quality))

    def test_ladder_has_one_step_per_size(self):
        steps = kt.ladder(core, '4K', 'dlss')
        self.assertEqual([s[1] for s in steps], ['1280x720', '1920x1080', '3840x2160'])
        self.assertEqual(steps[1][0], 'native')  # quality, balanced and performance are 1080p at 4K: one step
        self.assertEqual([s[0] for s in kt.ladder(core, 'native', 'upscale')],
                         ['ultra', 'performance', 'balanced', 'quality', 'full'])
        self.assertEqual(kt.ladder(core, 'native', 'native'), [('720p', '1280x720'), ('native', '1920x1080')])

    def test_estimate_scales_only_when_the_gpu_is_the_limit(self):
        bound = m(40, 34, 97)
        fps, low, _ = kt.estimate_fps(bound, '1920x1080', '1280x720')
        self.assertGreater(fps, 50)
        self.assertAlmostEqual(low / fps, 34 / 40, places=2)
        capped = m(60, 59, 40)  # the 60 FPS limit held it: a smaller scene gains nothing
        self.assertEqual(kt.estimate_fps(capped, '1920x1080', '1280x720')[0], 60)
        self.assertEqual(kt.estimate_fps(capped, '1920x1080', '2560x1440')[0], 60)  # still fits the frame
        self.assertIsNone(kt.estimate_fps(m(40, 34, None), '1920x1080', '1280x720'))

    def test_output_from_the_screen_and_the_video_memory(self):
        _, g, _, _ = kt.start_values(core, kt.pc(core, RTX4090, desktop=(3840, 2160)), {})
        self.assertEqual(g['render_resolution'], '4K')
        _, g, _, _ = kt.start_values(core, kt.pc(core, RTX4060, desktop=(2560, 1440)), {})
        self.assertEqual(g['render_resolution'], '1440p')
        _, g, _, _ = kt.start_values(core, kt.pc(core, ('NVIDIA GeForce GTX 1650', 4096), desktop=(3840, 2160)), {})
        self.assertEqual(g['render_resolution'], 'native')  # 4 GB: no 4K output
        _, g, _, _ = kt.start_values(core, kt.pc(core, RTX4090, desktop=None), {})
        self.assertEqual(g['render_resolution'], 'native')  # unknown screen: the game's own 1080p

    def test_the_light_test_map_is_scaled_to_the_heaviest_campaign_spot(self):
        self.assertAlmostEqual(kt.heavy_factor(2.07), 5.8 / 3.0, places=2)
        self.assertAlmostEqual(kt.heavy_factor(8.29), 15.4 / 3.98, places=2)
        self.assertGreaterEqual(kt.heavy_factor(0.2), 1.0)
        # The 2026-12-25 real run (RTX 4090, native 4K, test map 3.98 ms): about 63 FPS at chapter 2:2, as measured
        # there (61-63, NATIVE4K-FG120.md), so 60 holds without frame generation.
        est, factor = kt.heavy(m(59.5, 59.0, 24), '3840x2160')
        self.assertAlmostEqual(factor, 3.87, places=1)
        self.assertEqual(est['fps'], 59.5)
        self.assertGreater(est['gpu_busy'], 85)
        rec, _ = run(RTX4090, 144, (3840, 2160), m(59.5, 59.0, 24))
        self.assertEqual((rec['settings']['upscale_quality'], rec['graphics']['render_resolution']), ('full', '4K'))
        self.assertEqual(rec['settings']['frame_gen'], 'off')
        self.assertEqual(rec['lines'][1]['rule'], 'heavy')
        self.assertEqual(rec['lines'][1]['kind'], 'estimate')
        self.assertEqual(kt.heavy(m(60, 58, None), '1920x1080'), (m(60, 58, None), None))

    def test_holds_60_on_a_fast_screen_adds_frame_generation(self):
        rec, _ = run(RTX4090, 144, (3840, 2160), m(60, 58.8, 55))
        self.assertEqual(rec['settings']['frame_gen'], 'dlss')
        self.assertEqual(rec['settings']['base_fps'], '60')
        self.assertEqual(rec['settings']['frame_gen_multiplier'], '2')  # 4090: 2x
        self.assertEqual(rec['graphics']['present_mode'], 'auto')  # FIFO with frame generation
        self.assertEqual(rec['expect']['shown'], 120)

    def test_rtx50_multiplier_never_shows_more_than_the_screen(self):
        rec, _ = run(RTX5080, 144, (2560, 1440), m(60, 58, 15))
        self.assertEqual(rec['settings']['frame_gen_multiplier'], '2')  # 60 x 3 > 144
        rec, _ = run(RTX5080, 240, (2560, 1440), m(60, 58, 15))
        self.assertEqual(rec['settings']['frame_gen_multiplier'], '4')

    def test_60hz_and_old_radeons_get_no_frame_generation(self):
        rec, _ = run(RTX3060, 60, (1920, 1080), m(60, 58, 25))
        self.assertEqual(rec['settings']['frame_gen'], 'off')
        rec, _ = run(RX6600, 144, (1920, 1080), m(60, 58, 30))
        self.assertEqual(rec['settings']['frame_gen'], 'off')
        self.assertEqual(rec['graphics']['render_resolution'], 'native')

    def test_gpu_bound_steps_down_not_under_performance(self):
        rec, setup = run(RTX4060, 165, (2560, 1440), m(55, 47, 70))  # 12.7 ms on the test map, ~20 ms heavy
        self.assertEqual(setup['settings']['upscale_quality'], 'balanced')
        self.assertEqual(rec['settings']['upscale_quality'], 'performance')
        self.assertEqual(rec['settings']['frame_gen'], 'dlss')  # 1% low ~50 at Performance: base 45
        self.assertEqual(rec['settings']['base_fps'], '45')
        self.assertTrue(any(line['kind'] == 'estimate' for line in rec['lines']))

    def test_ultra_performance_only_when_performance_misses_30(self):
        rec, _ = run(GTX1060, 144, (1920, 1080), m(26, 20, 99))
        self.assertEqual(rec['settings']['upscale_quality'], 'ultra')

    def test_slow_on_a_60hz_screen_gets_a_steady_30(self):
        rec, setup = run(GTX1060, 60, (1920, 1080), m(38, 29, 98))
        self.assertEqual(rec['graphics']['fps_limit'], '30')
        texts = [line['text'] for line in rec['lines']]
        self.assertFalse(any('goes down' in t for t in texts) and any('goes up' in t for t in texts))

    def test_processor_limit_changes_no_graphics(self):
        rec, setup = run(RTX3060, 60, (1920, 1080), m(55, 47, 25))
        self.assertEqual(rec['settings']['upscale_quality'], setup['settings']['upscale_quality'])
        self.assertEqual(rec['graphics']['fps_limit'], '60')
        self.assertTrue(any(line['rule'] == 'cpu' for line in rec['lines']))
        # Under 45 with the processor as the limit: a steady 30, and the idle graphics card gets a sharper scene.
        rec, setup = run(RTX3060, 60, (1920, 1080), m(50, 41, 30))
        self.assertEqual(rec['graphics']['fps_limit'], '30')
        self.assertEqual(rec['settings']['upscale_quality'], 'full')

    def test_video_memory_refusals(self):
        packs = [(1, 'OWL AI pack - Best', 'best')]
        rec, setup = run(RX9070, 144, (3840, 2160), m(60, 55, 80, vram=3), packs=packs, active='1')
        self.assertEqual(rec['preset'], 'high')  # one lower than the card's ultra
        self.assertEqual(rec['settings']['frame_gen'], 'off')
        self.assertEqual(rec['graphics']['texture_pack'], '0')

    def test_texture_pack_only_when_installed_and_by_memory(self):
        rec, _ = run(RTX4090, 144, (3840, 2160), m(60, 59, 50))
        self.assertNotIn('texture_pack', rec['graphics'])
        packs = [(1, 'OWL AI pack - Balanced', 'balanced'), (2, 'OWL AI pack - Best', 'best'), (3, 'my pack', None)]
        rec, _ = run(RTX4090, 144, (3840, 2160), m(60, 59, 50), packs=packs)
        self.assertEqual(rec['graphics']['texture_pack'], '2')
        rec, _ = run(RTX4060, 60, (1920, 1080), m(60, 59, 50), packs=packs, active='2')
        self.assertEqual(rec['graphics']['texture_pack'], '1')  # 8 GB: Balanced, not Best
        self.assertTrue(any('turned off' in line['text'] for line in rec['lines']))
        rec, _ = run(RTX4060, 165, (1920, 1080), m(60, 59, 50), packs=packs, active='2')
        self.assertEqual(rec['settings']['frame_gen'], 'dlss')
        self.assertEqual(rec['graphics']['texture_pack'], '0')  # frame generation's 1.5 GB off first: none left

    def test_installed_packs_count_as_the_game_does(self):
        root = Path(core.USER_DIR) / 'texpack'
        for name in ('OWL AI pack - Quick', 'b-other', 'OWL AI pack - Best'):
            (root / name).mkdir(parents=True)
            (root / name / 'index.txt').write_text('', encoding='utf-8')
        (root / 'no-index').mkdir()
        found = kt.installed_packs(core)
        self.assertEqual(found, [(1, 'OWL AI pack - Best', 'best'), (2, 'OWL AI pack - Quick', 'quick'),
                                 (3, 'b-other', None)])
        import kzsf_texpack
        self.assertEqual(kzsf_texpack.pack_index(core, 'OWL AI pack - Quick'), 2)

    def test_rules_only_and_written_keys(self):
        rec, _ = run(RTX3060, 144, (1920, 1080), None)
        self.assertIsNone(rec['expect'])
        self.assertEqual(rec['lines'][0]['rule'], 'upscaler')
        for case in [(RTX4090, 144, (3840, 2160), m(60, 59, 50)), (GTX1060, 60, (1920, 1080), m(38, 29, 98)),
                     (RX9070, 144, (3840, 2160), m(60, 55, 80, 2)), (RX6600, 144, (1920, 1080), m(55, 47, 60))]:
            rec, _ = run(*case)
            self.assertLessEqual(set(rec['settings']), {'res_method', 'upscale_quality', 'frame_gen',
                                                        'frame_gen_multiplier', 'base_fps'})
            self.assertLessEqual(set(rec['graphics']) - set(core.GRAPHICS_DEFAULTS), {'texture_pack'})
            self.assertNotIn('vram_budget', rec['graphics'])  # a budget the player chose stays
            self.assertTrue(kt.summary_text(core, rec))

    def test_every_rule_line_names_a_rule_with_evidence(self):
        rec, _ = run(RTX4060, 165, (2560, 1440), m(52, 44, 97), packs=[(1, 'OWL AI pack - Quick', 'quick')])
        for line in rec['lines']:
            if line['kind'] != 'measured':
                self.assertIn(line['rule'], kt.RULES)


class Script:
    """A game that writes game.log lines at given seconds; the runner's clock and sleep drive it."""

    def __init__(self, events, dies_at=None):
        self.events, self.now, self.dies_at = events, 0.0, dies_at
        self.started = self.stopped = False
        self.stop_flag = False

    def clock(self):
        return self.now

    def sleep(self, s):
        self.now += max(s, 0.01)

    def start(self, user, setup):
        self.started = True
        self.user = user
        return True

    def lines(self):
        return [line for t, line in self.events if t <= self.now]

    def alive(self):
        return not self.stopped and (self.dies_at is None or self.now < self.dies_at)

    def exit_code(self):
        return 3 if self.dies_at is not None and self.now >= self.dies_at else None

    def stop_requested(self):
        return self.stop_flag

    def stop(self):
        self.stopped = True


def botzone_log(play_ms=17.0, p99=21.0, kicked=False):
    ev = [(5, 'Overlay: menu ready'), (25, 'Botzone auto: on (GOW3_BOTZONE_AUTO, test runs): tiles 6, 11 bots'),
          (40, 'OWL menu: game opened warzone/botzone.gum'), (60, 'Botzone auto: map levels.multi_player.mp_06'),
          (75, 'OWL menu: game opened warzone/spawnselect.gum'), (76, pacing(17, 20, draws=40))]
    t = 80
    while t < 200:
        ev.append((t, pacing(play_ms, p99, draws=2500)))
        ev.append((t, 'GPU busy: 9.00 ms per frame (52% of 5.0 s, 290 frames, 900 submissions)'))
        t += 5
    ev.append((120, pacing(17, 20, draws=30)))  # a respawn menu window: not counted
    if kicked:
        ev.append((130, 'OWL menu: game opened warzone/inactivity.gum'))
    return ev


class QuickRunnerTests(Base):
    def runner(self, driver):
        settings, graphics = core.load_launcher(), core.load_graphics()
        setup = kt.test_setup(core, kt.pc(core, RTX4060, hz=144, desktop=(1920, 1080)), settings)
        steps = []
        r = kt.QuickRunner(core, driver, setup, settings, graphics, steps.append, driver.sleep, driver.clock)
        return r, steps

    def test_measures_60_s_of_play_only(self):
        driver = Script(botzone_log())
        r, steps = self.runner(driver)
        result = r.run()
        self.assertIsNone(result['failure'])
        self.assertEqual(result['map'], 'mp_06')
        self.assertAlmostEqual(result['measure']['fps'], 1000 / 17, delta=0.5)
        self.assertEqual(result['measure']['gpu_busy'], 52)
        self.assertEqual(steps, ['step_start', 'step_menu', 'step_load', 'step_measure', 'step_stop'])
        self.assertTrue(driver.stopped)
        self.assertFalse(kzsf_bench.sandbox(core).exists())  # the sandbox is gone
        self.assertEqual(core.SETTINGS_FILE.read_bytes(), self.ini_before)  # the player's files: untouched
        self.assertEqual(core.LAUNCHER_FILE.read_bytes(), self.json_before)

    def test_failures(self):
        old = [(5, 'Overlay: menu ready')]
        self.assertEqual(self.runner(Script(old))[0].run()['failure'], 'old_build')
        no_map = botzone_log()[:3]
        self.assertEqual(self.runner(Script(no_map))[0].run()['failure'], 'missed')
        self.assertEqual(self.runner(Script(botzone_log(), dies_at=100))[0].run()['failure'], 'closed')
        self.assertEqual(self.runner(Script(botzone_log(kicked=True)))[0].run()['failure'], 'kicked')
        driver = Script(botzone_log())
        driver.stop_flag = True
        self.assertEqual(self.runner(driver)[0].run()['failure'], 'stopped')

    def test_waits_through_a_first_start_shader_warm_up(self):
        warm = [(t, f'Pipeline warm-up: {t} s, 100 read, 90 built, 10 queued') for t in range(10, 400, 5)]
        warm.insert(1, (12, 'Pipeline binary cache: 1 hits, 255 compiled, 0 rejected, 250 saved, 0 cache errors'))
        late = [(t + 400, line) for t, line in botzone_log()]  # the menu only after 400 s of warm-up
        driver = Script(warm + late)
        r, steps = self.runner(driver)
        result = r.run()
        self.assertIsNone(result['failure'])
        self.assertEqual(steps[:3], ['step_start', 'step_shaders', 'step_menu'])
        # Warm-up that stops printing and no menu: old build after START_TIMEOUT of quiet, not after the cap.
        driver = Script([(t, line) for t, line in warm if t < 60])
        r, _ = self.runner(driver)
        self.assertEqual(r.run()['failure'], 'old_build')
        self.assertLess(driver.now, 60 + kt.START_TIMEOUT + 5)
        # A warm cache prints warm-up lines with nothing built: no "first start" step for the player.
        cached = [(10, 'Shader warm-up seed: this cache was seeded already'),
                  (15, 'Pipeline binary cache: 256 hits, 0 compiled, 0 rejected, 0 saved, 0 cache errors'),
                  (16, 'Pipeline warm-up: 5 s, 268 read, 266 built, 0 queued')]
        r, steps = self.runner(Script(cached + [(t + 20, line) for t, line in botzone_log()]))
        self.assertIsNone(r.run()['failure'])
        self.assertNotIn('step_shaders', steps)

    def test_the_sandbox_starts_with_the_tested_quality(self):
        from graphics_options import write_keys
        write_keys(core.SETTINGS_FILE, {'upscale_quality': 'native'})  # the player's, also in settings.ini
        settings = core.load_launcher()
        setup = {'settings': {'res_method': 'dlss', 'upscale_quality': 'full'}, 'graphics': {'render_resolution': '4K'}}
        user = kzsf_bench.prepare(core, settings, core.load_graphics(), setup)
        try:
            with mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'), \
                    mock.patch.object(core, 'LAUNCHER_FILE', user / 'launcher.json'):
                self.assertEqual(core.load_launcher()['upscale_quality'], 'full')
                self.assertEqual(core.load_graphics()['render_resolution'], '4K')
        finally:
            kzsf_bench.clean(core)
        self.assertEqual(read_ini(core.SETTINGS_FILE).get('upscale_quality'), 'native')  # the player's file: kept

    def test_driver_starts_botzone_without_presses(self):
        driver = kt.BotzoneDriver(core)
        user = kzsf_bench.sandbox(core)
        (user / 'logs' / 'run1').mkdir(parents=True)
        with mock.patch.object(kt.subprocess, 'Popen') as popen, \
                mock.patch.object(kt.Path, 'iterdir', autospec=True,
                                  side_effect=[iter([]), iter([user / 'logs' / 'run1'])]):
            popen.return_value.poll.return_value = None
            self.assertTrue(driver.start(user, {}))
        env = popen.call_args.kwargs['env']
        self.assertEqual(env['GOW3_BOTZONE_AUTO'], str(kt.TILE))
        self.assertEqual(env['GOW3_GUM_TRACE'], '1')
        self.assertEqual(env['KZSF_USER_DIR'], str(user))
        self.assertNotIn('GOW3_PAD_FILE', env)
        self.assertTrue(driver.press('cross'))  # never presses: nothing to fail on focus


class WizardTests(Base):
    def entry(self, fps=58.0, gpu=RTX4060[0], owl='1.4.0', minute=0, applied=False):
        the_pc = kt.pc(core, (gpu, 8188), hz=144, desktop=(1920, 1080))
        setup = kt.test_setup(core, the_pc, {})
        result = {'setup': setup, 'measure': m(fps, fps - 6, 80), 'failure': None, 'map': 'mp_06', 'deaths': 0}
        rec = kt.recommend(core, the_pc, {}, result['measure'], (), '0', setup)
        import datetime
        with mock.patch.object(core, 'OWL_VERSION', owl):
            e = kw.make_entry(core, the_pc, {'cpu': 'AMD Ryzen 7 5800X3D', 'windows': 'Windows 11',
                                             'driver': '591.44'}, result, rec,
                              datetime.datetime(2026, 12, 25, 14, minute))
        kw.save(core, e)
        return e

    def test_first_start(self):
        self.assertEqual(kw.first_start({}, False), (True, {'wizard_done': False}))
        self.assertEqual(kw.first_start({}, True), (False, {'wizard_done': True}))  # an existing player
        self.assertEqual(kw.first_start({'wizard_done': False}, True), (True, {}))
        self.assertEqual(kw.first_start({'wizard_done': True}, False), (False, {}))
        with mock.patch.dict(os.environ, {'KZSF_NO_DIALOGS': '1'}):
            self.assertEqual(kw.first_start({}, False), (False, {}))

    def test_history_files_newest_first_never_overwritten(self):
        a = self.entry(50, minute=1)
        b = self.entry(60, minute=2)
        c = self.entry(61, minute=2)  # same second: its own file
        files = sorted(p.name for p in kw.folder(core).glob('*.json'))
        self.assertEqual(len(files), 3)
        self.assertEqual(c['file'], '20261225-140200-2.json')
        (kw.folder(core) / '20261231-000000.json').write_text('{broken', encoding='utf-8')
        found = kw.history(core)
        self.assertEqual([e['file'] for e in found], [c['file'], b['file'], a['file']])
        self.assertTrue(kw.mark_applied(core, b))
        self.assertTrue(json.loads((kw.folder(core) / b['file']).read_text(encoding='utf-8'))['applied'])

    def test_changes_and_summary(self):
        old = self.entry(45, gpu='NVIDIA GeForce RTX 3060', owl='1.3.0', minute=1)
        new = self.entry(61, minute=2)
        what = kw.changes(new, old)
        self.assertIn('OWL 1.3.0 → 1.4.0', what)
        self.assertTrue(any('RTX 3060' in w and 'RTX 4060' in w for w in what))
        text = kw.summary_text(new, old)
        self.assertIn('60-second test', text)
        self.assertIn('Since the test before', text)
        self.assertIn('Offline Botzone tile 6 (mp_06)', text)
        with mock.patch('kzsf_report.user_names', return_value=['janalex']):
            e = dict(new, cpu=r'C:\Users\janalex\cpu')
            self.assertNotIn('janalex', kw.summary_text(e))

    def test_steps(self):
        steps = kw.steps(core, {'game_dir': 'E:\\Game'}, True, {'level': 'warn', 'summary': 'Problems: 0 · warnings: 1'},
                         144, None)
        self.assertEqual([s['id'] for s in steps], ['folder', 'check', 'test', 'result', 'done'])
        self.assertEqual(steps[0]['state'], 'ok')
        self.assertEqual(steps[1]['state'], 'warn')
        self.assertIn('144 Hz', steps[2]['text'])
        self.assertEqual(kw.steps(core, {}, False, None, None)[0]['state'], 'todo')
        self.assertIn('needs the game folder', kw.steps(core, {}, False, None, None)[2]['text'])
        rules_only = {'kind': 'rules', 'failure': None}
        self.assertEqual(kw.steps(core, {}, True, None, 60, rules_only)[2]['state'], 'todo')  # skipped: not done
        self.assertEqual(kw.steps(core, {}, True, None, 60, {'kind': 'test', 'failure': None})[2]['state'], 'ok')


class TextTests(unittest.TestCase):
    def test_english_and_spanish_have_the_same_keys_and_values(self):
        for module in (kt, kw, kzsf_keep):
            en, es = module.TEXTS['en'], module.TEXTS['es']
            self.assertEqual(set(en), set(es), module.__name__)
            for key in en:
                self.assertEqual(set(re.findall(r'{(\w+)}', en[key])), set(re.findall(r'{(\w+)}', es[key])),
                                 (module.__name__, key))


# -- issue #18: the 3D scene size against the video memory -------------------------------------------

import kzsf_health  # noqa: E402
import kzsf_vram  # noqa: E402

EIGHT_GB = 8144  # an RX 9060 XT's device-local heap


class SceneMemoryTests(Base):
    def test_scene_of_matches_what_a_start_passes(self):
        for method in core.RES_METHODS:
            for res in core.RENDER_RESOLUTIONS:
                for quality in core.UPSCALE_QUALITIES:
                    env = core.game_env({**core.LAUNCHER_DEFAULTS, 'res_method': method, 'upscale_quality': quality},
                                        {**core.GRAPHICS_DEFAULTS, 'render_resolution': res}, False)
                    want = env.get('GOW3_RENDER_RES')
                    if want and res not in ('native', '720p'):
                        self.assertEqual(kzsf_vram.scene_of(res, quality, core.PORT_OUTPUTS, core.UPSCALE_RENDER), want,
                                         (method, res, quality))

    def test_native_4k_on_8_gb_is_greyed_with_a_plain_reason(self):
        state = kzsf_vram.scene_state('3840x2160', EIGHT_GB, 'detected')
        self.assertTrue(state['off'])
        self.assertIn('native 4K (3840 × 2160) scene needs more than 8 GB', state['why'])
        self.assertIn('Pick 1440p or lower', state['why'])
        self.assertIn('presupuesto', kzsf_vram.scene_state('3840x2160', EIGHT_GB, 'chosen', 'es')['why'])
        self.assertTrue(kzsf_vram.scene_state('3200x1800', EIGHT_GB, 'detected')['off'])
        self.assertTrue(kzsf_vram.scene_state('3840x2160', EIGHT_GB, 'detected', override=True)['warn'])
        for fits in ('2560x1440', '1920x1080', '3440x1440'):  # 1440p is the advice for 8 GB (ultrawide 1440p too)
            self.assertFalse(kzsf_vram.scene_state(fits, EIGHT_GB, 'detected')['warn'], fits)
        self.assertEqual(kzsf_vram.scene_state('3840x2160', 10240, 'detected')['kind'], 'tight')
        self.assertFalse(kzsf_vram.scene_state('3840x2160', 16384, 'detected')['warn'])
        self.assertFalse(kzsf_vram.scene_state('3840x2160', None, 'shared')['warn'])

    def vram(self, mb):
        return {'mb': mb, 'source': 'detected', 'override': False, 'choices': [2048, 4096, 8192],
                'labels': ['Auto', '2', '4', '8'], 'line': '', 'info': {'kind': 'dedicated', 'mb': mb, 'name': 'x'},
                'tier': ''}

    def items(self, api):
        found = {}
        for page in api._pages():
            for section in page.get('sections', []):
                for item in section.get('items', []):
                    if item.get('key') in ('render_resolution', 'upscale_quality'):
                        found[item['key']] = item
        return found

    def test_the_pages_grey_the_pair_that_does_not_fit(self):
        api = kzsf_web.Api(core)
        api._graphics['render_resolution'] = '4K'
        api._settings['upscale_quality'] = 'full'
        api._settings['ultrawide'] = 'off'
        with mock.patch.object(kzsf_web.Api, '_vram_context', lambda self, wait=3.0: SceneMemoryTests.vram(self, EIGHT_GB)):
            items = self.items(api)
            quality = {o[0]: o[2] for o in items['upscale_quality']['options']}
            self.assertTrue(quality['full'].get('off'))
            self.assertEqual(quality['quality'], {})  # 4K output with a 1080p scene: fine
            self.assertIn('native 4K', quality['full']['why'])  # the page prints the current choice's reason
            self.assertIn('greyed out', items['upscale_quality']['vram_note'])
            res = {o[0]: o[2] for o in items['render_resolution']['options']}
            self.assertTrue(res['4K'].get('off'))
            self.assertFalse(res['1440p'].get('off'))
            self.assertIn('needs more than 8 GB', res['4K']['why'])
            # At Quality the 4K output is free again, and a change draws the pages again.
            r = api.set('upscale_quality', 'quality')
            self.assertIn('pages', r)
            items = self.items(api)
            self.assertFalse({o[0]: o[2] for o in items['render_resolution']['options']}['4K'].get('off'))
            self.assertNotIn('native 4K', str(items['render_resolution']['options']))
        with mock.patch.object(kzsf_web.Api, '_vram_context', lambda self, wait=3.0: SceneMemoryTests.vram(self, None)):
            api._settings['upscale_quality'] = 'full'
            items = self.items(api)
            self.assertFalse(any(o[2:] and o[2] for o in items['upscale_quality']['options']))  # unknown memory: nothing


# -- the previous version ---------------------------------------------------------------------------

class KeepBase(Base):
    def setUp(self):
        super().setUp()
        self.port = self.root / 'port'
        (self.port / 'bin').mkdir(parents=True)
        (self.port / 'bin' / 'game.exe').write_bytes(b'old game' * 100)
        (self.port / 'Killzone Shadow Fall OWL.exe').write_bytes(b'old launcher')
        user = self.port / 'user'
        user.mkdir()
        for p in mock.patch.object(core, 'PORT_DIR', self.port), mock.patch.object(core, 'USER_DIR', user), \
                mock.patch.object(core, 'UPDATE_DIR', user / 'update'), \
                mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'), \
                mock.patch.object(core, 'LAUNCHER_FILE', user / 'launcher.json'):
            p.start()
            self.addCleanup(p.stop)
        (user / 'launcher.json').write_text('{"res_method": "dlss"}', encoding='utf-8')
        (user / 'settings.ini').write_text('fps_limit=45\nadaptive_trigger_style=model\n', encoding='utf-8')
        (user / 'ps4' / 'savedata').mkdir(parents=True)
        (user / 'ps4' / 'savedata' / 'save.bin').write_bytes(b'save')


def run_cmd(script):
    """Runs a generated .cmd without its `start` lines: the restart would start the fake launcher .exe, which
    Windows answers with the 'Unsupported 16-Bit Application' dialog (nothing may open on the screen)."""
    quiet = no_windows.without_start(script)
    assert not any(no_windows.START.match(line) for line in quiet.read_text(encoding='utf-8').splitlines())
    subprocess.run(['cmd.exe', '/c', str(quiet)], capture_output=True, timeout=120, stdin=subprocess.DEVNULL,
                   creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))


GONE_PID = 4194300  # no such process: the scripts' wait loop ends at once


class KeepTests(KeepBase):
    def test_port_size_leaves_out_user(self):
        self.assertEqual(kzsf_keep.port_size(self.port), 800 + len(b'old launcher'))

    def test_plan_update_by_free_space(self):
        with mock.patch.object(core, 'OWL_VERSION', '1.3.0'):
            plan = kzsf_keep.plan_update(core, 180_000_000, free=50 << 30)
            self.assertTrue(plan['keep'])
            self.assertIn('is kept', plan['text'])
            plan = kzsf_keep.plan_update(core, 180_000_000, free=1 << 30)
            self.assertFalse(plan['keep'])
            self.assertIn('goes ahead as before', plan['text'])

    def test_install_script_without_keep_is_unchanged(self):
        work = self.root / 'w'
        work.mkdir()
        script = kzsf_update.install_script(self.root / 'new', self.port, 1, 'L.exe', work).read_text(encoding='utf-8')
        self.assertNotIn(':restart', script)
        self.assertNotIn('kept', script)

    def test_kept_only_whole_and_older(self):
        base = kzsf_keep.root(core)
        for version, whole in (('1.2.0', True), ('1.3.0', True), ('1.3.1', False), ('1.4.0', True)):
            (base / f'OWL-{version}' / 'files').mkdir(parents=True)
            if whole:
                (base / f'OWL-{version}' / 'kept.json').write_text(json.dumps({'version': version, 'size': 5}),
                                                                   encoding='utf-8')
        with mock.patch.object(core, 'OWL_VERSION', '1.4.0'):
            self.assertEqual([e['version'] for e in kzsf_keep.kept(core)], ['1.3.0', '1.2.0'])

    @unittest.skipUnless(os.name == 'nt', 'runs the .cmd scripts with robocopy')
    def test_update_keeps_then_go_back_puts_it_back(self):
        new = self.root / 'new'
        (new / 'bin').mkdir(parents=True)
        (new / 'bin' / 'game.exe').write_bytes(b'new game')
        (new / 'bin' / 'added.dll').write_bytes(b'new file')
        (new / 'Killzone Shadow Fall OWL.exe').write_bytes(b'new launcher')
        with mock.patch.object(core, 'OWL_VERSION', '1.3.0'):
            older = kzsf_keep.folder(core, '1.2.0')
            (older / 'files').mkdir(parents=True)
            (older / 'kept.json').write_text('{"version": "1.2.0"}', encoding='utf-8')
            keep = kzsf_keep.prepare_keep(core, kzsf_keep.port_size(self.port))
            core.UPDATE_DIR.mkdir(parents=True, exist_ok=True)
            script = kzsf_update.install_script(new, self.port, GONE_PID, 'Killzone Shadow Fall OWL.exe',
                                                core.UPDATE_DIR, keep=keep)
            text = script.read_text(encoding='utf-8')
            self.assertLess(text.index(str(keep['files'])), text.index(f'"{new}"'))  # kept before the update
            self.assertNotRegex(text, r'\(echo')  # no ( ... ) blocks: a ")" in a folder name would break them
            run_cmd(script)
        self.assertEqual((self.port / 'bin' / 'game.exe').read_bytes(), b'new game')
        self.assertFalse(kzsf_update.failed_update(core.UPDATE_DIR))
        self.assertEqual((keep['files'] / 'bin' / 'game.exe').read_bytes(), b'old game' * 100)
        self.assertFalse((keep['files'] / 'user').exists())
        self.assertFalse(older.exists())  # only one earlier version is kept
        self.assertEqual((self.port / 'user' / 'ps4' / 'savedata' / 'save.bin').read_bytes(), b'save')
        # Now 1.4.0 runs and goes back to the kept 1.3.0 with the settings from before the update.
        (self.port / 'user' / 'launcher.json').write_text('{"res_method": "xess", "new_key": 1}', encoding='utf-8')
        with mock.patch.object(core, 'OWL_VERSION', '1.4.0'):
            entry = kzsf_keep.newest_kept(core)
            self.assertEqual(entry['version'], '1.3.0')
            self.assertTrue(entry['settings'])
            plan = kzsf_keep.plan_back(core, entry, free=50 << 30)
            self.assertEqual(plan['settings_choice'], ['kept', 'today'])
            prep = kzsf_keep.prepare_back(core, entry, 'kept')
            script = kzsf_keep.back_script(core, entry, prep, GONE_PID, 'Killzone Shadow Fall OWL.exe')
            self.assertNotRegex(script.read_text(encoding='utf-8'), r'\(echo')
            run_cmd(script)
        self.assertEqual((self.port / 'bin' / 'game.exe').read_bytes(), b'old game' * 100)
        self.assertEqual((self.port / 'Killzone Shadow Fall OWL.exe').read_bytes(), b'old launcher')
        self.assertEqual(json.loads((self.port / 'user' / 'launcher.json').read_text(encoding='utf-8')),
                         {'res_method': 'dlss'})
        self.assertIn('xess', (self.port / 'user' / 'launcher.json.owl-1.4.0.bak').read_text(encoding='utf-8'))
        self.assertEqual((self.port / 'user' / 'ps4' / 'savedata' / 'save.bin').read_bytes(), b'save')
        self.assertFalse((kzsf_keep.root(core) / 'OWL-1.4.0.undo').exists())
        self.assertEqual(kzsf_keep.failed_back(core), '')

    def test_today_settings_are_mapped_for_an_older_version(self):
        launcher, ini = kzsf_keep.safe_settings('1.3.0', '{"a": 1}', 'fps_limit=45\nadaptive_trigger_style=model\n'
                                                                     'fps_limit_x=45\n')
        self.assertEqual(ini, 'fps_limit=60\nadaptive_trigger_style=weapon\nfps_limit_x=45\n')
        self.assertEqual(json.loads(launcher), {'a': 1})
        entry = {'version': '1.3.0', 'folder': kzsf_keep.folder(core, '1.3.0'), 'settings': False}
        entry['folder'].mkdir(parents=True)
        with mock.patch.object(core, 'OWL_VERSION', '1.4.0'):
            prep = kzsf_keep.prepare_back(core, entry, 'today')
        self.assertIn('fps_limit=60', (prep['apply'] / 'settings.ini').read_text(encoding='utf-8'))

    def test_previous_release(self):
        def rel(tag, digest='', body='', draft=False):
            return {'tag_name': tag, 'draft': draft, 'body': body, 'html_url': 'page',
                    'assets': [{'name': f'KillzoneShadowFall-OWL-{tag[1:]}-windows.zip', 'size': 10,
                                'browser_download_url': 'url', 'digest': digest}]}
        releases = [rel('v1.4.0'), rel('v1.3.1', draft=True), rel('v1.2.0'), rel('v1.3.0', 'sha256:' + 'a' * 64)]
        found = kzsf_keep.previous_release(releases, '1.4.0')
        self.assertEqual(found['version'], '1.3.0')
        self.assertEqual(found['sha256'], 'mismatch')  # not the 1.3.0 zip this launcher knows: never used
        found = kzsf_keep.previous_release([rel('v1.3.0', 'sha256:' + kzsf_keep.KNOWN['1.3.0']['sha256'])], '1.4.0')
        self.assertEqual(found['sha256'], kzsf_keep.KNOWN['1.3.0']['sha256'])
        found = kzsf_keep.previous_release([rel('v1.3.5', body='SHA-256 of the zip: `' + 'b' * 64 + '`')], '1.4.0')
        self.assertEqual(found['sha256'], 'b' * 64)
        self.assertEqual(kzsf_keep.previous_release([rel('v1.3.5')], '1.4.0')['sha256'], '')
        self.assertIsNone(kzsf_keep.previous_release([rel('v1.4.0')], '1.4.0'))

    def test_fetch_checks_and_keeps(self):
        payload = self.root / 'release.zip'
        payload.write_bytes(b'zip bytes')
        import hashlib
        good = {'version': '1.3.0', 'name': 'x.zip', 'size': 9, 'sha256': hashlib.sha256(b'zip bytes').hexdigest()}

        def download(release, folder, progress):
            progress(9, 9)
            shutil.copyfile(payload, Path(folder) / 'x.zip')
            return Path(folder) / 'x.zip'

        def extract(archive, folder, exe):
            (Path(folder) / 'OWL' / 'bin').mkdir(parents=True)
            (Path(folder) / 'OWL' / exe).write_bytes(b'launcher 1.3')
            return Path(folder) / 'OWL'
        with mock.patch.object(core, 'OWL_VERSION', '1.4.0'):
            entry = kzsf_keep.fetch(core, good, download, extract)
            self.assertEqual(entry['source'], 'download')
            self.assertFalse(entry['settings'])
            self.assertTrue((entry['folder'] / 'files' / 'Killzone Shadow Fall OWL.exe').is_file())
            with self.assertRaises(kzsf_keep.FetchError) as bad:
                kzsf_keep.fetch(core, {**good, 'version': '1.2.9', 'sha256': 'c' * 64}, download, extract)
            self.assertEqual(bad.exception.key, 'fetch_bad')
            self.assertFalse(kzsf_keep.folder(core, '1.2.9').exists())
            self.assertFalse((kzsf_keep.root(core) / 'download').exists())
            text = kzsf_keep.tr(core, bad.exception.key, **bad.exception.values)
            self.assertIn('1.2.9', text)
            self.assertIn('deleted', text)
            self.assertIn('Nothing was changed', text)
            with self.assertRaises(kzsf_keep.FetchError) as unknown:
                kzsf_keep.fetch(core, {**good, 'sha256': 'mismatch'}, download, extract)
            self.assertEqual(unknown.exception.key, 'check_unknown')
            good = {**good, 'url': 'https://github.com/x/y/releases/download/v1.3.0/a.zip'}
            confirm = kzsf_keep.fetch_text(core, {**good, 'sha256': 'mismatch'})
            self.assertIn('will not download', confirm)
            self.assertNotIn('only check the size', confirm)
            self.assertIn('deletes it and changes nothing', kzsf_keep.fetch_text(core, good))

    def test_the_published_1_3_0_zip_is_pinned(self):
        # The zip Jan published on 2026-12-24 (coordinator, 2026-12-25).
        self.assertEqual(kzsf_keep.KNOWN['1.3.0']['sha256'],
                         '3451fd41ab997c05d43f49b353b9f3af7d0b1ae6190bd661b9396f23cbdb809c')

    def test_the_published_1_4_0_zip_is_pinned(self):
        # The zip Jan published on 2026-12-29: README and docs/release-notes/OWL-1.4.0.md give the same values.
        self.assertEqual(kzsf_keep.KNOWN['1.4.0'], {'name': 'KillzoneShadowFall-OWL-1.4.0-windows.zip', 'size': 184761178,
                         'sha256': 'deeec5cd1e9f998bb1f2c8a4a16f5a5836fc752a4ee37272ce94deb8d6448116'})
        notes = (ROOT / 'docs' / 'release-notes' / 'OWL-1.4.0.md').read_text(encoding='utf-8')
        self.assertIn('184,761,178 bytes', notes)
        self.assertIn(kzsf_keep.KNOWN['1.4.0']['sha256'], notes)

    def test_item_and_note(self):
        with mock.patch.object(core, 'OWL_VERSION', '1.4.0'):
            self.assertEqual(kzsf_keep.item(core)['state'], 'none')
            self.assertEqual(kzsf_keep.item(core, '1.3.0')['state'], 'fetch')
            folder = kzsf_keep.folder(core, '1.3.0')
            (folder / 'files').mkdir(parents=True)
            (folder / 'kept.json').write_text('{"version": "1.3.0", "size": 1048576, "source": "update"}',
                                              encoding='utf-8')
            info = kzsf_keep.item(core)
            self.assertEqual(info['label'], 'Go back to OWL 1.3.0')
            self.assertIn('1.0 MB', info['help'])
            self.assertIn('go back to 1.3.0', kzsf_keep.update_note(core, {})['text'])
            self.assertIsNone(kzsf_keep.update_note(core, {'kept_note_seen': '1.4.0'}))


class PageTests(KeepBase):
    def test_state_pages_and_script(self):
        api = kzsf_web.Api(core)
        with mock.patch.object(core, 'UPDATES_ENABLED', True):  # the Windows launcher's page
            state = api.get_state()
        self.assertIn('wave2', state)
        advanced = next(p for p in state['pages'] if p['id'] == 'advanced')
        ids = [i.get('id') for s in advanced['sections'] for i in s['items']]
        self.assertIn('wizard', ids)
        self.assertIn('tune_results', ids)
        self.assertIn('go_back', ids)
        self.assertLess(ids.index('go_back'), ids.index('rollback'))  # one "Previous version" section
        html = kzsf_web.page_html()
        for name in ('function owlWizard', 'function owlTuneResults', 'function owlGoBack', 'function owlWave2Event'):
            self.assertIn(name, html)
        app = (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8')
        for hook in ("case 'wizard'", "case 'go_back'", "case 'wave2'", 'owlWave2Start()'):
            self.assertIn(hook, app)

    def test_skip_apply_and_undo(self):
        api = kzsf_web.Api(core)
        before_json = core.LAUNCHER_FILE.read_bytes()
        before_ini = dict(read_ini(core.SETTINGS_FILE))
        view = api.tune_skip()
        self.assertEqual(view['last']['kind'], 'rules')
        self.assertEqual(core.LAUNCHER_FILE.read_bytes(), before_json)  # nothing changes before "Use"
        r = api.tune_apply(view['last']['file'])
        self.assertNotIn('error', r)
        self.assertTrue(core.load_launcher()['wizard_done'])
        self.assertTrue(kw.history(core)[0]['applied'])
        self.assertTrue(r['undo'])
        r = api.tune_undo()
        self.assertTrue(r['ok'])
        after = dict(read_ini(core.SETTINGS_FILE))
        self.assertEqual({k: after.get(k) for k in before_ini}, before_ini)
        self.assertEqual(json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8'))['res_method'], 'dlss')

    def test_run_in_the_background(self):
        api = kzsf_web.Api(core)
        events = []
        api._emit = lambda kind, data: events.append((kind, data))

        class FakeRunner:
            def __init__(self, core_, driver, setup, settings, graphics, progress):
                self.setup, self.progress = setup, progress

            def run(self):
                self.progress('step_measure')
                return {'setup': self.setup, 'measure': m(55, 48, 96), 'failure': None, 'map': 'mp_06', 'deaths': 1}
        self.assertIn('error', api.tune_run())  # no game folder: no test
        with mock.patch.object(kt, 'QuickRunner', FakeRunner), mock.patch.dict(os.environ, {'KZSF_TUNE': '1'}), \
                mock.patch.object(api, '_w2_game_ok', return_value=True):
            self.assertTrue(api.wizard_view()['can_test'])
            self.assertTrue(api.tune_run()['started'])
            api._w2_thread.join(10)
        self.assertEqual(events[0][1]['kind'], 'tune')
        end = events[-1][1]
        self.assertFalse(end['running'])
        self.assertIsNone(end['error'])
        self.assertEqual(end['view']['last']['measure']['fps'], 55)
        with mock.patch.dict(os.environ, {'KZSF_TUNE': '0'}):
            self.assertIn('error', api.tune_run())

    def test_update_keeps_when_there_is_room(self):
        api = kzsf_web.Api(core)
        with mock.patch.object(core, 'OWL_VERSION', '1.3.0'), \
                mock.patch.object(kzsf_keep, 'free_bytes', return_value=50 << 30):
            keep, text = api._w2_keep_for_update({'size': 1000})
            self.assertIsNotNone(keep)
            self.assertTrue((keep['target'] / 'settings' / 'launcher.json').is_file())
            self.assertTrue(keep['pending'].is_file())
        with mock.patch.object(core, 'OWL_VERSION', '1.3.0'), \
                mock.patch.object(kzsf_keep, 'free_bytes', return_value=1 << 20):
            keep, text = api._w2_keep_for_update({'size': 1000})
            self.assertIsNone(keep)
            self.assertIn('goes ahead', text)


if __name__ == '__main__':
    unittest.main()
