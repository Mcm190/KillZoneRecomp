"""On a Steam Deck the Auto graphics preset, "Use the automatic preset" in Check my setup and Tune my PC (the
60-second test) all give the Deck profile's picture: 720p with FSR 1, a 30 FPS limit, no FSR 3.1, frame generation
off. Before, they gave the game's own 1080p at a 60 limit, which ran 22 FPS in the heaviest view on a Deck LCD
(2026-12-27, owl-tools/linux/DECK-SETTINGS-LADDER-1227.md). Every other PC keeps what it had.

The Deck is faked: kzsf_platform.steam_deck (a Valve board) and the card's Vulkan name (RADV VANGOGH)."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import sys
import unittest
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_bench as kb  # noqa: E402
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_tune as kt  # noqa: E402
import kzsf_web  # noqa: E402
from graphics_options import read_ini  # noqa: E402
from test_bench import Base  # noqa: E402

DECK_LCD = ('AMD Custom GPU 0405 (RADV VANGOGH)', 1024)
DECK_OLED = ('AMD Custom GPU 0932 (RADV VANGOGH)', 1024)
RX6600 = ('AMD Radeon RX 6600', 8176)                    # the same chip family in a Windows PC
RX6600_MESA = ('AMD Radeon RX 6600 (RADV NAVI23)', 8176)  # and in a Linux PC
OTHER_VALVE = ('AMD Radeon RX 7600 (RADV NAVI33)', 8176)  # a Valve board that is not a Deck
PICTURE = {'render_resolution': '720p', 'fsr1': '1', 'fps_limit': '30'}
DECK_LABEL = "the Deck profile's picture (720p with FSR 1, 30 FPS)"


def valve_board(on=True):
    return mock.patch('kzsf_platform.steam_deck', return_value=on)


def measured(fps, low, busy):
    return {'fps': fps, 'low1': low, 'gpu_busy': busy, 'vram': 0, 'waits': 0, 'lost': False, 'windows': 12}


def shipped_profile():
    out = {}
    for line in (ROOT / 'packaging' / 'deck' / 'deck-profile.ini').read_text(encoding='utf-8').splitlines():
        line = line.strip()
        if line and not line.startswith(('#', ';')) and '=' in line:
            key, value = line.split('=', 1)
            out[key.strip()] = value.strip()
    return out, json.loads((ROOT / 'packaging' / 'deck' / 'deck-launcher.json').read_text(encoding='utf-8'))


class ProfileTests(unittest.TestCase):
    def test_the_picture_is_the_shipped_profile_s(self):
        ini, launcher = shipped_profile()
        for key, value in core.DECK_GRAPHICS.items():
            self.assertEqual(ini[key], value, key)
            self.assertIn(key, core.GRAPHICS_DEFAULTS, key)  # what "Use these settings" may write
        for key, value in core.DECK_SETTINGS.items():
            self.assertEqual(launcher[key], value, key)
            self.assertIn(key, set(core.LAUNCHER_DEFAULTS) | {'frame_gen'}, key)
        for key, value in PICTURE.items():
            self.assertEqual(core.DECK_GRAPHICS[key], value, key)
        self.assertEqual(core.DECK_SETTINGS['frame_gen'], 'off')
        # Its detail values are the Low preset's, which is why Auto names "Low" on a Deck.
        low = {k: v for k, v in core.PRESET_VALUES['low'].items() if k != 'upscale_quality'}
        self.assertEqual({k: core.DECK_GRAPHICS[k] for k in low}, low)
        self.assertEqual(core.fsr3_in_use(dict(core.DECK_SETTINGS), dict(core.DECK_GRAPHICS)), (False, False))

    def test_a_deck_is_a_valve_board_with_the_deck_s_chip(self):
        with valve_board():
            self.assertTrue(core.on_steam_deck(DECK_LCD[0]))
            self.assertTrue(core.on_steam_deck(DECK_OLED[0]))
            self.assertTrue(core.on_steam_deck(''))  # the chip could not be named: still the careful choice
            self.assertFalse(core.on_steam_deck(OTHER_VALVE[0]))
            with mock.patch.object(core, 'graphics_card', lambda: DECK_LCD):
                self.assertTrue(core.on_steam_deck())
        with valve_board(False):
            self.assertFalse(core.on_steam_deck(DECK_LCD[0]))  # the same name on another board (never seen): a PC
            self.assertFalse(core.on_steam_deck(''))


class DeckTests(Base):
    """The three ways to the automatic settings, on a faked Deck."""

    def setUp(self):
        super().setUp()
        patcher = valve_board()
        patcher.start()
        self.addCleanup(patcher.stop)

    def assert_profile(self, settings, graphics, where):
        for key, value in core.DECK_GRAPHICS.items():
            self.assertEqual(graphics.get(key), value, (where, key))
        self.assertEqual((settings.get('upscale_quality'), settings.get('frame_gen')), ('native', 'off'), where)
        self.assertEqual(core.fsr3_in_use(settings, graphics), (False, False), where)

    def test_the_auto_preset(self):
        for card in (DECK_LCD, DECK_OLED, (DECK_LCD[0], 8192), ('', 0)):
            self.assertEqual(core.auto_preset(card), ('low', 'native'), card)
            settings = {'res_method': 'upscale', 'upscale_quality': 'performance', 'frame_gen': 'fsr3'}
            values, method = core.apply_preset('auto', settings, card)
            self.assertEqual(method, 'native', card)
            self.assert_profile(settings, values, card)
        # The named presets stay what they are everywhere: only Auto knows the Deck.
        values, _ = core.apply_preset('medium', {}, DECK_LCD)
        self.assertEqual(values['anisotropy'], '8')
        self.assertNotIn('fps_limit', values)
        self.assertNotIn('render_resolution', values)

    def test_picking_auto_on_the_graphics_page(self):
        core.write_launcher_file({'language': 'en', 'res_method': 'upscale', 'upscale_quality': 'quality',
                                   'frame_gen': 'fsr3', 'graphics_preset': 'custom'})
        with mock.patch.object(kzsf_web.Api, '_card', lambda self: DECK_LCD):
            api = kzsf_web.Api(core)
            api.set('graphics_preset', 'auto')
            self.assertEqual(api._suggested_method(), DECK_LABEL)
            recommended = api._recommend()
        self.assertEqual((recommended['preset'], recommended['method_label']), ('low', DECK_LABEL))
        saved = json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8'))
        self.assertEqual(saved['graphics_preset'], 'auto')
        self.assert_profile(saved, read_ini(core.SETTINGS_FILE), 'graphics page')

    def test_use_the_automatic_preset_in_check_my_setup(self):
        settings = {'graphics_preset': 'ultra', 'upscale_quality': 'quality', 'frame_gen': 'fsr3'}
        graphics = {'render_resolution': 'native', 'fps_limit': '60', 'fsr1': '0', 'anisotropy': '16'}
        with mock.patch.object(core, 'graphics_card', lambda: DECK_LCD):
            health.perform(core, 'apply_auto_preset', settings, graphics)
        self.assertEqual(settings['graphics_preset'], 'auto')
        self.assert_profile(settings, graphics, 'check my setup')
        self.assert_profile(json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8')), read_ini(core.SETTINGS_FILE),
                            'check my setup, saved')

    def test_tune_my_pc(self):
        for card, hz in ((DECK_LCD, 60), (DECK_OLED, 90)):
            the_pc = kt.pc(core, card, hz=hz, desktop=(1280, 800))
            settings = {'res_method': 'upscale', 'upscale_quality': 'quality', 'frame_gen': 'fsr3'}
            values, graphics, method, preset = kt.start_values(core, the_pc, settings)
            self.assertEqual((method, preset), ('native', 'low'))
            self.assert_profile(values, graphics, 'start values')
            setup = kt.test_setup(core, the_pc, settings)  # what the 60-second test runs at
            self.assert_profile(setup['settings'], setup['graphics'], 'test setup')
            # Whatever the light test map showed, the pick is the profile: never the 1080p step, never a 60 limit.
            for m in (None, measured(30, 29, 60), measured(30, 24, 97), measured(60, 59, 40)):
                rec = kt.recommend(core, the_pc, settings, m, (), '0', setup)
                self.assert_profile(rec['settings'], rec['graphics'], ('pick', m))
                self.assertIn('Steam Deck: the Deck profile is the setting measured on a Deck',
                              ' '.join(line['text'] for line in rec['lines']))
                for line in rec['lines']:
                    self.assertTrue(line['rule'] == '' or line['rule'] in kt.RULES, line)
                self.assertEqual(kt.summary_text(core, rec), 'Low, 720p, 30 FPS limit')
                if m:
                    self.assertLessEqual(rec['expect']['fps'], 30)
                else:
                    self.assertIsNone(rec['expect'])
        self.assertIn('2026-12-27', kt.RULES['deck'])
        with mock.patch.object(core, 'LANG', 'es'):
            rec = kt.recommend(core, kt.pc(core, DECK_LCD, hz=60), {}, None)
        self.assertIn('el perfil de la Deck', rec['lines'][-1]['text'])

    def test_the_benchmark_runs_the_profile_once(self):
        found, _ = kb.setups(core, DECK_LCD, {'res_method': 'upscale'}, mb=None, hz=60)
        self.assertEqual([s['id'] for s in found], ['recommended'])  # "lighter" would be the same 720p again
        self.assert_profile(found[0]['settings'], found[0]['graphics'], 'benchmark')

    def test_another_valve_machine_keeps_the_usual_auto(self):
        settings = {'frame_gen': 'fsr3'}
        values, method = core.apply_preset('auto', settings, OTHER_VALVE)
        self.assertEqual((method, settings['frame_gen']), ('upscale', 'fsr3'))
        self.assertNotIn('fps_limit', values)
        self.assertNotIn('render_resolution', values)
        _, graphics, _, _ = kt.start_values(core, kt.pc(core, OTHER_VALVE, desktop=(1920, 1080)), {})
        self.assertEqual(graphics['fps_limit'], '60')


@mock.patch('kzsf_platform.native_linux', new=lambda: False)  # the Windows choices (Linux: test_linux_platform)
class OtherPcTests(Base):
    """No Valve board: everything as before, also for the Deck's chip family."""

    def test_the_same_chip_family_in_a_pc(self):
        for card in (RX6600, RX6600_MESA):
            self.assertFalse(core.on_steam_deck(card[0]))
            self.assertEqual(core.auto_preset(card), ('medium', 'native'), card)
            settings = {'res_method': 'upscale', 'upscale_quality': 'quality', 'frame_gen': 'fsr3'}
            values, method = core.apply_preset('auto', settings, card)
            self.assertEqual((method, values['render_resolution'], values['anisotropy']), ('native', 'native', '8'))
            self.assertNotIn('fps_limit', values)
            self.assertNotIn('fsr1', values)
            the_pc = kt.pc(core, card, hz=60, desktop=(1920, 1080))
            _, graphics, _, _ = kt.start_values(core, the_pc, {})
            self.assertEqual((graphics['render_resolution'], graphics['fps_limit']), ('native', '60'))
            rec = kt.recommend(core, the_pc, {}, None)
            self.assertNotIn('Steam Deck', ' '.join(line['text'] for line in rec['lines']))
            found, _ = kb.setups(core, card, {'res_method': 'upscale'}, mb=None, hz=60)
            self.assertEqual([s['id'] for s in found], ['recommended', 'lighter'])

    def test_other_cards(self):
        for card, method, has_resolution in ((('NVIDIA GeForce RTX 4060 Laptop GPU', 8188), 'dlss', False),
                                             (('AMD Radeon RX 9070 XT', 16304), 'fsr4', False),
                                             (('NVIDIA GeForce GTX 1060 6GB', 6144), 'upscale', False)):
            settings = {'frame_gen': 'fsr3'}
            values, picked = core.apply_preset('auto', settings, card)
            self.assertEqual((picked, settings['frame_gen'], 'render_resolution' in values),
                             (method, 'fsr3', has_resolution), card)
            self.assertNotIn('fps_limit', values)
            _, graphics, _, _ = kt.start_values(core, kt.pc(core, card, desktop=(1920, 1080)), {})
            self.assertEqual(graphics['fps_limit'], '60')

    def test_the_graphics_page_names_the_usual_pick(self):
        with mock.patch.object(kzsf_web.Api, '_card', lambda self: RX6600):
            label = kzsf_web.Api(core)._suggested_method()
        self.assertIn('native resolution', label)
        self.assertNotIn('Deck', label)


if __name__ == '__main__':
    unittest.main()
