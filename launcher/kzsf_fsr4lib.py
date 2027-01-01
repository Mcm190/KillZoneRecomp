# SPDX-License-Identifier: GPL-2.0-or-later
"""The FSR 4.1 library on Linux (the game side is gpu ffx_sdk_loader.cpp).

The packages bring amd_fidelityfx_upscaler_vk.so (github.com/Astyyyyy/fsr4-vk, GPL-3.0; tools/fsr41_build.sh) in
fsr41/. Who has another build of it says here where that is, and it is used instead: the launcher setting 'fsr4_lib'
(the file, or the folder it is in), --fsr4=<path> for one run, or GOW3_FFX_DIR in the environment. The checks here only
read the file; nothing of it runs in the launcher. Without any, or when it cannot start, the game has its own FSR 4.
"""
import os
import struct
from pathlib import Path

NAME = 'amd_fidelityfx_upscaler_vk.so'
NAMES = (NAME, 'libamd_fidelityfx_upscaler_vk.so')
REQUIRED = ('ffxCreateContext', 'ffxDestroyContext', 'ffxConfigure', 'ffxQuery', 'ffxDispatch')
KEY = 'fsr4_lib'
INCLUDED = None  # the package's folder for it (kzsf_launcher sets it)

TEXTS = {
    'es': {
        'label': 'Biblioteca FSR 4.1 (opcional)',
        'help': 'No hace falta elegir nada. Si tienes otra versión de la biblioteca FSR 4.1 para Linux (' + NAME + '), '
                'di aquí dónde está y se usa esa.',
        'none': 'Sin elegir: se usa el FSR 4 incluido',
        'included': 'Incluida',
        'ready': 'Lista: {path}',
        'method': 'AMD FSR 4.1',
        'browse': 'Elegir archivo…', 'clear': 'Quitar', 'title': 'Elige ' + NAME,
        'not_found': 'No se encuentra: {path}',
        'no_file': NAME + ' no está en {path}',
        'not_library': 'No es una biblioteca de Linux de 64 bits: {path}',
        'windows': 'Es una DLL de Windows; la versión de Linux necesita ' + NAME,
        'no_api': 'No es una biblioteca FSR 4 (le faltan las funciones de FidelityFX): {path}',
        'damaged': 'El archivo está incompleto o dañado: {path}',
        'needed': 'Elige antes tu biblioteca FSR 4.1, más abajo.',
        'needed_short': 'falta la biblioteca',
    },
    'en': {
        'label': 'FSR 4.1 library (optional)',
        'help': 'Nothing needs choosing. If you have another version of the FSR 4.1 library for Linux (' + NAME + '), '
                'say where it is and that one is used.',
        'none': 'None chosen: the built-in FSR 4 is used',
        'included': 'Included',
        'ready': 'Ready: {path}',
        'method': 'AMD FSR 4.1',
        'browse': 'Choose file…', 'clear': 'Remove', 'title': 'Choose ' + NAME,
        'not_found': 'Not found: {path}',
        'no_file': NAME + ' is not in {path}',
        'not_library': 'Not a 64-bit Linux library: {path}',
        'windows': 'That is a Windows DLL; the Linux build needs ' + NAME,
        'no_api': 'Not an FSR 4 library (it lacks the FidelityFX functions): {path}',
        'damaged': 'The file is incomplete or damaged: {path}',
        'needed': 'Choose your FSR 4.1 library first, further down.',
        'needed_short': 'library not chosen',
    },
}

_checked = {}  # path -> (size, mtime_ns, reason): status() runs on every page draw


def text(key, lang='en', **values):
    words = TEXTS.get(lang, TEXTS['en']).get(key) or TEXTS['en'][key]
    return words.format(**values) if values else words


def configured(settings, environ=None):
    """What the player gave: the environment first, then the launcher's setting; '' for none."""
    environ = os.environ if environ is None else environ
    return environ.get('GOW3_FFX_DIR') or str((settings or {}).get(KEY) or '')


def find(path):
    """The library file `path` means (itself, or the one in that folder); None when there is none."""
    path = Path(path).expanduser()
    if path.is_file():
        return path
    return next((path / name for name in NAMES if (path / name).is_file()), None)


def dynamic_names(path):
    """The names a 64-bit x86 ELF shared library exports. ValueError: another kind of file."""
    with open(path, 'rb') as f:
        head = f.read(64)
        if len(head) < 64 or head[:6] != b'\x7fELF\x02\x01':
            raise ValueError('not a 64-bit ELF file')
        kind, machine = struct.unpack_from('<HH', head, 16)
        if kind != 3 or machine != 62:
            raise ValueError('not an x86-64 shared library')
        offset, = struct.unpack_from('<Q', head, 40)
        entry, count = struct.unpack_from('<HH', head, 58)
        if entry != 64 or not count:
            raise EOFError('no section table')
        size = os.fstat(f.fileno()).st_size

        def read(at, length):
            if at + length > size:
                raise EOFError('the file ends early')
            f.seek(at)
            return f.read(length)

        table = read(offset, entry * count)
        # name, type, flags, addr, offset, size, link, info, align, entry size
        sections = [struct.unpack_from('<IIQQQQIIQQ', table, i * entry) for i in range(count)]
        names = set()
        for section in sections:
            if section[1] != 11:  # SHT_DYNSYM
                continue
            symbols = read(section[4], section[5])
            strings = read(sections[section[6]][4], sections[section[6]][5])
            for at in range(0, len(symbols) - 23, 24):
                name, _, _, where = struct.unpack_from('<IBBH', symbols, at)
                if where and name < len(strings):
                    names.add(strings[name:strings.index(b'\0', name)].decode('ascii', 'replace'))
        return names


def _reason(path):
    try:
        with open(path, 'rb') as f:
            if f.read(2) == b'MZ':
                return 'windows'
        return '' if set(REQUIRED) <= dynamic_names(path) else 'no_api'
    except EOFError:
        return 'damaged'
    except (struct.error, IndexError):
        return 'damaged'
    except ValueError:
        return 'not_library'
    except OSError:
        return 'not_found'


def status(given):
    """{'ok', 'reason' (key in TEXTS: 'none' when nothing is chosen), 'path'} for what the player gave."""
    if not given:
        return {'ok': False, 'reason': 'none', 'path': ''}
    path = find(given)
    if path is None:
        return {'ok': False, 'reason': 'no_file' if Path(given).expanduser().is_dir() else 'not_found',
                'path': str(given)}
    try:
        info = path.stat()
    except OSError:
        return {'ok': False, 'reason': 'not_found', 'path': str(path)}
    key = (info.st_size, info.st_mtime_ns)
    known = _checked.get(str(path))
    if not known or known[:2] != key:
        known = _checked[str(path)] = key + (_reason(path),)
    return {'ok': not known[2], 'reason': known[2] or 'ready', 'path': str(path.absolute())}


def included():
    """status() of the library this package brings."""
    return status(INCLUDED if INCLUDED and find(INCLUDED) else '')


def usable(settings, environ=None):
    """The library a start uses: the player's own when it is good, else the included one."""
    own = status(configured(settings, environ))
    return own if own['ok'] else included()


def message(state, lang='en'):
    return text(state['reason'], lang, path=state['path'])


def game_env(state):
    """The game reads the library from here ({} when it cannot be used: the game keeps its own FSR 4)."""
    return {'GOW3_FFX_DIR': state['path']} if state['ok'] else {}


def use(core, settings, path):
    """Notes the player's library and switches the upscaler to it. Returns status(); a file that cannot be used
    changes nothing."""
    state = status(path)
    if state['ok']:
        settings[KEY] = state['path']
        settings['res_method'] = 'fsr412'
        settings['fsr4_lib_used'] = state['path']
        core.save_launcher(settings)
    return state


def forget(core, settings):
    """No library of the player's own any more: back to the included one, or to the FSR 4 in the game."""
    settings[KEY] = settings['fsr4_lib_used'] = ''
    if settings.get('res_method') == 'fsr412' and not included()['ok']:
        settings['res_method'] = 'fsr4'
    core.save_launcher(settings)


def first_use(settings):
    """A library given with --fsr4= is used from its first start on; the player's later choice of another
    upscaler stays. Changes the settings; the caller saves them."""
    state = status(settings.get(KEY))
    if state['ok'] and settings.get('fsr4_lib_used') != state['path']:
        settings['fsr4_lib_used'] = state['path']
        settings['res_method'] = 'fsr412'


def view(core, settings):
    """What the page's row shows."""
    given = configured(settings)
    state = status(given)
    brought = not given and included()['ok']
    return {'state': 'ready' if state['ok'] or brought else 'missing' if state['reason'] == 'none' else 'error',
            'own': bool(given), 'text': text('included', core.LANG) if brought else message(state, core.LANG), 'path': state['path'], 'label': text('label', core.LANG),
            'help': text('help', core.LANG), 'browse': text('browse', core.LANG), 'clear': text('clear', core.LANG)}


def grey_options(options, settings, lang='en'):
    """The upscaler choices: the library's own, greyed out with the reason while there is none."""
    ready = usable(settings)['ok']
    out = []
    for entry in options:
        if entry[0] == 'fsr412':
            extra = {} if ready else {'off': True, 'why': text('needed', lang), 'short': text('needed_short', lang)}
            entry = [entry[0], text('method', lang)] + ([extra] if extra else [])
        out.append(entry)
    return out
