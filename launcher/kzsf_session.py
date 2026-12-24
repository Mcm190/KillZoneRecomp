# SPDX-License-Identifier: GPL-2.0-or-later
"""'Your last session' (Home page): the newest run's game.log read back in plain words, one or two
sentences on what held the frame rate back and what to try.

It reads the lines the game already writes (no new logging):
  "Pacing: ..."                      every few seconds (gpu/shadps4/core/libraries/videoout/driver.cpp)
  "FPS log: ..."                     while the overlay shows (gpu/shim/gow3_overlay.cpp)
  "Shaders: ... waits for a compile" and "Shaders: waited N ms" (vk_pending_draws.h)
  "VRAM: ... refused by the budget"  (buffer.cpp, image.cpp)
  "Memory: RAM ..."                  at the start (src/runtime_memory.c)
  "Menu FPS cap: on/off"             a game menu holds 60 FPS: those windows are left out
  "Device lost" / "DeviceLost"       game.log or errors.log (vk_scheduler.cpp, vk_presenter.cpp)
The verdict is the first that applies, in the order of VERDICTS. Nothing is sent anywhere.
"""
import re
import statistics
import time
from pathlib import Path

READ_TAIL = 8 << 20  # of a longer game.log: its last 8 MB (the session's end matters most)
OLD_DAYS = 14

PACING = re.compile(r'^Pacing: pacer (?:on|off), limit (\d+) FPS; flips (\d+): mean ([\d.]+) ms, stdev [\d.]+, '
                    r'p99 ([\d.]+), max ([\d.]+); presents \d+: [^;]*?(?: \(([\d.]+) shown per game frame\))?; '
                    r'(\d+) draws/frame, disk [\d.]+ MB/s( \(loading screen\))?')
MENU_CAP = 'Menu FPS cap: '  # "on (...)" while a game menu holds the game at 60 FPS (driver.cpp), then "off"
SHADER_SUM = re.compile(r'^Shaders: \d+ draws skipped while compiling \(live targets\), (\d+) waits for a compile '
                        r'\(([\d.]+) ms in all, worst ([\d.]+) ms', re.MULTILINE)
SHADER_LONG = re.compile(r'^Shaders: waited (\d+) ms for a compile', re.MULTILINE)
VRAM_REFUSED = re.compile(r'^VRAM: (?:buffer|image) .*refused by the budget', re.MULTILINE)
MEMORY = re.compile(r'^Memory: RAM (\d+) MiB \((\d+) free\), commit limit (\d+) MiB \((\d+) free\)', re.MULTILINE)
DEVICE_LOST = ('Device lost', 'DeviceLost', 'ErrorDeviceLost')
MENU_DRAWS = 20  # a Pacing window with fewer draws per frame is a menu or a black screen, not play
MAX_FPS = 1000   # faster windows are a still or black screen, not play
MIN_PLAY = 3     # Pacing windows of play (about 5 s each) needed for a verdict on the frame rate

# Thresholds (plain numbers, so a test can name them).
SHADER_WAIT_MS = 3000   # all compile waits of the session together
SHADER_LONG_WAITS = 5   # waits of 100 ms or more
LOW_COMMIT_MB = 6000    # free commit (RAM + page file) at the start
CAP_SHARE = 0.95        # median FPS at 95 % of the limit or more: the limit held it
LOW_SHOWN = 1.4         # frame generation showing fewer than 1.4 frames per game frame
HITCH_MS = 100          # a window whose slowest frame took this long
HITCH_SHARE = 0.25      # ... in a quarter of the play windows or more
HITCH_MIN = 3           # ... and at least this many

TEXTS = {
    'en': {
        'title': 'Your last session',
        'when': '{when} · {length} of play',
        'when_short': '{when}',
        'old': 'This was {days} days ago; play again for a fresh look.',
        'none': 'No session yet. After you play, this shows in plain words what held the frame rate back.',
        'empty': 'The last session left an empty log: the game probably closed at once.',
        'empty_try': 'Check my setup lists what to fix; Logs opens the files if you want to ask for help.',
        'short': 'The last session was too short to tell (only menus or loading screens).',
        'short_try': 'Play a minute or two of a level and look again.',
        'device_lost': 'The game lost the graphics card: the driver reset it and the game closed.',
        'device_lost_try': 'Update the graphics driver; if it happens again, turn off frame generation and any GPU '
                           'overclock.',
        'vram': 'Video memory ran out: {count} times the game had to keep textures or buffers in slower system memory.',
        'vram_try': 'Pick a lower render resolution or a smaller texture pack in Graphics, or turn on the low video '
                    'memory option.',
        'shaders': 'Shader compiles held it back: the game waited {seconds} s in all for new shaders (the longest '
                   'wait {worst} ms).',
        'shaders_try': 'That is normal the first time you visit a place and goes away as the shader cache fills. If '
                       'it stays, keep OWL on an SSD and let it prepare shaders before you play.',
        'memory': 'Your PC was short of memory: only {free} GB was free for the game when it started.',
        'memory_try': 'Close big programs (browsers, other games) before playing, and let Windows manage the page '
                      'file size.',
        'capped': 'Smooth: the game held your limit of {limit} FPS most of the time, so nothing held it back.',
        'capped_try': 'If your screen is faster, you can raise the frame rate limit in Display.',
        'framegen': 'Frame generation added few frames: {shown} frames reached the screen per game frame.',
        'framegen_try': 'Turn frame generation off in Graphics and compare.',
        'hitches': 'The game ran at about {fps} FPS but had short hitches (single frames of {worst} ms).',
        'hitches_try': 'Hitches on new areas are shader compiles; if they stay, check that OWL and its shader cache '
                       'are on an SSD.',
        'gpu': 'The game ran at about {fps} FPS, below your limit of {limit} FPS: your graphics card or processor '
               'was the limit.',
        'gpu_try': 'Use the preset Recommended for your PC, or pick an upscaler or a lower render resolution in '
                   'Graphics.',
        'gpu_nolimit': 'The game ran at about {fps} FPS.',
    },
}


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def texts(core):
    return {'ls_title': tr(core, 'title')}


def _read_tail(path):
    with open(path, 'rb') as f:
        size = f.seek(0, 2)
        f.seek(max(0, size - READ_TAIL))
        data = f.read()
    if size > READ_TAIL:  # start at a whole line
        data = data[data.find(b'\n') + 1:]
    return data.decode('utf-8', errors='replace')


def parse(text, errors=''):
    """The numbers of one session from its game.log (and errors.log) text."""
    play, loading, menu = [], 0, False
    for line in text.splitlines():
        if line.startswith(MENU_CAP):
            menu = line[len(MENU_CAP):].startswith('on')
            continue
        found = PACING.match(line) if line.startswith('Pacing: ') else None
        if not found or menu:  # a menu's 60 FPS says nothing about the PC
            continue
        limit, flips, mean, p99, worst, shown, draws, is_loading = found.groups()
        if is_loading:
            loading += 1
            continue
        if int(draws) < MENU_DRAWS or float(mean) <= 1000 / MAX_FPS or int(flips) == 0:
            continue
        play.append({'limit': int(limit), 'flips': int(flips), 'fps': 1000 / float(mean), 'p99': float(p99),
                     'max': float(worst), 'shown': float(shown) if shown else None})
    waits = SHADER_SUM.findall(text)
    memory = MEMORY.search(text)
    return {
        'play': play, 'loading': loading,
        'shader_waits': sum(int(n) for n, _, _ in waits), 'shader_ms': sum(float(ms) for _, ms, _ in waits),
        'shader_worst': max((float(w) for _, _, w in waits), default=0.0),
        'shader_long': len(SHADER_LONG.findall(text)),
        'vram_refused': len(VRAM_REFUSED.findall(text)),
        'commit_free_mb': int(memory.group(4)) if memory else None,
        'device_lost': any(n in text or n in errors for n in DEVICE_LOST),
    }


def verdict(core, numbers):
    """(tone, sentence, what to try): the first of VERDICTS that applies."""
    play = numbers['play']
    t = lambda key, **v: tr(core, key, **v)  # noqa: E731
    if numbers['device_lost']:
        return 'warn', t('device_lost'), t('device_lost_try')
    if numbers['vram_refused']:
        return 'warn', t('vram', count=numbers['vram_refused']), t('vram_try')
    if numbers['shader_ms'] >= SHADER_WAIT_MS or numbers['shader_long'] >= SHADER_LONG_WAITS:
        worst = max(numbers['shader_worst'], 100 if numbers['shader_long'] else 0)
        return ('warn', t('shaders', seconds=f'{numbers["shader_ms"] / 1000:.1f}', worst=f'{worst:.0f}'),
                t('shaders_try'))
    if numbers['commit_free_mb'] is not None and numbers['commit_free_mb'] < LOW_COMMIT_MB:
        return 'warn', t('memory', free=f'{numbers["commit_free_mb"] / 1024:.1f}'), t('memory_try')
    if len(play) < MIN_PLAY:
        return 'info', t('short'), t('short_try')
    fps = statistics.median(w['fps'] for w in play)
    limit = statistics.median(w['limit'] for w in play)
    shown = [w['shown'] for w in play if w['shown'] is not None]
    if shown and statistics.median(shown) < LOW_SHOWN:
        return 'warn', t('framegen', shown=f'{statistics.median(shown):.2f}'), t('framegen_try')
    hitchy = [w for w in play if w['max'] >= HITCH_MS]
    hitches = len(hitchy) >= max(HITCH_MIN, HITCH_SHARE * len(play))
    if limit and fps >= CAP_SHARE * limit and not hitches:
        return 'ok', t('capped', limit=f'{limit:.0f}'), t('capped_try')
    if hitches:
        return ('warn', t('hitches', fps=f'{fps:.0f}', worst=f'{statistics.median(w["max"] for w in hitchy):.0f}'),
                t('hitches_try'))
    if limit:
        return 'info', t('gpu', fps=f'{fps:.0f}', limit=f'{limit:.0f}'), t('gpu_try')
    return 'info', t('gpu_nolimit', fps=f'{fps:.0f}'), t('gpu_try')


_cache = {}


def summary(core, now=None):
    """What the Home page shows: {'title', 'when', 'text', 'try', 'tone', 'old'}; read once per log change."""
    now = time.time() if now is None else now
    title = tr(core, 'title')
    try:
        runs = sorted((p for p in Path(core.LOGS_DIR).iterdir() if p.is_dir() and (p / 'game.log').is_file()),
                      key=lambda p: p.name, reverse=True)
    except OSError:
        runs = []
    if not runs:
        return {'title': title, 'when': '', 'text': tr(core, 'none'), 'try': '', 'tone': 'info', 'old': ''}
    folder = runs[0]
    log = folder / 'game.log'
    try:
        stat = log.stat()
        errors_path = folder / 'errors.log'
        errors_stamp = errors_path.stat().st_mtime if errors_path.is_file() else 0
    except OSError:
        return {'title': title, 'when': '', 'text': tr(core, 'none'), 'try': '', 'tone': 'info', 'old': ''}
    key = (str(log), stat.st_size, stat.st_mtime, errors_stamp, core.LANG)
    if _cache.get('key') != key:
        date, _, clock = folder.name.partition('_')
        when = f'{date} {clock.replace("-", ":")[:5]}'.strip()
        if stat.st_size == 0:
            tone, text, hint, length = 'warn', tr(core, 'empty'), tr(core, 'empty_try'), None
        else:
            try:
                text_log = _read_tail(log)
                errors = _read_tail(errors_path)[-200000:] if errors_stamp else ''
            except OSError:
                text_log, errors = '', ''
            numbers = parse(text_log, errors)
            tone, text, hint = verdict(core, numbers)
            seconds = round(sum(w['flips'] / w['fps'] for w in numbers['play']))
            length = f'{int(seconds) // 60}:{int(seconds) % 60:02d}' if seconds >= 1 else None
        _cache.update(key=key, value={'when': tr(core, 'when', when=when, length=length) if length
                                      else tr(core, 'when_short', when=when),
                                      'text': text, 'try': hint, 'tone': tone, 'mtime': stat.st_mtime})
    value = dict(_cache['value'])
    days = int((now - value.pop('mtime')) // 86400)
    value['old'] = tr(core, 'old', days=days) if days >= OLD_DAYS else ''
    return {'title': title, **value}
