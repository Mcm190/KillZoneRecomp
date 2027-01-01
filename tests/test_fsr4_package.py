# SPDX-License-Identifier: GPL-2.0-or-later
"""FSR 4 in every package (OWL 1.4.1): AMD's v07 model (the 189 files of tools/fsr4_assets.sha256) and the 24
optimized passes ship in the Windows zip, the Linux package and the Deck archive (tools/fsr4_package.sh), so
a game started without the launcher (a Steam tile, --play) has FSR 4. The launcher's Download button finds them
installed. Needs neither the game nor a GPU nor the network.
"""
from paths import ROOT
import re
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_fsr4  # noqa: E402

LIST = ROOT / 'tools' / 'fsr4_assets.sha256'


def text(rel):
    return (ROOT / rel).read_text(encoding='utf-8')


class ListTests(unittest.TestCase):
    def test_the_list_is_the_launchers_set(self):
        rows = [line.split('  ') for line in LIST.read_text(encoding='utf-8').splitlines()]
        self.assertEqual(len(rows), 189)
        for digest, name in rows:
            self.assertRegex(digest, r'^[0-9a-f]{64}$')
        self.assertEqual([name for _, name in rows], kzsf_fsr4.files())
        self.assertIn('LICENSE-FSR4-v07.txt', [name for _, name in rows])

    def test_the_launcher_finds_a_shipped_set_installed(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in kzsf_fsr4.files():
                (folder / name).write_bytes(b'x')
            self.assertEqual(kzsf_fsr4.missing(folder), [])  # "Installed", no Download button (app.js)
            (folder / 'rcas.spv').unlink()
            self.assertEqual(kzsf_fsr4.missing(folder), ['rcas.spv'])  # a deleted file: Download fetches it


class PackageTests(unittest.TestCase):
    def test_every_package_takes_the_whole_set(self):
        for script, folder in (('packaging/windows/package_kzsf.sh', '"$dest"'),
                               ('packaging/linux/build-kzsf-folder.sh', '"$app"'),
                               ('packaging/deck/build.sh', '"$root"')):
            self.assertIn(f'bash tools/fsr4_package.sh {folder}', text(script), script)
        pack = text('tools/fsr4_package.sh')
        self.assertIn('sha256sum --quiet -c "../$list"', pack)
        self.assertIn('cp fsr4_shaders/opt/*.spv "$dest/fsr4_shaders/opt/"', pack)
        self.assertIn('while read -r _ file; do cp "fsr4_shaders/$file" "$dest/fsr4_shaders/"; done < "$list"', pack)
        self.assertIn('[[ $opt_count != 24 ]]', pack)
        self.assertIn('not exactly the files of $list', pack)
        fetch = text('tools/fetch_fsr4_assets.sh')
        self.assertIn('sha256sum --quiet --ignore-missing -c ../tools/fsr4_assets.sha256', fetch)
        self.assertIn('commit=ae8d628fae208813172446d1e49ed94150b04658', fetch)
        self.assertIn(kzsf_fsr4.COMMIT, fetch)

    def test_the_forbidden_lists_allow_fsr4_shaders_only(self):
        self.assertIn('''-o \\( -iname '*.spv' -not -path "$dest/fsr4_shaders/*" \\)''',
                      text('packaging/windows/package_kzsf.sh'))
        self.assertIn('''-o \\( -iname '*.spv' -not -path "$app/fsr4_shaders/*" \\)''',
                      text('packaging/linux/build-kzsf-folder.sh'))
        check = text('packaging/windows/release_check.sh')
        self.assertIn("(base.endswith('.spv') and not inside.startswith('fsr4_shaders/'))", check)
        self.assertIn("Path('tools/fsr4_assets.sha256')", check)
        self.assertIn("'licenses/LICENSE-FSR4-v07.txt' not in inside", check)

    def test_the_notices_name_the_model(self):
        notices = text('packaging/windows/third_party_notices.py')
        self.assertIn('v07 INT8 model (shader passes, initializers, weights, ', notices)
        self.assertIn('baseq2/fsr4_shaders', notices)
        self.assertIn(kzsf_fsr4.COMMIT, notices)


class NoticeTests(unittest.TestCase):
    def test_the_game_says_so_when_it_falls_back(self):
        up = text('gpu/shadps4/video_core/renderer_vulkan/vk_temporal_upscaler.cpp')
        for chosen in ('Gow3Settings::Fsr412Name, problem,', '"FSR 4",\n'):
            self.assertIn(chosen, up)
        self.assertEqual(up.count('UpscalerNotice::Milliseconds'), 2)
        fallback = up.index('std::printf("Upscaler: falling back to FSR 3.1\\n");')
        self.assertLess(fallback, up.index('Gow3Overlay::ShowNotice(UpscalerNotice::Text(', fallback))
        overlay = text('gpu/shim/gow3_overlay.h')
        self.assertIn('bool SpanishText();', overlay)


if __name__ == '__main__':
    unittest.main()
