#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Killzone Shadow Fall (PC port) launcher for Windows (the window is in kzsf_web.py).

One window: the game folder (CUSA00190, version 01.81, from the player's own dump), basic
graphics options (settings.ini, shared with the in-game menu), keyboard and controller mapping
(GOW3_KEY_MAP / GOW3_PAD_MAP), and shortcuts to saves, logs and the cache.

Everything the port writes lives in user/ beside the launcher:
  user/launcher.json   launcher choices (game folder, language, mappings)
  user/settings.ini    game options (GOW3_CONFIG; the in-game menu writes it too)
  user/out/            the prepared game image (GOW3_DATA_DIR/out; rebuilt when missing)
  user/ps4/            the console's user folder: savedata, screenshots, shader cache
  user/logs/<time>/    one folder per game start

Frozen with PyInstaller (packaging/windows/package_kzsf.sh), the same executable also runs
run.py (`--run`) and the preparation scripts (`--script`), so players need no Python.
The artwork (banner, icon) comes from the player's game folder: nothing of the game ships.
"""
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import platform
import re
import sys
import time

import kzsf_amdvrr
import kzsf_dlc
import kzsf_fps
import kzsf_fsr4
import kzsf_ffx
import kzsf_fsr4lib
import kzsf_genpad
import kzsf_health
import kzsf_paths
import kzsf_platform
import kzsf_previous
import kzsf_report
import kzsf_rollback
import kzsf_shaders
import kzsf_trophy
import kzsf_xess
import kzsf_texpack
import kzsf_packram
import kzsf_undo
import kzsf_update
import kzsf_vram

WINDOWS = sys.platform == 'win32'
if WINDOWS:
    import ctypes
    # AMD hybrid laptops: this layer hides the discrete GPU from Vulkan and the game stays black.
    os.environ.setdefault('VK_LOADER_LAYERS_DISABLE', 'VK_LAYER_AMD_switchable_graphics')
FROZEN = getattr(sys, 'frozen', False)
PORT_DIR = Path(sys.executable).resolve().parent if FROZEN else Path(__file__).resolve().parent.parent


def restore_library_path(environ, frozen, windows):
    """Linux package: PyInstaller's start-up points LD_LIBRARY_PATH at the launcher's own libraries and keeps
    the player's value in LD_LIBRARY_PATH_ORIG. What this launcher starts (the game with its Vulkan driver, the
    folder dialog, the web browser) must get the player's value back, or it loads the launcher's older copies."""
    if not frozen or windows:
        return
    original = environ.pop('LD_LIBRARY_PATH_ORIG', None)
    if original:
        environ['LD_LIBRARY_PATH'] = original
    else:
        environ.pop('LD_LIBRARY_PATH', None)


restore_library_path(os.environ, FROZEN, WINDOWS)
sys.path.insert(0, str(PORT_DIR / 'scripts'))

VERSION = '0.8.1'  # Lesca's port this fork is based on
OWL_VERSION = '1.4.1'
OWL_AUTHOR = 'Buser'  # the OWL launcher and fork
# RecompLauncher (recomplauncher.json) starts OWL with RECOMPLAUNCHER=1 and installs OWL's releases
# itself, so OWL must not check for or apply updates then.
RECOMPLAUNCHER = os.environ.get('RECOMPLAUNCHER') == '1'
BIG_PICTURE = RECOMPLAUNCHER and os.environ.get('RECOMPLAUNCHER_MODE') == 'bigpicture'
# OWL releases only (kzsf_update.REPO = buser2/killzone-shadowfall-owl). They are Windows zips:
# installing one would replace a Linux build, so Linux and Steam Deck builds update by hand (darokk).
UPDATES_ENABLED = WINDOWS and not RECOMPLAUNCHER
TITLE_ID = 'CUSA00190'
# Other releases of the game players run (their languages), accepted untested: the port was built and
# tested on CUSA00190. Every one must be at version 01.81.
OTHER_TITLE_IDS = {'CUSA00191': 'LATAM', 'CUSA00002': 'Europe', 'CUSA00085': 'Japan',
                   'CUSA00008': 'North America',
                   'CUSA00065': 'Hong Kong / Asia'}  # shadPS4 compatibility list #2219; Lesca #22, #58, #71, #121
TITLE_IDS = {TITLE_ID, *OTHER_TITLE_IDS}
GAME_VERSION = '01.81'
USER_DIR = Path(os.environ.get('KZSF_USER_DIR', PORT_DIR / 'user'))
LAUNCHER_FILE = USER_DIR / 'launcher.json'
SETTINGS_FILE = USER_DIR / 'settings.ini'
PS4_DIR = USER_DIR / 'ps4'
LOGS_DIR = USER_DIR / 'logs'
UPDATE_DIR = USER_DIR / 'update'
# FSR 4 shaders: in every package since 1.4.1; the launcher fetches a missing one (kzsf_fsr4.py); the game reads GOW3_FSR4_DIR.
FSR4_DIR = PORT_DIR / 'fsr4_shaders'
kzsf_fsr4lib.INCLUDED = PORT_DIR / 'fsr41'  # Linux packages: FSR 4.1 (tools/fsr41_build.sh)
# OWL: AMD's signed FSR SDK DLLs for FSR 4.1.2 (experimental), downloaded by the launcher with a SHA-256
# check (kzsf_ffx.py), never in git or the zip; the game reads GOW3_FFX_DIR.
FFX_DIR = kzsf_ffx.folder(PORT_DIR)
# Intel XeSS: Intel's libxess.dll, shipped in bin\ (Intel's licence in licenses\, never in git), or the
# 'xess_dir' setting (kzsf_xess.py); the game reads GOW3_XESS_DIR.
KEEP_LOGS = 10
KEEP_PAD_RECORDINGS = 5          # controller recordings (logs/<run>/pad-input.txt, B45 crash replay)
PAD_RECORDING = 'pad-input.txt'
NO_WINDOW = getattr(subprocess, 'CREATE_NO_WINDOW', 0)

DONATE_URL = 'https://paypal.me/buser2'  # Buser's PayPal (OWL)


# ---------------------------------------------------------------------------------------------
# Texts (Spanish and English).

TEXTS = {
    'es': {
        'tab_graphics': 'Gráficos', 'tab_controls': 'Controles', 'tab_advanced': 'Avanzado',
        'tab_cheats': 'Trucos',
        'cheats': 'Trucos', 'cheats_help': 'Solo afectan al jugador. También se cambian en el juego, al instante, '
        'en el menú (Insert) > Cheats.',
        'cheat_god': 'Modo dios', 'cheat_god_help': 'No recibes daño.',
        'cheat_ammo': 'Munición infinita', 'cheat_ammo_help': 'La munición de reserva y las granadas no se gastan.',
        'cheat_no_reload': 'Sin recarga', 'cheat_no_reload_help': 'El cargador nunca se vacía.',
        'cheat_sprint': 'Sprint ilimitado', 'cheat_sprint_help': 'La resistencia se recarga mientras corres.',
        'cheat_echo': 'Eco táctico continuo', 'cheat_echo_help': 'El escaneo del OWL sigue activo. Úsalo una vez '
        'después de cada carga.',
        'debug': 'Depuración',
        'cheat_chapters': 'Desbloquear todos los capítulos', 'cheat_chapters_help': 'Todos en Selección de capítulo; '
        'tu progreso guardado no cambia.',
        'free_camera': 'Cámara libre', 'free_camera_help': 'En el juego: F9 la activa o desactiva, F10 vuelve al '
        'jugador. WASD mover, Q / E bajar / subir, ratón o flechas mirar, Shift más rápido, Ctrl más lento. Con '
        'mando: sticks, L1 / R1 bajar / subir, R2 más rápido, L2 más lento (actívala desde el menú > Cheats). El '
        'jugador queda quieto mientras tanto. Modo foto: F8 (congela el mundo y oculta el HUD; F8 otra vez para '
        'volver).',
        'play': 'JUGAR', 'playing': 'EN JUEGO', 'preparing': 'Iniciando…',
        'game_folder': 'Carpeta del juego',
        'game_folder_help': f'La carpeta de tu dump de PS4 (versión {GAME_VERSION}; {TITLE_ID}, la probada, o '
                            f'{", ".join(sorted(OTHER_TITLE_IDS))}, sin probar): la que contiene eboot.bin.',
        'update_folder': 'Carpeta de la actualización',
        'update_folder_help': f'Tu dump base no es la versión {GAME_VERSION}: elige la carpeta de la actualización {GAME_VERSION} (CUSA00190-patch).',
        'browse': 'Examinar…', 'choose_game': 'Elige la carpeta del juego (la que tiene eboot.bin)',
        'choose_update': 'Elige la carpeta de la actualización',
        'no_folder': 'Todavía no elegiste la carpeta del juego.',
        'no_eboot': 'En esa carpeta no hay eboot.bin.',
        'partial_update': '⚠ La carpeta dice versión 01.81 pero no tiene los archivos de la actualización (ni lumps .core.patch ni el eboot.bin 01.81): si copiaste la actualización aquí, copia TODOS sus archivos (no solo sce_sys) y reemplaza los existentes.',
        'missing_streams': '⚠ Faltan {n} archivos del juego (localcachepink/streams): el volcado está incompleto. El juego va a ir lento y con tirones, y algunas texturas no cargan. Copia el juego de nuevo a una carpeta con una ruta corta (por ejemplo C:\\Games\\KZ).',
        'no_sfo': 'Falta sce_sys/param.sfo: el dump está incompleto.',
        'wrong_game': 'Esa carpeta es de otro juego ({id}). Este port es para Killzone Shadow Fall ({want}).',
        'other_region': 'Versión {id}: no probada (el port se desarrolló y probó en CUSA00190), puede funcionar; cuéntanos cómo te va en GitHub.',
        'other_region_jp': 'Versión {id} (japonesa): no probada (el port se desarrolló y probó en CUSA00190); los textos en japonés pueden verse mal o faltar.',
        'need_update': 'Versión {ver}: falta la actualización {want}.',
        'bad_update': 'La carpeta de actualización no es {want} versión {ver_want} (es {id} {ver}).',
        'update_no_eboot': 'La actualización es la correcta, pero falta eboot.bin en {folder}. '
                           'Vuelve a extraer el PKG de la actualización completo.',
        'ready': 'Listo: {title} · {id} · versión {ver}',
        'ready_update': 'Listo: {title} · {id} · versión {ver} (con actualización)',
        'fov': 'Campo de visión (FOV)',
        'fov_help': 'Porcentaje del campo de visión original del juego (100% = como en PS4). '
                    'También agranda el zoom al apuntar en la misma proporción.',
        'tools': 'Carpetas y mantenimiento',
        'open_saves': 'Partidas guardadas', 'open_shots': 'Capturas', 'open_logs': 'Logs',
        'clear_cache': 'Borrar caché',
        'cache_size': 'Caché: {size}. Se vuelve a crear al jugar (el primer inicio y las zonas nuevas tardan más).',
        'clear_confirm': 'Se borra la caché de shaders y la imagen preparada del juego ({size}).\n'
                         'Tus partidas guardadas no se tocan. ¿Continuar?',
        'cleared': 'Caché borrada.',
        'busy_running': 'Cierra el juego primero.',
        'webview_needed': 'No se pudo abrir la ventana del launcher.\n\n{reason}\n\nInstala «Edge WebView2 '
                          'Runtime» de Microsoft ({url}) y abre OWL de nuevo. El juego en sí no lo necesita.',
        'webview_blank': 'La ventana se quedó en blanco; la próxima vez se dibuja sin la GPU. Abre OWL de nuevo.',
        'display_mode': 'Modo de pantalla', 'mode_windowed': 'Ventana', 'mode_borderless': 'Ventana sin bordes',
        'mode_fullscreen': 'Pantalla completa',
        'window_size': 'Tamaño de ventana',
        'window_size_help': 'Solo en modo ventana. La imagen del juego se escala a la ventana.',
        'render_res': 'Resolución de render', 'res_native': '1080p (como en PS4)',
        'ultrawide': 'Ultrawide (beta)', 'ultrawide_off': 'No (16:9)',
        'ultrawide_help': 'Para monitores 21:9 o 32:9: la imagen llena la pantalla y se ve más a los costados '
                          '(Hor+), con el HUD, los menús y los videos en el centro en 16:9. Usa el escalador (FSR, DLSS o '
                          'XeSS: Escalado → Método); reemplaza la resolución de render. La escena se dibuja con '
                          'hasta 1080 líneas y el escalador la lleva a la salida. Se aplica al iniciar.',
        'render_res_help': 'Más alta = más nítida, más GPU y VRAM. Se aplica al iniciar. 720p es para tarjetas gráficas '
                           'modestas: el juego mismo dibuja a 1280 × 720 (menos VRAM, imagen más suave, sin '
                           'generación de frames).',
        'res_720p': '720p (1280 × 720, tarjetas gráficas modestas)',
        'fps_limit': 'Límite de FPS', 'base_fps': 'Frames base del juego', 'vsync': 'VSync (sincronización vertical)',
        'fps_unlimited': 'Sin límite (experimental)', 
        'fps_limit_help': '120 / 144 / 240 / sin límite: experimental. Con monitor de 60 Hz, sin VSync.',
        'frame_gen': 'Generación de frames', 'frame_gen_off': 'Desactivada',
        'frame_gen_fsr3': 'AMD FSR 3.1', 'frame_gen_dlss': 'NVIDIA DLSS (RTX 40/50)',
        'frame_gen_help': 'Experimental. Crea un frame entre cada par de frames del juego: casi el doble de '
                          'FPS en pantalla, con un poco más de latencia. Ideal si el juego ya va a 40 FPS o más. '
                          'FSR 3.1 funciona en cualquier tarjeta gráfica; DLSS solo en RTX 40/50 (en otras usa FSR 3.1). '
                          'Con un monitor de 60 Hz desactiva VSync.',
        'vsync_help': 'Evita el tearing. Desactivado: un poco menos de latencia.',
        'present_mode': 'Modo de presentación',
        'present_modes': ['Automático', 'VSync (FIFO)', 'Mailbox', 'Inmediato'],
        'present_mode_help': 'Cómo llegan los fotogramas a la pantalla. Automático: según la opción VSync. VSync (FIFO): '
                             'sin tearing, espera al monitor. Mailbox: sin tearing y con menos retraso. Inmediato: el '
                             'menor retraso, puede haber tearing (lo habitual con G-Sync / FreeSync y un límite de FPS '
                             'menor que la frecuencia del monitor). Fuera de Automático, VSync no se usa. Un modo que tu '
                             'pantalla no ofrece se reemplaza por el más parecido.',
        'frame_pacer': 'Fotogramas a ritmo parejo', 'frame_pacer_help': 'Menos tirones; suma un poco de retraso.',
        'fast_loading': 'Cargas rápidas', 'fast_loading_help': 'Sin límite de FPS en las pantallas de carga.',
        'anisotropy': 'Filtrado anisotrópico', 'aniso_game': 'El del juego',
        'mip_bias': 'Nitidez de texturas lejanas', 'mip_game': 'La del juego',
        'mip_sharper': 'más nítida', 'mip_softer': 'más suave',
        'mip_bias_help': 'Más nítida: más detalle lejano, algo de parpadeo. Más suave: lo contrario.',
        'lod_distance': 'Distancia de detalle (LOD)',
        'lod_labels': ['50% (más rendimiento)', '75%', '100% (como en PS4)', '150%', '200%',
                       '300% (menos pop-in)'],
        'lod_distance_help': 'Hasta qué distancia personajes y objetos mantienen su versión detallada. '
                             'Más alto: menos aparición repentina de detalle, más carga de GPU y CPU. '
                             'Se puede cambiar en el juego (Insert).',
        'shadow_quality': 'Calidad de sombras (experimental)',
        'shadow_labels': ['Estándar (1536, como en PS4)', 'Alta (2048)', 'Ultra (3072)', 'Máxima (4096)'],
        'shadow_quality_help': 'Mapas de sombra del sol más grandes: bordes de sombra más nítidos. Memoria de '
                               'video extra: Alta unos 14 MB, Ultra unos 54 MB, Máxima unos 110 MB, y más '
                               'trabajo de GPU para las sombras. Experimental: si ves sombras corridas o que '
                               'faltan, vuelve a Estándar. Con 4 GB o menos (o el modo de poca VRAM) queda en '
                               'Estándar; con 6 GB, como mucho Ultra. Se aplica al iniciar.',
        'sharpen': 'Nitidez', 'show_fps': 'Mostrar FPS en pantalla',
        'fsr1': 'Escalado FSR 1',
        'fsr1_help': 'Para pantallas de más de 1080p (1440p, 4K): imagen más nítida que el estirado normal. '
                     'A 1080p no cambia nada.',
        'graphics_note': 'Durante el juego, Insert abre el menú del port (también con el mando: Select + Start juntos).',
        'effects_help': 'Se aplican al iniciar el juego; el temblor de cámara también cambia al instante desde el menú (Insert). El retroceso del arma se mantiene.',
        'motion_blur': 'Desenfoque de movimiento', 'depth_of_field': 'Profundidad de campo',
        'bloom': 'Bloom (brillo de las luces)', 'film_grain': 'Grano de película',
        'camera_shake': 'Temblor de cámara', 'camera_shake_help': 'Explosiones, impactos. El retroceso del arma se mantiene.',
        'press_key': 'Pulsa una tecla…', 'reset_defaults': 'Valores por defecto',
        'controls_help': 'Click en una tecla y aprieta otra tecla, un botón del mouse o la rueda (Esc cancela). Movimiento: WASD. Cámara: mouse. Cruceta: flechas.\n'
                         'Touchpad (dron OWL): mantén Suprimir y arrastra el mouse. Tab / Retroceso: click izquierdo / '
                         'derecho del touchpad.',
        'controller_help': 'Botón del mando que hace de cada botón de PS4. Los gatillos y sticks no se cambian.',
        'light_strip': 'Barra de luz', 'light_strip_color': 'Color de la barra de luz',
        'light_strip_modes': ['Colores del juego', 'Color propio', 'Apagada'],
        'light_strip_help': 'DualSense y DualShock 4. Colores del juego: los que manda el juego. Color propio: siempre el '
                            'tuyo. Apagada: sin luz. También en el menú del juego (Insert → Controller).',
        'light_strip_presets': ['Rojo Helghast', 'Azul VSA', 'Blanco'],
        # OWL, DualSense (src/runtime_pad_ds5.c).
        'sec_dualsense': 'DualSense',
        'adaptive_triggers': 'Gatillos adaptativos',
        'adaptive_trigger_levels': ['No', 'Suaves', 'Medios', 'Fuertes'],
        'adaptive_trigger_style': 'Sensación de los gatillos',
        'adaptive_trigger_styles': ['Pareja (todas las armas)', 'Según el arma', 'Según el modelo de arma'],
        'player_lights': 'Luces de jugador',
        'player_lights_modes': ['Número de jugador', 'Munición', 'Salud'],
        'dualsense_callout': 'Funciones de OWL para el DualSense: gatillos adaptativos (se ajustan abajo, también según '
                             'el arma), barra de luz según la salud, luces de jugador y deslizamientos en el panel '
                             'táctil. Funcionan con Steam Input DESACTIVADO para este juego: en Steam, clic derecho en '
                             'el juego > Propiedades > Mando > Desactivar Steam Input (igual en un acceso directo que '
                             'no es de Steam). Con Steam Input ACTIVADO el juego solo ve un mando Xbox normal.',
        'dualsense_help': 'Para un DualSense, por cable o Bluetooth. Los gatillos adaptativos ponen resistencia en L2 y '
                          'R2; vienen apagados hasta que los actives. Sensación de los gatillos: «Pareja» se siente '
                          'igual con todas las armas; «Según el arma» hace que R2 se sienta como el arma que llevas (un '
                          'clic en armas de tiro a tiro, un tirón firme en escopetas y lanzacohetes, una vibración '
                          'mientras dispara una automática) y que L2 tire un poco al apuntar. Reconoce un arma nueva '
                          'tras su primer disparo. «Según el modelo de arma» va un paso más: cada arma tiene su propio '
                          'ajuste (el revólver, la minigun, el disparo cargado del LSR44...), y puedes cambiarlo mientras '
                          'juegas en user\\dualsense-triggers.ini. Las luces de jugador (las lucecitas bajo el panel táctil) pueden '
                          'mostrar tu cargador o tu salud: las cinco encendidas = lleno. Solo cambian cómo se siente y '
                          'se ilumina el mando, nunca el juego. También puedes cambiarlo jugando (Insert → Controller).',
        'vibration': 'Vibración',
        'dead_zone': 'Zona muerta de sticks', 'pad_speaker': 'Altavoz del mando',
        'pad_look': 'Puntería OWL con el stick',
        'pad_look_help': 'El stick derecho gira en proporción a cuánto lo empujas, como el mouse. Desactivada: la curva '
                         'del juego, lenta hasta que el stick llega al borde.',
        'pad_look_sens': 'Sensibilidad del stick', 'pad_look_curve': 'Curva de respuesta del stick',
        'pad_look_curve_help': '10: lineal. Más alto: puntería más fina cerca del centro y más rápida en el borde. '
                               '16 por defecto.',
        'look_ramp': 'Suavizado de giro', 'aim_assist': 'Asistencia de puntería',
        'ads_sens': 'Sensibilidad al apuntar con la mira', 'sprint_turn': 'Velocidad de giro al esprintar',
        'mouse_look_ramp_help': 'El juego suaviza el comienzo de cada giro, como un stick, y los giros rápidos quedan '
                                'cortos. Desactivado (por defecto): la vista sigue al mouse 1:1.',
        'mouse_aim_assist_help': 'El juego frena la vista y sigue a los enemigos cerca de la mira. Desactivada por '
                                 'defecto con el mouse.',
        'pad_record': 'Grabar mis botones y sticks (para repetir un cierre del juego)',
        'pad_record_help': 'Guarda en tu PC, junto al log de cada partida, qué botones y sticks usaste (solo '
                           'números: nada de nombres, carpetas ni cuentas). Se conservan las últimas 5 partidas. '
                           'Nunca se envía: si quieres, la agregas tú al archivo de soporte, y quien te ayuda puede '
                           'repetir tu ruta para encontrar el cierre.',
        'pad_look_ramp_help': 'El juego suaviza el comienzo de cada giro. Activado (por defecto): como en PS4. '
                              'Desactivado: la vista responde al stick al instante.',
        'pad_aim_assist_help': 'El juego frena la vista y sigue a los enemigos cerca de la mira. Activada por '
                               'defecto con el mando.',
        'sprint_turn_help': '100 %: los giros más lentos del juego al esprintar.',
        'quick_menu': 'Mantener Select/Share: menú rápido', 'quick_menu_hint': 'Consejos al iniciar',
        'owl_menu': 'Pestaña OWL en las Opciones del juego',
        'owl_menu_help': 'Agrega una pestaña OWL a las Opciones del propio juego (menú principal y pausa): '
                         'los ajustes de este launcher que se pueden cambiar en el juego, agrupados como aquí, '
                         'y Revisar mi equipo, con el mando o el teclado. Se aplica al volver a iniciar el juego.',
        'third_person': 'Cámara en tercera persona (experimental)',
        'third_person_help': 'Muestra a Lucas desde detrás del hombro en vez de por sus ojos. Al apuntar con la '
                             'mira, en las escenas y con la cámara libre vuelve a primera persona. La cámara no '
                             'se detiene en las paredes: en sitios estrechos puede verse a través de ellas. Se '
                             'aplica al volver a iniciar el juego.',
        'trophy_popups': 'Aviso al ganar un trofeo',
        'menu_combo': 'Botones que abren el menú del port',
        'menu_combos': ['Share + Options (Select + Start)', 'También L3 + R3', 'También R3 + L2', 'Ninguno (solo Insert)'],
        'pad_swipes': 'Deslizar del touchpad sin touchpad (órdenes del OWL)',
        'pad_swipes_modes': ['No', 'L1 + cruceta', 'R1 + cruceta', 'L3 + cruceta'],
        'pad_swipes_help': 'Para mandos sin touchpad (Xbox, Switch Pro y otros) y para el teclado: mantén el botón elegido '
                           'y aprieta una dirección de la cruceta para deslizar hacia ese lado, como en el touchpad (las órdenes '
                           'del OWL). Teclado: Shift izquierdo + flechas. Por defecto es L3 (clic de la palanca izquierda): L1 hace volver al OWL cuando está afuera, así que no sirve para dar órdenes. Los mandos DualSense y DualShock 4 no cambian. Si asignas tus '
                           'propios deslizamientos más arriba, se usan esos.',
        'quick_menu_help': 'Mantenerlo apretado ~1 segundo abre Continuar / Ajustes / Salir del juego desde el '
                           'mando; un toque corto sigue funcionando como siempre (touchpad). Consejos: al empezar, '
                           'un aviso breve de cómo usar el dron OWL con teclado (Supr + mouse) y del menú rápido.',
        'pad_extra_help': 'Zona muerta: súbela si la cámara o el personaje se mueven solos (stick gastado). '
                          'Altavoz del mando: sonidos que la PS4 manda al parlante del mando; aquí suenan '
                          'por tus parlantes (0% = apagado).',
        'prompt_style': 'Íconos de botones en el juego',
        'prompt_styles': ['Automático (último dispositivo y tipo de mando)', 'Teclado y mouse', 'PS4', 'Xbox',
                          'DualSense (PS5)', 'Nintendo (A/B y X/Y invertidos)', 'Steam (Deck / Steam Controller)'],
        'prompt_style_help': 'Los avisos del juego muestran la tecla asignada (o el mouse), o los botones de tu mando, '
                             'en vez del botón de PS4. En automático: DualShock 4, PS4; DualSense, PS5; mandos de '
                             'Nintendo, sus letras (A a la derecha, B abajo); Steam Deck y Steam Controller, sus propios botones; '
                             'Xbox y los demás, Xbox. '
                             'Los sticks siguen con el ícono de PS4.',
        'mouse_look': 'Apuntar con el mouse',
        'mouse_look_help': 'El mouse mueve la cámara 1:1, sin la zona muerta ni el tope de un stick '
                           '(sensibilidad recomendada: alrededor de 1); click izquierdo dispara (R2), derecho '
                           'apunta (L2). Giros rápidos sube el límite de velocidad de giro del juego mientras '
                           'mueves el mouse (x6 por defecto). Alt izquierdo libera el cursor.',
        'mouse_sens': 'Sensibilidad', 'mouse_invert': 'Invertir eje Y', 'mouse_turn': 'Giros rápidos',
        'advanced_help': 'Solo si algo se ve mal o el juego no funciona bien. Si tienes dudas, déjalo como está.',
        'async_shaders': 'Compilar shaders nuevos en segundo plano',
        'async_help': 'Menos tirones en zonas nuevas; un objeto puede aparecer un instante después.',
        'stale_readback': 'Lecturas de GPU sin esperar',
        'stale_help': 'Más FPS. Desactívalo si la iluminación u objetos se ven mal.',
        'deferred_readback': 'Lecturas de GPU diferidas',
        'deferred_help': 'Menos esperas. Desactívalo si texturas o sombras se ven mal.',
        'graphics_preset': 'Ajuste de gráficos',
        'graphics_preset_help': 'Auto elige según tu tarjeta gráfica ({gpu}). Cambiar una de sus opciones lo pasa a Personalizado.',
        'gp_labels': ['Auto', 'Bajo', 'Medio', 'Alto', 'Ultra', 'Personalizado'],
        'res_method': 'Método de resolución',
        'res_method_upscale': 'AMD FSR 3.1 (recomendado)',
        'res_method_dlss': 'NVIDIA DLSS (solo RTX)',
        'res_method_fsr4': 'AMD FSR 4 (mejor calidad)',
        'texpack_build': 'Pack de texturas IA',
        'texpack_help': 'Crea un pack de texturas mejoradas con IA a partir de tus propios archivos del juego (sin '
                        'descargar arte del juego). Rápido: texturas de color pequeñas, hasta 2K. Equilibrado: '
                        'todas las texturas de color, hasta 4K. Máximo: además relieve y materiales (redimensionados '
                        'sin IA para que la luz siga siendo correcta). Descarga una vez texconv (1 MB) y Real-ESRGAN '
                        '(45 MB). Tarda horas según la tarjeta gráfica; se puede parar y seguir después. Al terminar '
                        'se activa en Imagen > Texturas del menú del juego.',
        'texpack_quick': 'Rápido', 'texpack_balanced': 'Equilibrado', 'texpack_best': 'Máximo',
        'texpack_suggested': '{preset} (recomendado para tu tarjeta)',
        'texpack_about_min': '{preset}, unos {minutes} min en esta tarjeta',
        'texpack_about_h': '{preset}, unas {hours} h en esta tarjeta',
        'texpack_start': 'Crear', 'texpack_stop': 'Parar',
        'texpack_none': 'Sin pack', 'texpack_unfinished': ' (sin terminar)', 'texpack_have': 'Hecho: {packs}',
        'texpack_dl_texconv': 'Descargando texconv… {percent}%',
        'texpack_dl_upscaler': 'Descargando Real-ESRGAN… {percent}%',
        'texpack_extracting': 'Leyendo las texturas del juego… {done}/{total} archivos',
        'texpack_building': 'Mejorando texturas… {done}/{total} (quedan {eta})',
        'texpack_done': 'Listo: «{name}», activado en el juego',
        'texpack_stopped': 'Parado: pulsa Crear para seguir donde se quedó',
        'texpack_failed': 'Falló: {error}',
        'texpack_close_game': 'Cierra el juego antes de crear el pack',
        'fsr4_files': 'Archivos de FSR 4',
        'fsr4_ready': 'Instalados',
        'fsr4_missing': 'No instalados (unos 30 MB)',
        'fsr4_download': 'Descargar',
        'fsr4_downloading': 'Descargando… {done}/{total}',
        'fsr4_failed': 'Falló la descarga: {error}',
        'fsr4_help': 'FSR 4 usa el modelo de IA de AMD (INT8): más nítido y estable que FSR 3.1, un poco más '
                     'pesado. Funciona en tarjetas gráficas con Vulkan 1.3 y punto entero de 8 bits (RTX 20 o más nuevas, '
                     'Radeon RX 6000/7000/9000, Arc). Los archivos vienen de FireBurn/Q2RTX en GitHub '
                     '(compilados del código FidelityFX de AMD, licencia MIT). Sin ellos o en otra tarjeta gráfica usa FSR 3.1.',
        'ffx_files': 'Archivos del SDK de AMD (FSR 4.1.2)',
        'ffx_ready': 'Instalados y comprobados',
        'ffx_missing': 'No instalados (unos {mb} MB)',
        'ffx_bad': 'Dañados o de otra versión: descárgalos de nuevo',
        'ffx_download': 'Descargar',
        'ffx_downloading': 'Descargando… {done}/{total}',
        'ffx_failed': 'Falló la descarga: {error}',
        'ffx_help': 'EXPERIMENTAL, SIN PROBAR EN UNA TARJETA GRÁFICA: FSR 4.1.2 con las DLL firmadas de AMD (FidelityFX SDK '
                    '2.4.0, de AMD en GitHub, sin cambios, con la licencia de AMD al lado). Pensado para Radeon RX '
                    '6000/7000/9000 con un driver de AMD reciente. Sin las DLL, sin FSR 4 para tu tarjeta gráfica o si falla, '
                    'el juego usa FSR 4 (v07) o FSR 3.1 como hoy y el registro dice por qué.',
        'res_method_help': 'Solo cambia algo por encima de 1080p. FSR 3.1 (recomendado): el juego renderiza en '
                           '1080p y FSR lleva la imagen a la resolución elegida, con HUD, menús y videos nítidos. '
                           'DLSS: lo mismo con NVIDIA DLSS (GeForce RTX; en otras tarjetas gráficas usa FSR 3.1). XeSS: el escalador de '
                           'Intel, hecho para Intel Arc y que también corre en otras tarjetas gráficas recientes; Auto no lo elige '
                           '(sin probar en Arc) y sin el libxess.dll de Intel se usa FSR 3.1. FSR 4.1.2 es experimental y '
                           'está sin probar. Para la escena a la resolución completa, elige Calidad: Resolución completa (DLAA).',
        'upscale_quality': 'Calidad del escalado',
        'uq_full': 'Resolución completa (DLAA, la más nítida)', 'uq_native': 'Nativa (escena 1080p)', 'uq_quality': 'Calidad', 'uq_balanced': 'Equilibrado',
        'uq_performance': 'Rendimiento', 'uq_ultra': 'Ultra rendimiento',
        'upscale_quality_help': 'Con un escalador (FSR, DLSS o XeSS: Escalado → Método) o con generación de '
                                'frames: la escena 3D se renderiza más chica y el escalador la reconstruye; HUD, menús y '
                                'videos siguen nítidos. Da FPS si tu tarjeta gráfica es el límite (GPU modesta, '
                                '1440p/4K); si el límite es el procesador no suma. Nativa: escena a 1080p. Resolución completa: la '
                                'escena al tamaño de salida (4K real en 4K), el escalador solo suaviza bordes; la más nítida y pesada.',
        'draw_pipe': 'Dibujo en paralelo (2 hilos de GPU)',
        'nowait_writes': 'Copias del juego sin esperar a la GPU',
        'fast_locks': 'Sincronización rápida entre hilos del juego',
        'perf_help': 'Más FPS y más uso de la GPU. Si ves errores gráficos o el juego se cierra, '
                     'desactívalos de a uno para comparar y cuéntanos en un issue.',
        'smart_pending': 'Saltar dibujos mientras su shader compila',
        'smart_pending_help': 'Casi sin tirones la primera vez que juegas un nivel. Desactívalo si ves objetos, '
                              'luces o sombras que faltan o parpadean al entrar en zonas nuevas: el juego '
                              'espera cada shader (más tirones, imagen siempre completa).',
        'precompile': 'Precompilar shaders al iniciar',
        'precompile_help': 'Antes de jugar prepara todos los shaders de la caché (lo que ya jugaste): '
                           'menos tirones al volver a esas zonas, pero el inicio tarda más y usa más memoria. '
                           'No ayuda en zonas que nunca jugaste.',
        'frames_queued': 'Frames en cola', 'queued_1': '1 (menor latencia)', 'queued_2': '2', 'queued_0': 'Sin límite',
        'reset_all': 'Restaurar todas las opciones',
        'update_available': 'Nueva versión {version} disponible', 'update_now': 'Actualizar ahora',
        'update_notes': 'Ver novedades', 'update_later': 'Más tarde',
        'update_confirm': 'Se va a descargar la versión {version} ({size}) y el launcher se va a reiniciar.\n'
                          'Tus partidas, opciones y caché (carpeta user) no se tocan.\n\n¿Actualizar ahora?',
        'update_downloading': 'Descargando actualización… {percent} %',
        'update_unpacking': 'Preparando actualización…',
        'update_unpacking_unchecked': 'Preparando actualización… (esta versión no publica suma de verificación: '
                                      'solo se comprobó el tamaño de la descarga)',
        'update_failed': 'No se pudo actualizar: {error}\n\nPuedes descargarla a mano desde GitHub.',
        'update_bad_sum': 'el archivo descargado no es el que GitHub publica para esta versión (su suma de '
                          'verificación SHA-256 no coincide). Se borró, no se instaló nada y tu versión actual '
                          'queda como está',
        'update_none': 'Ya tienes la última versión ({version}).',
        'update_check_failed': 'No se pudo buscar actualizaciones: {error}',
        'update_close_game': 'Cierra el juego antes de actualizar.',
        'update_previous_failed': 'La última actualización no se pudo aplicar. Prueba de nuevo o descárgala desde GitHub.',
        'check_updates': 'Buscar actualizaciones al iniciar', 'check_updates_now': 'Buscar actualizaciones',
        'discord_rpc': 'Mostrar en Discord que estás jugando',
        'reshade': 'ReShade',
        'reshade_help': 'Instálalo con el instalador de ReShade sobre bin\\KillzoneShadowFall.exe (no sobre el '
                        'launcher) y elige Vulkan. Con el escalado, los efectos que usan profundidad pueden no '
                        'alinearse; si la generación de frames falla con ReShade, desactívala.',
        'reshade_found': 'Estado: instalado en bin.', 'reshade_missing': 'Estado: no instalado.',
        'open_bin': 'Abrir carpeta bin',
        'shortcut': 'Acceso directo en el escritorio',
        'shortcut_help': 'Abre el juego directo, sin el launcher, con las opciones guardadas.',
        'shortcut_create': 'Crear', 'shortcut_done': 'Acceso directo creado en el escritorio.',
        'shortcut_failed': 'No se pudo crear el acceso directo: {error}',
        'game_language': 'Idioma del juego',
        'game_language_auto': 'Automático (el de Windows si el juego lo trae)',
        'music_volume': 'Música', 'music_volume_help': 'Por debajo de 100 %, reemplaza el volumen de música del juego (su menú no baja de 50 %). 0 % la silencia. También en el menú del juego (Insert).',
        'sound_output': 'Salida de sonido', 'sound_outputs': ['Automática', 'Estéreo', 'Surround 7.1'],
        'sound_output_help': 'Automática: todos los canales si hay parlantes surround; si no, estéreo. Surround 7.1: para sonido espacial con auriculares. Primero activa Windows Sonic, Dolby Atmos o DTS Headphone:X en la configuración de sonido de Windows (sin eso queda en estéreo). También en el menú del juego (Insert).',
        'game_language_help': 'Textos y voces. Solo aparecen los idiomas que trae tu copia del juego; cada '
                              'región trae los suyos (la americana: inglés y francés).',
        'discord_rpc_help': 'Discord muestra "Killzone Shadow Fall" y el tiempo jugado en tu perfil (Discord '
                            'tiene que estar abierto).',
        'updates': 'Actualizaciones',
        'reset_all_confirm': '¿Volver todas las opciones gráficas, avanzadas y de controles a los valores por defecto?',
        'language': 'Idioma',
        'hint_exit_1': 'OWL se detuvo antes de poder arrancar el juego. Lo más habitual: no se pudo leer la carpeta del '
                       'juego o de su actualización, o no se puede escribir en la carpeta de OWL. Abre «Revisar mi '
                       'equipo»: te dice cuál es y qué hacer.',
        'hint_exit_3': 'El juego se detuvo con un error propio: sus datos están dañados o incompletos, o el driver '
                       'gráfico se rindió. Abre «Revisar mi equipo»; si faltan archivos, copia el juego de nuevo a '
                       'una carpeta con ruta corta (por ejemplo C:\\Games\\KZ).',
        'hint_exit_20': 'El juego pide algo que OWL no sabe hacer todavía con esta copia: otro eboot.bin (de otro '
                        'extractor) o una función del procesador. Usa OWL 1.4 o posterior y el eboot.bin 01.81 de tu '
                        'propio volcado; «Revisar mi equipo» (datos de la versión del juego) dice cuál tienes.',
        'hint_exit_21': 'Windows no tuvo memoria suficiente para el juego. Cierra el navegador y otros programas y '
                        'deja que Windows gestione el archivo de paginación (Configuración > Sistema > Acerca de > '
                        'Configuración avanzada del sistema > Opciones avanzadas > Rendimiento > Memoria virtual).',
        'hint_exit_22': 'El juego detectó memoria dañada (código 22): suele ser una copia del juego dañada, o una '
                        'memoria RAM con overclock inestable. Copia el juego de nuevo y quita el overclock.',
        'hint_exit_23': 'El juego usó algo que OWL todavía no admite (código 23). Prueba con el eboot.bin 01.81 y OWL '
                        '1.4 o posterior; si pasa siempre en el mismo punto, cuéntalo en un issue.',
        'exit_footer': '(Código de salida {code}.) Si sigue igual, pulsa «Copiar resumen» y pégalo en un issue de GitHub, '
                       'o «Crear archivo de soporte» y adjunta el zip.',
        'game_ended': 'El juego se cerró con un error (código {code}).\n\n¿Abrir la carpeta de logs para ver qué pasó?',
        'hint_memory': 'Windows no pudo darle al juego la memoria suficiente (error 1450). Activa el archivo de '
                       'paginación administrado automáticamente, cierra otros programas y prueba de nuevo.\n\n'
                       'Paso a paso, solo con clics: Configuración > Sistema > Acerca de > Configuración avanzada '
                       'del sistema > pestaña Opciones avanzadas > Rendimiento: Configuración > pestaña Opciones '
                       'avanzadas > Memoria virtual: Cambiar > marca «Administrar automáticamente el tamaño del '
                       'archivo de paginación para todas las unidades» > Aceptar y reinicia el PC. Deja también '
                       'algo de espacio libre en la unidad C:.',
        'hint_memory_run': 'Windows le negó más memoria al juego mientras jugabas, y al juego no le quedaba nada '
                           'por devolver. Baja «Resolución de render» (Gráficos) o elige un pack de texturas más '
                           'chico, cierra otros programas y prueba de nuevo.\n\n'
                           'También ayuda dejar que Windows administre el archivo de paginación. Paso a paso, solo '
                           'con clics: Configuración > Sistema > Acerca de > Configuración avanzada del sistema > '
                           'pestaña Opciones avanzadas > Rendimiento: Configuración > pestaña Opciones avanzadas > '
                           'Memoria virtual: Cambiar > marca «Administrar automáticamente el tamaño del archivo de '
                           'paginación para todas las unidades» > Aceptar y reinicia el PC. Deja también algo de '
                           'espacio libre en la unidad C:.',
        'open_logs_q': '¿Abrir la carpeta de logs para ver qué pasó?',
        'hint_vram': 'La tarjeta gráfica se quedó sin memoria (VRAM). Baja la resolución, desactiva '
                     'la generación de frames y usa un escalador en modo Rendimiento.',
        'hint_device_lost': 'El driver de video reinició la GPU (dispositivo perdido). Actualiza el driver; '
                            'si sigue pasando, desactiva la generación de frames y FSR 4/DLSS.',
        'hint_game_fatal': 'El juego se detuvo con este error: {message}',
        'hint_language_fatal': 'El juego no puede usar los archivos del idioma {language} de esta copia (pasa con '
                               'algunas copias europeas). OWL deja ese idioma de lado y en el próximo inicio usa '
                               'otro idioma de tu copia, si tiene (Avanzado → Idioma del juego).',
        'hint_data_file': 'Falta o está dañado un archivo del juego. Vuelve a extraer el juego (y la '
                          'actualización) en una carpeta corta, por ejemplo C:\\Juegos\\KZ: algunos extractores '
                          'saltean los archivos de nombre largo. Si tu copia es de otra región, elige su idioma en '
                          'Avanzado → Idioma del juego.',
        'hint_gpu_assert': 'Falló una comprobación del renderizador. Si se repite en el mismo lugar, '
                           'repórtalo en GitHub con los dos archivos de log.',
        'hint_pipeline_driver': 'El controlador gráfico rechazó todos los shaders (pipelines) que pidió el juego, '
                                'así que no se podía dibujar nada. Actualiza el controlador gráfico o reinstálalo '
                                'en limpio, reinicia la PC y prueba de nuevo. Si sigue pasando, repórtalo en GitHub '
                                'con los dos archivos de log: ahí figuran el controlador y el pipeline.',
        'hint_game_file': 'Archivo en el disco: {file}',
        'hint_version': 'Esta versión de OWL es para la versión de EE. UU. 01.81 (CUSA00190); la versión europea '
                        'CUSA00002 no está confirmada (tu copia: {copy}). Manda el archivo de soporte (botón '
                        'Logs): dice qué archivo del juego es distinto.',
        'hint_dlcldr': 'El eboot.bin de esta carpeta no es el 01.81 para el que se hizo OWL (es de los que dejan '
                       'algunos extractores de PKG y piden dlcldr.prx), y el juego se cerró con el error 20. Actualiza '
                       'a OWL 1.4 o posterior (arranca esta versión) o usa el eboot.bin 01.81 de tu propio volcado '
                       '(clic derecho > Propiedades: 30.105.638 bytes). Si sigue igual, pulsa «Copiar resumen» en '
                       '«Revisar mi equipo» y pégalo en un issue: lleva los tamaños y hashes, sin enviar archivos.',
        'hint_view_links': 'OWL no pudo leer el juego y su actualización a través de enlaces en su carpeta. Lo más '
                           'simple: junta la actualización en la carpeta del juego (copia sus archivos encima, '
                           'aceptando reemplazar) y deja el campo de la actualización vacío; o mueve la carpeta '
                           'de OWL y la del juego al mismo disco (NTFS), con una ruta corta como C:\\Games\\KZ.',
        'hint_view_network': 'El juego o su actualización está en un recurso de red, y Windows no puede enlazar una '
                             'carpeta de red a OWL sin el Modo desarrollador, así que OWL no pudo combinarlos. Lo más fácil: '
                             'activa el Modo desarrollador (Configuración de Windows > Sistema > Para programadores > Modo '
                             'desarrollador) y pulsa Jugar otra vez. O copia la carpeta del juego y la de la actualización a '
                             'un disco de este PC (por ejemplo C:\\Games\\KZ) y elige esas; o copia los archivos de la '
                             'actualización encima de los del juego en una sola carpeta de este PC y deja vacío el campo de '
                             'la actualización.',
        'view_links_detail': 'Primer archivo que no se pudo leer: {file}\nJuego: {game}\nActualización: {update}\nOWL: {out}',
        'hint_unreadable_view': 'OWL no pudo leer {file}: Windows dice «{reason}» (código {code}). Es un archivo de la '
                                'carpeta combinada de juego + actualización que OWL arma en su propia carpeta, así que un '
                                'enlace o una copia suya no se puede leer. Prueba en este orden: 1) junta la actualización '
                                'en la carpeta del juego (copia sus archivos encima, aceptando reemplazar) y deja vacío el '
                                'campo de la actualización; 2) mueve el juego, la actualización y OWL al mismo disco NTFS, '
                                'con nombres de carpeta cortos (por ejemplo C:\\Games\\KZ); 3) si están en OneDrive u otra '
                                'carpeta en la nube: clic derecho en la carpeta > Mantener siempre en este dispositivo; '
                                '4) permite la carpeta de OWL en tu antivirus. Si sigue igual, cuéntalo en GitHub con este '
                                'mensaje, una captura de «Revisar mi equipo» y las direcciones completas de las carpetas.',
        'hint_unreadable': 'OWL no pudo leer {file}: Windows dice «{reason}» (código {code}). Comprueba que el archivo '
                           'existe, que no pesa 0 bytes ni está solo en la nube (OneDrive: Mantener siempre en este '
                           'dispositivo), que tu antivirus permite la carpeta y que ningún otro programa lo usa. '
                           '«Revisar mi equipo» indica los archivos que faltan.',
        'cant_start': 'No se pudo iniciar el juego:\n{error}',
        'wait_previous': 'Esperando a que se cierre la partida anterior (la tarjeta gráfica libera su memoria)…',
        'fix_folder': 'Primero elige una carpeta del juego válida (Inicio).',
        'footer_hint': 'Port nativo para Windows · usa tu propio dump',
        'donate': 'Apoyar con PayPal',
        'bug_report': 'Crear reporte de error', 'benchmark': 'Benchmark',
        'bug_report_done': 'Reporte creado: {name}\n\nTiene los registros y las opciones de la última partida, sin '
                           'el nombre de usuario de Windows ni el de la PC. Se puede revisar antes de adjuntarlo '
                           'al reporte en GitHub.\n\n¿Abrir la página de GitHub?',
        'bug_report_failed': 'No se pudo crear el reporte:\n{error}',
        'bench_session': 'Partida del {date}', 'bench_avg': 'FPS promedio',
        'bench_low1': '1% low (ventana típica de 5 s)', 'bench_low1_worst': '1% low (peor ventana de 5 s)',
        'bench_low01': '0.1% low', 'bench_low01_na': 'No disponible: el juego solo guarda resúmenes de 5 s',
        'bench_note': '{time} medidos, {frames} fotogramas. Incluye menús y pantallas de carga; con generación de '
                      'frames también cuenta los generados. Los 1% low se calculan por tramos de 5 s: el típico '
                      'no refleja tirones aislados y puede superar al promedio.',
        'bench_older': 'La última partida no tiene datos de FPS: esta es la más reciente que sí los tiene.',
        'bench_none': 'Todavía no hay datos de FPS. Activar "Mostrar FPS", jugar al menos un minuto y volver.',
        'bench_copy': 'Copiar como texto', 'bench_copied': 'Resultados copiados',
    },
    'en': {
        'tab_graphics': 'Graphics', 'tab_controls': 'Controls', 'tab_advanced': 'Advanced',
        'tab_cheats': 'Cheats',
        'cheats': 'Cheats', 'cheats_help': 'They only change the player. They can also be changed in game, at '
        'once, from the menu (Insert) > Cheats.',
        'cheat_god': 'God mode', 'cheat_god_help': 'You take no damage.',
        'cheat_ammo': 'Infinite ammo', 'cheat_ammo_help': 'Reserve ammo and grenades are never used up.',
        'cheat_no_reload': 'No reload', 'cheat_no_reload_help': 'The magazine never empties.',
        'cheat_sprint': 'Unlimited sprint', 'cheat_sprint_help': 'Stamina refills while you sprint.',
        'cheat_echo': 'Continuous Tactical Echo', 'cheat_echo_help': 'The OWL scan keeps pulsing. Use it once '
        'after each load.',
        'debug': 'Debug',
        'cheat_chapters': 'Unlock all chapters', 'cheat_chapters_help': 'All of them in Chapter Select; your saved '
        'progress is unchanged.',
        'free_camera': 'Free camera', 'free_camera_help': 'In game: F9 toggles it, F10 returns to the player. WASD '
        'move, Q / E down / up, mouse or arrows look, Shift faster, Ctrl slower. Gamepad: sticks, L1 / R1 down / '
        'up, R2 faster, L2 slower (turn it on from the menu > Cheats). The player stands still meanwhile. '
        'Photo mode: F8 (freezes the world and hides the HUD; F8 again to go back).',
        'play': 'PLAY', 'playing': 'IN GAME', 'preparing': 'Starting…',
        'game_folder': 'Game folder',
        'game_folder_help': f'The folder of your PS4 dump (version {GAME_VERSION}; {TITLE_ID}, the tested one, or '
                            f'{", ".join(sorted(OTHER_TITLE_IDS))}, untested): the one holding eboot.bin.',
        'update_folder': 'Update folder',
        'update_folder_help': f'Your base dump is not version {GAME_VERSION}: choose the folder of update {GAME_VERSION} (CUSA00190-patch).',
        'browse': 'Browse…', 'choose_game': 'Choose the game folder (the one with eboot.bin)',
        'choose_update': 'Choose the update folder',
        'no_folder': 'No game folder chosen yet.',
        'no_eboot': 'There is no eboot.bin in that folder.',
        'partial_update': '⚠ This folder says version 01.81 but holds none of the update\'s files (no .core.patch lumps, and eboot.bin is not the 01.81 one): if you copied the update into it, copy ALL of the update\'s files (not only sce_sys) and replace the existing ones.',
        'missing_streams': '⚠ {n} game files are missing (localcachepink/streams): the dump is incomplete. The game will run slowly and stutter, and some textures will not load. Copy the game again, to a folder with a short path (for example C:\\Games\\KZ).',
        'no_sfo': 'sce_sys/param.sfo is missing: the dump is incomplete.',
        'wrong_game': 'That folder holds another game ({id}). This port is for Killzone Shadow Fall ({want}).',
        'other_region': 'Release {id}: untested (the port was built and tested on CUSA00190), it may work; tell us how it goes on GitHub.',
        'other_region_jp': 'Release {id} (Japanese): untested (the port was built and tested on CUSA00190); Japanese texts may look wrong or be missing.',
        'need_update': 'Version {ver}: update {want} is missing.',
        'bad_update': 'The update folder is not {want} version {ver_want} (it is {id} {ver}).',
        'update_no_eboot': 'The update is the right one, but eboot.bin is missing in {folder}. '
                           'Extract the whole update PKG again.',
        'ready': 'Ready: {title} · {id} · version {ver}',
        'ready_update': 'Ready: {title} · {id} · version {ver} (with update)',
        'fov': 'Field of view (FOV)',
        'fov_help': "Percent of the game's original field of view (100% = as on PS4). "
                    'Aiming zoom widens in the same proportion.',
        'tools': 'Folders and maintenance',
        'open_saves': 'Saved games', 'open_shots': 'Screenshots', 'open_logs': 'Logs',
        'clear_cache': 'Clear cache',
        'cache_size': 'Cache: {size}. It is rebuilt while playing (the first start and new areas take longer).',
        'clear_confirm': 'The shader cache and the prepared game image ({size}) will be deleted.\n'
                         'Your saved games are kept. Continue?',
        'cleared': 'Cache cleared.',
        'busy_running': 'Close the game first.',
        'webview_needed': 'The launcher window could not open.\n\n{reason}\n\nInstall Microsoft\'s "Edge '
                          'WebView2 Runtime" ({url}) and open OWL again. The game itself does not need it.',
        'webview_blank': 'The window stayed blank; next time it is drawn without the GPU. Open OWL again.',
        'display_mode': 'Display mode', 'mode_windowed': 'Windowed', 'mode_borderless': 'Borderless window',
        'mode_fullscreen': 'Fullscreen',
        'window_size': 'Window size',
        'window_size_help': 'Windowed mode only. The game image is scaled to the window.',
        'render_res': 'Render resolution', 'res_native': '1080p (as on PS4)',
        'ultrawide': 'Ultrawide (beta)', 'ultrawide_off': 'Off (16:9)',
        'ultrawide_help': 'For 21:9 or 32:9 monitors: the picture fills the screen and shows more at the sides '
                          '(Hor+), with the HUD, menus and videos in the middle at 16:9. Uses the upscaler (FSR, DLSS or '
                          'XeSS: Upscaling → Method); replaces the render resolution. The scene is drawn with up '
                          'to 1080 lines and the upscaler takes it to the output. Applied at start.',
        'render_res_help': 'Higher = sharper, more GPU and VRAM. Applied at start. 720p is for low-end graphics '
                           'cards: the game itself draws at 1280 × 720 (less VRAM, softer picture, no frame '
                           'generation).',
        'res_720p': '720p (1280 × 720, low-end GPUs)',
        'fps_limit': 'Frame rate limit', 'base_fps': 'Base frame rate', 'vsync': 'VSync (vertical sync)',
        'fps_unlimited': 'Unlimited (experimental)', 
        'fps_limit_help': '120 / 144 / 240 / unlimited: experimental. On a 60 Hz monitor, no VSync.',
        'frame_gen': 'Frame generation', 'frame_gen_off': 'Off',
        'frame_gen_fsr3': 'AMD FSR 3.1', 'frame_gen_dlss': 'NVIDIA DLSS (RTX 40/50)',
        'frame_gen_help': 'Experimental. Makes up a frame between each pair of the game\'s frames: almost twice '
                          'the FPS on screen, with a little more latency. Best when the game already runs at 40 '
                          'FPS or more. FSR 3.1 works on any card; DLSS on RTX 40/50 only (others get FSR 3.1). '
                          'On a 60 Hz monitor turn VSync off.',
        'vsync_help': 'Prevents tearing. Off: slightly lower latency.',
        'present_mode': 'Present mode',
        'present_modes': ['Auto', 'VSync (FIFO)', 'Mailbox', 'Immediate'],
        'present_mode_help': 'How frames reach the screen. Auto: as the VSync option says. VSync (FIFO): no tearing, '
                             'waits for the monitor. Mailbox: no tearing, less delay. Immediate: least delay, can tear '
                             '(the usual pick with G-Sync / FreeSync and a frame limit below the refresh rate). Other '
                             'than Auto, VSync is not used. A mode your display does not offer gives way to the closest '
                             'one.',
        'frame_pacer': 'Even frame pacing', 'frame_pacer_help': 'Less judder; adds a little delay.',
        'fast_loading': 'Fast loading', 'fast_loading_help': 'No frame limit on loading screens.',
        'anisotropy': 'Anisotropic filtering', 'aniso_game': 'Game default',
        'mip_bias': 'Distant texture sharpness', 'mip_game': 'Game default',
        'mip_sharper': 'sharper', 'mip_softer': 'softer',
        'mip_bias_help': 'Sharper: more distant detail, a bit of shimmer. Softer: the opposite.',
        'lod_distance': 'Detail distance (LOD)',
        'lod_labels': ['50% (faster)', '75%', '100% (as on PS4)', '150%', '200%', '300% (less pop-in)'],
        'lod_distance_help': 'How far characters and objects keep their detailed version. Higher: less '
                             'pop-in, more GPU and CPU load. Can be changed in game (Insert).',
        'shadow_quality': 'Shadow quality (experimental)',
        'shadow_labels': ['Standard (1536, as on PS4)', 'High (2048)', 'Ultra (3072)', 'Max (4096)'],
        'shadow_quality_help': 'Bigger sun shadow maps: sharper shadow edges. Extra video memory: High about '
                               '14 MB, Ultra about 54 MB, Max about 110 MB, and more GPU work for shadows. '
                               'Experimental: if shadows look shifted or go missing, go back to Standard. With '
                               '4 GB or less (or Low VRAM mode) it stays Standard; with 6 GB, Ultra at most. '
                               'Applied at start.',
        'sharpen': 'Sharpening', 'show_fps': 'Show FPS on screen',
        'fsr1': 'FSR 1 upscaling',
        'fsr1_help': 'For screens above 1080p (1440p, 4K): sharper than plain stretching. No change at 1080p.',
        'graphics_note': 'In game, Insert opens the port menu (on a controller: Select + Start together).',
        'effects_help': 'Applied when the game starts; camera shake also changes at once from the in-game menu (Insert). Weapon recoil stays.',
        'motion_blur': 'Motion blur', 'depth_of_field': 'Depth of field',
        'bloom': 'Bloom (glow around lights)', 'film_grain': 'Film grain',
        'camera_shake': 'Camera shake', 'camera_shake_help': 'Explosions, hits. Weapon recoil stays.',
        'press_key': 'Press a key…', 'reset_defaults': 'Defaults',
        'controls_help': 'Click a key, then press a key, a mouse button or the wheel (Esc cancels). Move: WASD. Camera: mouse. D-pad: arrow keys.\n'
                         'Touchpad (OWL drone): hold Delete and drag the mouse. Tab / Backspace: left / right '
                         'touchpad click.',
        'controller_help': 'The controller button that acts as each PS4 button. Triggers and sticks are fixed.',
        'light_strip': 'Light strip', 'light_strip_color': 'Light strip colour',
        'light_strip_modes': ['Game colours', 'Custom colour', 'Off'],
        'light_strip_help': 'DualSense and DualShock 4. Game colours: what the game sends. Custom colour: always '
                            'yours. Off: dark. Also in the in-game menu (Insert → Controller).',
        'light_strip_presets': ['Helghast red', 'VSA blue', 'White'],
        # OWL, DualSense (src/runtime_pad_ds5.c).
        'sec_dualsense': 'DualSense',
        'adaptive_triggers': 'Adaptive triggers',
        'adaptive_trigger_levels': ['Off', 'Light', 'Medium', 'Strong'],
        'adaptive_trigger_style': 'Trigger feel',
        'adaptive_trigger_styles': ['Even (every weapon)', 'Per weapon', 'Per weapon model'],
        'player_lights': 'Player lights',
        'player_lights_modes': ['Player number', 'Ammo', 'Health'],
        # The callout at the top of the DualSense section (the Spanish one says the same). Only what is
        # built. The in-game OWL tab says the same in English: gpu/shim/gow3_ds5_callout.h.
        'dualsense_callout': "OWL's DualSense features: adaptive triggers (set below, also per weapon), light bar by "
                             'health, player lights and touchpad swipes. They work when Steam Input is OFF for this '
                             'game: in Steam, right-click the game > Properties > Controller > Disable Steam Input '
                             '(same for a non-Steam shortcut). With Steam Input ON the game only sees a normal Xbox pad.',
        'dualsense_help': 'For a DualSense, wired or Bluetooth. Adaptive triggers add resistance to L2 and R2; they stay '
                          'off until you turn them on. Trigger feel: "Even" feels the same with every gun; "Per weapon" '
                          'makes R2 feel like the gun in your hands (a click for single shots, a firm pull for shotguns '
                          'and launchers, a buzz while an automatic fires) and gives L2 a light pull when you aim. It '
                          'picks up a new gun after its first shot. "Per weapon model" goes one step further: each gun '
                          'gets its own setting (the revolver, the minigun, the LSR44\'s charged shot...), and you can '
                          'change it while you play in user\\dualsense-triggers.ini. Player lights (the little lights under the touchpad) '
                          'can show your magazine or your health: all five lit = full. These only change how the '
                          'controller feels and lights up, never the game. You can also change them while playing '
                          '(Insert → Controller).',
        'vibration': 'Vibration',
        'dead_zone': 'Stick dead zone', 'pad_speaker': 'Controller speaker',
        'pad_look': 'OWL stick aiming',
        'pad_look_help': 'The right stick turns in step with how far you push it, like the mouse. Off: the game\'s '
                         'own curve, slow until the stick reaches its edge.',
        'pad_look_sens': 'Stick sensitivity', 'pad_look_curve': 'Stick response curve',
        'pad_look_curve_help': '10: linear. Higher: finer aim near the centre, faster at the edge. 16 by default.',
        'look_ramp': 'Turn smoothing', 'aim_assist': 'Aim assist',
        'ads_sens': 'Aim-down-sights sensitivity', 'sprint_turn': 'Sprint turn speed',
        'mouse_look_ramp_help': 'The game eases every turn in, like a thumbstick, so quick flicks turn less. '
                                'Off (default): the view follows the mouse 1:1.',
        'mouse_aim_assist_help': 'The game slows the view and follows enemies near the crosshair. Off by default '
                                 'for the mouse.',
        'pad_record': 'Record my buttons and sticks (to replay a crash)',
        'pad_record_help': 'Saves on your PC, next to each session\'s log, which buttons and sticks you used '
                           '(numbers only: no names, folders or accounts). The last 5 sessions are kept. It is '
                           'never sent: you can add it to the support file yourself, and a helper can replay your '
                           'route to find the crash.',
        'pad_look_ramp_help': 'The game eases every turn in. On (default): as on PS4. Off: the view answers the '
                              'stick at once.',
        'pad_aim_assist_help': 'The game slows the view and follows enemies near the crosshair. On by default for '
                               'the controller.',
        'sprint_turn_help': '100%: the game\'s own, slower turns while sprinting.',
        'quick_menu': 'Hold Select/Share: quick menu', 'quick_menu_hint': 'Tips at startup',
        'owl_menu': 'OWL tab in the game\'s Options',
        'owl_menu_help': 'Adds an OWL tab to the game\'s own Options (main menu and pause menu): the settings '
                         'of this launcher that can change in game, grouped as here, and Check my setup, with '
                         'the controller or the keyboard. Applies the next time the game starts.',
        'third_person': 'Third-person camera (experimental)',
        'third_person_help': 'Shows Lucas from over his shoulder instead of through his eyes. Aiming down the '
                             'sights, cutscenes and the free camera go back to first person. The camera does not '
                             'stop at walls, so in tight spaces you may see through them. Applies the next time '
                             'the game starts.',
        'trophy_popups': 'Trophy pop-ups',
        'menu_combo': 'Buttons that open the port menu',
        'menu_combos': ['Share + Options (Select + Start)', 'Also L3 + R3', 'Also R3 + L2', 'None (Insert only)'],
        'pad_swipes': 'Swipes for pads without a touchpad (OWL commands)',
        'pad_swipes_modes': ['Off', 'L1 + D-pad', 'R1 + D-pad', 'L3 + D-pad'],
        'pad_swipes_help': 'For Xbox, Switch Pro and other pads without a touchpad, and for the keyboard: hold the chosen '
                           'button and press a D-pad direction to swipe that way, as on the touchpad (the OWL\'s commands). '
                           'Keyboard: Left Shift + arrow keys. The default is L3 (left stick click): L1 recalls the OWL when it is out, so it does not work for commands. DualSense and DualShock 4 do not change. If you set your own swipe '
                           'buttons above, those are used instead.',
        'quick_menu_help': 'Holding it about a second opens Resume / Settings / Exit game from the controller; '
                           'a short press still works as usual (touchpad). Tips: a short note at startup on '
                           'using the OWL drone with the keyboard (Delete + mouse) and the quick menu.',
        'pad_extra_help': 'Dead zone: raise it if the camera or character moves on its own (worn stick). '
                          'Controller speaker: sounds the PS4 sends to the controller speaker; here they '
                          'play on your speakers (0% = off).',
        'prompt_style': 'In-game button icons',
        'prompt_styles': ['Automatic (last device and controller type)', 'Keyboard and mouse', 'PS4', 'Xbox',
                          'DualSense (PS5)', 'Nintendo (A/B and X/Y swapped)', 'Steam (Deck / Steam Controller)'],
        'prompt_style_help': 'Game prompts show the bound key (or the mouse), or your controller\'s buttons, '
                             'instead of the PS4 button. On automatic: DualShock 4 shows PS4, DualSense PS5, '
                             'Nintendo controllers their letters (A on the right, B at the bottom), Steam Deck and '
                             'Steam Controller their own buttons, Xbox and any other one Xbox. Sticks keep their PS4 icons.',
        'mouse_look': 'Aim with the mouse',
        'mouse_look_help': "The mouse moves the camera 1:1, without a stick's dead zone or limit (recommended "
                           'sensitivity: about 1); left click fires (R2), right click aims (L2). Fast turns '
                           "raises the game's turn speed limit while the mouse moves (x6 by default). "
                           'Left Alt frees the cursor.',
        'mouse_sens': 'Sensitivity', 'mouse_invert': 'Invert Y axis', 'mouse_turn': 'Fast turns',
        'advanced_help': 'Only if something looks wrong or the game misbehaves. When in doubt, leave it as it is.',
        'async_shaders': 'Compile new shaders in the background',
        'async_help': 'Fewer stutters in new areas; an object may appear a moment later.',
        'stale_readback': 'GPU readbacks without waiting',
        'stale_help': 'More FPS. Turn it off if lighting or objects look wrong.',
        'deferred_readback': 'Deferred GPU readbacks',
        'deferred_help': 'Fewer waits. Turn it off if textures or shadows look wrong.',
        'upscale_quality': 'Upscaling quality',
        'uq_full': 'Full resolution (DLAA, sharpest)', 'uq_native': 'Native (1080p scene)', 'uq_quality': 'Quality', 'uq_balanced': 'Balanced',
        'uq_performance': 'Performance', 'uq_ultra': 'Ultra performance',
        'upscale_quality_help': 'With an upscaler (FSR, DLSS or XeSS: Upscaling → Method) or frame generation: '
                                'the 3D scene renders smaller and the upscaler rebuilds it; HUD, menus and videos stay sharp. '
                                'More FPS when your graphics card is the limit (modest GPU, 1440p/4K); no gain '
                                'when the CPU is. Native: the scene at 1080p. Full resolution: the scene at the '
                                'output size (true 4K at 4K), the upscaler only smooths edges; sharpest and heaviest.',
        'graphics_preset': 'Graphics preset',
        'graphics_preset_help': 'Auto picks one for your graphics card ({gpu}). Changing one of its options makes it Custom.',
        'gp_labels': ['Auto', 'Low', 'Medium', 'High', 'Ultra', 'Custom'],
        'res_method': 'Resolution method',
        'res_method_upscale': 'AMD FSR 3.1 (recommended)',
        'res_method_dlss': 'NVIDIA DLSS (RTX only)',
        'res_method_fsr4': 'AMD FSR 4 (best quality)',
        'texpack_build': 'AI texture pack',
        'texpack_help': 'Builds an AI-upscaled texture pack from your own game files (no game art is downloaded). '
                        'Quick: small colour textures, up to 2K. Balanced: every colour texture, up to 4K. Best: '
                        'also surface bumps and materials (resized without AI so lighting stays right). Downloads '
                        'texconv (1 MB) and Real-ESRGAN (45 MB) once. Takes hours depending on the graphics card; '
                        'you can stop and carry on later. When done it is turned on in Image > Textures in the '
                        'in-game menu.',
        'texpack_quick': 'Quick', 'texpack_balanced': 'Balanced', 'texpack_best': 'Best',
        'texpack_suggested': '{preset} (suggested for your graphics card)',
        'texpack_about_min': '{preset}, about {minutes} min on this graphics card',
        'texpack_about_h': '{preset}, about {hours} h on this graphics card',
        'texpack_start': 'Build', 'texpack_stop': 'Stop',
        'texpack_none': 'No pack yet', 'texpack_unfinished': ' (unfinished)', 'texpack_have': 'Built: {packs}',
        'texpack_dl_texconv': 'Downloading texconv… {percent}%',
        'texpack_dl_upscaler': 'Downloading Real-ESRGAN… {percent}%',
        'texpack_extracting': 'Reading the game textures… {done}/{total} files',
        'texpack_building': 'Upscaling textures… {done}/{total} ({eta} left)',
        'texpack_done': 'Done: "{name}", turned on in the game',
        'texpack_stopped': 'Stopped: press Build to carry on where it stopped',
        'texpack_failed': 'Failed: {error}',
        'texpack_close_game': 'Close the game before building the pack',
        'fsr4_files': 'FSR 4 files',
        'fsr4_ready': 'Installed',
        'fsr4_missing': 'Not installed (about 30 MB)',
        'fsr4_download': 'Download',
        'fsr4_downloading': 'Downloading… {done}/{total}',
        'fsr4_failed': 'Download failed: {error}',
        'fsr4_help': "FSR 4 uses AMD's AI model (INT8): sharper and steadier than FSR 3.1, a bit heavier. Runs on "
                     'cards with Vulkan 1.3 and 8-bit integer dot product (RTX 20 or newer, Radeon RX '
                     '6000/7000/9000, Arc). The files come from FireBurn/Q2RTX on GitHub (built from AMD’s '
                     'MIT-licensed FidelityFX source). Without them or on other cards it uses FSR 3.1.',
        'ffx_files': "AMD's SDK files (FSR 4.1.2)",
        'ffx_ready': 'Installed and checked',
        'ffx_missing': 'Not installed (about {mb} MB)',
        'ffx_bad': 'Damaged or a different version: download them again',
        'ffx_download': 'Download',
        'ffx_downloading': 'Downloading… {done}/{total}',
        'ffx_failed': 'Download failed: {error}',
        'ffx_help': "EXPERIMENTAL, NOT TESTED ON A GRAPHICS CARD YET: FSR 4.1.2 through AMD's own signed DLLs "
                    "(FidelityFX SDK 2.4.0, from AMD on GitHub, unchanged, with AMD's licence beside them). Meant for "
                    'Radeon RX 6000/7000/9000 with a recent AMD driver. Without the DLLs, without FSR 4 for your card, '
                    'or if it fails, the game uses FSR 4 (v07) or FSR 3.1 as today and the log says why.',
        'res_method_help': 'Only matters above 1080p. FSR 3.1 (recommended): the game renders at 1080p and FSR '
                           'takes the image to the chosen resolution, with sharp HUD, menus and videos. DLSS: the '
                           'same with NVIDIA DLSS (GeForce RTX; other cards get FSR 3.1). XeSS: Intel\'s upscaler, made for '
                           'Intel Arc and running on other recent cards too; Auto does not pick it (not tested on Arc), '
                           'and without Intel\'s libxess.dll the game uses FSR 3.1. FSR 4.1.2 is experimental and untested. '
                           'For the scene at the full resolution, pick Quality: Full resolution (DLAA).',
        'draw_pipe': 'Parallel drawing (2 GPU threads)',
        'nowait_writes': 'Game copies without waiting for the GPU',
        'fast_locks': 'Fast synchronization between game threads',
        'perf_help': 'More FPS and higher GPU usage. If you see graphics errors or the game closes, '
                     'turn them off one at a time to compare and tell us in an issue.',
        'smart_pending': 'Skip draws while their shader compiles',
        'smart_pending_help': 'Almost no stutter the first time you play a level. Turn it off if objects, lights '
                              'or shadows go missing or flicker when you reach new areas: the game then waits '
                              'for every shader (more stutter, always a complete picture).',
        'precompile': 'Precompile shaders at startup',
        'precompile_help': 'Prepares every shader in the cache (what you already played) before the game: '
                           'less stutter when you return to those areas, but a longer start and more memory. '
                           'It does not help in areas you never played.',
        'frames_queued': 'Frames queued', 'queued_1': '1 (lowest latency)', 'queued_2': '2', 'queued_0': 'Unlimited',
        'reset_all': 'Restore all options',
        'update_available': 'New version {version} available', 'update_now': 'Update now',
        'update_notes': "What's new", 'update_later': 'Later',
        'update_confirm': 'Version {version} ({size}) will be downloaded and the launcher will restart.\n'
                          'Your saves, settings and cache (user folder) are kept.\n\nUpdate now?',
        'update_downloading': 'Downloading update… {percent} %',
        'update_unpacking': 'Preparing update…',
        'update_unpacking_unchecked': 'Preparing update… (this release lists no checksum: only the size of the '
                                      'download was checked)',
        'update_failed': 'The update failed: {error}\n\nYou can download it by hand from GitHub.',
        'update_bad_sum': 'the downloaded file is not the one GitHub lists for this version (its SHA-256 checksum '
                          'does not match). It was deleted, nothing was installed and your current version stays '
                          'as it is',
        'update_none': 'You have the latest version ({version}).',
        'update_check_failed': 'Could not check for updates: {error}',
        'update_close_game': 'Close the game before updating.',
        'update_previous_failed': 'The last update could not be applied. Try again or download it from GitHub.',
        'check_updates': 'Check for updates at startup', 'check_updates_now': 'Check for updates',
        'discord_rpc': 'Show on Discord that you are playing',
        'reshade': 'ReShade',
        'reshade_help': 'Install it with the ReShade installer on bin\\KillzoneShadowFall.exe (not on the '
                        'launcher) and choose Vulkan. With upscaling, effects that use depth may not line up; if '
                        'frame generation fails with ReShade, turn it off.',
        'reshade_found': 'Status: installed in bin.', 'reshade_missing': 'Status: not installed.',
        'open_bin': 'Open bin folder',
        'shortcut': 'Desktop shortcut',
        'shortcut_help': 'Starts the game directly, without the launcher, with the saved options.',
        'shortcut_create': 'Create', 'shortcut_done': 'Shortcut created on the desktop.',
        'shortcut_failed': 'The shortcut could not be created: {error}',
        'game_language': 'Game language',
        'game_language_auto': "Automatic (Windows' language when the game has it)",
        'music_volume': 'Music', 'music_volume_help': 'Below 100%, replaces the game\'s own music volume (its menu stops at 50%). 0% mutes the music. Also in the in-game menu (Insert).',
        'sound_output': 'Sound output', 'sound_outputs': ['Auto', 'Stereo', '7.1 surround'],
        'sound_output_help': 'Auto: all channels to surround speakers, else stereo. 7.1 surround: for spatial sound on headphones. Turn on Windows Sonic, Dolby Atmos or DTS Headphone:X in Windows\' sound settings first (without it, stereo). Also in the in-game menu (Insert).',
        'game_language_help': 'Texts and voices. Only the languages your copy of the game has are listed; '
                              'each region has its own (the US release: English and French).',
        'discord_rpc_help': 'Discord shows "Killzone Shadow Fall" and the time played on your profile (Discord '
                            'must be open).',
        'updates': 'Updates',
        'reset_all_confirm': 'Set every graphics, advanced and control option back to its default?',
        'language': 'Language',
        'hint_exit_1': 'OWL stopped before it could start the game. Most often the game folder or its update could not '
                       'be read, or the OWL folder cannot be written. Open Check my setup: it names which one and what '
                       'to do.',
        'hint_exit_3': 'The game stopped with an error of its own: its data is damaged or incomplete, or the graphics '
                       'driver gave up. Open Check my setup; if files are missing, copy the game again to a folder with '
                       'a short path (for example C:\\Games\\KZ).',
        'hint_exit_20': 'The game asks for something OWL cannot do yet with this copy: another eboot.bin (from another '
                        'extractor) or a processor feature. Use OWL 1.4 or later and the 01.81 eboot.bin from your own '
                        'dump; Check my setup (game build facts) says which one you have.',
        'hint_exit_21': 'Windows did not have enough memory for the game. Close the browser and other programs and let '
                        'Windows manage the page file (Settings > System > About > Advanced system settings > '
                        'Advanced > Performance > Virtual memory).',
        'hint_exit_22': 'The game detected corrupted memory (code 22): usually a damaged game copy, or RAM with an '
                        'unstable overclock. Copy the game again and remove the overclock.',
        'hint_exit_23': 'The game used something OWL does not support yet (code 23). Try the 01.81 eboot.bin and OWL 1.4 '
                        'or later; if it always happens at the same point, report it in an issue.',
        'exit_footer': '(Exit code {code}.) If it still fails, press "Copy summary" and paste it in a GitHub issue, or '
                       '"Create support file" and attach the zip.',
        'game_ended': 'The game closed with an error (code {code}).\n\nOpen the logs folder to see what happened?',
        'hint_memory': 'Windows could not give the game enough memory (error 1450). Turn on Windows\' '
                       'automatically managed page file, close other programs, then try again.\n\n'
                       'Step by step, clicks only: Settings > System > About > Advanced system settings > '
                       'Advanced tab > Performance: Settings > Advanced tab > Virtual memory: Change > tick '
                       '"Automatically manage paging file size for all drives" > OK and restart the PC. Also '
                       'leave some free space on drive C:.',
        'hint_memory_run': 'Windows refused the game more memory while you were playing, and the game had nothing '
                           'left to give back. Lower "Render resolution" (Graphics) or choose a smaller texture '
                           'pack, close other programs, then try again.\n\n'
                           'It also helps to let Windows manage the page file. Step by step, clicks only: Settings > '
                           'System > About > Advanced system settings > Advanced tab > Performance: Settings > '
                           'Advanced tab > Virtual memory: Change > tick "Automatically manage paging file size for '
                           'all drives" > OK and restart the PC. Also leave some free space on drive C:.',
        'open_logs_q': 'Open the logs folder to see what happened?',
        'hint_vram': 'The graphics card ran out of memory (VRAM). Lower the resolution, turn off frame '
                     'generation and use an upscaler in Performance mode.',
        'hint_device_lost': 'The graphics driver reset the GPU (device lost). Update the driver; if it '
                            'keeps happening, turn off frame generation and FSR 4/DLSS.',
        'hint_game_fatal': 'The game stopped with this error: {message}',
        'hint_language_fatal': 'The game cannot use the {language} files of this copy (this happens with some '
                               'European copies). OWL sets that language aside and, at the next start, uses another '
                               'language of your copy if it has one (Advanced → Game language).',
        'hint_data_file': 'A game file is missing or damaged. Extract the game (and its update) again into a '
                          'short folder such as C:\\Games\\KZ: some extractors skip files with long names. If your '
                          'copy is from another region, choose its language in Advanced → Game language.',
        'hint_gpu_assert': 'A renderer check failed. If it happens again at the same place, report it '
                           'on GitHub with both log files.',
        'hint_pipeline_driver': 'The graphics driver rejected every shader (pipeline) the game asked for, so '
                                'nothing could be drawn. Update the graphics driver or reinstall it cleanly, '
                                'restart the PC and try again. If it still happens, report it on GitHub with both '
                                'log files: they name the driver and the pipeline.',
        'hint_game_file': 'File on disk: {file}',
        'hint_version': 'This OWL build is for the US 01.81 version (CUSA00190); the EU version CUSA00002 is not '
                        'confirmed (your copy: {copy}). Please send the support file (Logs button): it names the '
                        'game file that differs.',
        'hint_dlcldr': 'The eboot.bin in this folder is not the 01.81 one OWL was made for (it is the kind some PKG '
                       'extractors leave, which asks for dlcldr.prx), and the game closed with error 20. Update to '
                       'OWL 1.4 or later (it starts this build) or use the 01.81 eboot.bin from your own dump '
                       '(right-click > Properties: 30,105,638 bytes). If it still fails, press "Copy summary" in '
                       'Check my setup and paste it in an issue: it has the sizes and hashes, and no file is sent.',
        'hint_view_links': 'OWL could not read the game and its update through links in its folder. Simplest fix: '
                           'merge the update into the game folder (copy its files over the game\'s, accepting '
                           'replace) and leave the update field empty; or move the OWL folder and the game folder '
                           'to the same NTFS drive, on a short path such as C:\\Games\\KZ.',
        'hint_view_network': 'The game or its update is on a network share, and Windows cannot link a network folder '
                             'to OWL without Developer Mode, so OWL could not combine them. Easiest: turn on Developer '
                             'Mode (Windows Settings > System > For developers > Developer Mode) and press Play again. Or '
                             'copy the game folder and the update folder to a drive in this PC (for example C:\\Games\\KZ) '
                             'and choose those; or copy the update\'s files over the game\'s in one folder on this PC and '
                             'leave the update field empty.',
        'view_links_detail': 'First file that could not be read: {file}\nGame: {game}\nUpdate: {update}\nOWL: {out}',
        'hint_unreadable_view': 'OWL could not read {file}: Windows says "{reason}" (code {code}). It is a file of the '
                                'combined game + update folder OWL builds inside its own folder, so a link or copy of it '
                                'cannot be read. Try, in this order: 1) merge the update into the game folder (copy its '
                                'files over the game\'s, accepting replace) and leave the update field empty; 2) move the '
                                'game, the update and OWL to the same NTFS drive with short folder names (for example '
                                'C:\\Games\\KZ); 3) if they are in OneDrive or another cloud folder: right-click the folder > '
                                'Always keep on this device; 4) allow OWL\'s folder in your antivirus. If it still fails, '
                                'report it on GitHub with this message, a screenshot of "Check my setup" and the full '
                                'addresses of the folders.',
        'hint_unreadable': 'OWL could not read {file}: Windows says "{reason}" (code {code}). Check that the file '
                           'exists, is not 0 bytes and is not only in the cloud (OneDrive: Always keep on this device), '
                           'that your antivirus allows the folder and that no other program is using it. "Check my '
                           'setup" lists missing files.',
        'cant_start': 'The game could not start:\n{error}',
        'wait_previous': 'Waiting for the previous game to finish closing (the graphics card is giving its memory back)…',
        'fix_folder': 'Choose a valid game folder first (Home).',
        'footer_hint': 'Native Windows port · uses your own dump',
        'donate': 'Support with PayPal',
        'bug_report': 'Make bug report', 'benchmark': 'Benchmark',
        'bug_report_done': 'Report created: {name}\n\nIt holds the logs and options of the last session, without '
                           'your Windows user name or PC name. Check it, then attach it to your report on GitHub.'
                           '\n\nOpen the GitHub page?',
        'bug_report_failed': 'The report could not be created:\n{error}',
        'bench_session': 'Session of {date}', 'bench_avg': 'Average FPS',
        'bench_low1': '1% low (typical 5 s window)', 'bench_low1_worst': '1% low (worst 5 s window)',
        'bench_low01': '0.1% low', 'bench_low01_na': 'Not available: the game only logs 5 s summaries',
        'bench_note': '{time} measured, {frames} frames. Menus and loading screens included; with frame '
                      'generation the generated frames count too. The 1% lows are worked out per 5 s stretch: the '
                      'typical one leaves one-off stutter out and can be above the average.',
        'bench_older': 'The last session has no FPS data: this is the newest one that does.',
        'bench_none': 'No FPS data yet. Turn on "Show FPS", play for at least a minute and come back.',
        'bench_copy': 'Copy as text', 'bench_copied': 'Results copied',
    },
}
for _lang, _texts in kzsf_dlc.TEXTS.items():
    TEXTS[_lang].update(_texts)
for _lang, _texts in kzsf_trophy.TEXTS.items():
    TEXTS[_lang].update(_texts)
LANG = 'es'


def crash_hint(run_dir):
    """A likely cause of a crash from the run's errors.log, as a sentence for the player, or ''."""
    try:
        text = (Path(run_dir) / 'errors.log').read_text(encoding='utf-8', errors='replace')[-200000:]
    except OSError:
        return ''
    # Which copy of the game this is, when it is not the US 01.81 one (probe.c and the runtime print it).
    version = version_hint(text)
    # The game's own fatal error message (probe.c prints it from Killzone's error handler).
    lines = text.splitlines()
    for index, line in enumerate(lines):
        if line.startswith('Game fatal error: '):
            message = line[len('Game fatal error: '):].strip()[:300]
            hint = tr('hint_game_fatal', message=message)
            following = lines[index + 1] if index + 1 < len(lines) else ''
            if following.startswith('  game file: '):
                hint += '\n' + tr('hint_game_file', file=following[len('  game file: '):].strip()[:400])
            if 'cache:lumps' in message or 'data file' in message:
                folder = language_of_message(message)
                hint += '\n\n' + (tr('hint_language_fatal', language=language_name(folder)) if folder
                                   else tr('hint_data_file'))
            return hint + (f'\n\n{version}' if version else '')
    unreadable = unreadable_file(text)
    if unreadable:
        file, reason, code = unreadable
        return tr('hint_unreadable_view' if is_view_path(file) else 'hint_unreadable', file=file, reason=reason, code=code)
    checks = (
        ('hint_memory_run', ('Runtime: out of memory',)),  # vk_host_memory.cpp: memory refused in play
        ('hint_memory', ('of guest memory', 'page file large enough')),
        ('hint_vram', ('ErrorOutOfDeviceMemory', 'OutOfDeviceMemory', 'out of video memory')),
        ('hint_device_lost', ('ErrorDeviceLost', 'DeviceLost', 'Device lost')),
        ('hint_pipeline_driver', ('the GPU driver could not create any of the',)),
        ('hint_gpu_assert', ('GPU library assertion failed',)),
        ('hint_view_network', ('is on a network share',)),
        ('hint_view_links', ('cannot be read through links', 'cannot be combined: Windows could not make the link')),
    )
    for key, needles in checks:
        if any(needle in text for needle in needles):
            return tr(key) + view_links_detail(text, key)
    # The runtime's own "unsupported import" stop goes to game.log, not errors.log.
    try:
        log = (Path(run_dir) / 'game.log').read_text(encoding='utf-8', errors='replace')[-100000:]
    except OSError:
        log = ''
    if 'first unsupported PS4 import' in log and '#dlcldr' in log:
        return tr('hint_dlcldr')
    return version or version_hint(log)


def version_hint(text):
    """tr('hint_version') when a log says the copy is not the US 01.81 one ("Game version: ..." from
    probe.c, "Runtime: game version: ..." from the runtime), else ''."""
    for line in text.splitlines():
        for prefix in ('Game version: ', 'Runtime: game version: '):
            if line.startswith(prefix) and '(this copy: ' in line:
                copy = line.split('(this copy: ', 1)[1].rstrip(')').strip()[:80]
                return tr('hint_version', copy=copy)
    return ''


UNREADABLE_LINE = re.compile(r'''prepare failed: \[(?:Errno|WinError) (\d+)\] (.*?): (['"])(.+)\3\s*$''', re.M)
VIEW_LINKS_LINE = re.compile(r'(?:cannot be read through links in the OWL folder|cannot be combined: Windows could '
                             r'not make the link) (.*?)\.(?: In the OWL folder .*?\.)? Game folder: (.*?); update '
                             r'folder: (.*?); OWL folder: (.*?)\. Drives')


def unreadable_file(text):
    """(file, reason, code) from errors.log's "prepare failed: [Errno 22] Invalid argument: 'file'" line (the
    last one), or None. The file is shown as a person reads it (the log writes it as a Python string)."""
    found = UNREADABLE_LINE.findall(text)
    if not found:
        return None
    code, reason, _, file = found[-1]
    return file.replace('\\\\', '\\'), reason.strip(), code


def is_view_path(file):
    """Whether a file lies in the combined game + update folder (OWL's out\\gu-xxxx)."""
    return re.search(r'[\\/]out[\\/]gu-[^\\/]+[\\/]', file) is not None


def view_links_detail(text, key):
    """The folders and the first unreadable file named by run.py's "cannot be read through links" line."""
    if key not in ('hint_view_links', 'hint_view_network'):
        return ''
    found = VIEW_LINKS_LINE.findall(text)
    if not found:
        return ''
    file, game, update, out = found[-1]
    return '\n\n' + tr('view_links_detail', file=file, game=game, update=update, out=out)


def game_ended_text(code, run_dir, help=False):
    """The crash message with a hint at its likely cause. help: the launcher window, which has the Copy summary and
    Create support file buttons: then the cause comes first (the log's own, else one sentence for the exit code)
    and the code is only a footnote."""
    hint = crash_hint(run_dir) if run_dir else ''
    # The game's own clean stops (runtime_memory.c, vk_host_memory.cpp): no "error code" wording.
    if code == 21 and hint in (tr('hint_memory'), tr('hint_memory_run')):
        return hint + '\n\n' + tr('open_logs_q') if not help else hint + '\n\n' + tr('exit_footer', code=code)
    if help:
        hint = hint or (tr(f'hint_exit_{code}') if f'hint_exit_{code}' in TEXTS['en'] else '')
        if hint:
            return hint + '\n\n' + tr('exit_footer', code=code)
        return tr('game_ended', code=code) + '\n\n' + tr('exit_footer', code=code)
    return tr('game_ended', code=code) + (f'\n\n{hint}' if hint else '')


def tr(key, **values):
    text = TEXTS.get(LANG, TEXTS['en']).get(key) or TEXTS['en'].get(key, key)
    return text.format(**values) if values else text


def windows_language():
    if WINDOWS:
        try:
            return 'es' if (ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3ff) == 0x0a else 'en'
        except (AttributeError, OSError):
            pass
    return 'es' if os.environ.get('LANG', '').startswith('es') else 'en'


# ---------------------------------------------------------------------------------------------
# Command line roles of the frozen executable.

def attach_stdio():
    """A windowed executable starts without sys.stdout; inherited handles (log files) still exist."""
    if not WINDOWS:
        return
    import msvcrt
    for name, std in (('stdout', -11), ('stderr', -12)):
        if getattr(sys, name) is not None:
            continue
        stream = None
        handle = ctypes.windll.kernel32.GetStdHandle(std)
        if handle and handle != ctypes.c_void_p(-1).value:
            try:
                stream = open(msvcrt.open_osfhandle(handle, os.O_WRONLY), 'w', encoding='utf-8',
                              errors='replace', buffering=1)
            except OSError:
                stream = None
        setattr(sys, name, stream or open(os.devnull, 'w'))
    # A pipe from the parent (the multiplayer room bridge reads "stop" from it).
    if sys.stdin is None:
        handle = ctypes.windll.kernel32.GetStdHandle(-10)
        stream = None
        if handle and handle != ctypes.c_void_p(-1).value:
            try:
                stream = open(msvcrt.open_osfhandle(handle, os.O_RDONLY), 'r', encoding='utf-8', errors='replace')
            except OSError:
                stream = None
        sys.stdin = stream or open(os.devnull)


class TeeStream:
    """Writes to several streams; one that fails does not stop the others."""
    encoding = 'utf-8'

    def __init__(self, *streams):
        self.streams = streams

    def write(self, text):
        for stream in self.streams:
            try:
                stream.write(text)
            except (OSError, ValueError):
                pass
        return len(text)

    def flush(self):
        for stream in self.streams:
            try:
                stream.flush()
            except (OSError, ValueError):
                pass

    def isatty(self):
        return False


def open_log():
    """The packaged launcher has no console: its messages (why the new window could not open,
    errors) go to user/launcher.log, for bug reports. RecompLauncher captures them too and keeps
    getting them, as UTF-8: a game folder with letters outside the Windows code page stopped the
    launcher."""
    captured = sys.stdout, sys.stderr
    if not WINDOWS:
        # Linux: kzsf.sh sends these lines to user/launcher.log when there is no terminal. Each line at once,
        # not when the launcher ends (output to a file is written in blocks otherwise).
        for stream in captured:
            try:
                stream.reconfigure(line_buffering=True)
            except (AttributeError, ValueError):
                pass
    if RECOMPLAUNCHER:
        for stream in captured:
            try:
                stream.reconfigure(encoding='utf-8', errors='replace', line_buffering=True)
            except (AttributeError, ValueError):
                pass
    if not FROZEN:
        return
    # A --run or --script child with a stream is writing to its parent's file, not to the log.
    if sys.stdout is not None and (not RECOMPLAUNCHER or sys.argv[1:2] in (['--run'], ['--script'])):
        return
    try:
        USER_DIR.mkdir(parents=True, exist_ok=True)
        log = open(USER_DIR / 'launcher.log', 'w', encoding='utf-8', buffering=1)
    except OSError:
        return
    sys.stdout, sys.stderr = (TeeStream(log, stream) if stream else log for stream in captured)
    print(f'OWL {kzsf_platform.shown_version(sys.modules[__name__])} launcher, {sys.platform}, {platform.platform()}')


def run_role(argv):
    """--run [args]: run.py; --script <file> [args]: a preparation script. Returns an exit code."""
    attach_stdio()
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding='utf-8', line_buffering=True)
        except (AttributeError, ValueError):
            pass
    if argv[0] == '--script':
        path, sys.argv = argv[1], argv[1:]
        # As python does: the script's own folder first (the multiplayer room scripts import their
        # neighbours).
        sys.path.insert(0, str(Path(path).resolve().parent))
    else:
        path = str(PORT_DIR / 'run.py')
        sys.argv = [path, *argv[1:]]
    try:
        runpy.run_path(path, run_name='__main__')
    except SystemExit as stop:
        return stop.code if isinstance(stop.code, int) else (0 if stop.code is None else 1)
    return 0


def run_command():
    return [sys.executable, '--run'] if FROZEN else [sys.executable, str(PORT_DIR / 'run.py')]


# ---------------------------------------------------------------------------------------------
# Game folder.

def read_sfo(path):
    from prepare import read_sfo as read
    return read(path)


def update_folder_root(update_dir):
    """The folder of the update that holds sce_sys/param.sfo: the chosen one, or the one folder
    inside it that does (some PKG extractors add a level, issue #70)."""
    root = Path(update_dir)
    if (root / 'sce_sys' / 'param.sfo').is_file():
        return root
    try:
        inner = [d for d in root.iterdir() if d.is_dir() and (d / 'sce_sys' / 'param.sfo').is_file()]
    except OSError:
        inner = []
    return inner[0] if len(inner) == 1 else root


# The game's language is the PS4 system language (runtime GOW3_LANGUAGE, issue #67); each one it has
# is a folder of localcachepink/lumps. A dump only holds the languages of its region (the US release:
# english and french), and asking for a missing one stops the game when the level loads.
GAME_LANGUAGES = (  # (lumps folder, PS4 language id, name in that language, Windows primary language)
    ('english', 1, 'English', 0x09), ('french', 2, 'Français', 0x0c), ('spanish', 3, 'Español', 0x0a),
    ('german', 4, 'Deutsch', 0x07), ('italian', 5, 'Italiano', 0x10), ('dutch', 6, 'Nederlands', 0x13),
    ('portuguese', 7, 'Português', 0x16), ('russian', 8, 'Русский', 0x19), ('korean', 9, '한국어', 0x12),
    ('japanese', 0, '日本語', 0x11), ('finnish', 12, 'Suomi', 0x0b), ('swedish', 13, 'Svenska', 0x1d),
    ('danish', 14, 'Dansk', 0x06), ('norwegian', 15, 'Norsk', 0x14), ('polish', 16, 'Polski', 0x15),
    ('tur', 19, 'Türkçe', 0x1f), ('arabic', 21, 'العربية', 0x01))


# The game's first speech lump (or its patch): a language folder without it stops the campaign on
# its first loading screen (the EU release, Lesca's issues #47, #53, #108).
LANGUAGE_MARKERS = ('assets_description.defaultsp_defaultsp_speech.core',
                    'assets_description.defaultsp_defaultsp_speech.core.patch')


def language_folders(game_dir, update_dir=''):
    """{language folder: whether it is complete} in localcachepink/lumps of the dump and its update:
    complete means one of them holds LANGUAGE_MARKERS in it."""
    found = {}
    for folder in (game_dir, update_dir and update_folder_root(update_dir)):
        try:
            # \\?\ form: an update folder in a deep place passes 260 characters with the lump names,
            # which read as missing while Windows' LongPathsEnabled is off (issue #24).
            lumps = Path(folder) / 'localcachepink' / 'lumps' if folder else None
            if lumps is not None and os.name == 'nt' and not str(lumps).startswith('\\\\'):
                lumps = Path('\\\\?\\' + os.path.abspath(str(lumps)))
            for d in lumps.iterdir() if lumps is not None else ():
                if d.is_dir():
                    key = d.name.casefold()
                    found[key] = found.get(key, False) or any((d / name).is_file() for name in LANGUAGE_MARKERS)
        except OSError:
            pass
    return found


def game_languages(game_dir, update_dir=''):
    """The GAME_LANGUAGES the dump (and its update) has complete folders for, in that order."""
    found = language_folders(game_dir, update_dir)
    return [entry for entry in GAME_LANGUAGES if found.get(entry[0])]


def incomplete_languages(game_dir, update_dir=''):
    """The language folders (GAME_LANGUAGES, in that order) the dump has but without LANGUAGE_MARKERS."""
    found = language_folders(game_dir, update_dir)
    return [entry[0] for entry in GAME_LANGUAGES if entry[0] in found and not found[entry[0]]]


# A language whose files the game refused (issue #28, a European copy: "Game fatal error: could not load
# the data file cache:lumps/spanish/..."): set aside, so the next start uses another language of the copy.
LANGUAGE_FATAL = re.compile(r'cache:lumps/([A-Za-z]+)/')
BAD_LANGUAGE_DAYS = 7  # a refusal older than this is not held against the language (the copy may have been replaced)


def language_of_message(message):
    """The GAME_LANGUAGES folder a game fatal error message names (cache:lumps/<folder>/...), or ''."""
    found = LANGUAGE_FATAL.search(message or '')
    folder = found.group(1).casefold() if found else ''
    return folder if any(entry[0] == folder for entry in GAME_LANGUAGES) else ''


def language_name(folder):
    return next((entry[2] for entry in GAME_LANGUAGES if entry[0] == folder), folder.title())


def refused_language(run_dir):
    """The language folder the game stopped on in this run (errors.log: Game fatal error about a data file
    under cache:lumps/<language>/), or ''."""
    try:
        text = (Path(run_dir) / 'errors.log').read_text(encoding='utf-8', errors='replace')[-200000:]
    except OSError:
        return ''
    for line in text.splitlines():
        if line.startswith('Game fatal error: '):
            return language_of_message(line)
    return ''


def note_language_crash(settings, logs_dir=None, now=None):
    """Before a start: when the newest run stopped on a file of one language folder, that language is added
    to settings['bad_languages'] (game_language_id then leaves it out). The list belongs to one game copy and
    one Game language choice; a changed folder or choice (the player trying again, maybe with files copied
    afresh) empties it, and the run it was made from never counts again (settings['bad_languages_for'] =
    [copy, choice, last run looked at]). The language folder it names, or ''."""
    key = f"{settings.get('game_dir', '')}|{settings.get('update_dir', '')}".casefold()
    choice = str(settings.get('game_language', 'auto'))
    try:
        run = sorted(p for p in Path(logs_dir or LOGS_DIR).iterdir() if p.is_dir())[-1]
        age = (now or time.time()) - (run / 'errors.log').stat().st_mtime
    except (OSError, IndexError):
        run, age = None, 0
    seen = settings.get('bad_languages_for')
    if not (isinstance(seen, list) and len(seen) == 3):  # never kept: the run before this start counts
        seen = [key, choice, '']
        settings['bad_languages'] = []
    elif seen[:2] != [key, choice]:  # another copy or choice: afresh, and the run before it does not count
        settings['bad_languages'] = []
        settings['bad_languages_for'] = [key, choice, run.name if run else '']
        return ''
    bad = settings.setdefault('bad_languages', [])
    if run is None or run.name == seen[2]:
        return ''
    settings['bad_languages_for'] = [key, choice, run.name]
    folder = refused_language(run)
    if folder and age < BAD_LANGUAGE_DAYS * 86400 and folder not in bad:
        bad.append(folder)
    return folder


def game_language_id(settings):
    """The PS4 language id for settings['game_language'] ('auto': Windows' language when the dump has
    it, else English, else the first one it has; only complete languages count, and a saved one that
    is not falls back the same way). A language the game refused (settings['bad_languages']) is left
    out while another one is left."""
    available = game_languages(settings.get('game_dir'), settings.get('update_dir'))
    if not available:
        return 1
    bad = settings.get('bad_languages') if isinstance(settings.get('bad_languages'), list) else []
    if any(entry[0] not in bad for entry in available):
        available = [entry for entry in available if entry[0] not in bad]
    chosen = settings.get('game_language', 'auto')
    for folder, ident, _, _ in available:
        if folder == chosen:
            return ident
    primary = 0
    if WINDOWS:
        try:
            primary = ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3ff
        except (AttributeError, OSError):
            pass
    else:
        code = (os.environ.get('LC_ALL') or os.environ.get('LC_MESSAGES') or os.environ.get('LANG') or '')[:2]
        primary = {'en': 0x09, 'fr': 0x0c, 'es': 0x0a, 'de': 0x07, 'it': 0x10, 'nl': 0x13, 'pt': 0x16, 'ru': 0x19,
                   'ko': 0x12, 'ja': 0x11, 'fi': 0x0b, 'sv': 0x1d, 'da': 0x06, 'nb': 0x14, 'no': 0x14, 'pl': 0x15,
                   'tr': 0x1f, 'ar': 0x01}.get(code, 0)
    for folder, ident, _, windows in available:
        if windows == primary:
            return ident
    return next((ident for folder, ident, _, _ in available if folder == 'english'), available[0][1])


def missing_streams(game_dir, update_dir=''):
    """Names of game stream files (localcachepink/streams) that are in neither folder. A dump that lost
    some (issue #1: the longest names, cut off by a copy or extraction tool at Windows' path limit)
    runs, but the game retries those files without end: slow and stuttering, textures never load.
    The list is the 01.81 release's file names (no game data)."""
    import gzip
    try:
        with gzip.open(Path(__file__).resolve().parent / 'data' / 'kz_streams_0181.txt.gz', 'rt', encoding='utf-8') as f:
            # localized.<language>.* depend on the region's languages: not checked.
            names = [line.strip() for line in f if line.strip() and not line.startswith('localized.')]
    except OSError:
        return []
    folders = []
    for folder in (game_dir, update_folder_root(update_dir) if update_dir else ''):
        if folder:
            d = os.path.abspath(os.path.join(str(folder), 'localcachepink', 'streams'))
            if os.name == 'nt' and not d.startswith('\\\\'):
                d = '\\\\?\\' + d  # long names past 260 characters
            try:
                folders.append({n.casefold() for n in os.listdir(d)})
            except OSError:
                pass
    if not folders:
        return []
    return [n for n in names if not any(n.casefold() in f for f in folders)]


def streams_warning(game_dir, update_dir):
    missing = missing_streams(game_dir, update_dir)
    return ' ' + tr('missing_streams', n=len(missing)) if missing else ''


# The 01.81 eboot of CUSA00190: its size is checked first, the hash only when the size fits.
EBOOT_0181_SIZE = 30105638
EBOOT_0181_SHA256 = '434e9ac17a2b31fd2e62e7b1f8e2df03b56ee49ca95c5685b0b74431290b2e9f'
_eboot_hashes = {}


def eboot_is_0181(game_dir):
    """Whether eboot.bin is the CUSA00190 01.81 one (a merged dump may keep the 1.00 param.sfo)."""
    import hashlib
    path = Path(game_dir) / 'eboot.bin'
    try:
        stat = path.stat()
        if stat.st_size != EBOOT_0181_SIZE:
            return False
        key = (str(path), stat.st_size, stat.st_mtime_ns)
        if key not in _eboot_hashes:
            digest = hashlib.sha256()
            with open(path, 'rb') as f:
                for block in iter(lambda: f.read(1 << 20), b''):
                    digest.update(block)
            _eboot_hashes[key] = digest.hexdigest() == EBOOT_0181_SHA256
        return _eboot_hashes[key]
    except OSError:
        return False


def has_patch_lumps(game_dir):
    """Whether localcachepink/lumps holds a .core.patch file (the update's lumps; the base game has none),
    in it or in one of its language folders. Any region."""
    lumps = Path(game_dir) / 'localcachepink' / 'lumps'
    subfolders = []
    try:
        with os.scandir(lumps) as entries:
            for entry in entries:
                if entry.is_dir():
                    subfolders.append(entry.path)
                elif entry.name.casefold().endswith('.core.patch'):
                    return True
        for folder in subfolders:
            with os.scandir(folder) as entries:
                if any(e.name.casefold().endswith('.core.patch') for e in entries):
                    return True
    except OSError:
        pass
    return False


def update_in_files(game_dir):
    """Whether the files say the update is in: patch lumps, or the 01.81 eboot. param.sfo says nothing
    for a merged dump that kept the 1.00 one (Lesca's issue #114), and some merge tools never write
    sce_discmap_patch.plt."""
    return has_patch_lumps(game_dir) or eboot_is_0181(game_dir)


def partial_update(game_dir):
    """Issue #5: an update merged by hand where only sce_sys was copied reads as 01.81. Only when the
    update's content is really absent (no patch lumps, and the eboot is not 01.81)."""
    game = Path(game_dir)
    return (game / 'sce_discmap.plt').is_file() and not update_in_files(game)


def find_dump(folder, update=''):
    """(game folder, update folder) for a folder the player points at: the game folder itself, or one above it.
    Extracted packages are often two folders side by side, the game and its 01.81 update: the update is found when
    it is in the chosen folder or beside the game. What was asked for comes back when nothing better is there."""
    folder = Path(folder)
    if not folder.is_dir():
        return str(folder), update

    def kind(path):  # 'game', 'update' or ''
        if not (path / 'eboot.bin').is_file():
            return ''
        sfo = read_sfo(path / 'sce_sys' / 'param.sfo') or {}
        if str(sfo.get('TITLE_ID', '')).strip() not in TITLE_IDS:
            return ''
        # Only the whole game has this file: an update copied over a game carries the update's param.sfo.
        return 'game' if (path / 'localcachepink/lumps/assets_description.system.core').is_file() else 'update'

    def inside(path):
        try:
            return sorted(d for d in path.iterdir() if d.is_dir())
        except OSError:
            return []

    def facts(path):
        sfo = read_sfo(path / 'sce_sys' / 'param.sfo') or {}
        return str(sfo.get('TITLE_ID', '')).strip(), str(sfo.get('APP_VER', '')).strip()

    near = [folder, *inside(folder)]
    if not any(kind(d) for d in near):  # one more level: <folder>/CUSA00002/<game>
        near += [d for child in inside(folder)[:40] for d in inside(child)[:40]]
    games = [d for d in near if kind(d) == 'game']
    if not games and kind(folder) == 'update':  # the update was picked: the game is beside it
        games = [d for d in inside(folder.parent) if kind(d) == 'game' and facts(d)[0] == facts(folder)[0]]
    if not games:
        return str(folder), update
    game = games[0]
    if update or facts(game)[1] == GAME_VERSION:
        return str(game), update
    for d in [*near, *inside(game.parent)]:
        if kind(d) == 'update' and facts(d) == (facts(game)[0], GAME_VERSION):
            return str(game), str(d)
    return str(game), update


def check_game(game_dir, update_dir):
    """(ok, message, needs_update): whether these folders hold Killzone Shadow Fall 01.81."""
    if not game_dir:
        return False, tr('no_folder'), False
    game = Path(game_dir)
    if not (game / 'eboot.bin').is_file():
        return False, tr('no_eboot'), False
    sfo = read_sfo(game / 'sce_sys' / 'param.sfo')
    if not sfo:
        return False, tr('no_sfo'), False
    title_id = str(sfo.get('TITLE_ID', '?'))
    if title_id not in TITLE_IDS:
        return False, tr('wrong_game', id=title_id, want=TITLE_ID), False
    title = clean_title(sfo.get('TITLE', 'Killzone Shadow Fall'))
    version = str(sfo.get('APP_VER', '?'))
    # Another region: playable message plus the warning (untested, Japanese texts).
    other = '' if title_id == TITLE_ID else ' ' + tr('other_region_jp' if title_id == 'CUSA00085' else 'other_region',
                                                     id=title_id)
    if version == GAME_VERSION or update_in_files(game):
        version = GAME_VERSION
        partial = ' ' + tr('partial_update') if partial_update(game) else ''
        return True, tr('ready', title=title, id=title_id, ver=version) + other + partial + streams_warning(game_dir, ''), False
    if not update_dir:
        return False, tr('need_update', ver=version, want=GAME_VERSION), True
    update_root = update_folder_root(update_dir)
    update = read_sfo(update_root / 'sce_sys' / 'param.sfo') or {}
    up_id, up_ver = str(update.get('TITLE_ID', '?')).strip(), str(update.get('APP_VER', '?')).strip()
    if up_id not in TITLE_IDS or up_ver != GAME_VERSION:
        return False, tr('bad_update', want=title_id, ver_want=GAME_VERSION, id=up_id, ver=up_ver), True
    if not (update_root / 'eboot.bin').is_file():
        return False, tr('update_no_eboot', folder=str(update_root)), True
    return True, tr('ready_update', title=title, id=title_id, ver=up_ver) + other + streams_warning(game_dir, update_dir), True


def clean_title(title):
    title = ''.join(ch for ch in str(title) if ch.isprintable() and ch not in '™®�')
    return ' '.join(word.capitalize() for word in title.split()) or 'Killzone Shadow Fall'


# ---------------------------------------------------------------------------------------------
# Settings.

GRAPHICS_DEFAULTS = {
    'display_mode': 'windowed', 'render_resolution': 'native', 'fps_limit': '60', 'vsync': '1', 'anisotropy': '16',
    'rcas': '0', 'fsr1': '0', 'mip_lod_bias': '0', 'lod_distance': '100',
    'shadow_quality': 'standard',  # OWL: sun shadow maps (src/shadow_quality_hook.h), experimental
    'soft_shadows': '0',  # OWL: 7x7 instead of 5x5 PCF for the sun shadow resolve (GOW3_SOFT_SHADOWS), experimental
    'show_fps': '0', 'vibration': '100', 'async_shaders': '1', 'stale_readback': '1',
    # OWL, DualSense (src/runtime_pad_ds5.c): off / even / SDL's player number by default.
    'adaptive_triggers': '0', 'adaptive_trigger_style': 'even', 'player_lights': 'player',
    'deferred_readback': '1', 'frames_queued': '1',
    'motion_blur': '1', 'depth_of_field': '1', 'bloom': '1', 'film_grain': '1', 'camera_shake': '1',
    'cheat_god': '0', 'cheat_ammo': '0', 'cheat_no_reload': '0', 'cheat_sprint': '0', 'cheat_echo': '0',
    'cheat_chapters': '0',
    'hdr_output': '0', 'hdr_paper_white': '200', 'reflex': '0', 'smaa': '0',
    # OWL 1.4: AMD Anti-Lag 2 (VK_AMD_anti_lag), Radeon only; the game ignores it elsewhere.
    'anti_lag': '0',
    # OWL 1.4 (B25, B62, B37): sharpening filter, picture adjustments, colour-blind filter and the HUD
    # screen area (gow3_settings.cpp; live in the game except safe_area). The defaults change nothing.
    'sharpen_filter': 'rcas', 'picture_brightness': '0', 'picture_contrast': '100', 'picture_saturation': '100',
    'picture_gamma': '100', 'colour_blind': 'off', 'colour_blind_strength': '100', 'safe_area': '100',
    'frame_pacer': '1', 'fast_loading': '1', 'present_mode': 'auto',
    # OWL 1.4 (B12): "My screen has variable refresh (G-Sync, FreeSync or VRR)". Only picks which pacing hint
    # the game's log and the launcher show (gow3_refresh_advice.h); changes no pacing and no limit.
    'vrr_screen': 'auto',
    # Video memory budget: 'auto' or MB (2048 / 3072 / 4096 / 6144 / 8192). run.py passes a number to the
    # game as GOW3_VRAM_BUDGET_MB, which lowers the game's memory budget (staging ring cap, texture cache).
    'vram_budget': 'auto',
}
# OWL 1.4: the picture options' (low, high, step) as the in-game menu (Gow3Graphics::ParsePicture*).
PICTURE_RANGES = {'picture_brightness': (-50, 50, 5), 'picture_contrast': (50, 150, 5),
                  'picture_saturation': (0, 200, 10), 'picture_gamma': (50, 200, 5),
                  'colour_blind_strength': (0, 100, 5), 'safe_area': (90, 100, 1)}
SHARPEN_FILTERS = ('rcas', 'cas')
COLOUR_BLIND_MODES = ('off', 'protanopia', 'deuteranopia', 'tritanopia')


def picture_value(key, value):
    """A PICTURE_RANGES option as the text settings.ini keeps: a whole number in range (the default if unreadable).
    In-between values (the in-game menu writes any number) stay."""
    low, high, _ = PICTURE_RANGES[key]
    try:
        number = round(float(value))
    except (TypeError, ValueError):
        return GRAPHICS_DEFAULTS[key]
    return str(min(high, max(low, number)))


# The swapchain's present mode (vk_swapchain.cpp); 'auto' follows vsync and frame generation.
PRESENT_MODES = ('auto', 'fifo', 'mailbox', 'immediate')
# vrr_screen: 'auto' asks the graphics driver where the game can; 'yes' / 'no' is the player's own answer.
VRR_SCREENS = ('auto', 'yes', 'no')
# Written as on/off in settings.ini (gow3_settings.cpp), '1'/'0' inside the launcher.
ON_OFF_KEYS = ('frame_pacer', 'fast_loading')
LAUNCHER_DEFAULTS = {'game_dir': '', 'update_dir': '', 'dlc_dirs': [],
                     'fsr4_lib': '', 'fsr4_lib_used': '',  # Linux: the player's own FSR 4.1 library (kzsf_fsr4lib)
                     'language': '', 'window_size': '1920x1080',
                     # Ask the Radeon driver for the FreeSync state in a helper process (kzsf_amdvrr): off until
                     # it is proven on a real Radeon under Windows; no control in the window.
                     'amd_vrr_probe': False,
                     'key_map': {}, 'pad_map': {}, 'mouse_look': True, 'mouse_sens': 1.0,
                     'mouse_invert': False, 'mouse_turn_boost': 6, 'check_updates': True,
                     'smart_pending': True, 'precompile': True,
                     'draw_pipe': True, 'nowait_writes': True, 'fast_locks': True,
                     'res_method': 'upscale', 'discord_rpc': False, 'pad_dead_zone': 0,
                     'pad_look': True, 'pad_look_sens': 100, 'pad_look_curve': 16,
                     'mouse_look_ramp': False, 'mouse_aim_assist': False, 'mouse_ads': 100, 'mouse_sprint_turn': 100,
                     'pad_look_ramp': True, 'pad_record': True, 'pad_aim_assist': True, 'pad_ads': 100, 'pad_sprint_turn': 100,
                     'light_strip': 'game', 'light_strip_color': '200,30,20',
                     'pad_speaker': 100, 'music_volume': 100, 'sound_output': 'auto', 'fov': 100, 'quick_menu': True, 'quick_menu_hint': True,
                     'owl_menu': True, 'third_person': False, 'trophy_popups': True, 'menu_combo': 0, 'pad_swipes': 3, 'prompt_style': 0, 'upscale_quality': 'native', 'game_language': 'auto',
                     'bad_languages': [], 'bad_languages_for': [],  # note_language_crash (issue #28)
                     'graphics_preset': 'custom', 'overlays_off': False, 'launcher_browser': False,
                     'intel_compat': 'auto',  # Graphics > Compatibility (issue #14): GOW3_INTEL_COMPAT
                     'frame_gen_multiplier': '2',
                     'base_fps': 'limit',  # Graphics → Base frame rate (kzsf_fps): 'limit' = Display's limit
                     'gpu_index': 'auto',  # the card the game uses (GOW3_GPU_ID): 'auto' or its Vulkan index
                     'cache_dir': '', 'save_dir': '',  # kzsf_paths: where the shader cache / the saves live ('' = default)
                     'vram_override': False}  # "I know what I'm doing": greyed-out video memory limits unlocked
# Discord Rich Presence: the application "Killzone Shadow Fall" (its name is what Discord shows) and the
# key of its large image asset. Empty ID: no presence.
DISCORD_ID = ''  # off in this fork: OWL's application is Buser's. An ID of its own brings the switch back
DISCORD_IMAGE = 'logo'
DISCORD_DETAILS = ''
# The classic game resolution patch ('patch') was retired on 2026-12-10: it broke the HUD counters
# and zoomed videos above 1080p; quality mode 'full' gives the same true-resolution scene through
# the port. A saved 'patch' becomes 'dlss' (DLSS falls back to FSR 3.1 by itself without an RTX card).
RES_METHODS = ('upscale', 'fsr4', 'dlss', 'xess', 'fsr412')
# Intel compatibility (issue #14, gpu/.../vk_intel_compat.h): 'auto' turns the Intel switches on for
# Intel graphics only, 'on' on any card, 'off' never. The game reads GOW3_INTEL_COMPAT.
INTEL_COMPAT = ('auto', 'on', 'off')


def intel_compat(settings):
    value = settings.get('intel_compat', 'auto')
    return value if value in INTEL_COMPAT else 'auto'
# Sound output (src/runtime_audio.c): '7.1' is for Windows spatial sound on headphones.
SOUND_OUTPUTS = ('auto', 'stereo', '7.1')

# Controller light strip (src/runtime_pad.c apply_light_strip): the colour is 'r,g,b'.
LIGHT_STRIPS = ('game', 'custom', 'off')
LIGHT_PRESETS = ('200,30,20', '0,90,255', '255,255,255')  # light_strip_presets' colours
# DualSense (src/runtime_pad_ds5.c, gow3_settings.cpp): settings.ini values, in the order of their texts.
ADAPTIVE_TRIGGER_LEVELS = ('0', '1', '2', '3')
TRIGGER_STYLES = ('even', 'weapon', 'model')
PLAYER_LIGHTS = ('player', 'ammo', 'health')


def light_color(value):
    """'r,g,b' within 0..255; the default red for anything else."""
    try:
        parts = [max(0, min(255, int(part))) for part in str(value).split(',')]
    except ValueError:
        parts = []
    return ','.join(map(str, parts)) if len(parts) == 3 else LAUNCHER_DEFAULTS['light_strip_color']


# Graphics presets (launcher Graphics page and the in-game menu): Auto picks one from the graphics
# card. Changing one of the preset's options by hand makes it Custom.
GRAPHICS_PRESETS = ('auto', 'low', 'medium', 'high', 'ultra', 'custom')
# shadow_quality (OWL 1.4): only written when the player picks a preset, so a saved setup keeps its
# level; a preset never picks one the card's memory greys out (preset_shadow_quality).
PRESET_VALUES = {
    'low': {'upscale_quality': 'performance', 'anisotropy': '4', 'mip_lod_bias': '0', 'lod_distance': '75',
            'shadow_quality': 'standard'},
    'medium': {'upscale_quality': 'balanced', 'anisotropy': '8', 'mip_lod_bias': '0', 'lod_distance': '100',
               'shadow_quality': 'standard'},
    'high': {'upscale_quality': 'quality', 'anisotropy': '16', 'mip_lod_bias': '0', 'lod_distance': '150',
             'shadow_quality': 'high'},
    'ultra': {'upscale_quality': 'full', 'anisotropy': '16', 'mip_lod_bias': '0', 'lod_distance': '300',
              'shadow_quality': 'ultra'},
}
PRESET_KEYS = ('upscale_quality', 'anisotropy', 'mip_lod_bias', 'lod_distance', 'res_method', 'shadow_quality')


def preset_shadow_quality(level, mb):
    """The highest shadow level up to `level` that the card's memory (MB; 0 / None unknown) does not
    grey out in launcher/data/vram_tiers.json."""
    if not mb:
        return level
    index = SHADOW_QUALITIES.index(level) if level in SHADOW_QUALITIES else 0
    while index and int(kzsf_vram.limit('shadow_quality', SHADOW_QUALITIES[index]).get('min_mb', 0) or 0) > mb:
        index -= 1
    return SHADOW_QUALITIES[index]


def graphics_card():
    """(name, video memory in MB) of the biggest graphics card; ('', 0) when unknown."""
    try:
        out = subprocess.run(['nvidia-smi', '--query-gpu=name,memory.total', '--format=csv,noheader,nounits'],
                             capture_output=True, text=True, timeout=5, creationflags=NO_WINDOW).stdout
        name, mb = out.splitlines()[0].rsplit(',', 1)
        return name.strip(), int(mb)
    except (OSError, ValueError, IndexError, subprocess.SubprocessError):
        pass
    best = ('', 0)
    try:
        import winreg
        root_key = r'SYSTEM\ControlSet001\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}'
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, root_key) as root:
            for i in range(32):
                try:
                    with winreg.OpenKey(root, f'{i:04d}') as sub:
                        mb = kzsf_vram.registry_mb(winreg.QueryValueEx(sub, 'HardwareInformation.qwMemorySize')[0])
                        name = str(winreg.QueryValueEx(sub, 'DriverDesc')[0])
                        if mb > best[1]:
                            best = (name, mb)
                except OSError:
                    continue
    except (OSError, ImportError):
        pass
    if not WINDOWS and not best[0]:
        best = linux_graphics_card()
    return best


_LINUX_CARD = None


def linux_graphics_card():
    """Linux and the Steam Deck: neither nvidia-smi (on a Radeon) nor the registry answers there, which left
    Auto on FSR 3.1 for every card, the Deck's chip included (OWL keeps RDNA 1 and 2 off FSR 3.1, see
    is_radeon_rdna12). Vulkan names the card the game picks, asked once per launcher in a process of its own as
    Check my setup does."""
    global _LINUX_CARD
    if _LINUX_CARD is None:
        device = kzsf_health.game_gpu([d for d in kzsf_health.run_probe(sys.modules[__name__]).get('devices') or []
                                       if d.get('type') != 4])
        _LINUX_CARD = (str(device.get('name', '')), int(device.get('vram_mb', 0) or 0)) if device else ('', 0)
    return _LINUX_CARD


def is_radeon_rdna12(name):
    """Radeon RX 5000/6000 (RDNA 1 and 2). Lesca's v0.8.1 still loses the graphics card there
    ("device lost", code 23) with FSR 3.1 upscaling or FSR frame generation (his issues #102, #107, #41,
    #68, #73, #80), so Auto and Check my setup keep those cards on native rendering. On Linux the Vulkan
    name is RADV's: the chip (NAVI1x/2x, VANGOGH = Steam Deck, REMBRANDT, MENDOCINO or GFX101x/103x).

    Every one of those reports is a Windows PC with AMD's driver (RX 6600, 6600 XT, 6700 XT). For the RADV
    names the same choice is a precaution, not a crash that was seen: the one FSR 3.1 upscaling run on a Steam
    Deck LCD (2026-12-27) did not lose the card, and frame generation never ran there. Texts say so
    (is_mesa_radv, kzsf_health.check_fsr)."""
    import re
    upper = str(name).upper()
    return bool(re.search(r'\bRX\s*[56]\d{3}', upper) or
                re.search(r'\bRADV (NAVI[12]\d|VANGOGH|REMBRANDT|RAPHAEL_MENDOCINO|MENDOCINO|GFX10[13]\d)\b', upper))


def avoids_fsr3(name):
    """The cards Auto keeps off FSR 3.1: Radeon RX 5000/6000 with AMD's driver. With Mesa's driver on Linux nobody
    has reported the lost card, so a card that cannot run FSR 4 gets FSR 3.1 there like every other. Not the Steam Deck's
    chip: FSR 3.1 ran slower on it than the Deck profile."""
    return is_radeon_rdna12(name) and not (kzsf_platform.native_linux() and is_mesa_radv(name) and
                                           'VANGOGH' not in name.upper())


def is_mesa_radv(name):
    """True for a Vulkan card name from Mesa's RADV driver (Linux, the Steam Deck), which carries the driver's
    name: 'AMD Custom GPU 0405 (RADV VANGOGH)'. AMD's own drivers (Windows, AMDVLK) name the card only."""
    return bool(re.search(r'\bRADV\b', str(name).upper()))


def fsr3_in_use(settings, graphics):
    """(upscaling, frame generation): whether the chosen options run FSR 3.1 in the game. DLSS and FSR 4
    fall back to FSR 3.1 on a card that cannot run them, so only FSR 4 is not counted. XeSS counts only
    when its libxess.dll is missing (the game then takes FSR 3.1)."""
    frame_gen = settings.get('frame_gen') in ('fsr3', 'dlss')
    fsr3_methods = ('upscale', 'dlss')
    if settings.get('res_method') == 'xess' and not kzsf_xess.status(kzsf_xess.folder(PORT_DIR, settings))['ok']:
        fsr3_methods = ('upscale', 'dlss', 'xess')
    upscaling = settings.get('res_method', 'upscale') in fsr3_methods and (
        graphics.get('render_resolution', 'native') not in ('native', '720p')
        or settings.get('upscale_quality', 'native') != 'native')
    return upscaling, frame_gen


# The Steam Deck profile's picture: the part of packaging/deck/deck-profile.ini and deck-launcher.json that a preset
# decides (tests/test_deck_auto.py keeps the three equal). Measured on a Deck LCD on 2026-12-27
# (owl-tools/linux/DECK-SETTINGS-LADDER-1227.md): it holds 30 FPS; the game's own 1080p, which Auto gives the
# same chip family on a PC, ran 22 FPS in the heaviest view there, and FSR 3.1 28.
DECK_GRAPHICS = {'render_resolution': '720p', 'fsr1': '1', 'fps_limit': '30', 'anisotropy': '4',
                 'mip_lod_bias': '0', 'lod_distance': '75', 'shadow_quality': 'standard'}
DECK_SETTINGS = {'upscale_quality': 'native', 'frame_gen': 'off'}


def on_steam_deck():
    """True when Auto is the Deck profile: on a Steam Deck (kzsf_platform.steam_deck: its own board names, or
    KZSF_DECK_PROFILE=1), whatever name its graphics chip reports. Another Valve machine is not one."""
    return kzsf_platform.steam_deck()


def auto_preset(card=None):
    """(preset, upscaling method) for a graphics card: DLSS on GeForce RTX, FSR 4 on Radeon RX 9000,
    'native' (no upscaler, no frame generation) on Radeon RX 5000/6000 on Windows, FSR 3.1 elsewhere; the preset
    from the video memory. A Steam Deck: ('low', 'native'), the Deck profile's values, whatever memory its
    shared chip reports (apply_preset adds the profile's 720p, FSR 1 and 30 FPS limit)."""
    import re
    name, mb = card if card is not None else graphics_card()
    if on_steam_deck():
        return 'low', 'native'
    upper = name.upper()
    method = ('native' if avoids_fsr3(name) else 'dlss' if 'RTX' in upper else
              'fsr4' if re.search(r'RX\s*9\d{3}', upper) else 'upscale')
    if method == 'dlss' and kzsf_platform.native_linux():
        method = 'upscale'  # the native Linux build has no DLSS (LINUX-PLAN.md 9.5; the Proton build keeps it)
    if method == 'fsr4' and kzsf_platform.native_linux() and kzsf_fsr4lib.included()['ok']:
        method = 'fsr412'  # the newer model; the game goes back to FSR 4 by itself when the driver cannot run it
    # The limits are in launcher/data/vram_tiers.json (kzsf_vram), the same table that greys out options.
    preset = kzsf_vram.preset_for(mb) if mb else 'medium'
    return preset, method


def apply_preset(preset, settings, card=None):
    """The graphics.ini values and launcher settings of a preset; returns (graphics values, method or None)."""
    method = None
    deck = False
    if preset == 'auto':
        card = card if card is not None else graphics_card()
        preset, method = auto_preset(card)
        deck = on_steam_deck()
    values = dict(PRESET_VALUES.get(preset, {}))
    if values.get('shadow_quality', 'standard') != 'standard':
        values['shadow_quality'] = preset_shadow_quality(values['shadow_quality'],
                                                         (card if card is not None else graphics_card())[1])
    quality = values.pop('upscale_quality', None)
    if method == 'native':
        # No FSR 3.1 at all: the game's own 1080p (render resolution and quality Native, frame
        # generation off); the saved upscaler stays as it was, it is not used.
        quality = 'native'
        settings['frame_gen'] = 'off'
        values['render_resolution'] = 'native'
    elif method:
        settings['res_method'] = method
    if quality:
        settings['upscale_quality'] = quality
    if deck:
        # A Steam Deck: Auto is the Deck profile's picture (720p with FSR 1, 30 FPS limit, no FSR 3.1, no frame
        # generation), not the game's own 1080p at whatever limit was set.
        values.update(DECK_GRAPHICS)
        settings.update(DECK_SETTINGS)
    return values, method
# FSR / DLSS quality modes: the game's render size per output (GOW3_RENDER_RES, drawn by
# src/scene_res_hook.h). The usual 67 / 58 / 50 / 33 %
# per axis, never above the game's own 1080p (larger patches bring lighting artifacts).
# 'full': the 3D scene at the output size (FSR / DLSS only anti-alias it, like DLAA).
UPSCALE_QUALITIES = ('full', 'native', 'quality', 'balanced', 'performance', 'ultra')
UPSCALE_RENDER = {
    '1920x1080': {'quality': '1280x720', 'balanced': '1120x630', 'performance': '960x540', 'ultra': '640x360'},
    '2560x1440': {'quality': '1708x960', 'balanced': '1488x836', 'performance': '1280x720', 'ultra': '852x480'},
    '3200x1800': {'quality': '1920x1080', 'balanced': '1856x1044', 'performance': '1600x900', 'ultra': '1066x600'},
    '3840x2160': {'quality': '1920x1080', 'balanced': '1920x1080', 'performance': '1920x1080', 'ultra': '1280x720'},
}
# Ultrawide outputs (GOW3_OUTPUT_RES wider than 16:9): Hor+ in the loader (src/ultrawide_hook.h),
# the UI centred at 16:9 (gpu ui_composition.h Fit).
ULTRAWIDE = ('off', '2560x1080', '3440x1440', '3840x1600', '5120x1440')


def ultrawide_scene(output, quality):
    """The scene size of an ultrawide output: Gow3Settings::UpscaleSceneSize (gow3_settings.h)."""
    w, h = map(int, output.split('x'))
    height = {'quality': 720, 'balanced': 630, 'performance': 540, 'ultra': 360}.get(quality, 1080)
    height = height * min(h, 1080) // 1080
    return f'{int(height * w / h / 8 + 0.5) * 8}x{height}'


# Frame generation (GOW3_FRAME_GEN): FSR 3.1 on any GPU; DLSS Frame Generation for RTX 40/50
# (the port falls back to FSR 3.1 until it is supported).
FRAME_GENS = ('off', 'fsr3', 'dlss')
# Frames shown per game frame (GOW3_FRAME_GEN_MULTIPLIER). FSR 3.1 and DLSS on RTX 40 make 2x;
# DLSS multi frame generation (GeForce RTX 50) also makes 3x and 4x. The game limits the choice to what
# the card reports once more (gpu vk_frame_generation.cpp), so this only decides what is offered.
FRAME_GEN_MULTIPLIERS = ('2', '3', '4')


def frame_gen_max(card=None):
    """The most frames shown per game frame this graphics card can make: 4 on a GeForce RTX 50 (DLSS multi
    frame generation), 2 on every other card."""
    import re
    name = (card if card is not None else graphics_card())[0].upper()
    return 4 if re.search(r'\bRTX\s*50\d\d\b', name) else 2


def frame_gen_multiplier(settings, card=None):
    """The saved multiplier ('2' .. '4') limited to the card's most; '2' when it is not a number."""
    try:
        value = int(str(settings.get('frame_gen_multiplier', '2')).strip().rstrip('xX'))
    except ValueError:
        value = 2
    return str(max(2, min(value, frame_gen_max(card))))
RESTART_CODE = 75  # the game's exit code for "Apply and restart" (src/probe.c runtime_restart)
# Render resolutions the port draws itself (GOW3_OUTPUT_RES); 720p is the game patch (run.py).
PORT_OUTPUTS = {'1440p': '2560x1440', '1800p': '3200x1800', '4K': '3840x2160'}
WINDOW_SIZES = ('1280x720', '1600x900', '1920x1080', '2560x1440', '3840x2160',
                '2560x1080', '3440x1440', '3840x1600', '5120x1440')
DISPLAY_MODES = ('windowed', 'borderless', 'fullscreen')
# '-1' / '-2' / '-3' follow the monitor: its refresh rate, half of it, just under it (variable refresh
# monitors); the game works the number out (gow3_graphics.h ResolveLimit), the launcher passes the word.
FPS_LIMITS = ('30', '45', '60', '75', '90', '120', '144', '240', '-1', '-2', '-3', '0')
FPS_LIMIT_WORDS = {'-1': 'refresh', '-2': 'half', '-3': 'under'}
# Above 60 the game is not vblank paced: vblank runs at 480 Hz and the present thread caps the rate
# (GOW3_FPS_LIMIT). The engine measures frame time with the guest TSC, so game speed is unchanged.
EXPERIMENTAL_FPS = ('45', '75', '90', '120', '144', '240', '-1', '-2', '-3', '0')
# 1440p and up are the output size (port-side); 720p is the game's own 720p patch (low-end GPUs).
RENDER_RESOLUTIONS = ('720p', 'native', '1440p', '1800p', '4K')
ANISOTROPY = ('0', '2', '4', '8', '16')
MIP_BIASES = ('-2.0', '-1.0', '-0.5', '0', '0.5', '1.0', '2.0')
LOD_DISTANCES = ('50', '75', '100', '150', '200', '300')
SHADOW_QUALITIES = ('standard', 'high', 'ultra', 'max')  # sun shadow maps 1536 / 2048 / 3072 / 4096
FRAMES_QUEUED = ('1', '2', '0')

# PS4 button, label, default key (SDL scancode name) and default controller button (SDL name).
BUTTONS = (
    ('cross', '✕', 'Space', 'south'), ('circle', '○', 'C', 'east'),
    ('square', '□', 'R', 'west'), ('triangle', '△', 'Q', 'north'),
    ('l1', 'L1', '1', 'leftshoulder'), ('r1', 'R1', '3', 'rightshoulder'),
    ('l2', 'L2', 'Mouse Right', ''), ('r2', 'R2', 'Mouse Left', ''),  # mouse look's own (runtime_pad.c)
    ('l3', 'L3', 'Left Shift', 'leftstick'), ('r3', 'R3', 'F', 'rightstick'),
    ('options', 'OPTIONS', 'Return', 'start'),
    ('touchpad_left', 'Touch ←', 'Tab', ''), ('touchpad_right', 'Touch →', 'Backspace', 'back'),
    ('up', '↑', 'Up', 'dpup'), ('down', '↓', 'Down', 'dpdown'), ('left', '←', 'Left', 'dpleft'),
    ('right', '→', 'Right', 'dpright'),
    # The left stick's keys and touchpad swipes (runtime_pad.c move_*, swipe_*; issues #83, #89, #92).
    ('move_forward', 'Move ↑', 'W', ''), ('move_back', 'Move ↓', 'S', ''),
    ('move_left', 'Move ←', 'A', ''), ('move_right', 'Move →', 'D', ''),
    ('swipe_up', 'Swipe ↑', '', ''), ('swipe_down', 'Swipe ↓', '', ''),
    ('swipe_left', 'Swipe ←', '', ''), ('swipe_right', 'Swipe →', '', ''),
)
# Controller buttons a PS4 button can take: SDL name and the label shown (Xbox / PlayStation).
PAD_BUTTONS = (
    ('', '—'), ('south', 'A / ✕'), ('east', 'B / ○'), ('west', 'X / □'), ('north', 'Y / △'),
    ('leftshoulder', 'LB / L1'), ('rightshoulder', 'RB / R1'), ('leftstick', 'LS / L3'),
    ('rightstick', 'RS / R3'), ('start', 'Start / Options'), ('back', 'Back / Share'),
    ('dpup', 'D-pad ↑'), ('dpdown', 'D-pad ↓'), ('dpleft', 'D-pad ←'), ('dpright', 'D-pad →'),
    ('misc1', 'Misc / Mic'), ('right_paddle1', 'Paddle R1'), ('left_paddle1', 'Paddle L1'),
    ('right_paddle2', 'Paddle R2'), ('left_paddle2', 'Paddle L2'),
)
RESERVED_KEYS = {'Insert', 'Delete', 'F8', 'F9', 'F11', 'F12', 'Escape'}  # F8: photo mode
FOV_MIN, FOV_MAX = 80, 200


def fov_percent(value):
    """The FOV setting rounded to the patches' 5% steps, within FOV_MIN..FOV_MAX (100 if unset)."""
    try:
        return max(FOV_MIN, min(FOV_MAX, int(round(float(value) / 5) * 5)))
    except (TypeError, ValueError):
        return 100


def turn_boost(value):
    """The fast-turn factor of direct mouse look (1..12, 6 if unset)."""
    try:
        return max(1, min(12, int(round(float(value)))))
    except (TypeError, ValueError):
        return 6


# Controls the in-game menu (Insert, quick menu) also changes: kept in gow3.ini as well, which the
# game reads live. On load gow3.ini wins (it may hold a change made in game); every save writes
# both. key: (type, gow3.ini text of a value).
SHARED_SETTINGS = {
    'mouse_sens': (float, lambda v: f'{float(v):.1f}'),
    'mouse_turn_boost': (int, lambda v: str(int(v))),
    'mouse_invert': (bool, lambda v: '1' if v else '0'),
    'fov': (int, lambda v: str(int(v))),
    'pad_dead_zone': (int, lambda v: str(int(v))),
    'pad_look': (bool, lambda v: '1' if v else '0'),
    'pad_look_sens': (int, lambda v: str(max(20, min(400, int(v))))),
    'pad_look_curve': (int, lambda v: str(max(10, min(30, int(v))))),
    'mouse_look_ramp': (bool, lambda v: '1' if v else '0'),
    'mouse_aim_assist': (bool, lambda v: '1' if v else '0'),
    'mouse_ads': (int, lambda v: str(max(20, min(300, int(v))))),
    'mouse_sprint_turn': (int, lambda v: str(max(100, min(500, int(v))))),
    'pad_look_ramp': (bool, lambda v: '1' if v else '0'),
    'pad_aim_assist': (bool, lambda v: '1' if v else '0'),
    'pad_ads': (int, lambda v: str(max(20, min(300, int(v))))),
    'pad_sprint_turn': (int, lambda v: str(max(100, min(500, int(v))))),
    'pad_speaker': (int, lambda v: str(int(v))),
    'music_volume': (int, lambda v: str(int(v))),
    'sound_output': (str, lambda v: v if v in SOUND_OUTPUTS else 'auto'),
    'light_strip': (str, lambda v: v if v in LIGHT_STRIPS else 'game'),
    'light_strip_color': (str, light_color),
    'quick_menu': (bool, lambda v: '1' if v else '0'),
    'quick_menu_hint': (bool, lambda v: '1' if v else '0'),
    'owl_menu': (bool, lambda v: '1' if v else '0'),  # the OWL tab in the game's Options (runtime_owl_menu.c)
    'third_person': (bool, lambda v: '1' if v else '0'),  # experimental camera (src/thirdperson_hook.h)
    'trophy_popups': (bool, lambda v: '1' if v else '0'),
    # Share + Options always opens the menu except with 3 (none); 1 and 4 add L3 + R3 / R3 + L2; 2 is the old number
    # of Share + Options alone (Gow3Settings::MenuCombo).
    'menu_combo': (lambda v: 0 if int(v) == 2 else int(v), lambda v: str(0 if int(v) == 2 else max(0, min(4, int(v))))),
    'pad_swipes': (int, lambda v: str(max(0, min(3, int(v))))),
    'prompt_style': (int, lambda v: str(int(v))),
    # Quality mode: the in-game menu switches it live between reduced modes, or for the next start.
    'upscale_quality': (str, lambda v: v if v in UPSCALE_QUALITIES else 'native'),
    # The launcher's own start options, also on the OWL pages in the game's Options (gow3_overlay.cpp
    # OwlSettingsRows): the game writes them here and the next start ("Apply and restart") uses them.
    'window_size': (str, lambda v: v if v in WINDOW_SIZES else '1920x1080'),
    'ultrawide': (str, lambda v: v if v in ULTRAWIDE else 'off'),
    'graphics_preset': (str, lambda v: v if v in GRAPHICS_PRESETS else 'custom'),
    'res_method': (str, lambda v: v if v in RES_METHODS else 'upscale'),
    'overlays_off': (bool, lambda v: '1' if v else '0'),
    'mouse_look': (bool, lambda v: '1' if v else '0'),
    'precompile': (bool, lambda v: '1' if v else '0'),
    'smart_pending': (bool, lambda v: '1' if v else '0'),
    'draw_pipe': (bool, lambda v: '1' if v else '0'),
    'nowait_writes': (bool, lambda v: '1' if v else '0'),
    'fast_locks': (bool, lambda v: '1' if v else '0'),
    'game_language': (str, lambda v: v if v == 'auto' or v in [lang[0] for lang in GAME_LANGUAGES] else 'auto'),
    'discord_rpc': (bool, lambda v: '1' if v else '0'),
}


# Folders given on the command line (recomplauncher.json: --game={input:game}
# --update={input:update} --fsr4={input:fsr4}) are used for this run only: launcher.json keeps the player's own.
FOLDER_ARGS = {'--game=': 'game_dir', '--update=': 'update_dir', '--fsr4=': 'fsr4_lib'}
passed_folders = {}  # settings key: folder


def take_folder_args(args):
    """Notes the --game= / --update= / --fsr4= paths in passed_folders; returns the other arguments."""
    rest = []
    for arg in args:
        flag = next((f for f in FOLDER_ARGS if arg.startswith(f)), None)
        if flag is None:
            rest.append(arg)
        elif arg[len(flag):]:
            passed_folders[FOLDER_ARGS[flag]] = os.path.abspath(arg[len(flag):])
    if 'game_dir' in passed_folders:
        game, update = find_dump(passed_folders['game_dir'], passed_folders.get('update_dir', ''))
        passed_folders['game_dir'] = game
        if update:
            passed_folders['update_dir'] = update
    return rest


def linux_screen(root='/sys/class/drm'):
    """(width, height) of the biggest connected screen, from the kernel (its first mode is the preferred one);
    None when unknown."""
    best = None
    for connector in Path(root).glob('card*-*'):
        try:
            if (connector / 'status').read_text().strip() != 'connected':
                continue
            width, height = (connector / 'modes').read_text().split()[0].rstrip('i').split('x')
            size = int(width), int(height)
        except (OSError, ValueError, IndexError):
            continue
        if best is None or size[0] * size[1] > best[0] * best[1]:
            best = size
    return best


def ultrawide_for(screen):
    """The ultrawide size for a screen (width, height): the biggest of its shape that fits; 'off' for 16:9 and 16:10."""
    if not screen or screen[0] / screen[1] < 2.2:
        return 'off'
    if screen[0] / screen[1] > 3:
        return '5120x1440'
    sizes = [size for size in ULTRAWIDE[1:-1] if int(size.split('x')[1]) <= screen[1]]
    return sizes[-1] if sizes else ULTRAWIDE[1]


def first_start(settings, screen=None, card=None):
    """Settings for a first start without the launcher's page: a borderless picture at the screen's size (and shape),
    with the upscaler and quality "Auto" picks for the card. At 4K "ultra" becomes "high": the scene at 1080p and the
    upscaler to 4K, for a steady 60. Nothing on a Steam Deck (it has its own profile) or once this launcher has saved
    its settings. RecompLauncher can write some of the settings before the first start: those stay."""
    if not kzsf_platform.native_linux() or on_steam_deck():
        return
    from graphics_options import read_ini
    chosen = read_ini(SETTINGS_FILE) if SETTINGS_FILE.exists() else {}
    if 'game_dir' in read_launcher_file() or (chosen and not RECOMPLAUNCHER):
        return
    before = dict(settings)
    screen = screen or linux_screen()
    card = card or graphics_card()
    preset, method = auto_preset(card)
    height = screen[1] if screen else 1080
    if preset == 'ultra' and height > 1440:
        preset = 'high'
    values, _ = apply_preset(preset, settings, card)
    values['display_mode'] = 'borderless'
    if method == 'native':  # a card kept off FSR 3.1 (avoids_fsr3): no upscaler, as Auto
        settings.update(upscale_quality='native', frame_gen='off')
    else:
        settings['res_method'] = method
        output = '4K' if height >= 2160 else '1800p' if height >= 1800 else '1440p' if height >= 1440 else 'native'
        values['render_resolution'] = output
        wide = 'off' if 'render_resolution' in chosen else ultrawide_for(screen)
        if output == 'native' and wide == 'off':  # nothing to upscale to
            settings['upscale_quality'] = 'native'
        if wide != 'off':
            settings['ultrawide'] = wide
    for key in chosen:
        values.pop(key, None)
        if key in before and key in SHARED_SETTINGS:
            settings[key] = before[key]
    save_graphics({**load_graphics(), **values})
    print(f"First start: {card[0] or 'unknown card'}, screen {screen or 'unknown'}: preset {preset}, {values}")


def take_dropped_folder(args):
    """A folder as the only argument (dropped on the program, or typed): it is saved as the game folder and
    the game starts. Returns the arguments that are left."""
    folders = [a for a in args if not a.startswith('-') and Path(a).is_dir()]
    if len(folders) != 1:
        return args
    game, update = find_dump(os.path.abspath(folders[0]))
    settings = load_launcher()
    settings['game_dir'] = game
    settings['update_dir'] = update
    first_start(settings)
    save_launcher(settings)
    print(f'Game folder: {game}' + (f'\nUpdate folder: {update}' if update else ''))
    return ['--play', *(a for a in args if a != folders[0] and a != '--play')]


def folder_args():
    """The passed folders as arguments again, for a launcher this one starts."""
    return [flag + passed_folders[key] for flag, key in FOLDER_ARGS.items() if key in passed_folders]


def keep_own_folders(settings):
    """What launcher.json gets: the saved folder where the settings hold a passed one. A different
    folder was picked in the window: that one is saved, and replaces the passed one."""
    if not passed_folders:
        return settings
    try:
        saved = json.loads(LAUNCHER_FILE.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        saved = {}
    out = dict(settings)
    for key, folder in list(passed_folders.items()):
        if out.get(key) == folder:
            out[key] = saved.get(key, '') if isinstance(saved, dict) else ''
        else:
            passed_folders.pop(key, None)
    return out


def write_launcher_file(settings):
    from graphics_options import write_text_safe
    USER_DIR.mkdir(parents=True, exist_ok=True)
    data = keep_own_folders(settings)
    write_text_safe(LAUNCHER_FILE, json.dumps(data, indent=2, ensure_ascii=False) + '\n')


def read_launcher_file():
    """launcher.json as a dict. A file saved by Notepad (byte order mark, or the "ANSI" code page) reads
    as it is; one that is not settings (cut short, not JSON) is kept as launcher.broken-<time>.json
    before the next save replaces it, and reads as {}. A file held for a moment (antivirus) is read
    again, so the defaults are not saved over it."""
    from graphics_options import read_text_any
    text = None
    for attempt in range(5):
        try:
            text = read_text_any(LAUNCHER_FILE)
            break
        except PermissionError:
            time.sleep(0.1)
        except OSError:
            break
    if text is None or not text.strip():
        return {}
    try:
        data = json.loads(text)
    except ValueError:
        data = None
    if isinstance(data, dict):
        return data
    copy = LAUNCHER_FILE.with_name(f"launcher.broken-{time.strftime('%Y%m%d-%H%M%S')}.json")
    try:
        if not copy.exists():
            shutil.copyfile(LAUNCHER_FILE, copy)
        print(f'Launcher: {LAUNCHER_FILE.name} could not be read as settings; kept as {copy.name}, defaults used')
    except OSError:
        pass
    return {}


def launcher_types(data):
    """data with the folder settings of the wrong type left out (a hand-edited launcher.json): a number
    as the game folder stopped the page."""
    out = dict(data)
    for key in ('game_dir', 'update_dir', 'language'):
        if key in out and not isinstance(out[key], str):
            out.pop(key)
    for key in ('bad_languages', 'bad_languages_for'):
        if key in out and not (isinstance(out[key], list) and all(isinstance(v, str) for v in out[key])):
            out.pop(key)
    if 'dlc_dirs' in out:
        dirs = out['dlc_dirs']
        out['dlc_dirs'] = [d for d in dirs if isinstance(d, str)] if isinstance(dirs, list) else []
    return out


def create_play_shortcut():
    """A desktop shortcut that starts the game with --play (issues #79, #86). Its path."""
    exe = Path(sys.executable) if getattr(sys, 'frozen', False) else PORT_DIR / 'Killzone Shadow Fall.exe'
    icon = PORT_DIR / 'launcher' / 'kzsf.ico'
    script = (
        "$d=[Environment]::GetFolderPath('Desktop');"
        "$l=Join-Path $d 'Killzone Shadow Fall (play).lnk';"
        "$s=(New-Object -ComObject WScript.Shell).CreateShortcut($l);"
        f"$s.TargetPath='{str(exe).replace(chr(39), chr(39) * 2)}';$s.Arguments='--play';"
        f"$s.WorkingDirectory='{str(PORT_DIR).replace(chr(39), chr(39) * 2)}';"
        + (f"$s.IconLocation='{str(icon).replace(chr(39), chr(39) * 2)}';" if icon.is_file() else '')
        + "$s.Save();$l")
    result = subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-Command', script],
                            capture_output=True, text=True, timeout=30,
                            creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
    if result.returncode != 0 or not result.stdout.strip():
        raise OSError((result.stderr or 'PowerShell failed').strip().splitlines()[-1])
    return result.stdout.strip()


def load_launcher():
    kzsf_rollback.keep_old_settings(USER_DIR)  # once, before 1.3 first saves over an older OWL's files
    data = launcher_types(read_launcher_file())
    settings = {**LAUNCHER_DEFAULTS, **data, **passed_folders}
    for key in ('key_map', 'pad_map'):
        if not isinstance(settings[key], dict):
            settings[key] = {}
    from graphics_options import read_ini, write_keys
    ini = read_ini(SETTINGS_FILE)
    for key, (kind, _) in SHARED_SETTINGS.items():
        if key in ini:
            try:
                settings[key] = (ini[key] not in ('0', '') if kind is bool else ini[key] if kind is str
                                 else kind(float(ini[key])))
            except ValueError:
                pass
    # The bindings are in gow3.ini too (the in-game menu rebinds): key_map / pad_map as map_spec.
    for key, column in (('key_map', 0), ('pad_map', 1)):
        if key in ini:
            settings[key] = parse_map_spec(ini[key], column)
    if settings.get('res_method') == 'patch':
        settings['res_method'] = 'dlss'
    kzsf_paths.activate(sys.modules[__name__], settings)
    # Upscaler / frame generation chosen in the in-game menu (gow3_overlay.cpp UpscalingSection).
    if ini.get('upscaling_from_menu') == '1':
        if ini.get('frame_gen') in FRAME_GENS:
            settings['frame_gen'] = ini['frame_gen']
        if ini.get('frame_gen_multiplier') in FRAME_GEN_MULTIPLIERS:
            settings['frame_gen_multiplier'] = ini['frame_gen_multiplier']
        if ini.get('upscaler') in ('fsr3', 'fsr4', 'dlss', 'fsr412') and settings.get('res_method') != 'patch':
            settings['res_method'] = {'fsr3': 'upscale'}.get(ini['upscaler'], ini['upscaler'])
        write_keys(SETTINGS_FILE, {'upscaling_from_menu': '0'})
        write_launcher_file(settings)
    return settings


def save_launcher(settings):
    write_launcher_file(settings)
    from graphics_options import write_keys
    if not SETTINGS_FILE.exists():
        SETTINGS_FILE.write_text('# Killzone Shadow Fall (PC port) settings: launcher and in-game menu (Insert)\n',
                                 encoding='utf-8')
    write_keys(SETTINGS_FILE, {**{key: text(settings[key]) for key, (_, text) in SHARED_SETTINGS.items()
                                  if key in settings},
                               'key_map': map_spec(settings.get('key_map', {}), 0),
                               'pad_map': map_spec(settings.get('pad_map', {}), 1)})


def load_graphics():
    from graphics_options import read_ini
    ini = read_ini(SETTINGS_FILE)
    values = {key: ini.get(key, value) for key, value in GRAPHICS_DEFAULTS.items()}
    for key in ON_OFF_KEYS:
        values[key] = '0' if values[key] in ('off', '0') else '1'
    # Values the launcher does not offer (the in-game menu has more) fall back to the closest one.
    if values['display_mode'] not in DISPLAY_MODES:
        values['display_mode'] = 'windowed'
    if values['present_mode'] not in PRESENT_MODES:
        values['present_mode'] = 'auto'
    if values['vrr_screen'] not in VRR_SCREENS:
        values['vrr_screen'] = 'auto'
    if values['render_resolution'] not in RENDER_RESOLUTIONS:
        values['render_resolution'] = 'native'
    if values['fps_limit'] not in FPS_LIMITS:
        values['fps_limit'] = '60'
    if values['anisotropy'] not in ANISOTROPY:
        values['anisotropy'] = '16'
    try:
        bias = float(values['mip_lod_bias'])
    except ValueError:
        bias = 0.0
    values['mip_lod_bias'] = min(MIP_BIASES, key=lambda b: abs(float(b) - bias))
    try:
        lod = float(values['lod_distance'])
    except ValueError:
        lod = 100.0
    values['lod_distance'] = min(LOD_DISTANCES, key=lambda d: abs(float(d) - lod))
    if values['shadow_quality'] not in SHADOW_QUALITIES:
        values['shadow_quality'] = 'standard'
    if values['soft_shadows'] not in ('0', '1'):
        values['soft_shadows'] = '0'
    if values['frames_queued'] not in FRAMES_QUEUED:
        values['frames_queued'] = '1'
    if values['reflex'] not in ('0', '1', '2'):
        values['reflex'] = '0'
    if values['anti_lag'] not in ('0', '1'):
        values['anti_lag'] = '0'
    if values['adaptive_triggers'] not in ADAPTIVE_TRIGGER_LEVELS:
        values['adaptive_triggers'] = '0'
    if values['adaptive_trigger_style'] not in TRIGGER_STYLES:
        values['adaptive_trigger_style'] = 'even'
    if values['player_lights'] not in PLAYER_LIGHTS:
        values['player_lights'] = 'player'
    values['vram_budget'] = kzsf_vram.normalize_budget(values['vram_budget'])
    if values['sharpen_filter'] not in SHARPEN_FILTERS:
        values['sharpen_filter'] = 'cas' if values['sharpen_filter'] == '1' else 'rcas'
    if values['colour_blind'] not in COLOUR_BLIND_MODES:
        number = values['colour_blind']
        values['colour_blind'] = COLOUR_BLIND_MODES[int(number)] if number in ('1', '2', '3') else 'off'
    for key in PICTURE_RANGES:
        values[key] = picture_value(key, values[key])
    try:  # the in-game menu's range, in the launcher slider's steps
        values['hdr_paper_white'] = str(min(500, max(80, round(int(values['hdr_paper_white']) / 10) * 10)))
    except ValueError:
        values['hdr_paper_white'] = '200'
    return values


def save_graphics(values):
    from graphics_options import write_keys
    USER_DIR.mkdir(parents=True, exist_ok=True)
    if not SETTINGS_FILE.exists():
        SETTINGS_FILE.write_text('# Killzone Shadow Fall (PC port) settings: launcher and in-game menu (Insert)\n',
                                 encoding='utf-8')
    write_keys(SETTINGS_FILE, {key: ('off' if value == '0' else 'on') if key in ON_OFF_KEYS else value
                               for key, value in values.items()})


def map_spec(mapping, column):
    """GOW3_KEY_MAP / GOW3_PAD_MAP for the buttons that differ from the defaults."""
    defaults = {name: (key, pad) for name, _, key, pad in BUTTONS}
    parts = []
    for name, value in mapping.items():
        if name in defaults and value != defaults[name][column]:
            parts.append(f"{name}={'Comma' if value == ',' else value}")  # ',' separates the entries
    return ','.join(parts)


def parse_map_spec(spec, column):
    """map_spec's text (settings.ini key_map / pad_map, written by the in-game menu too) as the dict
    of the buttons that differ from the defaults."""
    defaults = {name: (key, pad) for name, _, key, pad in BUTTONS}
    mapping = {}
    for part in spec.split(','):
        name, eq, value = part.partition('=')
        name, value = name.strip(), value.strip()
        if name == 'touchpad':
            name = 'touchpad_left'
        if eq and name in defaults:
            value = ',' if value == 'Comma' else value
            if value != defaults[name][column]:
                mapping[name] = value
    return mapping


# ---------------------------------------------------------------------------------------------
# Folders.

# The shader cache and the saves: user/ps4/cache and user/ps4 unless the player chose other folders
# (Advanced > Storage; kzsf_paths.activate moves these at every load_launcher).
CACHE_ROOT = SAVE_ROOT = None  # None = the default (read from PS4_DIR each time)
PATHS_FALLBACK = {}


def cache_root():
    return CACHE_ROOT or PS4_DIR / 'cache'


def save_root():
    return SAVE_ROOT or PS4_DIR


def cache_paths():
    return [USER_DIR / 'out', cache_root()]


def folder_size(path):
    total = 0
    for root, _, files in os.walk(path):
        for name in files:
            try:
                total += os.path.getsize(os.path.join(root, name))
            except OSError:
                pass
    return total


def human_size(size):
    for unit in ('B', 'KB', 'MB', 'GB'):
        if size < 1024 or unit == 'GB':
            return f'{size:.0f} {unit}' if unit in ('B', 'KB') else f'{size:.1f} {unit}'
        size /= 1024
    return f'{size:.1f} GB'


def open_folder(path):
    path = Path(path)
    path.mkdir(parents=True, exist_ok=True)
    if WINDOWS:
        os.startfile(str(path))  # noqa: S606
    else:
        subprocess.Popen(['xdg-open', str(path)])


def adopt_region_saves():
    """Copies saves of another release (CUSA00002/...) into the shared CUSA00190 folder for each user
    that has none there yet (GOW3_SAVEDATA_ID). Nothing is moved or overwritten."""
    for user in (save_root() / 'savedata').glob('*'):
        target = user / TITLE_ID
        if not user.is_dir() or target.exists():
            continue
        source = next((user / i for i in sorted(OTHER_TITLE_IDS) if (user / i).is_dir()), None)
        if source:
            try:
                shutil.copytree(source, target)
            except OSError:
                shutil.rmtree(target, ignore_errors=True)


def prune_pad_recordings(keep=KEEP_PAD_RECORDINGS):
    """Only the newest `keep` runs keep their controller recording (the log folders stay: KEEP_LOGS)."""
    try:
        runs = sorted((p for p in LOGS_DIR.iterdir() if p.is_dir()), key=lambda p: p.name, reverse=True)
    except OSError:
        return
    kept = 0
    for run in runs:
        file = run / PAD_RECORDING
        if not file.is_file():
            continue
        kept += 1
        if kept > keep:
            try:
                file.unlink()
            except OSError:
                pass


def prune_logs():
    try:
        runs = sorted((p for p in LOGS_DIR.iterdir() if p.is_dir()), key=lambda p: p.name)
    except OSError:
        return
    for old in runs[:-KEEP_LOGS]:
        shutil.rmtree(old, ignore_errors=True)


# ---------------------------------------------------------------------------------------------
# Starting the game (used by the window in kzsf_web.py and by --play).

def game_env(settings, graphics, needs_update):
    """The game's environment for these options."""
    env = dict(os.environ)
    env.update({
        'GOW3_GAME_DIR': settings['game_dir'],
        'GOW3_DATA_DIR': str(USER_DIR),
        'GOW3_USER_DIR': str(PS4_DIR),
        'GOW3_CONFIG': str(SETTINGS_FILE),
        'GOW3_WINDOW_SIZE': settings.get('window_size') or '1920x1080',
        'GOW3_KEY_MAP': map_spec(settings['key_map'], 0),
        'GOW3_PAD_MAP': map_spec(settings['pad_map'], 1),
        'PYTHONIOENCODING': 'utf-8',
        # Pads SDL has no mapping for, set up by the player (kzsf_genpad.py): SDL reads this file at start.
        **({'SDL_GAMECONTROLLERCONFIG_FILE': pad_file} if (pad_file := kzsf_genpad.sdl_config_file(sys.modules[__name__])) else {}),
        'KZSF_OWL_VERSION': kzsf_platform.shown_version(sys.modules[__name__]),   # run.py writes it at the top of game.log
        # Sensitivity, fast turns, invert Y, FOV, dead zone, controller speaker and the quick
        # menu: the game reads them from gow3.ini (SHARED_SETTINGS), live.
        'GOW3_MOUSE_LOOK': '1' if settings.get('mouse_look', True) else '0',
        # "FPS log:" lines in game.log every 5 s (kzsf_report.benchmark), while the overlay shows.
        'GOW3_FPS_LOG': os.environ.get('GOW3_FPS_LOG', '1'),
        # Issue #18: when no upscaler can start for a scene above 1080p (the card is full), the next start with
        # the same choice draws a smaller scene (scripts/scene_fallback.py; Check my setup shows it, and undoes it).
        'GOW3_UPSCALER_FALLBACK': os.environ.get('GOW3_UPSCALER_FALLBACK', '1'),
        # An "Apply and restart" in the game ends it with code 75: game_ended starts it again.
        'GOW3_LAUNCHER_RESTART': '1',
        'GOW3_DISCORD': '1' if DISCORD_ID and settings.get('discord_rpc', False) else '0',
        'GOW3_DISCORD_ID': DISCORD_ID,
        'GOW3_DISCORD_DETAILS': DISCORD_DETAILS,
        'GOW3_DISCORD_IMAGE': DISCORD_IMAGE,
        'GOW3_SMART_PENDING': '1' if settings.get('smart_pending', True) else '0',
        # "Turn off overlays" (Graphics): the Vulkan loader skips every implicit layer for the game only
        # (ReShade, RivaTuner and recorder hooks), e.g. the black screen on Intel Arc with a ReShade layer.
        **({'VK_LOADER_LAYERS_DISABLE': '~implicit~'} if settings.get('overlays_off') else {}),
        # Intel compatibility (issue #14): auto = on for Intel graphics only. A variable set before the
        # launcher starts wins (test builds: GOW3_INTEL_VERTEX_STATIC and the other single switches
        # pass through untouched).
        'GOW3_INTEL_COMPAT': os.environ.get('GOW3_INTEL_COMPAT', intel_compat(settings)),

        # Precompile: every cached pipeline built before the game, on all but two cores.
        'GOW3_PRECOMPILE': os.environ.get(
            'GOW3_PRECOMPILE', '1' if settings.get('precompile', True) else '0'),
        'GOW3_PARALLEL_WARMUP': os.environ.get('GOW3_PARALLEL_WARMUP', '1'),
        # Performance (2026-10-21 measurements): the two-stage draw pipeline, and libc's copy
        # routine (0x3d99a2) writing next to a compute shader's output without a GPU readback.
        # A variable set before the launcher starts (test .bat files) wins.
        'GOW3_DRAW_PIPE': os.environ.get(
            'GOW3_DRAW_PIPE', '1' if settings.get('draw_pipe', True) else '0'),
        'GOW3_NOWAIT_WRITES': os.environ.get(
            'GOW3_NOWAIT_WRITES', '3d99a2' if settings.get('nowait_writes', True) else ''),
        # PR #96 (clearfeather): rwlock bookkeeping split over 256 locks instead of one.
        'GOW3_RWLOCK_FAST': os.environ.get(
            'GOW3_RWLOCK_FAST', '1' if settings.get('fast_locks', True) else '0'),
        # One save folder for every release of the game: switching region keeps the saves.
        'GOW3_SAVEDATA_ID': TITLE_ID,
        **kzsf_paths.game_env(sys.modules[__name__], settings),  # GOW3_CACHE_DIR / GOW3_SAVE_DIR when chosen
        'GOW3_LANGUAGE': os.environ.get('GOW3_LANGUAGE', str(game_language_id(settings))),
    })
    # Upscaling method (any saved value but 'patch'): above 1080p the game stays at 1080p (run.py
    # drops the patch) and FSR 3.1 reaches the output, with the UI and videos drawn at that size.
    # No host scene proxies (their round trips broke foliage lighting). The port jitters the scene
    # (its depth pre-pass included) for FSR / DLSS and skips the game's own temporal anti-aliasing
    # (run.py GOW3_GAME_TAA_PS); GOW3_JITTER=0 in the environment turns the jitter off.
    output = PORT_OUTPUTS.get(graphics['render_resolution'])
    method = settings.get('res_method', 'upscale')
    frame_gen = settings.get('frame_gen') if settings.get('frame_gen') in FRAME_GENS else 'off'
    # Frame generation at 1080p: FSR / DLSS as anti-aliasing at the game's own size (GOW3_NATIVE_AA),
    # the path frame generation takes its depth, motion and picture without UI from.
    # Quality modes (Graphics tab; GOW3_UPSCALE_QUALITY=<mode> overrides it for tests): the 3D
    # scene renders smaller (src/scene_res_hook.h), the UI and videos stay at the output size.
    quality = os.environ.get('GOW3_UPSCALE_QUALITY') or settings.get('upscale_quality', 'native')
    quality = quality if quality in UPSCALE_QUALITIES else 'native'
    # Multiplayer rooms (KZSF_PRIVATE_HTTP, launch_online_game): the full scene, FSR / DLSS as
    # anti-aliasing (the reduced-scene modes left the respawn menu's background in a corner).
    online = bool(os.environ.get('KZSF_PRIVATE_HTTP'))
    native_aa = graphics['render_resolution'] == 'native' and (
        frame_gen != 'off' or (method != 'patch' and (quality != 'native' or online)))
    if native_aa:
        output = '1920x1080'
    # Quality modes: the scene renders smaller (GOW3_RENDER_RES, read by the loader) and FSR / DLSS
    # reach the output.
    render = UPSCALE_RENDER.get(output or '', {}).get(quality, '1920x1080')
    if quality == 'full' and output:
        render = output
    # Ultrawide: always through the port (the classic patch cannot widen the view); the scene at
    # the output's shape, Hor+ by the loader.
    ultrawide = settings.get('ultrawide') if settings.get('ultrawide') in ULTRAWIDE else 'off'
    if ultrawide != 'off':
        output, native_aa = ultrawide, False
        method = method if method != 'patch' else 'upscale'
        render = ultrawide_scene(ultrawide, quality)
    # The game looks for XeSS only when this names its folder: set below for XeSS alone.
    env.pop('GOW3_XESS_DIR', None)
    # The same for AMD's FSR SDK DLLs (FSR 4.1.2): set below for 'fsr412' alone, and only when checked.
    # On Linux it is the player's own library or the included one (kzsf_fsr4lib), named whenever there is one: the in-game menu offers
    # it beside the others, and the graphics device is created ready for it.
    library = kzsf_fsr4lib.usable(settings, env) if kzsf_platform.native_linux() else None
    env.pop('GOW3_FFX_DIR', None)
    if library:
        env.update(kzsf_fsr4lib.game_env(library))
    if output and (method != 'patch' or native_aa):
        # DLSS falls back to FSR 3.1 by itself when the card or the DLLs cannot run it.
        # FSR 4 falls back to FSR 3.1 the same way (no INT8 support, files missing: fsr4_problem).
        upscaler = {'dlss': 'dlss', 'fsr4': 'fsr4'}.get(method, 'fsr3')
        # XeSS only when Intel's libxess.dll can start (kzsf_xess.py); without it, FSR 3.1 as before.
        xess = kzsf_xess.status(kzsf_xess.folder(PORT_DIR, settings)) if method == 'xess' else None
        if xess and xess['ok']:
            upscaler = 'xess'
            env.update(kzsf_xess.game_env(xess))
        # OWL: FSR 4.1.2 through AMD's SDK (experimental, untested on hardware) only when its DLLs are
        # downloaded and match their SHA-256 (kzsf_ffx.py); otherwise today's FSR 4, which falls back to
        # FSR 3.1 by itself. The game also falls back when the DLLs refuse the card.
        if method == 'fsr412':
            ready = library['ok'] if library else kzsf_ffx.status(FFX_DIR)['ok']
            upscaler = 'fsr412' if ready else 'fsr4'
            if ready and not library:
                env.update(kzsf_ffx.game_env(FFX_DIR))
        env.update({'GOW3_OUTPUT_RES': output, 'GOW3_UPSCALER': upscaler,
                    'GOW3_FSR4_DIR': os.environ.get('GOW3_FSR4_DIR', str(FSR4_DIR)),
                    'GOW3_SCENE_NATIVE': '1',
                    'GOW3_JITTER': os.environ.get('GOW3_JITTER', '1'),
                    'GOW3_FRAME_GEN': frame_gen})
        # Only DLSS makes more than one frame; the card's own limit is applied again in the game.
        try:
            env['GOW3_FRAME_GEN_MULTIPLIER'] = str(max(2, min(4, int(settings.get('frame_gen_multiplier', '2')))))
        except (TypeError, ValueError):
            env['GOW3_FRAME_GEN_MULTIPLIER'] = '2'
        if native_aa:
            env['GOW3_NATIVE_AA'] = '1'
        else:
            env.pop('GOW3_NATIVE_AA', None)
        if render != '1920x1080':
            env['GOW3_RENDER_RES'] = render
        else:
            env.pop('GOW3_RENDER_RES', None)
        # The mode this start applies: the in-game menu compares its choice with it.
        env['GOW3_UPSCALE_QUALITY'] = quality
    else:
        # 720p (the game's own patch) has no port-side frame path: no frame generation.
        env['GOW3_OUTPUT_RES'] = '1920x1080'
        env['GOW3_FRAME_GEN'] = 'off'
        for key in ('GOW3_UPSCALER', 'GOW3_SCENE_NATIVE', 'GOW3_JITTER', 'GOW3_NATIVE_AA', 'GOW3_RENDER_RES'):
            env.pop(key, None)
    # Base frame rate (Graphics, kzsf_fps): the game gets base x frames shown per game frame, through the
    # present thread; a 30 / 60 that is also Display's limit keeps the vblank pacing it has there.
    base_limit = kzsf_fps.shown_limit(settings, graphics)
    if base_limit is not None and not (base_limit in kzsf_fps.VBLANK_PACED and base_limit == graphics['fps_limit']):
        env['GOW3_VBLANK_HZ'] = '0'
        env['GOW3_FPS_LIMIT'] = FPS_LIMIT_WORDS.get(base_limit, base_limit)
    elif graphics['fps_limit'] in EXPERIMENTAL_FPS:
        env['GOW3_VBLANK_HZ'] = '0'
        env['GOW3_FPS_LIMIT'] = FPS_LIMIT_WORDS.get(graphics['fps_limit'], graphics['fps_limit'])
    else:
        env.pop('GOW3_VBLANK_HZ', None)
        env.pop('GOW3_FPS_LIMIT', None)
    if str(settings.get('gpu_index', 'auto')).isdigit():  # Advanced, several cards (kzsf_health.chosen_gpu)
        env['GOW3_GPU_ID'] = str(int(settings['gpu_index']))
    if BIG_PICTURE:  # the game borderless full screen rather than in a window
        env['GOW3_FULLSCREEN'] = '1'
    if needs_update and settings['update_dir']:
        env['GOW3_PATCH_DIR'] = str(update_folder_root(settings['update_dir']))
    else:
        env.pop('GOW3_PATCH_DIR', None)
    kzsf_dlc.environment(settings, env)
    # Linux: lsfg-vk (Lossless Scaling frame generation, an implicit Vulkan layer switched on by its own
    # per-game profiles) must never run on top of the game's frame generation.
    if not WINDOWS and env.get('GOW3_FRAME_GEN', 'off') != 'off':
        env['DISABLE_LSFGVK'] = '1'
    # One line near the top of game.log (run.py prints it): the choices behind this start, so a
    # report says which upscaler, frame generation, anti-aliasing and HDR ran.
    env['KZSF_SETTINGS_LINE'] = settings_line(settings, graphics, env)
    # Best on a PC with little RAM: one more line, so a report shows it was chosen there (kzsf_packram).
    env['KZSF_PACK_RAM_LINE'] = texture_pack_ram_line(settings)
    if not env['KZSF_PACK_RAM_LINE']:
        env.pop('KZSF_PACK_RAM_LINE')
    return env


def texture_pack_ram_line(settings, ram_mb=None):
    """'Texture pack Best chosen with 16 GB RAM (...)' while the Best pack is on with too little RAM, else ''."""
    try:
        _, preset = kzsf_health.active_texture_pack(sys.modules[__name__])
    except Exception:  # noqa: BLE001  (a broken settings.ini: no line, the start goes on)
        return ''
    if ram_mb is None:
        ram_mb = kzsf_packram.total_ram_mb()
    return kzsf_packram.log_line(preset, ram_mb, settings)


def settings_line(settings, graphics, env):
    """'Settings: upscaler fsr3, quality native, ...': what this start asks of the game, from the
    environment game_env made (the game logs what it could actually start below it)."""
    upscaler = env.get('GOW3_UPSCALER') or 'none'
    if env.get('GOW3_NATIVE_AA') == '1':
        upscaler += ' (as anti-aliasing at 1080p)'
    frame_gen = env.get('GOW3_FRAME_GEN', 'off')
    if frame_gen != 'off':
        frame_gen += f" {env.get('GOW3_FRAME_GEN_MULTIPLIER', '2')}x"
    on_off = lambda key: 'on' if str(graphics.get(key, '0')) == '1' else 'off'
    parts = [
        f'upscaler {upscaler}',
        f"quality {env.get('GOW3_UPSCALE_QUALITY', 'native')}",
        f"output {env.get('GOW3_OUTPUT_RES', '1920x1080')}",
        f'frame generation {frame_gen}',
        f"SMAA {on_off('smaa')}",
        f"FSR 1 {on_off('fsr1')}",
        f"sharpening {on_off('rcas')}",
        f"HDR {on_off('hdr_output')}",
        f"FPS limit {graphics.get('fps_limit', '60')}",
        f"vsync {on_off('vsync')}",
        f"Reflex {graphics.get('reflex', '0')}",
        f"Anti-Lag {on_off('anti_lag')}",
        f"overlays {'off' if settings.get('overlays_off') else 'on'}",
        f"Intel compatibility {env.get('GOW3_INTEL_COMPAT', 'auto')}",
    ]
    return 'Settings: ' + ', '.join(parts)


def online_module():
    """multiplayer/kz_online.py (private multiplayer, beta: the room services); None when the port has
    no multiplayer folder."""
    folder = PORT_DIR / 'multiplayer'
    if not (folder / 'kz_online.py').is_file():
        return None
    if str(folder) not in sys.path:
        sys.path.insert(0, str(folder))
    import kz_online
    return kz_online


def launch_online_game(settings, graphics, online):
    """The game in a multiplayer room (both launcher windows): this launcher's own --play with a user
    folder of its own (user/online/game: saves apart from the campaign; options and shader cache
    from this one). (process, logs folder); ValueError when the room is closed, OSError."""
    room_env = online.game_env(PS4_DIR)
    save_graphics(graphics)
    save_launcher(settings)
    user = USER_DIR / 'online' / 'game'
    user.mkdir(parents=True, exist_ok=True)
    for name in ('launcher.json', 'settings.ini'):
        if (USER_DIR / name).is_file():
            shutil.copyfile(USER_DIR / name, user / name)
    # The full scene (game_env then keeps FSR / DLSS as anti-aliasing): with a reduced-scene quality
    # mode the respawn menu drew its 3D background in a corner (gameplay was fine).
    options = json.loads((user / 'launcher.json').read_text(encoding='utf-8')) if (user / 'launcher.json').is_file() else {}
    options['upscale_quality'] = 'native'
    options['cache_dir'] = options['save_dir'] = ''  # the room has a profile and cache of its own (kzsf_paths)
    (user / 'launcher.json').write_text(json.dumps(options, indent=2), encoding='utf-8')
    if (user / 'settings.ini').is_file():
        ini = [line for line in (user / 'settings.ini').read_text(encoding='utf-8').splitlines()
               if not line.startswith('upscale_quality=')]
        (user / 'settings.ini').write_text('\n'.join(ini + ['upscale_quality=native']) + '\n', encoding='utf-8')
    env = dict(os.environ, KZSF_USER_DIR=str(user), **room_env)
    command = [sys.executable] if FROZEN else [sys.executable, str(Path(__file__).resolve())]
    command += ['--play', *folder_args()]
    return subprocess.Popen(command, cwd=str(PORT_DIR), env=env, stdin=subprocess.DEVNULL), user / 'logs'


def launch_game(settings, graphics, needs_update, notify=None):
    """Saves the options and starts the game: (process, game.log, errors.log, run folder); OSError.
    A game process from a start a moment ago is waited for first (kzsf_previous, issue #18); notify(text)
    says so once."""
    if WINDOWS and not os.environ.get('KZSF_NO_PREVIOUS_WAIT'):
        kzsf_previous.wait_for_previous(notify=(lambda: notify(tr('wait_previous'))) if notify else None)
    save_graphics(graphics)
    refused = note_language_crash(settings)  # before this run's folder exists: the run before it
    if 'fsr4_lib' in passed_folders and kzsf_platform.native_linux():
        kzsf_fsr4lib.first_use(settings)
    save_launcher(settings)  # the controls the game reads from gow3.ini (SHARED_SETTINGS)
    kzsf_undo.snapshot(sys.modules[__name__])
    run_dir = LOGS_DIR / time.strftime('%Y-%m-%d_%H-%M-%S')
    run_dir.mkdir(parents=True, exist_ok=True)
    prune_logs()
    adopt_region_saves()
    env = game_env(settings, graphics, needs_update)
    if env.get('GOW3_FFX_DIR') and kzsf_platform.native_linux():  # else the library writes it where the game runs
        env.setdefault('FSR4_VK_LOG_PATH', str(run_dir / 'fsr4-library.log'))
    # AMD FreeSync state for the pacing hint, from a helper process; off unless switched on (kzsf_amdvrr).
    amd_vrr_line = kzsf_amdvrr.environment(sys.modules[__name__], settings, graphics, env)
    if settings.get('pad_record', True):
        # Crash replay (B45): this run's buttons and sticks, numbers only, next to its log; the last 5 stay.
        prune_pad_recordings(KEEP_PAD_RECORDINGS - 1)
        env['GOW3_PAD_RECORD_AUTO'] = str(run_dir / PAD_RECORDING)
    else:
        env.pop('GOW3_PAD_RECORD_AUTO', None)
    out = open(run_dir / 'game.log', 'w', encoding='utf-8')
    err = open(run_dir / 'errors.log', 'w', encoding='utf-8')
    for line in kzsf_paths.fallback_texts(sys.modules[__name__], settings):
        out.write(f'Folders: {line}\n')
    # What this start asks for in one line (kzsf_fps.start_line), for reports like issue #14.
    out.write(kzsf_fps.start_line(settings, graphics, kzsf_fps.refresh_hz(sys.modules[__name__])) + '\n')
    if amd_vrr_line:
        out.write(amd_vrr_line + '\n')
    if settings.get('bad_languages'):
        out.write('Game language: set aside after the game stopped on its files: ' + ', '.join(settings['bad_languages'])
                  + (f' (the last run: {refused})' if refused else '') + '\n')
    out.flush()
    try:
        process = subprocess.Popen(run_command(), cwd=str(PORT_DIR), env=env, stdin=subprocess.DEVNULL,
                                   stdout=out, stderr=err, creationflags=NO_WINDOW)
    except OSError:
        out.close()
        err.close()
        raise
    return process, out, err, run_dir


def direct_play():
    """--play (issue #48, Steam and other front ends): the game with the saved options, no launcher
    window; waits for it (restarts included) and returns its exit code. None when the folders are
    not ready: the launcher opens instead."""
    settings, graphics = load_launcher(), load_graphics()
    ok, _, needs_update = check_game(settings['game_dir'], settings['update_dir'])
    if not ok:
        return None
    while True:
        process, out, err, run_dir = launch_game(settings, graphics, needs_update, notify=print)
        code = kzsf_undo.wait(sys.modules[__name__], process)
        out.close()
        err.close()
        if code != RESTART_CODE:
            break
        # "Apply and restart" in the game: the options it changed (gow3.ini) are read again.
        settings, graphics = load_launcher(), load_graphics()
    # As Launcher.game_ended: restore the options (kzsf_undo), else whether to open the logs.
    # Not in Big Picture mode, where a controller cannot answer: RecompLauncher shows the exit code itself.
    # KZSF_NO_DIALOGS: a run the launcher drives itself (the benchmark, kzsf_bench.GameDriver) stops the game.
    if code not in (0, None) and WINDOWS and not BIG_PICTURE and not os.environ.get('KZSF_NO_DIALOGS'):
        core = sys.modules[__name__]

        def ask(text):  # MB_YESNO | MB_ICONWARNING; IDYES
            return ctypes.windll.user32.MessageBoxW(None, text, 'Killzone Shadow Fall', 0x34) == 6
        undo = kzsf_undo.offer(core, code, run_dir)
        if undo and ask(undo):
            text = kzsf_undo.tr(core, 'restored' if kzsf_undo.restore(core) else 'failed')
            ctypes.windll.user32.MessageBoxW(None, text, 'Killzone Shadow Fall', 0x40)
        elif ask(game_ended_text(code, run_dir)):
            os.startfile(run_dir)
    return code


def main():
    global LANG
    if sys.argv[1:2] == ['--gpu-probe']:  # Check my setup asks Vulkan in a process of its own
        sys.exit(kzsf_health.probe_main(sys.argv[2:]))
    if sys.argv[1:2] == ['--amd-vrr-probe']:  # the Radeon driver's FreeSync state, in a process of its own
        sys.exit(kzsf_amdvrr.probe_main(sys.argv[2:]))
    open_log()
    if WINDOWS:
        # Single-threaded COM on the main thread, before anything loads .NET: the window loads
        # pythonnet, and .NET makes a thread with no COM mode multi-threaded (MTA), where
        # Windows' folder picker hangs (issue #2).
        try:
            ctypes.windll.ole32.CoInitializeEx(None, 0x2)  # COINIT_APARTMENTTHREADED
        except (AttributeError, OSError):
            pass
    args = sys.argv[1:]
    if args and args[0] in ('--run', '--script'):
        sys.exit(run_role(args))
    args = take_dropped_folder(take_folder_args(args))
    if RECOMPLAUNCHER:
        print(f"Started by RecompLauncher {os.environ.get('RECOMPLAUNCHER_VERSION', '')} "
              f"({os.environ.get('RECOMPLAUNCHER_MODE', 'desktop')}): OWL updates are off.")
    for key, folder in passed_folders.items():
        print(f'{key} from the command line: {folder}')
    settings = load_launcher()
    if 'game_dir' in passed_folders and args[:1] == ['--play']:  # RecompLauncher's Play: there is no page before it
        first_start(settings)
        save_launcher(settings)
    LANG = settings.get('language') or windows_language()
    # Big Picture mode goes straight to the game; the window opens only when a folder is not ready.
    if BIG_PICTURE or (args and args[0] in ('--play', '-play', '/play')):
        code = direct_play()
        if code is not None:
            sys.exit(code)
    if WINDOWS:
        try:
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except (AttributeError, OSError):
            pass
        try:  # its own taskbar button and icon, not Python's
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID('OWL.KillzoneShadowFall')
        except (AttributeError, OSError):
            pass
    if not WINDOWS:
        # Linux and the Steam Deck: the same page in the web browser (kzsf_browser.py); Edge WebView2 is a
        # Windows part. Steam's Game Mode has no browser to show it: there the game starts with --play.
        import kzsf_web
        if kzsf_web.run_browser(sys.modules[__name__]):
            return
        print('The launcher page could not be shown. It needs a desktop session with a web browser '
              '(Desktop Mode on a Steam Deck). The game itself starts with --play.')
        sys.exit(1)
    # The window (kzsf_web.py: HTML in Edge WebView2, part of Windows 10 and 11).
    try:
        import kzsf_web
        if kzsf_web.show(sys.modules[__name__]):
            return
        reason = getattr(kzsf_web, 'UNAVAILABLE_REASON', '') or tr('webview_blank')
    except Exception as error:  # noqa: BLE001
        import traceback
        traceback.print_exc()
        reason = f'{type(error).__name__}: {error}'
    print(f'Launcher window not available: {reason}')
    ctypes.windll.user32.MessageBoxW(None, tr('webview_needed', reason=reason, url=kzsf_health.WEBVIEW2_URL),
                                     'Killzone Shadow Fall OWL', 0x10)  # MB_ICONERROR
    sys.exit(1)


if __name__ == '__main__':
    main()
