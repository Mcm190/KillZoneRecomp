# SPDX-License-Identifier: GPL-2.0-or-later
"""scripts/language_files.py on a made-up game folder: damaged files are found, an intact language stands in."""
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'scripts'))
import language_files as lf

SPEECH = 'assets_description.defaultsp_defaultsp_speech.core'
LEVEL = 'localized.lumps.escape_escape.core'
MENU = 'assets_description.menu.mainmenu_menu_mainmenu.core'


def core(text):
    data = text.encode()
    data += b' ' * (1200 - len(data))
    n = len(data) - 15
    packed = bytes([0xf0]) + b'\xff' * (n // 255) + bytes([n % 255]) + data
    return struct.pack('<IIQ16sI', 0xcb10c183, 1 << 20, len(data), b'', len(packed)) + packed


class Languages(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.game = Path(self.tmp.name) / 'game'
        self.out = Path(self.tmp.name) / 'out'
        self.out.mkdir()
        (self.game / 'localcachepink/streams').mkdir(parents=True)
        for language in ('english', 'german', 'russian'):
            folder = self.game / 'localcachepink/lumps' / language
            folder.mkdir(parents=True)
            for name in (SPEECH, LEVEL, MENU):
                (folder / name).write_bytes(core(f'{language} {name}'))
                (folder / (name + '.patch')).write_bytes(f'{language} patch'.encode())
        self.root = self.game / 'localcachepink'

    def tearDown(self):
        self.tmp.cleanup()

    def test_whole(self):
        self.assertEqual(lf.damaged(self.root, 'english'), set())
        self.assertEqual(lf.stand_in(self.game, 'english'), ('', []))

    def test_stand_in_leaves_the_dump_alone(self):
        path = self.root / 'lumps/english' / LEVEL
        path.write_bytes(b'\0' * path.stat().st_size)
        (self.root / 'lumps/german' / SPEECH).write_bytes(b'\0' * 99)
        before = path.read_bytes()
        view = lf.linked_view(self.game, self.out)
        self.assertEqual(lf.stand_in(view, 'english'), ('russian', [LEVEL]))
        new = view / 'localcachepink/lumps/english'
        self.assertIn(b'russian', (new / LEVEL).read_bytes())
        self.assertEqual((new / (LEVEL + '.patch')).read_bytes(), b'russian patch')
        self.assertIn(b'english', (new / MENU).read_bytes())
        self.assertEqual((new / (MENU + '.patch')).read_bytes(), b'english patch')
        self.assertEqual(path.read_bytes(), before)
        self.assertFalse(os.path.islink(self.root / 'lumps'))

    def test_no_whole_language(self):
        for language in ('english', 'german', 'russian'):
            (self.root / 'lumps' / language / SPEECH).write_bytes(b'\0' * 50)
        view = lf.linked_view(self.game, self.out)
        self.assertEqual(lf.stand_in(view, 'english'), ('', [SPEECH]))

    def test_speech_of_another_file(self):
        name = MENU
        (self.root / 'lumps/english' / LEVEL).write_bytes(b'\0' * 60)
        (self.root / 'lumps/english' / name).write_bytes(core('cache:streams/localized.english.a.waves.corestream'))
        for stream in 'abc':
            (self.root / f'streams/localized.english.{stream}.waves.corestream').write_bytes(b'same' * 2000)
        self.assertEqual(lf.damaged(self.root, 'english'), {LEVEL, name})


if __name__ == '__main__':
    unittest.main()
