#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Holds physical RAM (touched pages) so a test PC has about as much free memory as a player's.

  python -I tools\\ram_ballast.py --hold-mb 8000 --stop-file C:\\temp\\stop.txt      # holds 8000 MiB
  python -I tools\\ram_ballast.py --leave-free-mb 20400 --stop-file C:\\temp\\stop.txt   # until 20400 MiB are free
  python -I tools\\ram_ballast.py --report

Unlike tools\\commit_limit.py (commit charge, never touched) this one writes every page and touches them
again every few seconds so Windows keeps them in RAM (they are not the game's pages: nothing of the
game or anyone's data is read or written). It never changes a setting; it stops (and gives everything
back) on Ctrl+C, when --stop-file appears, or after --max-minutes (default 60). --log F writes the free
RAM every 5 s. Start it before the game, stop it after; it exits at once if the PC would be left with
less than --floor-mb (default 3000) free.
"""
import argparse
import ctypes
import os
import sys
import time
from ctypes import wintypes


class MemStatus(ctypes.Structure):
    _fields_ = [('dwLength', wintypes.DWORD), ('dwMemoryLoad', wintypes.DWORD),
                ('ullTotalPhys', ctypes.c_ulonglong), ('ullAvailPhys', ctypes.c_ulonglong),
                ('ullTotalPageFile', ctypes.c_ulonglong), ('ullAvailPageFile', ctypes.c_ulonglong),
                ('ullTotalVirtual', ctypes.c_ulonglong), ('ullAvailVirtual', ctypes.c_ulonglong),
                ('sullAvailExtendedVirtual', ctypes.c_ulonglong)]


def status():
    s = MemStatus()
    s.dwLength = ctypes.sizeof(s)
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(s))
    return s


def free_mb():
    return status().ullAvailPhys >> 20


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--hold-mb', type=int)
    ap.add_argument('--leave-free-mb', type=int)
    ap.add_argument('--floor-mb', type=int, default=3000)
    ap.add_argument('--stop-file')
    ap.add_argument('--max-minutes', type=int, default=60)
    ap.add_argument('--log')
    ap.add_argument('--report', action='store_true')
    a = ap.parse_args()
    s = status()
    print(f'RAM {s.ullTotalPhys >> 20} MiB, free {s.ullAvailPhys >> 20} MiB, commit free {s.ullAvailPageFile >> 20} MiB', flush=True)
    if a.report or (a.hold_mb is None and a.leave_free_mb is None):
        return 0
    k32 = ctypes.windll.kernel32
    k32.VirtualAlloc.restype = ctypes.c_void_p
    k32.VirtualAlloc.argtypes = [ctypes.c_void_p, ctypes.c_size_t, wintypes.DWORD, wintypes.DWORD]
    want = a.hold_mb if a.hold_mb is not None else max(0, free_mb() - a.leave_free_mb)
    want = min(want, max(0, free_mb() - a.floor_mb))
    chunks = []
    chunk = 256 << 20
    done = 0
    while done < want:
        size = min(chunk, (want - done) << 20)
        ptr = k32.VirtualAlloc(None, size, 0x3000, 0x04)  # MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE
        if not ptr:
            break
        ctypes.memset(ptr, 0x5a, size)  # every page written: backed by RAM, not by the zero page
        chunks.append((ptr, size))
        done += size >> 20
    print(f'holding {done} MiB; free now {free_mb()} MiB', flush=True)
    log = open(a.log, 'w') if a.log else None
    end = time.time() + a.max_minutes * 60
    tick = 0
    while time.time() < end and not (a.stop_file and os.path.exists(a.stop_file)):
        time.sleep(1)
        tick += 1
        for ptr, size in chunks:  # keep them hot: one byte per page of a rotating 1/5 of the chunks
            pass
        if tick % 3 == 0:
            for i, (ptr, size) in enumerate(chunks):
                if (i + tick // 3) % 4 == 0:
                    ctypes.memset(ptr, 0x5a, size)
        if log and tick % 5 == 0:
            log.write(f'{time.strftime("%H:%M:%S")},{free_mb()}\n')
            log.flush()
    for ptr, size in chunks:
        k32.VirtualFree(ctypes.c_void_p(ptr), 0, 0x8000)
    print('released', flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
