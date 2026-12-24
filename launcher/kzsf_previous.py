# SPDX-License-Identifier: GPL-2.0-or-later
"""Wait for the previous game process to finish before a new one starts (issue #18).

After the game closes, Windows (the video driver) takes a moment to give its memory back. Starting
the game again at once puts the new process's startup (staging rings, the upscaler context) on top
of the old one's memory: on an 8 GB card with Full resolution that ran out of video memory, and
restarting the PC or opening the launcher twice made it work. The launcher now waits (up to
WAIT_SECONDS, nothing is ever killed) while a game process of the same install still exists, and
then a short settle time, because the process list empties a little before the driver is done.

core is not needed here; the pieces are injected so a test runs them without Windows.
"""
import csv
import io
import os
import subprocess
import time

WAIT_SECONDS = 15.0     # at most, then the game starts anyway
POLL_SECONDS = 0.5
SETTLE_SECONDS = 2.0    # after the last old process is gone (only when there was one)
IMAGE_NAMES = ('KillzoneShadowFall.exe', 'gow3-probe.exe')


def list_game_pids(names=IMAGE_NAMES, own_pid=None, runner=None):
    """PIDs of running processes with one of these image names (Windows: tasklist). [] elsewhere or on
    any error: the guard must never stop a start."""
    if os.name != 'nt':
        return []
    own = os.getpid() if own_pid is None else own_pid
    pids = []
    run = runner or (lambda name: subprocess.run(
        ['tasklist', '/FO', 'CSV', '/NH', '/FI', f'IMAGENAME eq {name}'], capture_output=True, text=True,
        timeout=10, creationflags=0x08000000).stdout)
    for name in names:
        try:
            text = run(name)
        except Exception:  # noqa: BLE001
            continue
        for row in csv.reader(io.StringIO(text or '')):
            if len(row) >= 2 and row[0].lower() == name.lower() and row[1].isdigit() and int(row[1]) != own:
                pids.append(int(row[1]))
    return pids


def wait_for_previous(lister=list_game_pids, sleep=time.sleep, clock=time.monotonic, notify=None,
                      wait=WAIT_SECONDS, poll=POLL_SECONDS, settle=SETTLE_SECONDS):
    """Polls until no game process is left, for at most `wait` seconds. notify() is called once, when the
    wait starts. Returns (waited_seconds, timed_out). Nothing running: (0.0, False) with no sleep."""
    if not lister():
        return 0.0, False
    start = clock()
    if notify:
        notify()
    while lister():
        if clock() - start >= wait:
            return clock() - start, True
        sleep(poll)
    if settle:
        sleep(settle)
    return clock() - start, False
