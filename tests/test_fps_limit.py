from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
from graphics_options import write_keys  # noqa: E402


class FpsLimitTests(unittest.TestCase):
    """The launcher offers every frame rate limit the in-game menu has (gow3_graphics.h FpsLimits)."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        patcher = mock.patch.object(core, 'SETTINGS_FILE', self.root / 'settings.ini')
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_matches_in_game_menu(self):
        self.assertEqual(core.FPS_LIMITS, ('30', '45', '60', '75', '90', '120', '144', '240',
                                           '-1', '-2', '-3', '0'))

    def test_120_chosen_in_game_is_kept(self):
        write_keys(core.SETTINGS_FILE, {'fps_limit': '120'})
        self.assertEqual(core.load_graphics()['fps_limit'], '120')

    def test_120_is_uncapped_like_144(self):
        # Above 60 the game is not vblank paced; the present thread caps the rate.
        self.assertIn('120', core.EXPERIMENTAL_FPS)
        self.assertNotIn('60', core.EXPERIMENTAL_FPS)

    def test_monitor_limits_reach_the_game_as_words(self):
        for value, word in (('-1', 'refresh'), ('-2', 'half'), ('-3', 'under')):
            self.assertIn(value, core.EXPERIMENTAL_FPS)
            graphics = {**core.GRAPHICS_DEFAULTS, 'fps_limit': value}
            env = core.game_env(dict(core.LAUNCHER_DEFAULTS), graphics, False)
            self.assertEqual(env['GOW3_FPS_LIMIT'], word)
            self.assertEqual(env['GOW3_VBLANK_HZ'], '0')

    def test_new_presets_75_and_90_are_kept(self):
        for value in ('45', '75', '90'):
            write_keys(core.SETTINGS_FILE, {'fps_limit': value})
            self.assertEqual(core.load_graphics()['fps_limit'], value)

    def test_30_and_60_stay_vblank_paced(self):
        for value in ('30', '60'):
            self.assertNotIn(value, core.EXPERIMENTAL_FPS)

    def test_unknown_value_falls_back_to_60(self):
        write_keys(core.SETTINGS_FILE, {'fps_limit': '77'})
        self.assertEqual(core.load_graphics()['fps_limit'], '60')


if __name__ == '__main__':
    unittest.main()
