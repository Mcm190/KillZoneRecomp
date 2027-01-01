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

    def test_the_linux_build_sets_itself_up(self):
        """Easy Setup: the game folder is the only thing to pick, Play starts the game, and every setting is one
        the launcher reads with that value."""
        import sys
        sys.path.insert(0, str(ROOT / 'launcher'))
        import kzsf_launcher as core
        manifest = json.loads((ROOT / 'packaging/linux/kzsf/recomplauncher.json').read_text(encoding='utf-8'))
        self.assertEqual([i['id'] for i in manifest['inputs'] if not i.get('optional')], ['game'])
        self.assertEqual((manifest['start']['args'][0], manifest['start']['opens']), ('--play', 'game'))
        for flag in manifest['start']['args'][1:]:
            self.assertIn(flag.split('{')[0], core.FOLDER_ARGS)
        known = {'render_resolution': core.RENDER_RESOLUTIONS, 'fps_limit': core.FPS_LIMITS, 'ultrawide': core.ULTRAWIDE,
                 'res_method': core.RES_METHODS, 'upscale_quality': core.UPSCALE_QUALITIES,
                 'display_mode': core.DISPLAY_MODES, 'frame_gen': core.FRAME_GENS, 'vsync': ('0', '1')}
        for setting in manifest['settings']:
            for choice in setting['choices']:
                for key, value in choice['set'].items():
                    self.assertIn(value, known[key])
                    shared = key in core.SHARED_SETTINGS or key in core.GRAPHICS_DEFAULTS
                    self.assertEqual(setting.get('in', 'main'), 'main' if shared else 'launcher', key)


if __name__ == '__main__':
    unittest.main()
