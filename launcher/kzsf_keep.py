# SPDX-License-Identifier: GPL-2.0-or-later
"""The previous OWL version: kept at an update, put back with one button (backlog B41,
owl-tools/research/WAVE2-LAUNCHER.md).

1. Keep. When the launcher installs an update (kzsf_update.install_script), the script first copies this
   folder, without user/, to user/previous/OWL-<version>/files and writes kept.json there when the copy is
   whole; the launcher has put launcher.json and settings.ini as they are next to it (settings/). The copy
   lives in user/, which the update never writes. Only one earlier version is kept: an older kept copy is
   removed after the new one is whole. If the copy fails nothing is updated; if the update's own copy fails
   the kept files are copied back. Not enough room on the drive (RESERVE free afterwards): the update runs
   as before, without a copy, and the player is told.
2. Go back. "Go back to OWL <version>" (Advanced > Previous version, and the note after an update): a script
   waits for the launcher to close, copies this version aside (user/previous/OWL-<now>.undo), copies the kept
   files over this folder (user/ is never written by the copy: saves stay, the shader cache stays), puts the
   kept settings back when the player chose so (today's are kept as *.owl-<now>.bak) and starts the launcher
   of the old version. If the copy fails, the aside copy is put back.
3. Fetch. No kept copy (an update made by an older launcher, which kept nothing): the previous release can be
   downloaded from OWL's GitHub releases after a click on a page that names the file, its size and source;
   it is checked (SHA-256 from the release, or pinned below) and unpacked as a kept copy, then 2 applies.

Saves are the game's own files and stay where they are in every step. Nothing here runs without a click.
core is the kzsf_launcher module; the pieces that touch Windows are injected in tests.
"""
import datetime
import hashlib
import json
import os
import re
import shutil
from pathlib import Path

ROOT = 'previous'
MARK = 'kept.json'
PENDING = 'kept.pending.json'
FILES = 'files'
SETTINGS = 'settings'
SETTINGS_FILES = ('launcher.json', 'settings.ini')
RESERVE = 2 << 30            # left free on the drive after the copy and the update (players' default)
UNPACK_FACTOR = 2.2          # an update needs its zip and the unpacked files (~2x the zip) next to it
SYSTEM32 = r'%SystemRoot%\System32'
REPO = 'buser2/killzone-shadowfall-owl'
# Published zips whose SHA-256 is known here, so a download is checked even when GitHub's API gives no digest.
# 1.3.0: the zip Jan published on 2026-12-24 (confirmed by the coordinator 2026-12-25; the same line is in
# owl-tools/research/OWL-1.3-PUBLISH.md and release/OWL-1.3.0/SHA256.txt). A download that does not match is
# deleted before anything is unpacked; a release page whose own digest differs is never downloaded.
# 1.4.0: the zip Jan published on 2026-12-29 (its size and SHA-256 are in the README and the 1.4.0 release notes).
KNOWN = {
    '1.4.0': {'name': 'KillzoneShadowFall-OWL-1.4.0-windows.zip', 'size': 184761178,
              'sha256': 'deeec5cd1e9f998bb1f2c8a4a16f5a5836fc752a4ee37272ce94deb8d6448116'},
    '1.3.0': {'name': 'KillzoneShadowFall-OWL-1.3.0-windows.zip', 'size': 180158642,
              'sha256': '3451fd41ab997c05d43f49b353b9f3af7d0b1ae6190bd661b9396f23cbdb809c'},
    '1.2.0': {'name': 'KillzoneShadowFall-OWL-1.2.0-windows.zip', 'size': 119599238,
              'sha256': 'b0aa1afe3765f91e02ef8cef9a59de760597658affb7841fbc6670008f3364a8'},
}
# Values a newer launcher writes that an older one does not have, mapped to the nearest it has (an older page
# would show an empty choice otherwise). Keyed by the older version's (major, minor).
SAFE_INI = {
    (1, 3): {'fps_limit': {'45': '60', '75': '60', '90': '60', '-1': '60', '-2': '30', '-3': '60'},
             'adaptive_trigger_style': {'model': 'weapon'}},
}
SAFE_JSON = {(1, 3): {}}
SHA_IN_BODY = re.compile(r'SHA-?256[^`\n]*`([0-9a-f]{64})`', re.I)

TEXTS = {
    'es': {
        'sec': 'Versión anterior',
        'label': 'Volver a OWL {version}',
        'label_none': 'Volver a la versión anterior',
        'help': 'Vuelve a OWL {version} en esta misma carpeta. Tus partidas y la caché de shaders no se tocan. '
                'La copia guardada ocupa {size}.',
        'help_fetch': 'Descarga OWL {version} de la página de versiones de OWL y vuelve a ella en esta carpeta. '
                      'Tus partidas no se tocan.',
        'help_none': 'Cuando el launcher instale una actualización, guardará una copia de esta versión para '
                     'poder volver a ella.',
        'button': 'Volver a {version}…', 'button_none': 'Volver…',
        'explain': 'Volver a OWL {version}\n\n'
                   '• El launcher se cierra, copia OWL {version} sobre esta carpeta y vuelve a abrirse (unos '
                   'segundos).\n'
                   '• Tus partidas, capturas y trofeos no se tocan. La caché de shaders tampoco: la primera '
                   'partida con {version} prepara sus shaders otra vez.\n'
                   '• Si la copia falla, OWL {now} se pone de nuevo tal cual.\n'
                   '• Para volver a {now} más tarde, usa «Actualizar» en el launcher.\n\n'
                   'Ajustes:',
        'settings_kept': 'Los de antes de la actualización (recomendado: {version} los conoce todos)',
        'settings_today': 'Los de ahora (lo que {version} no tiene pasa a lo más parecido)',
        'space': 'Hace falta {need} libre en {drive} durante el cambio; hay {free}.',
        'go': 'Volver a {version}', 'cancel': 'Cancelar',
        'no_space': 'No hay sitio para volver con seguridad: hacen falta {need} libres en {drive} y hay {free}.',
        'busy': 'Cierra el juego antes de cambiar de versión.',
        'failed': 'No se pudo volver a la versión anterior: {error}',
        'restored_failed': 'La vuelta a {version} no se completó y se puso de nuevo OWL {now}. Mira {log}.',
        'fetch_confirm': 'Se descargará UN archivo, solo después de tu clic:\n\nArchivo: {name}\nTamaño: {size}\n'
                         'De: {url}\n\n{check}\n\nDespués se guarda como copia y puedes volver a {version}.',
        'check_sha': 'OWL comprueba que sea exactamente el archivo publicado (huella SHA-256 {sha}…). Si la '
                     'descarga no coincide, OWL la borra y no cambia nada: tu juego, tus partidas y tus ajustes '
                     'quedan como estaban.',
        'check_size': 'Esta versión no publica su SHA-256: OWL solo puede comprobar el tamaño.',
        'check_unknown': 'El archivo de {version} en la página de GitHub no es el que este launcher conoce (otra '
                         'huella SHA-256), así que OWL no lo descargará. No se cambió nada.',
        'fetch_go': 'Descargar', 'fetching': 'Descargando OWL {version}: {pct} %', 'checking': 'Comprobando…',
        'unpacking': 'Preparando la copia…',
        'fetch_bad': 'El archivo descargado no coincide con OWL {version} publicado (otra huella SHA-256), así que '
                     'OWL lo borró sin abrirlo. No se cambió nada: tu juego, tus partidas y tus ajustes quedan como '
                     'estaban. Prueba otra vez más tarde (una descarga cortada da este aviso).',
        'fetch_none': 'No hay una versión anterior de OWL publicada con un zip para Windows.',
        'fetch_failed': 'La descarga falló: {error}',
        'updated': 'Actualizado a OWL {now}. Si algo va mal, puedes volver a {version}: Avanzado > Versión '
                   'anterior.',
        'kept_size': 'Se guarda una copia de OWL {version} ({size}) para poder volver.',
        'not_kept': 'No se guarda copia de OWL {version}: hacen falta {need} libres en {drive} y hay {free}. '
                    'La actualización sigue igual.',
        'keep_failed': 'No se pudo guardar la copia de la versión actual, así que no se actualizó nada. Mira {log}.',
    },
    'en': {
        'sec': 'Previous version',
        'label': 'Go back to OWL {version}',
        'label_none': 'Go back to the previous version',
        'help': 'Puts OWL {version} back in this same folder. Your saves and the shader cache are not touched. '
                'The kept copy takes {size}.',
        'help_fetch': 'Downloads OWL {version} from OWL\'s release page and goes back to it in this folder. Your '
                      'saves are not touched.',
        'help_none': 'When the launcher installs an update, it keeps a copy of this version so you can go back '
                     'to it.',
        'button': 'Go back to {version}…', 'button_none': 'Go back…',
        'explain': 'Go back to OWL {version}\n\n'
                   '• The launcher closes, copies OWL {version} over this folder and opens again (a few seconds).\n'
                   '• Your saves, screenshots and trophies are not touched. Neither is the shader cache: the first '
                   'start of {version} prepares its shaders again.\n'
                   '• If the copy fails, OWL {now} is put back as it was.\n'
                   '• To return to {now} later, use "Update" in the launcher.\n\n'
                   'Settings:',
        'settings_kept': 'The ones from before the update (recommended: {version} knows all of them)',
        'settings_today': 'Today\'s (what {version} does not have becomes the nearest it has)',
        'space': 'It needs {need} free on {drive} while it switches; there is {free}.',
        'go': 'Go back to {version}', 'cancel': 'Cancel',
        'no_space': 'There is not enough room to go back safely: it needs {need} free on {drive} and there is {free}.',
        'busy': 'Close the game before switching versions.',
        'failed': 'Could not go back to the previous version: {error}',
        'restored_failed': 'Going back to {version} did not finish, so OWL {now} was put back. See {log}.',
        'fetch_confirm': 'ONE file is downloaded, only after your click:\n\nFile: {name}\nSize: {size}\nFrom: {url}\n\n'
                         '{check}\n\nThen it is kept as a copy and you can go back to {version}.',
        'check_sha': 'OWL checks that it is exactly the published file (SHA-256 fingerprint {sha}…). If the download '
                     'does not match, OWL deletes it and changes nothing: your game, saves and settings stay as '
                     'they were.',
        'check_size': 'This version does not publish its SHA-256: OWL can only check the size.',
        'check_unknown': 'The {version} file on the GitHub page is not the one this launcher knows (a different '
                         'SHA-256 fingerprint), so OWL will not download it. Nothing was changed.',
        'fetch_go': 'Download', 'fetching': 'Downloading OWL {version}: {pct}%', 'checking': 'Checking…',
        'unpacking': 'Preparing the copy…',
        'fetch_bad': 'The downloaded file does not match the published OWL {version} (a different SHA-256 '
                     'fingerprint), so OWL deleted it without opening it. Nothing was changed: your game, saves and '
                     'settings stay as they were. Try again later (a cut-off download gives this message too).',
        'fetch_none': 'There is no earlier OWL release with a Windows zip.',
        'fetch_failed': 'The download failed: {error}',
        'updated': 'Updated to OWL {now}. If something is wrong, you can go back to {version}: Advanced > Previous '
                   'version.',
        'kept_size': 'A copy of OWL {version} ({size}) is kept so you can go back.',
        'not_kept': 'OWL {version} is not kept: it needs {need} free on {drive} and there is {free}. The update '
                    'goes ahead as before.',
        'keep_failed': 'The current version could not be copied aside, so nothing was updated. See {log}.',
    },
}


def tr(core, key, **values):
    text = TEXTS.get(getattr(core, 'LANG', 'en'), TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def parse_version(text):
    m = re.match(r'^v?(\d+)\.(\d+)(?:\.(\d+))?$', str(text).strip())
    return (int(m.group(1)), int(m.group(2)), int(m.group(3) or 0)) if m else None


def root(core):
    return Path(core.USER_DIR) / ROOT


def folder(core, version):
    return root(core) / f'OWL-{version}'


# -- sizes and space ------------------------------------------------------------------------------

def port_size(port_dir, skip=('user',)):
    """Bytes of the port folder without user/ (what a keep copies)."""
    total = 0
    port_dir = Path(port_dir)
    for entry in port_dir.iterdir() if port_dir.is_dir() else ():
        if entry.name.lower() in skip:
            continue
        if entry.is_file():
            total += entry.stat().st_size
            continue
        for base, _, names in os.walk(entry):
            for name in names:
                try:
                    total += os.stat(os.path.join(base, name)).st_size
                except OSError:
                    pass
    return total


def drive_of(path):
    drive = os.path.splitdrive(os.path.abspath(str(path)))[0]
    return drive or str(Path(path).anchor) or str(path)


def free_bytes(path):
    probe = Path(path)
    while not probe.exists() and probe.parent != probe:
        probe = probe.parent
    return shutil.disk_usage(probe).free


def space(core, need, free=None):
    """{'need', 'free', 'ok', 'drive'} for `need` bytes on the user folder's drive (RESERVE on top)."""
    free = free_bytes(core.USER_DIR) if free is None else free
    total = need + RESERVE
    return {'need': total, 'free': free, 'ok': free >= total, 'drive': drive_of(core.USER_DIR)}


# -- what is kept ---------------------------------------------------------------------------------

def kept(core, current=None):
    """The whole kept copies older than `current` (core.OWL_VERSION): [{'version', 'folder', 'size', 'date',
    'source', 'settings': bool}], newest first."""
    mine = parse_version(current or core.OWL_VERSION) or (0, 0, 0)
    out = []
    base = root(core)
    for path in base.glob('OWL-*') if base.is_dir() else ():
        try:
            info = json.loads((path / MARK).read_text(encoding='utf-8'))
        except (OSError, ValueError):
            continue
        version = parse_version(info.get('version', '')) if isinstance(info, dict) else None
        if not version or version >= mine or not (path / FILES).is_dir():
            continue
        out.append({'version': info['version'], 'folder': path, 'size': int(info.get('size') or 0),
                    'date': info.get('date', ''), 'source': info.get('source', 'update'),
                    'settings': (path / SETTINGS / 'launcher.json').is_file(), 'tuple': version})
    return sorted(out, key=lambda e: e['tuple'], reverse=True)


def newest_kept(core):
    found = kept(core)
    return found[0] if found else None


def _mark(version, size, source, now=None):
    return {'version': version, 'size': size, 'source': source,
            'date': (now or datetime.datetime.now()).strftime('%Y-%m-%d %H:%M')}


# -- 1. keep at an update -------------------------------------------------------------------------

def plan_update(core, release_size, free=None):
    """Whether this update can keep the current version: {'keep': bool, 'size', 'space', 'text'}."""
    size = port_size(core.PORT_DIR)
    room = space(core, size + int(release_size * UNPACK_FACTOR), free)
    if room['ok']:
        text = tr(core, 'kept_size', version=core.OWL_VERSION, size=core.human_size(size))
    else:
        text = tr(core, 'not_kept', version=core.OWL_VERSION, need=core.human_size(room['need']),
                  drive=room['drive'], free=core.human_size(room['free']))
    return {'keep': room['ok'], 'size': size, 'space': room, 'text': text}


def prepare_keep(core, size, now=None):
    """Before the update script: the kept folder with today's settings and the pending mark. Returns the keep
    argument of kzsf_update.install_script: {'target', 'mark', 'pending', 'older', 'log'}."""
    target = folder(core, core.OWL_VERSION)
    if target.exists():  # an unfinished or older copy of this same version: start again
        shutil.rmtree(target, ignore_errors=True)
    (target / SETTINGS).mkdir(parents=True)
    for name in SETTINGS_FILES:
        source = Path(core.USER_DIR) / name
        if source.is_file():
            shutil.copyfile(source, target / SETTINGS / name)
    (target / PENDING).write_text(json.dumps(_mark(core.OWL_VERSION, size, 'update', now)) + '\n', encoding='utf-8')
    older = [e['folder'] for e in kept(core)]
    return {'target': target, 'files': target / FILES, 'mark': target / MARK, 'pending': target / PENDING,
            'older': older, 'log': Path(core.UPDATE_DIR) / 'keep_previous.log'}


def keep_lines(port_dir, keep, failed):
    """The .cmd lines that copy the port folder aside before the update (kzsf_update.install_script).
    On failure nothing is updated: the script jumps to :restart."""
    lines = [
        f'"{SYSTEM32}\\robocopy.exe" "{port_dir}" "{keep["files"]}" /E /XD user /R:5 /W:1 /NP /NFL /NDL > "{keep["log"]}"',
        f'if %ERRORLEVEL% GEQ 8 echo Keep failed, see keep_previous.log > "{failed}"',
        f'if exist "{failed}" goto restart',
        f'move /y "{keep["pending"]}" "{keep["mark"]}" >nul',
    ]
    lines += [f'rmdir /s /q "{path}" 2>nul' for path in keep['older']]
    return lines


def restore_lines(port_dir, keep, failed, log):
    """After a failed update copy: the kept files go back over the port folder."""
    return [f'if exist "{failed}" "{SYSTEM32}\\robocopy.exe" "{keep["files"]}" "{port_dir}" /E /XD user /R:20 /W:1 '
            f'/NP /NFL /NDL >> "{log}"']


# -- 2. go back ----------------------------------------------------------------------------------

def plan_back(core, entry, free=None):
    """What going back to a kept copy needs and says: {'version', 'space', 'settings_choice', 'text', 'ok'}."""
    now_size = port_size(core.PORT_DIR)
    room = space(core, now_size, free)
    choices = (['kept', 'today'] if entry['settings'] else ['today'])
    text = tr(core, 'explain', version=entry['version'], now=core.OWL_VERSION)
    return {'version': entry['version'], 'space': room, 'ok': room['ok'], 'settings_choice': choices,
            'text': text, 'size': entry['size'],
            'space_text': tr(core, 'space', need=core.human_size(room['need']), drive=room['drive'],
                             free=core.human_size(room['free'])),
            'choices': [{'value': c, 'label': tr(core, 'settings_' + c, version=entry['version'])} for c in choices]}


def safe_settings(version, launcher_text, ini_text):
    """Today's launcher.json / settings.ini for an older version: values it does not have mapped (SAFE_*)."""
    key = (parse_version(version) or (0, 0, 0))[:2]
    try:
        data = json.loads(launcher_text) if launcher_text.strip() else {}
    except ValueError:
        data = {}
    if isinstance(data, dict):
        for name, mapping in SAFE_JSON.get(key, {}).items():
            if str(data.get(name)) in mapping:
                data[name] = mapping[str(data[name])]
    lines = []
    for line in ini_text.splitlines():
        name, eq, value = line.partition('=')
        mapping = SAFE_INI.get(key, {}).get(name.strip())
        if eq and mapping and value.strip() in mapping:
            line = f'{name.strip()}={mapping[value.strip()]}'
        lines.append(line)
    return (json.dumps(data, indent=2, ensure_ascii=False) + '\n' if isinstance(data, dict) else launcher_text,
            '\n'.join(lines) + ('\n' if lines else ''))


def prepare_back(core, entry, choice):
    """Before the go-back script: the settings files to put in user/ (written to <kept>/apply/), or None to
    leave them. Returns {'apply': folder or None, 'undo': aside folder, 'log'}."""
    apply = Path(entry['folder']) / 'apply'
    shutil.rmtree(apply, ignore_errors=True)
    user = Path(core.USER_DIR)
    if choice == 'kept' and entry['settings']:
        apply.mkdir()
        for name in SETTINGS_FILES:
            source = Path(entry['folder']) / SETTINGS / name
            if source.is_file():
                shutil.copyfile(source, apply / name)
    else:
        launcher = (user / 'launcher.json').read_text(encoding='utf-8') if (user / 'launcher.json').is_file() else ''
        ini = (user / 'settings.ini').read_text(encoding='utf-8') if (user / 'settings.ini').is_file() else ''
        launcher_out, ini_out = safe_settings(entry['version'], launcher, ini)
        apply.mkdir()
        if launcher:
            (apply / 'launcher.json').write_text(launcher_out, encoding='utf-8')
        if ini:
            (apply / 'settings.ini').write_text(ini_out, encoding='utf-8')
    if not any(apply.iterdir()):
        apply.rmdir()
        apply = None
    return {'apply': apply, 'undo': root(core) / f'OWL-{core.OWL_VERSION}.undo',
            'log': Path(core.UPDATE_DIR) / 'go_back.log'}


def back_script(core, entry, prep, launcher_pid, launcher_exe):
    """The .cmd that goes back once the launcher (PID) has closed. Returns its path."""
    work = Path(core.UPDATE_DIR)
    work.mkdir(parents=True, exist_ok=True)
    port = Path(core.PORT_DIR)
    user = Path(core.USER_DIR)
    failed = work / 'go_back_failed.txt'
    log = prep['log']
    undo = prep['undo']
    now = core.OWL_VERSION
    lines = [
        '@echo off', 'chcp 65001 >nul', 'setlocal', ':wait',
        f'"{SYSTEM32}\\tasklist.exe" /NH /FI "PID eq {launcher_pid}" 2>nul | '
        f'"{SYSTEM32}\\findstr.exe" /C:" {launcher_pid} " >nul && '
        f'("{SYSTEM32}\\ping.exe" -n 2 127.0.0.1 >nul & goto wait)',
        f'del "{failed}" 2>nul',
        f'rmdir /s /q "{undo}" 2>nul',
        # This version aside first: if the copy back fails it is put back from here.
        f'"{SYSTEM32}\\robocopy.exe" "{port}" "{undo}" /E /XD user /R:5 /W:1 /NP /NFL /NDL > "{log}"',
        f'if %ERRORLEVEL% GEQ 8 echo Could not copy OWL {now} aside, nothing changed, see go_back.log > "{failed}"',
        f'if exist "{failed}" goto restart',
        f'"{SYSTEM32}\\robocopy.exe" "{Path(entry["folder"]) / FILES}" "{port}" /E /XD user /R:20 /W:1 /NP /NFL '
        f'/NDL >> "{log}"',
        f'if %ERRORLEVEL% GEQ 8 goto putback',
    ]
    if prep['apply']:
        for name in SETTINGS_FILES:
            target = user / name
            lines.append(f'if exist "{target}" copy /y "{target}" "{target}.owl-{now}.bak" >nul')
            lines.append(f'if exist "{prep["apply"] / name}" copy /y "{prep["apply"] / name}" "{target}" >nul')
    lines += [
        f'rmdir /s /q "{undo}" 2>nul',
        'goto restart',
        ':putback',
        f'"{SYSTEM32}\\robocopy.exe" "{undo}" "{port}" /E /XD user /R:20 /W:1 /NP /NFL /NDL >> "{log}"',
        f'echo Going back to {entry["version"]} failed and OWL {now} was put back, see go_back.log > "{failed}"',
        ':restart',
        f'cd /d "{port}"',
        f'start "" "{port / launcher_exe}"',
        'endlocal',
    ]
    script = work / 'go_back.cmd'
    script.write_text('\r\n'.join(lines) + '\r\n', encoding='utf-8')
    return script


def failed_back(core):
    """The text of the last go-back script's failure, or ''."""
    try:
        return (Path(core.UPDATE_DIR) / 'go_back_failed.txt').read_text(encoding='utf-8', errors='replace').strip()
    except OSError:
        return ''


# -- 3. fetch the previous release --------------------------------------------------------------

def previous_release(releases, current):
    """The highest published release older than `current` with a Windows zip: {'version', 'name', 'url', 'size',
    'sha256' (or ''), 'page'}; None without one."""
    import kzsf_update
    mine = parse_version(current) or (0, 0, 0)
    best = None
    for release in releases if isinstance(releases, list) else []:
        version = parse_version(release.get('tag_name', ''))
        if release.get('draft') or not version or version >= mine:
            continue
        asset = next((a for a in release.get('assets', []) if kzsf_update.ASSET.match(a.get('name', ''))), None)
        if not asset or (best and version <= best['tuple']):
            continue
        name = '.'.join(map(str, version))
        digest = str(asset.get('digest') or '')
        sha = digest.split(':', 1)[1].lower() if digest.lower().startswith('sha256:') else ''
        body = SHA_IN_BODY.search(release.get('body') or '')
        pinned = KNOWN.get(name, {})
        sha = sha or (body.group(1).lower() if body else '') or pinned.get('sha256', '')
        if pinned and sha and pinned['sha256'] != sha:
            sha = 'mismatch'  # the published file is not the one this launcher knows: never used
        best = {'version': name, 'tuple': version, 'name': asset['name'], 'url': asset['browser_download_url'],
                'size': int(asset.get('size') or pinned.get('size') or 0), 'sha256': sha,
                'page': release.get('html_url') or f'https://github.com/{REPO}/releases'}
    return best


def fetch_text(core, release):
    if release['sha256'] == 'mismatch':
        check = tr(core, 'check_unknown', version=release['version'])
    elif release['sha256']:
        check = tr(core, 'check_sha', sha=release['sha256'][:16])
    else:
        check = tr(core, 'check_size')
    return tr(core, 'fetch_confirm', name=release['name'], size=core.human_size(release['size']),
              url=release['url'], check=check, version=release['version'])


def sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        while chunk := f.read(1 << 20):
            digest.update(chunk)
    return digest.hexdigest()


class FetchError(Exception):
    def __init__(self, key, **values):
        super().__init__(key)
        self.key, self.values = key, values


def fetch(core, release, download, extract, progress=None, cancelled=lambda: False, now=None):
    """Downloads the release zip, checks it, unpacks it as a kept copy. Returns the kept entry.
    download(release, folder, progress) / extract(zip, folder, launcher_exe) are kzsf_update's (tests pass fakes)."""
    if release.get('sha256') == 'mismatch':
        raise FetchError('check_unknown', version=release['version'])
    say = progress or (lambda *a: None)
    work = root(core) / 'download'
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    target = folder(core, release['version'])
    made = False
    try:
        def step(done, total):
            if cancelled():
                raise FetchError('stopped')
            say('fetching', done, total or release['size'])
        try:
            archive = download(release, work, step)
        except OSError as error:
            raise FetchError('fetch_failed', error=error) from error
        say('checking', 0, 0)
        if release.get('sha256') and sha256(archive) != release['sha256']:
            raise FetchError('fetch_bad', version=release['version'])
        say('unpacking', 0, 0)
        source = extract(archive, work / 'unpacked', core.LAUNCHER_EXE if hasattr(core, 'LAUNCHER_EXE')
                         else 'Killzone Shadow Fall OWL.exe')
        shutil.rmtree(target, ignore_errors=True)
        target.mkdir(parents=True)
        made = True
        shutil.move(str(source), str(target / FILES))
        size = port_size(target / FILES, skip=())
        (target / MARK).write_text(json.dumps(_mark(release['version'], size, 'download', now)) + '\n',
                                   encoding='utf-8')
        return next(e for e in kept(core) if e['version'] == release['version'])
    except BaseException:
        if made:
            shutil.rmtree(target, ignore_errors=True)
        raise
    finally:
        shutil.rmtree(work, ignore_errors=True)


# -- the Advanced page and the note after an update ----------------------------------------------

def item(core, previous=None):
    """The Advanced page entry: {'label', 'help', 'button', 'state': 'kept' | 'fetch' | 'none', 'version'}."""
    entry = newest_kept(core)
    if entry:
        return {'state': 'kept', 'version': entry['version'],
                'label': tr(core, 'label', version=entry['version']),
                'help': tr(core, 'help', version=entry['version'], size=core.human_size(entry['size'])),
                'button': tr(core, 'button', version=entry['version'])}
    if previous:
        return {'state': 'fetch', 'version': previous,
                'label': tr(core, 'label', version=previous), 'help': tr(core, 'help_fetch', version=previous),
                'button': tr(core, 'button', version=previous)}
    return {'state': 'none', 'version': '', 'label': tr(core, 'label_none'), 'help': tr(core, 'help_none'),
            'button': tr(core, 'button_none')}


def update_note(core, settings):
    """The one-time note after an update ("Updated to OWL x. ... go back to y"), or None. The caller stores
    settings['kept_note_seen'] = core.OWL_VERSION once shown."""
    entry = newest_kept(core)
    if not entry or settings.get('kept_note_seen') == core.OWL_VERSION:
        return None
    if entry['source'] != 'update':
        return None
    return {'text': tr(core, 'updated', now=core.OWL_VERSION, version=entry['version']), 'version': entry['version']}
