# SPDX-License-Identifier: GPL-2.0-or-later
"""Sun shadow quality (OWL 1.4): scripts/shadow_options.py (levels, video memory limits, the arena
patch), the launcher's "Shadow quality (experimental)" row and settings.ini key, and the game side
(gpu/shim/gow3_settings.cpp, src/shadow_quality_hook.h) reading the same key and sizes."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import shadow_options as so

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402
from graphics_options import read_ini, write_keys  # noqa: E402

RTX_4090 = {'name': 'NVIDIA GeForce RTX 4090', 'type': 2, 'api': (1 << 22) | (3 << 12) | 280, 'vendor': 0x10de,
            'driver': 0, 'vram_mb': 24138, 'budget_mb': 23370, 'missing': []}


class LevelTests(unittest.TestCase):
    def test_levels_and_sides(self):
        self.assertEqual(so.LEVELS, core.SHADOW_QUALITIES)
        self.assertEqual([so.SIDES[name] for name in so.LEVELS], [1536, 2048, 3072, 4096])
        for text, name in (('standard', 'standard'), ('HIGH', 'high'), (' ultra ', 'ultra'), ('1', 'high'),
                           ('2', 'ultra'), ('3072', 'ultra'), ('2048', 'high'), ('4096', 'max'), ('Max', 'max'),
                           ('3', 'max'), ('8192', 'standard'),
                           ('', 'standard'), (None, 'standard'), ('best', 'standard')):
            self.assertEqual(so.level(text), name, text)

    def test_memory(self):
        # Two host images (measured in game 2026-12-24: two D32Sfloat images of the side).
        self.assertEqual(so.maps_mib('standard'), 18)
        self.assertEqual(so.maps_mib('high'), 32)
        self.assertEqual(so.maps_mib('ultra'), 72)
        self.assertEqual(so.maps_mib('max'), 128)
        self.assertEqual([so.extra_mib(name) for name in so.LEVELS], [0, 14, 54, 110])

    def test_lowered_with_little_video_memory(self):
        self.assertEqual(so.effective('ultra'), ('ultra', ''))
        self.assertEqual(so.effective('ultra', '8192'), ('ultra', ''))
        self.assertEqual(so.effective('ultra', '6144'), ('ultra', ''))
        self.assertEqual(so.effective('max', '6144')[0], 'ultra')
        self.assertEqual(so.effective('max', '8192'), ('max', ''))
        self.assertEqual(so.effective('max', None, '1'), ('standard', 'Low VRAM mode'))
        self.assertEqual(so.effective('high', '6144'), ('high', ''))
        self.assertEqual(so.effective('high', '4096')[0], 'standard')
        self.assertEqual(so.effective('ultra', '3072'), ('standard', 'Low VRAM mode'))
        self.assertEqual(so.effective('high', None, '1'), ('standard', 'Low VRAM mode'))
        self.assertEqual(so.effective('high', None, 'on'), ('standard', 'Low VRAM mode'))
        # Low VRAM mode forced off still keeps a 3 GB budget at standard (the budget rule).
        self.assertEqual(so.effective('high', '3072', '0')[0], 'standard')
        self.assertEqual(so.effective('high', 'auto'), ('high', ''))
        self.assertEqual(so.effective('high', 'junk'), ('high', ''))
        self.assertEqual(so.effective('standard', '2048'), ('standard', ''))

    def test_arena_patch(self):
        self.assertIsNone(so.memory_patch(None, 'standard'))
        self.assertEqual(so.memory_patch('Scene memory - 512 MB', 'standard'), 'Scene memory - 512 MB')
        self.assertEqual(so.memory_patch(None, 'high'), 'Scene memory - 256 MB')
        self.assertEqual(so.memory_patch(None, 'ultra'), 'Scene memory - 256 MB')
        self.assertEqual(so.memory_patch('Scene memory - 256 MB', 'ultra'), 'Scene memory - 512 MB')
        self.assertEqual(so.memory_patch('Scene memory - 1280 MB', 'ultra'), 'Scene memory - 1280 MB')
        self.assertEqual(so.memory_patch(None, 'max'), 'Scene memory - 256 MB')
        self.assertEqual(so.memory_patch('Scene memory - 512 MB', 'max'), 'Scene memory - 768 MB')
        self.assertIsNone(so.memory_patch(None, 'ultra', pool=False))
        xml = (ROOT / 'patches' / 'Killzone_Shadow_Fall.xml').read_text(encoding='utf-8')
        for mb in so.POOLS_MB:
            self.assertIn(f'Name="Scene memory - {mb} MB"', xml)

    def test_from_environment(self):
        self.assertEqual(so.from_environment({}, {}), ('standard', 'standard', ''))
        self.assertEqual(so.from_environment({}, {'shadow_quality': 'ultra'}), ('ultra', 'ultra', ''))
        self.assertEqual(so.from_environment({'GOW3_SHADOW_QUALITY': 'high'}, {'shadow_quality': 'ultra'})[1], 'high')
        self.assertEqual(so.from_environment({'GOW3_VRAM_BUDGET_MB': '4096'}, {'shadow_quality': 'ultra'})[1],
                         'standard')

    def test_run_py_passes_a_lowered_level_and_the_arena(self):
        run = (ROOT / 'run.py').read_text(encoding='utf-8')
        self.assertIn('shadow_options.from_environment(', run)
        self.assertIn("env['GOW3_SHADOW_QUALITY'] = shadows_applied", run)
        self.assertIn("derived.append('GOW3_SHADOW_QUALITY')", run)
        self.assertIn('shadow_options.memory_patch(scene_memory_patch(', run)


class GameSideTests(unittest.TestCase):
    def test_the_game_reads_and_writes_the_key(self):
        source = (ROOT / 'gpu' / 'shim' / 'gow3_settings.cpp').read_text(encoding='utf-8')
        self.assertIn('key == "shadow_quality"', source)
        self.assertIn('{"GOW3_SHADOW_QUALITY", "shadow_quality"}', source)
        self.assertIn('shadow_quality=%s', source)
        header = (ROOT / 'gpu' / 'shim' / 'gow3_settings.h').read_text(encoding='utf-8')
        self.assertEqual(re.search(r'std::atomic<int> shadow_quality\{(\d)\};', header).group(1), '0')

    def test_same_sides_as_the_hook(self):
        hook = (ROOT / 'src' / 'shadow_quality_hook.h').read_text(encoding='utf-8')
        sides = re.findall(r'GOW3_SHADOW_(\w+) \? (\d+)u', hook)
        self.assertEqual({name.lower(): int(side) for name, side in sides}, {'max': 4096, 'ultra': 3072, 'high': 2048})
        self.assertIn('GOW3_SHADOW_NATIVE_SIZE = 1536', hook)
        # The game's memory cap: the same budgets as shadow_options.effective.
        self.assertIn(f'budget_mb <= {so.STANDARD_UP_TO_MB})) return GOW3_SHADOW_STANDARD', hook)
        self.assertIn(f'budget_mb <= {so.ULTRA_UP_TO_MB} && quality > GOW3_SHADOW_ULTRA', hook)
        self.assertIn('GOW3_SHADOW_IMAGES = 2', hook)
        settings = (ROOT / 'gpu' / 'shim' / 'gow3_settings.cpp').read_text(encoding='utf-8')
        self.assertIn('{"standard", "high", "ultra", "max"}', settings)

    def test_in_game_page_uses_the_launcher_limits(self):
        overlay = (ROOT / 'gpu' / 'shim' / 'gow3_overlay.cpp').read_text(encoding='utf-8')
        self.assertIn('setting("shadow_quality", "standard"', overlay)
        need = re.search(r'return level == "high" \? (\d+) : level == "ultra" \? (\d+) : level == "max" \? (\d+) : 0;',
                         overlay)
        table = json.loads((ROOT / 'launcher' / 'data' / 'vram_tiers.json').read_text(encoding='utf-8'))
        limits = table['options']['shadow_quality']
        self.assertEqual(int(need.group(1)), limits['high']['min_mb'])
        self.assertEqual(int(need.group(2)), limits['ultra']['min_mb'])
        self.assertEqual(int(need.group(3)), limits['max']['min_mb'])
        # In-game presets set the same levels as the launcher's.
        rows = re.findall(r'\{"(low|medium|high|ultra)", "\w+", "\d+", "\d+", "(\w+)"\}', overlay)
        self.assertEqual(dict(rows), {k: v['shadow_quality'] for k, v in core.PRESET_VALUES.items()})


class LauncherTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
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

    def test_standard_by_default_and_written_for_the_game(self):
        self.assertEqual(core.GRAPHICS_DEFAULTS['shadow_quality'], 'standard')
        values = core.load_graphics()
        self.assertEqual(values['shadow_quality'], 'standard')
        core.save_graphics(values)
        self.assertEqual(read_ini(core.SETTINGS_FILE)['shadow_quality'], 'standard')

    def test_presets(self):
        self.assertEqual({k: v['shadow_quality'] for k, v in core.PRESET_VALUES.items()},
                         {'low': 'standard', 'medium': 'standard', 'high': 'high', 'ultra': 'ultra'})
        self.assertIn('shadow_quality', core.PRESET_KEYS)
        self.assertEqual(core.apply_preset('ultra', {}, ('RTX 4090', 24564))[0]['shadow_quality'], 'ultra')
        self.assertEqual(core.apply_preset('ultra', {}, ('GTX 1060', 6144))[0]['shadow_quality'], 'ultra')
        self.assertEqual(core.apply_preset('ultra', {}, ('GTX 1650 Super', 4096 + 1024))[0]['shadow_quality'], 'high')
        self.assertEqual(core.apply_preset('high', {}, ('GTX 970', 4096))[0]['shadow_quality'], 'standard')
        self.assertEqual(core.apply_preset('ultra', {}, ('?', 0))[0]['shadow_quality'], 'ultra')
        self.assertEqual(core.preset_shadow_quality('max', 8192), 'max')
        self.assertEqual(core.preset_shadow_quality('max', 7000), 'ultra')

    def test_picking_a_preset_writes_it_and_a_hand_change_makes_custom(self):
        api = kzsf_web.Api(core)
        api.set('graphics_preset', 'high')
        self.assertEqual(read_ini(core.SETTINGS_FILE)['shadow_quality'], 'high')
        api.set('shadow_quality', 'standard')
        self.assertEqual(core.load_launcher()['graphics_preset'], 'custom')

    def test_existing_setups_keep_standard(self):
        # A saved preset with no shadow_quality yet (1.3.x) reads Standard until a preset is picked again.
        write_keys(core.SETTINGS_FILE, {'anisotropy': '16', 'lod_distance': '150'})
        self.assertEqual(core.load_graphics()['shadow_quality'], 'standard')

    def test_round_trip_and_bad_values(self):
        write_keys(core.SETTINGS_FILE, {'shadow_quality': 'max'})
        self.assertEqual(core.load_graphics()['shadow_quality'], 'max')
        write_keys(core.SETTINGS_FILE, {'shadow_quality': '8k'})
        self.assertEqual(core.load_graphics()['shadow_quality'], 'standard')

    def test_texts_in_both_languages(self):
        for lang in ('en', 'es'):
            texts = core.TEXTS[lang]
            self.assertIn('experimental', texts['shadow_quality'])
            self.assertEqual(len(texts['shadow_labels']), len(core.SHADOW_QUALITIES))
            for name in core.SHADOW_QUALITIES[1:]:  # the measured extra of every level, in both languages
                self.assertIn(f' {so.extra_mib(name)} MB', texts['shadow_quality_help'], name)
        self.assertNotEqual(core.TEXTS['en']['shadow_quality_help'], core.TEXTS['es']['shadow_quality_help'])

    def test_on_the_display_page_with_video_memory_limits(self):
        for lang in ('en', 'es'):
            core.LANG = lang
            pages = kzsf_web.Api(core).get_state()['pages']
            items = [item for page in pages for section in page.get('sections', []) for item in section['items']]
            row = [item for item in items if item.get('key') == 'shadow_quality']
            self.assertEqual(len(row), 1, lang)
            # [value, label] or, with a known card, [value, label, video memory state]
            self.assertEqual([option[0] for option in row[0]['options']], list(core.SHADOW_QUALITIES))
            self.assertFalse(any(len(o) > 2 and o[2].get('off') for o in row[0]['options']), lang)  # 24 GB: none greyed
        # A 4 GB card: High and up greyed with a reason.
        self.probe = {'error': '', 'devices': [dict(RTX_4090, name='GTX 970', vram_mb=4096, budget_mb=3600)]}
        core.LANG = 'en'
        pages = kzsf_web.Api(core).get_state()['pages']
        items = [item for page in pages for section in page.get('sections', []) for item in section['items']]
        options = next(item for item in items if item.get('key') == 'shadow_quality')['options']
        self.assertFalse(options[0][2].get('off', False))
        for option in options[1:]:
            self.assertTrue(option[2]['off'], option[0])
            self.assertTrue(option[2]['why'], option[0])
        table = json.loads((ROOT / 'launcher' / 'data' / 'vram_tiers.json').read_text(encoding='utf-8'))
        limits = table['options']['shadow_quality']
        self.assertEqual(limits['standard']['min_mb'], 0)
        self.assertGreater(limits['high']['min_mb'], so.STANDARD_UP_TO_MB)
        self.assertGreater(limits['ultra']['min_mb'], so.STANDARD_UP_TO_MB)
        self.assertGreater(limits['max']['min_mb'], so.ULTRA_UP_TO_MB)


if __name__ == '__main__':
    unittest.main()
