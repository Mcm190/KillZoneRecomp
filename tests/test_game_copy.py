"""run.py game_copy: the game copy's title and eboot.bin hash for the runtime's messages (the EU case)."""
from paths import ROOT
import hashlib
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT))
import run


class GameCopyTests(unittest.TestCase):
    def setUp(self):
        self.game = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.game, True)
        (self.game / 'eboot.bin').write_bytes(b'not the US eboot')
        self.sha = hashlib.sha256(b'not the US eboot').hexdigest()

    def copy(self, title):
        env = {}
        with mock.patch('patches.game_title_id', return_value=title):
            return run.game_copy(self.game, env), env

    def test_another_copy_is_named_with_the_plain_version_sentence(self):
        line, env = self.copy('CUSA00002')
        self.assertEqual(env, {'GOW3_GAME_TITLE_ID': 'CUSA00002', 'GOW3_GAME_EBOOT_SHA256': self.sha})
        self.assertIn(f'CUSA00002, eboot.bin {self.sha[:8]}', line)
        self.assertIn('This build is for the US 01.81 version (CUSA00190, eboot.bin 434e9ac1); the EU version '
                      'CUSA00002 is not confirmed.', line)

    def test_a_renamed_title_with_another_eboot_is_still_named(self):
        # Players rename other regions to CUSA00190 in param.sfo: the eboot.bin hash still tells.
        line, _ = self.copy('CUSA00190')
        self.assertIn('not confirmed', line)

    def test_the_us_copy(self):
        with mock.patch.object(run, 'US_EBOOT_SHA256', self.sha):
            line, env = self.copy('CUSA00190')
        self.assertIn('the US 01.81 one OWL is made for', line)
        self.assertEqual(env['GOW3_GAME_EBOOT_SHA256'], self.sha)

    def test_no_eboot(self):
        (self.game / 'eboot.bin').unlink()
        line, env = self.copy('CUSA00002')
        self.assertEqual(env['GOW3_GAME_EBOOT_SHA256'], '')
        self.assertIn('eboot.bin unreadable', line)


if __name__ == '__main__':
    unittest.main()
