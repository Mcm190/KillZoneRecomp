#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Merge loose-file mods through links, preserving the original game and mod files."""
import argparse
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile

def child(folder, name):
    """`name` inside `folder`, matching an existing entry case-insensitively (mods made on
    Windows often differ from the game's lower-case names)."""
    folder = Path(folder)
    for entry in (folder.iterdir() if folder.is_dir() else ()):
        if entry.name.casefold() == name.casefold():
            return entry
    return folder / name


def content_root(folder):
    """(root, prefix): where a mod's files are and the game path they go to, or None.

    Accepted layouts: <mod>/dvdroot_ps4, <mod>/app0/dvdroot_ps4 and one wrapper folder around
    either (an archive extracted into a folder of its name)."""
    folder = Path(folder)
    if not folder.is_dir():
        return None
    for wrapper in ('', 'app0'):
        base = child(folder, wrapper) if wrapper else folder
        dvdroot = child(base, 'dvdroot_ps4')
        if dvdroot.is_dir():
            return base, ''
    entries = [e for e in folder.iterdir() if not e.name.startswith('.')]
    folders = [e for e in entries if e.is_dir()]
    if len(folders) == 1 and not [e for e in entries if e.is_file() and
                                  e.suffix.casefold() not in ('.txt', '.md', '.jpg', '.png', '.ini')]:
        return content_root(folders[0])
    return None


def discover(root):
    """Named mods: folders of `root` with an accepted layout (content_root)."""
    root = Path(root)
    if not root.is_dir():
        return []
    return sorted((p.name for p in root.iterdir() if p.is_dir() and content_root(p)),
                  key=lambda name: (name.casefold(), name))


def selected(root, config):
    available = discover(root)
    if not config or not Path(config).is_file():
        return available
    settings = json.loads(Path(config).read_text())
    disabled_names = settings.get('disabled', [])
    if not isinstance(disabled_names, list) or not all(isinstance(n, str) for n in disabled_names):
        raise ValueError('Disabled mods must be a list of folder names')
    disabled = set(disabled_names)
    order = settings.get('order', [])
    if not isinstance(order, list) or not all(isinstance(n, str) for n in order):
        raise ValueError('Mod order must be a list of folder names')
    # New folders are enabled automatically and appended in alphabetical order.
    return list(dict.fromkeys(n for n in [*order, *available]
                             if n in available and n not in disabled))


def mod_files(folder):
    """(game path, source) of every file a mod replaces or adds under dvdroot_ps4."""
    layout = content_root(folder)
    if not layout:
        raise ValueError(f'{folder}: expected dvdroot_ps4 (or chr/, parts/, ...) inside the mod folder')
    root, prefix = layout
    root = root.resolve()
    for directory, folders, files in os.walk(root, followlinks=False):
        directory = Path(directory)
        for name in [*folders, *files]:
            entry = directory / name
            # os.walk(followlinks=False) still descends into Windows junctions (they are not
            # symlinks), which would let a mod reach outside its folder; reject them too.
            if entry.is_symlink() or (hasattr(entry, 'is_junction') and entry.is_junction()):
                raise ValueError(f'Mod links are unsupported: {entry}')
        for name in sorted(files):
            source = directory / name
            relative = Path(prefix) / source.relative_to(root) if prefix else source.relative_to(root)
            # Readme/metadata stay outside the mounted game. This loader handles assets;
            # executable patches use the existing patch compiler, with address validation.
            if relative.parts[0].casefold() != 'dvdroot_ps4':
                if relative.parts[0].casefold() in ('eboot.bin', 'sce_module', 'sce_sys'):
                    raise ValueError(f'Executable/system replacement is unsupported: {source}')
                continue
            if not source.is_file():
                raise ValueError(f'Not a regular mod file: {source}')
            yield relative, source


def conflicts(root, names):
    """Files more than one of `names` (in load order) replaces: [(game path, [mods])], the last
    mod of each list wins. Paths match case-insensitively, as in build_overlay; unreadable mods
    are skipped."""
    owners = {}
    for name in names:
        try:
            for relative, _source in mod_files(Path(root) / name):
                key = relative.as_posix().casefold()
                owners.setdefault(key, (relative.as_posix(), []))[1].append(name)
        except (OSError, ValueError):
            continue
    return sorted((path, mods) for path, mods in owners.values() if len(mods) > 1)


def apply_preset(preset, available):
    """(order, disabled) of a saved preset for the mods present now: missing ones are dropped,
    new ones go last and enabled."""
    order = preset.get('order') if isinstance(preset.get('order'), list) else []
    disabled = preset.get('disabled') if isinstance(preset.get('disabled'), list) else []
    order = list(dict.fromkeys(n for n in [*order, *available] if n in available))
    return order, [n for n in disabled if n in available]


# Windows without the symlink privilege (Developer Mode off): directories become junctions,
# files hard links (copies across volumes). Those are not symlinks, so the overlay remembers
# what it linked and where to.
LINKED = {}


def windows_long(path):
    """path as text in the \\\\?\\ form (Windows), which file calls accept past 260 characters
    even with the LongPathsEnabled policy off; network paths become \\\\?\\UNC\\. Elsewhere
    the plain text."""
    text = str(path)
    if os.name != 'nt' or text.startswith('\\\\?\\') or text.startswith('\\\\.\\'):
        return text
    text = os.path.abspath(text)
    if text.startswith('\\\\'):
        return '\\\\?\\UNC\\' + text[2:]
    return '\\\\?\\' + text


def windows_nt_target(path):
    """The NT form (\\??\\C:\\...) a junction stores for a folder given in any form. Issue #24:
    _winapi.CreateJunction puts \\??\\ before a \\\\?\\ path as it is, and every file read
    through such a junction fails with "[Errno 22] Invalid argument"."""
    text = windows_long(path)
    while text.startswith('\\\\?\\\\\\?\\'):
        text = text[4:]
    if text.startswith('\\\\?\\UNC\\') or text.startswith('\\\\.\\'):
        raise OSError(22, 'a junction cannot point to a network folder', str(path))
    return '\\??\\' + text[4:]


def create_junction(link, target):
    """A junction at link to the folder target, for paths of any length and form (Windows). Unlike
    _winapi.CreateJunction it takes \\\\?\\ paths, so neither path is limited to 260 characters.
    Drives that cannot hold one (exFAT, FAT32: no reparse points) raise OSError, with no folder left."""
    import ctypes
    from ctypes import wintypes
    substitute = windows_nt_target(target)
    printed = substitute[4:]
    names = (substitute + '\0' + printed + '\0').encode('utf-16-le')
    # REPARSE_DATA_BUFFER, MountPointReparseBuffer: tag, data length, reserved, then the offsets and
    # lengths (bytes) of the substitute and print names, then both names with their terminators.
    sub_bytes, print_bytes = len(substitute) * 2, len(printed) * 2
    body = (sub_bytes + 2 + print_bytes + 2)
    import struct
    data = struct.pack('<IHHHHHH', 0xA0000003, 8 + body, 0, 0, sub_bytes, sub_bytes + 2, print_bytes) + names
    if len(data) > 16 * 1024:
        raise OSError(36, 'the folder path is too long for a junction', str(target))
    kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel32.CreateFileW.restype = wintypes.HANDLE
    kernel32.CreateFileW.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                                     wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE)
    kernel32.DeviceIoControl.argtypes = (wintypes.HANDLE, wintypes.DWORD, wintypes.LPVOID, wintypes.DWORD,
                                         wintypes.LPVOID, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD),
                                         wintypes.LPVOID)
    kernel32.CloseHandle.argtypes = (wintypes.HANDLE,)
    where = windows_long(link)
    os.mkdir(where)
    handle = kernel32.CreateFileW(where, 0x40000000, 0, None, 3, 0x02000000 | 0x00200000, None)
    if handle in (None, wintypes.HANDLE(-1).value):
        error = ctypes.get_last_error()
        os.rmdir(where)
        raise ctypes.WinError(error)
    try:
        buffer = ctypes.create_string_buffer(data, len(data))
        returned = wintypes.DWORD()
        if not kernel32.DeviceIoControl(handle, 0x000900A4, buffer, len(data), None, 0, ctypes.byref(returned), None):
            error = ctypes.get_last_error()
            kernel32.CloseHandle(handle)
            handle = None
            os.rmdir(where)
            raise OSError(error, f'the drive cannot hold a junction ({ctypes.FormatError(error).strip()})', str(link))
    finally:
        if handle is not None:
            kernel32.CloseHandle(handle)


def make_link(link, target, is_dir=None, junction=True):
    """A link at link to target: a symlink, or on Windows without the symlink privilege a junction
    (folders) or a hard link (files; a copy across drives). Whether target is a folder is read
    through its \\\\?\\ form: a plain path past 260 characters reads as missing when Windows'
    LongPathsEnabled policy is off, and a folder would get a file link (issue #24). is_dir: the caller's
    answer when it knows better. junction=False: a folder that cannot be linked by a symlink is refused (a
    junction cannot point at a network share: it is created, and every read through it fails with Errno 22)."""
    folder = Path(windows_long(target)).is_dir() if is_dir is None else is_dir
    try:
        link.symlink_to(target, target_is_directory=folder)
        return
    except OSError:
        if os.name != 'nt':
            raise
    if folder and not junction:
        raise OSError(1, 'a symbolic link to this folder needs Developer Mode (a junction cannot point at a '
                      'network share)', str(target))
    if folder:
        create_junction(link, target)
    else:
        try:
            os.link(windows_long(target), windows_long(link))
        except OSError:
            shutil.copy2(windows_long(target), windows_long(link))
    LINKED[str(link)] = target


def symlinks_work(directory):
    probe = Path(tempfile.mkdtemp(prefix='link-test-', dir=directory))
    try:
        (probe / 'link').symlink_to(probe, target_is_directory=True)
        return True
    except OSError:
        return False
    finally:
        shutil.rmtree(probe, ignore_errors=True)


def is_link(path):
    return path.is_symlink() or str(path) in LINKED or (hasattr(path, 'is_junction') and path.is_junction())


def link_target(path):
    return LINKED.get(str(path)) or path.resolve(strict=True)


def remove_link(path):
    if hasattr(path, 'is_junction') and path.is_junction():
        os.rmdir(path)
    else:
        path.unlink()
    LINKED.pop(str(path), None)


def expand(directory):
    """Materialize one directory level; never write through a directory link."""
    if is_link(directory):
        target = link_target(directory)
        if not target.is_dir():
            raise ValueError(f'File/directory conflict at {directory.name}')
        remove_link(directory)
        directory.mkdir()
        for entry in target.iterdir():
            make_link(directory / entry.name, entry)
    elif directory.exists() and not directory.is_dir():
        raise ValueError(f'File/directory conflict at {directory.name}')
    else:
        directory.mkdir(exist_ok=True)


def build_overlay(game, out, mods):
    game = Path(game).resolve(strict=True)
    replacements = []
    owners = {}
    for name, root in mods:
        count = 0
        for relative, source in mod_files(root):
            key = relative.as_posix().casefold()
            if key in owners:
                print(f'Mods: {relative}: {owners[key]} -> {name}', file=sys.stderr)
            owners[key] = name
            replacements.append((relative, source))
            count += 1
        print(f'Mods: {name}: {count} files', file=sys.stderr)
    if not replacements:
        return game
    out = Path(out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    if os.name == 'nt' and not symlinks_work(out) and out.drive.casefold() != game.drive.casefold():
        # Hard links only reach files on the same volume: the overlay goes beside the game.
        out = game.parent
    overlay = Path(tempfile.mkdtemp(prefix='mod-game-', dir=out))
    try:
        for entry in game.iterdir():
            make_link(overlay / entry.name, entry)
        replaced = added = 0
        for relative, source in replacements:
            # Each component takes the game's spelling when it exists in another case.
            parent = overlay
            for part in relative.parts[:-1]:
                parent = child(parent, part)
                expand(parent)
            destination = child(parent, relative.parts[-1])
            if is_link(destination):
                replaced += link_target(destination).is_relative_to(game)
                remove_link(destination)
            elif destination.exists():
                raise ValueError(f'File/directory conflict: {relative}')
            else:
                added += 1
            make_link(destination, source)
        print(f'Mods: {replaced} game files replaced, {added} added', file=sys.stderr)
        return overlay
    except BaseException:
        shutil.rmtree(overlay)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game', type=Path)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--mods-dir', required=True, type=Path)
    parser.add_argument('--config', type=Path)
    parser.add_argument('--enabled', choices=('0', '1'), default='1')
    args = parser.parse_args()
    layers = []
    if args.enabled == '1':
        # shadPS4's loose overlay convention, beside the original game.
        legacy = Path(str(args.game.resolve()) + '-mods')
        if legacy.is_dir():
            layers.append((legacy.name, legacy))
        # A directly selected loose overlay is also accepted.
        if child(args.mods_dir, 'dvdroot_ps4').is_dir():
            layers.append((args.mods_dir.name, args.mods_dir))
        else:
            for name in selected(args.mods_dir, args.config):
                layers.append((name, args.mods_dir / name))
    print(build_overlay(args.game, args.out, layers))


if __name__ == '__main__':
    try:
        main()
    except (OSError, ValueError, TypeError) as error:
        print(f'Mods: {error}', file=sys.stderr)
        sys.exit(1)
