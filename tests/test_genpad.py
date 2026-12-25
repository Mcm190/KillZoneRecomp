"""Generic and DirectInput pads (launcher/kzsf_genpad.py, web/genpad.js, B33): the mapping SDL needs from the raw
presses, one control at a time; the file the game reads; the pads named in the game's log; the process."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_genpad as gp  # noqa: E402

GUID = 'ff00c53e790000000600000000007603'


def button(i, pad=7):
    return {'event': 'button', 'id': pad, 'index': i}


def hat(i, value, pad=7):
    return {'event': 'hat', 'id': pad, 'index': i, 'value': value}


def axis(i, value, rest=0.0, pad=7):
    return {'event': 'axis', 'id': pad, 'index': i, 'value': value, 'rest': rest}


def learner(steps=gp.STEPS):
    return gp.Learner(GUID, 'Generic USB Pad', steps)


class Tokens(unittest.TestCase):
    def test_a_normal_dinput_pad(self):
        lrn = learner()
        presses = ([button(i) for i in (1, 2, 0, 3, 4, 5)] +          # face buttons then bumpers
                   [axis(2, 1.0, -1.0), axis(5, 1.0, -1.0)] +         # triggers rest at -1: the whole axis
                   [button(8), button(9), button(10), button(11)] +   # back start L3 R3
                   [hat(0, 1), hat(0, 4), hat(0, 8), hat(0, 2)] +     # d-pad hat: up down left right
                   [axis(0, 0.9), axis(1, -0.9), axis(3, 0.9), axis(4, -0.9)])
        for event in presses:
            self.assertEqual(lrn.feed(event), 'taken', event)
        self.assertTrue(lrn.done and lrn.complete())
        line = lrn.mapping_line()
        self.assertEqual(line, f'{GUID},Generic USB Pad,a:b1,b:b2,x:b0,y:b3,back:b8,start:b9,leftstick:b10,rightstick:b11,'
                               'leftshoulder:b4,rightshoulder:b5,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,'
                               'leftx:a0,lefty:a1,rightx:a3,righty:a4,lefttrigger:a2,righttrigger:a5,platform:Windows,')

    def test_axis_directions(self):
        self.assertEqual(gp.axis_token('stick_x', 0.9, 0.0) % 1, 'a1')
        self.assertEqual(gp.axis_token('stick_x', -0.9, 0.0) % 1, 'a1~')        # right pushes negative: inverted
        self.assertEqual(gp.axis_token('stick_y', -0.9, 0.0) % 1, 'a1')         # up is negative in SDL
        self.assertEqual(gp.axis_token('stick_y', 0.9, 0.0) % 1, 'a1~')
        self.assertEqual(gp.axis_token('trigger', 1.0, -1.0) % 4, 'a4')
        self.assertEqual(gp.axis_token('trigger', 1.0, 0.0) % 4, '+a4')
        self.assertEqual(gp.axis_token('trigger', -1.0, 0.0) % 4, '-a4')
        self.assertEqual(gp.axis_token('trigger', -1.0, 1.0) % 4, 'a4~')

    def test_triggers_may_be_buttons(self):
        lrn = learner([('lefttrigger', 'trigger')])
        self.assertEqual(lrn.feed(button(6)), 'taken')
        self.assertEqual(lrn.mapping['lefttrigger'], 'b6')

    def test_two_triggers_on_one_axis(self):
        lrn = learner([('lefttrigger', 'trigger'), ('righttrigger', 'trigger')])
        self.assertEqual(lrn.feed(axis(2, 1.0, 0.0)), 'taken')
        self.assertEqual(lrn.feed(axis(2, -1.0, 0.0)), 'taken')
        self.assertEqual((lrn.mapping['lefttrigger'], lrn.mapping['righttrigger']), ('+a2', '-a2'))

    def test_dpad_as_buttons_or_axes(self):
        lrn = learner([('dpup', 'dpad'), ('dpdown', 'dpad')])
        self.assertEqual(lrn.feed(button(12)), 'taken')
        self.assertEqual(lrn.feed(axis(7, 1.0)), 'taken')
        self.assertEqual((lrn.mapping['dpup'], lrn.mapping['dpdown']), ('b12', '+a7'))

    def test_wrong_hat_direction_and_diagonals_wait(self):
        lrn = learner([('dpup', 'dpad')])
        self.assertEqual(lrn.feed(hat(0, 4)), '')          # down, but up was asked
        self.assertEqual(lrn.feed(hat(0, 3)), '')          # up-right
        self.assertEqual(lrn.feed(hat(0, 1)), 'taken')

    def test_a_control_is_not_used_twice(self):
        lrn = learner([('a', 'button'), ('b', 'button')])
        self.assertEqual(lrn.feed(button(1)), 'taken')
        self.assertEqual(lrn.feed(button(1)), 'used:a')
        self.assertEqual(lrn.current[0], 'b')
        self.assertEqual(lrn.feed(button(2)), 'taken')

    def test_a_stick_axis_is_one_control(self):
        lrn = learner([('leftx', 'stick_x'), ('lefty', 'stick_y')])
        self.assertEqual(lrn.feed(axis(0, 1.0)), 'taken')
        self.assertEqual(lrn.feed(axis(0, -1.0)), 'used:leftx')

    def test_only_the_first_pad_that_is_pressed(self):
        lrn = learner([('a', 'button'), ('b', 'button')])
        self.assertEqual(lrn.feed(button(1, pad=7)), 'taken')
        self.assertEqual(lrn.feed(button(2, pad=9)), '')   # another joystick: ignored
        self.assertEqual(lrn.feed(button(2, pad=7)), 'taken')

    def test_wrong_kind_of_event_waits(self):
        lrn = learner([('leftx', 'stick_x')])
        self.assertEqual(lrn.feed(button(1)), '')
        self.assertEqual(lrn.feed({'event': 'pad'}), '')

    def test_skip_back_and_the_minimum(self):
        lrn = learner()
        for i in range(6):
            lrn.skip()
        self.assertEqual(lrn.current[0], 'lefttrigger')
        lrn.back()
        self.assertEqual(lrn.current[0], 'rightshoulder')
        self.assertFalse(lrn.complete())
        lrn2 = learner([(n, k) for n, k in gp.STEPS if n in gp.REQUIRED])
        for event in (button(0), button(1), button(2), button(3), axis(0, 1.0), axis(1, -1.0)):
            lrn2.feed(event)
        self.assertTrue(lrn2.complete())
        self.assertNotIn('rightx', lrn2.mapping_line())

    def test_back_forgets_the_control(self):
        lrn = learner([('a', 'button'), ('b', 'button')])
        lrn.feed(button(1))
        lrn.back()
        self.assertNotIn('a', lrn.mapping)
        self.assertEqual(lrn.feed(button(1)), 'taken')       # the same button is free again

    def test_name_with_commas_and_a_bad_guid(self):
        lrn = gp.Learner(GUID, 'Pad, v2\n', [('a', 'button')])
        lrn.feed(button(0))
        self.assertTrue(lrn.mapping_line().startswith(f'{GUID},Pad  v2,a:b0,'))
        with self.assertRaises(ValueError):
            gp.Learner('nope', 'x')


class File(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix='owlgenpad-'))
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.core = SimpleNamespace(USER_DIR=self.tmp / 'user', LOGS_DIR=self.tmp / 'user' / 'logs', LANG='en',
                                    PORT_DIR=self.tmp / 'OWL')
        self.path = gp.mappings_path(self.core)

    def line(self, guid=GUID, name='Pad'):
        return f'{guid},{name},a:b0,b:b1,x:b2,y:b3,leftx:a0,lefty:a1,platform:Windows,'

    def test_save_replace_remove(self):
        self.assertIsNone(gp.sdl_config_file(self.core))          # nothing saved: the game gets no file
        gp.save_mapping(self.path, self.line())
        gp.save_mapping(self.path, self.line('11' * 16, 'Other'))
        gp.save_mapping(self.path, self.line(GUID, 'Pad again'))   # replaces the first
        lines = gp.read_lines(self.path)
        self.assertEqual(len(lines), 2)
        self.assertIn('Pad again', ''.join(lines))
        self.assertEqual(gp.sdl_config_file(self.core), str(self.path))
        self.assertTrue(self.path.read_text(encoding='utf-8').startswith('# OWL controller mappings'))
        self.assertTrue(gp.remove_mapping(self.path, GUID))
        self.assertFalse(gp.remove_mapping(self.path, GUID))
        self.assertTrue(gp.remove_mapping(self.path, '11' * 16))
        self.assertFalse(self.path.exists())
        self.assertIsNone(gp.sdl_config_file(self.core))

    def test_rejects_a_line_without_a_controller_id(self):
        with self.assertRaises(ValueError):
            gp.save_mapping(self.path, 'garbage,x,a:b0,')

    def test_unmapped_from_the_log(self):
        for name, text in (('2026-12-01_10-00-00', 'Runtime: pad not recognised: name=Old Pad vid=1111 pid=2222 guid=' + '22' * 16 + ' (x)\n'),
                           ('2026-12-02_10-00-00', 'other line\nRuntime: pad not recognised: name=Generic "USB" Pad, 2nd '
                            f'vid=0079 pid=0006 guid={GUID} (set it up)\nRuntime: pad not recognised: name=Generic "USB" Pad, 2nd '
                            f'vid=0079 pid=0006 guid={GUID} (again)\n')):
            folder = self.core.LOGS_DIR / name
            folder.mkdir(parents=True)
            (folder / 'game.log').write_text(text, encoding='utf-8')
        found = gp.unmapped(self.core)
        self.assertEqual([p['guid'] for p in found], [GUID, '22' * 16])
        self.assertEqual(found[0]['name'], 'Generic "USB" Pad, 2nd')
        self.assertFalse(found[0]['saved'])
        gp.save_mapping(self.path, self.line())
        self.assertTrue(gp.unmapped(self.core)[0]['saved'])

    def test_no_logs(self):
        self.assertEqual(gp.unmapped(self.core), [])

    def test_exe_lookup(self):
        self.assertIsNone(gp.learn_exe(self.core))
        (self.core.PORT_DIR / 'bin').mkdir(parents=True)
        (self.core.PORT_DIR / 'bin' / 'KillzoneShadowFall.exe').write_bytes(b'x')
        self.assertEqual(gp.learn_exe(self.core).name, 'KillzoneShadowFall.exe')


FAKE = r'''
import json, sys, time
def out(**e): print(json.dumps(e), flush=True)
out(event="pad", id=3, name="Gamepad that SDL knows", guid="%(known)s", vid=1, pid=2, axes=6, buttons=10, hats=1, mapped=True)
out(event="pad", id=7, name="Generic USB Pad", guid="%(guid)s", vid=121, pid=6, axes=6, buttons=12, hats=1, mapped=False)
print("not json, a stray log line", flush=True)
out(event="button", id=3, index=9)
for i in %(buttons)s: out(event="button", id=7, index=i)
out(event="axis", id=7, index=0, value=0.9, rest=0.0)
out(event="axis", id=7, index=1, value=-0.9, rest=0.0)
time.sleep(30)
'''


class Process(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix='owlgenpad-'))
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.core = SimpleNamespace(USER_DIR=self.tmp / 'user', LOGS_DIR=self.tmp / 'user' / 'logs', LANG='en',
                                    PORT_DIR=self.tmp / 'OWL')
        script = self.tmp / 'fake_learn.py'
        script.write_text(FAKE % {'known': 'aa' * 16, 'guid': GUID, 'buttons': [1, 2, 0, 3]}, encoding='utf-8')
        self.session = gp.Session(self.core, [sys.executable, '-I', str(script)])
        self.addCleanup(self.session.stop)

    def wait_for(self, check, timeout=20):
        end = time.time() + timeout
        while time.time() < end:
            state = self.session.poll()
            if check(state):
                return state
            time.sleep(0.1)
        self.fail(f'timeout: {self.session.state()}')

    def test_first_unmapped_pad_is_taught_and_saved(self):
        self.session.start('')
        state = self.wait_for(lambda s: s['index'] >= 4)
        self.assertEqual(state['index'], 4)             # a b x y; the stick moves came while a button was asked
        mapping = self.session.learner.mapping
        self.assertEqual((mapping['a'], mapping['b'], mapping['x'], mapping['y']), ('b1', 'b2', 'b0', 'b3'))
        self.assertEqual(self.session.learner.pad_id, 7)       # the known gamepad (id 3, mapped) was never taken
        self.assertIn('L1', state['step'])

    def test_the_picked_pad_only(self):
        self.session.start('bb' * 16)            # a pad that never appears: waiting
        time.sleep(1.0)
        state = self.session.poll()
        self.assertTrue(state['waiting'])
        self.assertIn('Waiting', state['message'])

    def test_save_needs_the_minimum(self):
        self.session.start(GUID)
        self.wait_for(lambda s: s['index'] >= 4)
        with self.assertRaises(ValueError):
            self.session.save()
        for _ in range(12):
            self.session.skip()
        # Skipped past the sticks: the required ones are missing
        with self.assertRaises(ValueError):
            self.session.save()

    def test_save_writes_the_file(self):
        steps = [(n, k) for n, k in gp.STEPS if n in gp.REQUIRED]
        self.session.start(GUID)
        self.wait_for(lambda s: not s['waiting'])
        self.session.learner.steps = steps
        self.session.learner.index = 0
        self.session.learner.mapping.clear()
        # Feed what the fake already sent (the queue is drained): send again by hand.
        for event in (button(1), button(2), button(0), button(3), axis(0, 0.9), axis(1, -0.9)):
            self.session.learner.feed(event)
        text = self.session.save()
        self.assertIn('Saved', text)
        self.assertEqual(gp.saved_guids(gp.mappings_path(self.core)), {GUID})
        self.assertIsNone(self.session.process)             # the learn process ended

    def test_missing_exe(self):
        with self.assertRaises(OSError):
            gp.Session(self.core).start('')

    def test_stop_ends_the_process(self):
        self.session.start('')
        process = self.session.process
        self.session.stop()
        self.assertIsNotNone(process.poll())


class PageHooks(unittest.TestCase):
    def test_hooks_and_texts(self):
        web = (ROOT / 'launcher' / 'kzsf_web.py').read_text(encoding='utf-8')
        js = (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8')
        for call in ('def genpad_state', 'def genpad_start', 'def genpad_poll', 'def genpad_skip', 'def genpad_back',
                     'def genpad_save', 'def genpad_cancel', "'id': 'genpad_open'", "'genpad.js'", 'kzsf_genpad.texts'):
            self.assertIn(call, web)
        self.assertIn("case 'genpad_open'", js)
        wizard = (ROOT / 'launcher' / 'web' / 'genpad.js').read_text(encoding='utf-8')
        import re
        used = set(re.findall(r"T\('(genpad_\w+)'\)", wizard))
        have = set(gp.texts(SimpleNamespace(LANG='es')))
        self.assertTrue(used <= have, used - have)
        self.assertEqual(set(gp.TEXTS['en']), set(gp.TEXTS['es']))
        self.assertEqual(set(gp.TEXTS['en']['steps']), {n for n, _ in gp.STEPS})
        self.assertEqual(set(gp.TEXTS['es']['steps']), {n for n, _ in gp.STEPS})

    def test_the_script_parses(self):
        node = shutil.which('node') or (r'C:\Program Files\nodejs\node.exe' if Path(r'C:\Program Files\nodejs\node.exe').is_file() else None)
        if not node:
            self.skipTest('no node')
        done = subprocess.run([node, '--check', str(ROOT / 'launcher' / 'web' / 'genpad.js')], capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)

    def test_game_env_hands_the_file_to_sdl(self):
        launcher = (ROOT / 'launcher' / 'kzsf_launcher.py').read_text(encoding='utf-8')
        self.assertIn("'SDL_GAMECONTROLLERCONFIG_FILE': pad_file", launcher)
        self.assertIn('kzsf_genpad.sdl_config_file', launcher)


if __name__ == '__main__':
    unittest.main()
