import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), '..', 'tools'))
import coverage_gate  # noqa: E402

CHAPTER_LOG = """Shader warm-up seed: wrote 9000 programs and 12000 of 12100 pipelines in 50.0 s
12 draws/frame
Shaders: 0 draws skipped while compiling (live targets), 9 waits for a compile (900 ms in all, worst 300 ms, 1 jobs run while waiting)
400 draws/frame
FPS log: 60.0 FPS, frame 16.67 ms avg, 17.00 ms 99th percentile, 60 frames
Shaders: 3 draws skipped while compiling (live targets), 4 waits for a compile (120 ms in all, worst 50 ms, 1 jobs run while waiting)
FPS log: 59.0 FPS, frame 16.9 ms avg, 20.0 ms 99th percentile, 59 frames
Shaders: 0 draws skipped while compiling (live targets), 1 waits for a compile (30 ms in all, worst 30 ms, 0 jobs run while waiting)
"""
RUNS = ("tag\tlevel\tkeys_start\tkeys_level\tkeys_after_wait\tkeys_after_stay\tstay_s\tkeys_after_combat\tcombat_s"
        "\tcombat_steps\tseeded\talive\n"
        "ch2-0\tthe_wall\t0\t12050\t12060\t12070\t115\t12090\t60\t100\t12000\tTrue\n"
        "ch3-0\tthe_cassandra\t0\t0\t0\t0\t0\t0\t0\t0\t0\tFalse\n")
TILES = ("tile\tmap\tnew_keys_in_play\tkeys_before_spawn\tminutes\tresult\tcombat\tplay_s\n"
         "6\tmp_06\t7\t12010\t2\tok\t0\t120\n"
         "11\tmp_dlc_01\t0\t0\t2\tskipped\t0\t0\n")


class GateTests(unittest.TestCase):
    def folder(self, files):
        d = tempfile.mkdtemp()
        for name, text in files.items():
            with open(os.path.join(d, name), 'w', encoding='utf-8', newline='\n') as f:
                f.write(text)
        return d

    def test_window_starts_at_the_level(self):
        w = coverage_gate.play_window(CHAPTER_LOG.splitlines())
        # The menu's wait (900 ms) is before the first level frame: not counted.
        self.assertEqual((w['waits'], w['wait_ms'], w['worst_ms'], w['skipped'], w['play_s']), (5, 150, 50, 3, 2))
        self.assertEqual(w['seeded'], 12000)

    def test_play_seconds_from_frames(self):
        # FPS lines come every few seconds: 300 frames at 16.67 ms is 5 s, not 1.
        lines = ['400 draws/frame'] + ['FPS log: 60.0 FPS, frame 16.67 ms avg, 16.77 ms 99th percentile, 300 frames'] * 24
        self.assertEqual(coverage_gate.play_window(lines)['play_s'], 120)

    def test_campaign_window_starts_after_the_level_file(self):
        # The campaign menu draws 150+ as well; its wait is not play.
        lines = ['400 draws/frame',
                 'Shaders: 0 draws skipped while compiling (live targets), 7 waits for a compile (70 ms in all, worst 10 ms, 1 jobs run while waiting)',
                 'File: levels.single_player.sp_02 opened', '3 draws/frame', '500 draws/frame',
                 'Shaders: 0 draws skipped while compiling (live targets), 2 waits for a compile (20 ms in all, worst 12 ms, 1 jobs run while waiting)']
        self.assertEqual(coverage_gate.play_window(lines)['waits'], 2)

    def test_no_level_no_play(self):
        w = coverage_gate.play_window(['12 draws/frame', 'FPS log: 60.0 FPS, frame 16.67 ms avg, 17.00 ms 99th '
                                       'percentile, 60 frames'])
        self.assertEqual((w['play_s'], w['waits']), (0, 0))

    def test_chapter_and_tile_rows_and_total(self):
        d = self.folder({'runs.tsv': RUNS, 'ch2-0.game.log': CHAPTER_LOG, 'tiles.tsv': TILES,
                         'tile6.game.log': CHAPTER_LOG})
        rows = coverage_gate.collect(d)
        self.assertEqual([r['source'] for r in rows], ['ch2-0', 'tile6'])  # dead run and skipped tile left out
        ch = rows[0]
        self.assertEqual((ch['place'], ch['compiles'], ch['before_play']), ('the_wall', 40, 50))
        self.assertEqual((ch['play_min'], ch['waits'], ch['waited_s']), (0.0, 5, 0.15))
        tile = rows[1]
        self.assertEqual((tile['place'], tile['compiles'], tile['before_play']), ('mp_06', 7, 10))
        t = coverage_gate.total(rows)
        self.assertEqual((t['compiles'], t['waits'], t['worst_ms'], t['place']), (47, 10, 50, '2 runs'))
        self.assertEqual(tile['play_s'], 120)  # the sweep's own play seconds from the spawn page
        self.assertEqual((t['play_s'], t['per_min']), (122, round(47 / (122 / 60.0), 1)))  # from seconds, not rounded minutes

    def test_per_minute(self):
        w = dict(play_s=120, waits=2, wait_ms=500, worst_ms=300, skipped=0, seeded=0)
        r = coverage_gate.row('ch1-0', 'x', w, 30, 0)
        self.assertEqual((r['play_min'], r['per_min'], r['waited_s']), (2.0, 15.0, 0.5))
        self.assertIsNone(coverage_gate.row('ch1-0', 'x', dict(w, play_s=0), 3, 0)['per_min'])

    def test_main_writes_tsv_and_fails_on_nothing(self):
        d = self.folder({'runs.tsv': RUNS, 'ch2-0.game.log': CHAPTER_LOG})
        out = os.path.join(d, 'gate.tsv')
        self.assertEqual(coverage_gate.main([d, '--tsv', out]), 0)
        with open(out, encoding='utf-8') as f:
            lines = f.read().splitlines()
        self.assertEqual(lines[0].split('\t')[:4], ['source', 'place', 'play_min', 'compiles'])
        self.assertTrue(lines[-1].startswith('all\t1 runs'))
        self.assertEqual(coverage_gate.main([self.folder({})]), 1)


if __name__ == '__main__':
    unittest.main()
