"""The package's third-party notices (packaging/windows/third_party_notices.py): every program file of the
package has an entry, every licence text is a copy of a file on the build PC, and a file that belongs to
nothing known stops the packaging. The build PC here is a small pretended one."""
from paths import ROOT
import io
import sys
import tempfile
import unittest
import zipfile
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

sys.path.insert(0, str(ROOT / 'packaging' / 'windows'))
import third_party_notices as n  # noqa: E402

GPL3 = '                    GNU GENERAL PUBLIC LICENSE\n                       Version 3, 29 June 2007\n\n the pretended rest\n'
PREFIX = 'mingw-w64-clang-x86_64-'


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data if isinstance(data, bytes) else data.encode('utf-8'))
    return path


class Pc:
    """A pretended build PC: an MSYS2 install, a Python install, a freezing environment, the repository,
    and the staged package built from them."""

    def __init__(self, root):
        self.root = Path(root)
        self.msys2, self.python, self.site = self.root / 'msys64', self.root / 'Python311', self.root / 'pyenv' / 'site-packages'
        self.repo, self.stage = self.root / 'repo', self.root / 'stage' / 'Killzone Shadow Fall OWL'
        # MSYS2 packages: (short name, version, base, licence lines, {file: bytes}).
        self.package('ffmpeg', '9.1-2', 'mingw-w64-ffmpeg', ['spdx:GPL-3.0-or-later'], {'clang64/bin/avcodec-63.dll': b'avcodec'})
        self.package('libx264', '0.165-3', 'mingw-w64-x264', ['custom'], {'clang64/bin/libx264-165.dll': b'x264'})
        self.package('zlib', '1.4-2', 'mingw-w64-zlib', ['spdx:Zlib'],
                     {'clang64/bin/zlib1.dll': b'zlib', 'clang64/share/licenses/zlib/LICENSE': b'zlib licence text'})
        self.package('gettext-runtime', '1.0-1', 'mingw-w64-gettext', ['spdx:GPL-3.0-or-later AND LGPL-2.1-or-later'],
                     {'clang64/bin/libintl-8.dll': b'intl', 'clang64/share/licenses/gettext-runtime/COPYING': GPL3.encode()})
        self.package('libffi', '3.8.3-1', 'mingw-w64-libffi', ['spdx:MIT'],
                     {'clang64/bin/libffi-8.dll': b'ffi of msys2', 'clang64/share/licenses/libffi/LICENSE': b'libffi licence'})
        self.package('openssl', '4.1.1-2', 'mingw-w64-openssl', ['spdx:Apache-2.0'],
                     {'clang64/bin/openssl.exe': b'openssl', 'clang64/bin/libcrypto-4-x64.dll': b'crypto',
                      'clang64/share/licenses/openssl/LICENSE': b'openssl licence'})
        self.package('crt', '14.0-2', 'mingw-w64-crt-git', ['spdx:ZPL-2.1'],
                     {'clang64/share/licenses/crt/COPYING.MinGW-w64-runtime.txt': b'runtime notice'})
        self.package('compiler-rt', '23.1.7-1', 'mingw-w64-llvm', ['spdx:Apache-2.0 WITH LLVM-exception'],
                     {'clang64/share/licenses/compiler-rt/LICENSE.TXT': b'llvm licence'})
        # Python: its own files and what its installer brings.
        write(self.python / 'LICENSE.txt', 'python licence text')
        write(self.python / 'python311.dll', b'python')
        write(self.python / 'vcruntime140.dll', b'vcruntime')
        write(self.python / 'DLLs' / '_ssl.pyd', b'ssl module')
        write(self.python / 'DLLs' / 'libffi-8.dll', b'ffi of python')
        write(self.python / 'DLLs' / 'libcrypto-3.dll', b'crypto of python')
        write(self.python / 'tcl' / 'tcl8.6' / 'init.tcl', 'tcl')
        # Python packages of the freezing environment.
        self.dist('pillow', '13.0.0', 'License-Expression: MIT-CMU', {'PIL/_imaging.pyd': b'imaging', 'PIL/Image.py': b'image'},
                  {'licenses/LICENSE': b'pillow licence'})
        self.dist('pyinstaller', '6.22.3', 'License: GPLv2-or-later with a special exception', {'PyInstaller/__init__.py': b''},
                  {'licenses/COPYING.txt': b'pyinstaller licence'})
        self.dist('bottle', '0.13.5', 'License: MIT', {'bottle.py': b'bottle'}, {'licenses/LICENSE': b'bottle licence'})
        # The repository's third-party source folders.
        write(self.repo / '.gitmodules', '[submodule "gpu/third_party/imgui"]\n\tpath = gpu/third_party/imgui\n'
                                         '\turl = https://github.com/ocornut/imgui.git\n')
        write(self.repo / 'gpu/third_party/imgui/LICENSE.txt', 'imgui licence')
        write(self.repo / 'gpu/third_party/gcn/include/gcn/x.h', '/* notice at the head */')
        write(self.repo / 'gpu/shadps4/LICENSE', 'shadps4 licence')
        self.offer = write(self.root / 'offer.md', '## Source code\n\nAsk us for the source of {version}.')
        self.toc = write(self.root / 'PYZ-00.toc', repr(('PYZ-00.pyz', [
            ('PIL.Image', str(self.site / 'PIL' / 'Image.py'), 'PYMODULE'), ('bottle', str(self.site / 'bottle.py'), 'PYMODULE'),
            ('os', str(self.python / 'Lib' / 'os.py'), 'PYMODULE'), ('kzsf_web', str(self.repo / 'launcher' / 'kzsf_web.py'), 'PYMODULE')])))
        # The staged package, as package_kzsf.sh builds it.
        for name in ('avcodec-63.dll', 'libx264-165.dll', 'zlib1.dll', 'libintl-8.dll', 'libffi-8.dll'):
            self.ship(self.msys2 / 'clang64/bin' / name, 'bin/' + name)
        for name in ('openssl.exe', 'libcrypto-4-x64.dll'):
            self.ship(self.msys2 / 'clang64/bin' / name, 'multiplayer/openssl/' + name)
        for name in ('KillzoneShadowFall.exe', 'kz_texextract.exe', 'gow3_dlss.dll', 'nvngx_dlss.dll', 'libxess.dll'):
            write(self.stage / 'bin' / name, name.encode())
        for name in ('NVIDIA-DLSS-LICENSE.txt', 'gow3_dlss-LICENSE.txt', 'LICENSE-XeSS.txt', 'XeSS-third-party-programs.txt'):
            write(self.stage / 'licenses' / name, name)
        write(self.stage / 'Killzone Shadow Fall OWL.exe', b'launcher')
        write(self.stage / 'LICENSE', 'GPL 2')
        write(self.stage / 'scripts' / 'tool.py', 'ours')
        self.ship(self.python / 'python311.dll', '_internal/python311.dll')
        self.ship(self.python / 'vcruntime140.dll', '_internal/VCRUNTIME140.dll')
        self.ship(self.python / 'DLLs' / '_ssl.pyd', '_internal/_ssl.pyd')
        self.ship(self.python / 'DLLs' / 'libffi-8.dll', '_internal/libffi-8.dll')
        self.ship(self.python / 'DLLs' / 'libcrypto-3.dll', '_internal/libcrypto-3.dll')
        self.ship(self.site / 'PIL' / '_imaging.pyd', '_internal/PIL/_imaging.pyd')
        write(self.stage / '_internal' / 'base_library.zip', b'zip')
        write(self.stage / '_internal' / '_tcl_data' / 'init.tcl', 'tcl')
        write(self.stage / '_internal' / 'web' / 'index.html', 'ours')
        write(self.stage / '_internal' / 'pillow-13.0.0.dist-info' / 'METADATA', 'Name: pillow')
        write(self.stage / 'fsr4_shaders' / 'opt' / 'pass0.spv', b'spv')
        write(self.stage / 'fsr4_shaders' / 'LICENSE-FSR4-v07.txt', 'amd licence')

    def package(self, short, version, base, licences, files):
        folder = self.msys2 / 'var/lib/pacman/local' / f'{PREFIX}{short}-{version}'
        write(folder / 'desc', f'%NAME%\n{PREFIX}{short}\n\n%VERSION%\n{version}\n\n%BASE%\n{base}\n\n%URL%\n'
                               f'https://example.org/{short}\n\n%LICENSE%\n' + '\n'.join(licences) + '\n')
        write(folder / 'files', '%FILES%\nclang64/\nclang64/bin/\n' + '\n'.join(files) + '\n')
        for file, data in files.items():
            write(self.msys2 / file, data)

    def dist(self, name, version, licence, files, texts):
        info = self.site / f'{name}-{version}.dist-info'
        write(info / 'METADATA', f'Metadata-Version: 2.1\nName: {name}\nVersion: {version}\n{licence}\n'
                                 f'Home-page: https://example.org/{name}\n\ntext\n')
        write(info / 'RECORD', ''.join(f'{file},sha256=x,1\n' for file in files) + f'{info.name}/METADATA,,\n')
        for file, data in files.items():
            write(self.site / file, data)
        for file, data in texts.items():
            write(info / file, data)

    def ship(self, source, target):
        write(self.stage / target, Path(source).read_bytes())

    def build(self, **changes):
        options = dict(msys2=self.msys2, python_home=self.python, python_version='3.11.9', site_packages=self.site,
                       repo=self.repo, pyz_toc=self.toc, offer=self.offer, version='OWL-9.9')
        options.update(changes)
        return n.Build(self.stage, **options).run()

    def notices(self):
        return (self.stage / n.NOTICES).read_text('utf-8')

    def row(self, file):
        return next(line for line in self.notices().splitlines() if line.startswith(f'| `{file}` |'))


class NoticesTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.pc = Pc(folder.name)

    def problems(self, **changes):
        with self.assertRaises(n.Problems) as caught:
            self.pc.build(**changes)
        return caught.exception.problems

    def test_every_program_file_has_its_entry(self):
        result = self.pc.build()
        self.assertEqual(result['problems'], [])
        programs = [p.relative_to(self.pc.stage).as_posix() for p in self.pc.stage.rglob('*')
                    if p.suffix.lower() in n.PROGRAM]
        self.assertGreater(len(programs), 15)
        for file in programs:
            self.assertNotIn('NO ENTRY', self.pc.row(file), file)

    def test_file_to_project_to_licence_to_source(self):
        self.pc.build()
        row = self.pc.row('bin/zlib1.dll')
        for words in ('zlib 1.4-2 (MSYS2 package)', '| Zlib |', '`licenses/msys2/zlib/LICENSE`', 'https://example.org/zlib',
                      'https://repo.msys2.org/mingw/sources/mingw-w64-zlib-1.4-2.src.tar.zst'):
            self.assertIn(words, row)
        self.assertEqual((self.pc.stage / 'licenses/msys2/zlib/LICENSE').read_bytes(), b'zlib licence text')
        self.assertIn('NVIDIA', self.pc.row('bin/nvngx_dlss.dll'))
        self.assertIn('`licenses/NVIDIA-DLSS-LICENSE.txt`', self.pc.row('bin/nvngx_dlss.dll'))
        self.assertIn('`licenses/LICENSE-XeSS.txt`, `licenses/XeSS-third-party-programs.txt`', self.pc.row('bin/libxess.dll'))
        self.assertIn('`licenses/gow3_dlss-LICENSE.txt`', self.pc.row('bin/gow3_dlss.dll'))
        self.assertIn('GPL-2.0-or-later', self.pc.row('bin/KillzoneShadowFall.exe'))
        self.assertIn('frozen with PyInstaller', self.pc.row('Killzone Shadow Fall OWL.exe'))
        self.assertIn('openssl 4.1.1-2', self.pc.row('multiplayer/openssl/openssl.exe'))

    def test_a_package_without_a_licence_file_says_not_found(self):
        result = self.pc.build()
        row = self.pc.row('bin/avcodec-63.dll')
        self.assertIn('not found on the build PC', row)
        self.assertIn('GPL-3.0-or-later - copyleft', row)
        self.assertIn('https://repo.msys2.org/mingw/sources/mingw-w64-ffmpeg-9.1-2.src.tar.zst', row)
        # The standard text of its licence is the copy of a file another installed package brings.
        self.assertIn('standard text of GPL-3.0: `licenses/standard/GPL-3.0.txt`', row)
        self.assertEqual((self.pc.stage / 'licenses/standard/GPL-3.0.txt').read_text(), GPL3)
        self.assertIn("a copy of MSYS2's `clang64/share/licenses/gettext-runtime/COPYING`", self.pc.notices())
        self.assertIn('ffmpeg 9.1-2 (MSYS2 package)', result['missing'])
        self.assertIn('- ffmpeg 9.1-2 (MSYS2 package)', self.pc.notices())
        self.assertFalse((self.pc.stage / 'licenses/msys2/ffmpeg').exists())

    def test_x264_counts_as_copyleft_though_msys2_records_custom(self):
        self.pc.build()
        row = self.pc.row('bin/libx264-165.dll')
        self.assertIn("custom (MSYS2's record); GPL-2.0-or-later as the project itself states - copyleft", row)
        self.assertIn('mingw-w64-x264-0.165-3.src.tar.zst', row)
        self.assertIn('standard text of GPL-2.0: not found on the build PC', row)  # no installed package brings it

    def test_python_parts(self):
        self.pc.build()
        self.assertIn('| Python 3.11.9 |', self.pc.row('_internal/python311.dll'))
        self.assertIn('`licenses/python/LICENSE.txt`', self.pc.row('_internal/_ssl.pyd'))
        self.assertIn('Microsoft Visual C++ runtime', self.pc.row('_internal/VCRUNTIME140.dll'))
        self.assertIn('https://www.python.org/ftp/python/3.11.9/', self.pc.row('_internal/python311.dll'))
        self.assertIn('Script library of Tcl/Tk, the copy the Python installer brings', self.pc.row('_internal/_tcl_data/'))
        self.assertIn('pillow 13.0.0 (Python package)', self.pc.row('_internal/PIL/_imaging.pyd'))
        self.assertIn('https://example.org/pillow - this version:', self.pc.row('_internal/PIL/_imaging.pyd'))
        self.assertIn('`licenses/python-packages/pillow/LICENSE`', self.pc.row('_internal/PIL/_imaging.pyd'))
        self.assertIn('https://pypi.org/project/pillow/13.0.0/', self.pc.row('_internal/PIL/_imaging.pyd'))
        # Python's licence file does not hold OpenSSL's terms: said so, not papered over.
        openssl = self.pc.row('_internal/libcrypto-3.dll')
        self.assertIn('OpenSSL 3, the copy the Python installer brings', openssl)
        self.assertIn('not found on the build PC', openssl)
        self.assertNotIn('licenses/python/LICENSE.txt', openssl)
        notices = self.pc.notices()
        for words in ('`_internal/base_library.zip`', '`_internal/_tcl_data/`', '`_internal/PIL/ (its other files)`',
                      '`_internal/pillow-13.0.0.dist-info/ (its other files)`'):
            self.assertIn(words, notices)

    def test_the_same_name_from_two_places_goes_by_the_bytes(self):
        self.pc.build()
        self.assertIn('libffi, the copy the Python installer brings', self.pc.row('_internal/libffi-8.dll'))
        self.assertIn('libffi 3.8.3-1 (MSYS2 package)', self.pc.row('bin/libffi-8.dll'))

    def test_inside_the_launcher_and_the_source_folders(self):
        self.pc.build()
        notices = self.pc.notices()
        launcher = notices.split('## Inside the launcher program')[1].split('## ')[0]
        for words in ('bottle 0.13.5 (Python package)', 'pillow 13.0.0', "Python's standard library", 'pyinstaller 6.22.3',
                      '`licenses/python-packages/pyinstaller/COPYING.txt`'):
            self.assertIn(words, launcher)
        folders = notices.split('## Source code of other projects built into the game programs')[1].split('## ')[0]
        self.assertIn('`gpu/third_party/imgui` | `licenses/source/imgui/LICENSE.txt`', folders)
        self.assertIn('taken from https://github.com/ocornut/imgui.git', folders)
        self.assertIn('`gpu/third_party/gcn` | not found as a file in the folder', folders)
        self.assertIn('`gpu/shadps4` | `licenses/source/shadps4/LICENSE`', folders)
        toolchain = notices.split('## Built into every program by the compiler')[1].split('## ')[0]
        self.assertIn('`licenses/msys2/crt/COPYING.MinGW-w64-runtime.txt`', toolchain)
        self.assertIn('headers (MSYS2 package) | not found', toolchain)
        self.assertIn('`licenses/LICENSE-FSR4-v07.txt`', self.pc.row('fsr4_shaders/opt/ (all .spv files)'))
        self.assertIn('Ask us for the source of OWL-9.9.', notices)

    def test_no_text_is_invented(self):
        # Every file the step adds under licenses/ is, byte for byte, a file of the build PC.
        before = {p for p in (self.pc.stage / 'licenses').rglob('*') if p.is_file()}
        self.pc.build()
        there = {p.read_bytes() for p in self.pc.root.rglob('*') if p.is_file() and self.pc.stage / 'licenses' not in p.parents}
        added = [p for p in (self.pc.stage / 'licenses').rglob('*') if p.is_file() and p not in before
                 and p != self.pc.stage / n.NOTICES]
        self.assertGreater(len(added), 8)
        for path in added:
            self.assertIn(path.read_bytes(), there, path)
        self.assertEqual({p.name for p in before}, {'NVIDIA-DLSS-LICENSE.txt', 'gow3_dlss-LICENSE.txt', 'LICENSE-XeSS.txt',
                                                    'XeSS-third-party-programs.txt'})
        self.assertNotIn(b'\r\n', (self.pc.stage / n.NOTICES).read_bytes())

    def test_a_shipped_dll_without_an_entry_stops_the_packaging(self):
        write(self.pc.stage / 'bin' / 'mystery.dll', b'?')
        problems = self.problems()
        self.assertEqual(len(problems), 1)
        self.assertIn('bin/mystery.dll: no entry', problems[0])
        self.assertFalse((self.pc.stage / n.NOTICES).exists())  # nothing written: no half list ships
        out, err = io.StringIO(), io.StringIO()
        with redirect_stdout(out), redirect_stderr(err):
            code = n.main(['--stage', str(self.pc.stage), '--msys2', str(self.pc.msys2), '--python-home', str(self.pc.python),
                           '--site-packages', str(self.pc.site)])
        self.assertEqual(code, 1)
        self.assertIn('bin/mystery.dll', err.getvalue())

    def test_a_dll_that_is_not_the_build_pcs_file_stops_the_packaging(self):
        # Same name as MSYS2's file, other bytes: its version, and so its source, would be a guess.
        write(self.pc.stage / 'bin' / 'avcodec-63.dll', b'another build')
        self.assertIn('bin/avcodec-63.dll: has the name of a file of ffmpeg 9.1-2', self.problems()[0])
        result = self.pc.build(strict=False)  # a trial run writes the list and marks the row
        self.assertEqual(len(result['problems']), 1)
        self.assertIn('VERSION NOT CONFIRMED', self.pc.row('bin/avcodec-63.dll'))

    def test_other_things_without_an_entry(self):
        write(self.pc.stage / '_internal' / 'surprise' / 'x.py', 'x')
        write(self.pc.stage / '_internal' / 'odd.pyd', b'odd')
        (self.pc.stage / 'licenses' / 'NVIDIA-DLSS-LICENSE.txt').unlink()
        problems = '\n'.join(self.problems())
        self.assertIn('_internal/surprise: no entry', problems)
        self.assertIn('_internal/odd.pyd: no entry', problems)
        self.assertIn('bin/nvngx_dlss.dll: its licence text is not in the package (licenses/NVIDIA-DLSS-LICENSE.txt)', problems)

    def test_a_trial_run_leaves_the_package_alone(self):
        out = self.pc.root / 'elsewhere'
        before = sorted(p for p in self.pc.stage.rglob('*'))
        self.pc.build(out=out)
        self.assertEqual(sorted(p for p in self.pc.stage.rglob('*')), before)
        self.assertTrue((out / n.NOTICES).is_file() and (out / 'licenses/msys2/zlib/LICENSE').is_file())


class ZipCheckTests(unittest.TestCase):
    """The same check on a finished zip (release_check.sh)."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.pc = Pc(folder.name)

    def zipped(self, extra=()):
        path = self.pc.root / 'owl.zip'
        with zipfile.ZipFile(path, 'w') as z:
            for file in sorted(p for p in self.pc.stage.rglob('*') if p.is_file()):
                z.write(file, 'Killzone Shadow Fall OWL/' + file.relative_to(self.pc.stage).as_posix())
            for name in extra:
                z.writestr('Killzone Shadow Fall OWL/' + name, b'late')
        return path

    def test_a_complete_zip_passes(self):
        self.pc.build()
        self.assertEqual(n.check_zip(self.zipped()), [])
        with redirect_stdout(io.StringIO()):
            self.assertEqual(n.main(['--check-zip', str(self.zipped())]), 0)

    def test_a_zip_without_the_list_fails(self):
        self.assertIn('is not in the zip', n.check_zip(self.zipped())[0])

    def test_a_dll_added_after_the_list_fails(self):
        self.pc.build()
        problems = n.check_zip(self.zipped(extra=['bin/late.dll', '_internal/late.pyd']))
        self.assertEqual(problems, ['_internal/late.pyd: a program file without an entry in licenses/THIRD-PARTY-NOTICES.md',
                                    'bin/late.dll: a program file without an entry in licenses/THIRD-PARTY-NOTICES.md'])
        with redirect_stdout(io.StringIO()):
            self.assertEqual(n.main(['--check-zip', str(self.zipped(extra=['bin/late.dll']))]), 1)

    def test_a_licence_text_that_the_list_names_must_be_in_the_zip(self):
        self.pc.build()
        (self.pc.stage / 'licenses/msys2/zlib/LICENSE').unlink()
        self.assertEqual(n.check_zip(self.zipped()),
                         ['licenses/msys2/zlib/LICENSE: named in licenses/THIRD-PARTY-NOTICES.md but not in the zip'])

    def test_a_trial_list_with_unconfirmed_rows_fails(self):
        write(self.pc.stage / 'bin' / 'avcodec-63.dll', b'another build')
        self.pc.build(strict=False)
        self.assertEqual(n.check_zip(self.zipped()), ['`bin/avcodec-63.dll`: listed without a known project or version'])


class PackagingTests(unittest.TestCase):
    """The packaging script makes the list from the staged files, and the release check reads it back."""

    def test_the_package_script_makes_the_list_before_its_checks_and_the_zip(self):
        script = (ROOT / 'packaging' / 'windows' / 'package_kzsf.sh').read_text(encoding='utf-8')
        call = script.index('packaging/windows/third_party_notices.py --stage')
        # After everything that adds program files to the package, before the forbidden-files check and the zip.
        for earlier in ('ldd "$dest/bin/KillzoneShadowFall.exe"', 'cp "$xess_cache/libxess.dll"', 'cp out/kz_texextract.exe',
                        '/clang64/bin/openssl.exe', 'bash tools/fsr4_package.sh "$dest"'):
            self.assertLess(script.index(earlier), call, earlier)
        for later in ('forbidden=$(find', "zipfile.ZipFile(target, 'w'"):
            self.assertGreater(script.index(later), call, later)
        command = script[call:script.index('\n', script.index('--version "$version"', call))]
        for option in ('--msys2', '--site-packages', '--repo', '--pyz-toc', '--offer'):
            self.assertIn(option, command)
        self.assertNotIn('--loose', command)  # a file without an entry must stop the packaging
        self.assertNotIn('--out', command)

    def test_the_release_check_reads_the_zip(self):
        script = (ROOT / 'packaging' / 'windows' / 'release_check.sh').read_text(encoding='utf-8')
        self.assertIn('third_party_notices.py --check-zip "$zip"', script)

    def test_the_release_notes_sentence_about_the_upscaler_libraries(self):
        sentence = 'These upscaler libraries are separate third-party files under their own licences; you can delete them.'
        template = (ROOT / 'docs' / 'release-notes' / 'TEMPLATE.md').read_text(encoding='utf-8')
        self.assertIn('\n' + sentence + '\n', template)
        self.assertIn('licenses\\THIRD-PARTY-NOTICES.md', template)
        script = (ROOT / 'packaging' / 'windows' / 'release_check.sh').read_text(encoding='utf-8')
        self.assertIn(f"upscaler_sentence='{sentence}'", script)
        self.assertIn('grep -qF "$upscaler_sentence" "$notes"', script)
        for name in ('nvngx_dlss.dll', 'nvngx_dlssg.dll', 'libxess.dll'):  # the vendor files the package script ships
            self.assertIn(name, script)
            self.assertIn(name, (ROOT / 'packaging' / 'windows' / 'package_kzsf.sh').read_text(encoding='utf-8'))

    def test_the_source_code_paragraph(self):
        text = (ROOT / 'packaging' / 'windows' / 'SOURCE-OFFER.md').read_text(encoding='utf-8')
        self.assertTrue(text.startswith('## Source code'))  # the tables point at it by this name
        for words in ('{version}', 'three years', 'no more than the cost', 'MSYS2', 'LGPL'):
            self.assertIn(words, text)


if __name__ == '__main__':
    unittest.main()
