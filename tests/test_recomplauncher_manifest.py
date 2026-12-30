"""RecompLauncher's setup file (recomplauncher.json, shipped in the Windows zip): one start.program list for
Windows (the launcher exe) and Linux (the AppImage of this version), since 1.4.1. RecompLauncher found no
manifest in the 1.4.0 Linux tar.gz; the release's AppImage carries its own and is named here too."""
import json
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class ManifestTests(unittest.TestCase):
    def test_the_start_program_names_windows_and_this_versions_appimage(self):
        manifest = json.loads((ROOT / 'recomplauncher.json').read_text(encoding='utf-8'))
        launcher = (ROOT / 'launcher' / 'kzsf_launcher.py').read_text(encoding='utf-8')
        version = re.search(r"^OWL_VERSION = '([^']+)'", launcher, re.M)[1]
        self.assertEqual(manifest['start']['program'],
                         ['Killzone Shadow Fall OWL.exe', f'KillzoneShadowFall-OWL-{version}-linux-x86_64.AppImage'])

    def test_the_windows_zip_ships_it(self):
        script = (ROOT / 'packaging' / 'windows' / 'package_kzsf.sh').read_text(encoding='utf-8')
        self.assertIn('cp recomplauncher.json "$dest/"', script)


if __name__ == '__main__':
    unittest.main()
