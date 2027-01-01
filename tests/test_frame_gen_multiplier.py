from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import sys
import unittest
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402


class FrameGenMultiplierTests(unittest.TestCase):
    """The "Frames generated" choice (2x / 3x / 4x): offered up to what the graphics card can make."""

    def test_only_geforce_rtx_50_goes_past_2x(self):
        for name, most in (('NVIDIA GeForce RTX 5090', 4), ('NVIDIA GeForce RTX 5080 Laptop GPU', 4),
                           ('NVIDIA GeForce RTX 5060 Ti', 4), ('NVIDIA GeForce RTX 4090', 2),
                           ('NVIDIA GeForce RTX 3070', 2), ('AMD Radeon RX 9070 XT', 2),
                           ('NVIDIA RTX PRO 5000 Blackwell', 2), ('Intel Arc A770', 2), ('', 2)):
            self.assertEqual(core.frame_gen_max((name, 8192)), most, name)

    def test_saved_choice_is_limited_to_the_card(self):
        rtx4090, rtx5080 = ('NVIDIA GeForce RTX 4090', 24576), ('NVIDIA GeForce RTX 5080', 16384)
        self.assertEqual(core.frame_gen_multiplier({'frame_gen_multiplier': '4'}, rtx4090), '2')
        self.assertEqual(core.frame_gen_multiplier({'frame_gen_multiplier': '4'}, rtx5080), '4')
        self.assertEqual(core.frame_gen_multiplier({'frame_gen_multiplier': '3'}, rtx5080), '3')
        self.assertEqual(core.frame_gen_multiplier({'frame_gen_multiplier': 'x'}, rtx5080), '2')
        self.assertEqual(core.frame_gen_multiplier({}, rtx5080), '2')
        self.assertEqual(core.frame_gen_multiplier({'frame_gen_multiplier': '1'}, rtx5080), '2')

    def test_default_is_2x(self):
        self.assertEqual(core.LAUNCHER_DEFAULTS['frame_gen_multiplier'], '2')

    def test_menu_choice_reaches_the_launcher(self):
        from graphics_options import write_keys
        import shutil
        import tempfile
        from pathlib import Path
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        with mock.patch.object(core, 'SETTINGS_FILE', root / 'settings.ini'), \
                mock.patch.object(core, 'LAUNCHER_FILE', root / 'launcher.json'):
            write_keys(core.SETTINGS_FILE, {'upscaling_from_menu': '1', 'frame_gen': 'dlss',
                                            'frame_gen_multiplier': '3'})
            settings = core.load_launcher()
        self.assertEqual((settings['frame_gen'], settings['frame_gen_multiplier']), ('dlss', '3'))

    def test_environment_carries_the_choice(self):
        graphics = {**core.GRAPHICS_DEFAULTS, 'render_resolution': '4K', 'fps_limit': '120'}
        base = {**core.LAUNCHER_DEFAULTS, 'res_method': 'dlss', 'frame_gen': 'dlss', 'upscale_quality': 'full'}
        self.assertEqual(core.game_env({**base, 'frame_gen_multiplier': '4'}, graphics, False)
                         ['GOW3_FRAME_GEN_MULTIPLIER'], '4')
        self.assertEqual(core.game_env({**base, 'frame_gen_multiplier': 'bad'}, graphics, False)
                         ['GOW3_FRAME_GEN_MULTIPLIER'], '2')

    def test_linux_keeps_lsfg_vk_off_while_the_game_generates_frames(self):
        graphics = {**core.GRAPHICS_DEFAULTS, 'render_resolution': '4K', 'fps_limit': '120'}
        base = {**core.LAUNCHER_DEFAULTS, 'res_method': 'upscale', 'upscale_quality': 'full'}
        card = ('AMD Radeon RX 7900 XT (RADV NAVI31)', 20480)
        for windows, frame_gen, expected in ((False, 'fsr3', '1'), (False, 'off', None), (True, 'fsr3', None)):
            with mock.patch.object(core, 'WINDOWS', windows), mock.patch.object(core, 'graphics_card', return_value=card):
                env = core.game_env({**base, 'frame_gen': frame_gen}, graphics, False)
            self.assertEqual(env.get('DISABLE_LSFGVK'), expected, (windows, frame_gen))

    def test_environment_carries_the_owl_version_for_the_game_log(self):
        env = core.game_env(dict(core.LAUNCHER_DEFAULTS), dict(core.GRAPHICS_DEFAULTS), False)
        self.assertEqual(env['KZSF_OWL_VERSION'], f'{core.OWL_VERSION} (KillZoneRecomp)')
        self.assertEqual(core.OWL_VERSION, '1.4.1')


if __name__ == '__main__':
    unittest.main()
