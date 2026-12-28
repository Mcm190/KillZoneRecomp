#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""VMMap-like breakdown of a running process's memory (read-only; it only asks Windows about the pages).

  python -I tools\\memmap.py --name KillzoneShadowFall            # one snapshot
  python -I tools\\memmap.py --pid 1234 --top 25 --csv out.csv

Per region type (Image, Mapped file, Mapped pagefile section, Private) it prints committed MiB and the part
that is in the working set (RAM) right now; then the biggest regions, with the file for mapped ones. For
this game: the guest pool is a pagefile-backed Mapped section (about 6.9 GB), the pipeline/texture caches
are Private heap or Mapped files, Vulkan/driver memory shows as Private.
"""
import argparse
import csv
import ctypes
import subprocess
import sys
from ctypes import wintypes

PAGE = 4096
MEM_COMMIT = 0x1000
TYPES = {0x1000000: 'Image', 0x40000: 'Mapped', 0x20000: 'Private'}


class MBI(ctypes.Structure):
    _fields_ = [('BaseAddress', ctypes.c_void_p), ('AllocationBase', ctypes.c_void_p), ('AllocationProtect', wintypes.DWORD),
                ('PartitionId', wintypes.WORD), ('RegionSize', ctypes.c_size_t), ('State', wintypes.DWORD),
                ('Protect', wintypes.DWORD), ('Type', wintypes.DWORD)]


class WSEX_BLOCK(ctypes.Structure):
    _fields_ = [('VirtualAddress', ctypes.c_void_p), ('Attributes', ctypes.c_size_t)]


def find_pid(name):
    out = subprocess.run(['powershell', '-NoProfile', '-Command',
                          f"(Get-Process -Name '{name}' -ErrorAction SilentlyContinue | Sort-Object WorkingSet64 -Descending | Select-Object -First 1).Id"],
                         capture_output=True, text=True).stdout.strip()
    return int(out) if out.isdigit() else None


def resident(k32, psapi, handle, base, size):
    """Pages of [base, base+size) in the working set (QueryWorkingSetEx, 4096-page batches)."""
    pages = size // PAGE
    count = 0
    step = 8192
    for first in range(0, pages, step):
        n = min(step, pages - first)
        arr = (WSEX_BLOCK * n)()
        for i in range(n):
            arr[i].VirtualAddress = base + (first + i) * PAGE
        if psapi.QueryWorkingSetEx(handle, arr, ctypes.sizeof(arr)):
            count += sum(1 for b in arr if b.Attributes & 1)
    return count * PAGE


def resident_runs(psapi, handle, base, size):
    """Runs (address, bytes) of the pages of [base, base+size) that are in the working set."""
    pages = size // PAGE
    step = 16384
    start = None
    for first in range(0, pages, step):
        n = min(step, pages - first)
        arr = (ctypes.c_size_t * (2 * n))()
        arr[0:2 * n:2] = list(range(base + first * PAGE, base + (first + n) * PAGE, PAGE))
        flags = arr[1:2 * n:2] if psapi.QueryWorkingSetEx(handle, arr, ctypes.sizeof(arr)) else [0] * n
        for i, f in enumerate(flags):
            if f & 1:
                if start is None:
                    start = base + (first + i) * PAGE
            elif start is not None:
                yield start, base + (first + i) * PAGE - start
                start = None
    if start is not None:
        yield start, base + pages * PAGE - start


def count_bytes(k32, psapi, handle, regions, patterns):
    """How often each of `patterns` is in the private memory that is in RAM (pages that are not are left alone:
    reading them would bring them in). Returns ([copies], MiB read, [{region size class: copies}])."""
    k32.ReadProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    total = [0] * len(patterns)
    read = 0
    per_class = [{} for _ in patterns]
    keep = max(len(p) for p in patterns) - 1
    for r in regions:
        if r['type'] != 'Private':
            continue
        k = 'regions >= 256 MiB' if r['size'] >= (256 << 20) else 'regions 48-255 MiB' if r['size'] >= (48 << 20) else 'regions 16-47 MiB' if r['size'] >= (16 << 20) else 'regions < 16 MiB'
        for base, size in r['parts']:
            for start, length in resident_runs(psapi, handle, base, size):
                tail = b''
                off = 0
                while off < length:
                    n = min(32 << 20, length - off)
                    buf = (ctypes.c_char * n)()
                    got = ctypes.c_size_t(0)
                    if not k32.ReadProcessMemory(handle, ctypes.c_void_p(start + off), buf, n, ctypes.byref(got)) or got.value != n:
                        tail = b''
                        off += n
                        continue
                    data = tail + buf.raw
                    for i, p in enumerate(patterns):
                        # Of the bytes kept from the read before, only as many as cannot hold all of `p`.
                        found = data.count(p, max(0, len(tail) - (len(p) - 1)))
                        if found:
                            total[i] += found
                            per_class[i][k] = per_class[i].get(k, 0) + found
                    tail = data[len(data) - keep:] if keep else b''
                    read += n
                    off += n
    return total, read >> 20, per_class


def peek(k32, handle, region):
    """' zero N/64, bytes ...': all-zero pages among 64 sampled across the region, and its first 24 bytes."""
    k32.ReadProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    pages = [(base, size) for base, size in region['parts']]
    total = sum(size for _, size in pages)
    zero = read = 0
    first = b''
    buf = (ctypes.c_char * PAGE)()
    got = ctypes.c_size_t(0)
    for i in range(64):
        offset = (total // 64) * i // PAGE * PAGE
        for base, size in pages:
            if offset < size:
                if k32.ReadProcessMemory(handle, ctypes.c_void_p(base + offset), buf, PAGE, ctypes.byref(got)) and got.value == PAGE:
                    read += 1
                    data = bytes(buf)
                    zero += not any(data)
                    if i == 0:
                        first = data[:24]
                break
            offset -= size
    return f'  zero {zero}/{read}, bytes {first.hex()}'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--pid', type=int)
    ap.add_argument('--name', default='KillzoneShadowFall')
    ap.add_argument('--top', type=int, default=20)
    ap.add_argument('--min-mb', type=int, default=64)
    ap.add_argument('--csv')
    ap.add_argument('--scan-spirv', action='store_true', help='count SPIR-V blobs (magic 0x07230203 + version 1.x) in private memory')
    ap.add_argument('--count-bytes', metavar='HEX', nargs='+', help='count how often these bytes are in the private memory that is in RAM (for example the first bytes of a blob that may be held many times)')
    ap.add_argument('--peek', action='store_true', help='for each big region: how many of 64 sampled pages are all zero, and its first bytes (to tell tables from heaps)')
    a = ap.parse_args()
    pid = a.pid or find_pid(a.name)
    if not pid:
        print('process not found')
        return 1
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    psapi = ctypes.WinDLL('psapi', use_last_error=True)
    k32.OpenProcess.restype = wintypes.HANDLE
    h = k32.OpenProcess(0x0400 | 0x0010, False, pid)  # QUERY_INFORMATION | VM_READ
    if not h:
        print('cannot open the process (run as the same user)')
        return 1
    k32.VirtualQueryEx.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.POINTER(MBI), ctypes.c_size_t]
    psapi.QueryWorkingSetEx.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD]
    psapi.GetMappedFileNameW.argtypes = [wintypes.HANDLE, ctypes.c_void_p, wintypes.LPWSTR, wintypes.DWORD]
    addr = 0
    mbi = MBI()
    regions = []  # merged by allocation base + type
    cur = None
    while k32.VirtualQueryEx(h, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(mbi)):
        base = mbi.BaseAddress or 0
        size = mbi.RegionSize
        if mbi.State == MEM_COMMIT:
            typ = TYPES.get(mbi.Type, hex(mbi.Type))
            key = (mbi.AllocationBase, typ)
            if cur and cur['key'] == key and cur['end'] == base:
                cur['size'] += size
                cur['end'] = base + size
            else:
                cur = {'key': key, 'type': typ, 'base': base, 'size': size, 'end': base + size, 'alloc': mbi.AllocationBase}
                regions.append(cur)
            if True:
                cur.setdefault('parts', []).append((base, size))
        addr = base + size
        if addr >= 0x7FFFFFFF0000:
            break
    totals = {}
    for r in regions:
        r['ws'] = 0
        for base, size in r['parts']:
            r['ws'] += resident(k32, psapi, h, base, size)
        if r['size'] >= (a.min_mb << 20):
            if r['type'] != 'Private':
                buf = ctypes.create_unicode_buffer(520)
                if psapi.GetMappedFileNameW(h, ctypes.c_void_p(r['base']), buf, 520):
                    r['file'] = buf.value.split('\\')[-1]
        t = totals.setdefault(r['type'], [0, 0, 0])
        t[0] += r['size']
        t[1] += r['ws']
        t[2] += 1
    if a.count_bytes:
        patterns = [bytes.fromhex(p) for p in a.count_bytes]
        copies, mib, per_class = count_bytes(k32, psapi, h, regions, patterns)
        for p, c, k in zip(patterns, copies, per_class):
            print(f'bytes {p.hex()}: {c} copies in the private memory that is in RAM ({mib} MiB read); {k}')
    if a.scan_spirv:
        import re
        k32.ReadProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
        pat = re.compile(b'\x03\x02\x23\x07(?:\x00\x00\x01\x00|\x00\x03\x01\x00|\x00\x04\x01\x00|\x00\x05\x01\x00|\x00\x06\x01\x00)(....)(....)\x00\x00\x00\x00', re.S)
        total = 0
        bound_sum = 0
        per_class = {}
        for r in regions:
            if r['type'] != 'Private':
                continue
            for base, size in r['parts']:
                off = 0
                while off < size:
                    n = min(64 << 20, size - off)
                    buf = (ctypes.c_char * n)()
                    got = ctypes.c_size_t(0)
                    if k32.ReadProcessMemory(h, ctypes.c_void_p(base + off), buf, n, ctypes.byref(got)) and got.value:
                        data = bytes(buf)[:got.value]
                        for m in pat.finditer(data):
                            total += 1
                            bound_sum += int.from_bytes(m.group(2), 'little')
                            k = 'in region >=100 MiB' if r['size'] >= (100 << 20) else 'in region 48-99' if r['size'] >= (48 << 20) else 'in region <48'
                            per_class[k] = per_class.get(k, 0) + 1
                    off += n
        print(f'SPIR-V blobs in private memory: {total} (sum of id bounds {bound_sum}); {per_class}')
    print(f'pid {pid}')
    print(f'{"type":10} {"committed MiB":>14} {"in RAM MiB":>12} {"regions":>8}')
    for typ, (c, w, n) in sorted(totals.items(), key=lambda kv: -kv[1][0]):
        print(f'{typ:10} {c >> 20:14} {w >> 20:12} {n:8}')
    big = sorted((r for r in regions if r['size'] >= (a.min_mb << 20)), key=lambda r: -r['size'])[:a.top]
    print(f'\nbiggest {len(big)} regions >= {a.min_mb} MiB:')
    for r in big:
        print(f'  {r["type"]:8} {r["size"] >> 20:7} MiB  in RAM {r["ws"] >> 20:7} MiB  @0x{r["base"]:x} {r.get("file", "")}{peek(k32, h, r) if a.peek else ""}')
    # Private memory by region size: driver heaps are many 16-255 MiB regions, tables are single big ones.
    classes = [(1, '< 1 MiB'), (16, '1-15 MiB'), (48, '16-47 MiB'), (256, '48-255 MiB'), (1 << 30, '>= 256 MiB')]
    rows = {name: [0, 0, 0] for _, name in classes}
    for r in regions:
        if r['type'] != 'Private':
            continue
        name = next(n for limit, n in classes if (r['size'] >> 20) < limit)
        rows[name][0] += r['size']
        rows[name][1] += r['ws']
        rows[name][2] += 1
    print('\nprivate regions by size:')
    for _, name in classes:
        c, w, n = rows[name]
        print(f'  {name:12} {c >> 20:7} MiB committed  {w >> 20:7} MiB in RAM  {n:6} regions')
    if a.csv:
        with open(a.csv, 'w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['type', 'base', 'size_mib', 'ws_mib', 'file'])
            for r in sorted(regions, key=lambda r: -r['size']):
                w.writerow([r['type'], hex(r['base']), r['size'] >> 20, r['ws'] >> 20, r.get('file', '')])
    return 0


if __name__ == '__main__':
    sys.exit(main())
