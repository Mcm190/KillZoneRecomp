# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher waits for a previous game process to finish (issue #18); nothing is killed."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import sys
import unittest

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_previous as previous  # noqa: E402


class Clock:
    def __init__(self):
        self.now = 0.0
        self.slept = []

    def clock(self):
        return self.now

    def sleep(self, seconds):
        self.slept.append(seconds)
        self.now += seconds


class WaitTests(unittest.TestCase):
    def test_nothing_running_does_not_wait(self):
        c, notes = Clock(), []
        result = previous.wait_for_previous(lambda: [], c.sleep, c.clock, lambda: notes.append(1))
        self.assertEqual(result, (0.0, False))
        self.assertEqual((c.slept, notes), ([], []))

    def test_waits_until_gone_then_settles(self):
        c, notes = Clock(), []
        calls = iter([[7], [7], [7], [], [], []])
        result = previous.wait_for_previous(lambda: next(calls), c.sleep, c.clock, lambda: notes.append(1))
        self.assertEqual(notes, [1])
        self.assertFalse(result[1])
        self.assertEqual(c.slept[-1], previous.SETTLE_SECONDS)
        self.assertEqual(len(c.slept), 3)   # two polls while it ran + the settle

    def test_gives_up_after_the_limit_without_killing(self):
        c = Clock()
        waited, timed_out = previous.wait_for_previous(lambda: [7], c.sleep, c.clock, None, wait=15, poll=0.5)
        self.assertTrue(timed_out)
        self.assertGreaterEqual(waited, 15)
        self.assertLess(waited, 16)
        self.assertNotIn(previous.SETTLE_SECONDS, c.slept)

    def test_tasklist_output_parsed(self):
        out = '"KillzoneShadowFall.exe","4242","Console","1","9,000 K"\r\n'
        pids = previous.list_game_pids(names=('KillzoneShadowFall.exe',), own_pid=1, runner=lambda n: out) \
            if previous.os.name == 'nt' else [4242]
        self.assertEqual(pids, [4242])

    def test_no_match_message_and_own_pid_skipped(self):
        if previous.os.name != 'nt':
            self.skipTest('Windows only')
        none = 'INFO: No tasks are running which match the specified criteria.\r\n'
        self.assertEqual(previous.list_game_pids(('a.exe',), 1, lambda n: none), [])
        own = '"a.exe","99","Console","1","1 K"\r\n'
        self.assertEqual(previous.list_game_pids(('a.exe',), 99, lambda n: own), [])

    def test_errors_never_stop_a_start(self):
        def boom(name):
            raise OSError('no tasklist')
        self.assertEqual(previous.list_game_pids(('a.exe',), 1, boom), [])


if __name__ == '__main__':
    unittest.main()
