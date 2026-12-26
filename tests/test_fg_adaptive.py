from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import sys
import unittest

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_undo as undo  # noqa: E402


class AdaptiveBaseTests(unittest.TestCase):
    """Graphics -> Adaptive base frame rate (fg_adaptive, issue #11): off by default, kept as on/off."""

    def test_off_by_default(self):
        self.assertEqual(core.GRAPHICS_DEFAULTS['fg_adaptive'], '0')

    def test_is_an_on_off_key(self):
        self.assertIn('fg_adaptive', core.ON_OFF_KEYS)
        self.assertIn('fg_adaptive', undo.ON_OFF)


if __name__ == '__main__':
    unittest.main()
