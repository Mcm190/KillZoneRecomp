# SPDX-License-Identifier: GPL-2.0-or-later
"""Settings for this PC: a 60-second benchmark and a rules table (backlog B08 + B44,
owl-tools/research/WAVE2-LAUNCHER.md).

The benchmark is ONE game start in kzsf_bench's sandbox user folder (copies of the player's settings and
saves, the player's own shader cache; the real files are never written). The game's own menu pages start
Offline Botzone by their own timers (GOW3_BOTZONE_AUTO, src/runtime_owl_menu.c, as tools/botzone_sweep.ps1
does): nothing is pressed, so the game window does not need to be in front. From the spawn it waits for the
level to draw, settles, measures MEASURE_SECONDS from game.log's Pacing and GPU busy lines (kzsf_bench.measure)
and stops the game.

The rules (recommend) start from what the launcher already knows about the card (kzsf_launcher.auto_preset,
launcher/data/vram_tiers.json) and change it by what was measured. Every rule names its evidence (RULES);
where a number is worked out rather than measured, the line says "estimate".

Split so that tests run everything but the game: pc() (what the rules look at), recommend() (the rules),
QuickRunner (the steps, timeouts and failures, with a driver), BotzoneDriver (the real game).
core is the kzsf_launcher module.
"""
import os
import re
import subprocess
import sys
import time
from pathlib import Path

import kzsf_bench

TILE = 6                  # Botzone map grid place 6 = mp_06: 1 new shader key in 4 min of the sweep (fewest compiles)
BOTS = 11                 # as the sweep that stayed alive 4 min on every map (owl-tools/botzone14/sweep)
MEASURE_SECONDS = 60
SETTLE_SECONDS = 10       # after the level draws, before measuring
START_TIMEOUT = 120       # "Botzone auto: on" (printed when the main menu page is served), counted from the last
                          # shader warm-up line: the warm-up of a first start runs before the menu (5+ minutes
                          # with an empty cache, 2026-12-25 run on owl-test-14wave2l)
WARMUP_MARKS = ('Pipeline warm-up:', 'Shader warm-up', 'Pipeline binary cache:')
# Lines that mean shaders are really being built (a first start, or after a driver update). A warm cache prints
# warm-up lines too ("0 compiled", "seeded already", 2026-12-25 runs 2-3): the wait still follows them, but the
# player is told about it only when this matches.
BUILDING = re.compile(r'Shader warm-up seed: list|Pipeline binary cache: \d+ hits, [1-9]\d* compiled')
WARMUP_CAP = 20 * 60      # a first start on a slow PC: never wait longer than this for the menu
MAP_TIMEOUT = 600         # the shader warm-up of a first start can be long, then the menu timer and the map
SPAWN_TIMEOUT = 240
LEVEL_DRAWS = kzsf_bench.LEVEL_DRAWS
TARGET_FPS = kzsf_bench.TARGET_FPS
HOLD_SHARE = kzsf_bench.HOLD_SHARE
GPU_BOUND = 85            # GPU busy at or over this %: the graphics card is the limit
CPU_BUSY = kzsf_bench.CPU_BUSY
FG_FLOOR = 40             # kzsf_fps.FG_FLOOR: no frame generation under this game frame rate
FG_MIN_HZ = 100           # frame generation only on a screen this fast (60 Hz: it would mean a 30 FPS game)
FG_GPU_FACTOR = 0.85      # game frames kept when the GPU was the limit (4090, native 4K: 63.4 -> 54.0)
FG_VRAM_MB = 1500         # frame generation's video memory (native 4K: 9.2 -> 10.2 GB, 4:1 6.4 -> 8.6 GB)
HEADROOM = 0.75           # a higher scene size only when its estimate fits this share of the frame time
FIXED_MPIX = 1.68         # GPU time per frame ~ (FIXED_MPIX + scene megapixels): 4090 1080p 5.8 ms, 4K 15.4 ms
STEADY_30 = kzsf_bench.STEADY_30
BASES = kzsf_bench.BASES
QUALITY_LADDER = ('ultra', 'performance', 'balanced', 'quality', 'native', 'full')
FLOOR = 'performance'     # the smallest scene picked unless even it misses 30 FPS (Ultra Performance is for 8K)
OUTPUT_LADDER = ('native', '1440p', '1800p', '4K')   # render_resolution values, smallest output first
TEXPACK_NAMES = {'OWL AI pack - Quick': 'quick', 'OWL AI pack - Balanced': 'balanced', 'OWL AI pack - Best': 'best'}
PACK_ORDER = ('quick', 'balanced', 'best')

# The rules and where each comes from (shown under "Why" on the results page, and in the text export).
# The test plays Offline Botzone (mp_03's spawn area), much lighter on the graphics card than the campaign's
# heaviest spots. GPU busy per game frame on the RTX 4090, same build: (scene megapixels, Botzone ms, campaign
# chapter 2:2 ms). Botzone: the 2026-12-25 real runs (owl-tools/wave2l-14/run2: 1080p scene 3.0 ms; run3: native
# 4K 3.98 ms). Campaign: NATIVE4K-FG120.md (1080p native 5.8 ms, native 4K 15.4 ms). The ratio is a property of
# the content, not of the card; other cards are assumed to share it (one card measured).
HEAVY_POINTS = ((2.07, 3.0, 5.8), (8.29, 3.98, 15.4))

RULES = {
    'heavy': 'The test map is light: its graphics work is scaled to the campaign\'s heaviest spot (chapter 2:2) by '
             'scene size, from the RTX 4090 (Botzone 3.0 / 3.98 ms vs campaign 5.8 / 15.4 ms per frame at a 1080p / '
             'native 4K scene; NATIVE4K-FG120.md and the 2026-12-25 runs). One card measured.',
    'upscaler': 'DLSS on GeForce RTX, FSR 4 on Radeon RX 9000, the game\'s own 1080p on Radeon RX 5000/6000 '
                '(no FSR 3.1 there), FSR 3.1 elsewhere: kzsf_launcher.auto_preset, issue #14 and the RDNA 1/2 reports. '
                'Never XeSS (not tested on Intel Arc) or FSR 4.1.2 (experimental, untested).',
    'preset': 'The graphics preset from the video memory: launcher/data/vram_tiers.json (graphics_preset).',
    'output': 'The largest output size the screen shows and the video memory allows: vram_tiers.json '
              '(render_resolution), RENDER-SIZE-4K-QUALITY.md.',
    'scale': 'Scene size up or down by an estimate: GPU time per frame grows with (1.68 + scene megapixels), '
             'from the RTX 4090 measurements (1080p native 5.8 ms, native 4K 15.4 ms; NATIVE4K-FG120.md).',
    'fg': 'Frame generation only with a game frame rate of 40 or more (kzsf_fps.FG_FLOOR; AMD and Intel advise '
          '40-60) and a screen of 100 Hz or more; it costs about 15 % of the game frames when the graphics card is '
          'the limit and 1-2 GB of video memory (NATIVE4K-FG120.md findings 3 and 4).',
    'fg_present': 'Frame generation with VSync (FIFO): with immediate present the game rate halved '
                  '(NATIVE4K-FG120.md finding 2); Present mode Auto picks FIFO with frame generation.',
    'base': 'Base frame rate = the highest of 30/35/40/45/50/60 under the 1% low, so the frames stay even '
            '(owl-1.4 Base frame rate: 40 and 35 held exactly at 1080p, NATIVE4K-FG120.md addendum).',
    'floor': 'Never under Performance (half the output size per side) unless even that misses 30 FPS: Ultra '
             'Performance is meant for 8K outputs (DLSS and FSR guidance).',
    'limit30': 'Under 45 FPS in busy moments a 30 FPS limit feels steadier than a jumping rate '
               '(BENCHMARK-DESIGN.md "Choosing").',
    'cpu': 'GPU busy under 70 % while slow: the processor is the limit and a smaller scene does not help '
           '(kzsf_session / BENCHMARK-DESIGN.md).',
    'pack': 'The AI texture pack tier by video memory: vram_tiers.json (texture_pack: Balanced 7.5 GB, Best 12 GB), '
            'with frame generation\'s share taken off first.',
    'vram': 'Video memory refused by the budget during the run: one preset lower and no texture pack '
            '(LOW-VRAM-MODE.md).',
    'deck': 'Steam Deck: the Deck profile, as measured on a Deck LCD on 2026-12-27 (720p with FSR 1 and a 30 FPS limit '
            'held 30; the game\'s own 1080p ran 22 FPS and FSR 3.1 28 in the heaviest view; no lower setting bought '
            'a margin; DECK-SETTINGS-LADDER-1227.md). One Deck measured. The test map is not used to step the scene '
            'there: its scaling comes from an RTX 4090.',
}

TEXTS = {
    'es': {
        'title': 'Prueba de 60 segundos',
        'intro': 'OWL abre el juego una vez (unos {minutes} minutos en total), entra solo en Botzone sin conexión '
                 'y mide 60 segundos de juego. Con eso elige los ajustes para este PC. Tus ajustes y partidas no '
                 'se tocan hasta que pulses «Usar estos ajustes».',
        'hands_off': 'No hace falta pulsar nada. Para parar, cierra la ventana del juego o pulsa «Parar».',
        'step_shaders': 'preparando los shaders (solo la primera vez; puede tardar unos minutos)',
        'step_start': 'abriendo el juego', 'step_menu': 'entrando en Botzone', 'step_load': 'cargando el mapa',
        'step_measure': 'midiendo (60 s)', 'step_stop': 'cerrando el juego',
        'running': 'Prueba: {what}…',
        'closed': 'El juego se cerró (código {code})', 'old_build': 'Este juego no arranca Botzone solo',
        'missed': 'El mapa no cargó', 'nodata': 'No se pudo medir', 'stopped': 'Parada',
        'kicked': 'El juego echó al jugador por inactividad',
        'measured': 'Medido: {fps} FPS de media, {low} FPS en los momentos más cargados (1 % bajo), tarjeta '
                    'gráfica ocupada {busy}.',
        'measured_at': 'con {setup}',
        'not_measured': 'Sin medición: estos ajustes salen solo de la tarjeta gráfica y su memoria.',
        'pick_holds': 'Este PC mantiene {target} FPS con estos ajustes.',
        'heavy': 'El mapa de la prueba es ligero: las zonas más pesadas de la campaña piden unas {k} veces su trabajo '
                 'gráfico con esta escena, así que OWL cuenta con unos {fps} FPS allí ({low} en los momentos más '
                 'cargados).',
        'pick_up': 'Hay margen: la escena sube a {quality} (estimación: unos {fps} FPS de media).',
        'pick_down': 'Para llegar a {target} FPS la escena baja a {quality} (estimación: unos {fps} FPS de media).',
        'pick_fg': 'Generación de cuadros: el juego hace {base} FPS y ves unos {shown} en tu pantalla de {hz} Hz.',
        'pick_30': 'En los momentos más cargados baja de 45 FPS: límite de 30 FPS para cuadros regulares.',
        'pick_slow': 'Con estos ajustes, unos {fps} FPS en los momentos más cargados.',
        'pick_cpu': 'El límite es el procesador (la tarjeta gráfica estuvo ocupada el {busy} %): bajar los '
                    'gráficos ayuda poco.',
        'pick_vram': 'Faltó memoria de vídeo durante la prueba: un preset menos y sin pack de texturas.',
        'pick_present': 'Modo de presentación: Automático (VSync con generación de cuadros).',
        'pick_pack': 'Tienes instalado «{name}»: puedes activarlo con esta tarjeta.',
        'pick_pack_off': 'El pack de texturas «{name}» pide más memoria de vídeo de la que queda: se apaga.',
        'no_fg_hz': 'Sin generación de cuadros: con {hz} Hz el juego bajaría a {half} FPS.',
        'no_fg_card': 'Sin generación de cuadros: estas Radeon no tienen FSR 3.1 en OWL.',
        'no_fg_base': 'Sin generación de cuadros: el juego no llega a 40 FPS, poca base para ella.',
        'no_fg_vram': 'Sin generación de cuadros: pide 1-2 GB más de memoria de vídeo, y ya faltó en la prueba.',
        'pick_30_keep': 'Con el límite de 30 FPS la escena se queda en {quality}.',
        'vram_auto': 'Memoria de vídeo: OWL cuenta con {gb} GB (Avanzado > Presupuesto de memoria de vídeo).',
        'deck_profile': 'Steam Deck: el perfil de la Deck es el ajuste medido en una Deck: 720p con FSR 1, límite de '
                        '30 FPS, sin FSR 3.1 y sin generación de cuadros.',
        'estimate': 'estimación',
    },
    'en': {
        'title': '60-second test',
        'intro': 'OWL opens the game once (about {minutes} minutes in all), goes into Offline Botzone by itself '
                 'and measures 60 seconds of play. From that it picks the settings for this PC. Your settings and '
                 'saves are not touched until you click "Use these settings".',
        'hands_off': 'You do not need to press anything. To stop, close the game window or click "Stop".',
        'step_shaders': 'preparing the shaders (first start only; this can take a few minutes)',
        'step_start': 'opening the game', 'step_menu': 'going into Botzone', 'step_load': 'loading the map',
        'step_measure': 'measuring (60 s)', 'step_stop': 'closing the game',
        'running': 'Test: {what}…',
        'closed': 'The game closed (code {code})', 'old_build': 'This game does not start Botzone by itself',
        'missed': 'The map did not load', 'nodata': 'Nothing could be measured', 'stopped': 'Stopped',
        'kicked': 'The game removed the player for not moving',
        'measured': 'Measured: {fps} FPS on average, {low} FPS in the busiest moments (1% low), graphics card '
                    'busy {busy}.',
        'measured_at': 'with {setup}',
        'not_measured': 'Not measured: these settings come from the graphics card and its memory only.',
        'pick_holds': 'This PC holds {target} FPS with these settings.',
        'heavy': 'The test map is light: the heaviest campaign spots need about {k}x its graphics work at this scene, '
                 'so OWL plans with about {fps} FPS there ({low} in the busiest moments).',
        'pick_up': 'There is room to spare: the scene goes up to {quality} (estimate: about {fps} FPS on average).',
        'pick_down': 'To reach {target} FPS the scene goes down to {quality} (estimate: about {fps} FPS on average).',
        'pick_fg': 'Frame generation: the game makes {base} FPS and you see about {shown} on your {hz} Hz screen.',
        'pick_30': 'In the busiest moments it drops under 45 FPS: a 30 FPS limit keeps the frames even.',
        'pick_slow': 'With these settings, about {fps} FPS in the busiest moments.',
        'pick_cpu': 'Your processor is the limit (the graphics card was busy {busy}% of the time): lower graphics '
                    'help little.',
        'pick_vram': 'Video memory ran short during the test: one preset lower and no texture pack.',
        'pick_present': 'Present mode: Auto (VSync with frame generation).',
        'pick_pack': 'You have "{name}" installed: this graphics card can use it.',
        'pick_pack_off': 'The texture pack "{name}" needs more video memory than is left: it is turned off.',
        'no_fg_hz': 'No frame generation: at {hz} Hz the game would drop to {half} FPS.',
        'no_fg_card': 'No frame generation: these Radeon cards do not run FSR 3.1 in OWL.',
        'no_fg_base': 'No frame generation: the game stays under 40 FPS, too low a base for it.',
        'no_fg_vram': 'No frame generation: it needs 1-2 GB more video memory, and memory already ran short.',
        'pick_30_keep': 'With the 30 FPS limit the scene stays at {quality}.',
        'vram_auto': 'Video memory: OWL plans with {gb} GB (Advanced > Video memory budget).',
        'deck_profile': 'Steam Deck: the Deck profile is the setting measured on a Deck: 720p with FSR 1, a 30 FPS '
                        'limit, no FSR 3.1 and no frame generation.',
        'estimate': 'estimate',
    },
}
QUALITY_NAMES = {
    'en': {'ultra': 'Ultra Performance', 'performance': 'Performance', 'balanced': 'Balanced', 'quality': 'Quality',
           'native': '1080p', 'full': 'Full resolution', '720p': '720p'},
    'es': {'ultra': 'Ultra rendimiento', 'performance': 'Rendimiento', 'balanced': 'Equilibrado', 'quality': 'Calidad',
           'native': '1080p', 'full': 'Resolución completa', '720p': '720p'},
}


def tr(core, key, **values):
    text = TEXTS.get(getattr(core, 'LANG', 'en'), TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def quality_name(core, quality):
    names = QUALITY_NAMES.get(getattr(core, 'LANG', 'en'), QUALITY_NAMES['en'])
    return names.get(quality, quality)


# -- the PC ---------------------------------------------------------------------------------------

def desktop_size():
    """(width, height) of the primary screen in real pixels (EnumDisplaySettingsW), None when unknown."""
    try:
        import ctypes
        mode = ctypes.create_string_buffer(220)  # DEVMODEW
        ctypes.memmove(ctypes.addressof(mode) + 68, ctypes.byref(ctypes.c_ushort(220)), 2)  # dmSize
        if not ctypes.windll.user32.EnumDisplaySettingsW(None, -1, mode):
            return None
        width = int.from_bytes(mode.raw[172:176], 'little')   # dmPelsWidth
        height = int.from_bytes(mode.raw[176:180], 'little')  # dmPelsHeight
    except (AttributeError, OSError, ValueError, ImportError):
        return None
    return (width, height) if width >= 640 and height >= 480 else None


def card_class(core, name):
    """'rtx_fg' (GeForce RTX 40/50: DLSS frame generation), 'rtx', 'rx9000', 'rdna12' (no FSR 3.1) or 'other'."""
    upper = str(name).upper()
    if core.is_radeon_rdna12(name):
        return 'rdna12'
    if 'RTX' in upper:
        return 'rtx_fg' if kzsf_bench._dlss_fg(name) else 'rtx'
    if re.search(r'RX\s*9\d{3}', upper):
        return 'rx9000'
    return 'other'


def pc(core, card, mb=None, hz=None, desktop=None):
    """What the rules look at: {'name', 'mb' (video memory planned with; None unknown), 'cls', 'hz', 'desktop'}."""
    name, card_mb = card
    return {'name': name, 'mb': mb if mb is not None else (card_mb or None), 'cls': card_class(core, name),
            'hz': hz, 'desktop': desktop}


def installed_packs(core):
    """[(index, folder name, tier or None)] of the texture packs in user/texpack (the game's texture_pack values,
    as kzsf_texpack.pack_index counts them)."""
    root = Path(core.USER_DIR) / 'texpack'
    try:
        names = sorted(p.name for p in root.iterdir() if (p / 'index.txt').exists())
    except OSError:
        return []
    return [(i, n, TEXPACK_NAMES.get(n)) for i, n in enumerate(names, 1)]


# -- scene sizes ----------------------------------------------------------------------------------

def scene_size(core, render_resolution, quality, method):
    """'WxH' of the 3D scene as a start would pass it (kzsf_launcher's GOW3_RENDER_RES logic)."""
    if method == 'native' or render_resolution == '720p':
        return '1280x720' if render_resolution == '720p' else '1920x1080'
    output = core.PORT_OUTPUTS.get(render_resolution, '1920x1080')
    if quality == 'full':
        return output
    return core.UPSCALE_RENDER.get(output, {}).get(quality, '1920x1080')


def mpix(size):
    w, h = map(int, size.split('x'))
    return w * h / 1e6


def ladder(core, render_resolution, method):
    """The scene steps from smallest to largest: [(value, size)], one value per size (the higher name kept).
    For the game's own 1080p (Radeon RX 5000/6000) the steps are render_resolution 720p / native."""
    if method == 'native':
        return [('720p', '1280x720'), ('native', '1920x1080')]
    steps = []
    for quality in QUALITY_LADDER:
        size = scene_size(core, render_resolution, quality, method)
        if steps and mpix(steps[-1][1]) >= mpix(size):
            if mpix(steps[-1][1]) == mpix(size):
                steps[-1] = (quality, size)
            continue
        steps.append((quality, size))
    return steps


def gpu_ms(measured):
    """GPU time per game frame from the run: GPU busy % of the time and the frame rate."""
    if not measured or measured.get('gpu_busy') is None or not measured.get('fps'):
        return None
    return measured['gpu_busy'] / 100 * 1000 / measured['fps']


def heavy_factor(scene_mpix):
    """How many times the test map's GPU work the campaign's heaviest spot needs at this scene size (>= 1)."""
    (m1, b1, c1), (m2, b2, c2) = HEAVY_POINTS
    botzone = b1 + (b2 - b1) / (m2 - m1) * (scene_mpix - m1)
    campaign = c1 + (c2 - c1) / (m2 - m1) * (scene_mpix - m1)
    return max(1.0, campaign / max(botzone, 0.5))


def heavy(measured, scene):
    """(the test's numbers as an estimate for the campaign's heaviest spot, factor) or (measured, None) without a
    GPU busy number. The frame rate falls only where that GPU time no longer fits the measured frame."""
    ms = gpu_ms(measured)
    if ms is None:
        return measured, None
    factor = heavy_factor(mpix(scene))
    heavy_ms = ms * factor
    fps0 = measured['fps']
    fps = min(fps0, 1000 / heavy_ms)
    ratio = (measured['low1'] or fps0) / fps0
    return {**measured, 'fps': round(fps, 1), 'low1': round(fps * ratio, 1),
            'gpu_busy': min(99, round(heavy_ms * fps / 10))}, factor


def scale_of(from_size, to_size):
    return (FIXED_MPIX + mpix(to_size)) / (FIXED_MPIX + mpix(from_size))


def estimate_fps(measured, from_size, to_size):
    """(fps, 1% low, GPU ms) at another scene size; None without a GPU busy number. The GPU part scales with
    (FIXED_MPIX + megapixels). When the graphics card was the limit the frame rate follows it; otherwise (the
    processor or the frame rate limit held it) a smaller scene gains nothing and a larger one costs only once
    the GPU time no longer fits the frame."""
    ms = gpu_ms(measured)
    if ms is None:
        return None
    scale = scale_of(from_size, to_size)
    fps0 = measured['fps']
    if measured['gpu_busy'] >= GPU_BOUND:
        fps = fps0 / scale
    elif scale > 1:
        fps = min(fps0, 0.95 * 1000 / (ms * scale))
    else:
        fps = fps0
    ratio = (measured['low1'] or fps0) / fps0
    return round(fps, 1), round(fps * ratio, 1), ms * scale


# -- the rules ------------------------------------------------------------------------------------

def start_values(core, the_pc, settings):
    """The values before measuring: Auto preset (card + video memory), the output from the screen and the video
    memory, frame generation off. Returns (settings, graphics, method, preset). A Steam Deck: the Deck profile's
    picture as Auto gives it (720p, FSR 1, 30 FPS limit), not the game's 1080p at a 60 limit."""
    import kzsf_vram
    base = dict(settings)
    card = (the_pc['name'], the_pc['mb'] or 0)
    graphics, method = core.apply_preset('auto', base, card)
    preset, _ = core.auto_preset(card)
    method = method or base.get('res_method', 'upscale')
    out = {k: base[k] for k in ('res_method', 'upscale_quality') if k in base}
    out.update(frame_gen='off', base_fps='limit')
    if core.on_steam_deck(the_pc['name']):
        return out, graphics, method, preset
    if method == 'native':
        graphics['render_resolution'] = 'native'
    else:
        choice = 'native'
        desktop = the_pc.get('desktop')
        for value in OUTPUT_LADDER[1:]:
            w, h = map(int, core.PORT_OUTPUTS[value].split('x'))
            fits = desktop is not None and desktop[0] >= w and desktop[1] >= h
            allowed = the_pc['mb'] is None or not kzsf_vram.option_state(
                'render_resolution', value, the_pc['mb'], 'detected', core.LANG)['off']
            if fits and allowed:
                choice = value
        graphics['render_resolution'] = choice
    graphics['fps_limit'] = '60'
    return out, graphics, method, preset


def test_setup(core, the_pc, settings):
    """The one setup the 60-second test runs: kzsf_bench's setup shape ({'id', 'settings', 'graphics', 'preset'})."""
    values, graphics, _, preset = start_values(core, the_pc, settings)
    return {'id': 'quick', 'settings': values, 'graphics': graphics, 'preset': preset, 'needs': 0}


def _fg_mode(the_pc):
    if the_pc['cls'] == 'rdna12':
        return None
    return 'dlss' if the_pc['cls'] == 'rtx_fg' else 'fsr3'


def _off(core, group, value, mb):
    import kzsf_vram
    return mb is not None and kzsf_vram.option_state(group, value, mb, 'detected', core.LANG)['off']


def recommend(core, the_pc, settings, measured=None, packs=(), active_pack='0', setup=None):
    """The settings to use: {'settings': launcher.json values, 'graphics': settings.ini values, 'lines':
    [{'text', 'kind': 'measured' | 'estimate' | 'rule', 'rule'}], 'expect': {'fps', 'low1', 'shown'} or None,
    'preset', 'method'}. measured: kzsf_bench.measure() of the 60-second test, which ran `setup` (None: rules
    only). packs: installed_packs(); active_pack: the settings.ini texture_pack value now."""
    import kzsf_vram
    values, graphics, method, preset = start_values(core, the_pc, settings)
    if setup:  # the test ran at these: start from them
        values.update(setup['settings'])
        graphics.update(setup['graphics'])
    hz = the_pc.get('hz')
    target = min(TARGET_FPS, hz) if hz and hz >= 30 else TARGET_FPS
    budget_ms = 1000 / target
    mb = the_pc['mb']
    lines = []

    def say(key, kind, rule, **v):
        lines.append({'text': tr(core, key, **v), 'kind': kind, 'rule': rule})

    if core.on_steam_deck(the_pc['name']):
        # The answer was measured on a Deck (RULES['deck']): the profile, whatever the light test map showed.
        m = measured if measured and measured.get('low1') is not None and measured.get('fps') else None
        if m:
            busy = m.get('gpu_busy')
            say('measured', 'measured', '', fps=f"{m['fps']:.0f}", low=f"{m['low1']:.0f}",
                busy=f'{busy}%' if busy is not None else '?')
        say('deck_profile', 'rule', 'deck')
        graphics.update(core.DECK_GRAPHICS)
        values.update(core.DECK_SETTINGS)
        limit = int(core.DECK_GRAPHICS['fps_limit'])
        expect = {'fps': min(limit, m['fps']), 'low1': min(limit, m['low1']), 'shown': min(limit, m['fps'])} if m \
            else None
        return {'settings': values, 'graphics': graphics, 'lines': lines, 'expect': expect, 'preset': preset,
                'method': method}
    native = method == 'native'
    output = graphics.get('render_resolution', 'native')
    steps = ladder(core, output, method)
    names = [s[0] for s in steps]
    current = graphics.get('render_resolution') if native else values.get('upscale_quality', 'native')
    if current not in names:  # e.g. 'native' at a 4K output: the step of the same size
        size = scene_size(core, output, current, method)
        current = next((n for n, s in steps if s == size), names[-1])
    at = measured_at = names.index(current)
    floor = next((i for i, n in enumerate(names) if n == FLOOR), 0) if not native else 0
    expect = None
    m = measured if measured and measured.get('low1') is not None and measured.get('fps') else None
    if not m:
        say('not_measured', 'rule', 'upscaler')
    else:
        busy = m.get('gpu_busy')
        say('measured', 'measured', '', fps=f"{m['fps']:.0f}", low=f"{m['low1']:.0f}",
            busy=f'{busy}%' if busy is not None else '?')
        m, factor = heavy(m, steps[measured_at][1])
        if factor:
            busy = m['gpu_busy']
            say('heavy', 'estimate', 'heavy', k=f'{factor:.1f}', fps=f"{m['fps']:.0f}", low=f"{m['low1']:.0f}")
        if m.get('vram'):
            lower = {'ultra': 'high', 'high': 'medium', 'medium': 'low'}.get(preset, 'low')
            lowered, _ = core.apply_preset(lower, dict(values), (the_pc['name'], mb or 0))
            graphics.update({k: v for k, v in lowered.items() if k != 'upscale_quality'})
            preset = lower
            say('pick_vram', 'rule', 'vram')
        gpu_bound = busy is not None and busy >= GPU_BOUND
        holds = m['low1'] >= target * HOLD_SHARE
        cpu_bound = busy is not None and busy < CPU_BUSY and not holds
        fps, low = m['fps'], m['low1']
        moved = False
        if holds:
            best = at
            for i in range(at + 1, len(steps)):
                guess = estimate_fps(m, steps[measured_at][1], steps[i][1])
                if guess is None or guess[2] > HEADROOM * budget_ms:
                    break
                best, fps, low = i, guess[0], guess[1]
            if best != at:
                say('pick_up', 'estimate', 'scale', quality=quality_name(core, names[best]),
                    fps=f'{min(fps, target):.0f}')
                at, moved = best, True
            else:
                say('pick_holds', 'estimate' if factor else 'measured', 'heavy' if factor else '', target=target)
        elif cpu_bound:
            say('pick_cpu', 'measured', 'cpu', busy=busy)
        elif at > 0:
            chosen = at
            for i in range(at - 1, -1, -1):
                guess = estimate_fps(m, steps[measured_at][1], steps[i][1])
                if i < floor and (guess is None or low >= 30 * HOLD_SHARE):
                    break  # under Performance only when even it misses 30
                chosen = i
                if guess is None:  # no GPU number: one step down, not estimated further
                    break
                fps, low = guess[0], guess[1]
                if low >= target * HOLD_SHARE:
                    break
            if chosen != at:
                say('pick_down', 'estimate', 'scale', quality=quality_name(core, names[chosen]),
                    fps=f'{min(fps, target):.0f}', target=target)
                at, moved = chosen, True
        holds = low >= target * HOLD_SHARE
        # Frame generation: on a fast screen, with a game rate of 40+, when it does not cost the target.
        mode = _fg_mode(the_pc)
        fg_low = low * (FG_GPU_FACTOR if gpu_bound else 1.0)
        base = max((b for b in BASES if b * HOLD_SHARE <= fg_low), default=0)  # as the target: 90 % held
        if not mode or native:
            say('no_fg_card', 'rule', 'fg')
        elif hz and hz < FG_MIN_HZ:
            say('no_fg_hz', 'rule', 'fg', hz=hz, half=hz // 2)
        elif m.get('vram'):
            say('no_fg_vram', 'rule', 'vram')
        elif hz and not _off(core, 'frame_gen', mode, mb):
            if base >= FG_FLOOR and (not holds or base >= TARGET_FPS):
                k = 2
                if mode == 'dlss':
                    for mult in range(core.frame_gen_max((the_pc['name'], mb or 0)), 1, -1):
                        if base * mult <= hz and not _off(core, 'frame_gen_multiplier', str(mult), mb):
                            k = mult
                            break
                if base * k > hz:  # never more shown than the screen shows
                    base = max((b for b in BASES if b * k <= hz), default=base)
                if not holds:
                    say('pick_slow', 'estimate' if moved else 'measured', 'scale' if moved else '', fps=f'{low:.0f}')
                values.update(frame_gen=mode, frame_gen_multiplier=str(k), base_fps=str(base))
                graphics['present_mode'] = 'auto'
                say('pick_fg', 'estimate', 'fg', base=base, shown=base * k, hz=hz)
                say('pick_present', 'rule', 'fg_present')
                expect = {'fps': base, 'low1': base, 'shown': base * k}
            elif not holds:
                say('no_fg_base', 'rule', 'fg')
        if expect is None:
            if not holds and low < STEADY_30:
                graphics['fps_limit'] = '30'
                say('pick_30', 'rule', 'limit30')
                # A 30 limit leaves room: the largest step whose estimate holds 30 (the measured one when no
                # estimate can be made), said once instead of the step down before.
                lines[:] = [line for line in lines if line['rule'] != 'scale']
                for i in range(len(steps) - 1, -1, -1):
                    guess = estimate_fps(m, steps[measured_at][1], steps[i][1]) if i != measured_at else \
                        (m['fps'], m['low1'], None)
                    if guess and (guess[1] >= 30 * HOLD_SHARE or i <= min(at, measured_at)):
                        at, fps, low = i, guess[0], guess[1]
                        break
                if at == measured_at:
                    say('pick_30_keep', 'measured', '', quality=quality_name(core, names[at]))
                elif at > measured_at:
                    say('pick_up', 'estimate', 'scale', quality=quality_name(core, names[at]), fps='30')
                else:
                    say('pick_down', 'estimate', 'scale', quality=quality_name(core, names[at]), fps='30', target=30)
                expect = {'fps': min(30, fps), 'low1': min(30, low), 'shown': min(30, fps)}
            else:
                if not holds:
                    say('pick_slow', 'estimate' if moved else 'measured', 'scale' if moved else '', fps=f'{low:.0f}')
                expect = {'fps': min(target, fps), 'low1': min(target, low), 'shown': min(target, fps)}
    if native:
        graphics['render_resolution'] = names[at]
    else:
        values['upscale_quality'] = names[at]
    if mb:
        say('vram_auto', 'rule', 'preset', gb=kzsf_vram.gb_text(mb))
    # The texture pack: only packs that are installed; the best tier the memory left allows.
    known = [p for p in packs if p[2]]
    active = next((p for p in packs if str(p[0]) == str(active_pack)), None)
    if m and m.get('vram'):
        if active:
            graphics['texture_pack'] = '0'
    elif known:
        left = (mb or 0) - (FG_VRAM_MB if values.get('frame_gen', 'off') != 'off' else 0)
        allowed = [p for p in known if mb is None or kzsf_vram.pack_min_mb(p[2]) <= left]
        if active and active[2] and active not in allowed:
            graphics['texture_pack'] = '0'
            say('pick_pack_off', 'rule', 'pack', name=active[1])
        if allowed:
            best = max(allowed, key=lambda p: PACK_ORDER.index(p[2]))
            say('pick_pack', 'rule', 'pack', name=best[1])
            graphics['texture_pack'] = str(best[0])
    return {'settings': values, 'graphics': graphics, 'lines': lines, 'expect': expect, 'preset': preset,
            'method': method}


def summary_text(core, rec):
    """'Medium, DLSS Quality at 1440p, frame generation 2x at 60' (English, for history and the export)."""
    s, g = rec['settings'], rec['graphics']
    method = {'upscale': 'FSR 3.1', 'fsr4': 'FSR 4', 'dlss': 'DLSS', 'xess': 'XeSS',
              'fsr412': 'FSR 4.1.2'}.get(s.get('res_method'), '')
    out = core.PORT_OUTPUTS.get(g.get('render_resolution'), '1080p') if g.get('render_resolution') != '720p' else '720p'
    parts = [str(rec.get('preset') or 'auto').capitalize()]
    if rec.get('method') == 'native':
        parts.append('game 1080p' if g.get('render_resolution') != '720p' else '720p')
    else:
        parts.append(f"{method} {QUALITY_NAMES['en'].get(s.get('upscale_quality'), s.get('upscale_quality'))} at {out}")
    if s.get('frame_gen', 'off') != 'off':
        parts.append(f"frame generation {s['frame_gen'].upper()} {s.get('frame_gen_multiplier', '2')}x at "
                     f"{s.get('base_fps')} FPS")
    elif g.get('fps_limit') == '30':
        parts.append('30 FPS limit')
    if g.get('texture_pack', '0') not in ('0', '', None):
        parts.append(f"texture pack {g['texture_pack']}")
    return ', '.join(parts)


# -- the 60-second test ---------------------------------------------------------------------------

class QuickRunner:
    """One start, Botzone by the game's own timers, MEASURE_SECONDS measured. The driver: start(user, setup) ->
    bool, lines() -> game.log lines, alive(), exit_code(), stop_requested(), stop(). progress(step) at every step."""

    def __init__(self, core, driver, setup, settings, graphics, progress=None, sleep=time.sleep,
                 clock=time.monotonic):
        self.core, self.driver, self.setup = core, driver, setup
        self.settings, self.graphics = settings, graphics
        self.progress = progress or (lambda step: None)
        self.sleep, self.clock = sleep, clock

    def _wait(self, test, timeout):
        end = self.clock() + timeout
        while self.clock() < end:
            if self.driver.stop_requested():
                raise kzsf_bench.Stopped
            if not self.driver.alive():
                return False
            if test():
                return True
            self.sleep(1)
        return False

    def _wait_start(self):
        """Until 'Botzone auto: on'. The shader warm-up of a first start comes before the menu: while it keeps
        printing, the wait goes on (up to WARMUP_CAP); START_TIMEOUT counts from its last line."""
        cap = self.clock() + WARMUP_CAP
        quiet = self.clock() + START_TIMEOUT
        seen, told = 0, False
        while self.clock() < min(quiet, cap):
            if self.driver.stop_requested():
                raise kzsf_bench.Stopped
            if not self.driver.alive():
                return False
            lines = self.driver.lines()
            if any('Botzone auto: on' in line for line in lines):
                return True
            count = sum(1 for line in lines if line.startswith(WARMUP_MARKS))
            if count > seen:
                seen, quiet = count, self.clock() + START_TIMEOUT
                if not told and any(BUILDING.match(line) for line in lines):
                    told = True
                    self.progress('step_shaders')
            self.sleep(1)
        return False

    def _hold(self, seconds):
        end = self.clock() + seconds
        while self.clock() < end:
            if self.driver.stop_requested():
                raise kzsf_bench.Stopped
            if not self.driver.alive():
                return False
            self.sleep(min(1, end - self.clock()))
        return True

    def _has(self, text, start=0):
        return any(text in line for line in self.driver.lines()[start:])

    def _draws_since(self, start):
        for line in reversed(self.driver.lines()[start:]):
            found = kzsf_bench.DRAWS.search(line)
            if found and line.startswith('Pacing:'):
                return int(found.group(1))
        return 0

    def _failed(self, failure):
        code = self.driver.exit_code() if hasattr(self.driver, 'exit_code') else None
        return {'setup': self.setup, 'measure': None, 'failure': failure, 'code': code, 'map': self._map()}

    def _map(self):
        for line in reversed(self.driver.lines()):
            found = re.search(r'Botzone auto: map levels\.multi_player\.([a-z0-9_]+)', line)
            if found:
                return found.group(1)
        return ''

    def run(self):
        """{'setup', 'measure', 'failure', 'code', 'map', 'deaths'}; the sandbox is removed at the end."""
        try:
            self.progress('step_start')
            user = kzsf_bench.prepare(self.core, self.settings, self.graphics, self.setup)
            if not self.driver.start(user, self.setup):
                return self._failed('closed')
            try:
                if not self._wait_start():
                    return self._failed('closed' if not self.driver.alive() else 'old_build')
                self.progress('step_menu')
                if not self._wait(lambda: self._has('Botzone auto: map levels.multi_player.'), MAP_TIMEOUT):
                    return self._failed('closed' if not self.driver.alive() else 'missed')
                self.progress('step_load')
                mark = len(self.driver.lines())
                if not self._wait(lambda: self._has('warzone/spawnselect.gum', mark), SPAWN_TIMEOUT) or \
                        not self._wait(lambda: self._draws_since(mark) >= LEVEL_DRAWS, SPAWN_TIMEOUT):
                    return self._failed('closed' if not self.driver.alive() else 'missed')
                if not self._hold(SETTLE_SECONDS):
                    return self._failed('closed')
                self.progress('step_measure')
                start = len(self.driver.lines())
                if not self._hold(MEASURE_SECONDS + 2):  # +2: the last 5 s Pacing window
                    return self._failed('closed')
                window = self.driver.lines()[start:]
                if any('warzone/inactivity.gum' in line for line in window):
                    return self._failed('kicked')
                play = [line for line in window if not line.startswith('Pacing:')
                        or int((kzsf_bench.DRAWS.search(line) or [0, 0])[1]) >= LEVEL_DRAWS]
                numbers = kzsf_bench.measure(play)
                deaths = (sum('warzone/playerkilled.gum' in line for line in window) + 1) // 2
                return {'setup': self.setup, 'measure': numbers, 'failure': None if numbers['fps'] else 'nodata',
                        'code': None, 'map': self._map(), 'deaths': deaths}
            finally:
                self.progress('step_stop')
                self.driver.stop()
        except kzsf_bench.Stopped:
            return {'setup': self.setup, 'measure': None, 'failure': 'stopped', 'code': None, 'map': ''}
        finally:
            kzsf_bench.clean(self.core)


class BotzoneDriver(kzsf_bench.GameDriver):
    """kzsf_bench.GameDriver with Offline Botzone started by the game's menu timers (no presses at all)."""

    ENV = {'GOW3_BOTZONE_AUTO': str(TILE), 'GOW3_BOTZONE_BOTS': str(BOTS), 'GOW3_GUM_TRACE': '1'}

    def start(self, user, setup):
        core = self.core
        logs = user / 'logs'
        before = {p.name for p in logs.iterdir()} if logs.is_dir() else set()
        env = dict(os.environ, KZSF_USER_DIR=str(user), KZSF_NO_DIALOGS='1', GOW3_FPS_LOG='1',
                   GOW3_COMPILE_WAIT_LOG='1', **self.ENV)
        env.pop('GOW3_PAD_FILE', None)
        command = [sys.executable] if core.FROZEN else [sys.executable, str(Path(core.__file__).resolve())]
        try:
            self.process = subprocess.Popen(command + ['--play', *core.folder_args()], cwd=str(core.PORT_DIR),
                                            env=env, stdin=subprocess.DEVNULL, creationflags=core.NO_WINDOW)
        except OSError:
            return False
        for _ in range(90):
            fresh = [p for p in logs.iterdir() if p.is_dir() and p.name not in before] if logs.is_dir() else []
            if fresh:
                self.log = max(fresh, key=lambda p: p.name) / 'game.log'
                return True
            if self.process.poll() is not None:
                return False
            time.sleep(1)
        return False

    def press(self, token):  # nothing is ever pressed
        return True


def minutes():
    """The test's length for the texts: start and menus ~1.5 min, map ~0.5, 60 s measured, stop."""
    return 3
