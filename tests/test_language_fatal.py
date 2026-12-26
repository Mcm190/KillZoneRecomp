"""Issue #28 (a European CUSA00002 copy): the game stops on a language's files ("Game fatal error: could not
load the data file cache:lumps/spanish/..."). The launcher sets that language aside for the next start."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import os
import shutil
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402

SPEECH = 'assets_description.defaultsp_defaultsp_speech.core'
MESSAGE = 'could not load the data file cache:lumps/spanish/assets_description.defaultsp_defaultsp_speech.core'


class LanguageFatalTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.game = self.root / 'game'
        for name in ('english', 'spanish', 'french'):  # a European copy: all three complete
            folder = self.game / 'localcachepink/lumps' / name
            folder.mkdir(parents=True)
            (folder / SPEECH).write_bytes(b'x')
        self.logs = self.root / 'logs'
        self.settings = {'game_dir': str(self.game), 'update_dir': '', 'game_language': 'auto'}

    def run_with(self, text, name='2026-12-25_11-12-23', age=0):
        run = self.logs / name
        run.mkdir(parents=True, exist_ok=True)
        (run / 'errors.log').write_text(text, encoding='utf-8')
        if age:
            stamp = time.time() - age
            os.utime(run / 'errors.log', (stamp, stamp))
        return run

    def crash(self, **kwargs):
        return self.run_with('Fault: exception 0xc000001d at guest offset 0x61b534\n'
                             f'Game fatal error: {MESSAGE}\n', **kwargs)

    def spanish_windows(self):
        # The launcher imports ctypes on Windows only: a stand-in module, so the test also runs on Linux.
        windll = mock.MagicMock(**{'kernel32.GetUserDefaultUILanguage.return_value': 0x0c0a})
        return mock.patch.object(core, 'WINDOWS', True), mock.patch.object(
            core, 'ctypes', mock.MagicMock(windll=windll), create=True)

    def test_the_message_names_its_language(self):
        self.assertEqual(core.language_of_message(MESSAGE), 'spanish')
        self.assertEqual(core.language_of_message('cache:lumps/levels.a.core'), '')  # no language folder in it
        self.assertEqual(core.language_of_message('cache:lumps/klingon/x.core'), '')  # not a game language
        self.assertEqual(core.language_of_message(''), '')
        self.assertEqual(core.refused_language(self.crash()), 'spanish')
        self.assertEqual(core.refused_language(self.run_with('Game fatal error: out of luck\n')), '')
        self.assertEqual(core.refused_language(self.root / 'missing'), '')

    def test_the_crash_window_names_the_language(self):
        run = self.crash()
        with mock.patch.object(core, 'LANG', 'en'):
            text = core.crash_hint(run)
        self.assertIn('Español', text)
        self.assertIn('Game language', text)
        self.assertNotIn('Extract the game', text)
        # A file with no language folder keeps the old advice.
        run = self.run_with('Game fatal error: Can\'t get file length of cache:lumps/levels.a.core\n', 'b')
        with mock.patch.object(core, 'LANG', 'en'):
            self.assertIn('Extract the game', core.crash_hint(run))

    def test_the_next_start_leaves_the_refused_language_out(self):
        self.crash()
        windows, language = self.spanish_windows()
        with windows, language:
            self.assertEqual(core.game_language_id(self.settings), 3)  # Automatic follows Windows: Spanish
            self.assertEqual(core.note_language_crash(self.settings, self.logs), 'spanish')
            self.assertEqual(self.settings['bad_languages'], ['spanish'])
            self.assertEqual(core.game_language_id(self.settings), 1)  # English: the game can start
            self.assertEqual(core.note_language_crash(self.settings, self.logs), '')  # that run counted once
            self.assertEqual(self.settings['bad_languages'], ['spanish'])
            # The player picks Spanish himself (maybe after copying the game again): tried once more...
            self.settings['game_language'] = 'spanish'
            self.assertEqual(core.note_language_crash(self.settings, self.logs), '')
            self.assertEqual(core.game_language_id(self.settings), 3)
            # ...and if that run stops on it again, it is set aside again.
            self.crash_run = self.crash(name='2026-12-26_09-00-00')
            self.assertEqual(core.note_language_crash(self.settings, self.logs), 'spanish')
            self.assertEqual(core.game_language_id(self.settings), 1)

    def test_a_fresh_start_in_between_forgets_nothing_it_should_keep(self):
        self.crash()
        core.note_language_crash(self.settings, self.logs)
        self.run_with('', '2026-12-25_12-00-00')  # a later run without the error
        core.note_language_crash(self.settings, self.logs)
        self.assertEqual(self.settings['bad_languages'], ['spanish'])  # still set aside

    def test_a_changed_copy_or_choice_starts_afresh(self):
        self.crash()
        core.note_language_crash(self.settings, self.logs)
        self.run_with('', '2026-12-25_12-00-00')
        self.settings['game_dir'] = str(self.root / 'another copy')
        core.note_language_crash(self.settings, self.logs)
        self.assertEqual(self.settings['bad_languages'], [])
        self.crash(name='2026-12-26_09-00-00')  # a new stop on the new copy counts again
        core.note_language_crash(self.settings, self.logs)
        self.assertEqual(self.settings['bad_languages'], ['spanish'])

    def test_a_stop_from_before_the_upgrade_counts_at_the_first_start(self):
        self.crash()  # OWL 1.3's run; this launcher has kept nothing yet (no bad_languages_for)
        self.assertEqual(core.note_language_crash(self.settings, self.logs), 'spanish')
        self.assertEqual(self.settings['bad_languages'], ['spanish'])

    def test_an_old_refusal_does_not_count(self):
        self.crash(age=30 * 86400)
        self.assertEqual(core.note_language_crash(self.settings, self.logs), 'spanish')
        self.assertEqual(self.settings['bad_languages'], [])

    def test_the_only_language_is_kept(self):
        shutil.rmtree(self.game / 'localcachepink/lumps/english')
        shutil.rmtree(self.game / 'localcachepink/lumps/french')
        self.settings['bad_languages'] = ['spanish']
        self.assertEqual(core.game_language_id(self.settings), 3)  # nothing else to use

    def test_no_logs_no_error(self):
        self.assertEqual(core.note_language_crash(self.settings, self.root / 'nothing'), '')
        self.assertEqual(self.settings['bad_languages'], [])

    def test_a_hand_edited_list_is_ignored(self):
        self.assertNotIn('bad_languages', core.launcher_types({'bad_languages': 'spanish'}))
        self.assertNotIn('bad_languages', core.launcher_types({'bad_languages': [3]}))
        self.assertEqual(core.launcher_types({'bad_languages': ['spanish']})['bad_languages'], ['spanish'])


if __name__ == '__main__':
    unittest.main()
