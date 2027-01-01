#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Add-ons that lie in the game folder itself are found without the "DLC folders" setting. Made-up files only."""
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'scripts'), str(ROOT / 'launcher')]
import dlc_scan  # noqa: E402
import kzsf_dlc  # noqa: E402


def write_sfo(folder, **values):
    keys = data = entries = b''
    for key, value in sorted(values.items()):
        raw = value.encode() + b'\0'
        entries += struct.pack('<HHIII', len(keys), 0x204, len(raw), len(raw), len(data))
        keys, data = keys + key.encode() + b'\0', data + raw
    start = 20 + len(entries)
    path = folder / 'sce_sys' / 'param.sfo'
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(struct.pack('<4sIIII', b'\0PSF', 0x101, start, start + len(keys), len(values)) + entries + keys + data)


class DlcInside(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.game = Path(tmp.name) / 'Game'
        write_sfo(self.game, CATEGORY='gp', TITLE_ID='CUSA00190', CONTENT_ID='UP9000-CUSA00190_00-KZ4RELEASE000041')
        (self.game / 'localcachepink/lumps').mkdir(parents=True)

    def addon(self, label, parent=None, release='UP9000-CUSA00190_00'):
        folder = (parent or self.game) / label
        write_sfo(folder, CATEGORY='ac', TITLE='KILLZONE SHADOW FALL: ' + label, TITLE_ID=release[7:16],
                  CONTENT_ID=f'{release}-{label}')
        return folder

    def test_found_without_a_setting(self):
        settings = {'game_dir': str(self.game), 'dlc_dirs': []}
        env = {}
        kzsf_dlc.environment(settings, env)
        self.assertEqual(env, {})  # a game folder without add-ons: nothing changes
        self.addon('MPEXPANSION00001')
        self.addon('SKINCOW00000B022')
        kzsf_dlc.environment(settings, env)
        self.assertEqual(env, {'KZSF_DLC_DIRS': str(self.game)})
        self.assertEqual(kzsf_dlc.folders(settings), [])  # the list the player edits stays theirs
        sfo = dlc_scan.read_sfo(self.game / 'sce_sys/param.sfo')
        found, problems = dlc_scan.scan([self.game], sfo)
        self.assertEqual([a.label for a in found], ['MPEXPANSION00001', 'SKINCOW00000B022'])
        self.assertEqual(problems, [])

    def test_the_chosen_folder_goes_first(self):
        self.addon('MPEXPANSION00001')
        own = self.game.parent / 'dlc'
        chosen = self.addon('MPEXPANSION00001', own)
        settings = {'game_dir': str(self.game), 'dlc_dirs': [str(own)]}
        self.assertEqual(kzsf_dlc.used(settings), [str(own), str(self.game)])
        found, problems = dlc_scan.scan(kzsf_dlc.used(settings))
        self.assertEqual([a.path for a in found], [chosen])
        self.assertEqual(len(problems), 1)  # said, not used twice

    def test_another_release_is_left_out(self):
        self.addon('MPEXPANSION00001', release='EP9000-CUSA00002_00')
        found, problems = dlc_scan.scan([self.game], dlc_scan.read_sfo(self.game / 'sce_sys/param.sfo'))
        self.assertEqual((found, len(problems)), ([], 1))

    def test_a_path_with_the_separator_is_not_passed(self):
        game = self.game.parent / f'a{os.pathsep}b' if os.pathsep == ':' else None
        if game is None:
            self.skipTest('":" cannot be in a Windows path')
        self.game.rename(game)
        self.addon('MPEXPANSION00001', game)
        self.assertEqual(kzsf_dlc.used({'game_dir': str(game)}), [])


if __name__ == '__main__':
    unittest.main()
