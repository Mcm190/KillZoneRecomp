# SPDX-License-Identifier: GPL-2.0-or-later
"""OWL 1.4 (B25, B62, B37): the picture options in the launcher (defaults, settings.ini, the Graphics and
Display rows, texts) and the game side reading the same keys (gpu/shim/gow3_settings.cpp, the post-process
pass, runtime_services.c). The shader itself is tested on the GPU by tests/test_post_process_pixels.cpp."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402
from graphics_options import read_ini, write_keys  # noqa: E402

KEYS = {'sharpen_filter': 'rcas', 'picture_brightness': '0', 'picture_contrast': '100', 'picture_saturation': '100',
        'picture_gamma': '100', 'colour_blind': 'off', 'colour_blind_strength': '100', 'safe_area': '100'}
RTX_4090 = {'name': 'NVIDIA GeForce RTX 4090', 'type': 2, 'api': (1 << 22) | (3 << 12) | 280, 'vendor': 0x10de,
            'driver': 0, 'vram_mb': 24138, 'budget_mb': 23370, 'missing': []}


class PictureLauncher(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix='owl picture '))
        self.addCleanup(shutil.rmtree, self.root, True)
        self.probe = {'error': '', 'devices': [RTX_4090]}
        for patcher in (mock.patch.object(core, 'USER_DIR', self.root),
                        mock.patch.object(core, 'SETTINGS_FILE', self.root / 'settings.ini'),
                        mock.patch.object(core, 'LAUNCHER_FILE', self.root / 'launcher.json'),
                        mock.patch.object(core, 'LANG', 'en'),
                        mock.patch.object(core, 'graphics_card', lambda: ('NVIDIA GeForce RTX 4090', 24564)),
                        mock.patch.object(kzsf_web.kzsf_health, 'probe_result', lambda: self.probe),
                        mock.patch.object(kzsf_web.kzsf_health, 'gpu_info', lambda core, fresh=False: self.probe),
                        mock.patch.dict('os.environ', {'KZSF_LAUNCHER_LOOK': ''})):
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_defaults_change_nothing(self):
        for key, value in KEYS.items():
            self.assertEqual(core.GRAPHICS_DEFAULTS[key], value, key)
        self.assertEqual({key: core.load_graphics()[key] for key in KEYS}, KEYS)

    def test_round_trip_and_bad_values(self):
        values = core.load_graphics()
        values.update(sharpen_filter='cas', picture_brightness='-15', picture_gamma='120', colour_blind='deuteranopia',
                      colour_blind_strength='60', safe_area='95')
        core.save_graphics(values)
        ini = read_ini(core.SETTINGS_FILE)
        self.assertEqual((ini['sharpen_filter'], ini['picture_brightness'], ini['colour_blind'], ini['safe_area']),
                         ('cas', '-15', 'deuteranopia', '95'))
        self.assertEqual(core.load_graphics()['picture_gamma'], '120')
        # What the game writes (the in-game menu: any number, mode numbers) and junk.
        write_keys(core.SETTINGS_FILE, {'sharpen_filter': '1', 'colour_blind': '3', 'picture_contrast': '400',
                                        'picture_saturation': 'lots', 'safe_area': '50', 'picture_brightness': '-7'})
        values = core.load_graphics()
        self.assertEqual(values['sharpen_filter'], 'cas')
        self.assertEqual(values['colour_blind'], 'tritanopia')
        self.assertEqual(values['picture_contrast'], '150')
        self.assertEqual(values['picture_saturation'], '100')
        self.assertEqual(values['safe_area'], '90')
        self.assertEqual(values['picture_brightness'], '-7')
        write_keys(core.SETTINGS_FILE, {'sharpen_filter': 'fsr', 'colour_blind': 'red'})
        self.assertEqual((core.load_graphics()['sharpen_filter'], core.load_graphics()['colour_blind']), ('rcas', 'off'))

    def test_web_rows_and_set(self):
        for lang in ('en', 'es'):
            core.LANG = lang
            pages = kzsf_web.Api(core).get_state()['pages']
            items = {item.get('key'): item for page in pages for section in page.get('sections', [])
                     for item in section['items'] if item.get('key')}
            for key in KEYS:
                self.assertIn(key, items, (lang, key))
            self.assertEqual([o[0] for o in items['colour_blind']['options']], list(core.COLOUR_BLIND_MODES))
            self.assertEqual([o[0] for o in items['sharpen_filter']['options']], list(core.SHARPEN_FILTERS))
            self.assertEqual(items['sharpen_filter']['show_if'], {'key': 'rcas', 'in': ['1']})
            self.assertNotIn('show_if', items['rcas'])  # CAS works without FSR 1
            for key, (low, high, step) in core.PICTURE_RANGES.items():
                self.assertEqual((items[key]['min'], items[key]['max'], items[key]['step']), (low, high, step), key)
                self.assertEqual(str(items[key]['default']), KEYS[key], key)
        core.LANG = 'en'
        api = kzsf_web.Api(core)
        self.assertEqual(api.set('picture_contrast', 135.0), '135')
        self.assertEqual(api.set('picture_gamma', 999), '200')
        self.assertEqual(api.set('colour_blind', 'bogus'), 'off')
        self.assertEqual(api.set('sharpen_filter', 'cas'), 'cas')
        ini = read_ini(core.SETTINGS_FILE)
        self.assertEqual((ini['picture_contrast'], ini['picture_gamma'], ini['sharpen_filter']), ('135', '200', 'cas'))

    def test_texts_in_both_languages(self):
        keys = ('sharpen_filter', 'sharpen_filter_help', 'sec_picture', 'picture_help', 'picture_brightness',
                'picture_contrast', 'picture_saturation', 'picture_saturation_help', 'picture_gamma',
                'picture_gamma_help', 'colour_blind', 'colour_blind_help', 'colour_blind_strength', 'safe_area',
                'safe_area_help')
        for key in keys:
            self.assertTrue(kzsf_web.WEB_TEXTS['en'][key], key)
            self.assertTrue(kzsf_web.WEB_TEXTS['es'][key], key)
        for lang in ('en', 'es'):
            self.assertEqual(len(kzsf_web.WEB_TEXTS[lang]['colour_blind_labels']), len(core.COLOUR_BLIND_MODES))
        self.assertNotEqual(kzsf_web.WEB_TEXTS['en']['safe_area_help'], kzsf_web.WEB_TEXTS['es']['safe_area_help'])


class PictureGameSide(unittest.TestCase):
    """The game reads, takes from the environment and writes back the same keys."""

    def test_keys_env_and_saved(self):
        src = (ROOT / 'gpu' / 'shim' / 'gow3_settings.cpp').read_text(encoding='utf-8')
        for key in KEYS:
            self.assertIn(f'key == "{key}"', src)
            self.assertRegex(src, r'\{"GOW3_' + key.upper() + r'", "' + key + r'"\}')
            self.assertIn(f'{key}=%', src)
        header = (ROOT / 'gpu' / 'shim' / 'gow3_graphics.h').read_text(encoding='utf-8')
        self.assertIn('SharpenFilters = {"rcas", "cas"}', header)
        self.assertIn('ColourBlindModes = {"off", "protanopia", "deuteranopia", "tritanopia"}', header)

    def test_pass_layout_matches_the_shader(self):
        """pp_pass.h Settings and post_process.frag's push constants list the same fields in the same order."""
        video = ROOT / 'gpu' / 'shadps4' / 'video_core'
        shader = (video / 'host_shaders' / 'post_process.frag').read_text(encoding='utf-8')
        block = re.search(r'layout \(push_constant\) uniform settings \{(.*?)\} pp;', shader, re.S).group(1)
        fields = re.findall(r'^\s*(?:float|uint|bool|mat3)\s+(\w+);', block, re.M)
        self.assertEqual(fields, ['gamma', 'hdr', 'srgb_input', 'paper_white', 'peak', 'hud_split', 'adjust',
                                  'brightness', 'contrast', 'saturation', 'picture_gamma', 'cas', 'vision'])
        header = (video / 'renderer_vulkan' / 'host_passes' / 'pp_pass.h').read_text(encoding='utf-8')
        self.assertIn('static_assert(sizeof(Settings) == 96', header)
        # adjust 0: the shader's old steps only (every new step is behind a bit of adjust).
        main = shader[shader.index('void main()'):]
        for call in ('sharpen_cas(', 'picture('):
            for line in [ln for ln in main.splitlines() if call in ln]:
                self.assertIn('pp.adjust &', line, line)
        presenter = (video / 'renderer_vulkan' / 'vk_presenter.cpp').read_text(encoding='utf-8')
        self.assertIn('Gow3Graphics::MakePicture(', presenter)

    def test_safe_area_reaches_the_game(self):
        services = (ROOT / 'src' / 'runtime_services.c').read_text(encoding='utf-8')
        self.assertIn('gow3gpu_safe_area_percent()', services)
        self.assertIn('SystemService: safe area asked', services)
        gpu = (ROOT / 'gpu' / 'shim' / 'gow3gpu.cpp').read_text(encoding='utf-8')
        self.assertIn('extern "C" int gow3gpu_safe_area_percent(void)', gpu)


if __name__ == '__main__':
    unittest.main()
