# SPDX-License-Identifier: GPL-2.0-or-later
"""Update check and install for the Killzone Shadow Fall launcher.

The newest GitHub release (pre-releases included: the betas are published as such) is compared
with the launcher's OWL_VERSION (OWL releases only: never Lesca's, which would
replace OWL with the original port). Installing downloads the release zip into user/update/, unpacks it,
and hands over to a small .cmd script that waits for the launcher to exit, copies the new files
over the port folder (user/ is never touched: saves, settings, caches and logs stay), and starts
the launcher again.

The downloaded zip is compared with the SHA-256 that GitHub lists for it: the "digest" of the release
asset in the API's answer, or else a "<zip name>.sha256" file among the release's assets. A zip that
does not match is deleted and nothing is unpacked or installed: the version in use stays as it is.
A release that has neither is checked by its size alone, as before (release['checked'] says which).
"""
import hashlib
import http.client
import json
import re
import shutil
import subprocess
import urllib.request
import zipfile
from pathlib import Path

REPO = 'buser2/killzone-shadowfall-owl'
RELEASES_API = f'https://api.github.com/repos/{REPO}/releases?per_page=10'
RELEASES_PAGE = f'https://github.com/{REPO}/releases'
ASSET = re.compile(r'^KillzoneShadowFall-OWL-[\d.]+-windows\.zip$')
USER_AGENT = 'KillzoneShadowFall-OWL-launcher'
SYSTEM32 = r'%SystemRoot%\System32'
SHA256_HEX = re.compile(r'^[0-9a-f]{64}$')
CHECKSUM_FILE_LIMIT = 4096  # a "<zip name>.sha256" asset is one line; more than this is not one


class ChecksumError(OSError):
    """The downloaded zip is not the file the release lists (its SHA-256 differs), or the release's
    checksum file could not be read. Nothing was unpacked: the version in use stays."""


def parse_version(text):
    """(major, minor, patch) from 'v0.2.0' / '0.2.0', None when it is not a version."""
    m = re.match(r'^v?(\d+)\.(\d+)(?:\.(\d+))?$', str(text).strip())
    return (int(m.group(1)), int(m.group(2)), int(m.group(3) or 0)) if m else None


def newest_release(releases):
    """The highest-versioned published release that has a Windows zip, or None."""
    best = None
    for release in releases:
        version = parse_version(release.get('tag_name', ''))
        if release.get('draft') or version is None:
            continue
        assets = release.get('assets', [])
        asset = next((a for a in assets if ASSET.match(a.get('name', ''))), None)
        if asset is None:
            continue
        if best is None or version > best['version_tuple']:
            sums = next((a for a in assets if a.get('name') == asset['name'] + '.sha256'), None)
            best = {'version_tuple': version, 'version': '.'.join(map(str, version)),
                    'page': release.get('html_url') or RELEASES_PAGE, 'notes': release.get('body') or '',
                    'url': asset['browser_download_url'], 'size': int(asset.get('size') or 0),
                    'name': asset['name'], 'digest': asset_digest(asset),
                    'digest_url': (sums or {}).get('browser_download_url') or ''}
    return best


def asset_digest(asset):
    """The SHA-256 GitHub lists for a release asset ("digest": "sha256:<64 hex>"), lower case; '' without one."""
    kind, _, value = str(asset.get('digest') or '').strip().partition(':')
    value = value.strip().lower()
    return value if kind.lower() == 'sha256' and SHA256_HEX.match(value) else ''


def parse_checksum_file(text, name):
    """The SHA-256 a "<zip name>.sha256" file gives for `name`, lower case; '' when the file does not give one.
    Its lines are "<64 hex>", "<64 hex>  <file>" or "<64 hex> *<file>"; a line for another file does not count."""
    for line in str(text).lstrip('\ufeff').splitlines():
        parts = line.strip().split(None, 1)
        if not parts or not SHA256_HEX.match(parts[0].lower()):
            continue
        listed = parts[1].strip().lstrip('*').replace('\\', '/').rsplit('/', 1)[-1] if len(parts) > 1 else name
        if listed == name:
            return parts[0].lower()
    return ''


def expected_sha256(release, timeout=30):
    """The SHA-256 the release lists for its zip: the API's digest, else the "<zip name>.sha256" asset; '' when the
    release has neither. A checksum file that is there but cannot be read raises ChecksumError: a zip that should
    be checked and cannot be is not installed."""
    digest = str(release.get('digest') or '').lower()
    if SHA256_HEX.match(digest):
        return digest
    if not release.get('digest_url'):
        return ''
    request = urllib.request.Request(release['digest_url'], headers={'User-Agent': USER_AGENT})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response:
            text = response.read(CHECKSUM_FILE_LIMIT + 1)
    except (OSError, http.client.HTTPException) as error:
        getattr(error, 'close', lambda: None)()  # an HTTP error answer holds its connection open
        raise ChecksumError(f'the checksum file of this release could not be downloaded ({error}); '
                            'nothing was installed') from error
    digest = parse_checksum_file(text.decode('utf-8', 'replace'), release['name']) \
        if len(text) <= CHECKSUM_FILE_LIMIT else ''
    if not digest:
        raise ChecksumError('the checksum file of this release does not name its zip; nothing was installed')
    return digest


def file_sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as file:
        while chunk := file.read(1 << 20):
            digest.update(chunk)
    return digest.hexdigest()


def check(current, timeout=10):
    """The release newer than `current`, or None. Network errors raise OSError/ValueError."""
    request = urllib.request.Request(RELEASES_API, headers={'User-Agent': USER_AGENT,
                                                            'Accept': 'application/vnd.github+json'})
    with urllib.request.urlopen(request, timeout=timeout) as response:
        releases = json.load(response)
    best = newest_release(releases if isinstance(releases, list) else [])
    mine = parse_version(current) or (0, 0, 0)
    return best if best and best['version_tuple'] > mine else None


def download(release, folder, progress=None, timeout=30):
    """Downloads the release zip into `folder`; progress(done_bytes, total_bytes).
    A zip whose SHA-256 is not the one the release lists (release['digest'], or the file at
    release['digest_url']) is deleted and ChecksumError is raised: nothing is left to unpack.
    release['checked'] becomes 'sha256', or 'size' when the release lists no checksum."""
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    target = folder / release['name']
    partial = target.with_suffix('.part')
    request = urllib.request.Request(release['url'], headers={'User-Agent': USER_AGENT})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as response, open(partial, 'wb') as out:
            total = int(response.headers.get('Content-Length') or release.get('size') or 0)
            done = 0
            while chunk := response.read(1 << 20):
                out.write(chunk)
                done += len(chunk)
                if progress:
                    progress(done, total)
    except http.client.HTTPException as error:  # a connection cut mid-file (IncompleteRead) is not an OSError
        raise OSError(f'download interrupted ({type(error).__name__})') from error
    if release.get('size') and partial.stat().st_size != release['size']:
        partial.unlink(missing_ok=True)
        raise OSError('incomplete download')
    try:
        expected = expected_sha256(release, timeout)
        if expected and file_sha256(partial) != expected:
            raise ChecksumError('the downloaded file is not the one GitHub lists for this release '
                                '(its SHA-256 checksum differs); it was deleted and nothing was installed')
    except ChecksumError:
        partial.unlink(missing_ok=True)
        raise
    release['checked'] = 'sha256' if expected else 'size'
    partial.replace(target)
    return target


def extract(archive, folder, launcher_name):
    """Unpacks the zip into `folder` and returns the directory that holds the launcher exe."""
    folder = Path(folder)
    shutil.rmtree(folder, ignore_errors=True)
    folder.mkdir(parents=True)
    with zipfile.ZipFile(archive) as z:
        for member in z.namelist():  # no absolute paths or '..' may leave the folder
            path = (folder / member).resolve()
            if folder.resolve() not in path.parents and path != folder.resolve():
                raise ValueError(f'unsafe path in the update: {member}')
        z.extractall(folder)
    found = [p.parent for p in folder.rglob(launcher_name)]
    if len(found) != 1:
        raise ValueError('the update zip does not hold the launcher')
    if any(part.lower() == 'user' for part in found[0].relative_to(folder).parts):
        raise ValueError('unexpected update layout')
    return found[0]


def install_script(source, port_dir, launcher_pid, launcher_exe, work_dir, cleanup=(), keep=None):
    """Writes the .cmd that applies the update once the launcher (PID) has exited; `cleanup`
    (the unpacked folder, the zip) is deleted afterwards. keep (kzsf_keep.prepare_keep): the port folder is
    first copied aside (nothing is updated when that fails) and copied back when the update's copy fails."""
    script = Path(work_dir) / 'apply_update.cmd'
    log = Path(work_dir) / 'apply_update.log'
    failed = Path(work_dir) / 'apply_update_failed.txt'
    lines = [
        '@echo off',
        'chcp 65001 >nul',
        'setlocal',
        ':wait',
        # System32 tools by full path: a PATH with Git's usr/bin would pick another find.
        f'"{SYSTEM32}\\tasklist.exe" /NH /FI "PID eq {launcher_pid}" 2>nul | '
        f'"{SYSTEM32}\\findstr.exe" /C:" {launcher_pid} " >nul && '
        f'("{SYSTEM32}\\ping.exe" -n 2 127.0.0.1 >nul & goto wait)',  # timeout needs a console
        f'del "{failed}" 2>nul',
    ]
    if keep:
        import kzsf_keep
        lines += kzsf_keep.keep_lines(port_dir, keep, failed)
    lines += [
        # Copies everything except a user folder; nothing in the port folder is deleted.
        f'"{SYSTEM32}\\robocopy.exe" "{source}" "{port_dir}" /E /XD user /R:20 /W:1 /NP /NFL /NDL > "{log}"',
        f'if %ERRORLEVEL% GEQ 8 echo Update failed, see {log} > "{failed}"',
    ]
    if keep:
        lines += kzsf_keep.restore_lines(port_dir, keep, failed, log) + [':restart']
    lines += [
        f'cd /d "{port_dir}"',  # the restarted launcher must not hold user/update open
        f'start "" "{Path(port_dir) / launcher_exe}"',
    ]
    for path in cleanup:
        lines.append(f'rmdir /s /q "{path}" 2>nul' if Path(path).is_dir() else f'del "{path}" 2>nul')
    lines.append('endlocal')
    script.write_text('\r\n'.join(lines) + '\r\n', encoding='utf-8')
    return script


def failed_update(work_dir):
    """True when the last update script could not copy the files."""
    return (Path(work_dir) / 'apply_update_failed.txt').is_file()


def run_script(script):
    """Starts the update script on its own, without a console window. It leaves the launcher's job
    when allowed: a job that kills its processes when the launcher closes (some shortcuts and game
    launchers start it in one) took the script along before it copied anything (#87)."""
    flags = getattr(subprocess, 'CREATE_NO_WINDOW', 0) | getattr(subprocess, 'CREATE_NEW_PROCESS_GROUP', 0)
    breakaway = getattr(subprocess, 'CREATE_BREAKAWAY_FROM_JOB', 0x01000000)
    for extra in (breakaway, 0):
        try:
            return subprocess.Popen(['cmd.exe', '/c', str(script)], cwd=str(Path(script).parent),
                                    creationflags=flags | extra, stdin=subprocess.DEVNULL,
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True)
        except OSError:
            if not extra:
                raise


def exit_for_update(delay=1.5):
    """Ends the launcher shortly after its window closed, whatever threads remain."""
    import os
    import threading
    threading.Timer(delay, lambda: os._exit(0)).start()
