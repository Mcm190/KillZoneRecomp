"""Read-only combined view of a dumped base game and its separate update folder.

The update (eboot.bin, sce_sys, ...) is laid over the base game in a temporary folder, so
neither dump is modified. Whatever the update does not touch is linked as a whole (a symlink,
or a junction / hard link on Windows without the symlink privilege, see mods.make_link), so
a 47 GB game costs a handful of links. Names are matched without regard to case.
"""
import os
from pathlib import Path
import shutil
import tempfile

from mods import is_link, remove_link, windows_long
from mods import make_link as link_to


# When the links of a view cannot be read (issue #24: "[Errno 22]" opening sce_module/libc.prx), the
# view is made again with every file and folder up to this size copied instead of linked (the
# game's sce_module, sce_sys, prx and interface folders are about 200 MB; the 48 GB lumps and the
# movies stay links). The copies are made in the view, never in the dumps.
COPY_LIMIT = 256 << 20
copy_limit = 0  # set by create_view for one view


def tree_size(path, limit):
    """Bytes in a file or folder, counting stops past limit (then limit + 1)."""
    path = str(path)
    try:
        if not os.path.isdir(path):
            return os.path.getsize(path)
        total = 0
        for root, _, names in os.walk(path):
            for name in names:
                total += os.path.getsize(os.path.join(root, name))
                if total > limit:
                    return limit + 1
        return total
    except OSError:
        return limit + 1


def make_link(link, target):
    """mods.make_link, which takes the view's \\\\?\\ paths (long_path) for any length (issue #24:
    a junction made from such a path by _winapi.CreateJunction cannot be read, and a folder past
    260 characters read as missing got a file link). A symlink keeps the plain form of a short
    target, as before. With copy_limit set a small target is copied instead."""
    text = str(target)
    plain = text[4:] if text.startswith('\\\\?\\') and not text.startswith('\\\\?\\UNC\\') else text
    if copy_limit and tree_size(windows_long(target), copy_limit) <= copy_limit:
        source = windows_long(target)
        if Path(source).is_dir():
            shutil.copytree(source, windows_long(link), symlinks=False)
        else:
            shutil.copy2(source, windows_long(link))
        return
    link_to(link, Path(plain if len(plain) < 240 else text))


def overlay(source, dest):
    """Lays source over dest: its files replace dest's, folders are merged, names are
    case-insensitive. dest holds links to the base; a folder both have is made a real one."""
    entries = {entry.name.casefold(): entry for entry in dest.iterdir()}
    for item in source.iterdir():
        match = entries.get(item.name.casefold(), dest / item.name)
        if item.is_dir() and match.exists() and match.is_dir():
            if is_link(match):  # a linked folder of the base: replace the link by a merged copy
                inner = match.resolve(strict=True)
                remove(match)
                match.mkdir()
                for child in inner.iterdir():
                    make_link(match / child.name, child)
            overlay(item, match)
        else:
            if match.exists() or is_link(match):
                remove(match)
            make_link(match, item)


def remove(path):
    """Removes a file, link or folder of a view without following links into the dumps."""
    path = Path(path)
    if is_link(path):
        # remove_link also drops the entry the Windows junction/hard-link fallback recorded in
        # mods.LINKED; without it is_link() keeps reporting a recreated real folder as a link.
        remove_link(path)
    elif path.is_dir():
        for child in list(path.iterdir()):
            remove(child)
        path.rmdir()
    else:
        path.unlink()


def long_path(path):
    """path in the \\\\?\\ form on Windows: Decima's lump names are ~130 characters, so a view
    inside a deep port folder passes MAX_PATH, which plain paths only allow with the
    LongPathsEnabled policy. Network (\\\\server) and already prefixed paths stay as they are."""
    text = os.path.abspath(str(path))
    if os.name != 'nt' or text.startswith('\\\\'):
        return Path(text)
    return Path('\\\\?\\' + text)


def create_view(base, update, out, copy=False):
    """The folder holding base with update over it, made in out; the caller removes it. With copy
    the small files and folders are copied instead of linked (see COPY_LIMIT)."""
    global copy_limit
    copy_limit = COPY_LIMIT if copy else 0
    try:
        return _create_view(base, update, out)
    finally:
        copy_limit = 0


def _create_view(base, update, out):
    from patches import game_title_id
    base, update = Path(base).resolve(), Path(update).resolve()
    base_id, update_id = game_title_id(base), game_title_id(update)
    if not base_id or base_id != update_id:
        raise ValueError(f'Game and update are not the same title: {base_id} / {update_id}')
    if base == update or base in update.parents or update in base.parents:
        raise ValueError('Choose two separate folders for the game and its update')
    if not (update / 'eboot.bin').is_file():
        raise ValueError('The update folder needs eboot.bin and sce_sys/param.sfo')
    Path(out).mkdir(parents=True, exist_ok=True)
    target = Path(tempfile.mkdtemp(prefix='gu-', dir=out))
    view = long_path(target)
    try:
        for entry in long_path(base).iterdir():
            make_link(view / entry.name, entry)
        overlay(long_path(update), view)
    except BaseException:
        remove_view(target)
        raise
    return target


def remove_view(path):
    """Deletes a view made by create_view (the dumps stay untouched)."""
    path = long_path(path)
    if path.exists():
        remove(path)


def readable(path):
    """Whether one byte can be read from the file (the error, or None)."""
    try:
        with open(path, 'rb') as f:
            f.read(1)
    except OSError as error:
        return error
    return None


def first_file(folder, depth=6):
    """Some file inside a folder (found through its links), or None."""
    try:
        entries = sorted(os.scandir(folder), key=lambda e: e.name)
    except OSError:
        return None
    for entry in entries:
        if entry.is_file():
            return Path(entry.path)
    for entry in entries:
        if depth and entry.is_dir():
            found = first_file(entry.path, depth - 1)
            if found:
                return found
    return None


def view_problems(view):
    """[(path, error)] for the files of a view that cannot be read: the ones the preparation
    starts with, and one file inside each linked folder (the game reads those through the links)."""
    view = long_path(view)
    problems = []
    names = {entry.name.casefold(): entry for entry in view.iterdir()}
    probes = [view / 'eboot.bin']
    for sub in ('sce_sys/param.sfo', 'sce_module/libc.prx'):
        folder, name = sub.split('/')
        entry = names.get(folder)
        if entry is not None and entry.is_dir():
            inner = {child.name.casefold(): child for child in entry.iterdir()}
            probes.append(inner.get(name, entry / name))
    for entry in names.values():
        if entry.is_dir() and is_link(entry):
            found = first_file(entry)
            if found:
                probes.append(found)
    for path in probes:
        error = readable(path)
        if error:
            problems.append((str(path), error))
    return problems


def volumes(*paths):
    """'C: NTFS, D: exFAT' for the drives the paths are on (Windows), '' elsewhere."""
    if os.name != 'nt':
        return ''
    import ctypes
    found = []
    for path in paths:
        drive = os.path.splitdrive(os.path.abspath(str(path)))[0]
        if not drive or drive.startswith('\\\\'):
            found.append(drive or '?')
            continue
        name = ctypes.create_unicode_buffer(32)
        ok = ctypes.windll.kernel32.GetVolumeInformationW(drive + '\\', None, 0, None, None, None, name, 32)
        found.append(f'{drive} {name.value if ok else "?"}')
    return ', '.join(found)


def spare_folder():
    """Where a view goes when OWL's own folder cannot hold one (an exFAT or FAT32 drive keeps no links,
    and some network or cloud folders refuse them): a short folder in Windows' temporary folder,
    normally on C: (NTFS). None elsewhere."""
    if os.name != 'nt':
        return None
    return Path(tempfile.gettempdir()) / 'owl-views'


def remove_stale_views(folder, age=12 * 3600):
    """Views a run left behind in folder (the game was killed before run.py could remove its view):
    the ones older than age seconds. Only links and copies are removed, never the dumps."""
    import time
    try:
        entries = [entry for entry in long_path(folder).iterdir() if entry.name.startswith('gu-')]
    except OSError:
        return
    for entry in entries:
        try:
            if time.time() - entry.lstat().st_mtime > age:
                remove(entry)
        except OSError:
            pass


def explain(path, error):
    """One line for a file of the view that failed: the path and the reason in words."""
    text = getattr(error, 'strerror', None) or str(error)
    code = getattr(error, 'winerror', None) or getattr(error, 'errno', None)
    return f'{path} ({text}{f", error {code}" if code else ""})'


def create_checked_view(base, update, out, log=print, spare=None):
    """create_view plus a check that its files can be read. In order, until one works:
    links in out; out with its small files and folders copied (COPY_LIMIT); then the same in spare
    (default spare_folder(): Windows' temporary folder, used when out is on a drive that cannot hold
    links, such as exFAT, or when reading through them fails). When none works, ValueError names
    the exact file that could not be made or read, the reason, the drives and the path lengths."""
    spare = spare_folder() if spare is None else (Path(spare) if spare else None)
    places = [out]
    if spare is not None and os.path.abspath(str(spare)).casefold() != os.path.abspath(str(out)).casefold():
        places.append(spare)
    failures = []
    for place in places:
        if place is spare:
            remove_stale_views(place)
        for copy in (False, True):
            try:
                view = create_view(base, update, place, copy=copy)
            except ValueError:
                raise  # not the same title, no eboot.bin: no other place helps
            except OSError as error:
                where = error.filename or place
                failures.append(('make', explain(where, error)))
                log(f'Game and update: the link {where} could not be made in {place} ({error}; '
                    f'{volumes(place)})')
                break  # links cannot be made here at all: copies would need them too (the big folders)
            problems = view_problems(view)
            if not problems:
                if place is not out:
                    log(f'Game and update: combined in {view} instead of the OWL folder'
                        + (', with the small folders copied' if copy else ''))
                return view
            failures.append(('read', explain(*problems[0])))
            log(f'Game and update: {problems[0][0]} cannot be read through its link ({problems[0][1]})'
                + ('' if copy else '; copying the small folders into the view')
                + f' ({volumes(base, update, place)})')
            remove_view(view)
    # The last attempt left the fewest links, so its file is the one to name; a link the OWL folder
    # could not hold at all is named too (exFAT).
    kind, first = failures[-1]
    made = next((text for what, text in failures if what == 'make'), None)
    drives = volumes(base, update, out)
    lengths = f'path lengths {len(str(base))}/{len(str(update))}/{len(str(out))}'
    note = ''
    if any(name in drives for name in ('exFAT', 'FAT32', 'FAT')):
        note = ' exFAT and FAT32 drives cannot hold links: put the OWL folder on an NTFS drive.'
    if kind == 'make':
        raise ValueError(f'The game and its update cannot be combined: Windows could not make the link {first}. '
                         f'Game, update and OWL folder: {drives}; {lengths}.{note}')
    also = f' In the OWL folder Windows could not make the link {made}.' if made else ''
    raise ValueError(f'The game and its update cannot be read through links in the OWL folder: {first}.{also} '
                     f'Game, update and OWL folder: {drives}; {lengths}.{note}')
