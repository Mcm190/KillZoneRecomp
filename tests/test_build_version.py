# SPDX-License-Identifier: GPL-2.0-or-later
"""Reports name this fork's build and go to this fork's issues page, not to OWL's."""
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_health  # noqa: E402
import kzsf_launcher  # noqa: E402
import kzsf_platform  # noqa: E402
import kzsf_report  # noqa: E402
import kzsf_shaders  # noqa: E402
import kzsf_web  # noqa: E402


class BuildVersionTests(unittest.TestCase):
    def core(self, text=None):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        if text is not None:
            (Path(folder.name) / 'VERSION.txt').write_text(text, encoding='utf-8')
        return SimpleNamespace(PORT_DIR=Path(folder.name), OWL_VERSION='1.4.1')

    def test_the_package_name_is_the_version(self):
        core = self.core('Killzone Shadow Fall OWL for Linux\npackage:   1.4.1-r5\nlauncher:  OWL 1.4.1\n')
        self.assertEqual(kzsf_platform.build_version(core), '1.4.1-r5')
        self.assertEqual(kzsf_platform.shown_version(core), '1.4.1-r5 (KillZoneRecomp)')

    def test_from_source_or_with_another_file_it_is_the_plain_number(self):
        for text in (None, '', 'package: something\n'):
            self.assertEqual(kzsf_platform.build_version(self.core(text)), '1.4.1')
        self.assertEqual(kzsf_platform.build_version(SimpleNamespace(OWL_VERSION='1.4.1')), '1.4.1')

    def test_reports_go_to_this_repository(self):
        for url in (kzsf_report.ISSUES_URL, kzsf_shaders.ISSUE_URL):
            self.assertTrue(url.startswith('https://github.com/Mcm190/KillZoneRecomp/issues/new'), url)

    def test_the_guides_are_this_repositorys(self):
        for url in (kzsf_health.OVERLAY_GUIDE_URL, kzsf_web.RESHADE_GUIDE_URL):
            self.assertTrue(url.startswith('https://github.com/Mcm190/KillZoneRecomp/blob/main/docs/'), url)

    def test_discord_is_off_even_when_an_older_version_saved_it_on(self):
        settings = {**kzsf_launcher.LAUNCHER_DEFAULTS, 'discord_rpc': True}
        env = kzsf_launcher.game_env(settings, dict(kzsf_launcher.GRAPHICS_DEFAULTS), False)
        self.assertEqual(env['GOW3_DISCORD'], '0')

    @unittest.skipIf(sys.platform == 'win32', 'the Linux page')
    def test_the_advanced_page_offers_neither_discord_nor_owls_windows_versions(self):
        pages = kzsf_web.Api(kzsf_launcher).get_state()['pages']
        items = [i for s in next(p for p in pages if p['id'] == 'advanced')['sections'] for i in s['items']]
        self.assertFalse({'go_back', 'rollback'} & {i.get('id') for i in items})
        self.assertNotIn('discord_rpc', {i.get('key') for i in items})


if __name__ == '__main__':
    unittest.main()
