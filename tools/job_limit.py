#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""owl-14-ram5: a hard commit limit for the game process alone (a Windows job object).

  python -I job_limit.py --prefix E:\\Games\\KZSF-build\\owl-test-14texcover --process-gb 12.2 --stop-file stop.txt --log job.txt

tools\\commit_limit.py takes commit from the whole PC, and Windows answers by growing the page file: at 4K with
the Best pack the game committed 28 GB against an "emulated limit" of 12 (crash matrix cell C01), and the PC's
free commit fell to 5 MiB for every other program. This helper limits one process instead: every --every seconds
(default 0.05) it looks for a process whose path starts with --prefix and ends with --name (default
KillzoneShadowFall.exe) and puts each new one into a job with JOB_OBJECT_LIMIT_PROCESS_MEMORY = --process-gb.
That process then cannot commit more than that, whatever the page file does, as on a PC whose page file is
fixed or whose disk is full; GlobalMemoryStatusEx inside it reports the smaller of the PC's and the job's
room, so the game reads its free commit as it would there. Nothing else on the PC is touched, and the job goes
away with this helper (the process keeps running, the limit stays until it ends).

It holds until the stop file appears or --max-minutes pass; the log gets one line a process and, at the end,
the highest commit of a process in the job (the job's own counter).
"""
import argparse
import ctypes
import os
import sys
import time
from ctypes import wintypes

GIB = 1 << 30
MIB = 1 << 20


class BasicLimits(ctypes.Structure):
    _fields_ = [('PerProcessUserTimeLimit', ctypes.c_longlong), ('PerJobUserTimeLimit', ctypes.c_longlong),
                ('LimitFlags', wintypes.DWORD), ('MinimumWorkingSetSize', ctypes.c_size_t),
                ('MaximumWorkingSetSize', ctypes.c_size_t), ('ActiveProcessLimit', wintypes.DWORD),
                ('Affinity', ctypes.c_size_t), ('PriorityClass', wintypes.DWORD), ('SchedulingClass', wintypes.DWORD)]


class IoCounters(ctypes.Structure):
    _fields_ = [(n, ctypes.c_ulonglong) for n in ('ReadOperationCount', 'WriteOperationCount', 'OtherOperationCount',
                                                  'ReadTransferCount', 'WriteTransferCount', 'OtherTransferCount')]


class ExtendedLimits(ctypes.Structure):
    _fields_ = [('BasicLimitInformation', BasicLimits), ('IoInfo', IoCounters), ('ProcessMemoryLimit', ctypes.c_size_t),
                ('JobMemoryLimit', ctypes.c_size_t), ('PeakProcessMemoryUsed', ctypes.c_size_t),
                ('PeakJobMemoryUsed', ctypes.c_size_t)]


EXTENDED = 9                    # JobObjectExtendedLimitInformation
LIMIT_PROCESS_MEMORY = 0x100    # JOB_OBJECT_LIMIT_PROCESS_MEMORY
LIMIT_JOB_MEMORY = 0x200        # JOB_OBJECT_LIMIT_JOB_MEMORY


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--prefix', required=True)
    ap.add_argument('--name', default='KillzoneShadowFall.exe')
    ap.add_argument('--process-gb', type=float, required=True)
    ap.add_argument('--stop-file', required=True)
    ap.add_argument('--whole-job', action='store_true', help='also JOB_OBJECT_LIMIT_JOB_MEMORY (all processes of the job together)')
    ap.add_argument('--log')
    ap.add_argument('--every', type=float, default=0.05)
    ap.add_argument('--max-minutes', type=float, default=70)
    a = ap.parse_args()
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    psapi = ctypes.WinDLL('psapi', use_last_error=True)
    k32.OpenProcess.restype = wintypes.HANDLE
    k32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    k32.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
    k32.CloseHandle.argtypes = [wintypes.HANDLE]
    k32.CreateJobObjectW.restype = wintypes.HANDLE
    k32.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
    k32.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
    k32.QueryInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p]
    k32.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]

    def say(text):
        line = f'{time.strftime("%H:%M:%S")} {text}'
        print(line, flush=True)
        if a.log:
            with open(a.log, 'a', encoding='utf-8') as f:
                f.write(line + '\n')

    job = k32.CreateJobObjectW(None, None)
    if not job:
        say(f'no job object (error {ctypes.get_last_error()})')
        return 1
    limits = ExtendedLimits()
    limits.BasicLimitInformation.LimitFlags = LIMIT_PROCESS_MEMORY | (LIMIT_JOB_MEMORY if a.whole_job else 0)
    limits.ProcessMemoryLimit = int(a.process_gb * GIB)
    limits.JobMemoryLimit = limits.ProcessMemoryLimit if a.whole_job else 0
    if not k32.SetInformationJobObject(job, EXTENDED, ctypes.byref(limits), ctypes.sizeof(limits)):
        say(f'the job took no limit (error {ctypes.get_last_error()})')
        return 1
    say(f'job ready: a process of {a.name} under {a.prefix} may commit {limits.ProcessMemoryLimit // MIB} MiB')
    prefix = os.path.normcase(a.prefix.rstrip('\\') + '\\')
    name = os.path.normcase(a.name)
    seen = set()       # process ids that were looked at (ours or not)
    ours = 0
    ids = (wintypes.DWORD * 8192)()
    end = time.time() + a.max_minutes * 60
    while not os.path.exists(a.stop_file) and time.time() < end:
        got = wintypes.DWORD(0)
        if psapi.EnumProcesses(ids, ctypes.sizeof(ids), ctypes.byref(got)):
            now = set(ids[:got.value // 4])
            seen &= now            # an id may be used again by a later process
            for pid in now - seen:
                # PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_QUOTA | PROCESS_TERMINATE
                h = k32.OpenProcess(0x1000 | 0x0100 | 0x0001, False, pid)
                if not h:
                    seen.add(pid)   # not ours to open (a system process): never the game
                    continue
                buf = ctypes.create_unicode_buffer(1024)
                n = wintypes.DWORD(1024)
                ok = k32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(n))
                path = os.path.normcase(buf.value) if ok else ''
                if path.startswith(prefix) and path.endswith('\\' + name):
                    if k32.AssignProcessToJobObject(job, h):
                        ours += 1
                        say(f'process {pid} is in the job (limit {limits.ProcessMemoryLimit // MIB} MiB)')
                    else:
                        say(f'process {pid} could not be put in the job (error {ctypes.get_last_error()})')
                k32.CloseHandle(h)
                seen.add(pid)
        time.sleep(a.every)
    out = ExtendedLimits()
    peak = '-'
    if k32.QueryInformationJobObject(job, EXTENDED, ctypes.byref(out), ctypes.sizeof(out), None):
        peak = f'{out.PeakProcessMemoryUsed // MIB} MiB'
    say(f'end: {ours} processes were in the job; the highest commit of one was {peak} of {limits.ProcessMemoryLimit // MIB}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
