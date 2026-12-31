#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Finds language files of a dump that hold another file's bytes, and stands an intact language in for them.

Some copies of the European release (CUSA00002) keep every name and size, but in all languages except
one the campaign's speech and text files hold a repeated piece of some other file. The game then stops
on the campaign's first loading screen ("could not load the data file cache:lumps/..."), whatever port runs it,
and nothing can bring the lost data back: it is not in the .pkg either.

What still works: the menus and the HUD usually come whole from the 01.81 update, in every language. So the game
keeps the chosen language and only the damaged files are taken from a language that is whole. This changes
the combined view the game is started from, never the dump.
"""
import os
from pathlib import Path
import re
import struct
import sys

from dlc_keys import decompress
from mods import expand, is_link, make_link

MAGIC = 0xcb10c183
LANGUAGES = ('english', 'french', 'spanish', 'german', 'italian', 'dutch', 'portuguese', 'russian', 'korean', 'japanese',
             'finnish', 'swedish', 'danish', 'norwegian', 'polish', 'tur', 'turkish', 'arabic')
IDS = {'japanese': 0, 'english': 1, 'french': 2, 'spanish': 3, 'german': 4, 'italian': 5, 'dutch': 6, 'portuguese': 7,
       'russian': 8, 'korean': 9, 'finnish': 12, 'swedish': 13, 'danish': 14, 'norwegian': 15, 'polish': 16, 'tur': 19,
       'turkish': 19, 'arabic': 21}
HEAD = 4096


def block_sizes(f, size):
    """(block size, total, compressed block sizes) of a .core file, or None when it is not one that adds up."""
    head = f.read(32)
    if len(head) < 32 or struct.unpack_from('<I', head)[0] != MAGIC:
        return None
    block, total = struct.unpack_from('<IQ', head, 4)
    count = -(-total // block) if block else 0
    if not 0 < count <= size // 4:
        return None
    table = f.read(4 * count)
    if len(table) < 4 * count:
        return None
    sizes = struct.unpack(f'<{count}I', table)
    return (block, total, sizes) if 32 + 4 * count + sum(sizes) == size else None


def intact(path):
    """Whether a .core file's own header describes a file of its size."""
    try:
        with open(path, 'rb') as f:
            return block_sizes(f, os.path.getsize(path)) is not None
    except OSError:
        return False


def folder_files(folder):
    try:
        return {entry.name: Path(entry.path) for entry in os.scandir(folder) if entry.is_file()}
    except OSError:
        return {}


def shared_streams(root, language):
    """Speech streams of a language whose start is the same as another one's: they hold no sound of their own."""
    heads = {}
    for name, path in folder_files(root / 'streams').items():
        if name.startswith(f'localized.{language}.') and path.stat().st_size > HEAD:
            with open(path, 'rb') as f:
                heads.setdefault(f.read(HEAD), []).append(name)
    return {name for names in heads.values() if len(names) > 2 for name in names}


def damaged(root, language):
    """The .core files in lumps/<language> of a game folder (localcachepink) that the game cannot use."""
    root = Path(root)
    files = {name: path for name, path in folder_files(root / 'lumps' / language).items() if name.endswith('.core')}
    bad = {name for name, path in files.items() if not intact(path)}
    if bad and (silent := shared_streams(root, language)):
        pattern = re.compile(rb'cache:streams/(localized\.[a-z0-9_.]+?\.corestream)')
        for name in files.keys() - bad:
            if files[name].stat().st_size < 1024:
                continue  # map names: no speech
            try:
                used = {match.decode() for match in pattern.findall(decompress(files[name].read_bytes()))}
            except (ValueError, IndexError, OSError):
                bad.add(name)
                continue
            if used & silent:
                bad.add(name)
    return bad


def languages(root):
    """The language folders a game folder has."""
    try:
        names = {entry.name for entry in os.scandir(Path(root) / 'lumps') if entry.is_dir()}
    except OSError:
        return []
    return [name for name in LANGUAGES if name in names]


def whole_language(root, but=''):
    """The first language without a damaged file, or ''."""
    for name in languages(root):
        files = folder_files(Path(root) / 'lumps' / name)
        if name != but and any(f.startswith('assets_description.defaultsp_') for f in files) and not damaged(root, name):
            return name
    return ''


def stand_in(view, language):
    """Puts the files of a whole language in place of the damaged ones of the chosen language, in the view.
    (whole language, files replaced); ('', files) when no language is whole; ('', []) when all is well."""
    from game_update import remove
    root = Path(view) / 'localcachepink'
    bad = sorted(damaged(root, language))
    if not bad:
        return '', []
    donor = whole_language(root, language)
    if not donor:
        return '', bad
    for folder in (root, root / 'lumps', root / 'lumps' / language):
        expand(folder)
    for name in bad:
        for file in (name, name + '.patch'):  # an update's changes fit only the file they were made for
            target, source = root / 'lumps' / language / file, root / 'lumps' / donor / file
            if target.exists() or is_link(target):
                remove(target)
            if source.exists():
                make_link(target, source.resolve(), is_dir=False)
    return donor, bad


def linked_view(game, out):
    """A folder of links to a game folder (for a dump whose update was copied into it)."""
    import tempfile
    view = Path(tempfile.mkdtemp(prefix='gu-', dir=out))
    for entry in Path(game).iterdir():
        make_link(view / entry.name, entry.resolve(), is_dir=entry.is_dir())
    return view


def main():
    root = Path(sys.argv[1]) / 'localcachepink'
    for name in languages(root):
        bad = damaged(root, name)
        print(f'{name}: {"whole" if not bad else f"{len(bad)} damaged files"}')


if __name__ == '__main__':
    main()
