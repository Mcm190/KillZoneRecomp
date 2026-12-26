from paths import ROOT
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(ROOT))
import run


class SceneFallbackTests(unittest.TestCase):
    def note(self, scene='2560x1440'):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        if scene:
            (Path(folder.name) / 'scene_fallback.json').write_text(
                json.dumps({'from': '3840x2160', 'scene': scene, 'why': 'x'}), encoding='utf-8')
        return folder.name

    def test_off_by_default(self):
        env = {'GOW3_RENDER_RES': '3840x2160', 'GOW3_OUTPUT_RES': '3840x2160'}
        self.assertEqual(run.apply_scene_fallback(env, self.note()), '')
        self.assertEqual(env['GOW3_RENDER_RES'], '3840x2160')

    def test_full_resolution_scene_and_output_drop(self):
        env = {'GOW3_UPSCALER_FALLBACK': '1', 'GOW3_RENDER_RES': '3840x2160', 'GOW3_OUTPUT_RES': '3840x2160'}
        line = run.apply_scene_fallback(env, self.note())
        self.assertIn('2560x1440', line)
        self.assertEqual((env['GOW3_RENDER_RES'], env['GOW3_OUTPUT_RES']), ('2560x1440', '2560x1440'))

    def test_upscaled_output_keeps_its_size(self):
        env = {'GOW3_UPSCALER_FALLBACK': '1', 'GOW3_RENDER_RES': '3840x2160', 'GOW3_OUTPUT_RES': '3840x2160x'}
        run.apply_scene_fallback(env, self.note())
        self.assertEqual(env['GOW3_OUTPUT_RES'], '3840x2160x')
        self.assertEqual(env['GOW3_RENDER_RES'], '2560x1440')

    def test_smaller_request_untouched(self):
        env = {'GOW3_UPSCALER_FALLBACK': '1', 'GOW3_RENDER_RES': '1920x1080', 'GOW3_OUTPUT_RES': '3840x2160'}
        self.assertEqual(run.apply_scene_fallback(env, self.note()), '')
        self.assertEqual(env['GOW3_RENDER_RES'], '1920x1080')

    def test_no_note_or_broken_note(self):
        env = {'GOW3_UPSCALER_FALLBACK': '1', 'GOW3_RENDER_RES': '3840x2160'}
        self.assertEqual(run.apply_scene_fallback(env, self.note(None)), '')
        folder = self.note(None)
        (Path(folder) / 'scene_fallback.json').write_text('not json', encoding='utf-8')
        self.assertEqual(run.apply_scene_fallback(env, folder), '')
        self.assertEqual(env['GOW3_RENDER_RES'], '3840x2160')

    def test_no_render_res(self):
        env = {'GOW3_UPSCALER_FALLBACK': '1'}
        self.assertEqual(run.apply_scene_fallback(env, self.note()), '')


if __name__ == '__main__':
    unittest.main()
