#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Merges the Steam Deck profile into a user folder: deck-profile.ini into settings.ini and
deck-launcher.json into launcher.json. Only the profile's keys change; every other key and comment is
kept, and each file is backed up once as <name>.before-deck. Run by kzsf.sh on a Deck's first start and by
deploy-to-deck.sh; by hand: python3 apply-profile.py <user folder> [--force]

--force applies the profile again over the player's own changes (otherwise a folder that already has the
profile marker, user/deck-profile.applied, is left alone)."""
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def ini_pairs(path):
    pairs = {}
    for line in path.read_text(encoding='utf-8').splitlines():
        line = line.strip()
        if line and not line.startswith(('#', ';')) and '=' in line:
            key, value = line.split('=', 1)
            pairs[key.strip()] = value.strip()
    return pairs


def merge_ini(target, pairs):
    lines = target.read_text(encoding='utf-8').splitlines() if target.is_file() else []
    done = set()
    for i, line in enumerate(lines):
        key = line.split('=', 1)[0].strip() if '=' in line and not line.lstrip().startswith(('#', ';')) else None
        if key in pairs and key not in done:
            lines[i] = f'{key}={pairs[key]}'
            done.add(key)
    lines += [f'{key}={value}' for key, value in pairs.items() if key not in done]
    target.write_text('\n'.join(lines) + '\n', encoding='utf-8')


def merge_json(target, values):
    data = json.loads(target.read_text(encoding='utf-8')) if target.is_file() else {}
    data.update(values)
    target.write_text(json.dumps(data, indent=2) + '\n', encoding='utf-8')


def backup(path):
    copy = path.with_name(path.name + '.before-deck')
    if path.is_file() and not copy.exists():
        copy.write_bytes(path.read_bytes())


def main(argv):
    args = [a for a in argv if a != '--force']
    if len(args) != 1:
        print(__doc__)
        return 2
    user = Path(args[0])
    marker = user / 'deck-profile.applied'
    if marker.exists() and '--force' not in argv:
        print(f'Deck profile already applied to {user} (--force applies it again)')
        return 0
    user.mkdir(parents=True, exist_ok=True)
    ini, launcher = user / 'settings.ini', user / 'launcher.json'
    for path in (ini, launcher):
        backup(path)
    merge_ini(ini, ini_pairs(HERE / 'deck-profile.ini'))
    merge_json(launcher, json.loads((HERE / 'deck-launcher.json').read_text(encoding='utf-8')))
    marker.write_text('deck-profile.ini and deck-launcher.json merged\n', encoding='utf-8')
    print(f'Deck profile applied to {user}: 720p + FSR 1, 30 FPS, no FSR 3.1 or frame generation, 4 GB GPU budget')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
