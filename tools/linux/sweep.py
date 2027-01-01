#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Starts campaign chapters through "Select chapter", looks around, fights a little and keeps pictures,
frame rates and errors of each (needs cheat_chapters=1, cheat_god=1, show_fps=1; the driver sets them).

  sweep.py --game <dump> [--update <patch>] --saves <clean savedata copy> --out <folder> [2:0 3:1 ...]

Without a list: every section of chapters 1 to 10; a chapter ends when a section repeats the one before.
"""
import argparse
import json
from pathlib import Path
import re
import shutil
import sys
import time

sys.path.insert(0, str(Path(__file__).parent))
from drive import Game, ROOT

FIGHT = [('r2', 1.2), ('l2 r2', 1.2), ('rx=40 r2', .7), ('rx=215 r2', .7), ('ly=0', 2.0), ('lx=0', .6), ('lx=255', .6),
         ('r1', .12), ('', 1.5), ('triangle', .12), ('', .7), ('r2', .9), ('ry=90', .5), ('ry=170', .5), ('square', .12),
         ('', 1.5), ('l1', .12), ('', .8), ('r3', .12), ('', .5), ('cross', .12), ('', .4), ('ly=0', 2.5), ('rx=230', .8)]


def fight(game, seconds):
    end = time.monotonic() + seconds
    while time.monotonic() < end and game.game_pid():
        for tokens, hold in FIGHT:
            game.pad.write_text(tokens)
            time.sleep(hold)
            if time.monotonic() > end:
                break
    game.pad.write_text('')


def run(game, args, chapter, section):
    out = Path(args.out)
    tag = f'ch{chapter:02d}-s{section}'
    saves = game.user / 'ps4/savedata'
    game.stop()
    shutil.rmtree(saves, ignore_errors=True)
    shutil.copytree(args.saves, saves)
    launcher = {'game_language': args.language, **json.loads(args.set)}
    # settings.ini holds the shared ones too, and wins over launcher.json.
    shared = {k: v for k, v in launcher.items() if k in ('game_language', 'res_method', 'frame_gen', 'upscale_quality',
                                                    'ultrawide', 'render_resolution')}
    game.start(args.game, args.update, launcher, {'show_fps': 1, 'cheat_chapters': 1, 'cheat_god': 1, **shared,
                                                  **dict(x.split('=', 1) for x in args.ini)},
               dict(x.split('=', 1) for x in args.env), args.size, appimage=args.appimage,
               refresh=args.refresh)
    result = {'tag': tag, 'level': '', 'alive': False}
    if not game.wait(r'FPS log: (?:5[5-9]|60)', 420):
        result['problem'] = 'never reached the menu'
        return result
    time.sleep(25)
    game.tap('sdown', 'cross', after=1)
    time.sleep(4)
    game.tap(*['sdown'] * (chapter - 1), after=1)
    game.tap(*['sright'] * section, after=1)
    game.shot(str(out / f'{tag}-0menu.png'))
    mark = len(game.log())
    game.tap('cross')
    time.sleep(1.5)
    game.tap('cross')
    start = time.monotonic()
    while time.monotonic() - start < 180 and game.pids():
        text = game.log()[mark:]
        draws = re.findall(r'(\d+) draws/frame', text)
        if 'levels.single_player.' in text and draws and int(draws[-1]) >= 150 and time.monotonic() - start > 15:
            break
        time.sleep(2)
    else:
        # A quiet cutscene draws little too: the pictures tell.
        result['problem'] = 'no full scene in 3 minutes'
    result['load_s'] = round(time.monotonic() - start)
    for i in range(1, args.looks + 1):
        time.sleep(args.look_seconds)
        game.shot(str(out / f'{tag}-{i}look.png'))
    for i in range(1, args.fights + 1):
        fight(game, args.fight_seconds)
        game.shot(str(out / f'{tag}-{args.looks + i}play.png'))
    text = game.log()
    run_dir = game.rundir()
    level = text[mark:]
    result['level'] = ','.join(dict.fromkeys(re.findall(r'levels\.single_player\.([a-z0-9_]+)\.', level)))
    result['section'] = ','.join(dict.fromkeys(re.findall(r'levels\.single_player\.[a-z0-9_]+\.(section_(?!shared)[a-z0-9_]+?)\.', level)))
    fps = [float(x) for x in re.findall(r'FPS log: ([\d.]+) FPS', level)]
    low = [float(x) for x in re.findall(r'FPS log: .*?([\d.]+) ms 99th', level)]
    busy = [float(x) for x in re.findall(r'GPU busy: ([\d.]+) ms per frame', level)]
    presents = re.findall(r'Pacing: .*?presents \d+: mean ([\d.]+) ms, stdev ([\d.]+), p99 ([\d.]+)', level)
    result['present_ms'] = presents[-3:]
    result.update(alive=bool(game.game_pid()), fps_min=min(fps[2:] or [0]), fps_mean=round(sum(fps[2:]) / max(1, len(fps[2:])), 1),
                  p99_worst=max(low[2:] or [0]), gpu_ms=max(busy or [0]))
    if waits := re.findall(r'^Shaders: .*waits for a compile.*$', text, re.M):
        result['shaders'] = waits[-1][:200]
    if run_dir:
        for name in ('game.log', 'errors.log'):
            if (run_dir / name).is_file():
                shutil.copy(run_dir / name, out / f'{tag}.{name}')
    game.stop()
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--user', default=str(ROOT / 'local/test'))
    parser.add_argument('--game', required=True)
    parser.add_argument('--update', default='')
    parser.add_argument('--saves', required=True)
    parser.add_argument('--out', required=True)
    parser.add_argument('--language', default='auto')
    parser.add_argument('--set', default='{}', help='launcher.json values (JSON)')
    parser.add_argument('--ini', action='append', default=[])
    parser.add_argument('--env', action='append', default=[])
    parser.add_argument('--size', default='1920x1080')
    parser.add_argument('--refresh', type=int, default=60, help="the headless screen's Hz")
    parser.add_argument('--appimage', default='', help='run this AppImage, with --game as its folder')
    parser.add_argument('--looks', type=int, default=3)
    parser.add_argument('--look-seconds', type=float, default=12)
    parser.add_argument('--fights', type=int, default=2)
    parser.add_argument('--fight-seconds', type=float, default=15)
    parser.add_argument('runs', nargs='*')
    args = parser.parse_args()
    Path(args.out).mkdir(parents=True, exist_ok=True)
    game = Game(args.user)
    wanted = [tuple(map(int, r.split(':'))) for r in args.runs]

    def once(chapter, section):
        result = run(game, args, chapter, section)
        with open(Path(args.out) / 'results.jsonl', 'a') as f:
            f.write(json.dumps(result) + '\n')
        print(json.dumps(result), flush=True)
        return result
    if wanted:
        for chapter, section in wanted:
            once(chapter, section)
        return
    for chapter in range(1, 11):
        before = None
        for section in range(9):
            result = once(chapter, section)
            if section and result.get('section') and result['section'] == before:
                break
            before = result.get('section')


if __name__ == '__main__':
    main()
