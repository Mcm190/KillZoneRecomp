from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_fps as fps  # noqa: E402

LINE = ('Pacing advice: the game shows about 87 frames a second under the limit of 116 on this 120 Hz screen '
        'with VSync, so frames wait. The saved limit is unchanged. [avg=87 limit=116 hz=120 suggest=60]\n')


class Core:
    LANG = 'en'

    def __init__(self, logs):
        self.LOGS_DIR = logs


class PacingAdviceTests(unittest.TestCase):
    """The launcher's one line from the game's "Pacing advice:" (driver.cpp, OWL 1.4 B12)."""

    def logs(self, text):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        run = Path(tmp.name) / '2026-12-26_21-00-00'
        run.mkdir()
        (run / 'game.log').write_text(text, encoding='utf-8')
        return Path(tmp.name)

    def test_reads_the_last_advice(self):
        logs = self.logs('x\n' + LINE.replace('suggest=60', 'suggest=72') + 'y\n' + LINE)
        self.assertEqual(fps.last_advice(logs), (87, 116, 120, 60, 0, 0))

    def test_none_without_advice_or_logs(self):
        self.assertIsNone(fps.last_advice(self.logs('Pacing: nothing\n')))
        self.assertIsNone(fps.last_advice(Path(tempfile.gettempdir()) / 'no-such-owl-logs'))

    def test_sentence_says_the_saved_limit_stays(self):
        text = fps.advice(Core(self.logs(LINE)))
        self.assertIn('87', text)
        self.assertIn('60', text)
        self.assertIn('not changed', text)
        self.assertIsNone(fps.advice(Core(self.logs('nothing\n'))))

    def test_frame_generation_and_vrr_clauses(self):
        line = LINE.replace('suggest=60]', 'suggest=60 game=30 vrr=1]')
        self.assertEqual(fps.last_advice(self.logs(line)), (87, 116, 120, 60, 30, 1))
        text = fps.advice(Core(self.logs(line)))
        self.assertIn('the game itself at 30', text)
        self.assertIn('G-Sync', text)
        plain = fps.advice(Core(self.logs(LINE)))
        self.assertNotIn('G-Sync', plain)
        self.assertNotIn('itself', plain)


if __name__ == '__main__':
    unittest.main()
