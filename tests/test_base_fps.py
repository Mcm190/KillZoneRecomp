from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_fps as fps  # noqa: E402
import kzsf_undo as undo  # noqa: E402
import kzsf_web  # noqa: E402
from graphics_options import read_ini, write_keys  # noqa: E402

FG = {'frame_gen': 'dlss', 'frame_gen_multiplier': '2'}


def graphics(**values):
    return {**core.GRAPHICS_DEFAULTS, **values}


def env(settings, **graphics_values):
    return core.game_env({**core.LAUNCHER_DEFAULTS, **settings}, graphics(**graphics_values), False)


class BaseFrameRateTests(unittest.TestCase):
    """Graphics → Base frame rate: the game's own rate; OWL's limit counts frames shown (kzsf_fps)."""

    def test_default_keeps_the_display_limit(self):
        self.assertEqual(core.LAUNCHER_DEFAULTS['base_fps'], 'limit')
        self.assertIsNone(fps.shown_limit({}, graphics()))
        e = env({}, fps_limit='144')
        self.assertEqual(e['GOW3_FPS_LIMIT'], '144')
        e = env({}, fps_limit='60')
        self.assertNotIn('GOW3_FPS_LIMIT', e)  # vblank paced as before
        self.assertNotIn('GOW3_VBLANK_HZ', e)

    def test_frame_generation_multiplies_the_base(self):
        for multiplier, limit in (('2', '80'), ('3', '120'), ('4', '160')):
            e = env({**FG, 'frame_gen_multiplier': multiplier, 'base_fps': '40'}, fps_limit='60')
            self.assertEqual(e['GOW3_FPS_LIMIT'], limit)
            self.assertEqual(e['GOW3_VBLANK_HZ'], '0')
        e = env({'frame_gen': 'fsr3', 'frame_gen_multiplier': '4', 'base_fps': '35'}, fps_limit='60')
        self.assertEqual(e['GOW3_FPS_LIMIT'], '70')  # FSR makes one frame, whatever the saved multiplier

    def test_without_frame_generation_the_base_is_the_limit(self):
        e = env({'base_fps': '50'}, fps_limit='144')
        self.assertEqual(e['GOW3_FPS_LIMIT'], '50')
        e = env({**FG, 'base_fps': '50'}, fps_limit='144', render_resolution='720p')
        self.assertEqual(e['GOW3_FPS_LIMIT'], '50')  # 720p patch: no frame generation
        e = env({**FG, 'base_fps': '0'}, fps_limit='60')
        self.assertEqual(e['GOW3_FPS_LIMIT'], '0')

    def test_a_30_or_60_matching_display_keeps_vblank_pacing(self):
        e = env({**FG, 'base_fps': '30'}, fps_limit='60')
        self.assertNotIn('GOW3_FPS_LIMIT', e)
        e = env({**FG, 'base_fps': '30'}, fps_limit='144')
        self.assertEqual(e['GOW3_FPS_LIMIT'], '60')
        self.assertEqual(e['GOW3_VBLANK_HZ'], '0')

    def test_unknown_saved_value_reads_as_limit(self):
        self.assertEqual(fps.base_fps({'base_fps': '37'}), 'limit')
        self.assertIsNone(fps.shown_limit({'base_fps': 'x'}, graphics()))


class SentenceTests(unittest.TestCase):
    def test_game_and_shown(self):
        text = fps.sentence('en', {**FG, 'base_fps': '40'}, graphics(), 144)
        self.assertEqual(text, 'The game runs at 40 FPS, you see 80 (frame generation 2x).')
        text = fps.sentence('en', {**FG, 'frame_gen_multiplier': '3', 'base_fps': '30'}, graphics(), 240)
        self.assertEqual(text, 'The game runs at 30 FPS, you see 90 (frame generation 3x).')

    def test_display_limit_with_frame_generation(self):
        # Limit 60 counts frames shown: the game at 30 (driver.cpp current_limit).
        self.assertEqual(fps.plan(FG, graphics(fps_limit='60'), 144), {'game': 30, 'shown': 60, 'k': 2,
                                                                        'screen_cap': False})
        # Just under refresh on 144 Hz: 138 shown, 69 game frames.
        self.assertEqual(fps.plan(FG, graphics(fps_limit='-3'), 144)['game'], 69)

    def test_screen_caps_frame_generation(self):
        # 75 Hz: (75 - 75*75/3600) / 2 = 36 game frames, whatever the base asks.
        p = fps.plan({**FG, 'base_fps': '60'}, graphics(), 75)
        self.assertEqual((p['game'], p['shown'], p['screen_cap']), (36, 72, True))
        self.assertIn('your 75 Hz screen', fps.sentence('en', {**FG, 'base_fps': '0'}, graphics(), 75))
        # The game plans with at least 60 Hz and never under 30 game frames.
        self.assertEqual(fps.plan({**FG, 'frame_gen_multiplier': '4', 'base_fps': '60'}, graphics(), 50)['game'], 30)

    def test_plain_limits(self):
        self.assertEqual(fps.sentence('en', {}, graphics(fps_limit='90'), 144), 'The game runs at up to 90 FPS.')
        self.assertEqual(fps.sentence('en', {}, graphics(fps_limit='-1'), 75), 'The game runs at up to 75 FPS.')
        self.assertIn('cannot show more than 60', fps.sentence('en', {}, graphics(fps_limit='144'), 60))
        self.assertIn('as fast as your PC', fps.sentence('en', {'base_fps': '0'}, graphics(), None))

    def test_monitor_limits_match_the_game(self):
        self.assertEqual([fps.resolve(v, 144) for v in ('-1', '-2', '-3', '0', '45')], [144, 72, 138, 0, 45])
        self.assertEqual([fps.resolve(v, 120) for v in ('-3',)], [116])
        self.assertEqual(fps.resolve('-1', None), 60)

    def test_spanish_sentences(self):
        # Spanish of its own since 1.4 (before, the sentences fell back to the English).
        self.assertEqual(fps.tr('es', 'base_fps'), 'Frames base del juego')
        self.assertEqual(fps.tr('es', 'fps_fg', game=1, shown=2, k=2),
                         'El juego corre a 1 FPS y ves 2 (generación de frames 2x).')


class MatchMonitorTests(unittest.TestCase):
    """Base frame rate "Match my monitor": refresh / multiplier, through the game's own monitor limit."""

    def test_reaches_the_game_as_refresh(self):
        e = env({**FG, 'base_fps': 'match'}, fps_limit='60')
        self.assertEqual((e['GOW3_FPS_LIMIT'], e['GOW3_VBLANK_HZ']), ('refresh', '0'))
        e = env({'base_fps': 'match'}, fps_limit='60')  # no frame generation: the plain refresh limit
        self.assertEqual(e['GOW3_FPS_LIMIT'], 'refresh')

    def test_numbers_include_the_games_margin(self):
        # 144 Hz, 2x: refresh / 2 = 72, but the game keeps frame generation under (144 - 144^2/3600) / 2 = 69.
        p = fps.plan({**FG, 'base_fps': 'match'}, graphics(), 144)
        self.assertEqual((p['game'], p['shown'], p['screen_cap']), (69, 138, True))
        self.assertEqual(fps.plan({**FG, 'base_fps': 'match'}, graphics(), 75)['game'], 36)
        self.assertIn('The game runs at 69 FPS, you see up to 138: OWL keeps frame generation a little under your '
                      '144 Hz screen', fps.sentence('en', {**FG, 'base_fps': 'match'}, graphics(), 144))
        self.assertEqual(fps.sentence('en', {**FG, 'base_fps': 'match'}, graphics(), 60),
                         'The game runs at 30 FPS, you see up to 60.')
        self.assertEqual(fps.sentence('en', {'base_fps': 'match'}, graphics(), 144), 'The game runs at up to 144 FPS.')

    def test_fixed_multiplier_note(self):
        note = fps.fixed_note('en', {'frame_gen': 'fsr3'}, graphics(), fg_max=4)
        self.assertIn('fixed 2x here (3x and 4x need a GeForce RTX 50)', note)
        self.assertIn('when the game dips, what you see dips with it', note)
        self.assertIn('fixed 2x here', fps.fixed_note('en', FG, graphics(), fg_max=2))
        note = fps.fixed_note('en', {**FG, 'frame_gen_multiplier': '3'}, graphics(), fg_max=4)
        self.assertIn('fixed 3x:', note)
        self.assertIsNone(fps.fixed_note('en', {}, graphics()))
        self.assertIsNone(fps.fixed_note('en', FG, graphics(render_resolution='720p')))


class RefreshTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        fps._cached.clear()
        self.addCleanup(fps._cached.clear)

    def test_windows_never_raises(self):
        rate = fps._windows_refresh()
        self.assertTrue(rate is None or 24 <= rate <= 1000)

    def test_from_the_game_log_when_windows_does_not_say(self):
        run = self.root / '2026-12-24_10-00-00'
        run.mkdir()
        (run / 'game.log').write_text('GPU: vblank follows the display refresh rate, 75 Hz\n', encoding='utf-8')
        (self.root / '2026-12-24_11-00-00').mkdir()  # newer, no game.log
        core_ = mock.Mock(LOGS_DIR=self.root, LANG='en')
        with mock.patch.object(fps, '_windows_refresh', lambda: None):
            view = fps.view(core_, {}, graphics())
        self.assertEqual(view['hz'], 75)
        self.assertEqual(view['refresh'],
                         'Your screen shows up to 75 frames per second; frames above that are not seen.')

    def test_unknown_rate_has_no_screen_line(self):
        core_ = mock.Mock(LOGS_DIR=self.root / 'none', LANG='en')
        with mock.patch.object(fps, '_windows_refresh', lambda: None):
            self.assertIsNone(fps.view(core_, {}, graphics())['refresh'])


class Slow:
    """A game still running after the undo timeout, then closed normally."""

    def wait(self, timeout=None):
        if timeout is not None:
            raise subprocess.TimeoutExpired('game', timeout)
        return 0


class PageAndUndoTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        (self.root / 'logs').mkdir()
        patches = [mock.patch.object(core, 'USER_DIR', self.root), mock.patch.object(core, 'LOGS_DIR', self.root / 'logs'),
                   mock.patch.object(core, 'SETTINGS_FILE', self.root / 'settings.ini'),
                   mock.patch.object(core, 'LAUNCHER_FILE', self.root / 'launcher.json'),
                   mock.patch.object(core, 'LANG', 'en'),
                   mock.patch.object(core, 'graphics_card', lambda: ('NVIDIA GeForce RTX 4060 Laptop GPU', 8188)),
                   mock.patch.object(fps, '_windows_refresh', lambda: 144),
                   mock.patch.dict('os.environ', clear=False)]
        for patcher in patches:
            patcher.start()
            self.addCleanup(patcher.stop)
        fps._cached.clear()
        self.addCleanup(fps._cached.clear)

    def items(self, api, page_id):
        page = next(p for p in api.get_state()['pages'] if p['id'] == page_id)
        return [i for s in page['sections'] for i in s['items']]

    def test_control_sits_after_frame_generation(self):
        api = kzsf_web.Api(core)
        keys = [i.get('key') or i['type'] for i in self.items(api, 'graphics')]
        self.assertLess(keys.index('frame_gen'), keys.index('base_fps'))
        self.assertEqual(keys[keys.index('base_fps') + 1], 'fps_explain')
        base = next(i for i in self.items(api, 'graphics') if i.get('key') == 'base_fps')
        self.assertEqual([o[0] for o in base['options']], list(fps.BASE_FPS))
        self.assertIn('fps_explain', [i['type'] for i in self.items(api, 'display')])

    def test_set_returns_the_new_sentence(self):
        api = kzsf_web.Api(core)
        self.assertEqual(api.get_state()['fps']['hz'], 144)
        api.set('frame_gen', 'dlss')
        self.assertIn('fixed 2x here', api.get_state()['fps']['note'])
        base = next(i for i in self.items(api, 'graphics') if i.get('key') == 'base_fps')
        self.assertEqual(base['options'][1], ['match', 'Match my monitor'])
        r = api.set('base_fps', '45')
        self.assertEqual(r['values']['base_fps'], '45')
        self.assertEqual(r['fps']['text'], 'The game runs at 45 FPS, you see 90 (frame generation 2x).')
        self.assertEqual(json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8'))['base_fps'], '45')
        self.assertEqual(api.set('base_fps', '33')['values']['base_fps'], 'limit')
        r = api.set('fps_limit', '120')  # a graphics key still saves to settings.ini
        self.assertIn('fps', r)
        self.assertEqual(read_ini(core.SETTINGS_FILE)['fps_limit'], '120')
        self.assertEqual(api.set('fov', 110), 110)  # other keys answer as before

    def test_settings_ini_untouched_and_undo_names_it(self):
        write_keys(core.SETTINGS_FILE, {'fps_limit': '60'})
        core.write_launcher_file({'language': 'en'})
        undo.snapshot(core)
        undo.wait(core, Slow())  # reached gameplay: the good copy
        self.assertEqual(undo.changes(core), [])  # an older launcher.json without base_fps: no change
        core.write_launcher_file({'language': 'en', 'base_fps': '40'})
        self.assertEqual(undo.changes(core), [('base_fps', 'limit', '40')])
        self.assertEqual(undo.describe(core, 'base_fps', 'limit', '40'), 'Base frame rate: limit → 40')
        self.assertEqual(read_ini(core.SETTINGS_FILE)['fps_limit'], '60')


class OlderGpuAdviceTests(unittest.TestCase):
    """owl-tools/research/OLDER-GPU-UPSCALE-FG.md items 1, 7, 8: base floor 40, 60 Hz, VRR, the start line."""

    def test_warning_under_40_and_on_60_hz(self):
        self.assertIn('Under 40 FPS', fps.warning('en', {**FG, 'base_fps': '35'}, graphics(), 144))
        self.assertIsNone(fps.warning('en', {**FG, 'base_fps': '45'}, graphics(), 144))
        self.assertIn('Under 40 FPS', fps.warning('en', FG, graphics(fps_limit='60'), 144))  # limit 60 + 2x = 30
        self.assertIn('60 Hz screen', fps.warning('en', {**FG, 'base_fps': 'match'}, graphics(), 60))
        self.assertIsNone(fps.warning('en', {'base_fps': '30'}, graphics(), 60))  # no frame generation

    def test_vrr_advice_with_frame_generation_only(self):
        core_ = mock.Mock(LOGS_DIR=Path(tempfile.gettempdir()) / 'none-owl', LANG='en')
        with mock.patch.object(fps, '_windows_refresh', lambda: 144):
            fps._cached.clear()
            self.assertIn('G-Sync / FreeSync', fps.view(core_, {**FG, 'base_fps': '60'}, graphics())['vrr'])
            self.assertIsNone(fps.view(core_, {}, graphics())['vrr'])
            self.assertIsNone(fps.view(core_, {}, graphics())['warn'])
        fps._cached.clear()

    def test_help_texts(self):
        self.assertIn("Best from 60 real FPS (AMD's advice); under 40", kzsf_web.WEB_TEXTS['en']['frame_gen_help'])
        self.assertIn('under 40 the game', fps.tr('en', 'base_fps_help'))

    def test_frame_generation_stays_off_by_default(self):
        self.assertEqual(core.LAUNCHER_DEFAULTS.get('frame_gen', 'off'), 'off')
        settings = dict(core.LAUNCHER_DEFAULTS)
        core.apply_preset('auto', settings, ('NVIDIA GeForce RTX 4090', 24564))
        self.assertEqual(settings.get('frame_gen', 'off'), 'off')

    def test_start_line(self):
        line = fps.start_line({**FG, 'res_method': 'dlss', 'upscale_quality': 'quality', 'base_fps': 'match'},
                              graphics(reflex='2', vsync='1', present_mode='mailbox'), 144)
        self.assertEqual(line, 'Launcher: start settings: upscaler DLSS quality; frame generation DLSS 2x; shown '
                               'limit 138 (base match, value -1); game frame rate 69; vsync on, present mode mailbox; '
                               'latency Reflex on + boost; screen 144 Hz')
        line = fps.start_line({'res_method': 'upscale', 'upscale_quality': 'native'},
                              graphics(fps_limit='60', anti_lag='1', vsync='0'), None)
        self.assertIn('upscaler none (native 1080p); frame generation off; shown limit 60 (Display limit, value 60)', line)
        self.assertIn('vsync off', line)
        self.assertIn('latency Anti-Lag 2 on; screen unknown Hz', line)
        self.assertIn('upscaler none (the game', fps.start_line({}, graphics(render_resolution='720p'), 60))

    def test_launch_writes_the_start_line(self):
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        with mock.patch.object(core, 'USER_DIR', root), mock.patch.object(core, 'LOGS_DIR', root / 'logs'), \
                mock.patch.object(core, 'SETTINGS_FILE', root / 'settings.ini'), \
                mock.patch.object(core, 'LAUNCHER_FILE', root / 'launcher.json'), \
                mock.patch.object(core.subprocess, 'Popen', mock.Mock(return_value=mock.Mock())), \
                mock.patch.object(core, 'adopt_region_saves', lambda: None), \
                mock.patch.object(fps, '_windows_refresh', lambda: 75):
            fps._cached.clear()
            settings = {**core.LAUNCHER_DEFAULTS, **FG, 'base_fps': '40'}
            _, out, err, run_dir = core.launch_game(settings, graphics(), False)
            out.close()
            err.close()
        fps._cached.clear()
        text = (run_dir / 'game.log').read_text(encoding='utf-8')
        self.assertIn('Launcher: start settings:', text)
        self.assertIn('game frame rate 36', text)  # 75 Hz holds 2x frame generation at 36

if __name__ == '__main__':
    unittest.main()
