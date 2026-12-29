"""The Steam Deck's own 720p patch (claude/14-deck720, 2026-12-29).

At 720p the shipped "Resolution Patch - 720p" lays the game's UI out on a 1280x720 canvas: on the Deck's 1280x800
screen the menu footer and the loading tip sit high or are cut off. "Resolution Patch - 720p (Steam Deck)" is the
same patch without that site (UI and display buffer stay 1920x1080). On 16:9 screens nothing is cut off and the
variant costs GPU time, so only a Steam Deck gets it: these tests keep every other machine on the shipped patch.
"""
import hashlib
import os
import re
import sys
import unittest
from pathlib import Path
from unittest import mock

from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import graphics_options as g  # noqa: E402
import patches  # noqa: E402

sys.path.insert(0, str(ROOT / 'launcher'))
sys.path.insert(0, str(ROOT / 'tools'))
import kzsf_launcher as core  # noqa: E402
import make_kzsf_res_patches as gen  # noqa: E402

XML = ROOT / 'patches' / 'Killzone_Shadow_Fall.xml'
# sha256 of the shipped 720p block (LF line ends), as in owl-1.4 at 020a2f1: PCs must keep it byte for byte.
SHIPPED_720P_SHA256 = 'ba0bc8d07f7a855182015004935f07b56de5eda44240e55ed6e82dc2ec738d4f'
THIRD_SITE = ('0x00ce6259', '0x00ce6260')


def block(text, name):
    m = re.search(r'    <Metadata [^\n]*Name="' + re.escape(name) + r'".*?</Metadata>\n', text, re.S)
    return m.group(0) if m else None


class PatchChoice(unittest.TestCase):
    def test_pc_gets_the_shipped_patch(self):
        base = ['Skip Any Video With X Button']
        for deck in (False, None, 0, ''):
            self.assertEqual(g.patch_names(base, {'render_resolution': '720p'}, deck),
                             ['Skip Any Video With X Button', 'Resolution Patch - 720p'])
        self.assertEqual(g.patch_names(base, {'render_resolution': '720p'}),
                         ['Skip Any Video With X Button', 'Resolution Patch - 720p'])

    def test_deck_gets_its_own_patch(self):
        self.assertEqual(g.patch_names([], {'render_resolution': '720p'}, True), ['Resolution Patch - 720p (Steam Deck)'])

    def test_no_resolution_patch_off_720p_on_any_machine(self):
        for deck in (False, True):
            for size in ('native', '480p', '1440p', '1800p', '4K'):
                self.assertEqual(g.patch_names(['Resolution Patch - 720p (Steam Deck)'], {'render_resolution': size}, deck), [])

    def test_either_720p_patch_counts_as_the_games_720p(self):
        self.assertTrue(g.game_720p(['Resolution Patch - 720p']))
        self.assertTrue(g.game_720p(['x', 'Resolution Patch - 720p (Steam Deck)']))
        self.assertFalse(g.game_720p(['Scene memory - 256 MB']))

    def test_run_py_passes_the_deck_flag(self):
        source = (ROOT / 'run.py').read_text(encoding='utf-8')
        self.assertIn("graphics_options.patch_names(names, graphics, env.get('GOW3_STEAM_DECK') == '1')", source)
        self.assertIn("env['GOW3_GAME_720P'] = '1' if graphics_options.game_720p(names) else '0'", source)


class PatchFile(unittest.TestCase):
    def setUp(self):
        self.text = XML.read_text(encoding='utf-8').replace('\r\n', '\n')

    def test_shipped_720p_block_is_unchanged(self):
        shipped = block(self.text, 'Resolution Patch - 720p')
        self.assertEqual(hashlib.sha256(shipped.encode()).hexdigest(), SHIPPED_720P_SHA256)
        self.assertEqual(shipped.count('<Line '), 10)

    def test_deck_block_is_the_shipped_one_without_the_ui_site(self):
        shipped, deck = block(self.text, 'Resolution Patch - 720p'), block(self.text, 'Resolution Patch - 720p (Steam Deck)')
        self.assertEqual(deck.count('<Line '), 8)
        lines = [l for l in shipped.split('\n') if '<Line ' in l]
        self.assertEqual([l for l in deck.split('\n') if '<Line ' in l], [l for l in lines if not any(s in l for s in THIRD_SITE)])
        self.assertNotIn('0x00ce62', deck)

    def test_generator_writes_both_blocks(self):
        self.assertIn('\n'.join(gen.RES_720P) + '\n' + '\n'.join(gen.RES_720P_DECK) + '\n', self.text)

    def test_both_compile_at_the_reference_addresses(self):
        segments = [(0, 1 << 32)]
        shipped = patches.compile_patches(XML, ['Resolution Patch - 720p'], '01.81', segments)
        deck = patches.compile_patches(XML, ['Resolution Patch - 720p (Steam Deck)'], '01.81', segments)
        self.assertEqual(len(shipped), 10)
        self.assertEqual(deck, [w for w in shipped if w[0] + patches.EBOOT_BASE not in (0xce6259, 0xce6260)])

    def test_listed_as_available(self):
        available = patches.available_patches(XML, '01.81')
        self.assertIn('Resolution Patch - 720p', available)
        self.assertIn('Resolution Patch - 720p (Steam Deck)', available)


class LauncherFlag(unittest.TestCase):
    def env(self):
        graphics = {**core.GRAPHICS_DEFAULTS, 'render_resolution': '720p'}
        return core.game_env(dict(core.LAUNCHER_DEFAULTS), graphics, False)

    def test_pc_says_no_deck(self):
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop('GOW3_STEAM_DECK', None)
            with mock.patch.object(core, 'on_steam_deck', return_value=False):
                self.assertEqual(self.env()['GOW3_STEAM_DECK'], '0')

    def test_deck_says_deck(self):
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop('GOW3_STEAM_DECK', None)
            with mock.patch.object(core, 'on_steam_deck', return_value=True):
                self.assertEqual(self.env()['GOW3_STEAM_DECK'], '1')

    def test_windows_is_never_a_deck(self):
        # The Windows build (also under Proton on a Deck) keeps the shipped patch: steam_deck() is the native build's.
        with mock.patch.object(core.kzsf_platform, 'native_linux', return_value=False):
            self.assertFalse(core.on_steam_deck())

    def test_environment_override_is_kept(self):
        with mock.patch.dict(os.environ, {'GOW3_STEAM_DECK': '0'}):
            with mock.patch.object(core, 'on_steam_deck', return_value=True):
                self.assertEqual(self.env()['GOW3_STEAM_DECK'], '0')


if __name__ == '__main__':
    unittest.main()
