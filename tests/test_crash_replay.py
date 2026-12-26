"""Crash replay (B45): the launcher records each run's controller input (numbers only), keeps the last 5, and the
support file takes the newest recording only when the player adds it."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import re
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as launcher  # noqa: E402
import kzsf_support as sf  # noqa: E402
from test_support_file import Base, fake_health, run, zip_texts  # noqa: E402

RECORDING = ('# OWL pad recording: ms buttons lx ly rx ry l2 r2 (buttons and sticks only)\n'
             '0 4294967295 128 128 128 128 0 0\n20 0 131 128 128 128 0 0\n40 16384 131 128 128 128 0 0\n')


class Settings(unittest.TestCase):
    def test_recording_is_on_by_default_and_has_words(self):
        self.assertIs(launcher.LAUNCHER_DEFAULTS['pad_record'], True)
        for lang in ('en', 'es'):
            self.assertTrue(launcher.TEXTS[lang]['pad_record'] and launcher.TEXTS[lang]['pad_record_help'])
        self.assertNotEqual(launcher.TEXTS['en']['pad_record'], launcher.TEXTS['es']['pad_record'])
        web = (ROOT / 'launcher' / 'kzsf_web.py').read_text(encoding='utf-8')
        self.assertIn("toggle('pad_record', 'pad_record', 'pad_record_help')", web)

    def test_the_help_says_numbers_only_and_never_sent(self):
        text = launcher.TEXTS['en']['pad_record_help'].lower()
        self.assertIn('numbers only', text)
        self.assertIn('never sent', text)


class Pruning(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.logs = self.root / 'logs'
        patcher = mock.patch.object(launcher, 'LOGS_DIR', self.logs)
        patcher.start()
        self.addCleanup(patcher.stop)

    def make_runs(self, count):
        for i in range(count):
            folder = self.logs / f'2026-12-{i + 1:02d}_10-00-00'
            folder.mkdir(parents=True)
            (folder / 'game.log').write_text('log\n')
            (folder / launcher.PAD_RECORDING).write_bytes(RECORDING.encode())

    def test_keeps_the_newest_five_and_never_deletes_a_log(self):
        self.make_runs(8)
        launcher.prune_pad_recordings(5)
        have = sorted(p.parent.name for p in self.logs.glob('*/' + launcher.PAD_RECORDING))
        self.assertEqual(have, [f'2026-12-{i:02d}_10-00-00' for i in range(4, 9)])
        self.assertEqual(len(list(self.logs.glob('*/game.log'))), 8)

    def test_before_a_start_room_is_made_for_the_new_run(self):
        self.make_runs(5)
        launcher.prune_pad_recordings(launcher.KEEP_PAD_RECORDINGS - 1)
        self.assertEqual(len(list(self.logs.glob('*/' + launcher.PAD_RECORDING))), 4)

    def test_runs_without_a_recording_do_not_count(self):
        self.make_runs(6)
        (self.logs / '2026-12-09_10-00-00').mkdir()
        launcher.prune_pad_recordings(5)
        self.assertEqual(len(list(self.logs.glob('*/' + launcher.PAD_RECORDING))), 5)

    def test_no_logs_folder(self):
        launcher.prune_pad_recordings(5)  # nothing there: no error


class SupportFile(Base):
    def test_not_in_by_default(self):
        folder = run(self.core, '2026-12-02_10-00-00')
        (folder / sf.PAD_NAME).write_bytes(RECORDING.encode())
        bundle = self.build()
        self.assertNotIn(sf.PAD_NAME, [e.name for e in bundle.entries])
        shown = sf.view(self.core, bundle)['pad']
        self.assertTrue(shown['available'] and not shown['on'])
        self.assertEqual(shown['run'], '2026-12-02_10-00-00')

    def test_nothing_offered_without_a_recording(self):
        run(self.core, '2026-12-02_10-00-00')
        session = sf.Session(self.core, fake_health)
        self.assertFalse(session.prepare({}, {})['pad']['available'])

    def test_added_by_the_player_it_is_in_the_preview_and_the_zip_unchanged(self):
        old = run(self.core, '2026-12-01_10-00-00')
        (old / sf.PAD_NAME).write_text('# old\n0 0 128 128 128 128 0 0\n')
        new = run(self.core, '2026-12-02_10-00-00')
        (new / sf.PAD_NAME).write_bytes(RECORDING.encode())
        session = sf.Session(self.core, fake_health)
        before = session.prepare({}, {})
        self.assertFalse(before['pad']['on'])
        shown = session.set_pad(True, {}, {})
        self.assertTrue(shown['pad']['on'])
        self.assertIn(sf.PAD_NAME, [f['name'] for f in shown['files']])
        preview = session.preview_folder() / sf.PAD_NAME
        self.assertEqual(preview.read_bytes().decode('utf-8'), RECORDING)   # the newest run's, byte for byte
        path, _ = session.create({}, {}, Path(self.tmp))
        texts = zip_texts(path)
        self.assertEqual(texts[sf.PAD_NAME], RECORDING)
        self.assertIn(sf.PAD_NAME, texts['MANIFEST.txt'])
        # ... and the player can take it out again.
        self.assertFalse(session.set_pad(False, {}, {})['pad']['on'])
        self.assertFalse((session.preview_folder() / sf.PAD_NAME).exists())

    def test_choice_survives_a_rebuild(self):
        folder = run(self.core, '2026-12-02_10-00-00')
        (folder / sf.PAD_NAME).write_bytes(RECORDING.encode())
        session = sf.Session(self.core, fake_health)
        session.prepare({}, {})
        session.set_pad(True, {}, {})
        session.bundle.built -= sf.PREPARED_SECONDS + 5   # the preview went stale
        path, _ = session.create({}, {}, Path(self.tmp))
        self.assertIn(sf.PAD_NAME, zip_texts(path))

    def test_numbers_only_survive_redaction(self):
        folder = run(self.core, '2026-12-02_10-00-00')
        (folder / sf.PAD_NAME).write_bytes(RECORDING.encode())
        entry = sf.collect_pad(self.core)
        self.assertEqual(entry.text, RECORDING)
        self.assertTrue(all(re.fullmatch(r'[0-9 ]+', line) for line in entry.text.splitlines() if line[0] != '#'))

    def test_page_hooks(self):
        js = (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8')
        self.assertIn('support_pad', js)
        web = (ROOT / 'launcher' / 'kzsf_web.py').read_text(encoding='utf-8')
        self.assertIn('def support_pad', web)
        self.assertEqual(set(sf.TEXTS['en']), set(sf.TEXTS['es']))


if __name__ == '__main__':
    unittest.main()
