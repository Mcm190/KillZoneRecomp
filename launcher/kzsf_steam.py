# SPDX-License-Identifier: GPL-2.0-or-later
"""Steam: "Add to Steam" (a non-Steam shortcut with artwork) and the Steam Input templates (B34).

Add to Steam
  The game goes into every Steam account's non-Steam shortcuts (userdata/<id>/config/shortcuts.vdf, a
  binary file) as "Killzone Shadow Fall", the game's own name (so artwork tools such as SteamGridDB, Steam ROM
  Manager or BoilR find it), target = this launcher, options = --play (issue #48: no window, the saved
  options). The artwork (grid/<id>.png wide, <id>p.png tall, <id>_hero.png) is made from the player's OWN game
  folder (sce_sys/pic0.png), on this PC only, nothing is shipped or downloaded, and only where that picture
  does not exist yet: art a grid tool put there is never overwritten. Steam must be closed (it writes the file
  again when it quits), the old file is kept once as shortcuts.vdf.owl-before, and a second click changes
  nothing (the same shortcut is found again).

  Up to 1.3 the shortcut was "Killzone Shadow Fall (OWL)". An entry OWL wrote under that name (found by this
  launcher as its target with --play, never by the name alone) is renamed in place; its id changes with the
  name (Steam derives it from target + name), so its pictures move to the new id. A name the player chose
  is kept.

Steam Input templates
  launcher/data/steam/*.vdf are built here (template_text) and copied into <Steam>/controller_base/templates,
  where Steam's "Browse configs > Templates" lists them. The Deck one puts the OWL drone's four commands on the
  rear buttons: each button holds the left stick click and presses a D-pad direction, which is OWL's swipe chord
  for pads without a touchpad (src/runtime_pad.c). The idea of the rear-button layout is Hiliston's Steam Deck
  edition (github.com/HilistonGit/killzone-shadowfall-steam-deck, GPL-2.0), which presses View + D-pad
  in its own build; this one is rewritten for OWL's chord.

NOT tested inside Steam (no Deck or Steam account was available to the author): the files follow the format of
the templates Steam ships (tests compare their bindings and group names with the ones installed here, if Steam
is), and the shortcut file is checked by reading it back.
"""
import binascii
import io
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

NAME = 'Killzone Shadow Fall'
# The names OWL itself gave the shortcut before: renamed to NAME (migrate_shortcut).
OLD_NAMES = ('Killzone Shadow Fall (OWL)',)
LAUNCH_OPTIONS = '--play'
BACKUP = 'shortcuts.vdf.owl-before'
TEMPLATE_PREFIX = 'controller_'

TEXTS = {
    'es': {
        'add_label': 'Agregar a Steam',
        'add_help': 'Agrega el juego a tu biblioteca de Steam como «Killzone Shadow Fall», juego que no es de Steam, '
                    'con su imagen (sale de tu propia carpeta del juego, solo en tu PC). Así se juega desde el modo '
                    'Big Picture o la Steam Deck. Con el nombre original del juego, los programas de carátulas '
                    '(SteamGridDB, Steam ROM Manager, BoilR) lo encuentran; sus imágenes nunca se reemplazan. '
                    'Cierra Steam antes.',
        'add_button': 'Agregar',
        'add_done': 'Listo: «{name}» está en Steam ({n} cuenta(s)). Abre Steam y búscalo en tu biblioteca.{art}',
        'add_again': 'Ya estaba en Steam ({n} cuenta(s)).{art}',
        'add_renamed': 'Listo: el acceso ahora se llama «{name}», el nombre original del juego ({n} cuenta(s)); sus '
                       'imágenes pasaron con él.{art}',
        'art_ok': ' Imagen: {n} archivos nuevos.',
        'art_kept': ' Ya tenía imágenes: se dejaron como estaban.',
        'art_none': ' Sin imagen: no se encontró sce_sys/pic0.png en la carpeta del juego.',
        'steam_running': 'Steam está abierto. Ciérralo del todo (menú Steam > Salir) y vuelve a intentar: si no, '
                         'Steam borra el cambio al cerrarse.',
        'steam_missing': 'No se encontró Steam en este PC.',
        'steam_no_users': 'Steam está instalado pero todavía no tiene ninguna cuenta (abre Steam e inicia sesión una '
                          'vez).',
        'steam_failed': 'No se pudo agregar a Steam: {error}',
        'tpl_label': 'Plantillas de Steam Input',
        'tpl_help': 'Instala en Steam las plantillas de mando de OWL, una por tipo de mando, con los botones ya '
                    'asignados: Steam Deck y Steam Controller (los botones traseros dan las órdenes del OWL), '
                    'DualSense, DualShock 4, Xbox, mando Pro de Switch y otros mandos como los 8BitDo (las palancas '
                    'traseras sirven para las órdenes). Luego, en Steam: Configuración del mando > Plantillas, y '
                    'elige la de «OWL» para tu mando. Con un DualSense lo mejor es desactivar Steam Input para este '
                    'juego: así OWL maneja los gatillos y el touchpad.',
        'tpl_button': 'Instalar',
        'tpl_done': 'Listo: {n} plantillas en Steam. En Steam abre Configuración del mando > Plantillas y elige '
                    '«OWL».',
        'tpl_none': 'No se pudo copiar las plantillas (faltan en esta instalación de OWL).',
    },
    'en': {
        'add_label': 'Add to Steam',
        'add_help': 'Adds the game to your Steam library as "Killzone Shadow Fall", a non-Steam game, with its picture '
                    '(made from your own game folder, on this PC only). Then you can play from Big Picture or on a '
                    'Steam Deck. With the game\'s own name, artwork tools (SteamGridDB, Steam ROM Manager, BoilR) find '
                    'it; their pictures are never replaced. Close Steam first.',
        'add_button': 'Add',
        'add_done': 'Done: "{name}" is in Steam ({n} account(s)). Open Steam and look in your library.{art}',
        'add_again': 'It was already in Steam ({n} account(s)).{art}',
        'add_renamed': 'Done: the shortcut is now called "{name}", the game\'s own name ({n} account(s)); its '
                       'pictures moved with it.{art}',
        'art_ok': ' Picture: {n} new files.',
        'art_kept': ' It already had pictures: they were kept.',
        'art_none': ' No picture: sce_sys/pic0.png was not found in the game folder.',
        'steam_running': 'Steam is open. Close it completely (Steam menu > Exit) and try again: otherwise Steam '
                         'throws the change away when it closes.',
        'steam_missing': 'Steam was not found on this PC.',
        'steam_no_users': 'Steam is installed but has no account yet (open Steam and sign in once).',
        'steam_failed': 'Could not add it to Steam: {error}',
        'tpl_label': 'Steam Input templates',
        'tpl_help': 'Installs the OWL controller templates in Steam, one per pad type, buttons already assigned: '
                    'Steam Deck and Steam Controller (the rear buttons give the OWL drone\'s commands), DualSense, '
                    'DualShock 4, Xbox, Switch Pro and other pads such as 8BitDo (the back paddles give the commands). '
                    'Then in Steam: Controller settings > Templates, and pick the "OWL" one for your pad. With a '
                    'DualSense, turning Steam Input off for this game is best: OWL then drives the triggers and the '
                    'touchpad itself.',
        'tpl_button': 'Install',
        'tpl_done': 'Done: {n} templates in Steam. In Steam open Controller settings > Templates and pick "OWL".',
        'tpl_none': 'The templates could not be copied (they are missing from this OWL install).',
    },
}


class SteamError(Exception):
    """A problem the player can act on: the message is the text to show."""


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


# -- finding Steam --------------------------------------------------------------------------------

def steam_root():
    """Steam's folder (Windows registry, then the usual places), or None."""
    candidates = []
    if sys.platform == 'win32':
        try:
            import winreg
            for hive, key in ((winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam'),
                              (winreg.HKEY_LOCAL_MACHINE, r'SOFTWARE\WOW6432Node\Valve\Steam')):
                try:
                    with winreg.OpenKey(hive, key) as handle:
                        value = winreg.QueryValueEx(handle, 'SteamPath' if hive == winreg.HKEY_CURRENT_USER
                                                    else 'InstallPath')[0]
                        candidates.append(Path(value))
                except OSError:
                    pass
        except ImportError:
            pass
        for variable in ('ProgramFiles(x86)', 'ProgramFiles'):
            if os.environ.get(variable):
                candidates.append(Path(os.environ[variable]) / 'Steam')
    else:
        home = Path.home()
        candidates += [home / '.steam' / 'steam', home / '.local' / 'share' / 'Steam']
    for folder in candidates:
        if (folder / 'userdata').is_dir() or (folder / 'controller_base').is_dir():
            return folder
    return None


def steam_users(root):
    """The account folders (userdata/<numeric id>) that have a config folder or can get one."""
    base = Path(root) / 'userdata'
    try:
        folders = [p for p in base.iterdir() if p.is_dir() and p.name.isdigit() and p.name != '0']
    except OSError:
        return []
    return sorted(folders, key=lambda p: p.name)


def steam_running():
    """True when Steam is open (its client rewrites shortcuts.vdf when it quits)."""
    if sys.platform != 'win32':
        try:
            return subprocess.run(['pgrep', '-x', 'steam'], capture_output=True, timeout=10).returncode == 0
        except (OSError, subprocess.SubprocessError):
            return False
    try:
        out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq steam.exe', '/NH'], capture_output=True, text=True,
                             timeout=20, creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0)).stdout
    except (OSError, subprocess.SubprocessError):
        return False
    return 'steam.exe' in out.lower()


# -- binary VDF (shortcuts.vdf) -------------------------------------------------------------------

END, MAP, STRING, INT32 = 0x08, 0x00, 0x01, 0x02


def _cstr(data, pos):
    end = data.index(b'\0', pos)
    return data[pos:end].decode('utf-8', 'replace'), end + 1


def parse_binary_vdf(data):
    """{key: value} from Steam's binary key-values (maps are dicts, strings str, numbers int)."""
    def read_map(pos):
        result = {}
        while True:
            kind = data[pos]
            pos += 1
            if kind == END:
                return result, pos
            key, pos = _cstr(data, pos)
            if kind == MAP:
                result[key], pos = read_map(pos)
            elif kind == STRING:
                result[key], pos = _cstr(data, pos)
            elif kind == INT32:
                result[key] = struct.unpack_from('<I', data, pos)[0]
                pos += 4
            else:
                raise ValueError(f'unknown value type {kind} at {pos - 1}')
    result, pos = read_map(0)
    return result


def write_binary_vdf(tree):
    out = io.BytesIO()

    def write_map(mapping):
        for key, value in mapping.items():
            if isinstance(value, dict):
                out.write(bytes([MAP]) + key.encode('utf-8') + b'\0')
                write_map(value)
            elif isinstance(value, str):
                out.write(bytes([STRING]) + key.encode('utf-8') + b'\0' + value.encode('utf-8') + b'\0')
            else:
                out.write(bytes([INT32]) + key.encode('utf-8') + b'\0' + struct.pack('<I', value & 0xFFFFFFFF))
        out.write(bytes([END]))
    write_map(tree)
    return out.getvalue()


def shortcut_appid(exe, name):
    """The id Steam gives a non-Steam shortcut (CRC-32 of the quoted exe plus the name, top bit set)."""
    return (binascii.crc32((exe + name).encode('utf-8')) & 0xFFFFFFFF) | 0x80000000


def shortcut_entry(exe, name, start_dir, icon='', options=LAUNCH_OPTIONS):
    quoted = f'"{exe}"'
    return {'appid': shortcut_appid(quoted, name), 'AppName': name, 'Exe': quoted, 'StartDir': f'"{start_dir}"',
            'icon': str(icon or ''), 'ShortcutPath': '', 'LaunchOptions': options, 'IsHidden': 0,
            'AllowDesktopConfig': 1, 'AllowOverlay': 1, 'OpenVR': 0, 'Devkit': 0, 'DevkitGameID': '',
            'DevkitOverrideAppID': 0, 'LastPlayTime': 0, 'FlatpakAppID': '', 'tags': {}}


def same_shortcut(entry, exe, options=LAUNCH_OPTIONS):
    """An entry that already starts this launcher with --play (any name the player gave it)."""
    have = str(entry.get('Exe', entry.get('exe', ''))).strip('"').lower().replace('/', '\\')
    return have == str(exe).lower().replace('/', '\\') and \
        str(entry.get('LaunchOptions', entry.get('launchoptions', ''))).strip() == options


def add_shortcut(vdf_path, entry):
    """Adds `entry` to shortcuts.vdf (the file is made when missing). Returns (appid, added): the id of the
    entry that starts this game (the new one, or the one already there)."""
    vdf_path = Path(vdf_path)
    tree = {'shortcuts': {}}
    if vdf_path.is_file():
        data = vdf_path.read_bytes()
        if data.strip(b'\0'):
            tree = parse_binary_vdf(data)
        tree.setdefault('shortcuts', {})
    shortcuts = tree['shortcuts']
    exe = entry['Exe'].strip('"')
    for existing in shortcuts.values():
        if isinstance(existing, dict) and same_shortcut(existing, exe, entry['LaunchOptions']):
            return int(existing.get('appid', entry['appid'])) & 0xFFFFFFFF, False
    if vdf_path.is_file() and not (vdf_path.parent / BACKUP).exists():
        shutil.copy2(vdf_path, vdf_path.parent / BACKUP)
    index = 0
    while str(index) in shortcuts:
        index += 1
    shortcuts[str(index)] = entry
    vdf_path.parent.mkdir(parents=True, exist_ok=True)
    tmp = vdf_path.with_name(vdf_path.name + '.owl-tmp')
    tmp.write_bytes(write_binary_vdf(tree))
    os.replace(tmp, vdf_path)
    return entry['appid'], True


def migrate_shortcut(vdf_path, entry):
    """Renames the shortcut OWL wrote under an old name (OLD_NAMES) to entry's name, in place: the entry that
    starts this launcher with the same options, never one found by its name alone. Returns the old id when it
    renamed one (its pictures are moved by move_art), else None. Nothing changes when the file has an entry with
    the new name already, or when the player renamed it."""
    vdf_path = Path(vdf_path)
    if not vdf_path.is_file():
        return None
    data = vdf_path.read_bytes()
    if not data.strip(b'\0'):
        return None
    tree = parse_binary_vdf(data)
    shortcuts = tree.get('shortcuts', {})
    exe = entry['Exe'].strip('"')
    ours = [e for e in shortcuts.values() if isinstance(e, dict) and same_shortcut(e, exe, entry['LaunchOptions'])]
    if not ours or any(str(e.get('AppName', e.get('appname', ''))) == entry['AppName'] for e in ours):
        return None
    old = next((e for e in ours if str(e.get('AppName', e.get('appname', ''))) in OLD_NAMES), None)
    if old is None:
        return None
    name_key = 'AppName' if 'AppName' in old else 'appname'
    old_id = old.get('appid')
    old_id = (int(old_id) & 0xFFFFFFFF) if old_id is not None else \
        shortcut_appid(str(old.get('Exe', old.get('exe', ''))), str(old[name_key]))
    old[name_key] = entry['AppName']
    old['appid'] = entry['appid']
    if not (vdf_path.parent / BACKUP).exists():
        shutil.copy2(vdf_path, vdf_path.parent / BACKUP)
    tmp = vdf_path.with_name(vdf_path.name + '.owl-tmp')
    tmp.write_bytes(write_binary_vdf(tree))
    os.replace(tmp, vdf_path)
    return old_id


# -- artwork --------------------------------------------------------------------------------------

ART = (('{id}.png', 920, 430), ('{id}p.png', 600, 900), ('{id}_hero.png', 1920, 620))
# What follows the id in the grid folder's file names: wide, tall, hero, logo, icon (any picture type; grid tools
# write .jpg, .webp or animated .png too), and Steam's logo position file.
_ART_NAME = re.compile(r'^(p|_hero|_logo|_icon)?\.[A-Za-z0-9]+$')


def art_exists(grid_dir, appid, kind=''):
    """True when the grid folder has a picture of this kind for the id, whoever made it."""
    try:
        return any(p.suffix.lower() != '.json' for p in Path(grid_dir).glob(f'{appid}{kind}.*'))
    except OSError:
        return False


def move_art(grid_dir, old_id, new_id):
    """Moves the pictures of a renamed shortcut to its new id (a file the new id has already stays). Returns how
    many moved."""
    grid_dir = Path(grid_dir)
    if not grid_dir.is_dir() or old_id == new_id:
        return 0
    moved = 0
    for path in sorted(grid_dir.iterdir()):
        rest = path.name[len(str(old_id)):]
        if path.is_file() and path.name.startswith(str(old_id)) and _ART_NAME.match(rest):
            target = grid_dir / f'{new_id}{rest}'
            if not target.exists():
                os.replace(path, target)
                moved += 1
    return moved


def make_art(game_dir, grid_dir, appid):
    """The grid pictures from the player's own sce_sys/pic0.png: files written. Needs the picture; with Pillow
    each is cut to Steam's size, without it the picture is copied as the wide and hero ones. A kind of picture the
    id already has (made by OWL before, or by a grid tool) is left as it is."""
    source = Path(game_dir or '.') / 'sce_sys' / 'pic0.png'
    if not source.is_file():
        return []
    grid_dir = Path(grid_dir)
    grid_dir.mkdir(parents=True, exist_ok=True)
    written = []
    missing = [art for art in ART if not art_exists(grid_dir, appid, art[0][len('{id}'):-len('.png')])]
    if not missing:
        return []
    try:
        from PIL import Image
    except ImportError:
        for pattern, _, _ in missing:
            if 'p.png' in pattern:
                continue
            target = grid_dir / pattern.format(id=appid)
            shutil.copyfile(source, target)
            written.append(target)
        return written
    with Image.open(source) as picture:
        base = picture.convert('RGB')
    for pattern, width, height in missing:
        scale = max(width / base.width, height / base.height)
        size = (max(width, round(base.width * scale)), max(height, round(base.height * scale)))
        scaled = base.resize(size, Image.LANCZOS)
        left, top = (size[0] - width) // 2, (size[1] - height) // 2
        target = grid_dir / pattern.format(id=appid)
        scaled.crop((left, top, left + width, top + height)).save(target, 'PNG')
        written.append(target)
    return written


def launch_program(core):
    """(program, launch options) of the shortcut. Windows: this launcher's .exe, as before. Linux and the Steam
    Deck: the AppImage when the launcher runs from one, else the folder's kzsf.sh (Deck/Linux folder package),
    else python3 with launcher/kzsf_launcher.py (a source checkout)."""
    if sys.platform == 'win32':
        exe = Path(sys.executable) if getattr(sys, 'frozen', False) else Path(core.PORT_DIR) / 'Killzone Shadow Fall.exe'
        return exe, LAUNCH_OPTIONS
    appimage = os.environ.get('APPIMAGE', '')
    if appimage and Path(appimage).is_file():
        return Path(appimage), LAUNCH_OPTIONS
    script = Path(core.PORT_DIR) / 'kzsf.sh'
    if script.is_file():
        return script, LAUNCH_OPTIONS
    launcher = Path(core.PORT_DIR) / 'launcher' / 'kzsf_launcher.py'
    return Path(shutil.which('python3') or sys.executable), f'"{launcher}" {LAUNCH_OPTIONS}'


def add_to_steam(core, settings, root=None, running=None):
    """Adds the game to every Steam account. Returns the text to show; SteamError when it can't be done."""
    root = Path(root) if root else steam_root()
    if root is None:
        raise SteamError(tr(core, 'steam_missing'))
    users = steam_users(root)
    if not users:
        raise SteamError(tr(core, 'steam_no_users'))
    if (steam_running if running is None else running)():
        raise SteamError(tr(core, 'steam_running'))
    exe, options = launch_program(core)
    icon = Path(core.PORT_DIR) / 'launcher' / 'kzsf.ico'
    if sys.platform != 'win32' and not icon.is_file():
        icon = Path(core.PORT_DIR) / 'launcher' / 'kzsf.png'  # the Linux packages ship the PNG only
    entry = shortcut_entry(exe, NAME, core.PORT_DIR, icon if icon.is_file() else '', options)
    added_any, renamed_any, art_files = False, False, 0
    for user in users:
        grid = user / 'config' / 'grid'
        old_id = migrate_shortcut(user / 'config' / 'shortcuts.vdf', entry)
        if old_id is not None:
            renamed_any = True
            move_art(grid, old_id, entry['appid'])
        appid, added = add_shortcut(user / 'config' / 'shortcuts.vdf', entry)
        added_any |= added
        art_files += len(make_art(settings.get('game_dir', ''), grid, appid))
    if art_files:
        art = tr(core, 'art_ok', n=art_files)
    elif (Path(settings.get('game_dir', '') or '.') / 'sce_sys' / 'pic0.png').is_file():
        art = tr(core, 'art_kept')
    else:
        art = tr(core, 'art_none')
    key = 'add_done' if added_any else 'add_renamed' if renamed_any else 'add_again'
    return tr(core, key, name=NAME, n=len(users), art=art)


# -- Steam Input templates ------------------------------------------------------------------------

def vdf_text(tree, indent=0):
    """Steam's text key-values: lists are repeated keys (several "binding" lines, several "group" blocks)."""
    pad = '\t' * indent
    lines = []
    for key, value in tree:
        if isinstance(value, list):
            lines += [pad + f'"{key}"', pad + '{', vdf_text(value, indent + 1), pad + '}']
        else:
            if '"' in value or '\n' in value:
                raise ValueError(f'a quote or a line break in the value of {key}')   # Steam's parser would break
            lines.append(pad + f'"{key}"\t\t"{value}"')
    return '\n'.join(line for line in lines if line != '')


def parse_vdf_text(text):
    """The inverse, for the tests: a list of (key, value-or-list) pairs."""
    tokens = re.findall(r'"((?:[^"\\]|\\.)*)"|([{}])', text)
    pos = 0

    def read_block():
        nonlocal pos
        pairs = []
        while pos < len(tokens):
            quoted, brace = tokens[pos]
            if brace == '}':
                pos += 1
                return pairs
            key = quoted
            pos += 1
            nxt_quoted, nxt_brace = tokens[pos]
            if nxt_brace == '{':
                pos += 1
                pairs.append((key, read_block()))
            else:
                pairs.append((key, nxt_quoted))
                pos += 1
        return pairs
    return read_block()


def _binding(*names):
    return [('binding', name) for name in names]


def _press(activator, *names):
    return [(activator, [('bindings', _binding(*names))])]


def _button(name, *names):
    return (name, [('activators', _press('Full_Press', *names))])


def _group(gid, mode, inputs, settings=None):
    block = [('id', str(gid)), ('mode', mode), ('inputs', inputs)]
    if settings:
        block.append(('settings', settings))
    return ('group', block)


def _dpad(gid):
    names = (('dpad_north', 'dpad_up'), ('dpad_south', 'dpad_down'), ('dpad_east', 'dpad_right'),
             ('dpad_west', 'dpad_left'))
    inputs = [(name, [('activators', [('Full_Press', [('bindings', _binding(f'xinput_button {button}')),
                                                      ('settings', [('haptic_intensity', '1')])])])])
              for name, button in names]
    return _group(gid, 'dpad', inputs, [('requires_click', '0')])


def _click(gid, button):
    return _group(gid, 'joystick_move', [('click', [('activators', _press('Full_Press', f'xinput_button {button}'))])])


CHORD = 'xinput_button JOYSTICK_LEFT'          # the left stick click: OWL's swipe modifier (pad_swipes = L3)
REAR = (('button_back_left_upper', 'L4', 'up'), ('button_back_left', 'L5', 'down'),
        ('button_back_right_upper', 'R4', 'left'), ('button_back_right', 'R5', 'right'))
PHOTO = 'key_press F8, Photo mode'             # OWL's photo mode key (the game has the focus when Steam started it)


def _dpad_commands(gid):
    """A touchpad half as the four OWL commands: clicking its top / bottom / right / left edge holds the left stick
    click and presses that D-pad direction (OWL's swipe chord)."""
    names = (('dpad_north', 'dpad_up'), ('dpad_south', 'dpad_down'), ('dpad_east', 'dpad_right'),
             ('dpad_west', 'dpad_left'))
    inputs = [(name, [('activators', _press('Full_Press', CHORD, f'xinput_button {button}'))]) for name, button in names]
    return _group(gid, 'dpad', inputs, [('requires_click', '1')])


def _single_click(gid, *names):
    return _group(gid, 'single_button', [('click', [('activators', _press('Full_Press', *names))])])


# kind: (Steam's controller type, extras). Every template is the pad as the game expects it (sticks, triggers,
# bumpers, face buttons, D-pad, Start/Options = pause menu, L3 + D-pad = the OWL commands; Start + Select opens the
# settings menu in the game itself). Extras:
#   rear4    the four rear buttons give the four OWL commands (Steam Deck, Steam Controller)
#   paddles  the two back paddles (DualSense Edge, 8BitDo and other pads with paddles) hold OWL's command
#            modifier: keep one held and press a D-pad direction
#   capture  the capture / share button opens OWL's photo mode (F8)
#   ds       DualSense / DualShock 4: Create / Share = photo mode; the touchpad's left half clicks the game's
#            touchpad button, the edges of its right half give the four OWL commands
# Steam's names for the types come from the templates Steam ships (controller_triton: Steam's own chord_triton.vdf;
# Steam ships no gamepad template for it, so that one is made without the controller).
PADS = {
    'deck': ('controller_neptune', {'rear4'}),
    'xbox360': ('controller_xbox360', set()),
    'xboxone': ('controller_xboxone', set()),
    'ps5': ('controller_ps5', {'ds', 'paddles'}),
    'ps4': ('controller_ps4', {'ds'}),
    'switch_pro': ('controller_switch_pro', {'capture', 'paddles'}),
    'generic': ('controller_generic', {'paddles'}),
    'triton': ('controller_triton', {'rear4', 'capture'}),
}

_COMMANDS_EN = ('To command the OWL hold the left stick click (L3) and press a D-pad direction (OWL option '
                '\u201cSwipes for pads without a touchpad\u201d, default L3).')
_COMMANDS_ES = ('Para dar órdenes al OWL mantén el clic del stick izquierdo (L3) y pulsa una dirección de la cruceta '
                '(opción de OWL \u00abDeslizar del touchpad sin touchpad\u00bb, por defecto L3).')
_REAR_EN = ('The four rear buttons command the OWL drone without taking your thumbs off the sticks: L4 up, L5 down, '
            'R4 left, R5 right (each holds the left stick click and presses a D-pad direction; OWL\'s option '
            '\u201cSwipes for pads without a touchpad\u201d must be on L3, its default).')
_REAR_ES = ('Los cuatro botones traseros dan órdenes al OWL sin soltar los sticks: L4 arriba, L5 abajo, R4 izquierda, '
            'R5 derecha (cada uno mantiene el clic del stick izquierdo y pulsa una dirección de la cruceta; en OWL, '
            '\u00abDeslizar del touchpad sin touchpad\u00bb debe estar en L3, que es lo normal).')
# The Steam Deck and the Steam Controller get one layout (Jan, 2026-12-27): the same OWL commands on the same
# physical places and the same words; each description ends with the one place where the hardware differs.
_STEAM_EN = ('Same layout on the Steam Deck and the Steam Controller: A B X Y, sticks, D-pad, bumpers (L1 R1) and '
             'triggers (L2 R2) as the game expects them, View = the game\'s touchpad button, Menu = pause, trackpads '
             'off. ' + _REAR_EN + ' Rear-button idea: Hiliston\'s Steam Deck edition (GPL-2.0).')
_STEAM_ES = ('La misma disposición en la Steam Deck y en el Steam Controller: A B X Y, sticks, cruceta, bumpers '
             '(L1 R1) y gatillos (L2 R2) como los espera el juego, View = el botón del touchpad del juego, Menu = '
             'pausa, trackpads apagados. ' + _REAR_ES + ' Idea de los botones traseros: la edición Steam Deck de '
             'Hiliston (GPL-2.0).')
_PADDLES_EN = ' Back paddles, if the pad has them: hold one and press a D-pad direction for the same commands.'
_PADDLES_ES = ' Palancas traseras, si el mando las tiene: mantén una y pulsa una dirección de la cruceta para lo mismo.'

TITLES = {
    'deck': ('OWL: Steam Deck, rear buttons command the OWL', 'OWL: Steam Deck, botones traseros para el OWL',
             _STEAM_EN + ' Steam Deck: the touchscreen and the Steam and Quick Access buttons stay with Steam.',
             _STEAM_ES + ' Steam Deck: la pantalla táctil y los botones Steam y de acceso rápido quedan para Steam.'),
    'xbox': ('OWL: Xbox-style gamepad', 'OWL: mando tipo Xbox',
             'The pad as the game expects it. ' + _COMMANDS_EN,
             'El mando como lo espera el juego. ' + _COMMANDS_ES),
    'ps5': ('OWL: DualSense with Steam Input on', 'OWL: DualSense con Steam Input',
            'Best with a DualSense: turn Steam Input off for this game, then OWL drives the adaptive triggers, the '
            'light bar and the touchpad swipes itself. With Steam Input on, this template: touchpad left half click = '
            'the game\'s touchpad button; click the top, bottom, right or left edge of the right half = the four OWL '
            'commands; Create = OWL photo mode. ' + _COMMANDS_EN + _PADDLES_EN,
            'Lo mejor con un DualSense: desactiva Steam Input para este juego y OWL maneja los gatillos adaptativos, '
            'la barra de luz y los deslizamientos del touchpad. Con Steam Input, esta plantilla: clic en la mitad '
            'izquierda del touchpad = el botón del touchpad del juego; clic en el borde de arriba, abajo, derecha o '
            'izquierda de la mitad derecha = las cuatro órdenes del OWL; Create = modo foto de OWL. ' + _COMMANDS_ES +
            _PADDLES_ES),
    'ps4': ('OWL: DualShock 4 with Steam Input on', 'OWL: DualShock 4 con Steam Input',
            'Best: turn Steam Input off for this game, then OWL reads the touchpad swipes itself. With Steam Input '
            'on, this template: touchpad left half click = the game\'s touchpad button; click the top, bottom, right '
            'or left edge of the right half = the four OWL commands; Share = OWL photo mode. ' + _COMMANDS_EN,
            'Lo mejor: desactiva Steam Input para este juego y OWL lee los deslizamientos del touchpad. Con Steam '
            'Input, esta plantilla: clic en la mitad izquierda del touchpad = el botón del touchpad del juego; clic '
            'en el borde de arriba, abajo, derecha o izquierda de la mitad derecha = las cuatro órdenes del OWL; '
            'Share = modo foto de OWL. ' + _COMMANDS_ES),
    'switch_pro': ('OWL: Switch Pro controller', 'OWL: mando Pro de Switch',
                   'Buttons by position, as on an Xbox pad (Steam\'s Nintendo layout setting decides the labels). '
                   'Capture = OWL photo mode. ' + _COMMANDS_EN + _PADDLES_EN,
                   'Botones por posición, como en un mando Xbox (la opción de Steam de disposición Nintendo decide '
                   'las letras). Captura = modo foto de OWL. ' + _COMMANDS_ES + _PADDLES_ES),
    'generic': ('OWL: other gamepads (8BitDo and others)', 'OWL: otros mandos (8BitDo y otros)',
                'The pad as the game expects it. ' + _COMMANDS_EN + _PADDLES_EN,
                'El mando como lo espera el juego. ' + _COMMANDS_ES + _PADDLES_ES),
    'triton': ('OWL: Steam Controller, rear buttons command the OWL',
               'OWL: Steam Controller, botones traseros para el OWL',
               _STEAM_EN + ' Steam Controller: Capture = OWL photo mode (the Steam Deck has no Capture button). Made '
               'from Steam\'s own files for this controller, without the controller in hand.',
               _STEAM_ES + ' Steam Controller: Captura = modo foto de OWL (la Steam Deck no tiene botón Captura). '
               'Hecha con los archivos de Steam para este mando, sin tenerlo en la mano.'),
}


def template_tree(kind):
    """kind: a key of PADS ('deck', 'xbox360', 'xboxone', 'ps5', 'ps4', 'switch_pro', 'generic', 'triton')."""
    ctype, extras = PADS[kind]
    title_en, title_es, desc_en, desc_es = TITLES['xbox' if kind in ('xbox360', 'xboxone') else kind]
    photo_on_menu = 'ds' in extras
    switches = [_button('button_escape', 'xinput_button start'),
                _button('button_menu', PHOTO if photo_on_menu else 'xinput_button select'),
                _button('left_bumper', 'xinput_button shoulder_left'),
                _button('right_bumper', 'xinput_button shoulder_right')]
    if 'capture' in extras:
        switches.append(_button('button_capture', PHOTO))
    if 'rear4' in extras:
        arrows = {'up': 'dpad_up', 'down': 'dpad_down', 'left': 'dpad_left', 'right': 'dpad_right'}
        switches += [_button(source, CHORD, f'xinput_button {arrows[direction]}') for source, _, direction in REAR]
    if 'paddles' in extras:
        switches += [_button('button_back_left', CHORD), _button('button_back_right', CHORD)]
    groups = [
        _group(0, 'four_buttons', [_button('button_a', 'xinput_button A'), _button('button_b', 'xinput_button B'),
                                   _button('button_x', 'xinput_button X'), _button('button_y', 'xinput_button Y')]),
        _click(3, 'JOYSTICK_LEFT'), _click(8, 'JOYSTICK_RIGHT'),
        _group(4, 'trigger', [], [('output_trigger', '1')]), _group(5, 'trigger', [], [('output_trigger', '2')]),
        _dpad(9), _group(7, 'switches', switches),
    ]
    sources = [('7', 'switch active'), ('0', 'button_diamond active'), ('3', 'joystick active'),
               ('4', 'left_trigger active'), ('5', 'right_trigger active'), ('8', 'right_joystick active'),
               ('9', 'dpad active')]
    if 'ds' in extras:
        groups += [_single_click(10, 'xinput_button select'), _dpad_commands(11)]
        sources += [('10', 'left_trackpad active'), ('11', 'right_trackpad active')]
    return [('controller_mappings', [
        ('version', '3'), ('title', title_en), ('description', desc_en), ('controller_type', ctype),
        ('major_revision', '0'), ('minor_revision', '0'), ('Timestamp', '1043086522'),
        ('localization', [('english', [('title', title_en), ('description', desc_en)]),
                          ('spanish', [('title', title_es), ('description', desc_es)])]),
        *groups,
        ('preset', [('id', '0'), ('name', 'Default'), ('group_source_bindings', sources)]),
        ('settings', [('left_trackpad_mode', '0'), ('right_trackpad_mode', '0')]),
    ])]


TEMPLATES = {'controller_neptune_owl_rear_buttons.vdf': 'deck', 'controller_xbox360_owl_gamepad.vdf': 'xbox360',
             'controller_xboxone_owl_gamepad.vdf': 'xboxone', 'controller_ps5_owl_gamepad.vdf': 'ps5',
             'controller_ps4_owl_gamepad.vdf': 'ps4', 'controller_switch_pro_owl_gamepad.vdf': 'switch_pro',
             'controller_generic_owl_gamepad.vdf': 'generic', 'controller_triton_owl_rear_buttons.vdf': 'triton'}


def template_text(kind):
    return vdf_text(template_tree(kind)) + '\n'


def install_templates(core, root=None):
    """Copies the templates into <Steam>/controller_base/templates; returns the text to show."""
    root = Path(root) if root else steam_root()
    if root is None:
        raise SteamError(tr(core, 'steam_missing'))
    target = root / 'controller_base' / 'templates'
    target.mkdir(parents=True, exist_ok=True)
    for name, kind in TEMPLATES.items():
        (target / name).write_text(template_text(kind), encoding='utf-8', newline='\n')
    return tr(core, 'tpl_done', n=len(TEMPLATES))


def write_templates(folder):
    """The template files in `folder` (docs/steam-input/ in a release; the tests)."""
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    for name, kind in TEMPLATES.items():
        (folder / name).write_text(template_text(kind), encoding='utf-8', newline='\n')
    return sorted(TEMPLATES)
