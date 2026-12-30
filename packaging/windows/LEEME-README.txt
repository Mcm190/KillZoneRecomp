KILLZONE SHADOW FALL OWL 1.4.1 - by Buser
=======================================
  OWL is Buser's fork of Lesca's native Windows port (v0.8.1): bullet holes, lighting flicker
  fix, true 4K (DLAA), HDR output, SMAA, NVIDIA Reflex, AI texture packs built from your own
  game files, graphics presets with auto-detect, and speed fixes. See CHANGELOG-OWL.md.

[ENGLISH]

New in 1.4
  The release notes on the 1.4.0 and 1.4.1 release pages have every change, with where and how
  often each number was measured: https://github.com/buser2/killzone-shadowfall-owl/releases
  - 1.4.1: at 4K with Full resolution (DLAA), a band of lights was missing in some rooms (a hard
    line across the middle of the picture). Fixed. Nothing changes at 1080p and below. FSR 4 now
    comes in the zip, so it also works when the game starts from Steam; if it cannot start, the
    game says so on screen.
  - Linux and Steam Deck: OWL now also runs natively on Linux, with a Steam Deck profile
    (experimental). It is a separate package: see "Linux and Steam Deck" below.
  - Fewer pauses when a level starts and on the first camera turn: OWL ships 12,099 shader
    variants and 19,057 pipelines (1.3: 9,433 and 12,156), with 14 lists sent by 4 players
    (Admiralbison, MonoPhantom, akashraj1988, alinaji97); lists sent after 13:15 (US Eastern
    time) on 29 December 2026 go into 1.5. The first start after updating from 1.3 prepares
    shaders for about 40 s, once (one PC with a fast SSD, measured with an earlier 1.4 list).
  - The game makes room when your PC is busy: with 4 busy test programs on its cores it ran
    59.0-60.0 FPS instead of 23.7-30.5 (one PC, chapter 2, 1 run each).
  - Frame generation shows 2 frames for each game frame (measured on the Linux PC), and HDR can
    now stay on with it (not yet looked at on an HDR screen). New: "Base frame rate" and more
    frame limits.
  - Best texture pack at 4K: the game's peak memory is 19.8-20.8 GB instead of 28.4-29.3 GB
    (one PC: RTX 4090, 32 GB RAM). The launcher warns when Best is chosen with under 24 GB of
    RAM.
  - Launcher: five pages (Play, Graphics, Controls, Help & setup, Advanced), a first setup with
    a 60-second test, and Advanced > Previous version to go back after an update. A downloaded
    update must match the SHA-256 its release lists.
  - Controller: the DualSense adaptive triggers now change per weapon (how it feels is not
    tested on a real pad); "Set up a controller" for other pads; Add to Steam with Steam Input
    layouts.
  - Picture: brightness, contrast, saturation, gamma, sharpening, a colour-blind filter, HUD
    screen area, and Shadow quality (experimental).
  - Fixes for issues #24 (no Windows symbolic links needed), #28 (European copy) and #5 / #19
    (copies that stop at the start); #28, #5 and #19 are not tested on such copies. Intel
    graphics (#14, #29): test builds only, nothing confirmed fixed.

What it is
  An unofficial port that runs Killzone Shadow Fall (PS4) on Windows. The game's code runs
  directly on your CPU; graphics are translated to Vulkan in real time. This zip is the Windows
  build; Linux has its own package (see below).
  It does NOT include any game files: you need your own dumped copy of the game,
  version 01.81. If your base dump is 01.00, also the 01.81 update.

Game versions
  Developed and tested on CUSA00190 (USA, English and French). The launcher also accepts,
  untested (they may work, no guarantees): CUSA00191 (Latin America), CUSA00002 (Europe) and
  CUSA00085 (Japan; Japanese texts may look wrong or be missing). Version 01.81 is required in
  every region: without it the game will most likely not work. All of them share the same saves.

Linux and Steam Deck
  This zip is for Windows only. OWL 1.4.1 also has a native Linux build (no Wine, no Proton) in
  its own package on the same release page: KillzoneShadowFall-OWL-1.4.1-linux-x86_64.tar.gz.
  Unpack it and run install.sh. It carries the Steam Deck profile (720p with FSR 1, 30 FPS),
  which a Deck gets by itself; both are experimental. Tested on one Linux PC (Bazzite, Radeon
  RX 9070 XT) and one Steam Deck LCD driven over the network. Not tested: NVIDIA and Intel
  cards on Linux, other systems than Bazzite, a Deck OLED, a Deck held in the hands, battery
  life. The release notes have the full list.
  The Windows build also runs under Proton: add "Killzone Shadow Fall OWL.exe" to Steam as a
  non-Steam game and force a Proton version in its Properties > Compatibility. It ran on the
  Linux PC; NVIDIA cards need it for DLSS, which is not tested under Proton.

Requirements
  - Windows 10 (1903 or later) or 11, 64-bit. Windows 10 is not tested.
  - A Vulkan 1.3 graphics card with 6 GB of video memory; 8 GB recommended (not yet confirmed
    on a real 8 GB card).
  - 16 GB of RAM (a PC with 16 GB is not tested; 32 GB is).
  - Disk: about 55 GB for your game dump, about 0.4 GB for OWL, and about 19 GB for the shader
    cache once the full list is built (measured on one PC; Advanced > Storage can put it on
    another drive).

Tested setup
  Windows: one PC, GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB RAM, Windows 11. Linux: one PC
  (Bazzite, Radeon RX 9070 XT) and one Steam Deck LCD. Not tested yet: AMD or Intel graphics
  cards under Windows, Intel processors with P- and E-cores, processors with 6 cores or fewer.

Graphics preset (Play > Quick settings, or Graphics)
  Auto picks Low / Medium / High / Ultra and the upscaler for your graphics card (DLSS on
  GeForce RTX, FSR 4 on Radeon RX 9000, FSR 3.1 elsewhere). Change any option afterwards and
  the preset becomes Custom. The in-game menu (Insert) has the same presets.

Resolution above 1080p (Graphics > Render resolution and Upscaling)
  - AMD FSR 3.1 (any GPU), FSR 4 (Radeon RX 9000), NVIDIA DLSS (GeForce RTX) or Intel XeSS
    (most recent GPUs; made for Intel Arc): HUD, menus and videos are drawn sharp at the output
    resolution. XeSS is upscaling only (Intel's XeSS frame generation is for DirectX 12 only).
  - AMD FSR 4.1.2 through AMD's own SDK: experimental and off by default; not yet run on an AMD
    card under Windows.
  - Quality "Full resolution (DLAA)" renders the 3D scene at the full output resolution (true
    4K at 4K); the other qualities render smaller and upscale.

AI texture pack (Graphics)
  The launcher builds a pack of AI-upscaled textures from your own game files: Quick, Balanced
  or Best. On an RTX 4090 that took 5 minutes, 3.5 hours or 4 hours; it can stop and resume.
  No textures are downloaded (the launcher fetches its upscaling tools, Real-ESRGAN and
  texconv, the first time). Best is for 24 GB graphics cards, and the launcher warns when it
  is chosen with under 24 GB of RAM.

Frame generation (Graphics, experimental)
  - AMD FSR 3.1 (any GPU) or NVIDIA DLSS (GeForce RTX 40/50): a frame is generated between
    each pair of the game's frames, 2 frames shown for each game frame, with a little more
    latency. HUD and text stay sharp. 3x and 4x are offered on RTX 50 cards and are not tested.
  - "Base frame rate" sets the rate the game itself runs at. The launcher tells you when your
    settings make the game run under 40 FPS with frame generation, or when you turn it on for
    a 60 Hz screen (2x there means a 30 FPS game).
  - HDR output can stay on with frame generation (not yet looked at on an HDR screen).

How to play
  1. Unzip this folder anywhere (outside "Program Files").
  2. Open "Killzone Shadow Fall OWL.exe".
  3. The first setup asks for your dump's folder (the one holding eboot.bin), checks it and
     offers a 60-second test (you can skip it).
  4. PLAY.

Performance (new in 0.2.5)
  Advanced > Performance has two options, on by default: "Parallel drawing" and "Don't wait
  for GPU copies". Together about +40-50% FPS in heavy scenes in the 0.2.5 tests.
  If the game closes or something looks wrong, turn them off (one at a time) and play as before;
  please tell us in an issue whether that fixed it.

Controls
  - OWL DRONE ON KEYBOARD AND MOUSE: hold Delete and move the mouse (your finger on the
    touchpad: swipe to pick the OWL's command).
  - Keyboard and mouse (shooter style, change any key on the launcher's Controls page):
      WASD move, mouse camera, left click fire, right click aim, Space jump (X),
      C crouch (Circle), R reload/use (Square), Q weapon (Triangle), 1 L1, 3 R1,
      Left Shift sprint (L3), F melee (R3), arrow keys d-pad, Enter Options,
      Tab / Backspace touchpad click left / right. Left Alt frees the cursor.
  - Direct mouse aim (1:1): the mouse turns the camera itself, no emulated stick. Sensitivity
    about 1 is recommended; "Fast turns" (x6) raises the game's turn speed limit while the mouse
    moves. By the game's design walking turns slower than sprinting.
  - Controller: Xbox, DualShock 4, DualSense and other SDL-compatible pads (remappable buttons,
    stick dead zone, vibration, controller speaker volume). Other pads: Controls > "Set up a
    controller".
  - Pads without a touchpad (Xbox and others): hold L3 and press the D-pad for the four OWL
    commands (tested with a virtual pad only).
  - DualSense: its triggers, light bar and touchpad swipes need Steam Input OFF for this game.
  - Insert (R3 + L2 on a controller): the in-game menu. Most launcher options change there
    while you play (mouse, FOV, controller, display, VSync, sharpening, FSR / DLSS, frame
    generation, texture sharpness, frame rate limit, performance overlay); the few that need a
    restart have an "Apply and restart" button. "Exit game" closes the game.
  - Hold Share / View / Select about a second: quick menu (Resume / Settings / Exit game).
  - FOV: 80% to 150% in the launcher or live in the in-game menu.
  - F12: screenshot.

Where your things are (user\ folder)
  user\ps4\savedata    saved games
  user\ps4\screenshots screenshots
  user\logs            one log per game start (attach it when reporting a bug)
  user\settings.ini    options
  "Clear cache" in the launcher deletes shaders and the prepared image; saves are kept.

If the launcher window stays black
  Double-click "OWL launcher in browser.bat" (next to the launcher): the same launcher opens
  in your web browser. Closing its tab closes the launcher. OWL also does this by itself when the
  window cannot open. Advanced > Launcher has a switch to always open it in the browser.
  If the game screen stays black (Intel Arc, ReShade, RivaTuner): Graphics > "Turn off overlays".

Known issues
  - Shader pauses can still happen the first time you meet something new, mostly in Botzone
    and multiplayer, and the start of a level still has a short freeze.
  - Frame generation adds a little latency.
  - FSR 4 freezes for a few seconds the first time you enter a level.
  - First play: some effects can show up a few frames late while their shader compiles.
  - Frame limits above 60: turn VSync off on a 60 Hz monitor, otherwise the game stays at 60.
  - Mouse: walking without sprinting turns at the game's own (slower) speed.
  - Intel graphics: a black picture (issue #14) or white dots (issue #29) may remain.
  - Multiplayer is a beta, tested between copies on one PC; do not open the Co-op (Intercept) tab.
  - At 720p on a 16:10 screen, which includes the Steam Deck (1280x800), the menu footer and the
    loading tip can sit high or be cut off (the Select button shifted left). Not seen on
    16:9 screens. A Deck-only fix was tried: it costs about 8 FPS at the 30 FPS preset, so it
    was not shipped; a better fix is planned for 1.5.

What's next
  Tests on real hardware (4, 6 and 8 GB cards, AMD and Intel, Windows 10, RTX 50 frame
  generation; NVIDIA and Intel cards on Linux; a Steam Deck by hand and a Deck OLED); more
  shader and stutter work; visual bugs (the over-bright room, close-up faces, the lighting
  pulses when enemies fire); sun shadow quality and the controller extras.

Support
  The port is and will stay free. If you want to support it (optional): the "Support with
  PayPal" button in the launcher or https://paypal.me/buser2

Reporting bugs
  https://github.com/buser2/killzone-shadowfall-owl/issues
  Say what happened and in which chapter or place, and attach the zip that "Create support
  file" (Help & setup) makes right after the problem (logs, options and your PC's parts,
  without your Windows user name or PC name).

Credits
  OWL fork and launcher: Buser. Original Killzone Shadow Fall port: Lesca.
  Based on gow3_pc / SpartanPort (Felipe Prado) and the bloodborne_pc lineage (deadinside28,
  Supermedo), with fixes from uncharted_pc (Supermedo) and iss_pc (HayatoG), and the shadPS4
  graphics core (GPL-2.0 license). AMD FSR 3.1, NVIDIA DLSS and Intel XeSS (licenses in
  licenses\; Intel's libxess.dll is shipped unmodified under Intel's license).
  Killzone is a trademark of Sony Interactive Entertainment; this project is not affiliated
  with or endorsed by Sony or Guerrilla Games.


[ESPAÑOL]

Novedades de la 1.4
  Las notas de la versión, en las páginas de las versiones 1.4.0 y 1.4.1, tienen todos los
  cambios, con dónde y cuántas veces se midió cada número:
  https://github.com/buser2/killzone-shadowfall-owl/releases
  - 1.4.1: en 4K con Resolución completa (DLAA), en algunas salas faltaba una franja de luces (una
    línea marcada que cruzaba la imagen por la mitad). Arreglado. A 1080p o menos no cambia nada.
    FSR 4 ahora viene en el zip, así que también funciona cuando el juego arranca desde Steam; si
    no puede arrancar, el juego lo dice en pantalla.
  - Linux y Steam Deck: OWL ahora también funciona de forma nativa en Linux, con un perfil para
    la Steam Deck (experimental). Es un paquete aparte: mira "Linux y Steam Deck" más abajo.
  - Menos pausas al empezar un nivel y en el primer giro de cámara: OWL incluye 12,099 variantes
    de shaders y 19,057 pipelines (1.3: 9,433 y 12,156), con 14 listas enviadas por 4 jugadores
    (Admiralbison, MonoPhantom, akashraj1988, alinaji97); las listas enviadas después de las
    13:15 (hora del este de EE. UU.) del 29 de diciembre de 2026 entran en la 1.5. El primer
    inicio después de actualizar desde la 1.3 prepara los shaders durante unos 40 s, una sola
    vez (un PC con un SSD rápido, medido con una lista anterior de la 1.4).
  - El juego deja sitio cuando tu PC está ocupado: con 4 programas de prueba ocupando sus
    núcleos fue a 59.0-60.0 FPS en lugar de 23.7-30.5 (un PC, capítulo 2, 1 ejecución de cada).
  - La generación de frames muestra 2 frames por cada frame del juego (medido en el PC con
    Linux), y el HDR ahora puede seguir activado con ella (todavía sin ver en una pantalla HDR).
    Nuevo: "Frames base del juego" y más límites de FPS.
  - Pack de texturas Máximo a 4K: la memoria máxima del juego es de 19.8-20.8 GB en lugar de
    28.4-29.3 GB (un PC: RTX 4090, 32 GB de RAM). El launcher avisa cuando se elige Máximo con
    menos de 24 GB de RAM.
  - Launcher: cinco páginas (Jugar, Gráficos, Controles, Ayuda y revisión, Avanzado), una
    primera configuración con una prueba de 60 segundos, y Avanzado > Versión anterior para
    volver atrás después de una actualización. Una actualización descargada tiene que coincidir
    con el SHA-256 que indica su versión.
  - Mando: los gatillos adaptativos del DualSense ahora cambian según el arma (cómo se sienten no
    se probó en un mando de verdad); "Configurar mando" para otros mandos; Agregar a Steam con
    configuraciones de Steam Input.
  - Imagen: brillo, contraste, saturación, gamma, nitidez, un filtro para daltonismo, área del
    HUD y Calidad de sombras (experimental).
  - Arreglos para los issues #24 (ya no hacen falta enlaces simbólicos de Windows), #28 (copia
    europea) y #5 / #19 (copias que se detienen al empezar); #28, #5 y #19 no se probaron con
    esas copias. Gráficas Intel (#14, #29): solo versiones de prueba, nada confirmado.

Qué es
  Un port no oficial que ejecuta Killzone Shadow Fall (PS4) en Windows. El código del juego
  corre directamente en tu CPU; la parte gráfica se traduce a Vulkan en tiempo real. Este zip
  es la versión para Windows; Linux tiene su propio paquete (mira más abajo).
  NO incluye ningún archivo del juego: necesitas tu propia copia dumpeada del juego,
  versión 01.81. Si tu dump base es 01.00, también la actualización 01.81.

Versiones del juego
  Desarrollado y probado en CUSA00190 (EE. UU., inglés y francés). El launcher también acepta,
  sin probar (pueden funcionar, sin garantías): CUSA00191 (Latinoamérica), CUSA00002 (Europa) y
  CUSA00085 (Japón; los textos en japonés pueden verse mal o faltar). Es obligatorio que sea la
  versión 01.81 en cualquier región: sin ella, lo más probable es que no funcione. Todas
  comparten las mismas partidas.

Linux y Steam Deck
  Este zip es solo para Windows. OWL 1.4.1 también tiene una versión nativa para Linux (sin
  Wine ni Proton) en su propio paquete, en la misma página de la versión:
  KillzoneShadowFall-OWL-1.4.1-linux-x86_64.tar.gz. Descomprímelo y ejecuta install.sh. Lleva el
  perfil de la Steam Deck (720p con FSR 1, 30 FPS), que una Deck recibe sola; los dos son
  experimentales. Probado en un PC con Linux (Bazzite, Radeon RX 9070 XT) y en una Steam Deck
  LCD manejada por la red. Sin probar: tarjetas NVIDIA e Intel en Linux, otros sistemas que no
  sean Bazzite, una Deck OLED, una Deck en las manos, la duración de la batería. Las notas de
  la versión tienen la lista completa.
  La versión para Windows también funciona con Proton: agrega "Killzone Shadow Fall OWL.exe" a
  Steam como juego que no es de Steam y fuerza una versión de Proton en Propiedades >
  Compatibilidad. Funcionó en el PC con Linux; las tarjetas NVIDIA la necesitan para DLSS, que
  no se probó con Proton.

Requisitos
  - Windows 10 (1903 o superior) u 11, 64 bits. Windows 10 no se probó.
  - Una tarjeta gráfica con Vulkan 1.3 y 6 GB de memoria de video; se recomiendan 8 GB (todavía
    sin confirmar en una tarjeta de 8 GB de verdad).
  - 16 GB de RAM (un PC con 16 GB no se probó; uno con 32 GB, sí).
  - Disco: unos 55 GB para tu dump del juego, unos 0.4 GB para OWL y unos 19 GB para la caché de
    shaders cuando la lista completa está creada (medido en un PC; Avanzado > Almacenamiento
    puede ponerla en otra unidad).

Equipo probado
  Windows: un PC, GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB de RAM, Windows 11. Linux: un PC
  (Bazzite, Radeon RX 9070 XT) y una Steam Deck LCD. Todavía sin probar: tarjetas gráficas AMD
  o Intel en Windows, procesadores Intel con núcleos P y E, procesadores de 6 núcleos o menos.

Ajuste de gráficos (Jugar > Ajustes rápidos, o Gráficos)
  Auto elige Bajo / Medio / Alto / Ultra y el escalador para tu tarjeta gráfica (DLSS en las
  GeForce RTX, FSR 4 en las Radeon RX 9000, FSR 3.1 en las demás). Si cambias una opción
  después, pasa a Personalizado. El menú del juego (Insert) tiene los mismos ajustes.

Resolución mayor a 1080p (Gráficos > Resolución de render y Escalado)
  - AMD FSR 3.1 (cualquier GPU), FSR 4 (Radeon RX 9000), NVIDIA DLSS (GeForce RTX) o Intel XeSS
    (la mayoría de las GPU recientes; hecho para Intel Arc): el HUD, los menús y los videos se
    dibujan nítidos a la resolución de salida. XeSS es solo escalado (la generación de frames de
    XeSS de Intel es solo para DirectX 12).
  - AMD FSR 4.1.2 con el SDK propio de AMD: experimental y desactivado por defecto; todavía no
    se ejecutó en una tarjeta AMD en Windows.
  - La calidad "Resolución completa (DLAA)" renderiza la escena 3D a la resolución de salida
    completa (4K real en 4K); las demás renderizan más chico y reescalan.

Pack de texturas IA (Gráficos)
  El launcher arma un pack de texturas reescaladas con IA a partir de tus propios archivos del
  juego: Rápido, Equilibrado o Máximo. En una RTX 4090 tardó 5 minutos, 3.5 horas o 4 horas; se
  puede parar y seguir. No se descarga ninguna textura (el launcher descarga sus herramientas
  de escalado, Real-ESRGAN y texconv, la primera vez). Máximo es para tarjetas de 24 GB, y el
  launcher avisa cuando se elige con menos de 24 GB de RAM.

Generación de frames (Gráficos, experimental)
  - AMD FSR 3.1 (cualquier GPU) o NVIDIA DLSS (GeForce RTX 40/50): se genera un frame entre cada
    par de frames del juego, 2 frames en pantalla por cada frame del juego, con un poco más de
    latencia. El HUD y los textos quedan nítidos. 3x y 4x se ofrecen en las RTX 50 y no se
    probaron.
  - "Frames base del juego" fija a cuántos FPS corre el propio juego. El launcher te avisa
    cuando tus ajustes hacen que el juego vaya a menos de 40 FPS con generación de frames, o
    cuando la activas para una pantalla de 60 Hz (ahí 2x significa un juego a 30 FPS).
  - La salida HDR puede seguir activada con la generación de frames (todavía sin ver en una
    pantalla HDR).

Cómo jugar
  1. Descomprime esta carpeta donde quieras (fuera de "Archivos de programa").
  2. Abre "Killzone Shadow Fall OWL.exe".
  3. La primera configuración te pide la carpeta de tu dump (la que tiene eboot.bin), la
     revisa y te ofrece una prueba de 60 segundos (puedes saltarla).
  4. JUGAR.

Rendimiento (nuevo en 0.2.5)
  Avanzado > Rendimiento tiene dos opciones, activadas por defecto: "Dibujo en paralelo" y
  "No esperar copias de la GPU". Juntas, cerca de +40-50% de FPS en escenas pesadas en las
  pruebas de la 0.2.5. Si el juego se cierra o algo se ve mal, desactívalas (de a una) y juegas
  como antes; cuéntanos en un issue si eso lo solucionó.

Controles
  - DRON OWL CON TECLADO Y MOUSE: mantén Suprimir y mueve el mouse (tu dedo sobre el
    touchpad: desliza para elegir la orden del OWL).
  - Teclado y mouse (estilo shooter, cualquier tecla se cambia en la página Controles):
      WASD moverse, mouse cámara, click izquierdo disparar, click derecho apuntar,
      Espacio saltar (X), C agacharse (Círculo), R recargar/usar (Cuadrado), Q arma
      (Triángulo), 1 L1, 3 R1, Shift izquierdo correr (L3), F cuerpo a cuerpo (R3),
      flechas cruceta, Enter Options, Tab / Retroceso click del touchpad izquierdo / derecho.
      Alt izquierdo libera el cursor.
  - Mouse directo (1:1): el mouse gira la cámara directamente, sin stick emulado. Se recomienda
    sensibilidad cerca de 1; "Giros rápidos" (x6) sube el límite de giro del juego mientras
    mueves el mouse. Por diseño del juego, caminando gira más lento que corriendo.
  - Mando: Xbox, DualShock 4, DualSense y otros compatibles con SDL (botones remapeables, zona
    muerta de sticks, vibración, volumen del altavoz del mando). Otros mandos: Controles >
    "Configurar mando".
  - Mandos sin panel táctil (Xbox y otros): mantén L3 y pulsa la cruceta para las cuatro
    órdenes del OWL (probado solo con un mando virtual).
  - DualSense: sus gatillos, la barra de luz y los deslizamientos en el panel táctil necesitan
    Steam Input DESACTIVADO para este juego.
  - Insert (R3 + L2 en el mando): el menú dentro del juego. Casi todas las opciones del launcher
    se cambian ahí mientras juegas (mouse, FOV, mando, pantalla, VSync, nitidez, FSR / DLSS,
    generación de frames, nitidez de texturas, límite de FPS, overlay de rendimiento); las pocas
    que necesitan reinicio tienen un botón "Apply and restart". "Exit game" cierra el juego.
  - Mantener Share / View / Select un segundo: menú rápido (Continuar / Ajustes / Salir).
  - FOV: de 80% a 150% en el launcher o en vivo en el menú del juego.
  - F12: captura de pantalla.

Dónde quedan tus cosas (carpeta user\)
  user\ps4\savedata    partidas guardadas
  user\ps4\screenshots capturas
  user\logs            un registro por cada vez que juegas (adjúntalos si reportas un error)
  user\settings.ini    opciones
  "Borrar caché" en el launcher elimina shaders e imagen preparada; tus partidas no se tocan.

Si la ventana del launcher se queda negra
  Haz doble clic en "OWL launcher in browser.bat" (junto al launcher): el mismo launcher se abre
  en tu navegador. Al cerrar su pestaña, el launcher se cierra. OWL también lo hace solo cuando la
  ventana no puede abrirse. En Avanzado > Launcher hay un interruptor para abrirlo siempre en el navegador.
  Si lo que se queda negra es la pantalla del juego (Intel Arc, ReShade, RivaTuner): Gráficos >
  "Desactivar overlays".

Problemas conocidos
  - Todavía puede haber pausas de shaders la primera vez que aparece algo nuevo, sobre todo en
    Botzone y multijugador, y el inicio de un nivel todavía tiene una congelación corta.
  - La generación de frames suma un poco de latencia.
  - FSR 4 se congela unos segundos la primera vez que entras a un nivel.
  - Primera partida: algunos efectos pueden aparecer unos cuadros tarde mientras se compila su shader.
  - Límites de FPS por encima de 60: con un monitor de 60 Hz desactiva VSync, si no el juego se
    queda en 60.
  - Mouse: caminando sin correr, la cámara gira a la velocidad (más lenta) del propio juego.
  - Gráficas Intel: puede seguir la imagen negra (issue #14) o los puntos blancos (issue #29).
  - El multijugador es una beta, probada entre copias en un solo PC; no abras la pestaña Co-op
    (Intercept).
  - A 720p en una pantalla 16:10, como la de la Steam Deck (1280x800), el pie del menú y el
    consejo de la pantalla de carga pueden quedar demasiado arriba o cortados (el
    botón Seleccionar, desplazado a la izquierda). No se ha visto en pantallas 16:9. Se probó un
    arreglo solo para la Deck: cuesta unos 8 FPS con el preajuste de 30 FPS, así que no se
    incluyó; para la 1.5 está previsto un arreglo mejor.

Lo que viene
  Pruebas en hardware real (tarjetas de 4, 6 y 8 GB, AMD e Intel, Windows 10, generación de
  frames en las RTX 50; tarjetas NVIDIA e Intel en Linux; una Steam Deck en las manos y una Deck
  OLED); más trabajo con los shaders y los tirones; errores visuales (la habitación demasiado
  brillante, las caras de cerca, los pulsos de luz cuando disparan los enemigos); la calidad de
  las sombras del sol y los extras del mando.

Apoyar el proyecto
  El port es y seguirá siendo gratuito. Si quieres apoyarlo (opcional): el botón "Apoyar con
  PayPal" del launcher o https://paypal.me/buser2

Reportar errores
  https://github.com/buser2/killzone-shadowfall-owl/issues
  Cuenta qué pasó y en qué capítulo o lugar, y adjunta el zip que crea "Crear archivo de
  soporte" (Ayuda y revisión) justo después del problema (registros, opciones y componentes de
  tu PC, sin tu nombre de usuario de Windows ni el de la PC).

Créditos
  Fork OWL y launcher: Buser. Port original de Killzone Shadow Fall: Lesca.
  Basado en gow3_pc / SpartanPort (Felipe Prado) y la línea bloodborne_pc (deadinside28,
  Supermedo), con arreglos de uncharted_pc (Supermedo) e iss_pc (HayatoG), y el núcleo gráfico
  de shadPS4 (licencia GPL-2.0). AMD FSR 3.1, NVIDIA DLSS e Intel XeSS (licencias en
  licenses\; el libxess.dll de Intel va sin modificar, bajo la licencia de Intel).
  Killzone es una marca de Sony Interactive Entertainment; este proyecto no está afiliado ni
  respaldado por Sony ni por Guerrilla Games.
