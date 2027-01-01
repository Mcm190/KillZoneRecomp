#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Drives the game for unattended tests on Linux: headless gamescope, scripted pad, screenshots.

  drive.py --game <dump> [--update <patch>] [--user local/test] start
  drive.py tap cross [down ...]      buttons one after another
  drive.py hold "lx=255 r2" 2.0      hold tokens (src/runtime_pad.c, GOW3_PAD_FILE) for a time
  drive.py press back+start 0.15     a real gamepad's buttons (start it with --vpad; tools/linux/vpad.py)
  drive.py shot out.png              the game's own F12 picture (the overlay's menus are not in it)
  drive.py screen out.png            what the screen shows, menus included (gamescope)
  drive.py wait <regex> <seconds>    until a line of game.log matches
  drive.py stop | status | log
"""
import argparse
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import signal
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]


def desktop_session():
    """The running desktop's display variables (KDE or GNOME), for a shell that was started without them."""
    wanted = ('DISPLAY', 'WAYLAND_DISPLAY', 'XAUTHORITY', 'DBUS_SESSION_BUS_ADDRESS', 'XDG_RUNTIME_DIR',
              'XDG_SESSION_TYPE', 'XDG_CURRENT_DESKTOP')
    for shell in ('plasmashell', 'gnome-shell'):
        for pid in subprocess.run(['pgrep', '-x', shell], capture_output=True, text=True).stdout.split():
            pairs = (x.partition('=') for x in Path(f'/proc/{pid}/environ').read_text(errors='replace').split('\0'))
            return {k: v for k, _, v in pairs if k in wanted}
    return {}


class Game:
    def __init__(self, user):
        self.user = Path(user).resolve()
        self.user.mkdir(parents=True, exist_ok=True)
        self.pad, self.trigger = self.user / 'pad.txt', self.user / 'shot.now'
        self.pidfile = self.user / 'drive.pid'
        self.before = self.user / 'drive.before'  # the log folder of the run before this one
        self.fifo, self.padpid = self.user / 'vpad.fifo', self.user / 'vpad.pid'

    def start(self, game, update='', launcher=None, ini=None, env=None, size='1920x1080', command=None,
              appimage='', kwin=False, refresh=60, vpad=False, desktop=False):
        self.stop()
        for path, values, sep in ((self.user / 'launcher.json', launcher, None), (self.user / 'settings.ini', ini, '=')):
            if not values:
                continue
            if sep is None:
                data = json.loads(path.read_text()) if path.is_file() else {}
                data.update(values)
                path.write_text(json.dumps(data, indent=1))
            else:
                lines = path.read_text().splitlines() if path.is_file() else []
                lines = [x for x in lines if x.split('=')[0] not in values] + [f'{k}={v}' for k, v in values.items()]
                path.write_text('\n'.join(lines) + '\n')
        self.pad.write_text('')
        w, h = size.split('x')
        python = ROOT / 'out/venv/bin/python'
        if appimage:  # as a player starts it: the file and the game folder, nothing else
            command = [str(Path(appimage).resolve())]
        command = command or [str(python if python.is_file() else sys.executable), str(ROOT / 'launcher/kzsf_launcher.py')]
        full = {**os.environ, 'XDG_RUNTIME_DIR': os.environ.get('XDG_RUNTIME_DIR', f'/run/user/{os.getuid()}'),
                'KZSF_USER_DIR': str(self.user), 'GOW3_PAD_FILE': str(self.pad), 'GOW3_FPS_LOG': '1',
                'GOW3_SCREENSHOT_FILE': str(self.trigger), 'SDL_AUDIO_DRIVER': 'dummy', 'PYTHONUNBUFFERED': '1',
                **(env or {})}
        if desktop:  # a window to watch on the running desktop, with sound
            full.update(desktop_session())
            if not (env or {}).get('SDL_AUDIO_DRIVER'):
                full.pop('SDL_AUDIO_DRIVER', None)
        else:
            for name in ('DISPLAY', 'WAYLAND_DISPLAY'):
                full.pop(name, None)
        screen = ['gamescope', '--backend', 'headless', '-W', w, '-H', h, '-w', w, '-h', h, '-r', str(refresh), '--']
        if kwin:  # KDE's compositor on a virtual screen, with a session bus of its own
            screen = ['dbus-run-session', '--', 'kwin_wayland', '--virtual', '--width', w, '--height', h, '--xwayland',
                      '--no-lockscreen', '--socket', f'kzsf-test-{os.getpid()}', '--exit-with-session']
        if desktop:
            screen = []
        args = [*screen,
                *command, *([str(game)] if appimage else
                            ['--play', f'--game={game}', *([f'--update={update}'] if update else [])])]
        if kwin:  # it takes one command line
            args = [*screen, shlex.join(args[len(screen):])]
        self.before.unlink(missing_ok=True)
        if last := self.rundir():
            self.before.write_text(last.name)
        log = open(self.user / 'drive.log', 'wb')
        process = subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT, env=full,
                                   start_new_session=True)
        self.pidfile.write_text(str(process.pid))
        if vpad:
            self.fifo.unlink(missing_ok=True)
            helper = subprocess.Popen([sys.executable, str(ROOT / 'tools/linux/vpad.py'), 'serve', str(self.fifo)],
                                      stdin=subprocess.DEVNULL, start_new_session=True)
            self.padpid.write_text(str(helper.pid))
        return process

    def press(self, command):
        """Plays one vpad.py line on the virtual gamepad and waits until it is over."""
        with open(self.fifo, 'w') as pad:
            pad.write(command + '\n')
        time.sleep(sum(float(x) for x in command.split()[1:]) + 0.4)

    def screen(self, target):
        """The composited picture of the headless gamescope (the overlay's menus too)."""
        names = re.findall(r"Wayland display '([^']+)'|GAMESCOPE_WAYLAND_DISPLAY=(\S+)", self.log())
        for pid in [] if names else self.pids():
            try:
                env = Path(f'/proc/{pid}/environ').read_bytes().split(b'\0')
            except OSError:
                continue
            names += [('', x.split(b'=', 1)[1].decode()) for x in env if x.startswith(b'GAMESCOPE_WAYLAND_DISPLAY=')]
        if not names:
            return None
        target = Path(target).resolve()
        target.unlink(missing_ok=True)
        subprocess.run(['gamescopectl', 'screenshot', str(target)], capture_output=True,
                       env={**os.environ, 'GAMESCOPE_WAYLAND_DISPLAY': max(names[-1], key=len)})
        for _ in range(40):
            time.sleep(0.25)
            if target.is_file() and target.stat().st_size:
                time.sleep(0.5)
                return str(target)
        return None

    def pids(self):
        """The processes of the session this driver started."""
        if not self.pidfile.is_file():
            return []
        out = subprocess.run(['ps', '-o', 'pid=', '-s', self.pidfile.read_text().strip()], capture_output=True, text=True)
        return [int(x) for x in out.stdout.split()]

    def game_pid(self):
        for pid in self.pids():
            try:
                if os.path.basename(os.readlink(f'/proc/{pid}/exe')) in ('gow3-probe', 'KillzoneShadowFall'):
                    return pid
            except OSError:
                pass
        return 0

    def stop(self):
        if self.padpid.is_file():  # the virtual gamepad, when its process is still the one started here
            pid = self.padpid.read_text().strip()
            try:
                if b'vpad.py' in Path(f'/proc/{pid}/cmdline').read_bytes():
                    os.kill(int(pid), signal.SIGTERM)  # (SIGINT is ignored after a start from a background shell)
            except (OSError, ValueError):
                pass
            self.padpid.unlink(missing_ok=True)
        for sig in (signal.SIGTERM, signal.SIGKILL):
            for pid in self.pids():
                try:
                    os.kill(pid, sig)
                except OSError:
                    pass
            for _ in range(20):
                if not self.pids():
                    self.pidfile.unlink(missing_ok=True)
                    return
                time.sleep(0.25)

    def rundir(self):
        logs = self.user / 'logs'
        runs = sorted((d for d in logs.iterdir() if d.is_dir()), key=lambda d: d.stat().st_mtime) if logs.is_dir() else []
        # Only a run of the process started last: the newest folder may still be the one before it.
        before = self.before.read_text() if self.before.is_file() else ''
        return runs[-1] if runs and runs[-1].name != before else None

    def log(self):
        run = self.rundir()
        text = ''
        for path in (self.user / 'drive.log', run and run / 'game.log'):
            if path and path.is_file():
                text += path.read_text(errors='replace')
        return text

    def wait(self, pattern, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if match := re.findall(pattern, self.log()):
                return match[-1]
            if not self.pids():
                return None
            time.sleep(1)
        return None

    def hold(self, tokens, seconds):
        self.pad.write_text(tokens)
        time.sleep(seconds)
        self.pad.write_text('')

    def tap(self, *names, after=0.7):
        sticks = {'sdown': 'ly=255', 'sup': 'ly=0', 'sleft': 'lx=0', 'sright': 'lx=255'}
        for name in names:
            self.hold(sticks.get(name, name), 0.25)
            time.sleep(after)

    def shots(self):
        return {p for p in self.user.rglob('*') if p.suffix in ('.png', '.jpg') and 'screenshots' in p.parts}

    def shot(self, target, seconds=8):
        before = self.shots()
        self.trigger.write_text('')
        for _ in range(int(seconds * 4)):
            time.sleep(0.25)
            if new := self.shots() - before:
                time.sleep(0.5)
                shutil.move(str(max(new, key=lambda p: p.stat().st_mtime)), target)
                return target
        self.trigger.unlink(missing_ok=True)
        return None

    def fps(self, count=3):
        return re.findall(r'FPS log: ([\d.]+) FPS', self.log())[-count:]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--user', default=str(ROOT / 'local/test'))
    parser.add_argument('--game')
    parser.add_argument('--update', default='')
    parser.add_argument('--set', action='append', default=[], help='launcher.json key=json value')
    parser.add_argument('--ini', action='append', default=[], help='settings.ini key=value')
    parser.add_argument('--env', action='append', default=[])
    parser.add_argument('--size', default='1920x1080')
    parser.add_argument('--appimage', default='', help='start this AppImage with the game folder instead')
    parser.add_argument('--desktop', action='store_true', help='a window on the running desktop, to watch')
    parser.add_argument('--kwin', action='store_true', help='headless KWin instead of gamescope')
    parser.add_argument('--refresh', type=int, default=60, help="the headless gamescope screen's Hz")
    parser.add_argument('--vpad', action='store_true', help='a virtual gamepad for "press"')
    parser.add_argument('action')
    parser.add_argument('rest', nargs='*')
    a = parser.parse_args()
    game = Game(a.user)
    if a.action == 'start':
        def value(text):
            try:
                return json.loads(text)
            except ValueError:
                return text
        pairs = [x.split('=', 1) for x in a.set]
        game.start(a.game, a.update, {k: value(v) for k, v in pairs}, dict(x.split('=', 1) for x in a.ini),
                   dict(x.split('=', 1) for x in a.env), a.size, appimage=a.appimage, kwin=a.kwin, desktop=a.desktop,
                   refresh=a.refresh, vpad=a.vpad)
    elif a.action == 'tap':
        game.tap(*a.rest)
    elif a.action == 'hold':
        game.hold(a.rest[0], float(a.rest[1]))
    elif a.action == 'press':
        game.press(' '.join(a.rest))
    elif a.action == 'screen':
        print(game.screen(a.rest[0]) or 'no picture')
    elif a.action == 'shot':
        print(game.shot(a.rest[0]) or 'no picture')
    elif a.action == 'wait':
        print(game.wait(a.rest[0], float(a.rest[1])))
    elif a.action == 'stop':
        game.stop()
    elif a.action == 'log':
        print(game.rundir())
    print('running' if game.game_pid() else 'not running', 'fps', game.fps())


if __name__ == '__main__':
    main()
