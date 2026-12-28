import sys
import unittest

import paths  # noqa: F401
sys.path.insert(0, str(paths.ROOT / 'tools'))
import commit_limit

GIB = 1 << 30


class CommitLimitTest(unittest.TestCase):
    def test_limit_holds_the_difference(self):
        state = (32 * GIB, 16 * GIB, 66 * GIB, 30 * GIB)
        self.assertEqual(commit_limit.plan_hold(22, None, 0, state), 44 * GIB)
        self.assertEqual(commit_limit.plan_hold(11, None, 5 * GIB, state), 55 * GIB)

    def test_limit_above_the_real_one_holds_nothing(self):
        state = (32 * GIB, 16 * GIB, 20 * GIB, 10 * GIB)
        self.assertEqual(commit_limit.plan_hold(22, None, 0, state), 0)

    def test_headroom_counts_what_is_already_held(self):
        state = (32 * GIB, 16 * GIB, 66 * GIB, 30 * GIB)
        self.assertEqual(commit_limit.plan_hold(None, 12, 0, state), 18 * GIB)
        # 18 GB held, free commit is now 12: asking again changes nothing.
        self.assertEqual(commit_limit.plan_hold(None, 12, 18 * GIB, (32 * GIB, 16 * GIB, 66 * GIB, 12 * GIB)), 18 * GIB)

    def test_headroom_larger_than_free_holds_nothing(self):
        state = (32 * GIB, 16 * GIB, 66 * GIB, 8 * GIB)
        self.assertEqual(commit_limit.plan_hold(None, 12, 0, state), 0)

    def test_hold_commits_what_the_limit_grew(self):
        # The page file grew 3 GB: hold commits 3 GB more; nothing more while the limit stays there.
        self.assertEqual(commit_limit.plan_extra(66 * GIB, 69 * GIB, 0, 8 * GIB, 18 * GIB), 3 * GIB)
        self.assertEqual(commit_limit.plan_extra(66 * GIB, 69 * GIB, 3 * GIB, 8 * GIB, 21 * GIB), 0)
        # It grew again: only the new part.
        self.assertEqual(commit_limit.plan_extra(66 * GIB, 71 * GIB, 3 * GIB, 8 * GIB, 21 * GIB), 2 * GIB)

    def test_hold_stops_at_its_most(self):
        self.assertEqual(commit_limit.plan_extra(66 * GIB, 80 * GIB, 6 * GIB, 8 * GIB, 24 * GIB), 2 * GIB)
        self.assertEqual(commit_limit.plan_extra(66 * GIB, 80 * GIB, 8 * GIB, 8 * GIB, 26 * GIB), 0)

    def test_hold_gives_back_when_the_limit_shrinks(self):
        # The page file went back to where it was: what hold added is given back.
        self.assertEqual(commit_limit.plan_extra(66 * GIB, 66 * GIB, 3 * GIB, 8 * GIB, 21 * GIB), -3 * GIB)
        # A page file that had grown before the start shrinks 2 GB: 2 GB of the first hold goes.
        self.assertEqual(commit_limit.plan_extra(66 * GIB, 64 * GIB, 0, 8 * GIB, 18 * GIB), -2 * GIB)
        self.assertEqual(commit_limit.plan_extra(66 * GIB, 64 * GIB, -2 * GIB, 8 * GIB, 16 * GIB), 0)
        # Never more than it holds.
        self.assertEqual(commit_limit.plan_extra(66 * GIB, 60 * GIB, 0, 8 * GIB, 1 * GIB), -1 * GIB)

    def test_hold_is_an_option_and_the_log_says_how_firm_the_limit_was(self):
        text = (paths.ROOT / 'tools' / 'commit_limit.py').read_text(encoding='utf-8')
        self.assertIn("'--hold'", text)
        self.assertIn("'--hold-max-gb'", text)
        self.assertIn('the emulated limit was', text)
        self.assertIn('MEM_RELEASE', text)

    @unittest.skipUnless(sys.platform == 'win32', 'Windows only')
    def test_report_runs(self):
        self.assertEqual(commit_limit.main(['--report']), 0)


if __name__ == '__main__':
    unittest.main()
