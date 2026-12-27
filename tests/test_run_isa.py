from paths import ROOT
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(ROOT))
import run


class GpuUserDirTests(unittest.TestCase):
    """Linux: the folder is named before the first start of the game program (run.name_gpu_user_dir)."""

    def test_linux_names_and_makes_the_user_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            env = {}
            folder = run.name_gpu_user_dir(env, Path(tmp) / 'port', windows=False)
            self.assertEqual(folder, (Path(tmp) / 'port' / 'user').resolve())
            self.assertTrue(folder.is_dir())
            self.assertEqual(env, {'GOW3_GPU_USER_DIR': str(folder)})

    def test_linux_follows_the_user_folder_the_launcher_chose(self):
        with tempfile.TemporaryDirectory() as tmp:
            env = {'GOW3_USER_DIR': str(Path(tmp) / 'elsewhere')}
            folder = run.name_gpu_user_dir(env, Path(tmp) / 'port', windows=False)
            self.assertEqual(env['GOW3_GPU_USER_DIR'], str((Path(tmp) / 'elsewhere').resolve()))
            self.assertTrue(folder.is_dir())
            self.assertFalse((Path(tmp) / 'port').exists())

    def test_a_folder_already_named_is_kept(self):
        with tempfile.TemporaryDirectory() as tmp:
            env = {'GOW3_GPU_USER_DIR': 'kept'}
            run.name_gpu_user_dir(env, tmp, windows=False)
            self.assertEqual(env['GOW3_GPU_USER_DIR'], 'kept')

    def test_windows_changes_nothing(self):
        with tempfile.TemporaryDirectory() as tmp:
            env = {}
            self.assertIsNone(run.name_gpu_user_dir(env, tmp, windows=True))
            self.assertEqual(env, {})
            self.assertEqual(list(Path(tmp).iterdir()), [])


class RunIsaTests(unittest.TestCase):
    def test_parse_cpu_features(self):
        self.assertEqual(run.parse_cpu_features('CPU: missing MOVBE, BMI1, LZCNT\n'), ['MOVBE', 'BMI1', 'LZCNT'])
        self.assertEqual(run.parse_cpu_features('CPU: complete\n'), [])

    def test_rewrite_wanted_follows_cpu_by_default(self):
        self.assertTrue(run.isa_rewrite_wanted(['MOVBE'], {}))
        self.assertFalse(run.isa_rewrite_wanted([], {}))

    def test_rewrite_forced(self):
        self.assertTrue(run.isa_rewrite_wanted([], {'GOW3_ISA_REWRITE': '1'}))

    def test_rewrite_disabled(self):
        self.assertFalse(run.isa_rewrite_wanted(['MOVBE', 'BMI1'], {'GOW3_ISA_REWRITE': '0'}))


if __name__ == '__main__':
    unittest.main()
