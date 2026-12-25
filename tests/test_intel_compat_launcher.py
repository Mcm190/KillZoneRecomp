# SPDX-License-Identifier: GPL-2.0-or-later
"""Intel compatibility (issue #14): the launcher option (Graphics > Compatibility), the environment
the game reads (GOW3_INTEL_COMPAT) and the settings line run.py writes near the top of game.log.

The switches themselves are tests/test_intel_compat.cpp and tests/check_intel_spirv.sh; nothing here
needs an Intel GPU."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import os
import sys
import unittest
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_undo  # noqa: E402
import kzsf_web  # noqa: E402


def game_env(graphics=None, **settings):
    values = {**core.LAUNCHER_DEFAULTS, 'game_dir': 'x', **settings}
    return core.game_env(values, {**core.GRAPHICS_DEFAULTS, **(graphics or {})}, False)


class IntelCompatEnv(unittest.TestCase):
    def setUp(self):
        patcher = mock.patch.dict('os.environ')
        patcher.start()
        self.addCleanup(patcher.stop)
        for name in ('GOW3_INTEL_COMPAT', 'GOW3_INTEL_VERTEX_STATIC', 'GOW3_INTEL_RECTLIST_GS',
                     'GOW3_INTEL_SRGB_DECODE', 'GOW3_INTEL_VERTEX_B10G11R11'):
            os.environ.pop(name, None)

    def test_auto_by_default(self):
        self.assertEqual(core.LAUNCHER_DEFAULTS['intel_compat'], 'auto')
        self.assertEqual(game_env()['GOW3_INTEL_COMPAT'], 'auto')

    def test_on_off_and_unknown_values(self):
        self.assertEqual(game_env(intel_compat='on')['GOW3_INTEL_COMPAT'], 'on')
        self.assertEqual(game_env(intel_compat='off')['GOW3_INTEL_COMPAT'], 'off')
        for bad in ('', 'yes', None, 3):
            self.assertEqual(game_env(intel_compat=bad)['GOW3_INTEL_COMPAT'], 'auto', bad)

    def test_a_variable_set_before_the_launcher_wins(self):
        os.environ['GOW3_INTEL_COMPAT'] = 'off'
        os.environ['GOW3_INTEL_RECTLIST_GS'] = '1'
        env = game_env(intel_compat='on')
        self.assertEqual(env['GOW3_INTEL_COMPAT'], 'off')
        self.assertEqual(env['GOW3_INTEL_RECTLIST_GS'], '1')  # single switches pass through

    def test_the_launcher_process_itself_is_not_changed(self):
        game_env(intel_compat='on')
        self.assertNotIn('GOW3_INTEL_COMPAT', os.environ)


class SettingsLine(unittest.TestCase):
    def setUp(self):
        patcher = mock.patch.dict('os.environ')
        patcher.start()
        self.addCleanup(patcher.stop)
        os.environ.pop('GOW3_INTEL_COMPAT', None)

    def test_names_upscaler_frame_generation_aa_hdr_and_intel(self):
        line = game_env()['KZSF_SETTINGS_LINE']
        self.assertTrue(line.startswith('Settings: upscaler '), line)
        for part in ('quality ', 'output ', 'frame generation ', 'SMAA ', 'FSR 1 ', 'sharpening ',
                     'HDR ', 'FPS limit ', 'vsync ', 'Reflex ', 'Anti-Lag ', 'overlays ',
                     'Intel compatibility auto'):
            self.assertIn(part, line)
        self.assertNotIn('\n', line)

    def test_follows_the_environment_and_graphics(self):
        env = {'GOW3_UPSCALER': 'fsr3', 'GOW3_UPSCALE_QUALITY': 'quality', 'GOW3_OUTPUT_RES': '2560x1440',
               'GOW3_FRAME_GEN': 'fsr3', 'GOW3_FRAME_GEN_MULTIPLIER': '2', 'GOW3_INTEL_COMPAT': 'on'}
        graphics = {**core.GRAPHICS_DEFAULTS, 'smaa': '1', 'hdr_output': '1', 'fps_limit': '120'}
        line = core.settings_line({'overlays_off': True}, graphics, env)
        for part in ('upscaler fsr3', 'quality quality', 'output 2560x1440', 'frame generation fsr3 2x',
                     'SMAA on', 'HDR on', 'FPS limit 120', 'overlays off', 'Intel compatibility on'):
            self.assertIn(part, line)
        self.assertIn('upscaler none', core.settings_line({}, graphics, {}))
        self.assertIn('frame generation off', core.settings_line({}, graphics, {}))
        native = core.settings_line({}, graphics, {'GOW3_UPSCALER': 'dlss', 'GOW3_NATIVE_AA': '1'})
        self.assertIn('upscaler dlss (as anti-aliasing at 1080p)', native)

    def test_run_py_prints_it_after_the_version(self):
        src = (ROOT / 'run.py').read_text(encoding='utf-8')
        version, line = src.index("print(f\"OWL {env['KZSF_OWL_VERSION']}\""), src.index("print(env['KZSF_SETTINGS_LINE']")
        self.assertLess(version, line)


class IntelCompatPage(unittest.TestCase):
    def test_texts_in_both_languages(self):
        for lang in ('en', 'es'):
            texts = kzsf_web.WEB_TEXTS[lang]
            self.assertIn('Intel', texts['intel_compat'])
            self.assertEqual(len(texts['intel_compat_labels']), len(core.INTEL_COMPAT))
            self.assertIn('Intel', texts['intel_compat_help'])

    def test_on_the_compatibility_section(self):
        src = (ROOT / 'launcher' / 'kzsf_web.py').read_text(encoding='utf-8')
        compat = src[src.index("t('sec_compat')"):]
        compat = compat[:compat.index(']}')]
        self.assertIn("select('intel_compat'", compat)

    def test_undo_treats_a_missing_value_as_auto(self):
        self.assertEqual(kzsf_undo.LAUNCHER_IMPLICIT['intel_compat'], 'auto')
        self.assertEqual(core.intel_compat({}), 'auto')
        self.assertEqual(core.intel_compat(SimpleNamespace(get=lambda k, d: 'on')), 'on')

    def test_the_game_reads_the_same_variable(self):
        header = (ROOT / 'gpu' / 'shadps4' / 'video_core' / 'renderer_vulkan' /
                  'vk_intel_compat.h').read_text(encoding='utf-8')
        self.assertIn('"GOW3_INTEL_COMPAT"', (ROOT / 'gpu' / 'shadps4' / 'video_core' / 'renderer_vulkan' /
                                               'vk_instance.cpp').read_text(encoding='utf-8'))
        for name in ('GOW3_INTEL_VERTEX_STATIC', 'GOW3_INTEL_RECTLIST_GS', 'GOW3_INTEL_SRGB_DECODE',
                     'GOW3_INTEL_VERTEX_B10G11R11'):
            self.assertIn(f'"{name}"', header)


if __name__ == '__main__':
    unittest.main()
