# SPDX-License-Identifier: GPL-2.0-or-later
"""Plain facts about the game's files, so a bug report can say which build a player has without anyone
sending the files: sizes, SHA-256 hashes, which known build the eboot.bin is, whether dlcldr.prx and
sce_discmap_patch.plt are there, and the export NIDs of dlcldr.prx.

Never contents: a hash identifies a file, it does not carry it. Nothing here writes, copies or sends
anything; every file is only read (streaming, 1 MiB at a time). Used by the launcher's Check my setup,
the support file, the "Copy summary" button and run.py (the "Game files:" lines of game.log).

collect(game_dir, update_dir) -> facts (a dict); lines(facts) -> plain English lines; every function
returns data and never raises on a missing or unreadable file (the fact is then "not there" / "unreadable").
"""
import hashlib
import os
from pathlib import Path

# The US 01.81 eboot.bin OWL is made for (CUSA00190), and the other PKG-extractor build that loads
# dlcldr.prx (issues #5 and #19, #129): same size class and code layout, different hash.
EBOOT_0181_SHA256 = '434e9ac17a2b31fd2e62e7b1f8e2df03b56ee49ca95c5685b0b74431290b2e9f'
EBOOT_0181_SIZE = 30105638
EBOOT_DLCLDR_SHA256 = 'ed2ca08db822e7d9d4cd35de5934241e53ebf47297e4b21aa23c268e2f50e06a'
KNOWN_EBOOTS = {EBOOT_0181_SHA256: 'us0181', EBOOT_DLCLDR_SHA256: 'dlcldr'}
EXPORT_CAP = 300   # NIDs written per module (dlcldr.prx has a handful; the cap protects the log)


def _long(path):
    text = os.path.abspath(str(path))
    if os.name == 'nt' and not text.startswith('\\\\'):
        text = '\\\\?\\' + text
    return text


def sha256_of(path):
    """Hex SHA-256 of a file read in blocks, or '' when it cannot be read."""
    digest = hashlib.sha256()
    try:
        with open(_long(path), 'rb') as f:
            for block in iter(lambda: f.read(1 << 20), b''):
                digest.update(block)
    except OSError:
        return ''
    return digest.hexdigest()


def file_facts(path, hashed=True):
    """{'present', 'size', 'sha256'} of one file ('sha256' is '' when it is not hashed or cannot be read)."""
    try:
        size = os.stat(_long(path)).st_size
    except OSError:
        return {'present': False, 'size': 0, 'sha256': ''}
    return {'present': True, 'size': size, 'sha256': sha256_of(path) if hashed else ''}


def eboot_kind(facts):
    """'missing', 'unreadable', 'us0181' (the build OWL is made for), 'dlcldr' (the other extractor's build)
    or 'other' (a hash OWL has not seen)."""
    if not facts['present']:
        return 'missing'
    if not facts['sha256']:
        return 'unreadable'
    return KNOWN_EBOOTS.get(facts['sha256'], 'other')


def prx_exports(path):
    """(names, error): the export NIDs ('NID#library#module') of a PRX, read only through scripts/link_modules.py,
    the parser the game's own start uses. (None, reason) when it cannot be read; never a guess."""
    try:
        import link_modules
        parsed = link_modules.module(path)
        names = sorted(f"{s['name']}" for s in parsed['symbols'] if s['section'] and s['identity'])
        return names, ''
    except Exception as error:  # noqa: BLE001  (a short or odd file: the parser says why in a few words)
        return None, f'{type(error).__name__}: {str(error)[:120]}'


def collect(game_dir, update_dir='', exports=True):
    """The facts of one game folder (and its update folder, whose files win like in the game)."""
    roots = [Path(p) for p in (update_dir, game_dir) if p]

    def first(name):
        for root in roots:
            candidate = root / name
            if os.path.isfile(_long(candidate)):
                return candidate
        return roots[-1] / name if roots else Path(name)

    eboot_path = first('eboot.bin')
    eboot = file_facts(eboot_path)
    eboot['kind'] = eboot_kind(eboot)
    eboot['size_ok'] = eboot['size'] == EBOOT_0181_SIZE
    eboot['where'] = str(eboot_path.parent)
    dlcldr_path = first('dlcldr.prx')
    dlcldr = file_facts(dlcldr_path)
    dlcldr['exports'], dlcldr['exports_error'] = None, ''
    if dlcldr['present'] and exports:
        dlcldr['exports'], dlcldr['exports_error'] = prx_exports(dlcldr_path)
    discmap = file_facts(first('sce_discmap_patch.plt'), hashed=False)
    return {'eboot': eboot, 'dlcldr': dlcldr, 'discmap_patch': discmap}


def short(sha):
    return f'{sha[:8]}…{sha[-4:]}' if sha else '?'


def lines(facts, full=False):
    """Plain English lines for game.log, the support file and the copied summary. full: the whole hash and all
    export NIDs; else the short hash form."""
    e, d, p = facts['eboot'], facts['dlcldr'], facts['discmap_patch']
    sha = (lambda s: s or '?') if full else short
    kinds = {'us0181': 'the US 01.81 build OWL is made for', 'dlcldr': 'the other extractor build (it loads dlcldr.prx)',
             'other': 'a build OWL has not seen', 'unreadable': 'unreadable', 'missing': 'missing'}
    if e['present']:
        out = [f"eboot.bin: {e['size']:,} bytes{'' if e['size_ok'] else ' (01.81 is ' + format(EBOOT_0181_SIZE, ',') + ')'}, "
               f"SHA-256 {sha(e['sha256'])}: {kinds[e['kind']]}"]
    else:
        out = ['eboot.bin: missing']
    if d['present']:
        out.append(f"dlcldr.prx: {d['size']:,} bytes, SHA-256 {sha(d['sha256'])}")
        names = d.get('exports')
        if names is None:
            out.append(f"dlcldr.prx exports: could not be read ({d.get('exports_error') or 'not read'})")
        else:
            limit = EXPORT_CAP if full else 8
            out.append(f"dlcldr.prx exports: {len(names)}" + (': ' + ', '.join(names[:limit]) if names else '')
                       + ('' if len(names) <= limit else f' (+{len(names) - limit} more)'))
    else:
        out.append('dlcldr.prx: not there')
    out.append(f"sce_discmap_patch.plt: {p['size']:,} bytes" if p['present'] else 'sce_discmap_patch.plt: not there')
    return out


if __name__ == '__main__':
    import sys
    for line in lines(collect(*sys.argv[1:3]), full=True):
        print(line)
