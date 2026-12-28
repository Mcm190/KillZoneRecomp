# SPDX-License-Identifier: GPL-2.0-or-later
"""The "On Linux" card: what is the same as Windows, what differs and why, what is not tested yet, and how to start
the game from Steam. Shown in Advanced (first section) and as one line in the first setup, only on Linux: the native
build (kzsf_platform.native_linux) or the Windows build under Proton (kzsf_platform.under_wine). Nothing on Windows.

Every line comes from a proven row of owl-tools/linux/PARITY-FINAL.md (2026-12-25 to 27, Bazzite on an RX 9070 XT)
or, for the Steam Deck lines, of STEAMDECK-TEST-1227.md (a Deck LCD, 2026-12-27);
a row that is not proven goes under "Not tested yet", never under "Same as Windows". README.md "On Linux" says the
same in the same words; the greyed upscaler choices (kzsf_platform.TEXTS) use the same reasons. English only for now
(the Spanish launcher shows the English card).
"""
import kzsf_platform

TEXTS = {
    'en': {
        'title': 'On Linux',
        'intro_native': 'You are running the Linux build of OWL. Most of the game works as on Windows; the list '
                        'below says what is different and what has not been checked yet.',
        'intro_proton': 'You are running the Windows build of OWL under Proton. Most of the game works as on Windows; '
                        'the list below says what is different and what has not been checked yet.',
        'same': [
            'Same as Windows (checked on a Radeon RX 9070 XT with Bazzite):',
            'The game\'s menus and the OWL tab in its Options open as on Windows.',
            'Cheats, the free camera, photo mode and the experimental third-person camera.',
            'Field of view, the frame limits, and the 60 FPS caps for menus and movies.',
            'Video memory handling for 8 GB cards (checked by limiting a 16 GB card), and the shader warm-up when a '
            'chapter starts.',
            'Sound (through PipeWire), FSR 4 and FSR 3.1 upscaling up to 4K, AMD Anti-Lag 2, Botzone.',
            'Frame generation (FSR 3.1, 2x): two frames shown for each game frame.',
            'AI texture packs: built on Linux with OWL\'s own upscaler; a pack built on Windows loads too.',
            'A DualSense on a USB cable (PlayStation icons, light bar, adaptive triggers, rumble), and other pads '
            'through Steam Input (checked with an 8BitDo Ultimate 2).',
            'FSR 4.1.2, with the Windows build of OWL under Proton.',
        ],
        'differs': [
            'Different, and why:',
            'DLSS and XeSS need Windows DLLs, so the Linux build lists FSR; the greyed choices say why.',
            'FSR 4.1.2 uses AMD\'s Windows DLLs: it runs with the Windows build under Proton, not in the Linux build.',
            'NVIDIA cards: use the Windows build under Proton for now (DLSS needs it). The Linux build on NVIDIA '
            'is experimental.',
            'HDR needs the game started from Steam (gamescope, for example Game Mode).',
            'Steam Deck: the Deck profile is applied on the first start (720p with FSR 1, 30 FPS). FSR 3.1 and frame '
            'generation stay off there.',
        ],
        'untested': [
            'Not tested yet:',
            'A DualSense over Bluetooth, and how its adaptive triggers and rumble feel.',
            'A Steam Deck by hand: a Deck LCD ran a level at 30 FPS with the Deck profile (2026-12-27, driven over '
            'the network); nobody held it.',
            'NVIDIA cards (the Linux build, and the Windows build under Proton).',
            'Long sessions.',
        ],
        'steam': [
            'Start it from Steam or Game Mode:',
            '1. Close Steam completely (Steam menu > Exit).',
            '2. Here, Advanced > Add to Steam: OWL is added as a non-Steam game with its picture.',
            '3. Open Steam (or switch to Game Mode) and start "Killzone Shadow Fall" from your library.',
            'With the Windows build under Proton on an NVIDIA card, set the launch options to '
            'PROTON_ENABLE_NVAPI=1 %command% (Check my setup reminds you when DLSS did not start).',
        ],
        'wizard': 'On Linux: most of the game works as on Windows. Advanced > On Linux lists what differs, what is '
                  'not tested yet, and how to start the game from Steam.',
    },
}

GROUPS = ('same', 'differs', 'untested', 'steam')


def tr(key, lang='en'):
    return TEXTS.get(lang, TEXTS['en']).get(key) or TEXTS['en'][key]


def applies():
    """True on Linux: the native build, or the Windows launcher inside Wine/Proton."""
    return kzsf_platform.native_linux() or kzsf_platform.under_wine()


def group_text(group, lang='en'):
    """One group as text: its heading, then one line per point (bullets, or the numbered steps as written)."""
    head, *lines = tr(group, lang)
    return '\n'.join([head] + [line if line[:2] in ('1.', '2.', '3.') else '• ' + line for line in lines])


def section(lang='en', proton=None):
    """The Advanced section, or None when it does not apply. proton: None = ask kzsf_platform."""
    if proton is None:
        if not applies():
            return None
        proton = kzsf_platform.under_wine()
    return {'title': tr('title', lang), 'help': tr('intro_proton' if proton else 'intro_native', lang),
            'items': [{'type': 'help', 'help': group_text(g, lang)} for g in GROUPS]}


def wizard_note(lang='en'):
    return tr('wizard', lang) if applies() else ''
