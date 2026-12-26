#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 OWL fork
# SPDX-License-Identifier: GPL-2.0-or-later
"""Shader coverage gate: one table of what a player with an empty cache still compiles while playing.

  coverage_gate.py <run folder> [<run folder> ...] [--tsv gate.tsv] [--json]

A run folder is the -Out of tools\\shader_coverage.ps1 (runs.tsv, ch<C>-<S>.game.log) or of
tools\\botzone_sweep.ps1 (tiles.tsv, tile<N>.game.log), started on an EMPTY cache with the shipped list
(tools\\coverage_gate.ps1 does that for each chapter and map). Per run:

  play_min         minutes of play: the frames of the FPS lines (frames x average frame time) from the first
                   level frame (150+ draws) on; Botzone: the sweep's own play_s from the spawn page when it has one
  compiles         pipelines compiled while playing: cache keys gained from the level (chapter: the level
                   detected; Botzone: the spawn page) to the end. With an empty cache every listed pipeline
                   was written by the start-up seed, so each new key is one the list did not have.
  per_min          compiles / play_min
  before_play      keys gained after the seed and before play (menus, loading screens)
  waits, waited_s  draws that waited for a compile and the seconds they waited ("Shaders:" lines in play)
  worst_ms         the longest single wait
  skipped          draws skipped while compiling (async path: a missing object for a frame or a few)

The last line sums every run. Nothing here changes a file but --tsv.
"""
import argparse
import csv
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from shader_metric import DRAWS, FPS, SHADERS  # noqa: E402

SEED = re.compile(r'Shader warm-up seed: wrote .* and (\d+) of \d+ pipelines')
LEVEL = 'levels.single_player.'


def play_window(lines):
    """Counts in the play window of one game.log: from the first frame with 150+ draws to the end.

    A campaign log starts the search at its first level file: the campaign menu draws 150+ too."""
    start = None
    first = next((i for i, line in enumerate(lines) if LEVEL in line), 0)
    for i, line in enumerate(lines[first:], first):
        m = DRAWS.search(line)
        if m and int(m.group(1)) >= 150:
            start = i
            break
    out = dict(play_s=0, waits=0, wait_ms=0, worst_ms=0, skipped=0, seeded=0)
    ms = 0.0
    for line in lines:
        m = SEED.search(line)
        if m:
            out['seeded'] = int(m.group(1))
    if start is None:
        return out
    for line in lines[start:]:
        m = SHADERS.search(line)
        if m:
            out['skipped'] += int(m.group(1))
            out['waits'] += int(m.group(2))
            out['wait_ms'] += int(m.group(3))
            out['worst_ms'] = max(out['worst_ms'], int(m.group(4)))
        else:
            f = FPS.search(line)
            if f:  # one line per few seconds: its frames x its average frame time
                ms += int(f.group(4)) * float(f.group(2))
    out['play_s'] = int(round(ms / 1000.0))
    return out


def read_tsv(path):
    with open(path, encoding='utf-8', errors='replace', newline='') as f:
        return list(csv.DictReader(f, delimiter='\t'))


def to_int(value, default=0):
    try:
        return int(value)
    except (TypeError, ValueError):
        return default


def log_lines(folder, tag):
    path = os.path.join(folder, tag + '.game.log')
    if not os.path.exists(path):
        return None
    with open(path, encoding='utf-8', errors='replace') as f:
        return f.read().splitlines()


def row(source, place, window, compiles, before):
    minutes = window['play_s'] / 60.0
    return dict(source=source, place=place, play_s=window['play_s'], play_min=round(minutes, 1), compiles=compiles,
                per_min=round(compiles / minutes, 1) if minutes > 0 else None, before_play=before,
                waits=window['waits'], waited_s=round(window['wait_ms'] / 1000.0, 2),
                worst_ms=window['worst_ms'], skipped=window['skipped'])


def collect(folder):
    rows = []
    runs = os.path.join(folder, 'runs.tsv')
    if os.path.exists(runs):
        for r in read_tsv(runs):
            if r.get('alive') != 'True':
                continue
            lines = log_lines(folder, r['tag'])
            if lines is None:
                continue
            w = play_window(lines)
            start, level = to_int(r.get('keys_start')), to_int(r.get('keys_level'))
            end = to_int(r.get('keys_after_combat'), to_int(r.get('keys_after_stay')))
            seeded = w['seeded'] or to_int(r.get('seeded'))
            rows.append(row(r['tag'], r.get('level', '?'), w, end - level, max(0, level - start - seeded)))
    tiles = os.path.join(folder, 'tiles.tsv')
    if os.path.exists(tiles):
        for r in read_tsv(tiles):
            if r.get('result') != 'ok':
                continue
            tag = 'tile' + r['tile']
            lines = log_lines(folder, tag)
            if lines is None:
                continue
            w = play_window(lines)
            if to_int(r.get('play_s')) > 0:  # the sweep counts keys from the spawn page: same window
                w['play_s'] = to_int(r.get('play_s'))
            before = to_int(r.get('keys_before_spawn')) - w['seeded']
            rows.append(row(tag, r.get('map', '?'), w, to_int(r.get('new_keys_in_play')), max(0, before)))
    return rows


def total(rows):
    seconds = sum(r['play_s'] for r in rows)
    minutes = seconds / 60.0
    compiles = sum(r['compiles'] for r in rows)
    return dict(source='all', place=f'{len(rows)} runs', play_s=seconds, play_min=round(minutes, 1), compiles=compiles,
                per_min=round(compiles / minutes, 1) if minutes > 0 else None,
                before_play=sum(r['before_play'] for r in rows), waits=sum(r['waits'] for r in rows),
                waited_s=round(sum(r['waited_s'] for r in rows), 2),
                worst_ms=max((r['worst_ms'] for r in rows), default=0), skipped=sum(r['skipped'] for r in rows))


COLUMNS = ['source', 'place', 'play_min', 'compiles', 'per_min', 'before_play', 'waits', 'waited_s', 'worst_ms',
           'skipped']


def table(rows):
    cells = [COLUMNS] + [['-' if r[c] is None else str(r[c]) for c in COLUMNS] for r in rows]
    widths = [max(len(line[i]) for line in cells) for i in range(len(COLUMNS))]
    return '\n'.join('  '.join(v.ljust(widths[i]) if i < 2 else v.rjust(widths[i]) for i, v in enumerate(line))
                     for line in cells)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('folders', nargs='+')
    ap.add_argument('--tsv')
    ap.add_argument('--json', action='store_true')
    a = ap.parse_args(argv)
    rows = []
    for folder in a.folders:
        rows += collect(folder)
    if not rows:
        print('no finished run with a game.log in ' + ', '.join(a.folders), file=sys.stderr)
        return 1
    rows.append(total(rows))
    if a.tsv:
        with open(a.tsv, 'w', encoding='utf-8', newline='') as f:
            w = csv.DictWriter(f, COLUMNS, delimiter='\t', lineterminator='\n', extrasaction='ignore')
            w.writeheader()
            w.writerows(rows)
    print(json.dumps(rows) if a.json else table(rows))
    return 0


if __name__ == '__main__':
    sys.exit(main())
