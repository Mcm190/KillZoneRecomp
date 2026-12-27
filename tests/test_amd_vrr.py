from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_amdvrr as amd  # noqa: E402
import kzsf_launcher as core  # noqa: E402

WINDOWS = sys.platform == 'win32'


def find_clang():
    found = shutil.which('clang')
    if found:
        return found
    guess = Path(os.environ.get('MSYS2_ROOT', r'C:\msys64')) / 'clang64' / 'bin' / 'clang.exe'
    return str(guess) if guess.exists() else None


class AnswerTests(unittest.TestCase):
    """What the helper's counts mean for the game (GOW3_VRR_AMD) and the words for the logs."""

    def test_answers(self):
        self.assertEqual(amd.answer_of({'displays': 1, 'supported': 1, 'enabled': 1})[0], 'enabled')
        self.assertEqual(amd.answer_of({'displays': 2, 'supported': 2, 'enabled': 2})[0], 'enabled')
        self.assertEqual(amd.answer_of({'displays': 1, 'supported': 1, 'enabled': 0})[0], 'capable')
        self.assertEqual(amd.answer_of({'displays': 1, 'supported': 0, 'enabled': 0})[0], 'off')

    def test_displays_that_differ_give_no_answer(self):
        # The library does not say which display is the game's, so a mixed answer is no answer.
        for result in ({'displays': 2, 'supported': 2, 'enabled': 1}, {'displays': 2, 'supported': 1, 'enabled': 1},
                       {'displays': 2, 'supported': 1, 'enabled': 0}):
            answer, why = amd.answer_of(result)
            self.assertIsNone(answer, result)
            self.assertIn('differ', why)

    def test_no_answer_from_nonsense(self):
        for result in (None, [], {}, {'error': 'x'}, {'displays': 0, 'supported': 0, 'enabled': 0},
                       {'displays': 1, 'supported': 2, 'enabled': 0}, {'displays': 1, 'supported': 1, 'enabled': 2},
                       {'displays': 'one', 'supported': 1, 'enabled': 1}, {'displays': -1, 'supported': 0, 'enabled': 0}):
            self.assertIsNone(amd.answer_of(result)[0], result)

    def test_enabled_is_never_called_active(self):
        self.assertEqual(amd.TEXTS['enabled'], 'AMD: enabled (not proven active)')
        self.assertEqual(set(amd.TEXTS), {'enabled', 'capable', 'off'})  # what gow3_vrr.h FromAmdText reads

    def test_only_radeon_cards(self):
        self.assertTrue(amd.is_amd('AMD Radeon RX 9070 XT'))
        self.assertTrue(amd.is_amd('Radeon RX 6600'))
        self.assertFalse(amd.is_amd('NVIDIA GeForce RTX 4090'))
        self.assertFalse(amd.is_amd('Intel(R) Arc(TM) A770'))
        self.assertFalse(amd.is_amd(''))


class SwitchTests(unittest.TestCase):
    """Off by default; when it asks; what it never overrides."""

    def setUp(self):
        amd._asked.clear()
        self.addCleanup(amd._asked.clear)
        self.card = mock.patch.object(core, 'graphics_card', lambda: ('AMD Radeon RX 9070 XT', 16000))
        self.card.start()
        self.addCleanup(self.card.stop)
        windows = mock.patch.object(core, 'WINDOWS', True)
        windows.start()
        self.addCleanup(windows.stop)

    def ask(self, settings, graphics, env=None, result=('enabled', 'AMD: enabled (not proven active); test')):
        env = {} if env is None else env
        with mock.patch.object(amd, 'run_probe', return_value=result) as probe:
            line = amd.environment(core, settings, graphics, env)
        return line, env, probe.call_count

    def test_off_by_default(self):
        self.assertIs(core.LAUNCHER_DEFAULTS['amd_vrr_probe'], False)
        line, env, calls = self.ask(dict(core.LAUNCHER_DEFAULTS), {'vrr_screen': 'auto'})
        self.assertIsNone(line)
        self.assertEqual(calls, 0)
        self.assertNotIn('GOW3_VRR_AMD', env)

    def test_switched_on_it_asks_once_and_tells_the_game(self):
        line, env, calls = self.ask({'amd_vrr_probe': True}, {'vrr_screen': 'auto'})
        self.assertEqual(calls, 1)
        self.assertEqual(env['GOW3_VRR_AMD'], 'enabled')
        self.assertEqual(line, 'Variable refresh: AMD: enabled (not proven active); test')
        # The next start in the same launcher session reuses the answer.
        line, env, calls = self.ask({'amd_vrr_probe': True}, {'vrr_screen': 'auto'})
        self.assertEqual(calls, 0)
        self.assertEqual(env['GOW3_VRR_AMD'], 'enabled')

    def test_the_environment_switch(self):
        _, env, calls = self.ask({}, {'vrr_screen': 'auto'}, {'KZSF_AMD_VRR_PROBE': '1'})
        self.assertEqual(calls, 1)
        self.assertEqual(env['GOW3_VRR_AMD'], 'enabled')

    def test_no_answer_sets_nothing_and_says_why(self):
        line, env, _ = self.ask({'amd_vrr_probe': True}, {'vrr_screen': 'auto'}, result=(None, 'no answer (timed out)'))
        self.assertNotIn('GOW3_VRR_AMD', env)
        self.assertEqual(line, 'Variable refresh: no answer (timed out)')

    def test_never_asks_when_the_player_answered_or_the_card_is_not_amd(self):
        for graphics in ({'vrr_screen': 'yes'}, {'vrr_screen': 'no'}):
            self.assertEqual(self.ask({'amd_vrr_probe': True}, graphics)[2], 0)
        self.assertEqual(self.ask({'amd_vrr_probe': True}, {'vrr_screen': 'auto'}, {'GOW3_VRR': 'off'})[2], 0)
        with mock.patch.object(core, 'graphics_card', lambda: ('NVIDIA GeForce RTX 4090', 24000)):
            self.assertEqual(self.ask({'amd_vrr_probe': True}, {'vrr_screen': 'auto'})[2], 0)
        with mock.patch.object(core, 'WINDOWS', False):
            self.assertEqual(self.ask({'amd_vrr_probe': True}, {'vrr_screen': 'auto'})[2], 0)

    def test_a_stale_answer_in_the_environment_is_dropped(self):
        _, env, _ = self.ask({}, {'vrr_screen': 'auto'}, {'GOW3_VRR_AMD': 'enabled'})
        self.assertNotIn('GOW3_VRR_AMD', env)

    def test_a_failing_card_query_does_not_stop_the_start(self):
        def broken():
            raise OSError('no registry')
        with mock.patch.object(core, 'graphics_card', broken):
            self.assertIsNone(self.ask({'amd_vrr_probe': True}, {'vrr_screen': 'auto'})[0])


@unittest.skipUnless(WINDOWS, 'the Radeon driver library is a Windows library')
class HelperProcessTests(unittest.TestCase):
    """The helper process against a stand-in library with the public ADLX table layout (tests/fake_adlx.c).
    This proves the helper's own plumbing and that it only makes the read-only calls. It does NOT prove the
    real amdadlx64.dll: that needs a Radeon under Windows."""

    @classmethod
    def setUpClass(cls):
        clang = find_clang()
        if not clang:
            raise unittest.SkipTest('clang not found')
        cls.root = Path(tempfile.mkdtemp())
        cls.library = cls.root / 'fake_adlx.dll'
        env = dict(os.environ)
        env['PATH'] = f'{Path(clang).parent}{os.pathsep}{env.get("PATH", "")}'
        done = subprocess.run([clang, '-shared', '-O1', '-o', str(cls.library), str(ROOT / 'tests' / 'fake_adlx.c')],
                              capture_output=True, text=True, env=env)
        if done.returncode != 0:
            shutil.rmtree(cls.root, True)
            raise unittest.SkipTest('the stand-in library did not build: ' + done.stderr[-300:])

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.root, True)

    def run_helper(self, mode, timeout=20.0):
        log = self.root / f'calls-{time.monotonic_ns()}.txt'
        code = ('import sys; sys.path.insert(0, sys.argv[1]); import kzsf_amdvrr; '
                'sys.exit(kzsf_amdvrr.probe_main([sys.argv[3]], library=sys.argv[2]))')
        command = [sys.executable, '-c', code, str(ROOT / 'launcher'), str(self.library)]
        with mock.patch.dict('os.environ', {'FAKE_ADLX': mode, 'FAKE_ADLX_LOG': str(log)}):
            started = time.monotonic()
            answer, text = amd.run_probe(core, timeout=timeout, command=command)
            seconds = time.monotonic() - started
        calls = log.read_text(encoding='utf-8').split('\n') if log.exists() else []
        return answer, text, [c for c in calls if c], seconds

    def test_one_display_with_freesync_on(self):
        answer, text, calls, _ = self.run_helper('11')
        self.assertEqual(answer, 'enabled')
        self.assertIn('AMD: enabled (not proven active)', text)
        self.assertIn('1 of 1 display enabled', text)
        self.assertIn('helper process', text)
        # Exactly the read-only calls, in order, with the version of the first public interface.
        self.assertEqual(calls, [f'ADLXInitialize {amd.ADLX_VERSION:x}', 'GetDisplaysServices', 'GetDisplays', 'Size',
                                 'At', 'GetFreeSync', 'IsSupported', 'IsEnabled'])

    def test_it_never_touches_a_setter_or_the_shutdown(self):
        for mode in ('11', '10', '00', '11,11', '11,10', '10,00', 'nofs'):
            _, _, calls, _ = self.run_helper(mode)
            self.assertTrue(calls, mode)
            self.assertEqual([c for c in calls if 'FORBIDDEN' in c], [], mode)
            self.assertNotIn('SetEnabled', ' '.join(calls))

    def test_switched_off_and_not_possible(self):
        answer, text, calls, _ = self.run_helper('10')
        self.assertEqual(answer, 'capable')
        self.assertIn('switched off in the driver', text)
        answer, text, calls, _ = self.run_helper('00')
        self.assertEqual(answer, 'off')
        self.assertNotIn('IsEnabled', calls)  # not asked when FreeSync is not supported
        answer, _, _, _ = self.run_helper('nofs')  # no FreeSync object at all for the display
        self.assertEqual(answer, 'off')

    def test_two_displays(self):
        self.assertEqual(self.run_helper('11,11')[0], 'enabled')
        answer, text, calls, _ = self.run_helper('11,10')
        self.assertIsNone(answer)
        self.assertIn('differ', text)
        self.assertEqual(calls.count('At'), 2)

    def test_no_display_and_a_failing_library(self):
        answer, text, _, _ = self.run_helper('')
        self.assertIsNone(answer)
        self.assertIn('no display on the AMD card', text)
        answer, text, _, _ = self.run_helper('fail')
        self.assertIsNone(answer)
        self.assertIn('ADLXInitialize: result 3', text)

    def test_a_hung_library_is_dropped_after_the_timeout(self):
        answer, text, calls, seconds = self.run_helper('hang', timeout=1.5)
        self.assertIsNone(answer)
        self.assertIn('did not answer in 1.5 s and was stopped', text)
        self.assertLess(seconds, 8.0)
        self.assertEqual(len(calls), 1)  # it got as far as ADLXInitialize

    def test_a_crashing_library_only_costs_the_answer(self):
        # A fault inside the library: the helper catches it and says so.
        answer, text, _, seconds = self.run_helper('crash')
        self.assertIsNone(answer)
        self.assertIn('access violation', text)
        self.assertLess(seconds, 15.0)
        # The helper process ends on the spot (how a heap-corruption stop looks): no answer file content.
        answer, text, _, seconds = self.run_helper('abort')
        self.assertIsNone(answer)
        self.assertIn('the helper process stopped with code', text)
        self.assertLess(seconds, 15.0)

    def test_the_real_command_line_on_a_pc_without_the_library(self):
        system32 = Path(os.environ.get('SystemRoot', r'C:\Windows')) / 'System32' / amd.LIBRARY
        if system32.exists():
            self.skipTest('this PC has the Radeon library; the real call is not part of the suite')
        with mock.patch.object(core, 'FROZEN', False):
            answer, text = amd.run_probe(core, timeout=20.0)
        self.assertIsNone(answer)
        self.assertIn('amdadlx64.dll not found', text)

    def test_default_timeout_is_a_few_seconds(self):
        self.assertLessEqual(amd.PROBE_TIMEOUT, 5.0)


if __name__ == '__main__':
    unittest.main()
