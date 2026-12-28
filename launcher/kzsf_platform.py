# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher on Linux and under Proton (OWL 1.4, owl-tools/linux/LINUX-PLAN.md section 9.5).

The native Linux build has no DLSS (gpu vk_dlss.cpp is Windows only), no FSR 4.1.2 (AMD's SDK files are Windows
DLLs) and no XeSS (Intel's libxess.dll). Those choices used to stay on the Graphics page and silently ran FSR 3.1 or
FSR 4 instead; here they are greyed out with the reason. FSR 4 is greyed on cards other than Radeon: it is made for
the RX 9000 series and has not been tried on other cards in the Linux build. Nothing here changes anything on Windows:
every function answers "nothing to do" when sys.platform is 'win32' (the Proton build is a Windows program, so it
keeps the Windows choices), except under_wine(), which only the Proton hint in kzsf_health uses.
"""
import sys

TEXTS = {
    'es': {
        'dlss': 'DLSS necesita DLL de Windows, así que la versión de Linux no lo tiene. En una NVIDIA, usá la versión '
                'de Windows con Proton (todavía sin probar en Linux).',
        'dlss_short': 'Windows o Proton',
        'fsr412': 'FSR 4.1.2 usa las DLL de Windows de AMD: anda con la versión de Windows con Proton, no en la '
                  'versión de Linux.',
        'fsr412_short': 'solo Proton',
        'xess': 'XeSS necesita DLL de Windows, así que la versión de Linux no lo tiene (con Proton, todavía sin '
                'probar en Linux).',
        'xess_short': 'solo Proton',
        'fsr4': 'Hecho para Radeon RX 9000; no se probó con esta tarjeta en la versión de Linux.',
        'fsr4_short': 'Radeon RX 9000',
    },
    'en': {
        'dlss': 'DLSS needs Windows DLLs, so the Linux build does not have it. On an NVIDIA card, use the Windows '
                'build under Proton (not tested on Linux yet).',
        'dlss_short': 'Windows or Proton',
        'fsr412': "FSR 4.1.2 uses AMD's Windows DLLs: it runs with the Windows build under Proton, not in the "
                  'Linux build.',
        'fsr412_short': 'Proton only',
        'xess': 'XeSS needs Windows DLLs, so the Linux build does not have it (under Proton: not tested on '
                'Linux yet).',
        'xess_short': 'Proton only',
        'fsr4': 'Made for Radeon RX 9000; not tried with this card in the Linux build.',
        'fsr4_short': 'Radeon RX 9000',
    },
}


def text(key, lang='en'):
    return TEXTS.get(lang, TEXTS['en']).get(key) or TEXTS['en'][key]


def native_linux():
    """True when this launcher starts the native Linux (or Steam Deck) build."""
    return sys.platform != 'win32'


def steam_deck(vendor_file='/sys/devices/virtual/dmi/id/board_vendor'):
    """True on a Steam Deck (LCD or OLED): the native Linux build on a Valve board, the test kzsf.sh uses for
    the Deck profile."""
    if not native_linux():
        return False
    try:
        with open(vendor_file, encoding='utf-8', errors='replace') as handle:
            return handle.read().strip().startswith('Valve')
    except OSError:
        return False


def under_wine():
    """True for the Windows launcher running inside Wine or Proton; False on real Windows and on Linux.
    Wine's ntdll exports wine_get_version, Windows' does not."""
    if sys.platform != 'win32':
        return False
    try:
        import ctypes
        return hasattr(ctypes.WinDLL('ntdll'), 'wine_get_version')
    except (OSError, AttributeError, ImportError):
        return False


def is_nvidia(name):
    upper = str(name or '').upper()
    return 'NVIDIA' in upper or 'GEFORCE' in upper or 'QUADRO' in upper


def is_nvk(name):
    """Mesa's open NVIDIA driver names its cards "NVIDIA GeForce RTX 4090 (NVK AD102)"."""
    return '(NVK' in str(name or '').upper()


def is_radeon(name):
    upper = str(name or '').upper()
    return 'RADEON' in upper or 'RADV' in upper or upper.startswith('AMD ')


def unavailable(key, value, card_name=''):
    """The reason key (into TEXTS) when the native Linux build cannot run this choice of the setting `key`, else ''."""
    if not native_linux():
        return ''
    if key == 'res_method':
        if value in ('dlss', 'fsr412', 'xess'):
            return value
        if value == 'fsr4' and card_name and not is_radeon(card_name):
            return 'fsr4'
    if key == 'frame_gen' and value == 'dlss':
        return 'dlss'
    return ''


def grey_options(options, key, card_name='', lang='en'):
    """The page's [value, label(, state)] entries with the choices the native Linux build cannot run greyed out
    (state 'off', 'why' the tooltip, 'short' after the label). Unchanged on Windows."""
    if not native_linux():
        return options
    out = []
    for entry in options:
        value, label = entry[0], entry[1]
        extra = dict(entry[2]) if len(entry) > 2 and entry[2] else {}
        reason = unavailable(key, value, card_name)
        if reason:
            extra.update(off=True, why=text(reason, lang), short=text(reason + '_short', lang))
        out.append([value, label, extra] if extra or len(entry) > 2 else [value, label])
    return out
