"""Read-only combined view of a dumped base game and its separate update folder.

The update (eboot.bin, sce_sys, ...) is laid over the base game in a temporary folder, so
neither dump is modified. Whatever the update does not touch is linked as a whole (a symlink,
or a junction / hard link on Windows without the symlink privilege, see mods.make_link), so
a 47 GB game costs a handful of links. Names are matched without regard to case.
"""
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile

from mods import is_link, remove_link, windows_long
from mods import make_link as link_to


# When the links of a view cannot be read (issue #24: "[Errno 22]" opening sce_module/libc.prx), the
# view is made again with every file and folder up to this size copied instead of linked (the
# game's sce_module, sce_sys, prx and interface folders are about 200 MB; the 48 GB lumps and the
# movies stay links). The copies are made in the view, never in the dumps.
COPY_LIMIT = 256 << 20
copy_limit = 0  # set by create_view for one view
tree_mode = False  # set by create_view for one view: real folders and hard links, no link of any other kind
TREE_SOURCES = {}  # hard link made in tree mode -> the file it was made from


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


def is_unc(path):
    """Whether a path is on a network share (\\\\server\\share, \\\\?\\UNC\\...)."""
    text = str(path)
    return text.startswith('\\\\') and not (text.startswith('\\\\?\\') and not text.startswith('\\\\?\\UNC\\'))


def make_link(link, target):
    """mods.make_link, which takes the view's \\\\?\\ paths (long_path) for any length (issue #24:
    a junction made from such a path by _winapi.CreateJunction cannot be read, and a folder past
    260 characters read as missing got a file link). A symlink keeps the plain form of a short
    target, as before. With copy_limit set a small target is copied instead."""
    text = str(target)
    plain = text[4:] if text.startswith('\\\\?\\') and not text.startswith('\\\\?\\UNC\\') else text
    if tree_mode:
        link_tree(link, target)
        return
    # Folder or file: asked of the target in its own (long) form. A plain path past MAX_PATH reads as
    # "not a folder" on a PC without long paths, and a folder linked as a file link cannot be opened.
    source = windows_long(target)
    is_dir = Path(source).is_dir()
    if copy_limit and tree_size(source, copy_limit) <= copy_limit:
        if is_dir:
            shutil.copytree(source, windows_long(link), symlinks=False)
        else:
            shutil.copy2(source, windows_long(link))
        return
    # A junction cannot point at a network share (it is created and then every read fails, Errno 22): there
    # only a symbolic link works, which needs Developer Mode.
    link_to(link, Path(plain if len(plain) < 240 else text), is_dir=is_dir, junction=not is_unc(plain))


def link_tree(link, target):
    """A real folder holding hard links to the files of target (no junction, no symlink): what still works
    when Windows refuses to follow links made by a standard user (error 448 / Errno 22, issue #24). A file on
    another drive is copied when it is small; a big one cannot be linked, and the view fails."""
    target, link = Path(target), Path(link)
    if Path(windows_long(target)).is_dir():
        os.mkdir(windows_long(link))
        for child in sorted(Path(windows_long(target)).iterdir(), key=lambda entry: entry.name):
            link_tree(link / child.name, target / child.name)
        return
    try:
        os.link(windows_long(target), windows_long(link))
    except OSError as error:
        size = os.stat(windows_long(target)).st_size
        if size > COPY_LIMIT:
            raise OSError(error.errno, f'{error.strerror}: a hard link needs the game and OWL on the same drive '
                          f'({size >> 20} MB file)', str(target)) from error
        shutil.copy2(windows_long(target), windows_long(link))
        return
    TREE_SOURCES[str(link)] = target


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
        try:
            path.unlink()
        except PermissionError:
            source = TREE_SOURCES.get(str(path))
            if source is None:
                raise
            # A hard link to a read-only file cannot be deleted until the (shared) attribute is cleared;
            # it is put back on the file in the dump afterwards.
            mode = os.stat(path).st_mode
            os.chmod(path, mode | stat.S_IWRITE)
            path.unlink()
            try:
                os.chmod(source, mode)
            except OSError:
                pass
        TREE_SOURCES.pop(str(path), None)


def long_path(path):
    """path in the \\\\?\\ form on Windows: Decima's lump names are ~130 characters, so a view
    inside a deep port folder passes MAX_PATH, which plain paths only allow with the
    LongPathsEnabled policy. Network (\\\\server) and already prefixed paths stay as they are."""
    text = os.path.abspath(str(path))
    if os.name != 'nt' or text.startswith('\\\\'):
        return Path(text)
    return Path('\\\\?\\' + text)


def create_view(base, update, out, copy=False, tree=False):
    """The folder holding base with update over it, made in out; the caller removes it. With copy
    the small files and folders are copied instead of linked (see COPY_LIMIT); with tree every folder is a
    real one and every file a hard link (see link_tree)."""
    global copy_limit, tree_mode
    copy_limit = COPY_LIMIT if copy else 0
    tree_mode = tree
    try:
        return _create_view(base, update, out)
    finally:
        copy_limit = 0
        tree_mode = False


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
    if path.exists() or is_link(path):
        remove(path)
    if path.parent.name == ALTERNATIVE_FOLDER:  # the view made next to the game: take its folder along when empty
        try:
            path.parent.rmdir()
        except OSError:
            pass


FULL_READ = 64 << 20  # files up to this size are read whole by the check, as the preparation reads them


def readable(path):
    """Whether the file can be read (the error, or None): a file up to FULL_READ bytes is read whole (the
    preparation reads eboot.bin and libc.prx whole, and a cloud placeholder or a virus scanner can fail
    a whole read after a one-byte read worked); a bigger one at its start and its end."""
    try:
        with open(path, 'rb') as f:
            size = f.seek(0, os.SEEK_END)
            f.seek(0)
            if size <= FULL_READ:
                f.read()
            else:
                f.read(1)
                f.seek(-1, os.SEEK_END)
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
    plain_view, view = Path(view), long_path(view)
    problems = []
    probes = [view / 'eboot.bin']
    if os.name == 'nt':  # the preparation opens these by the plain path: a path past MAX_PATH fails there only
        probes += [plain_view / 'eboot.bin', plain_view / 'sce_sys/param.sfo', plain_view / 'sce_module/libc.prx']
    try:  # a folder behind a link this process may not follow fails here, not only when a file is opened
        names = {entry.name.casefold(): entry for entry in view.iterdir()}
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
    except OSError as error:
        problems.append((str(error.filename or view), error))
    seen = {str(path).removeprefix('\\\\?\\').casefold() for path, _ in problems}
    for path in probes:
        error = readable(path)
        key = str(path).removeprefix('\\\\?\\').casefold()
        if error and key not in seen:  # the long and the plain form of one file are one problem
            seen.add(key)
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


ALTERNATIVE_FOLDER = '.owl-view'


def alternative_out(base, out):
    """A folder for a view next to the game, when the game and OWL's out folder are on different drives (a hard
    link needs the same drive); else None. The view is removed after the run, with this folder."""
    if os.name != 'nt':
        return None
    if is_unc(base) and not is_unc(out):  # a network share: hard links only work on the share itself
        return Path(base).parent / ALTERNATIVE_FOLDER
    drive = lambda path: os.path.splitdrive(os.path.abspath(str(path)))[0].casefold()  # noqa: E731
    if not drive(base) or drive(base).startswith('\\\\') or drive(base) == drive(out):
        return None
    return Path(base).resolve().parent / ALTERNATIVE_FOLDER


def child_problems(view):
    """The probe of view_problems made by another process started the way run.py starts prepare.py: a
    mitigation or an antivirus rule can apply to that process and not to this one. [(path, OSError)]; an
    empty list when the probe itself cannot run."""
    command = [sys.executable, *(['--script'] if getattr(sys, 'frozen', False) else []),
               str(Path(__file__).resolve()), '--probe', str(view)]
    flags = getattr(subprocess, 'CREATE_NO_WINDOW', 0) if os.name == 'nt' else 0
    try:
        result = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True,
                                encoding='utf-8', timeout=120, creationflags=flags)
        found = json.loads(result.stdout.strip().splitlines()[-1])
    except (OSError, subprocess.SubprocessError, ValueError, IndexError):
        return []  # the probe could not run at all (not a finding about the view)
    return [(path, OSError(code, reason, path)) for path, code, reason in found]


def first_error(error):
    """(file, error) of an OSError (the file it names, else '?')."""
    return str(getattr(error, 'filename', None) or '?'), error


def explain(error):
    """An OSError in a few plain words: 'Invalid argument' with its codes ('Errno 22', 'Windows error 123')."""
    codes = [f'Errno {error.errno}'] if getattr(error, 'errno', None) is not None else []
    if getattr(error, 'winerror', None):
        codes.append(f'Windows error {error.winerror}')
    return f'{error.strerror or error} ({", ".join(codes)})' if codes else str(error)


NETWORK_HELP = ('The game or its update is on a network share ({shares}), and Windows cannot link a network folder '
                'without Developer Mode. What to do: turn on Developer Mode (Windows Settings > System > For '
                'developers > Developer Mode) and start the game again; or copy the game folder and the update '
                'folder to a drive in this PC (for example C:\\Games\\KZ) and choose those; or copy the update\'s '
                'files over the game\'s in one folder on this PC and leave the update field empty.')
HELP = ('What to do: put the game and the update in one folder (copy the update\'s files over the game\'s, '
        'accepting replace) and leave the update folder empty in the launcher; or move the game, the update '
        'and OWL to one NTFS drive with short folder names (for example C:\\Games\\KZ). Folders kept in '
        'OneDrive or another cloud folder must be set to "Always keep on this device"; an antivirus that '
        'blocks OWL\'s folder can cause this too.')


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


def explain_file(path, error):
    """One line for a file of the view that failed: the path and the reason in words."""
    text = getattr(error, 'strerror', None) or str(error)
    code = getattr(error, 'winerror', None) or getattr(error, 'errno', None)
    return f'{path} ({text}{f", error {code}" if code else ""})'


def create_checked_view(base, update, out, log=print, spare=None):
    """create_view plus a check that its files can be read, here and by a second process (the way the
    preparation runs). In order, until one works, in out: links; the small files and folders copied
    (COPY_LIMIT); real folders with hard links (Windows can refuse every junction and symlink made by a
    standard user: Errno 22 / error 448; not from a network share on another drive). Then a view next to the
    game (another drive, or a network share: hard links need the same one), then links and copies in spare
    (default spare_folder(): Windows' temporary folder, for an OWL folder on a drive that cannot hold links, such
    as exFAT). When none works, ValueError names the exact file or link, the reason, the folders, the drives, the
    path lengths and what to do. A place where no link could be made gets no hard-link attempt."""
    spare = spare_folder() if spare is None else (Path(spare) if spare else None)
    network = is_unc(base) or is_unc(update)
    attempts = [(out, '', False, False), (out, 'copying the small folders into the view', True, False)]
    if not is_unc(base):  # a hard link never reaches a network share from another drive
        attempts.append((out, 'making real folders with hard links instead of links', False, True))
    other = alternative_out(base, out)
    if other is not None:
        attempts.append((other, 'making that view next to the game folder, on its drive', False, True))
    if spare is not None and os.path.abspath(str(spare)).casefold() != os.path.abspath(str(out)).casefold():
        attempts += [(spare, 'making the view in the temporary folder', False, False),
                     (spare, 'copying the small folders into the view in the temporary folder', True, False)]
    failures, dead, problems = [], set(), []
    for place, what, copy, tree in attempts:
        key = os.path.abspath(str(place)).casefold()
        if tree and key in dead:  # no link could be made here (exFAT, FAT32): no hard links either
            continue
        if what and failures and failures[-1][0] == 'read':
            log(f'Game and update: {problems[0][0]} cannot be read through its link ({explain(problems[0][1])}); '
                f'{what} ({volumes(base, update, place)})')
        if place is spare:
            remove_stale_views(place)
        view = None
        try:
            view = create_view(base, update, place, copy=copy, tree=tree)
        except ValueError:
            raise  # not the same title, no eboot.bin: no other place helps
        except OSError as error:  # a link the file system refuses; create_view removed its view
            where = error.filename or place
            failures.append(('make', explain_file(where, error)))
            problems = [first_error(error)]
            log(f'Game and update: the link {where} could not be made in {place} ({error}; {volumes(place)})')
            dead.add(key)
            continue
        problems = view_problems(view) + child_problems(view)
        if not problems:
            if place is not out:
                log(f'Game and update: combined in {view} instead of the OWL folder'
                    + (', with the small folders copied' if copy else ''))
            return view
        failures.append(('read', explain_file(*problems[0])))
        try:
            remove_view(view)
        except OSError:
            pass
    kind, first = failures[-1]
    made = next((text for what, text in failures if what == 'make'), None)
    drives = volumes(base, update, out)
    lengths = f'path lengths {len(str(base))}/{len(str(update))}/{len(str(out))}'
    note = ''
    if any(name in drives for name in ('exFAT', 'FAT32', 'FAT')):
        note = ' exFAT and FAT32 drives cannot hold links: put the OWL folder on an NTFS drive.'
    folders = f'Game folder: {base}; update folder: {update}; OWL folder: {out}.'
    shares = ', '.join(sorted({str(p).split('\\')[2] for p in (base, update) if is_unc(p) and len(str(p).split('\\')) > 2}))
    help_text = NETWORK_HELP.format(shares='\\\\' + shares) if network else HELP
    if kind == 'make':
        raise ValueError(f'The game and its update cannot be combined: Windows could not make the link {first}. '
                         f'{folders} Drives: {drives}; {lengths}.{note} {help_text}')
    also = f' In the OWL folder Windows could not make the link {made}.' if made else ''
    raise ValueError(f'The game and its update cannot be read through links in the OWL folder: {first}.{also} '
                     f'{folders} Drives: {drives}; {lengths}.{note} {help_text}')


if __name__ == '__main__':
    # python game_update.py --probe <view>: one JSON line, the unreadable files [[path, errno, reason], ...]
    if len(sys.argv) == 3 and sys.argv[1] == '--probe':
        try:
            found = view_problems(sys.argv[2])
        except OSError as error:
            found = [(str(error.filename or sys.argv[2]), error)]
        print(json.dumps([[path, error.errno or 0, error.strerror or str(error)] for path, error in found]))
