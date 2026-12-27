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
        self.assertEqual(fps.last_advice(logs), (87, 116, 120, 60, 0, 0, 0, 0))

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
        self.assertEqual(fps.last_advice(self.logs(line)), (87, 116, 120, 60, 30, 1, 0, 0))
        text = fps.advice(Core(self.logs(line)))
        self.assertIn('the game itself at 30: low for frame generation', text)
        self.assertNotIn('low for', fps.advice(Core(self.logs(line.replace('game=30', 'game=40')))))
        self.assertIn('G-Sync', text)
        plain = fps.advice(Core(self.logs(LINE)))
        self.assertNotIn('G-Sync', plain)
        self.assertNotIn('itself', plain)

    # The game's own lines (gow3_refresh_advice.h AdviceLine; tests/test_refresh_advice.cpp pins the brackets).
    STEADY = ('Pacing advice: the game reaches about 119 of the shown frames a second that the limit of 138 allows, so '
              'its frame times vary; a steady limit around 120 shown frames (the game itself at 60) is what it holds, '
              'and would be steadier. The saved limit is unchanged. [avg=119 limit=138 hz=144 suggest=0 game=0 vrr=2 '
              'steady=120 steady_game=60]\n')
    EITHER = ('Pacing advice: the game shows about 119 frames a second, under the limit of 138. If your screen uses '
              'FreeSync or G-Sync, a steady limit around 120 shown frames (the game itself at 60) works best; on a '
              'fixed-refresh screen with VSync, a limit of 72 shown frames (refresh / 2, the game itself at 36: low '
              'for frame generation, so frame generation off at that limit answers faster) would be steadier. OWL '
              'cannot ask this graphics driver which screen it is: the launcher\'s "My screen has variable refresh" '
              'setting says it. The saved limit is unchanged. [avg=119 limit=138 hz=144 suggest=72 game=36 vrr=3 '
              'steady=120 steady_game=60]\n')

    def test_steady_limit_on_a_vrr_screen(self):
        self.assertEqual(fps.last_advice(self.logs(self.STEADY)), (119, 138, 144, 0, 0, 2, 120, 60))
        text = fps.advice(Core(self.logs(self.STEADY)))
        self.assertIn('119 of the 138', text)
        self.assertIn('around 120 (the game itself at 60)', text)
        self.assertIn('not changed', text)
        self.assertNotIn('VSync', text)
        self.assertNotIn('G-Sync', text)
        # A line without the steady fields (an earlier 1.4 build): its suggestion is the steady one.
        old = self.STEADY.replace('suggest=0 game=0 vrr=2 steady=120 steady_game=60', 'suggest=120 game=60 vrr=2')
        self.assertEqual(fps.last_advice(self.logs(old)), (119, 138, 144, 0, 0, 2, 120, 60))

    def test_unknown_screen_gets_both_hints_with_their_conditions(self):
        self.assertEqual(fps.last_advice(self.logs(self.EITHER)), (119, 138, 144, 72, 36, 3, 120, 60))
        text = fps.advice(Core(self.logs(self.EITHER)))
        self.assertIn('If your screen uses FreeSync or G-Sync, a steady limit around 120 (the game itself at 60) '
                      'works best', text)
        self.assertIn('on a fixed-refresh screen with VSync, 72 (the game itself at 36: low for frame generation', text)
        self.assertIn('"My screen has variable refresh"', text)
        self.assertIn('not changed', text)
        # Frame generation off: only the divisor, and that it does not apply with FreeSync / G-Sync.
        fixed = self.EITHER.replace('suggest=72 game=36 vrr=3 steady=120 steady_game=60',
                                    'suggest=72 game=0 vrr=3 steady=0 steady_game=0')
        text = fps.advice(Core(self.logs(fixed)))
        self.assertIn('a limit of 72 would be steadier; with FreeSync or G-Sync this does not apply', text)
        # Only the steady hint (no divisor fits).
        steady = self.EITHER.replace('suggest=72 game=36', 'suggest=0 game=0')
        text = fps.advice(Core(self.logs(steady)))
        self.assertIn('a steady limit around 120 (the game itself at 60) works best.', text)
        self.assertNotIn('fixed-refresh', text)

    def test_no_limit_names_the_refresh_rate(self):
        line = LINE.replace('limit=116', 'limit=0')
        self.assertIn('under the 120 limit', fps.advice(Core(self.logs(line))))

    def test_spanish_has_every_advice_text(self):
        values = dict(avg=1, limit=2, hz=3, suggest=4, game='', vrr='', steady=5, steady_game='', setting='x')
        for key in ('fps_advice', 'fps_advice_game', 'fps_advice_game_low', 'fps_advice_vrr', 'fps_advice_steady',
                    'fps_advice_either', 'fps_advice_either_steady', 'fps_advice_either_fixed'):
            self.assertNotEqual(fps.tr('es', key, **values), fps.tr('en', key, **values), key)
        core = Core(self.logs(self.EITHER))
        core.LANG = 'es'
        self.assertIn('"Mi pantalla tiene frecuencia variable"', fps.advice(core))


if __name__ == '__main__':
    unittest.main()
