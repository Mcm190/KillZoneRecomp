#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A folder given to the program: the game and its update are found; the first start's settings (Linux)."""
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
tmp = tempfile.TemporaryDirectory()
os.environ['KZSF_USER_DIR'] = str(Path(tmp.name) / 'user')
sys.path[:0] = [str(ROOT / 'launcher'), str(ROOT / 'scripts')]
import kzsf_launcher as k  # noqa: E402

RX9070 = ('AMD Radeon RX 9070 XT (RADV GFX1201)', 16304)


def sfo(values):
    keys = data = b''
    index = b''
    for name, value in sorted(values.items()):
        raw = value.encode() + b'\0'
        index += struct.pack('<HHIII', len(keys), 0x0204, len(raw), len(raw), len(data))
        keys += name.encode() + b'\0'
        data += raw
    start = 20 + len(index)
    return struct.pack('<4sIIII', b'\0PSF', 0x101, start, start + len(keys), len(values)) + index + keys + data


def folder(path, version, whole, title='CUSA00002'):
    (path / 'sce_sys').mkdir(parents=True)
    (path / 'eboot.bin').write_bytes(b'x')
    (path / 'sce_sys/param.sfo').write_bytes(sfo({'TITLE_ID': title, 'APP_VER': version}))
    if whole:
        (path / 'localcachepink/lumps').mkdir(parents=True)
        (path / 'localcachepink/lumps/assets_description.system.core').write_bytes(b'x')


class FindDump(unittest.TestCase):
    def setUp(self):
        self.top = Path(tempfile.mkdtemp(dir=tmp.name))

    def test_any_of_the_folders(self):
        game, patch = self.top / 'dump/a game', self.top / 'dump/a patch'
        folder(game, '01.00', True)
        folder(patch, '01.81', False)
        for chosen in (self.top, self.top / 'dump', game, patch):
            self.assertEqual(k.find_dump(chosen), (str(game), str(patch)))

    def test_update_of_another_release_is_left(self):
        folder(self.top / 'game', '01.00', True)
        folder(self.top / 'patch', '01.81', False, 'CUSA00190')
        self.assertEqual(k.find_dump(self.top), (str(self.top / 'game'), ''))

    def test_updated_game_needs_no_update(self):
        folder(self.top / 'game', '01.81', True)
        self.assertEqual(k.find_dump(self.top), (str(self.top / 'game'), ''))

    def test_nothing_there(self):
        self.assertEqual(k.find_dump(self.top), (str(self.top), ''))


@unittest.skipUnless(sys.platform == 'linux', 'Linux')
class FirstStart(unittest.TestCase):
    def start(self, screen, card=RX9070):
        k.SETTINGS_FILE.unlink(missing_ok=True)
        settings = {}
        with mock.patch.object(k, 'on_steam_deck', return_value=False):
            k.first_start(settings, screen, card)
        return settings, k.load_graphics()

    def test_4k(self):
        settings, graphics = self.start((3840, 2160))
        self.assertEqual((settings['res_method'], settings['upscale_quality']), ('fsr4', 'quality'))
        self.assertEqual((graphics['render_resolution'], graphics['display_mode']), ('4K', 'borderless'))

    def test_1080p(self):
        settings, graphics = self.start((1920, 1080))
        self.assertEqual((settings['upscale_quality'], graphics['render_resolution']), ('native', 'native'))

    def test_rdna2_has_no_upscaler(self):
        settings, graphics = self.start((3840, 2160), ('AMD Radeon RX 6800 XT', 16368))
        self.assertEqual((settings['upscale_quality'], graphics['render_resolution']), ('native', 'native'))

    def test_saved_settings_are_kept(self):
        k.SETTINGS_FILE.parent.mkdir(parents=True, exist_ok=True)
        k.SETTINGS_FILE.write_text('display_mode=windowed\n')
        settings = {}
        k.first_start(settings, (3840, 2160), RX9070)
        self.assertEqual((settings, k.load_graphics()['display_mode']), ({}, 'windowed'))

    def test_ultrawide_screens(self):
        for screen, size in (((3440, 1440), '3440x1440'), ((2560, 1080), '2560x1080'), ((3840, 1600), '3840x1600'),
                             ((5120, 2160), '3840x1600'), ((5120, 1440), '5120x1440'), ((3840, 2160), 'off'),
                             ((1920, 1200), 'off'), (None, 'off')):
            self.assertEqual(k.ultrawide_for(screen), size, screen)
        settings, graphics = self.start((3440, 1440))
        self.assertEqual((settings['ultrawide'], settings['res_method'], settings['upscale_quality']),
                         ('3440x1440', 'fsr4', 'full'))
        settings, _ = self.start((2560, 1080))
        self.assertEqual((settings['ultrawide'], settings['upscale_quality']), ('2560x1080', 'full'))

    def test_recomplauncher_settings_before_the_first_start_stay(self):
        k.LAUNCHER_FILE.unlink(missing_ok=True)
        k.SETTINGS_FILE.parent.mkdir(parents=True, exist_ok=True)
        k.SETTINGS_FILE.write_text('res_method=upscale\nfps_limit=120\n')
        with mock.patch.object(k, 'RECOMPLAUNCHER', True), mock.patch.object(k, 'on_steam_deck', return_value=False):
            settings = k.load_launcher()
            k.first_start(settings, (3840, 2160), RX9070)
            graphics = k.load_graphics()
            self.assertEqual((settings['res_method'], settings['upscale_quality']), ('upscale', 'quality'))
            self.assertEqual((graphics['fps_limit'], graphics['render_resolution'], graphics['display_mode']),
                             ('120', '4K', 'borderless'))
            k.save_launcher(settings)  # the first start is over: later ones change nothing
            k.save_graphics({'render_resolution': '1440p'})
            k.first_start(k.load_launcher(), (3840, 2160), RX9070)
            self.assertEqual(k.load_graphics()['render_resolution'], '1440p')
        k.LAUNCHER_FILE.unlink()

    def test_screen(self):
        top = Path(tempfile.mkdtemp(dir=tmp.name))
        for name, status, modes in (('card1-DP-1', 'connected', '1920x1080\n'), ('card1-DP-2', 'disconnected', ''),
                                    ('card1-HDMI-A-1', 'connected', '3840x2160\n1920x1080\n')):
            (top / name).mkdir()
            (top / name / 'status').write_text(status + '\n')
            (top / name / 'modes').write_text(modes)
        self.assertEqual(k.linux_screen(top), (3840, 2160))


if __name__ == '__main__':
    unittest.main()
