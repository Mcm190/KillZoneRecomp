# SPDX-License-Identifier: GPL-2.0-or-later
"""Base frame rate and the screen's refresh rate, in plain words, for both launcher windows.

OWL's frame rate limit counts the frames SHOWN (generated ones included, like NVIDIA's own limiter:
gpu/shadps4/core/libraries/videoout/driver.cpp current_limit). Players think in the frame rate the
GAME runs at, so Graphics → Frame generation has a "Base frame rate": with frame generation on, the
limit the game gets is base × frames shown per game frame (2x / 3x / 4x); with it off, the base is the
plain limit. 'limit' (the default) keeps the Frame rate limit of Display as before, so settings.ini
and older launcher.json files mean what they meant.

The sentence under the control says what the game will do: "The game runs at 40 FPS, you see 80
(frame generation 2x)". It mirrors the game's own sums: the monitor limits (gow3_graphics.h
ResolveLimit) and the display cap with frame generation (driver.cpp frame_gen_cap).

The refresh rate is read the way the game reads it: the primary display's current mode (Windows
EnumDisplaySettings, which SDL_GetCurrentDisplayMode reports too); the last game.log's
"vblank follows the display refresh rate, N Hz" line when Windows does not say.
"""
import ctypes
import re

# The launcher.json key, its choices ('limit' = the Frame rate limit of Display; 'match' = the screen's refresh
# rate divided by the frames shown per game frame; '0' = unlimited).
BASE_FPS = ('limit', 'match', '30', '35', '40', '45', '50', '60', '0')
BASE_DEFAULT = 'limit'
# Options whose change changes the sentence (kzsf_web.Api.set sends it again).
KEYS = {'base_fps', 'fps_limit', 'frame_gen', 'frame_gen_multiplier', 'render_resolution', 'graphics_preset'}
# Shown limits the game paces on the display's vblank at the launcher's 30 / 60 (kzsf_launcher.EXPERIMENTAL_FPS).
VBLANK_PACED = ('30', '60')
# Frame generation and the game's own frame rate (owl-tools/research/OLDER-GPU-UPSCALE-FG.md 2.1): AMD advises 60
# before frame generation, Intel 40 at the least. Input delay follows the game's rate, not the frames shown.
FG_ADVISED = 60
FG_FLOOR = 40
REFRESH_LINE = re.compile(r'vblank follows the display refresh rate, (\d+) Hz')
# The game's own advice line (driver.cpp "Pacing advice:"), its numbers in brackets at the end.
ADVICE_LINE = re.compile(r'Pacing advice:.*\[avg=(\d+) limit=(\d+) hz=(\d+) suggest=(\d+)(?: game=(\d+))?(?: vrr=(\d))?'
                         r'(?: steady=(\d+))?(?: steady_game=(\d+))?\]')
# The launcher's own name of the vrr_screen setting (kzsf_web 'vrr_screen'), for the sentence that points at it.
VRR_SETTING = {'es': 'Mi pantalla tiene frecuencia variable', 'en': 'My screen has variable refresh'}

TEXTS = {
    'es': {
        'base_fps': 'Frames base del juego',
        'base_fps_limit': 'Seguir el límite de FPS (Pantalla)',
        'base_fps_match': 'Según mi monitor',
        'base_fps_unlimited': 'Sin límite',
        'base_fps_help': 'Los FPS a los que corre el propio juego. Con la generación de frames activa ves dos, tres '
                         'o cuatro veces más fotogramas, así que OWL pone el límite por ti. Una base pareja y más baja '
                         '(40 o 45) suele sentirse más fluida que una que sube y baja. 60 es lo mejor para la '
                         'generación de frames; por debajo de 40 el juego responde lento. «Según mi monitor» llena tu '
                         'pantalla: su frecuencia dividida por los fotogramas generados (144 Hz con 2x: el juego a '
                         'hasta 72).',
        'base_fps_display_note': 'Ahora el límite lo pone Frames base del juego (Gráficos → Generación de frames). '
                                 'Esta lista vuelve a contar cuando Frames base del juego está en «Seguir el límite '
                                 'de FPS».',
        'fps_fg': 'El juego corre a {game} FPS y ves {shown} (generación de frames {k}x).',
        'fps_fg_screen': 'El juego corre a unos {game} FPS y ves {shown} (generación de frames {k}x): la generación '
                         'de frames deja los fotogramas por debajo de lo que tu pantalla de {hz} Hz puede mostrar.',
        'fps_match': 'El juego corre a {game} FPS y ves hasta {shown}.',
        'fps_match_screen': 'El juego corre a {game} FPS y ves hasta {shown}: OWL deja la generación de frames un poco '
                            'por debajo de tu pantalla de {hz} Hz, para que no se pierdan fotogramas de forma despareja.',
        'fps_fixed': 'La generación de frames hace un {k}x fijo{why}: ves los FPS del juego por {k}, así que cuando el '
                     'juego baja, lo que ves baja con él. OWL no cambia el multiplicador sobre la marcha.',
        'fps_fixed_why': ' aquí (3x y 4x necesitan una GeForce RTX 50)',
        'fps_plain': 'El juego corre a hasta {game} FPS.',
        'fps_unlimited': 'Sin límite: el juego corre tan rápido como permite tu PC.',
        'fps_over_screen': ' Tu pantalla no puede mostrar más de {hz}.',
        'fps_refresh': 'Tu pantalla muestra hasta {hz} fotogramas por segundo; los que pasan de eso no se ven.',
        'fps_low_base': 'Menos de 40 FPS para el propio juego: la imagen se ve fluida, pero el juego responde lento '
                        '(el retraso sigue a los FPS del propio juego, no a los fotogramas que ves). AMD recomienda 60 '
                        'e Intel 40 como mínimo: elige una configuración más liviana o desactiva la generación de '
                        'frames.',
        'fps_60hz': 'En una pantalla de 60 Hz sin G-Sync / FreeSync, la generación de frames hace que el juego corra a '
                    '30: casi siempre es mejor sin ella.',
        'fps_vrr': 'Lo más fluido es una pantalla G-Sync / FreeSync (VRR): activa VRR y mantén los fotogramas que ves '
                   'por debajo de la frecuencia («Según mi monitor» lo hace). VSync activado cuando los FPS son '
                   'parejos, desactivado cuando suben y bajan.',
        'fps_advice': 'La última vez el juego mostró unos {avg} fotogramas por segundo en tu pantalla de {hz} Hz, por debajo '
                      'del límite de {limit}, y con VSync eso se ve irregular. Un límite de {suggest}{game} sería más '
                      'parejo{vrr}. Tu límite guardado no cambia.',
        'fps_advice_game': ' (el juego a {game})',
        'fps_advice_game_low': ' (el juego a {game}: poco para la generación de frames, así que sin ella ese límite '
                               'responde más rápido)',
        'fps_advice_vrr': '; tu pantalla admite G-Sync / VRR, que no estaba activo en el juego',
        'fps_advice_steady': 'La última vez el juego llegó a unos {avg} de los {limit} fotogramas por segundo que permite tu '
                             'límite, así que sus tiempos de fotograma variaron. Un límite parejo de unos {suggest}{game} '
                             'es lo que aguanta y sería más parejo. Tu límite guardado no cambia.',
        'fps_advice_either': 'La última vez el juego mostró unos {avg} fotogramas por segundo, por debajo del límite de '
                             '{limit}. Si tu pantalla usa FreeSync o G-Sync, lo mejor es un límite parejo de unos '
                             '{steady}{steady_game}; en una pantalla de frecuencia fija con VSync, {suggest}{game}. '
                             'Dile a OWL cuál tienes en "{setting}". Tu límite guardado no cambia.',
        'fps_advice_either_steady': 'La última vez el juego mostró unos {avg} fotogramas por segundo, por debajo del límite '
                                    'de {limit}. Si tu pantalla usa FreeSync o G-Sync, lo mejor es un límite parejo de '
                                    'unos {steady}{steady_game}. Dile a OWL cuál tienes en "{setting}". Tu límite '
                                    'guardado no cambia.',
        'fps_advice_either_fixed': 'La última vez el juego mostró unos {avg} fotogramas por segundo, por debajo del límite '
                                   'de {limit}. En una pantalla de frecuencia fija con VSync, un límite de '
                                   '{suggest}{game} sería más parejo; con FreeSync o G-Sync esto no aplica. Dile a OWL '
                                   'cuál tienes en "{setting}". Tu límite guardado no cambia.',
    },
    'en': {
        'base_fps': 'Base frame rate',
        'base_fps_limit': 'Follow the frame rate limit (Display)',
        'base_fps_match': 'Match my monitor',
        'base_fps_unlimited': 'Unlimited',
        'base_fps_help': 'The frame rate the game itself runs at. With frame generation on, you see two, three '
                         'or four times as many frames, so OWL sets the limit for you. A steady lower base (40 or '
                         '45) often feels smoother than a base that jumps around. 60 is best for frame generation; under 40 the game '
                         'answers slowly. "Match my monitor" fills your screen: its refresh '
                         'rate divided by the frames generated (144 Hz with 2x: the game at up to 72).',
        'base_fps_display_note': 'Base frame rate (Graphics → Frame generation) sets the limit now. This list '
                                 'counts again when Base frame rate is "Follow the frame rate limit".',
        'fps_fg': 'The game runs at {game} FPS, you see {shown} (frame generation {k}x).',
        'fps_fg_screen': 'The game runs at about {game} FPS, you see {shown} (frame generation {k}x): frame '
                         'generation keeps the frames under what your {hz} Hz screen can show.',
        'fps_match': 'The game runs at {game} FPS, you see up to {shown}.',
        'fps_match_screen': 'The game runs at {game} FPS, you see up to {shown}: OWL keeps frame generation a little '
                            'under your {hz} Hz screen, so no frames are dropped unevenly.',
        'fps_fixed': 'Frame generation makes a fixed {k}x{why}: you see the game\'s frame rate times {k}, so when '
                     'the game dips, what you see dips with it. OWL does not change the multiplier on the fly.',
        'fps_fixed_why': ' here (3x and 4x need a GeForce RTX 50)',
        'fps_plain': 'The game runs at up to {game} FPS.',
        'fps_unlimited': 'No limit: the game runs as fast as your PC allows.',
        'fps_over_screen': ' Your screen cannot show more than {hz}.',
        'fps_refresh': 'Your screen shows up to {hz} frames per second; frames above that are not seen.',
        'fps_low_base': 'Under 40 FPS for the game itself: the picture looks smooth, but the game answers slowly '
                        '(input delay follows the game\'s own frame rate, not the frames you see). AMD advises 60, '
                        'Intel 40 at the least: pick a lighter setup, or turn frame generation off.',
        'fps_60hz': 'On a 60 Hz screen without G-Sync / FreeSync, frame generation means the game runs at 30: you are '
                    'usually better off without it.',
        'fps_advice': 'Last time the game showed about {avg} frames a second on your {hz} Hz screen, under the {limit} '
                      'limit, and with VSync that looks uneven. A limit of {suggest}{game} would be steadier{vrr}. Your '
                      'saved limit is not changed.',
        'fps_advice_game': ' (the game itself at {game})',
        'fps_advice_game_low': ' (the game itself at {game}: low for frame generation, so with it off that limit '
                               'answers faster)',
        'fps_advice_vrr': '; your screen can do G-Sync / VRR, which was not active for the game',
        'fps_advice_steady': 'Last time the game reached about {avg} of the {limit} frames a second your limit allows, '
                             'so its frame times varied. A steady limit around {suggest}{game} is what it holds and '
                             'would be steadier. Your saved limit is not changed.',
        'fps_advice_either': 'Last time the game showed about {avg} frames a second, under the {limit} limit. If your '
                             'screen uses FreeSync or G-Sync, a steady limit around {steady}{steady_game} works best; '
                             'on a fixed-refresh screen with VSync, {suggest}{game}. Tell OWL which one you have under '
                             '"{setting}". Your saved limit is not changed.',
        'fps_advice_either_steady': 'Last time the game showed about {avg} frames a second, under the {limit} limit. If '
                                    'your screen uses FreeSync or G-Sync, a steady limit around {steady}{steady_game} '
                                    'works best. Tell OWL which screen you have under "{setting}". Your saved limit is '
                                    'not changed.',
        'fps_advice_either_fixed': 'Last time the game showed about {avg} frames a second, under the {limit} limit. On a '
                                   'fixed-refresh screen with VSync a limit of {suggest}{game} would be steadier; with '
                                   'FreeSync or G-Sync this does not apply. Tell OWL which screen you have under '
                                   '"{setting}". Your saved limit is not changed.',
        'fps_vrr': 'Smoothest with a G-Sync / FreeSync (VRR) screen: turn VRR on and keep the frames you see under the '
                   'refresh rate ("Match my monitor" does that). VSync on when the frame rate is steady, off when it '
                   'jumps around.',
    },
}


def tr(lang, key, **values):
    text = TEXTS.get(lang, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def base_fps(settings):
    value = str(settings.get('base_fps', BASE_DEFAULT))
    return value if value in BASE_FPS else BASE_DEFAULT


def shown_per_game_frame(settings, graphics):
    """Frames shown per game frame at the next start: 1 without frame generation (or at 720p, the game's
    own patch, which has no frame path: kzsf_launcher.game_env), 2 with FSR, 2-4 with DLSS (the saved
    multiplier, as GOW3_FRAME_GEN_MULTIPLIER gets it)."""
    frame_gen = settings.get('frame_gen')
    if frame_gen not in ('fsr3', 'dlss') or graphics.get('render_resolution') == '720p':
        return 1
    if frame_gen == 'fsr3':
        return 2
    try:
        return max(2, min(4, int(str(settings.get('frame_gen_multiplier', '2')).strip().rstrip('xX'))))
    except ValueError:
        return 2


def shown_limit(settings, graphics):
    """The Frame rate limit value the game gets, as the launcher's FPS_LIMITS spell it, or None for the
    Frame rate limit of Display (base 'limit'). Base × frames shown; '0' stays unlimited."""
    base = base_fps(settings)
    if base == BASE_DEFAULT:
        return None
    if base in ('0', 'match'):
        # Match my monitor: the screen's refresh rate as the limit of frames shown; the game divides it by the
        # frames per game frame itself (driver.cpp current_limit: refresh / N, rounded down).
        return '0' if base == '0' else '-1'
    return str(int(base) * shown_per_game_frame(settings, graphics))


def resolve(limit, hz):
    """Frames per second a limit value means on a screen of hz (gow3_graphics.h ResolveLimit)."""
    hz = float(hz) if hz and hz >= 24 else 60.0
    limit = int(limit)
    if limit >= 0:
        return limit
    if limit == -1:
        return int(hz + 0.5)
    if limit == -2:
        return max(int(hz / 2 + 0.5), 15)
    if limit == -3:
        return max(int(hz - hz * hz / 3600), 24)
    return 0


def plan(settings, graphics, hz):
    """{'game', 'shown', 'k', 'screen_cap'}: frames per second the game runs at and the frames shown (0 =
    no limit), frames shown per game frame, and whether the display cap of frame generation decided it.
    hz is the refresh rate (None: 60, as the game assumes)."""
    k = shown_per_game_frame(settings, graphics)
    value = shown_limit(settings, graphics)
    limit = resolve(value if value is not None else graphics.get('fps_limit', '60'), hz)
    game_hz = max(int(hz or 60), 60)  # the game never plans below 60 Hz (gow3gpu.cpp Gow3DisplayRefreshHz)
    if k == 1:
        return {'game': limit, 'shown': limit, 'k': 1, 'screen_cap': False}
    cap = int(max(30.0, (game_hz - game_hz * game_hz / 3600) / k))
    game = max(limit // k, 1) if limit else 0
    capped = not game or game > cap
    game = cap if capped else game
    return {'game': game, 'shown': game * k, 'k': k, 'screen_cap': capped}


def sentence(lang, settings, graphics, hz):
    p = plan(settings, graphics, hz)
    if p['k'] > 1 and base_fps(settings) == 'match':
        key = 'fps_match_screen' if p['screen_cap'] and hz else 'fps_match'
        return tr(lang, key, game=p['game'], shown=p['shown'], hz=hz)
    if p['k'] > 1:
        key = 'fps_fg_screen' if p['screen_cap'] and hz else 'fps_fg'
        return tr(lang, key, game=p['game'], shown=p['shown'], k=p['k'], hz=hz)
    if not p['game']:
        return tr(lang, 'fps_unlimited') + (tr(lang, 'fps_over_screen', hz=hz) if hz else '')
    text = tr(lang, 'fps_plain', game=p['game'])
    return text + (tr(lang, 'fps_over_screen', hz=hz) if hz and p['game'] > hz else '')


# -- the screen's refresh rate ------------------------------------------------------------------

def _windows_refresh():
    """The primary display's refresh rate from Windows (EnumDisplaySettingsW, ENUM_CURRENT_SETTINGS); None
    when it does not say (0 / 1 mean "the hardware's default")."""
    try:
        mode = ctypes.create_string_buffer(220)  # DEVMODEW
        ctypes.memmove(ctypes.addressof(mode) + 68, ctypes.byref(ctypes.c_ushort(220)), 2)  # dmSize
        if not ctypes.windll.user32.EnumDisplaySettingsW(None, -1, mode):
            return None
        rate = int.from_bytes(mode.raw[184:188], 'little')  # dmDisplayFrequency
    except (AttributeError, OSError, ValueError):
        return None
    return rate if 24 <= rate <= 1000 else None


def _log_refresh(logs_dir):
    """The rate the game printed in the newest game.log that has the line; None without one."""
    try:
        runs = sorted((p for p in logs_dir.iterdir() if p.is_dir()), key=lambda p: p.name, reverse=True)
    except OSError:
        return None
    for run in runs[:5]:
        try:
            with open(run / 'game.log', 'rb') as f:
                head = f.read(512 * 1024).decode('utf-8', 'replace')
        except OSError:
            continue
        found = REFRESH_LINE.search(head)
        if found:
            return int(found.group(1))
    return None


_cached = []


def refresh_hz(core, fresh=False):
    """The screen's refresh rate in Hz, or None when neither Windows nor a game.log says. Read once per
    launcher (fresh=True reads again)."""
    if fresh or not _cached:
        _cached[:] = [_windows_refresh() or _log_refresh(core.LOGS_DIR)]
    return _cached[0]


def last_advice(logs_dir):
    """The numbers of the newest game.log's last "Pacing advice:" line (avg, limit, hz, suggest, game, vrr, steady,
    steady_game), or None. suggest / game: the fixed-refresh hint (a divisor of the refresh rate) and the game's own
    rate at it with frame generation (0 without). steady / steady_game: the hint for a variable-refresh screen. vrr:
    0 a fixed-refresh screen, 1 the same on a screen that can do variable refresh (not active for the game), 2 a
    variable-refresh screen (steady hint only), 3 the game could not tell (both hints may be there). Only the last
    session counts; the file's tail (2 MB) is read."""
    try:
        runs = sorted((p for p in logs_dir.iterdir() if p.is_dir()), key=lambda p: p.name, reverse=True)
    except OSError:
        return None
    for run in runs[:1]:
        try:
            with open(run / 'game.log', 'rb') as f:
                f.seek(0, 2)
                f.seek(max(0, f.tell() - 2 * 1024 * 1024))
                tail = f.read().decode('utf-8', 'replace')
        except OSError:
            return None
        found = ADVICE_LINE.findall(tail)
        if not found:
            return None
        avg, limit, hz, suggest, game, vrr, steady, steady_game = (int(v or 0) for v in found[-1])
        if vrr == 2 and not steady:  # a line without the steady fields: its suggestion is the steady one
            suggest, game, steady, steady_game = 0, 0, suggest, game
        return avg, limit, hz, suggest, game, vrr, steady, steady_game
    return None


def advice(core):
    """The one plain line about the last session's pacing, or None."""
    found = last_advice(core.LOGS_DIR)
    if not found:
        return None
    avg, limit, hz, suggest, game, vrr, steady, steady_game = found
    limit = limit or hz  # no limit set: the screen's refresh rate is the cap
    game_text = tr(core.LANG, 'fps_advice_game_low' if game < FG_FLOOR else 'fps_advice_game', game=game) if game else ''
    steady_text = tr(core.LANG, 'fps_advice_game', game=steady_game) if steady_game else ''
    if vrr == 2:
        return tr(core.LANG, 'fps_advice_steady', avg=avg, limit=limit, suggest=steady, game=steady_text) if steady else None
    if vrr == 3:
        key = 'fps_advice_either' if steady and suggest else 'fps_advice_either_steady' if steady else 'fps_advice_either_fixed'
        if not steady and not suggest:
            return None
        return tr(core.LANG, key, avg=avg, limit=limit, suggest=suggest, game=game_text, steady=steady,
                  steady_game=steady_text, setting=VRR_SETTING.get(core.LANG, VRR_SETTING['en']))
    return tr(core.LANG, 'fps_advice', avg=avg, limit=limit, hz=hz, suggest=suggest, game=game_text,
              vrr=tr(core.LANG, 'fps_advice_vrr') if vrr else '') if suggest else None


def fixed_note(lang, settings, graphics, fg_max=2):
    """The honest line under frame generation: the multiplier is fixed (FSR 3.1 and DLSS on RTX 40 only make 2x),
    so the frames shown follow the game's frame rate. None without frame generation."""
    k = shown_per_game_frame(settings, graphics)
    if k == 1:
        return None
    why = tr(lang, 'fps_fixed_why') if k == 2 and (settings.get('frame_gen') == 'fsr3' or fg_max <= 2) else ''
    return tr(lang, 'fps_fixed', k=k, why=why)


def warning(lang, settings, graphics, hz):
    """The warning under frame generation, or None: a 60 Hz screen (the game at 30), or a game frame rate under
    FG_FLOOR that the options ask for."""
    p = plan(settings, graphics, hz)
    if p['k'] == 1:
        return None
    if hz and hz <= 61:
        return tr(lang, 'fps_60hz')
    if p['game'] and p['game'] < FG_FLOOR:
        return tr(lang, 'fps_low_base')
    return None


def view(core, settings, graphics, fg_max=2):
    """What the pages show: the sentence, the frame generation note, warning and VRR advice, and the screen line
    (None when not shown)."""
    hz = refresh_hz(core)
    fg = shown_per_game_frame(settings, graphics) > 1
    return {'text': sentence(core.LANG, settings, graphics, hz), 'hz': hz,
            'note': fixed_note(core.LANG, settings, graphics, fg_max),
            'warn': warning(core.LANG, settings, graphics, hz),
            'vrr': tr(core.LANG, 'fps_vrr') if fg and not (hz and hz <= 61) else None,
            'refresh': tr(core.LANG, 'fps_refresh', hz=hz) if hz else None,
            'advice': advice(core)}


METHOD_NAMES = {'upscale': 'FSR 3.1', 'fsr4': 'FSR 4', 'dlss': 'DLSS', 'xess': 'XeSS', 'fsr412': 'FSR 4.1.2'}
LATENCY = {'0': 'off', '1': 'Reflex on', '2': 'Reflex on + boost'}


def start_line(settings, graphics, hz):
    """One game.log line the launcher writes before the game starts (OLDER-GPU-UPSCALE-FG.md item 7): what it asked
    for. The game's own lines (Upscaler:, Frame generation:, Reflex:, Swapchain:) say what it then got."""
    render = graphics.get('render_resolution', 'native')
    quality = settings.get('upscale_quality', 'native')
    k = shown_per_game_frame(settings, graphics)
    method = METHOD_NAMES.get(settings.get('res_method'), str(settings.get('res_method')))
    if render == '720p':
        upscaler = 'none (the game\'s 720p)'
    elif render == 'native' and quality == 'native' and k == 1:
        upscaler = 'none (native 1080p)'
    else:
        upscaler = f'{method} {quality}' + ('' if render == 'native' else f' to {render}')
    fg = 'off' if k == 1 else f"{settings.get('frame_gen', '').upper().replace('FSR3', 'FSR 3.1')} {k}x"
    value = shown_limit(settings, graphics)
    source = 'Display limit' if value is None else f'base {base_fps(settings)}'
    value = graphics.get('fps_limit', '60') if value is None else value
    p = plan(settings, graphics, hz)
    shown = 'unlimited' if not p['shown'] else str(p['shown'])
    game = 'unlimited' if not p['game'] else str(p['game'])
    latency = LATENCY.get(str(graphics.get('reflex', '0')), 'off')
    if str(graphics.get('anti_lag', '0')) == '1':
        latency = 'Anti-Lag 2 on' if latency == 'off' else latency + ', Anti-Lag 2 on'
    vsync = 'on' if str(graphics.get('vsync', '1')) == '1' else 'off'
    return (f'Launcher: start settings: upscaler {upscaler}; frame generation {fg}; shown limit {shown} '
            f'({source}, value {value}); game frame rate {game}; vsync {vsync}, present mode '
            f'{graphics.get("present_mode", "auto")}; latency {latency}; screen {hz or "unknown"} Hz')
