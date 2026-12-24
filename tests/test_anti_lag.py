"""OWL 1.4: AMD Anti-Lag 2 (VK_AMD_anti_lag), the launcher side and the settings key the game reads.

The call order with a mock driver is tests/test_anti_lag.cpp; nothing here needs a Radeon.
"""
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
import kzsf_web  # noqa: E402


class AntiLagLauncher(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix='owl anti-lag '))
        self.addCleanup(shutil.rmtree, self.root, True)
        for name, value in (('USER_DIR', self.root), ('SETTINGS_FILE', self.root / 'settings.ini')):
            patcher = mock.patch.object(core, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_off_by_default(self):
        self.assertEqual(core.GRAPHICS_DEFAULTS['anti_lag'], '0')
        self.assertEqual(core.load_graphics()['anti_lag'], '0')

    def test_saved_on_and_bad_values(self):
        values = core.load_graphics()
        values['anti_lag'] = '1'
        core.save_graphics(values)
        text = (self.root / 'settings.ini').read_text(encoding='utf-8')
        self.assertIn('anti_lag=1', text.splitlines())
        self.assertEqual(core.load_graphics()['anti_lag'], '1')
        for bad in ('2', 'yes', ''):
            (self.root / 'settings.ini').write_text(f'anti_lag={bad}\n', encoding='utf-8')
            self.assertEqual(core.load_graphics()['anti_lag'], '0', bad)

    def test_texts_in_both_languages(self):
        for lang in ('en', 'es'):
            texts = kzsf_web.WEB_TEXTS[lang]
            self.assertEqual(texts['anti_lag'], 'AMD Anti-Lag 2')  # AMD's own naming guideline
            self.assertIn('Radeon', texts['anti_lag_help'])
        self.assertIn('reduces system latency for improved responsiveness',
                      kzsf_web.WEB_TEXTS['en']['anti_lag_help'])


class AntiLagGameSettings(unittest.TestCase):
    """The game reads, takes from the environment and writes back the same key."""

    def test_key_read_env_and_saved(self):
        src = (ROOT / 'gpu' / 'shim' / 'gow3_settings.cpp').read_text(encoding='utf-8')
        self.assertIn('key == "anti_lag"', src)
        self.assertIn('{"GOW3_ANTI_LAG", "anti_lag"}', src)
        self.assertRegex(src, r'reflex=%d\\nanti_lag=%d\\n')
        header = (ROOT / 'gpu' / 'shim' / 'gow3_settings.h').read_text(encoding='utf-8')
        self.assertRegex(header, r'std::atomic<int> anti_lag\{0\};')

    def test_hooks_beside_reflex(self):
        """Every flip point that ends a Reflex frame also ends an Anti-Lag 2 frame."""
        shadps4 = ROOT / 'gpu' / 'shadps4'
        for rel in ('core/libraries/videoout/video_out.cpp', 'core/libraries/gnmdriver/gnmdriver.cpp'):
            src = (shadps4 / rel).read_text(encoding='utf-8')
            self.assertEqual(len(re.findall(r'LowLatency::BeginGuestFlip\(\)', src)),
                             len(re.findall(r'AntiLag::BeginGuestFlip\(\)', src)), rel)
            self.assertEqual(len(re.findall(r'LowLatency::EndGuestFlip\(', src)),
                             len(re.findall(r'AntiLag::EndGuestFlip\(', src)), rel)
        presenter = (shadps4 / 'video_core/renderer_vulkan/vk_presenter.cpp').read_text(encoding='utf-8')
        self.assertRegex(presenter, r'if \(last\) \{\s*AntiLag::BeforeGamePresent\(\);')


if __name__ == '__main__':
    unittest.main()
