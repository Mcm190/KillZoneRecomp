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
        self.assertIn('the game itself at 30: low for frame generation', text)
        self.assertNotIn('low for', fps.advice(Core(self.logs(line.replace('game=30', 'game=40')))))
        self.assertIn('G-Sync', text)
        plain = fps.advice(Core(self.logs(LINE)))
        self.assertNotIn('G-Sync', plain)
        self.assertNotIn('itself', plain)

    def test_steady_limit_on_a_vrr_screen(self):
        line = ('Pacing advice: the game reaches about 119 of the 138 shown frames a second its limit allows, so '
                'its frame times vary; its typical frame fits a limit of 120 shown frames (the game itself at 60), '
                'which would be steadier. The saved limit is unchanged. [avg=119 limit=138 hz=144 suggest=120 '
                'game=60 vrr=2]\n')
        self.assertEqual(fps.last_advice(self.logs(line)), (119, 138, 144, 120, 60, 2))
        text = fps.advice(Core(self.logs(line)))
        self.assertIn('119 of the 138', text)
        self.assertIn('120 (the game itself at 60)', text)
        self.assertIn('not changed', text)
        self.assertNotIn('VSync', text)
        self.assertNotIn('G-Sync', text)

    def test_spanish_has_every_advice_text(self):
        for key in ('fps_advice', 'fps_advice_game', 'fps_advice_game_low', 'fps_advice_vrr', 'fps_advice_steady'):
            self.assertNotEqual(fps.tr('es', key, avg=1, limit=2, hz=3, suggest=4, game='', vrr=''),
                                fps.tr('en', key, avg=1, limit=2, hz=3, suggest=4, game='', vrr=''), key)


if __name__ == '__main__':
    unittest.main()
