"""The launcher's setting for touchpad swipes on pads without a touchpad (pad_swipes)."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
from graphics_options import read_ini  # noqa: E402


class PadSwipesTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        for name, value in (('USER_DIR', self.root), ('SETTINGS_FILE', self.root / 'settings.ini'),
                            ('LAUNCHER_FILE', self.root / 'launcher.json')):
            patcher = mock.patch.object(core, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_on_by_default(self):
        self.assertEqual(core.LAUNCHER_DEFAULTS['pad_swipes'], 1)
        self.assertEqual(core.load_launcher()['pad_swipes'], 1)

    def test_value_reaches_the_game_ini_and_is_clamped(self):
        settings = core.load_launcher()
        for value, text in ((0, '0'), (2, '2'), (3, '3'), (9, '3'), (-4, '0')):
            settings['pad_swipes'] = value
            core.save_launcher(settings)
            self.assertEqual(read_ini(core.SETTINGS_FILE)['pad_swipes'], text)

    def test_texts_in_both_languages(self):
        for lang in ('en', 'es'):
            texts = core.TEXTS[lang]
            self.assertEqual(len(texts['pad_swipes_modes']), 4)
            self.assertTrue(texts['pad_swipes'] and texts['pad_swipes_help'])
        self.assertNotEqual(core.TEXTS['en']['pad_swipes'], core.TEXTS['es']['pad_swipes'])

    def test_game_side_names_match(self):
        """gow3_settings.cpp reads and writes the same key; runtime_pad.c has four modes."""
        cpp = (ROOT / 'gpu' / 'shim' / 'gow3_settings.cpp').read_text(encoding='utf-8')
        self.assertIn('key == "pad_swipes"', cpp)
        self.assertIn('pad_swipes=%d', cpp)
        pad = (ROOT / 'src' / 'runtime_pad.c').read_text(encoding='utf-8')
        mods = re.search(r'swipe_modifier\[4\]=\{0,BTN_L1,BTN_R1,BTN_L3\}', pad)
        self.assertTrue(mods)
        self.assertEqual(core.TEXTS['en']['pad_swipes_modes'], ['Off', 'L1 + D-pad', 'R1 + D-pad', 'L3 + D-pad'])


if __name__ == '__main__':
    unittest.main()
