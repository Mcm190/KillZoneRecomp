#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Third-party notices of the Windows package (packaging/windows/package_kzsf.sh).

Reads the staged package folder and writes, inside it:
  licenses/THIRD-PARTY-NOTICES.md    every program file (.dll, .exe, .pyd) of the package -> the project it
                                     comes from -> its licence -> where its source code can be obtained
  licenses/msys2/<package>/          the licence files MSYS2 installed with each package
  licenses/python/                   the licence file of the Python the launcher is frozen with
  licenses/python-packages/<name>/   the licence files of the Python packages in the launcher
  licenses/source/<folder>/          the licence files of the third-party source folders of this repository
  licenses/standard/<id>.txt         whole standard texts (GPL, LGPL, Apache, MPL), copied from an installed package

Nothing is written from memory. Every text is a copy of a file on the build PC, and where a package brings
no licence file the list says "not found". Which project a file belongs to is read from the build PC too:
MSYS2's package records (var/lib/pacman/local), the Python install, the RECORD files of the Python packages.
A file only counts as a package's file when it is byte for byte that file.

A program file that belongs to nothing known stops the packaging (exit 1), so the list cannot fall behind
the package. --check-zip <zip> makes the same check on a finished zip (packaging/windows/release_check.sh).
"""
import argparse
import ast
import csv
import email.parser
import filecmp
import platform
import re
import shutil
import sys
import zipfile
from pathlib import Path

NOTICES = 'licenses/THIRD-PARTY-NOTICES.md'
PROGRAM = ('.dll', '.exe', '.pyd')
NOT_FOUND = 'not found'
OWL_SOURCE = 'https://github.com/buser2/killzone-shadowfall-owl'
LICENCE_FILE = re.compile(r'^(licen[cs]e|copying|notice|authors|copyright|unlicense|patents)', re.I)
# The first words of whole standard licence texts, as their own files begin (white space folded).
STANDARD = {
    'GPL-2.0': 'GNU GENERAL PUBLIC LICENSE Version 2, June 1991',
    'GPL-3.0': 'GNU GENERAL PUBLIC LICENSE Version 3, 29 June 2007',
    'LGPL-2.0': 'GNU LIBRARY GENERAL PUBLIC LICENSE Version 2, June 1991',
    'LGPL-2.1': 'GNU LESSER GENERAL PUBLIC LICENSE Version 2.1, February 1999',
    'LGPL-3.0': 'GNU LESSER GENERAL PUBLIC LICENSE Version 3, 29 June 2007',
    'Apache-2.0': 'Apache License Version 2.0, January 2004',
    'MPL-2.0': 'Mozilla Public License Version 2.0',
}
# MSYS2 records "custom" for x264 and installs no licence file with it. The x264 project itself states
# GPL version 2 or later (COPYING and the head of each source file). The one licence here that does not
# come from the build PC; it is there so that x264 is treated as copyleft (source code offer).
STATED_BY_PROJECT = {'mingw-w64-x264': 'GPL-2.0-or-later'}
# Runtime parts the MSYS2 CLANG64 toolchain links into every program it builds. They are in no file
# list, so this list is fixed (MSYS2 package names without the mingw-w64-clang-x86_64- prefix).
BUILT_IN_BY_TOOLCHAIN = ('crt', 'headers', 'compiler-rt')
# Files in the package that are not from MSYS2, Python or a Python package: path in the package, lower case.
OWN = {
    'bin/killzoneshadowfall.exe': 'OWL: the game program (third-party source code built into it: see below)',
    'bin/kz_texextract.exe': 'OWL: reader of the game files for texture packs',
}
VENDOR = {
    'bin/gow3_dlss.dll': ('OWL bridge to NVIDIA DLSS (gpu/dlss_bridge)', 'MIT', ['licenses/gow3_dlss-LICENSE.txt'],
                          f'{OWL_SOURCE} (folder gpu/dlss_bridge)'),
    'bin/nvngx_dlss.dll': ('NVIDIA DLSS (NVIDIA RTX SDK)', "NVIDIA's own licence, no source code",
                           ['licenses/NVIDIA-DLSS-LICENSE.txt'], 'none: NVIDIA publishes this file as a program only'),
    'bin/nvngx_dlssg.dll': ('NVIDIA DLSS Frame Generation (NVIDIA RTX SDK)', "NVIDIA's own licence, no source code",
                            ['licenses/NVIDIA-DLSS-LICENSE.txt'], 'none: NVIDIA publishes this file as a program only'),
    'bin/libxess.dll': ('Intel XeSS (XeSS SDK)', "Intel's own licence, no source code",
                        ['licenses/LICENSE-XeSS.txt', 'licenses/XeSS-third-party-programs.txt'],
                        'none: Intel publishes this file as a program only (https://github.com/intel/xess)'),
}
# What the Python installer brings besides Python itself: file name pattern -> (project, licence, whether
# Python's own licence file holds its terms). OpenSSL 3 is under Apache-2.0 and Python's file does not hold it.
PYTHON_PARTS = (
    (r'^(libcrypto|libssl)-3', 'OpenSSL 3, the copy the Python installer brings', 'Apache-2.0', False),
    (r'^(libcrypto|libssl)-', 'OpenSSL, the copy the Python installer brings', 'not known to this script', False),
    (r'^libffi-', 'libffi, the copy the Python installer brings', 'MIT-style, in the Python licence file', True),
    (r'^(tcl|tk)\d+t?\.dll$', 'Tcl/Tk, the copy the Python installer brings', 'Tcl/Tk licence, in the Python licence file', True),
    (r'^vcruntime', 'Microsoft Visual C++ runtime, the copy the Python installer brings',
     "Microsoft's terms: \"Additional Conditions for this Windows binary build\" in the Python licence file", True),
)
# Folders PyInstaller makes in _internal/ that are not Python packages.
INTERNAL_FOLDERS = {
    '_tcl_data': 'python', '_tk_data': 'python', 'tcl8': 'python',  # Tcl/Tk's script library, from the Python install
    'web': 'own', 'data': 'own',  # the launcher's pages and tables
}


class Problems(Exception):
    """Program files of the package that have no entry, each as one sentence."""

    def __init__(self, problems):
        super().__init__('\n'.join(problems))
        self.problems = problems


def read(path):
    return Path(path).read_text('utf-8', 'replace')


def blocks(text):
    """pacman's record format: a %KEY% line, then its values, one per line."""
    out, key = {}, None
    for line in text.splitlines():
        if len(line) > 2 and line.startswith('%') and line.endswith('%'):
            key = line.strip('%')
            out[key] = []
        elif line and key:
            out[key].append(line)
    return out


def same(a, b):
    return Path(a).is_file() and Path(b).is_file() and filecmp.cmp(a, b, shallow=False)


def folded(text):
    return ' '.join(text.split())


class Msys2:
    """The packages of an MSYS2 install, from its own records."""

    def __init__(self, root):
        self.root = Path(root) if root else None
        self.packages, self.owners = {}, {}
        records = self.root / 'var/lib/pacman/local' if self.root else None
        for folder in sorted(records.iterdir()) if records and records.is_dir() else []:
            if not (folder / 'desc').is_file() or not (folder / 'files').is_file():
                continue
            desc = blocks(read(folder / 'desc'))
            name = (desc.get('NAME') or [''])[0]
            if not name:
                continue
            files = [f for f in blocks(read(folder / 'files')).get('FILES', []) if not f.endswith('/')]
            version = (desc.get('VERSION') or ['?'])[0]
            base = (desc.get('BASE') or [name])[0]
            repository = 'mingw' if name.startswith('mingw-w64-') else 'msys'
            package = {
                'kind': 'msys2', 'name': name, 'version': version, 'base': base,
                'short': re.sub(r'^mingw-w64-(clang-|ucrt-)?(x86_64|aarch64|i686)-', '', name),
                'url': (desc.get('URL') or [''])[0],
                'licence': [re.sub(r'\bspdx:', '', value) for value in desc.get('LICENSE', [])],
                'texts': sorted(f for f in files if '/share/licenses/' in f),
                'source': f'https://repo.msys2.org/{repository}/sources/{base}-{version.replace(":", "~")}.src.tar.zst',
            }
            self.packages[package['short']] = package
            for file in files:
                if file.lower().endswith(PROGRAM):
                    self.owners.setdefault(file.rsplit('/', 1)[-1].lower(), []).append((self.root / file, package))

    def standard_texts(self):
        """{standard licence id: (file, its path in MSYS2)}: whole standard texts among the licence files of
        the installed packages (the first in package order, so the choice does not change from run to run)."""
        found = {}
        for package in sorted(self.packages.values(), key=lambda p: p['short']):
            for text in package['texts']:
                path = self.root / text
                try:
                    with open(path, 'rb') as file:
                        start = folded(file.read(600).decode('utf-8', 'replace'))
                except OSError:
                    continue
                for licence, words in STANDARD.items():
                    if licence not in found and start.startswith(words):
                        found[licence] = (path, text)
        return found


def standard_ids(licences):
    """Which standard texts a recorded licence names ("GPL-3.0-or-later", "LGPL3", "GPL", "Apache" ...)."""
    wanted = []
    for value in licences:
        for family, version in re.findall(r'\b(LGPL|GPL)[- v]?(\d(?:\.\d)?)?', value):
            if version:
                wanted.append(f'{family}-{version if "." in version else version + ".0"}')
            else:  # the version is not recorded: both texts in use today
                wanted += ['LGPL-2.1', 'LGPL-3.0'] if family == 'LGPL' else ['GPL-2.0', 'GPL-3.0']
        if re.search(r'\bApache\b', value, re.I):
            wanted.append('Apache-2.0')
        if re.search(r'\bMPL-2', value, re.I):
            wanted.append('MPL-2.0')
    return sorted(set(wanted))


def copyleft(licences):
    return any(re.search(r'GPL|MPL', value, re.I) for value in licences)


def distributions(site_packages):
    """The Python packages installed in a site-packages folder, from their own records."""
    out = []
    site = Path(site_packages) if site_packages else None
    for info in sorted(site.glob('*.dist-info')) if site and site.is_dir() else []:
        meta = email.parser.Parser().parsestr(read(info / 'METADATA') if (info / 'METADATA').is_file() else '')
        name = meta.get('Name') or info.name[:-len('.dist-info')].rsplit('-', 1)[0]
        version = meta.get('Version') or info.name[:-len('.dist-info')].rsplit('-', 1)[-1]
        licence = meta.get('License-Expression') or ''
        if not licence:
            stated = (meta.get('License') or '').strip().splitlines()
            licence = stated[0].strip() if stated and len(stated[0]) <= 100 else ''
        if not licence:
            licence = '; '.join(c.split('::')[-1].strip() for c in (meta.get_all('Classifier') or [])
                                if c.startswith('License ::'))
        record = set()
        if (info / 'RECORD').is_file():
            with open(info / 'RECORD', newline='', encoding='utf-8', errors='replace') as file:
                record = {row[0].replace('\\', '/').lower() for row in csv.reader(file) if row}
        out.append({'kind': 'python-package', 'name': name, 'version': version, 'licence': licence, 'folder': info,
                    'record': record, 'home': meta.get('Home-page') or next(
                        (value.split(',', 1)[1].strip() for value in (meta.get_all('Project-URL') or [])
                         if ',' in value and value.split(',', 1)[0].strip().lower() in ('homepage', 'source', 'source code',
                                                                                        'sources', 'repository')), ''),
                    'texts': sorted(p for p in info.rglob('*') if p.is_file() and LICENCE_FILE.match(p.name)),
                    'source': f'https://pypi.org/project/{name}/{version}/'})
    return out


class Build:
    def __init__(self, stage, msys2=None, python_home=None, python_version=None, site_packages=None, repo=None,
                 pyz_toc=None, offer=None, version='', out=None, strict=True):
        self.stage = Path(stage)
        self.out = Path(out) if out else self.stage
        self.msys2 = Msys2(msys2)
        self.python_home = Path(python_home) if python_home else None
        self.python_version = python_version or platform.python_version()
        self.site = Path(site_packages) if site_packages else None
        self.dists = distributions(site_packages)
        self.repo = Path(repo) if repo else None
        self.pyz_toc, self.offer, self.version, self.strict = pyz_toc, offer, version, strict
        self.problems, self.rows, self.missing = [], [], []
        self.standard = self.msys2.standard_texts()  # whole standard texts on this PC: {id: (file, its MSYS2 path)}
        self.standard_used = {}
        self.used = {}      # key -> project (MSYS2 package, Python package or Python), for the copies
        self.copies = {}    # path under licenses/ -> the file it is a copy of
        self.python_files = {}
        for folder in (self.python_home, self.python_home / 'DLLs') if self.python_home else ():
            for path in sorted(folder.iterdir()) if folder.is_dir() else []:
                if path.is_file():
                    self.python_files.setdefault(path.name.lower(), path)

    # -- which project a file comes from --------------------------------------------------------

    def candidates(self, rel):
        """Projects a program file may come from, by its name and place: [(the project's own file, project)]."""
        name = rel.rsplit('/', 1)[-1].lower()
        found = []
        if rel.lower().startswith('_internal/'):
            inside = rel[len('_internal/'):]
            for dist in self.dists:
                if inside.lower() in dist['record']:
                    found.append((self.site / inside, dist))
            if '/' not in inside and name in self.python_files:
                found.append((self.python_files[name], {'kind': 'python', 'file': name}))
        return found + self.msys2.owners.get(name, [])

    def project_of(self, rel):
        path = self.stage / rel
        found = self.candidates(rel)
        for theirs, project in found:
            if same(path, theirs):
                return project, True
        if found:
            names = ', '.join(sorted({self.title(p) for _, p in found}))
            self.problems.append(f'{rel}: has the name of a file of {names}, but is not that file on this PC '
                                 '(another version?), so its version and source are not known')
            if not self.strict:  # a trial run lists it, marked
                return found[0][1], False
        else:
            self.problems.append(f'{rel}: no entry (not a file of an MSYS2 package, of the Python install or of '
                                 'a Python package, and not in the lists of third_party_notices.py)')
        return None, False

    @staticmethod
    def python_part(project):
        return next((p for p in PYTHON_PARTS if re.search(p[0], project.get('file', ''), re.I)), None)

    def title(self, project):
        if project['kind'] == 'msys2':
            return f"{project['short']} {project['version']} (MSYS2 package)"
        if project['kind'] == 'python-package':
            return f"{project['name']} {project['version']} (Python package)"
        part = self.python_part(project)
        return f'{part[1]} (Python {self.python_version})' if part else f'Python {self.python_version}'

    # -- the licence texts ----------------------------------------------------------------------

    def copy(self, source, target):
        self.copies[target] = Path(source)
        return target

    def texts_of(self, project):
        """The licence texts of a project as paths in the package, each a copy of a file on this PC."""
        if project['kind'] == 'msys2':
            texts = [self.copy(self.msys2.root / text,
                               f"licenses/msys2/{project['short']}/{text.split('/share/licenses/', 1)[1].split('/', 1)[-1]}")
                     for text in project['texts'] if (self.msys2.root / text).is_file()]
        elif project['kind'] == 'python-package':
            texts = [self.copy(text, f"licenses/python-packages/{project['name']}/{text.name}") for text in project['texts']]
        else:
            part = self.python_part(project)
            licence = self.python_home / 'LICENSE.txt' if self.python_home else None
            held = licence and licence.is_file() and (part is None or part[3])
            texts = [self.copy(licence, 'licenses/python/LICENSE.txt')] if held else []
        return texts

    def licence_of(self, project):
        if project['kind'] == 'msys2':
            recorded = ', '.join(project['licence']) or 'not recorded by MSYS2'
            stated = STATED_BY_PROJECT.get(project['base'])
            return f'{recorded} (MSYS2\'s record); {stated} as the project itself states' if stated else recorded
        if project['kind'] == 'python-package':
            return project['licence'] or 'not recorded by the package'
        part = self.python_part(project)
        return part[2] if part else 'PSF-2.0 (Python Software Foundation licence)'

    def is_copyleft(self, project):
        if project['kind'] == 'msys2':
            return copyleft(project['licence'] + [STATED_BY_PROJECT.get(project['base'], '')])
        return project['kind'] == 'python-package' and copyleft([project['licence']])

    def source_of(self, project):
        if project['kind'] == 'msys2':
            return ' - '.join(filter(None, [project['url'], f"the source of this exact build: {project['source']}"]))
        if project['kind'] == 'python-package':
            return ' - '.join(filter(None, [project['home'], f"this version: {project['source']}"]))
        return f'https://www.python.org/ftp/python/{self.python_version}/'

    def cells(self, project, confirmed=True):
        """(project, licence, licence text, source) for the list; remembers the project for the copies."""
        key = (project['kind'], project.get('name') or 'python')
        self.used[key] = project
        texts = self.texts_of(project)
        if texts:
            where = ', '.join(f'`{t}`' for t in texts)
        else:
            where = f'{NOT_FOUND} on the build PC'
            self.missing.append(self.title(project))
            # The licence's standard text, where the project's own file is missing and another package brings it.
            for licence in standard_ids([self.licence_of(project)]):
                if licence in self.standard:
                    target = self.copy(self.standard[licence][0], f'licenses/standard/{licence}.txt')
                    self.standard_used[target] = self.standard[licence][1]
                    where += f'; standard text of {licence}: `{target}`'
                else:
                    where += f'; standard text of {licence}: {NOT_FOUND} on the build PC'
        title = self.title(project) + ('' if confirmed else ' - VERSION NOT CONFIRMED (not the build PC\'s file)')
        licence = self.licence_of(project) + (' - copyleft, see "Source code" below' if self.is_copyleft(project) else '')
        return title, licence, where, self.source_of(project)

    # -- the package's files --------------------------------------------------------------------

    def row(self, file, cells):
        self.rows.append((file,) + tuple(cells))

    def own(self, file, what):
        self.row(file, (what, 'GPL-2.0-or-later', '`LICENSE` (in the package\'s top folder)', OWL_SOURCE))

    def staged(self, file, what, licence, texts, source):
        absent = [t for t in texts if not (self.stage / t).is_file()]
        if absent:
            self.problems.append(f'{file}: its licence text is not in the package ({", ".join(absent)})')
        self.row(file, (what, licence, ', '.join(f'`{t}`' for t in texts), source))

    def walk(self):
        files = sorted(p.relative_to(self.stage).as_posix() for p in self.stage.rglob('*') if p.is_file())
        files = [f for f in files if not f.lower().startswith('licenses/')]
        for rel in files:
            low = rel.lower()
            if not low.endswith(PROGRAM):
                continue
            if low in OWN:
                self.own(rel, OWN[low])
            elif low in VENDOR:
                self.staged(rel, *VENDOR[low])
            elif '/' not in rel and low.endswith('.exe'):
                self.own(rel, 'OWL: the launcher, frozen with PyInstaller (what is inside it: see below)')
            else:
                project, confirmed = self.project_of(rel)
                if project:
                    self.row(rel, self.cells(project, confirmed))
                else:
                    self.row(rel, ('NO ENTRY', '-', '-', '-'))
        # _internal/: everything PyInstaller put there is Python, a Python package, Tcl/Tk or the launcher's own.
        internal = self.stage / '_internal'
        for path in sorted(internal.iterdir()) if internal.is_dir() else []:
            rel, low = f'_internal/{path.name}', path.name.lower()
            if path.is_file() and low.endswith(PROGRAM):
                continue
            if low == 'base_library.zip' or INTERNAL_FOLDERS.get(low) == 'python':
                if low.endswith('.zip'):
                    title, licence, where, source = self.cells({'kind': 'python'})
                    title = f'Python\'s standard library ({title})'
                else:  # named after Tcl's library file, so that it reads as the same part
                    title, licence, where, source = self.cells({'kind': 'python', 'file': 'tcl86t.dll'})
                    title = f'Script library of {title}'
                self.row(rel + ('/' if path.is_dir() else ''), (title, licence, where, source))
            elif INTERNAL_FOLDERS.get(low) == 'own':
                continue
            else:
                dist = next((d for d in self.dists if d['folder'].name.lower() == low
                             or any(r.startswith(low + '/') or r == low for r in d['record'])), None)
                if dist:
                    self.row(rel + ('/' if path.is_dir() else '') + (' (its other files)' if path.is_dir() else ''),
                             self.cells(dist))
                else:
                    self.problems.append(f'{rel}: no entry (not part of an installed Python package, and not a '
                                         'folder third_party_notices.py knows)')
        # FSR 4: AMD's v07 model (since 1.4.1 the whole set of tools/fsr4_assets.sha256) and the shader passes
        # built from it (tools/fsr4_optimize.sh), with AMD's licence next to them.
        model = [f for f in files if f.lower().startswith('fsr4_shaders/') and not f.lower().startswith('fsr4_shaders/opt/')
                 and f.lower() != 'fsr4_shaders/license-fsr4-v07.txt']
        if any(f.lower().startswith('fsr4_shaders/opt/') for f in files) or model:
            licence = 'fsr4_shaders/LICENSE-FSR4-v07.txt'
            if (self.stage / licence).is_file():
                self.copy(self.stage / licence, 'licenses/LICENSE-FSR4-v07.txt')
                where = '`licenses/LICENSE-FSR4-v07.txt` (also next to the files)'
            else:
                where = f'{NOT_FOUND} in the package'
                self.missing.append('AMD FSR 4 shader passes')
            if model:
                self.row(f'fsr4_shaders/ ({len(model)} model files: .spv, .bin, .json)', (
                    'AMD FidelityFX Super Resolution 4, v07 INT8 model (shader passes, initializers, weights, '
                    'manifests) as built by FireBurn/Q2RTX', 'MIT', where,
                    'https://github.com/FireBurn/Q2RTX/tree/ae8d628fae208813172446d1e49ed94150b04658/baseq2/fsr4_shaders '
                    '(tools/fetch_fsr4_assets.sh; SHA-256 of each file in tools/fsr4_assets.sha256)'))
            if any(f.lower().startswith('fsr4_shaders/opt/') for f in files):
                self.row('fsr4_shaders/opt/ (all .spv files)', (
                    'AMD FidelityFX Super Resolution 4, shader passes built from AMD\'s model', 'MIT', where,
                    f'{OWL_SOURCE} (tools/fsr4_optimize.sh builds them; tools/fetch_fsr4_assets.sh names AMD\'s files)'))

    def inside_launcher(self):
        """Python packages frozen inside the launcher program, from PyInstaller's own table of its archive."""
        rows, seen = [], set()
        if not self.pyz_toc or not Path(self.pyz_toc).is_file():
            return None
        table = ast.literal_eval(read(self.pyz_toc))
        modules = next((part for part in table if isinstance(part, list)), [])
        site = str(self.site).replace('\\', '/').lower().rstrip('/') + '/' if self.site else None
        home = str(self.python_home).replace('\\', '/').lower().rstrip('/') + '/' if self.python_home else None
        for entry in modules:
            path = str(entry[1]).replace('\\', '/').lower()
            if site and path.startswith(site):
                inside = path[len(site):]
                dist = next((d for d in self.dists if inside in d['record']), None)
                key = dist['name'] if dist else 'UNKNOWN: ' + inside.split('/')[0]
                if key not in seen:
                    seen.add(key)
                    if dist:
                        rows.append(self.cells(dist))
                    else:
                        self.problems.append(f'frozen in the launcher: {inside} belongs to no installed Python package')
            elif home and path.startswith(home) and 'python' not in seen:
                seen.add('python')
                rows.append((f'Python\'s standard library ({self.title({"kind": "python"})})',) + self.cells({'kind': 'python'})[1:])
        pyinstaller = next((d for d in self.dists if d['name'].lower() == 'pyinstaller'), None)
        if pyinstaller:
            title, licence, where, source = self.cells(pyinstaller)
            rows.append((f'{title}: its start-up code is the launcher program itself', licence, where, source))
        return sorted(rows)

    def source_folders(self):
        """Third-party source folders of the repository the programs are built from, with the licence files in them."""
        rows = []
        if not self.repo:
            return None
        urls = {}
        modules = self.repo / '.gitmodules'
        for path, url in re.findall(r'path\s*=\s*(\S+)\s*\n\s*url\s*=\s*(\S+)', read(modules)) if modules.is_file() else []:
            urls[path] = url
        folders = [self.repo / 'gpu/shadps4']
        for parent in (self.repo / 'gpu/third_party', self.repo / 'third_party'):
            folders += sorted(p for p in parent.iterdir() if p.is_dir()) if parent.is_dir() else []
        for folder in folders:
            if not folder.is_dir():
                continue
            rel = folder.relative_to(self.repo).as_posix()
            texts = [self.copy(p, f'licenses/source/{folder.name}/{p.name}')
                     for p in sorted(folder.iterdir()) if p.is_file() and LICENCE_FILE.match(p.name)]
            if texts:
                where = ', '.join(f'`{t}`' for t in texts)
            else:
                where = f'{NOT_FOUND} as a file in the folder (see the notices at the head of its source files)'
                self.missing.append(f'source folder {rel}')
            source = f'{OWL_SOURCE} (folder {rel})' + (f'; taken from {urls[rel]}' if rel in urls else '')
            rows.append((f'`{rel}`', where, source))
        return rows

    def toolchain(self):
        rows = []
        for short in BUILT_IN_BY_TOOLCHAIN:
            package = self.msys2.packages.get(short)
            if package:
                rows.append(self.cells(package))
            else:
                rows.append((f'{short} (MSYS2 package)', NOT_FOUND, f'{NOT_FOUND} on the build PC', '-'))
                self.missing.append(f'{short} (MSYS2 package)')
        return rows

    # -- writing --------------------------------------------------------------------------------

    def run(self):
        self.walk()
        launcher, folders, toolchain = self.inside_launcher(), self.source_folders(), self.toolchain()
        if self.problems and self.strict:
            raise Problems(self.problems)
        origins = [f'- `{target}`: a copy of MSYS2\'s `{source}`' for target, source in sorted(self.standard_used.items())]
        for target, source in sorted(self.copies.items()):
            (self.out / target).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, self.out / target)
        text = self.page(launcher, folders, toolchain, origins)
        (self.out / NOTICES).parent.mkdir(parents=True, exist_ok=True)
        (self.out / NOTICES).write_bytes(text.encode('utf-8'))
        return {'files': len(self.rows), 'texts': len(self.copies), 'missing': sorted(set(self.missing)),
                'problems': self.problems}

    def page(self, launcher, folders, toolchain, origins):
        def table(head, rows):
            clean = [[str(cell).replace('|', '/').replace('\n', ' ') for cell in row] for row in rows]
            return ['| ' + ' | '.join(head) + ' |', '|' + ' --- |' * len(head)] + ['| ' + ' | '.join(row) + ' |' for row in clean]

        lines = [f'# Third-party notices{" - Killzone Shadow Fall " + self.version if self.version else ""}', '',
                 'This package holds programs and libraries of other projects. This list names each of them, its '
                 'licence, the licence texts in this folder and where its source code can be obtained.', '',
                 'It is made when the package is built, from the files that are in the package '
                 '(packaging/windows/third_party_notices.py). Every licence text here is a copy of a file on the '
                 f'build PC. Where a project brought no licence file, the list says "{NOT_FOUND}".', '',
                 '## Program files in this package', '']
        lines += table(['File', 'Project and version', 'Licence', 'Licence text', 'Source code'],
                       [(f'`{row[0]}`',) + row[1:] for row in self.rows])
        if launcher is not None:
            lines += ['', '## Inside the launcher program', '',
                      'The launcher is one program file with these Python parts inside it (PyInstaller\'s own table).', '']
            lines += table(['Project and version', 'Licence', 'Licence text', 'Source code'], launcher)
        if folders is not None:
            lines += ['', '## Source code of other projects built into the game programs', '',
                      'Folders of the OWL source code that hold the code of other projects. No licence is named '
                      'here from memory: the licence is what the copied files say.', '']
            lines += table(['Folder', 'Licence text', 'Source code'], folders)
        lines += ['', '## Built into every program by the compiler', '',
                  'Runtime parts the MSYS2 CLANG64 compiler links into each program it builds (a fixed list: '
                  'they are in no file list).', '']
        lines += table(['Project and version', 'Licence', 'Licence text', 'Source code'], toolchain)
        if origins:
            lines += ['', '## Standard licence texts', '',
                      'Whole standard texts, for the projects whose package brought no licence file of its own:', ''] + origins
        missing = sorted(set(self.missing))
        lines += ['', '## Licence texts that were not found', '']
        lines += [f'- {name}' for name in missing] if missing else ['None: every project brought a licence file.']
        if missing:
            lines += ['', 'These projects installed no licence file on the build PC. Their licence is named in the '
                      'tables above as their package records it, and their own notice files are in their source code.']
        offer = read(self.offer).strip() if self.offer and Path(self.offer).is_file() else ''
        if offer:
            lines += ['', offer.replace('{version}', self.version or 'this version')]
        return '\n'.join(lines) + '\n'


def check_zip(path):
    """What is wrong with a finished zip: program files without an entry, licence texts the list names that
    are not in the zip. An empty list when all is well."""
    with zipfile.ZipFile(path) as z:
        names = [n for n in z.namelist() if not n.endswith('/')]
        tops = {n.split('/', 1)[0] for n in names}
        top = tops.pop() + '/' if len(tops) == 1 else ''
        inside = {n[len(top):] for n in names}
        if NOTICES not in inside:
            return [f'{NOTICES} is not in the zip (packaging/windows/third_party_notices.py did not run)']
        text = z.read(top + NOTICES).decode('utf-8', 'replace')
    listed, texts = set(), set()
    section = ''
    for line in text.splitlines():
        if line.startswith('## '):
            section = line
        cells = [c.strip() for c in line.strip().strip('|').split(' | ')] if line.startswith('| ') else []
        if section == '## Program files in this package' and cells and cells[0].startswith('`'):
            listed.add(cells[0].strip('`').lower())
            if 'NO ENTRY' in cells[1] or 'NOT CONFIRMED' in cells[1]:
                texts.add('!' + cells[0])
        texts.update(re.findall(r'`(licenses/[^`]+)`', line))
    problems = [f'{name}: a program file without an entry in {NOTICES}' for name in sorted(inside)
                if name.lower().endswith(PROGRAM) and name.lower() not in listed]
    problems += [f'{name[1:]}: listed without a known project or version' for name in sorted(texts) if name.startswith('!')]
    problems += [f'{name}: named in {NOTICES} but not in the zip' for name in sorted(texts)
                 if not name.startswith('!') and name not in inside]
    return problems


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--stage', help='the staged package folder')
    parser.add_argument('--msys2', help='the MSYS2 install (C:\\msys64)')
    parser.add_argument('--python-home', default=sys.base_prefix, help='the Python the launcher is frozen with')
    parser.add_argument('--python-version', default=None)
    parser.add_argument('--site-packages', help='site-packages of the freezing environment (out/pyenv)')
    parser.add_argument('--repo', help='this repository')
    parser.add_argument('--pyz-toc', help="PyInstaller's PYZ-00.toc of the launcher")
    parser.add_argument('--offer', help='text file with the source code paragraph')
    parser.add_argument('--version', default='', help='the OWL version, for the title')
    parser.add_argument('--out', help='write licenses/ there and leave the package folder alone (a trial run)')
    parser.add_argument('--loose', action='store_true', help='a trial run: write the list even with problems')
    parser.add_argument('--check-zip', help='check a finished zip and write nothing')
    args = parser.parse_args(argv)
    if args.check_zip:
        problems = check_zip(args.check_zip)
        print('\n'.join(problems) if problems else f'{NOTICES}: every program file of the zip has its entry')
        return 1 if problems else 0
    if not args.stage:
        parser.error('--stage or --check-zip is needed')
    build = Build(args.stage, args.msys2, args.python_home, args.python_version, args.site_packages, args.repo,
                  args.pyz_toc, args.offer, args.version, args.out, strict=not args.loose)
    try:
        result = build.run()
    except Problems as error:
        print('Third-party notices: the package holds program files without an entry:', file=sys.stderr)
        print('\n'.join('  ' + p for p in error.problems), file=sys.stderr)
        return 1
    print(f"Third-party notices: {result['files']} entries, {result['texts']} licence texts copied, "
          f"{len(result['missing'])} projects without a licence file ({NOT_FOUND})")
    for problem in result['problems']:
        print('  PROBLEM ' + problem)
    return 0


if __name__ == '__main__':
    sys.exit(main())
