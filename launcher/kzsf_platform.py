# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher on Linux and under Proton (OWL 1.4, owl-tools/linux/LINUX-PLAN.md section 9.5).

The native Linux build has no DLSS (gpu vk_dlss.cpp is Windows only), no FSR 4.1.2 (AMD's SDK files are Windows
DLLs) and no XeSS (Intel's libxess.dll). Those choices used to stay on the Graphics page and silently ran FSR 3.1 or
FSR 4 instead; here they are greyed out with the reason. FSR 4 is greyed on cards other than Radeon: it is made for
the RX 9000 series and has not been tried on other cards in the Linux build. Nothing here changes anything on Windows:
every function answers "nothing to do" when sys.platform is 'win32' (the Proton build is a Windows program, so it
keeps the Windows choices), except under_wine(), which only the Proton hint in kzsf_health uses.
"""
import os
import sys
from pathlib import Path

FORK = 'KillZoneRecomp'  # this fork, beside the OWL version it is based on

TEXTS = {
    'es': {
        'dlss': 'DLSS necesita DLL de Windows, así que la versión de Linux no lo tiene. En una NVIDIA, usa la versión '
                'de Windows con Proton (todavía sin probar en Linux).',
        'dlss_short': 'Windows o Proton',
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


def build_version(core):
    """This build's own version ("1.4.1-r5"): the package name in VERSION.txt beside the launcher. OWL_VERSION stays
    the plain number of the OWL it is based on, which versions are compared with; it is the answer from source."""
    try:
        lines = (Path(core.PORT_DIR) / 'VERSION.txt').read_text(encoding='utf-8').splitlines()
    except (AttributeError, OSError, ValueError):
        return core.OWL_VERSION
    label = next((line.partition(':')[2].strip() for line in lines if line.startswith('package:')), '')
    return label if label.startswith(core.OWL_VERSION) else core.OWL_VERSION


def shown_version(core):
    """What logs and reports say, so that they are not taken for reports about Buser's OWL."""
    return f'{build_version(core)} ({FORK})'


DMI_DIR = '/sys/devices/virtual/dmi/id'
# The Steam Deck's own board names. Jupiter is the Deck LCD: read on one on 2026-12-28 (board_vendor and sys_vendor
# "Valve", product_name and board_name "Jupiter"). Galileo is the Deck OLED: from the Linux kernel's own list
# (drm_panel_orientation_quirks.c: sys_vendor "Valve", product_name "Jupiter" and "Galileo"), not seen here.
DECK_BOARDS = ('Jupiter', 'Galileo')


def deck_override(environ=None):
    """KZSF_DECK_PROFILE: '0' = never take this machine for a Steam Deck, '1' = always (a Deck this build does
    not know yet, a test); '' for anything else: the board decides."""
    value = (os.environ if environ is None else environ).get('KZSF_DECK_PROFILE', '')
    return value if value in ('0', '1') else ''


def steam_deck(dmi_dir=None, environ=None):
    """True on a Steam Deck: the native Linux build on a Valve board named Jupiter (Deck LCD) or Galileo (Deck
    OLED), by product_name or board_name. Any other Valve machine is a PC like the rest: being Valve's is not
    enough, or a strong PC of theirs would start at the Deck profile's 720p and 30 FPS. KZSF_DECK_PROFILE=0 and
    =1 decide by hand (deck_override). kzsf.sh asks the same way (is_steam_deck) for the first-start profile;
    tests/test_deck_detect.py runs both on the same made-up boards."""
    if not native_linux():
        return False
    forced = deck_override(environ)
    if forced:
        return forced == '1'
    folder = os.fspath(DMI_DIR if dmi_dir is None else dmi_dir)

    def first_line(name):
        try:
            with open(os.path.join(folder, name), encoding='utf-8', errors='replace') as handle:
                return handle.readline().rstrip('\n')
        except OSError:
            return ''
    return (first_line('board_vendor').startswith('Valve')
            and (first_line('product_name') in DECK_BOARDS or first_line('board_name') in DECK_BOARDS))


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
        if value in ('dlss', 'xess'):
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
