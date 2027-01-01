# SPDX-License-Identifier: GPL-2.0-or-later
"""Benchmark and auto-settings, stage 1 (owl-tools/research/BENCHMARK-DESIGN.md), for both launcher windows.

The launcher starts the game 2 or 3 times in a sandbox user folder (user/benchmark/game: copies of
settings.ini, launcher.json and the saves; the player's real shader cache), walks Select chapter to one
busy scene (chapter 2, section 2, the scene of the A/B tests) with scripted presses (GOW3_PAD_FILE, as
tools/shader_coverage.ps1 does), measures 50 s (10 s still, then a 40 s camera sweep) from game.log's
Pacing and GPU busy lines, stops the game and tries the next setup. Then it picks the setup to use,
in plain words, and keeps the result in user/benchmark/history.json. The player's own settings.ini,
launcher.json and saves are never written; nothing leaves the PC.

Split so that tests run everything but the game: setups() (what to try, from the card), Runner (the
order, timeouts and failures, with a driver that starts, presses and stops), measure() (the numbers
of one window of game.log), choose() (the pick and why), history and the text export.

core is the kzsf_launcher module.
"""
import datetime
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import time
from pathlib import Path

import kzsf_platform

SCENE = (2, 2)            # chapter, section of Select chapter
STILL_SECONDS = 10        # standing still before the sweep
SWEEP = 4                 # right 5 s, left 5 s, this many times (owl-tools/preload14)
TURN_SECONDS = 5
SETTLE_SECONDS = 15       # after the level draws, before measuring
LEVEL_DRAWS = 150         # a Pacing window with this many draws per frame is the level (a menu draws ~3)
READY_TIMEOUT = 600       # "Overlay: menu ready" (the shader warm-up can be long on a cold cache)
LOAD_TIMEOUT = 180        # from the chapter press to the level
FOCUS_TRIES = 4           # presses in a row that could not bring the game window forward: stop the setup
HISTORY_MAX = 50
TARGET_FPS = 60
HOLD_SHARE = 0.9          # a setup "holds" the target when its 1% low is this share of it
FG_MIN_BASE = 40          # frame generation only with a game frame rate this steady (Intel's floor, kzsf_fps.FG_FLOOR)
STEADY_30 = 45            # under this 1% low, a 30 FPS limit feels better than a jumpy rate
CPU_BUSY = 70             # GPU busy under this % while slow: the processor is the limit
BASES = (30, 35, 40, 45, 50, 60)

PACING = re.compile(r'^Pacing: pacer (?:on|off), limit (\d+) FPS; flips (\d+): mean ([\d.]+) ms, stdev [\d.]+, '
                    r'p99 ([\d.]+), max ([\d.]+); presents (\d+): mean ([\d.]+) ms[^;]*?'
                    r'(?: \(([\d.]+) shown per game frame\))?; (\d+) draws/frame')
GPU_BUSY = re.compile(r'^GPU busy: ([\d.]+) ms per frame \((\d+)% of')
COMPILE_WAIT = re.compile(r'^(?:Compile wait:|Shaders: waited \d+ ms for a compile)')
VRAM_REFUSED = re.compile(r'^VRAM: (?:buffer|image) .*refused by the budget')
DEVICE_LOST = ('Device lost', 'DeviceLost', 'ErrorDeviceLost')
READY = 'Overlay: menu ready'
PROLOGUE = 'levels.single_player.prologue.'
DRAWS = re.compile(r'(\d+) draws/frame')

TEXTS = {
    'en': {
        'title': 'Benchmark',
        'intro': 'OWL starts the game {n} times by itself (about {minutes} minutes), measures one busy scene with '
                 'each setup and picks the best one for this PC. Your settings and saves are not touched.',
        'hands_off': 'Please do not touch the mouse, keyboard or controller while it runs. To stop, close the game '
                     'window.',
        'run': 'Run the benchmark', 'stop': 'Stop', 'apply': 'Apply recommended settings',
        'applied': 'Settings applied. "Undo" on this page puts your old ones back.',
        'applied_plain': 'Settings applied.',
        'undo': 'Undo', 'undone': 'Your settings from before are back.', 'undo_none': 'There is nothing to undo.',
        'undo_failed': 'Your old settings could not be put back. See the launcher log.',
        'offer_title': 'Run a quick benchmark?',
        'offer_text': 'OWL can try {n} setups on this PC and suggest the one that runs best (about {minutes} '
                      'minutes). The game starts and stops by itself; keep your hands off the mouse and keyboard '
                      'while it runs. Nothing changes until you click "Apply recommended settings".',
        'offer_later': 'You can run it later from the Benchmark card on Play, or Help & setup → Benchmark.',
        'offer_no': 'Not now', 'offer_yes': 'Run the benchmark',
        'export': 'Save as text file', 'exported': 'Saved: {name}',
        'none': 'No benchmark yet.', 'history': 'Earlier results', 'skipped': 'Not tried',
        'running': 'Benchmark: setup {i} of {n}, {what}…',
        'step_start': 'starting the game', 'step_menu': 'choosing the chapter', 'step_load': 'loading',
        'step_measure': 'measuring', 'step_stop': 'closing the game',
        'setup_recommended': 'Recommended for your PC', 'setup_lighter': 'Lighter',
        'setup_framegen': 'With frame generation',
        'col_setup': 'Setup', 'col_fps': 'Average FPS', 'col_low': '1% low', 'col_gpu': 'Graphics card busy',
        'col_result': 'Result',
        'ok': 'OK', 'slow': 'Too slow', 'closed': 'The game closed (code {code})',
        'vram': 'Not enough video memory', 'lost': 'The graphics card stopped responding',
        'missed': 'The chapter did not load (menu presses missed)', 'focus': 'The game window was not in front',
        'nodata': 'Not measured', 'stopped': 'Stopped',
        'skip_dlss_fg': 'DLSS frame generation needs a GeForce RTX 40 or 50: FSR 3.1 frame generation is tried.',
        'skip_rdna12': 'Frame generation: these Radeon cards do not run FSR 3.1 in OWL.',
        'skip_60hz': 'Frame generation: on a 60 Hz screen it would mean a 30 FPS game, so it is left off.',
        'skip_fg_slow': 'Frame generation: the other setups stayed under 40 FPS, too low a base for it.',
        'skip_vram': '{what}: {why}',
        'pick_holds': 'This PC holds {target} FPS with {setup}: 1% low {low} FPS in a busy scene.',
        'pick_fg': 'With frame generation the game holds about {base} FPS and you see {shown}: Base frame rate is '
                   'set to {base}.',
        'pick_fast': '{setup} was the fastest: {fps} FPS on average, 1% low {low}.',
        'pick_30': 'The frame rate jumps around at this level, so the limit is set to 30 FPS for steady frames.',
        'pick_cpu': 'Your processor is the limit here (the graphics card was busy {busy}% of the time): lower '
                    'graphics will not help much.',
        'pick_none': 'No setup could be measured. Your settings were not changed.',
        'scene': 'One busy scene (chapter 2), 50 s per setup. Other places can be heavier.',
        'when': '{date} · OWL {owl} · {gpu}',
        'changed': 'Since the last run: {what}.',
    },
}


def tr(core, key, **values):
    text = TEXTS.get(getattr(core, 'LANG', 'en'), TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def folder(core):
    return Path(core.USER_DIR) / 'benchmark'


# -- what to try ----------------------------------------------------------------------------------

def _dlss_fg(name):
    return bool(re.search(r'\bRTX\s*[45]0\d\d', str(name).upper()))


def setups(core, card, settings, mb=None, full=True, hz=None):
    """(setups, skipped): the setups to try for this card, in the order of the table in the design, and
    the lines for what is not tried. A setup is {'id', 'settings': launcher.json values, 'graphics':
    settings.ini values, 'needs': the FPS an earlier setup must reach first (0: none)}. mb is the video
    memory the launcher plans with (None: unknown, nothing greyed). hz: the screen's refresh rate; at 60 Hz frame
    generation is not tried (it would mean a 30 FPS game)."""
    base = dict(settings)
    preset, _ = core.auto_preset(card)
    graphics, method = core.apply_preset('auto', base, card)
    method = method or base.get('res_method', 'upscale')
    common = {k: base[k] for k in ('res_method', 'upscale_quality', 'frame_gen') if k in base}
    common.update(frame_gen='off', base_fps='limit', graphics_preset='auto')
    rec = {'id': 'recommended', 'settings': dict(common), 'graphics': dict(graphics), 'needs': 0}
    out, skipped = [rec], []
    if method == 'native':  # Radeon RX 5000/6000: no FSR 3.1 at all
        lighter_graphics = {**graphics, 'render_resolution': '720p'}
        if lighter_graphics != graphics:  # a Steam Deck's Auto is 720p already: not the same setup twice
            out.append({'id': 'lighter', 'settings': dict(common), 'graphics': lighter_graphics, 'needs': 0})
        if full:
            skipped.append(tr(core, 'skip_rdna12'))
        fg = None
    elif method in ('dlss', 'fsr4'):
        out.append({'id': 'lighter', 'settings': {**common, 'upscale_quality': 'performance'},
                    'graphics': dict(graphics), 'needs': 0})
        fg = 'dlss' if method == 'dlss' and _dlss_fg(card[0]) else 'fsr3'
        if method == 'dlss' and fg == 'fsr3' and full:
            skipped.append(tr(core, 'skip_dlss_fg'))
    else:
        out.append({'id': 'lighter', 'settings': dict(common),
                    'graphics': {**graphics, 'render_resolution': '720p'}, 'needs': 0})
        fg = 'fsr3'
    if fg and full and hz and hz <= 61:
        skipped.append(tr(core, 'skip_60hz'))
        fg = None
    if fg and full:
        multiplier = str(core.frame_gen_max(card)) if fg == 'dlss' else '2'
        out.append({'id': 'framegen', 'settings': {**common, 'frame_gen': fg, 'frame_gen_multiplier': multiplier,
                                                   'base_fps': '0'},
                    'graphics': dict(graphics), 'needs': 40 if method == 'upscale' else 0})
    # The video memory tier (kzsf_vram): a setup with an option this card cannot pick is not run.
    try:
        import kzsf_vram
        kept = []
        for s in out:
            values = {**s['graphics'], **s['settings']}
            why = next((kzsf_vram.option_state(group, values[group], mb, 'detected', core.LANG)['why']
                        for group in ('render_resolution', 'frame_gen', 'frame_gen_multiplier')
                        if group in values and mb is not None
                        and kzsf_vram.option_state(group, values[group], mb, 'detected', core.LANG)['off']), '')
            if why:
                skipped.append(tr(core, 'skip_vram', what=tr(core, 'setup_' + s['id']), why=why))
            else:
                kept.append(s)
        out = kept
    except ImportError:
        pass
    for s in out:
        s['preset'] = preset
    return out, skipped


def minutes(n):
    return max(1, round(n * 2.75 + 0.5))


# -- the numbers of one window --------------------------------------------------------------------

def measure(lines):
    """The numbers of game.log lines from one measuring window: {'fps', 'shown', 'low1', 'gpu_busy',
    'waits', 'vram', 'lost', 'windows'}; fps / low1 None without Pacing lines of play."""
    flips = seconds = presents = 0.0
    p99s, busy = [], []
    waits = vram = 0
    lost = False
    for line in lines:
        found = PACING.match(line)
        if found and int(found.group(9)) >= 20:
            n, mean, p99 = int(found.group(2)), float(found.group(3)), float(found.group(4))
            if n and mean > 1.0:
                flips += n
                seconds += n * mean / 1000
                presents += int(found.group(6))
                p99s.append(p99)
            continue
        found = GPU_BUSY.match(line)
        if found:
            busy.append(int(found.group(2)))
            continue
        if COMPILE_WAIT.match(line):
            waits += 1
        elif VRAM_REFUSED.match(line):
            vram += 1
        elif any(word in line for word in DEVICE_LOST):
            lost = True
    if not seconds:
        return {'fps': None, 'shown': None, 'low1': None, 'gpu_busy': None, 'waits': waits, 'vram': vram,
                'lost': lost, 'windows': 0}
    return {'fps': round(flips / seconds, 1), 'shown': round(presents / seconds, 1),
            'low1': round(1000 / statistics.median(p99s), 1),
            'gpu_busy': round(statistics.mean(busy)) if busy else None,
            'waits': waits, 'vram': vram, 'lost': lost, 'windows': len(p99s)}


# -- choosing -------------------------------------------------------------------------------------

def verdict(result, target):
    """'ok' / 'slow' / a failure key for one setup's result."""
    if result.get('failure'):
        return result['failure']
    m = result.get('measure') or {}
    if m.get('lost'):
        return 'lost'
    if m.get('vram'):
        return 'vram'
    if m.get('low1') is None:
        return 'nodata'
    return 'ok' if m['low1'] >= target * HOLD_SHARE else 'slow'


def choose(core, results, hz=None):
    """{'id', 'settings', 'graphics', 'why': [lines], 'fps_limit': None | '30'} for the setup to use, or
    {'id': None, 'why': [..]} when none was measured. results: [{'setup', 'measure', 'failure'}] in the
    order tried (best-looking first)."""
    target = min(TARGET_FPS, hz) if hz and hz >= 30 else TARGET_FPS
    usable = [r for r in results if verdict(r, target) in ('ok', 'slow') and r['setup']['id'] != 'framegen']
    framegen = next((r for r in results if r['setup']['id'] == 'framegen'
                     and verdict(r, target) in ('ok', 'slow')), None)
    def label(r):
        return f'"{tr(core, "setup_" + r["setup"]["id"])}" ({summary_text(r["setup"])})'
    pick = next((r for r in usable if verdict(r, target) == 'ok'), None)
    why, extra, limit = [], {}, None
    if pick:
        why.append(tr(core, 'pick_holds', target=target, setup=label(pick), low=f"{pick['measure']['low1']:.0f}"))
    elif framegen and framegen['measure']['low1'] >= FG_MIN_BASE:
        pick = framegen
        base = max(b for b in BASES if b <= framegen['measure']['low1'])
        k = int(pick['setup']['settings'].get('frame_gen_multiplier', '2')) if pick['setup']['settings'].get(
            'frame_gen') == 'dlss' else 2
        extra = {'base_fps': str(base)}
        why.append(tr(core, 'pick_fg', base=base, shown=base * k))
    elif usable:
        pick = max(usable, key=lambda r: r['measure']['low1'])
        m = pick['measure']
        why.append(tr(core, 'pick_fast', setup=label(pick), fps=f"{m['fps']:.0f}",
                      low=f"{m['low1']:.0f}"))
        if m['low1'] < STEADY_30:
            limit = '30'
            why.append(tr(core, 'pick_30'))
    else:
        return {'id': None, 'why': [tr(core, 'pick_none')]}
    m = pick['measure']
    if m.get('gpu_busy') is not None and m['gpu_busy'] < CPU_BUSY and m['low1'] < target * HOLD_SHARE:
        why.append(tr(core, 'pick_cpu', busy=m['gpu_busy']))
    graphics = dict(pick['setup']['graphics'])
    if limit:
        graphics['fps_limit'] = limit
    return {'id': pick['setup']['id'], 'settings': {**pick['setup']['settings'], **extra}, 'graphics': graphics,
            'why': why}


# -- the sandbox user folder ----------------------------------------------------------------------

def sandbox(core):
    return folder(core) / 'game'


def prepare(core, settings, graphics, setup):
    """The sandbox user folder for one setup: launcher.json and settings.ini as the player has them with
    the setup on top, Select chapter open, the player's shader cache, a copy of the saves. Returns it."""
    from graphics_options import read_ini, write_keys
    user = sandbox(core)
    user.mkdir(parents=True, exist_ok=True)
    options = {**settings, **setup['settings'], 'cache_dir': str(core.cache_root()), 'save_dir': ''}
    options.pop('graphics_preset', None)
    (user / 'launcher.json').write_text(json.dumps(options, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    ini = dict(read_ini(core.SETTINGS_FILE)) if Path(core.SETTINGS_FILE).is_file() else {}
    ini.update({k: str(v) for k, v in {**graphics, **setup['graphics']}.items()})
    # Keys the game also keeps in settings.ini (SHARED_SETTINGS, upscale_quality among them) win over
    # launcher.json at load: write the setup's values there too, as save_launcher does (2026-12-25: the
    # player's upscale_quality=native turned a "Full resolution" test into a 1080p one).
    ini.update({k: text(options[k]) for k, (_, text) in getattr(core, 'SHARED_SETTINGS', {}).items() if k in options})
    ini.update(cheat_chapters='1', cheat_god='1', upscaling_from_menu='0')
    target = user / 'settings.ini'
    if target.exists():
        target.unlink()
    write_keys(target, ini)
    saves = Path(core.save_root()) / 'savedata'
    copy = user / 'ps4' / 'savedata'
    if copy.exists():
        shutil.rmtree(copy, ignore_errors=True)
    if saves.is_dir():
        shutil.copytree(saves, copy)
    return user


def clean(core):
    """Removes the sandbox (the end of a run, and a launcher start after a run that never ended)."""
    shutil.rmtree(sandbox(core), ignore_errors=True)


# -- the runner -----------------------------------------------------------------------------------

class Stopped(Exception):
    pass


class Runner:
    """Runs the setups one after another with a driver: start(user, setup) -> True, lines() -> game.log
    lines so far, alive() -> bool, press(token) -> bool (False when the window could not be brought
    forward), stop(), stop_requested() -> bool. progress(i, n, step) is called at every step."""

    def __init__(self, core, driver, setups_, settings, graphics, progress=None, sleep=time.sleep,
                 clock=time.monotonic):
        self.core, self.driver, self.setups = core, driver, setups_
        self.settings, self.graphics = settings, graphics
        self.progress = progress or (lambda i, n, step: None)
        self.sleep, self.clock = sleep, clock

    def _wait(self, test, timeout):
        end = self.clock() + timeout
        while self.clock() < end:
            if self.driver.stop_requested():
                raise Stopped
            if not self.driver.alive():
                return False
            if test():
                return True
            self.sleep(1)
        return False

    def _hold(self, seconds):
        end = self.clock() + seconds
        while self.clock() < end:
            if self.driver.stop_requested():
                raise Stopped
            self.sleep(min(1, end - self.clock()))

    def _tap(self, token):
        for _ in range(FOCUS_TRIES):
            if self.driver.press(token):
                self._hold(0.25)
                self.driver.press('')
                self._hold(0.7)
                return True
            self._hold(0.4)
        raise FocusLost

    def _draws_since(self, start):
        for line in reversed(self.driver.lines()[start:]):
            found = DRAWS.search(line)
            if found and line.startswith('Pacing:'):
                return int(found.group(1))
        return 0

    def run_one(self, i, setup):
        """One setup: {'setup', 'measure', 'failure'}."""
        n = len(self.setups)
        self.progress(i, n, 'step_start')
        user = prepare(self.core, self.settings, self.graphics, setup)
        if not self.driver.start(user, setup):
            return {'setup': setup, 'measure': None, 'failure': 'closed', 'code': None}
        try:
            if not self._wait(lambda: any(READY in l for l in self.driver.lines()), READY_TIMEOUT):
                return self._failed(setup, 'closed')
            self.progress(i, n, 'step_menu')
            self._hold(25)  # the title screen settles (shader_coverage.ps1)
            chapter, section = SCENE
            for token in ['cross', None, 'ly=255', 'cross', None] + ['ly=255'] * (chapter - 1) + \
                         ['lx=255'] * section + ['cross', 'cross']:
                if token is None:
                    self._hold(6)
                else:
                    self._tap(token)
            self.progress(i, n, 'step_load')
            chosen = len(self.driver.lines())
            if not self._wait(lambda: self._draws_since(chosen) >= LEVEL_DRAWS, LOAD_TIMEOUT):
                return self._failed(setup, 'missed' if self.driver.alive() else 'closed')
            if SCENE[0] != 1 and any(PROLOGUE in l for l in self.driver.lines()[chosen:]):
                return self._failed(setup, 'missed')
            self._hold(SETTLE_SECONDS)
            self.progress(i, n, 'step_measure')
            start = len(self.driver.lines())
            self._hold(STILL_SECONDS)
            for _ in range(SWEEP):
                self.driver.press('rx=255')
                self._hold(TURN_SECONDS)
                self.driver.press('rx=0')
                self._hold(TURN_SECONDS)
            self.driver.press('')
            self._hold(2)  # the last Pacing window of the sweep
            if not self.driver.alive():
                return self._failed(setup, 'closed')
            window = self.driver.lines()[start:]
            return {'setup': setup, 'measure': measure(window), 'failure': None}
        except FocusLost:
            return self._failed(setup, 'focus')
        finally:
            self.progress(i, n, 'step_stop')
            self.driver.press('')
            self.driver.stop()

    def _failed(self, setup, failure):
        code = self.driver.exit_code() if hasattr(self.driver, 'exit_code') else None
        return {'setup': setup, 'measure': None, 'failure': failure, 'code': code}

    def run(self):
        """Every setup (a 'missed' one gets one retry; two closes in a row end it): the results."""
        results, closes, current = [], 0, None
        try:
            for i, setup in enumerate(self.setups, 1):
                current = setup
                if setup.get('needs') and not any(
                        (r.get('measure') or {}).get('low1') and r['measure']['low1'] >= setup['needs']
                        for r in results):
                    continue
                result = self.run_one(i, setup)
                if result['failure'] == 'missed':
                    result = self.run_one(i, setup)
                results.append(result)
                closes = closes + 1 if result['failure'] == 'closed' else 0
                if closes >= 2:
                    break
        except Stopped:
            results.append({'setup': current, 'measure': None, 'failure': 'stopped'})
        finally:
            clean(self.core)
        return results


class FocusLost(Exception):
    pass


# -- the real game ----------------------------------------------------------------------------------

class GameDriver:
    """Starts the game as multiplayer rooms do (this launcher's --play with KZSF_USER_DIR), presses
    through GOW3_PAD_FILE with the window brought forward first, reads the sandbox's newest game.log."""

    def __init__(self, core, stop_flag=None):
        self.core = core
        self.stop_flag = stop_flag
        self.process = None
        self.log = None
        self.pad = None
        self.code = None

    def start(self, user, setup):
        core = self.core
        self.pad = user / 'bench-pad.txt'
        self.pad.write_text('', encoding='ascii')
        logs = user / 'logs'
        before = {p.name for p in logs.iterdir()} if logs.is_dir() else set()
        env = dict(os.environ, KZSF_USER_DIR=str(user), KZSF_NO_DIALOGS='1', GOW3_PAD_FILE=str(self.pad),
                   GOW3_FPS_LOG='1', GOW3_COMPILE_WAIT_LOG='1')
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

    def lines(self):
        try:
            return self.log.read_text(encoding='utf-8', errors='replace').splitlines() if self.log else []
        except OSError:
            return []

    def alive(self):
        return self.process is not None and self.process.poll() is None

    def exit_code(self):
        return None if self.process is None else self.process.poll()

    def stop_requested(self):
        return bool(self.stop_flag and self.stop_flag.is_set())

    def press(self, token):
        if token and not _focus_game(self.core):
            return False
        try:
            self.pad.write_text(token, encoding='ascii')
        except OSError:
            return False
        return True

    def stop(self):
        """Stops the game (the run's processes: the --play launcher and the game it started)."""
        if self.process is None:
            return
        subprocess.run(['taskkill', '/T', '/F', '/PID', str(self.process.pid)], capture_output=True,
                       creationflags=self.core.NO_WINDOW)
        try:
            self.process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            pass
        self.code = self.process.poll()


def _focus_game(core):
    """Brings the game's window forward (the port's bin/KillzoneShadowFall.exe), the mouse pointer parked in
    the bottom-left corner (the menus follow the mouse). True when it is in front."""
    try:
        import ctypes
        from ctypes import wintypes
        user32, kernel32 = ctypes.windll.user32, ctypes.windll.kernel32
        exe = str(Path(core.PORT_DIR) / 'bin' / 'KillzoneShadowFall.exe').lower()
        found = []

        @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
        def each(hwnd, _):
            if user32.IsWindowVisible(hwnd):
                pid = wintypes.DWORD()
                user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
                handle = kernel32.OpenProcess(0x1000, False, pid.value)  # PROCESS_QUERY_LIMITED_INFORMATION
                if handle:
                    buf = ctypes.create_unicode_buffer(1024)
                    size = wintypes.DWORD(1024)
                    if kernel32.QueryFullProcessImageNameW(handle, 0, buf, ctypes.byref(size)) and \
                            buf.value.lower() == exe:
                        found.append(hwnd)
                    kernel32.CloseHandle(handle)
            return True
        user32.EnumWindows(each, 0)
        if not found:
            return False
        height = user32.GetSystemMetrics(1)
        user32.SetCursorPos(4, height - 4)
        user32.keybd_event(0x12, 0, 0, 0)  # Alt, so Windows lets this process bring a window forward
        user32.keybd_event(0x12, 0, 2, 0)
        user32.ShowWindow(found[0], 9)
        user32.SetForegroundWindow(found[0])
        return user32.GetForegroundWindow() == found[0]
    except (AttributeError, OSError):
        return False


# -- history and the text export ------------------------------------------------------------------

def history_path(core):
    return folder(core) / 'history.json'


def history(core):
    """The saved results, newest first ([] when none or unreadable)."""
    try:
        data = json.loads(history_path(core).read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return []
    entries = data.get('runs') if isinstance(data, dict) else None
    return [e for e in entries if isinstance(e, dict)][::-1][:HISTORY_MAX] if isinstance(entries, list) else []


def record(core, results, pick, system, hz=None, now=None, skipped=None):
    """Adds one benchmark to history.json and returns the entry."""
    now = now or datetime.datetime.now()
    entry = {'date': now.strftime('%Y-%m-%d %H:%M'), 'owl': kzsf_platform.build_version(core), 'hz': hz, **system,
             'scene': f'{SCENE[0]}:{SCENE[1]}', 'pick': pick.get('id'), 'why': pick.get('why', []),
             'apply': {'settings': pick.get('settings', {}), 'graphics': pick.get('graphics', {})} if pick.get('id')
             else None, 'skipped': list(skipped or []),
             'runs': [{'id': r['setup']['id'], 'settings': summary_text(r['setup']),
                       'result': verdict(r, min(TARGET_FPS, hz) if hz else TARGET_FPS),
                       'code': r.get('code'), **(r.get('measure') or {})} for r in results]}
    old = history(core)[::-1]
    data = {'version': 1, 'runs': (old + [entry])[-HISTORY_MAX:]}
    path = history_path(core)
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix('.tmp')
    tmp.write_text(json.dumps(data, indent=1, ensure_ascii=False) + '\n', encoding='utf-8')
    os.replace(tmp, path)
    return entry


def summary_text(setup):
    """"Medium, DLSS performance, frame generation dlss 2x" from a setup's values (English, for the
    history and the export)."""
    s, g = setup['settings'], setup['graphics']
    parts = [str(setup.get('preset') or 'auto').capitalize()]
    if g.get('render_resolution') == '720p':
        parts.append('720p')
    else:
        method = {'upscale': 'FSR 3.1', 'fsr4': 'FSR 4', 'dlss': 'DLSS', 'xess': 'XeSS',
                  'fsr412': 'FSR 4.1.2'}.get(s.get('res_method'), '')
        parts.append(f"{method} {s.get('upscale_quality', 'native')}".strip())
    if s.get('frame_gen') in ('fsr3', 'dlss'):
        parts.append(f"frame generation {s['frame_gen'].upper()} {s.get('frame_gen_multiplier', '2')}x")
    return ', '.join(parts)


def system_info():
    """What the history keeps about the PC (no names, no paths)."""
    import kzsf_report
    gpus = kzsf_report.gpu_list()
    return {'gpu': gpus[0] if gpus else '', 'cpu': kzsf_report.cpu_name(), 'windows': kzsf_report.windows_version()}


def changes(entry, previous):
    """What differs from the run before: OWL version, graphics card / driver."""
    if not previous:
        return []
    out = []
    if entry.get('owl') != previous.get('owl'):
        out.append(f"OWL {previous.get('owl')} → {entry.get('owl')}")
    if entry.get('gpu') != previous.get('gpu'):
        out.append(f"{previous.get('gpu')} → {entry.get('gpu')}")
    return out


def export_text(entry):
    """One entry as plain text for a bug report (English; kzsf_report.scrub takes names and paths out)."""
    lines = [f"Killzone Shadow Fall OWL {entry.get('owl')} benchmark, {entry.get('date')}",
             f"Scene: chapter {entry.get('scene')}, 50 s per setup (10 s still, 40 s camera sweep)",
             f"GPU: {entry.get('gpu', '')}", f"CPU: {entry.get('cpu', '')}", f"Windows: {entry.get('windows', '')}",
             f"Screen: {entry.get('hz') or 'unknown'} Hz", '']
    for run in entry.get('runs', []):
        numbers = (f"{run['fps']:.1f} FPS, 1% low {run['low1']:.1f}, GPU busy {run.get('gpu_busy')}%"
                   if run.get('fps') is not None else 'not measured')
        lines.append(f"{run['id']}: {run.get('settings', '')}: {numbers}; {run.get('result')}"
                     + (f" (code {run['code']})" if run.get('code') not in (None, 0) else '')
                     + (f"; compile waits {run['waits']}" if run.get('waits') else ''))
    lines += ['', f"Picked: {entry.get('pick') or 'none'}"] + [f"  {w}" for w in entry.get('why', [])]
    text = '\n'.join(lines) + '\n'
    try:
        import kzsf_report
        return kzsf_report.scrub(text)
    except ImportError:
        return text


def save_export(core, entry):
    """Writes the export next to the history; returns the file."""
    name = 'benchmark-' + entry.get('date', '').replace('-', '').replace(' ', '-').replace(':', '') + '.txt'
    path = folder(core) / name
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(export_text(entry), encoding='utf-8')
    return path


def view(core):
    """The Benchmark page: {'texts', 'last', 'history', 'can_run'}."""
    entries = history(core)
    return {'texts': {k: v for k, v in TEXTS['en'].items()}, 'history': entries,
            'last': entries[0] if entries else None,
            'changed': changes(entries[0], entries[1]) if len(entries) > 1 else [],
            'can_run': bool(os.environ.get('KZSF_BENCH'))}
