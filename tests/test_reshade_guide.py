from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import re
import sys
import tempfile
from pathlib import Path
import unittest
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402

GUIDE = ROOT / 'docs' / 'RESHADE.md'


class ReshadeGuideTests(unittest.TestCase):
    """docs/RESHADE.md (STUNNING-PLAN.md section 5) and its link in Advanced."""

    def test_guide_covers_the_plan(self):
        text = GUIDE.read_text(encoding='utf-8')
        for needed in ('Turn frame generation off', 'Turn off overlays', 'Full resolution', 'RESHADE_DEPTH_INPUT_IS_REVERSED',
                       '+0.10 to +0.15', 'Performance mode', 'Uninstall', 'BSD-3-Clause', 'bin\\KillzoneShadowFall.exe',
                       'Vulkan'):
            self.assertIn(needed, text)

    def test_links_only_and_no_commands(self):
        text = GUIDE.read_text(encoding='utf-8')
        self.assertNotRegex(text, r'\.fx\b')  # no effect files named for copying
        self.assertNotIn('```', text)  # click-only: no command blocks
        self.assertIsNone(re.search(r'(?im)^\s*(cmd|powershell|reg add|del )', text))
        self.assertIn('(RESHADE.md)', (ROOT / 'docs' / 'OVERLAYS.md').read_text(encoding='utf-8'))
        for link in re.findall(r'\]\((OVERLAYS\.md[^)]*)\)', text):
            self.assertTrue((ROOT / 'docs' / link.split('#')[0]).is_file())

    def test_advanced_has_the_guide_button(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        user = Path(temp.name)
        with mock.patch.object(core, 'LANG', 'en'), mock.patch.object(core, 'USER_DIR', user), \
                mock.patch.object(core, 'LOGS_DIR', user / 'logs'), \
                mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'), \
                mock.patch.object(core, 'LAUNCHER_FILE', user / 'launcher.json'):
            api = kzsf_web.Api(core)
            page = next(p for p in api.get_state()['pages'] if p['id'] == 'advanced')
            items = [i for s in page['sections'] for i in s['items']]
        ids = [i.get('id') for i in items]
        self.assertEqual(ids[ids.index('open_bin') + 1], 'reshade_guide')
        self.assertEqual(items[ids.index('reshade_guide')]['button'], 'Read the guide')
        with mock.patch.object(kzsf_web.webbrowser, 'open') as opened:
            api.open_url('reshade_guide')
        opened.assert_called_once_with(kzsf_web.RESHADE_GUIDE_URL)
        self.assertTrue(kzsf_web.RESHADE_GUIDE_URL.endswith('/docs/RESHADE.md'))
        self.assertIn("case 'reshade_guide':", (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()
