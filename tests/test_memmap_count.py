"""tools/memmap.py --count-bytes: how often a blob is in another process's memory (RAM5: the driver's 2 MiB
dictionary, held once per restored pipeline)."""
import os
import subprocess
import sys
import unittest

from paths import ROOT  # noqa: F401  (the no-window guard for the programs this starts)

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, '..', 'tools', 'memmap.py')

CHILD = r"""
import os, sys
# The pattern comes with every bit turned over and is written byte by byte, so the only whole copies in this
# process are the ones in the blocks.
masked = bytes.fromhex(sys.argv[1])
copies = int(sys.argv[2])
blocks = [bytearray(os.urandom(1 << 16) * 16) for _ in range(copies)]
for i, b in enumerate(blocks):
    for j, v in enumerate(masked):
        b[4096 + i + j] = v ^ 0xFF
big = bytearray(b'\x01') * (40 << 20)
print('ready', flush=True)
sys.stdin.readline()
"""


@unittest.skipUnless(os.name == 'nt', 'reads a Windows process')
class CountBytes(unittest.TestCase):
    def test_counts_the_copies_in_another_process(self):
        pattern = os.urandom(24)
        masked = bytes(v ^ 0xFF for v in pattern)
        child = subprocess.Popen([sys.executable, '-I', '-c', CHILD, masked.hex(), '7'], stdin=subprocess.PIPE,
                                 stdout=subprocess.PIPE, text=True)
        try:
            self.assertEqual(child.stdout.readline().strip(), 'ready')
            # Two patterns in one pass: the one that is there 7 times, a part of it (as often), and one that is
            # nowhere (the tool's own arguments are in its own process, not the child's).
            other = os.urandom(24).hex()
            part = pattern[3:11].hex()
            out = subprocess.run([sys.executable, '-I', TOOL, '--pid', str(child.pid), '--top', '1', '--count-bytes',
                                  pattern.hex(), part, other], capture_output=True, text=True, timeout=120).stdout
            line = [l for l in out.splitlines() if l.startswith('bytes ')]
            self.assertEqual(len(line), 3, out)
            self.assertIn(f'bytes {pattern.hex()}: 7 copies', line[0])
            self.assertIn(f'bytes {part}: 7 copies', line[1])
            self.assertIn(f'bytes {other}: 0 copies', line[2])
        finally:
            child.stdin.close()
            child.wait(timeout=30)


if __name__ == '__main__':
    unittest.main()
