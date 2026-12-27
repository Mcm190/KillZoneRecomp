"""No test may open a window: the guard in no_windows.py, and a scan of the test files."""
from paths import ROOT  # noqa: F401  (installs the guard)
import os
import re
import subprocess
import tempfile
import unittest
import webbrowser
from pathlib import Path
from unittest import mock

import no_windows  # noqa: E402

TESTS = Path(__file__).resolve().parent
LAUNCHES = re.compile(r'\bsubprocess\b|\bstartfile\b|\bwebbrowser\b|ShellExecute|\bos\.system\b')
OPENS = re.compile(r'os\.startfile\s*\(|ShellExecute|/c\W+start\b', re.I)


class GuardTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def test_installed(self):
        self.assertTrue(getattr(subprocess.Popen.__init__, 'no_windows', False))
        self.assertRaises(no_windows.WindowRefused, webbrowser.open, 'https://example.com')
        if hasattr(os, 'startfile'):
            self.assertRaises(no_windows.WindowRefused, os.startfile, str(self.root))

    def test_without_start_drops_crlf_start_lines(self):
        # The generated scripts end lines with CRLF; read_text turns them into LF, so a split on CRLF kept the
        # start line and the test started the fake launcher (the 16-bit dialog on the screen).
        script = self.root / 'apply_update.cmd'
        script.write_bytes(b'@echo off\r\n:restart\r\ncd /d "C:\\x"\r\nstart "" "C:\\x\\L.exe"\r\n  START x\r\nendlocal\r\n')
        quiet = no_windows.without_start(script)
        self.assertEqual(quiet.name, 'test-apply_update.cmd')
        lines = quiet.read_bytes().decode('utf-8').split('\r\n')
        self.assertEqual(lines, ['@echo off', ':restart', 'cd /d "C:\\x"', 'rem start "" "C:\\x\\L.exe"',
                                 'rem   START x', 'endlocal', ''])
        self.assertEqual(no_windows.script_problem(quiet), '')
        self.assertIn('start line', no_windows.script_problem(script))

    def test_refuses_cmd_start_and_scripts_with_start(self):
        script = self.root / 'go_back.cmd'
        script.write_text('@echo off\r\nstart "" "C:\\x\\L.exe"\r\n', encoding='utf-8')
        self.assertIn('start line', no_windows.problem(['cmd.exe', '/c', str(script)]))
        self.assertIn('start line', no_windows.problem(f'cmd /c "{script}"'))
        self.assertIn('opens a window', no_windows.problem(['cmd', '/c', 'start', '', 'x.exe']))
        self.assertEqual(no_windows.problem(['cmd', '/c', 'mklink', '/J', 'a', 'b']), '')
        self.assertEqual(no_windows.problem(['git', 'ls-files']), '')

    @unittest.skipUnless(os.name == 'nt', 'only Windows shows the 16-bit dialog')
    def test_refuses_a_fake_exe(self):
        fake = self.root / 'Killzone Shadow Fall OWL.exe'
        fake.write_bytes(b'new launcher')
        self.assertIn('not a program', no_windows.problem([str(fake)]))
        script = self.root / 'run.cmd'
        script.write_text(f'"{fake}" --play\r\n', encoding='utf-8')
        self.assertIn('not a program', no_windows.problem(['cmd.exe', '/c', str(script)]))
        real = Path(os.environ.get('SystemRoot', r'C:\Windows')) / 'System32' / 'whoami.exe'
        self.assertEqual(no_windows.problem([str(real)]), '')

    def test_popen_refuses_before_starting_anything(self):
        script = self.root / 'apply_update.cmd'
        script.write_text('start "" "x.exe"\r\n', encoding='utf-8')
        with mock.patch.object(subprocess.Popen.__init__, 'real', return_value=None) as real:
            with self.assertRaises(no_windows.WindowRefused):
                subprocess.Popen(['cmd.exe', '/c', str(script)])
            real.assert_not_called()

    @unittest.skipUnless(os.name == 'nt', 'console windows are a Windows matter')
    def test_popen_adds_no_window(self):
        with mock.patch.object(subprocess.Popen.__init__, 'real', return_value=None) as real:
            subprocess.Popen(['ping', '-n', '1', '127.0.0.1'])
            subprocess.Popen(['ping'], creationflags=no_windows.CREATE_NEW_CONSOLE)
        self.assertTrue(real.call_args_list[0].kwargs['creationflags'] & no_windows.CREATE_NO_WINDOW)
        self.assertEqual(real.call_args_list[1].kwargs['creationflags'], no_windows.CREATE_NEW_CONSOLE)


class ScanTests(unittest.TestCase):
    def test_every_test_that_runs_programs_has_the_guard(self):
        missing = [p.name for p in sorted(TESTS.glob('test_*.py'))  # run_*_test.py are build.sh's peers, not tests
                   if LAUNCHES.search(p.read_text(encoding='utf-8'))
                   and not re.search(r'^\s*(from paths import|import paths\b)', p.read_text(encoding='utf-8'), re.M)]
        self.assertEqual(missing, [], 'these run programs without importing paths (the no-window guard)')

    def test_no_test_opens_a_window_on_purpose(self):
        found = [f'{p.name}:{n}' for p in sorted(TESTS.glob('*.py')) if p.name not in ('no_windows.py', Path(__file__).name)
                 for n, line in enumerate(p.read_text(encoding='utf-8').splitlines(), 1) if OPENS.search(line)]
        self.assertEqual(found, [])


if __name__ == '__main__':
    unittest.main()
