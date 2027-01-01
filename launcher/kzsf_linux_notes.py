# SPDX-License-Identifier: GPL-2.0-or-later
"""The "On Linux" card: what is the same as Windows, what differs and why, what is not tested yet, and how to start
the game from Steam. Shown in Advanced (first section) and as one line in the first setup, only on Linux: the native
build (kzsf_platform.native_linux) or the Windows build under Proton (kzsf_platform.under_wine). Nothing on Windows.

Every line comes from a proven row of owl-tools/linux/PARITY-FINAL.md (2026-12-25 to 27, Bazzite on an RX 9070 XT)
or, for the Steam Deck lines, of STEAMDECK-TEST-1227.md (a Deck LCD, 2026-12-27) and of the 1.4.0 install check in
owl-tools/linux/deck-1229 (the same Deck, 2026-12-29, 1 run);
a row that is not proven goes under "Not tested yet", never under "Same as Windows". README.md "On Linux" says the
same in the same words; the greyed upscaler choices (kzsf_platform.TEXTS) use the same reasons. The Spanish card says
the same, point for point (tests/test_linux_notes.py checks that each group has as many points).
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
            'FSR 4.1 from the player\'s own Linux library (Radeon RX 9070 XT).',
        ],
        'differs': [
            'Different, and why:',
            'DLSS and XeSS need Windows DLLs, so the Linux build lists FSR; the greyed choices say why.',
            'FSR 4.1 is not included: it needs your own library for Linux (amd_fidelityfx_upscaler_vk.so). FSR 4 is built in.',
            'NVIDIA cards: use the Windows build under Proton for now (DLSS needs it). The Linux build on NVIDIA '
            'is experimental.',
            'HDR needs the game started from Steam (gamescope, for example Game Mode).',
            'Steam Deck: the Deck profile is applied on the first start (720p with FSR 1, 30 FPS). FSR 3.1 and frame '
            'generation stay off there. At 720p the menu footer and the loading tip can sit high or be cut off (see '
            'Known issues).',
        ],
        'untested': [
            'Not tested yet:',
            'A DualSense over Bluetooth, and how its adaptive triggers and rumble feel.',
            'A Steam Deck by hand: a Deck LCD ran a level at 30 FPS with the Deck profile (2026-12-27), and the 1.4.0 '
            'package was installed and started on it (1 run), both driven over the network; nobody held it, looked at '
            'its screen or listened.',
            'Also not tried on the Deck: the game on its own screen or from a Steam tile, the launcher\'s folder '
            'button, Add to Steam with 1.4.0, an update or undo-update.sh over an older install, play on battery, '
            'and play past the first minute.',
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
    'es': {
        'title': 'En Linux',
        'intro_native': 'Estás usando la versión de OWL para Linux. Casi todo el juego funciona como en Windows; la '
                        'lista de abajo dice qué cambia y qué no se ha comprobado todavía.',
        'intro_proton': 'Estás usando la versión de OWL para Windows con Proton. Casi todo el juego funciona como en '
                        'Windows; la lista de abajo dice qué cambia y qué no se ha comprobado todavía.',
        'same': [
            'Igual que en Windows (comprobado en una Radeon RX 9070 XT con Bazzite):',
            'Los menús del juego y la pestaña OWL de sus Opciones se abren como en Windows.',
            'Los trucos, la cámara libre, el modo foto y la cámara en tercera persona experimental.',
            'El campo de visión, los límites de FPS y los topes de 60 FPS en menús y videos.',
            'El manejo de la memoria de video para tarjetas gráficas de 8 GB (comprobado limitando una de 16 GB), y la '
            'preparación de shaders al empezar un capítulo.',
            'El sonido (con PipeWire), el escalado FSR 4 y FSR 3.1 hasta 4K, AMD Anti-Lag 2 y Botzone.',
            'La generación de frames (FSR 3.1, 2x): dos fotogramas en pantalla por cada fotograma del juego.',
            'Los packs de texturas con IA: se crean en Linux con el escalador propio de OWL; un pack creado en Windows '
            'también carga.',
            'Un DualSense con cable USB (iconos de PlayStation, barra de luz, gatillos adaptativos, vibración), y otros '
            'mandos con Steam Input (comprobado con un 8BitDo Ultimate 2).',
            'FSR 4.1 con la biblioteca de Linux del propio jugador (Radeon RX 9070 XT).',
        ],
        'differs': [
            'Distinto, y por qué:',
            'DLSS y XeSS necesitan DLL de Windows, así que la versión para Linux ofrece FSR; las opciones en gris dicen '
            'por qué.',
            'FSR 4.1 no viene incluido: necesita tu propia biblioteca para Linux (amd_fidelityfx_upscaler_vk.so). FSR 4 '
            'sí está incluido.',
            'Tarjetas gráficas NVIDIA: por ahora usa la versión para Windows en Proton (DLSS la necesita). La versión '
            'para Linux en NVIDIA es experimental.',
            'HDR necesita que el juego se inicie desde Steam (gamescope, por ejemplo el Modo de juego).',
            'Steam Deck: el perfil de la Deck se aplica en el primer inicio (720p con FSR 1, 30 FPS). FSR 3.1 y la '
            'generación de frames quedan desactivados ahí. A 720p, el pie del menú y el consejo de la pantalla de '
            'carga pueden quedar demasiado arriba o cortados (mira Problemas conocidos).',
        ],
        'untested': [
            'Sin probar todavía:',
            'Un DualSense por Bluetooth, y cómo se sienten sus gatillos adaptativos y su vibración.',
            'Una Steam Deck en la mano: una Deck LCD jugó un nivel a 30 FPS con el perfil de la Deck (2026-12-27), y '
            'el paquete 1.4.0 se instaló e inició en ella (1 ejecución), las dos veces manejada por la red; nadie la '
            'tuvo en la mano, miró su pantalla ni la escuchó.',
            'Tampoco se probó en la Deck: el juego en su propia pantalla o desde un acceso directo de Steam, el botón '
            'de carpeta del launcher, Agregar a Steam con la 1.4.0, una actualización o undo-update.sh sobre una '
            'instalación anterior, jugar con batería y jugar más allá del primer minuto.',
            'Tarjetas gráficas NVIDIA (la versión para Linux, y la versión para Windows en Proton).',
            'Sesiones largas.',
        ],
        'steam': [
            'Inícialo desde Steam o el Modo de juego:',
            '1. Cierra Steam por completo (menú Steam > Salir).',
            '2. Aquí, Avanzado > Agregar a Steam: OWL se agrega como juego que no es de Steam, con su imagen.',
            '3. Abre Steam (o cambia al Modo de juego) e inicia «Killzone Shadow Fall» desde tu biblioteca.',
            'Con la versión para Windows en Proton en una tarjeta gráfica NVIDIA, pon en las opciones de lanzamiento '
            'PROTON_ENABLE_NVAPI=1 %command% (Revisar mi equipo te lo recuerda cuando DLSS no arrancó).',
        ],
        'wizard': 'En Linux: casi todo el juego funciona como en Windows. Avanzado > En Linux dice qué cambia, qué no '
                  'se ha probado todavía y cómo iniciar el juego desde Steam.',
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
