"""Issue #18, the upscaler fallback's launcher side: the note (scripts/scene_fallback.py), run.py's start with the
smaller scene, the launcher switching it on, and Check my setup showing and undoing it. The GPU side writes the
note: tests/test_upscaler_fallback.cpp."""
from paths import ROOT
import json
import os
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / 'launcher'))
import run  # noqa: E402
import scene_fallback  # noqa: E402
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402

# What the GPU side writes (upscaler_fallback.h MarkerJson), as in the reporter's case: 4K, budget Auto.
NOTE = {'from': '3840x2160', 'scene': '2560x1440', 'budget': 'auto', 'why': 'upscaler context creation failed'}
FULL_4K = {'GOW3_UPSCALER_FALLBACK': '1', 'GOW3_RENDER_RES': '3840x2160', 'GOW3_OUTPUT_RES': '3840x2160'}


class Folder(unittest.TestCase):
    def note(self, data=NOTE, text=None):
        folder = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, folder, True)
        if data is not None or text is not None:
            (Path(folder) / scene_fallback.NAME).write_text(text if text is not None else json.dumps(data),
                                                            encoding='utf-8')
        return folder


class NoteTests(Folder):
    def test_read(self):
        self.assertEqual(scene_fallback.read(self.note()), {'from': '3840x2160', 'scene': '2560x1440', 'budget': 'auto'})
        self.assertEqual(scene_fallback.read(self.note(dict(NOTE, budget='6144')))['budget'], '6144')
        # A note from before the budget field counts as Auto.
        self.assertEqual(scene_fallback.read(self.note({'from': '3840x2160', 'scene': '2560x1440'}))['budget'], 'auto')

    def test_broken_or_odd_notes_are_ignored(self):
        for text in ('not json', '[]', '{}', '{"from": "3840x2160"}', '{"from": "big", "scene": "2560x1440"}',
                     '{"from": "2560x1440", "scene": "3840x2160"}', '{"from": "1920x1080", "scene": "1920x1080"}',
                     '{"from": "0x0", "scene": "0x0"}'):
            self.assertIsNone(scene_fallback.read(self.note(text=text)), text)
        self.assertIsNone(scene_fallback.read(self.note(None)))
        self.assertIsNone(scene_fallback.read(os.path.join(self.note(None), 'missing')))

    def test_applies_only_to_the_choice_that_failed(self):
        note = scene_fallback.read(self.note())
        self.assertTrue(scene_fallback.applies(note, '3840x2160', 'auto'))
        self.assertTrue(scene_fallback.applies(note, '3840x2160', None))
        self.assertFalse(scene_fallback.applies(note, '3200x1800', 'auto'))   # another resolution
        self.assertFalse(scene_fallback.applies(note, '2560x1440', 'auto'))   # already smaller
        self.assertFalse(scene_fallback.applies(note, '3840x2160', '2048'))   # another budget (the reporter's 2 GB)
        self.assertFalse(scene_fallback.applies(note, '', 'auto'))
        self.assertFalse(scene_fallback.applies(None, '3840x2160', 'auto'))
        budget = scene_fallback.read(self.note(dict(NOTE, budget='6144')))
        self.assertTrue(scene_fallback.applies(budget, '3840x2160', '6144'))
        self.assertFalse(scene_fallback.applies(budget, '3840x2160', 'auto'))

    def test_clear(self):
        folder = self.note()
        self.assertTrue(scene_fallback.clear(folder))
        self.assertIsNone(scene_fallback.read(folder))
        self.assertFalse(scene_fallback.clear(folder))


class RunTests(Folder):
    def test_off_unless_switched_on(self):
        env = dict(FULL_4K)
        del env['GOW3_UPSCALER_FALLBACK']
        self.assertEqual(run.apply_scene_fallback(env, self.note()), '')
        self.assertEqual(env['GOW3_RENDER_RES'], '3840x2160')

    def test_full_resolution_scene_and_output_drop(self):
        env = dict(FULL_4K)
        line = run.apply_scene_fallback(env, self.note())
        self.assertEqual((env['GOW3_RENDER_RES'], env['GOW3_OUTPUT_RES']), ('2560x1440', '2560x1440'))
        self.assertIn("card's video memory was full", line)
        self.assertIn('draws 2560x1440 instead', line)
        self.assertIn('Check my setup', line)

    def test_upscaled_output_keeps_its_size(self):
        env = dict(FULL_4K, GOW3_OUTPUT_RES='7680x4320')  # a 4K scene upscaled to a bigger output
        run.apply_scene_fallback(env, self.note())
        self.assertEqual((env['GOW3_RENDER_RES'], env['GOW3_OUTPUT_RES']), ('2560x1440', '7680x4320'))

    def test_other_choices_untouched(self):
        for changes, budget in (({'GOW3_RENDER_RES': '1920x1080'}, 'auto'), ({'GOW3_RENDER_RES': '3200x1800'}, 'auto'),
                                ({}, '2048')):
            env = dict(FULL_4K, **changes)
            before = dict(env)
            self.assertEqual(run.apply_scene_fallback(env, self.note(), budget), '')
            self.assertEqual(env, before)

    def test_same_budget_applies(self):
        env = dict(FULL_4K)
        self.assertTrue(run.apply_scene_fallback(env, self.note(dict(NOTE, budget='6144')), '6144'))
        self.assertEqual(env['GOW3_RENDER_RES'], '2560x1440')

    def test_no_note_or_broken_note(self):
        env = dict(FULL_4K)
        self.assertEqual(run.apply_scene_fallback(env, self.note(None)), '')
        self.assertEqual(run.apply_scene_fallback(env, self.note(text='not json')), '')
        self.assertEqual(env['GOW3_RENDER_RES'], '3840x2160')

    def test_no_render_res(self):
        self.assertEqual(run.apply_scene_fallback({'GOW3_UPSCALER_FALLBACK': '1'}, self.note()), '')

    def test_main_passes_the_budget_the_gpu_side_sees(self):
        source = (ROOT / 'run.py').read_text(encoding='utf-8')
        call = source.index('fallback_line = apply_scene_fallback(')
        self.assertLess(source.index("budget = graphics.get('vram_budget', 'auto')"), call)
        self.assertLess(call, source.index("render_res = env.get('GOW3_RENDER_RES', '')"))


class LauncherTests(Folder):
    def test_launcher_switches_it_on(self):
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop('GOW3_UPSCALER_FALLBACK', None)
            env = core.game_env(dict(core.LAUNCHER_DEFAULTS), dict(core.GRAPHICS_DEFAULTS), False)
            self.assertEqual(env['GOW3_UPSCALER_FALLBACK'], '1')
            os.environ['GOW3_UPSCALER_FALLBACK'] = '0'  # set by hand: kept
            env = core.game_env(dict(core.LAUNCHER_DEFAULTS), dict(core.GRAPHICS_DEFAULTS), False)
            self.assertEqual(env['GOW3_UPSCALER_FALLBACK'], '0')

    def check(self, folder, lang='en'):
        with mock.patch.object(core, 'PS4_DIR', Path(folder)), mock.patch.object(core, 'LANG', lang):
            return health.check_scene_fallback(health.Context(core, {'game_dir': ''}, {}, 'web', {'devices': []}))

    def test_check_my_setup_shows_it(self):
        self.assertIn(health.check_scene_fallback, health.CHECKS)
        self.assertNotIn(health.check_scene_fallback, health.PROBLEM_CHECKS)  # never stops PLAY
        self.assertIsNone(self.check(self.note(None)))
        self.assertIsNone(self.check(self.note(text='broken')))
        result = self.check(self.note())
        self.assertEqual((result.status, result.title, result.action), (health.WARN, 'Smaller scene',
                                                                          'scene_fallback_clear'))
        self.assertIn('3840x2160 scene', result.detail)
        self.assertIn("card's video memory was full", result.detail)
        self.assertIn('at 2560x1440', result.detail)
        self.assertEqual(result.action_label, 'Try 3840x2160 again')
        self.assertIn('the game may close again', result.fix)
        spanish = self.check(self.note(), 'es')
        self.assertEqual((spanish.title, spanish.action_label), ('Escena más chica', 'Probar 3840x2160 de nuevo'))
        self.assertIn('2560x1440', spanish.detail)

    def test_the_button_deletes_the_note(self):
        folder = self.note()
        with mock.patch.object(core, 'PS4_DIR', Path(folder)):
            health.perform(core, 'scene_fallback_clear', {}, {})
            health.perform(core, 'scene_fallback_clear', {}, {})  # nothing left: no error
        self.assertFalse((Path(folder) / scene_fallback.NAME).exists())
        self.assertIsNone(self.check(folder))

    def test_both_sides_use_one_folder(self):
        # The GPU side writes into GOW3_GPU_USER_DIR, which run.py sets from GOW3_USER_DIR (the launcher's PS4_DIR);
        # run.py and Check my setup read the same folder.
        source = (ROOT / 'run.py').read_text(encoding='utf-8')
        self.assertIn("env.setdefault('GOW3_GPU_USER_DIR', str(user_dir))", source)
        self.assertIn("apply_scene_fallback(env, Path(env.get('GOW3_USER_DIR', data / 'user'))", source)
        launcher = (ROOT / 'launcher' / 'kzsf_launcher.py').read_text(encoding='utf-8')
        self.assertIn("'GOW3_USER_DIR': str(PS4_DIR)", launcher)
        header = (ROOT / 'gpu' / 'shadps4' / 'video_core' / 'renderer_vulkan' / 'upscaler_fallback.h').read_text(
            encoding='utf-8')
        self.assertIn('"/scene_fallback.json"', header)
        self.assertIn(scene_fallback.NAME, header)
        self.assertIn('GOW3_VRAM_BUDGET_MB', header)


if __name__ == '__main__':
    unittest.main()
