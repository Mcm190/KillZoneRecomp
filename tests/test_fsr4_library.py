# SPDX-License-Identifier: GPL-2.0-or-later
"""The player's own FSR 4.1 library on Linux (launcher/kzsf_fsr4lib.py): a file or the folder it is in, checked
without running it, used by the game only when it is usable, chosen on the page or with --fsr4=, removed again."""
from paths import ROOT
import json
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_fsr4lib as lib  # noqa: E402
import kzsf_launcher as core  # noqa: E402


def shared_library(names, machine=62):
    """A minimal ELF shared library whose symbol table defines `names`."""
    strings, symbols = b'\0', b'\0' * 24
    for name in names:
        symbols += struct.pack('<IBBHQQ', len(strings), 0x12, 0, 1, 0x1000, 1)
        strings += name.encode() + b'\0'
    at = 64
    head = b'\x7fELF\x02\x01\x01' + b'\0' * 9 + struct.pack('<HHIQQQIHHHHHH', 3, machine, 1, 0, 0, at + len(strings)
                                                            + len(symbols), 0, 64, 0, 0, 64, 3, 0)

    def section(kind, offset, size, link=0):
        return struct.pack('<IIQQQQIIQQ', 0, kind, 0, 0, offset, size, link, 0, 1, 24)
    return (head + strings + symbols + section(0, 0, 0) + section(3, at, len(strings))
            + section(11, at + len(strings), len(symbols), 1))


GOOD = shared_library(lib.REQUIRED)


class Base(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.file = self.root / lib.NAME
        self.file.write_bytes(GOOD)
        lib._checked.clear()


class Check(Base):
    def test_the_file_and_its_folder(self):
        for given in (self.file, self.root):
            self.assertEqual(lib.status(given), {'ok': True, 'reason': 'ready', 'path': str(self.file)})

    def test_any_file_name_when_the_file_itself_is_given(self):
        other = self.file.rename(self.root / 'my-fsr4.so')
        self.assertTrue(lib.status(other)['ok'])
        self.assertEqual(lib.status(self.root)['reason'], 'no_file')

    def test_reasons(self):
        cases = {'text': (b'hello' * 100, 'not_library'), 'dll': (b'MZ' + b'\0' * 200, 'windows'),
                 'arm': (shared_library(lib.REQUIRED, 183), 'not_library'),
                 'other': (shared_library(['malloc']), 'no_api'), 'four': (shared_library(lib.REQUIRED[:4]), 'no_api'),
                 'cut': (GOOD[:-100], 'damaged'), 'empty': (b'', 'not_library')}
        for name, (data, reason) in cases.items():
            path = self.root / name
            path.write_bytes(data)
            state = lib.status(path)
            self.assertEqual((state['ok'], state['reason']), (False, reason), name)
            for lang in ('en', 'es'):
                self.assertTrue(lib.message(state, lang))
        self.assertEqual(lib.status('')['reason'], 'none')
        self.assertEqual(lib.status(self.root / 'nope')['reason'], 'not_found')

    def test_a_replaced_file_is_checked_again(self):
        self.assertTrue(lib.status(self.file)['ok'])
        self.file.write_bytes(b'broken now')
        self.assertFalse(lib.status(self.file)['ok'])

    def test_texts_in_both_languages(self):
        self.assertEqual(set(lib.TEXTS['en']), set(lib.TEXTS['es']))


class Game(Base):
    def setUp(self):
        super().setUp()
        for patcher in (mock.patch.dict('os.environ', {}),
                        mock.patch.object(core.kzsf_platform, 'native_linux', return_value=True)):
            patcher.start()
            self.addCleanup(patcher.stop)
        os.environ.pop('GOW3_FFX_DIR', None)

    def env(self, **settings):
        return core.game_env({**core.LAUNCHER_DEFAULTS, 'game_dir': 'x', 'upscale_quality': 'quality', **settings},
                             {**core.GRAPHICS_DEFAULTS, 'render_resolution': '4K'}, False)

    def test_the_game_gets_it(self):
        env = self.env(res_method='fsr412', fsr4_lib=str(self.root))
        self.assertEqual((env['GOW3_UPSCALER'], env['GOW3_FFX_DIR']), ('fsr412', str(self.file)))

    def test_the_in_game_menu_can_switch_to_it(self):
        env = self.env(res_method='fsr4', fsr4_lib=str(self.file))
        self.assertEqual((env['GOW3_UPSCALER'], env['GOW3_FFX_DIR']), ('fsr4', str(self.file)))

    def test_without_it_or_with_a_wrong_one_the_built_in_fsr4(self):
        wrong = self.root / 'wrong.so'
        wrong.write_bytes(b'not a library')
        for given in ('', str(wrong), str(self.root / 'gone.so')):
            env = self.env(res_method='fsr412', fsr4_lib=given)
            self.assertEqual(env['GOW3_UPSCALER'], 'fsr4')
            self.assertNotIn('GOW3_FFX_DIR', env)

    def test_the_choice_is_greyed_until_there_is_one(self):
        options = [['fsr4', 'FSR 4'], ['fsr412', 'AMD FSR 4.1.2 ...']]
        self.assertTrue(lib.grey_options(options, {})[1][2]['off'])
        self.assertEqual(lib.grey_options(options, {'fsr4_lib': str(self.file)}),
                         [['fsr4', 'FSR 4'], ['fsr412', 'AMD FSR 4.1']])


class Included(Game):
    """A package that brings the library (fsr41/)."""

    def setUp(self):
        super().setUp()
        self.own = self.root / 'own'
        self.own.mkdir()
        (self.own / lib.NAME).write_bytes(self.file.read_bytes())
        patcher = mock.patch.object(lib, 'INCLUDED', self.root)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_without_it_or_with_a_wrong_one_the_built_in_fsr4(self):  # here: the included one
        for given in ('', str(self.root / 'gone.so')):
            env = self.env(res_method='fsr412', fsr4_lib=given)
            self.assertEqual((env['GOW3_UPSCALER'], env['GOW3_FFX_DIR']), ('fsr412', str(self.file)))

    def test_the_players_own_comes_first(self):
        env = self.env(res_method='fsr412', fsr4_lib=str(self.own))
        self.assertEqual(env['GOW3_FFX_DIR'], str(self.own / lib.NAME))

    def test_the_choice_is_greyed_until_there_is_one(self):
        self.assertEqual(lib.grey_options([['fsr412', 'x']], {}), [['fsr412', 'AMD FSR 4.1']])

    def test_removing_the_own_one_keeps_the_upscaler(self):
        settings = dict(core.LAUNCHER_DEFAULTS, res_method='fsr412', fsr4_lib=str(self.own))
        lib.forget(mock.Mock(LANG='en'), settings)
        self.assertEqual((settings['fsr4_lib'], settings['res_method']), ('', 'fsr412'))
        row = lib.view(mock.Mock(LANG='en'), settings)
        self.assertEqual((row['state'], row['text'], row['own']), ('ready', 'Included', False))

    def test_the_automatic_choice_by_card(self):
        for card, method in ((('AMD Radeon RX 9070 XT (RADV NAVI48)', 16304), 'fsr412'),
                             (('AMD Radeon RX 7800 XT (RADV NAVI32)', 16304), 'upscale'),
                             (('AMD Radeon RX 6600 (RADV NAVI23)', 8176), 'upscale'),
                             (('NVIDIA GeForce RTX 4070', 12282), 'upscale')):
            self.assertEqual(core.auto_preset(card)[1], method, card)
        with mock.patch.object(lib, 'INCLUDED', None):
            self.assertEqual(core.auto_preset(('AMD Radeon RX 9070 XT (RADV NAVI48)', 16304))[1], 'fsr4')


class Choose(Base):
    def setUp(self):
        super().setUp()
        self.core = mock.Mock(LANG='en')
        self.settings = dict(core.LAUNCHER_DEFAULTS, res_method='fsr4')

    def test_choosing_uses_it_and_removing_goes_back(self):
        self.assertTrue(lib.use(self.core, self.settings, self.root)['ok'])
        self.assertEqual((self.settings['fsr4_lib'], self.settings['res_method']), (str(self.file), 'fsr412'))
        lib.forget(self.core, self.settings)
        self.assertEqual((self.settings['fsr4_lib'], self.settings['res_method']), ('', 'fsr4'))

    def test_a_wrong_file_changes_nothing(self):
        before = dict(self.settings)
        self.file.write_bytes(b'no')
        self.assertFalse(lib.use(self.core, self.settings, self.file)['ok'])
        self.assertEqual(self.settings, before)
        self.core.save_launcher.assert_not_called()

    def test_given_with_an_argument_it_is_used_once(self):
        self.settings['fsr4_lib'] = str(self.file)
        lib.first_use(self.settings)
        self.assertEqual(self.settings['res_method'], 'fsr412')
        self.settings['res_method'] = 'fsr4'  # the player went back to the built-in one
        lib.first_use(self.settings)
        self.assertEqual(self.settings['res_method'], 'fsr4')

    def test_the_argument(self):
        with mock.patch.dict(core.passed_folders, clear=True):
            self.assertEqual(core.take_folder_args(['--play', f'--fsr4={self.file}']), ['--play'])
            self.assertEqual(core.passed_folders, {'fsr4_lib': str(self.file)})
            self.assertEqual(core.folder_args(), [f'--fsr4={self.file}'])
            self.assertEqual(core.take_folder_args(['--fsr4=']), [])  # RecompLauncher without a file chosen

    def test_recomplauncher_asks_for_it(self):
        manifest = json.loads((ROOT / 'packaging/linux/kzsf/recomplauncher.json').read_text(encoding='utf-8'))
        entry = next(i for i in manifest['inputs'] if i['id'] == 'fsr4')
        self.assertTrue(entry['optional'])
        self.assertIn('--fsr4={input:fsr4}', manifest['start']['args'])


if __name__ == '__main__':
    unittest.main()
