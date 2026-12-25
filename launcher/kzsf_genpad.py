# SPDX-License-Identifier: GPL-2.0-or-later
"""Generic and DirectInput pads (B33): a controller SDL has no mapping for, set up from the launcher.

What happens
  * The game logs "Runtime: pad not recognised: name=... vid=... pid=... guid=..." when a pad is plugged in
    that SDL cannot turn into a gamepad (src/runtime_pad.c report_unmapped). unmapped() reads those lines.
  * "Set up a controller" starts `<game exe> --gamepad-learn`, which streams the raw buttons, hats and axes
    SDL sees as JSON lines (runtime_pad_learn). The raw numbers are SDL's own, so the mapping that comes
    out is the one SDL needs (a browser's Gamepad API numbers them differently).
  * Learner turns the presses into an SDL mapping string, one control at a time (20 plain steps, any can
    be skipped; the four face buttons and the left stick are the minimum).
  * The mapping goes into user/pad-mappings.txt; game_env() (kzsf_launcher.py) hands that file to SDL
    (SDL_GAMECONTROLLERCONFIG_FILE), so the next start sees the pad as a normal gamepad.

core is the kzsf_launcher module (paths, language).
"""
import json
import os
import queue
import re
import subprocess
import threading
from pathlib import Path

MAPPINGS_NAME = 'pad-mappings.txt'
HEADER = ('# OWL controller mappings (SDL format), written by the launcher: Controller > Set up a controller.\n'
          '# One line per pad: guid,name,<control>:<button/axis>,...,platform:Windows,\n')
UNMAPPED = re.compile(r'Runtime: pad not recognised: name=(?P<name>.*?) vid=(?P<vid>[0-9a-f]{4}) '
                      r'pid=(?P<pid>[0-9a-f]{4}) guid=(?P<guid>[0-9a-f]{32})')
GUID = re.compile(r'^[0-9a-f]{32}$')
HAT_VALUES = {1: 'up', 2: 'right', 4: 'down', 8: 'left'}

# (SDL control name, kind) in the order the player is asked. kind: button, dpad, trigger, stick_x, stick_y.
STEPS = (('a', 'button'), ('b', 'button'), ('x', 'button'), ('y', 'button'),
         ('leftshoulder', 'button'), ('rightshoulder', 'button'), ('lefttrigger', 'trigger'),
         ('righttrigger', 'trigger'), ('back', 'button'), ('start', 'button'), ('leftstick', 'button'),
         ('rightstick', 'button'), ('dpup', 'dpad'), ('dpdown', 'dpad'), ('dpleft', 'dpad'),
         ('dpright', 'dpad'), ('leftx', 'stick_x'), ('lefty', 'stick_y'), ('rightx', 'stick_x'),
         ('righty', 'stick_y'))
REQUIRED = ('a', 'b', 'x', 'y', 'leftx', 'lefty')
SDL_ORDER = ('a', 'b', 'x', 'y', 'back', 'start', 'leftstick', 'rightstick', 'leftshoulder', 'rightshoulder',
             'dpup', 'dpdown', 'dpleft', 'dpright', 'leftx', 'lefty', 'rightx', 'righty', 'lefttrigger',
             'righttrigger')

TEXTS = {
    'es': {
        'label': 'Mando no reconocido',
        'help': 'Si tu mando (genérico, de adaptador o de otra marca) no hace nada en el juego, OWL puede '
                'aprender sus botones: te pide uno por uno que lo aprietes. Se guarda solo en tu PC y vale desde la '
                'próxima partida.',
        'button': 'Configurar mando',
        'steps': {
            'a': 'Aprieta el botón de ABAJO de los cuatro de la derecha (✕ en PlayStation, A en Xbox).',
            'b': 'Aprieta el botón de la DERECHA de los cuatro (○ en PlayStation, B en Xbox).',
            'x': 'Aprieta el botón de la IZQUIERDA de los cuatro (□ en PlayStation, X en Xbox).',
            'y': 'Aprieta el botón de ARRIBA de los cuatro (△ en PlayStation, Y en Xbox).',
            'leftshoulder': 'Aprieta el botón superior izquierdo (L1 / LB).',
            'rightshoulder': 'Aprieta el botón superior derecho (R1 / RB).',
            'lefttrigger': 'Aprieta el gatillo izquierdo (L2 / LT).',
            'righttrigger': 'Aprieta el gatillo derecho (R2 / RT).',
            'back': 'Aprieta el botón de «atrás» (Share, Select o View).',
            'start': 'Aprieta el botón de «inicio» (Options, Start o Menu).',
            'leftstick': 'Aprieta el stick izquierdo hacia adentro, como un clic (L3).',
            'rightstick': 'Aprieta el stick derecho hacia adentro, como un clic (R3).',
            'dpup': 'Cruceta: aprieta ARRIBA.', 'dpdown': 'Cruceta: aprieta ABAJO.',
            'dpleft': 'Cruceta: aprieta IZQUIERDA.', 'dpright': 'Cruceta: aprieta DERECHA.',
            'leftx': 'Stick izquierdo: empújalo a la DERECHA y suéltalo.',
            'lefty': 'Stick izquierdo: empújalo hacia ARRIBA y suéltalo.',
            'rightx': 'Stick derecho: empújalo a la DERECHA y suéltalo.',
            'righty': 'Stick derecho: empújalo hacia ARRIBA y suéltalo.',
        },
        'waiting': 'Esperando un mando… enchúfalo y aprieta cualquier botón.',
        'no_exe': 'No se encontró el programa del juego (bin\\KillzoneShadowFall.exe).',
        'taken': 'Anotado.',
        'used': 'Ese control ya se usó para «{other}». Aprieta otro.',
        'skipped': 'Saltado.',
        'complete': 'Listo: ya sé los controles. Guarda para usarlo desde la próxima partida.',
        'too_few': 'Faltan controles necesarios (los cuatro botones de la derecha y el stick izquierdo).',
        'saved': 'Guardado. Vale desde la próxima partida (si el juego está abierto, ciérralo y vuelve a abrirlo).',
        'forgot': 'Mando olvidado: vuelve a como estaba.',
        'failed': 'No se pudo configurar el mando: {error}',
        'status_unmapped': 'sin configurar',
        'status_saved': 'configurado por ti',
        'back': 'Atrás', 'skip': 'Saltar', 'save': 'Guardar',
    },
    'en': {
        'label': 'Controller not recognised',
        'help': 'If your controller (a generic one, one with an adapter, or another brand) does nothing in the '
                'game, OWL can learn its buttons: it asks you to press them one by one. It is saved on your PC only '
                'and works from the next start.',
        'button': 'Set up a controller',
        'steps': {
            'a': 'Press the BOTTOM button of the four on the right (Cross on PlayStation, A on Xbox).',
            'b': 'Press the RIGHT button of the four (Circle on PlayStation, B on Xbox).',
            'x': 'Press the LEFT button of the four (Square on PlayStation, X on Xbox).',
            'y': 'Press the TOP button of the four (Triangle on PlayStation, Y on Xbox).',
            'leftshoulder': 'Press the upper left button (L1 / LB).',
            'rightshoulder': 'Press the upper right button (R1 / RB).',
            'lefttrigger': 'Press the left trigger (L2 / LT).',
            'righttrigger': 'Press the right trigger (R2 / RT).',
            'back': 'Press the "back" button (Share, Select or View).',
            'start': 'Press the "start" button (Options, Start or Menu).',
            'leftstick': 'Push the left stick in like a click (L3).',
            'rightstick': 'Push the right stick in like a click (R3).',
            'dpup': 'D-pad: press UP.', 'dpdown': 'D-pad: press DOWN.',
            'dpleft': 'D-pad: press LEFT.', 'dpright': 'D-pad: press RIGHT.',
            'leftx': 'Left stick: push it RIGHT and let go.',
            'lefty': 'Left stick: push it UP and let go.',
            'rightx': 'Right stick: push it RIGHT and let go.',
            'righty': 'Right stick: push it UP and let go.',
        },
        'waiting': 'Waiting for a controller… plug it in and press any button.',
        'no_exe': 'The game program was not found (bin\\KillzoneShadowFall.exe).',
        'taken': 'Got it.',
        'used': 'That control is already used for "{other}". Press another one.',
        'skipped': 'Skipped.',
        'complete': 'Done: the controls are known. Save to use it from the next start.',
        'too_few': 'Some needed controls are missing (the four right-hand buttons and the left stick).',
        'saved': 'Saved. It works from the next start (if the game is open, close it and open it again).',
        'forgot': 'Controller forgotten: back to how it was.',
        'failed': 'The controller could not be set up: {error}',
        'status_unmapped': 'not set up',
        'status_saved': 'set up by you',
        'back': 'Back', 'skip': 'Skip', 'save': 'Save',
    },
}


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def step_text(core, name):
    return (TEXTS.get(core.LANG, TEXTS['en'])['steps'].get(name)) or TEXTS['en']['steps'][name]


def texts(core):
    """The page's words (genpad_*), the player's language, English where one is missing."""
    base = {k: v for k, v in TEXTS['en'].items() if k != 'steps'}
    base.update({k: v for k, v in TEXTS.get(core.LANG, {}).items() if k != 'steps'})
    return {f'genpad_{k}': v for k, v in base.items()}


# -- the mapping file -----------------------------------------------------------------------------

def mappings_path(core):
    return Path(core.USER_DIR) / MAPPINGS_NAME


def read_lines(path):
    """The mapping lines (not comments or blanks)."""
    try:
        text = Path(path).read_text(encoding='utf-8')
    except OSError:
        return []
    return [line.strip() for line in text.splitlines() if line.strip() and not line.startswith('#')]


def guid_of(line):
    return line.split(',', 1)[0].strip().lower()


def saved_guids(path):
    return {guid_of(line) for line in read_lines(path)}


def _write(path, lines):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + '.tmp')
    tmp.write_text(HEADER + ''.join(line + '\n' for line in lines), encoding='utf-8', newline='\n')
    os.replace(tmp, path)


def save_mapping(path, line):
    """Adds `line`, replacing an older one for the same pad (guid)."""
    guid = guid_of(line)
    if not GUID.match(guid):
        raise ValueError('not a controller id')
    keep = [other for other in read_lines(path) if guid_of(other) != guid]
    _write(path, keep + [line])


def remove_mapping(path, guid):
    """Takes a pad's mapping out; the file goes when none is left. True when there was one."""
    lines = read_lines(path)
    keep = [line for line in lines if guid_of(line) != guid.lower()]
    if len(keep) == len(lines):
        return False
    if keep:
        _write(path, keep)
    else:
        try:
            Path(path).unlink()
        except OSError:
            pass
    return True


def sdl_config_file(core):
    """The file SDL should read (SDL_GAMECONTROLLERCONFIG_FILE) or None when the player saved nothing."""
    path = mappings_path(core)
    return str(path) if read_lines(path) else None


def unmapped(core, runs=2):
    """Pads the game could not use, from the latest game logs: [{guid, name, vid, pid, saved}]."""
    found, saved = {}, saved_guids(mappings_path(core))
    try:
        folders = sorted((p for p in Path(core.LOGS_DIR).iterdir() if p.is_dir()), key=lambda p: p.name,
                         reverse=True)[:runs]
    except OSError:
        folders = []
    for folder in folders:
        try:
            text = (folder / 'game.log').read_text(encoding='utf-8', errors='replace')
        except OSError:
            continue
        for match in UNMAPPED.finditer(text):
            guid = match.group('guid')
            found.setdefault(guid, {'guid': guid, 'name': match.group('name').strip(), 'vid': match.group('vid'),
                                    'pid': match.group('pid'), 'saved': guid in saved})
    return list(found.values())


# -- learning -------------------------------------------------------------------------------------

def parse_event(line):
    """One JSON line of --gamepad-learn as a dict; None for anything else (a log line, broken text)."""
    line = line.strip()
    if not line.startswith('{'):
        return None
    try:
        event = json.loads(line)
    except ValueError:
        return None
    return event if isinstance(event, dict) and isinstance(event.get('event'), str) else None


def axis_index(token):
    match = re.fullmatch(r'[+-]?a(\d+)~?', token)
    return int(match.group(1)) if match else None


def axis_token(kind, value, rest):
    """The mapping for an axis that moved from `rest` to `value`: a stick axis follows the direction asked
    (SDL's x grows to the right, y downward), a trigger is the whole axis or the half that moved."""
    if kind == 'stick_x':
        return 'a%d' if value > rest else 'a%d~'
    if kind == 'stick_y':
        return 'a%d~' if value > rest else 'a%d'
    if rest < -0.5:
        return 'a%d'                       # rests at -1, pulled to +1: the whole range
    if rest > 0.5:
        return 'a%d~'                      # rests at +1, pulled to -1
    return '+a%d' if value > rest else '-a%d'


class Learner:
    """One pad's controls, taken one step at a time from the raw events."""

    def __init__(self, guid, name, steps=STEPS):
        if not GUID.match(guid):
            raise ValueError('not a controller id')
        self.guid, self.name = guid, name
        self.steps = list(steps)
        self.index = 0
        self.mapping = {}        # SDL control -> token ('b3', 'h0.1', 'a2', '+a4', 'a1~')
        self.pad_id = None       # the joystick instance the events are taken from (the first that is pressed)

    @property
    def done(self):
        return self.index >= len(self.steps)

    @property
    def current(self):
        return self.steps[self.index] if not self.done else None

    def owner(self, token, kind):
        """The control that already uses `token`. A stick axis is one control whatever its direction; two
        triggers may share an axis (one takes its positive half, the other its negative)."""
        index = axis_index(token)
        for control, used in self.mapping.items():
            if used == token:
                return control
            both_triggers = kind == 'trigger' and self.kind_of(control) == 'trigger'
            if index is not None and index == axis_index(used) and not both_triggers:
                return control
        return None

    def kind_of(self, control):
        return next((kind for name, kind in self.steps if name == control), 'button')

    def feed(self, event):
        """Takes an event for the current step. Returns 'taken', 'used:<control>', or '' (not for this step)."""
        if self.done or event.get('event') not in ('button', 'hat', 'axis'):
            return ''
        if self.pad_id is not None and event.get('id') != self.pad_id:
            return ''
        control, kind = self.current
        token = None
        if event['event'] == 'button' and kind in ('button', 'dpad', 'trigger'):
            token = f"b{int(event['index'])}"
        elif event['event'] == 'hat' and kind in ('button', 'dpad'):
            value = int(event.get('value', 0))
            if value not in HAT_VALUES or (kind == 'dpad' and HAT_VALUES[value] != control[2:]):
                return ''                                   # a diagonal, or the wrong direction: wait for the right one
            token = f"h{int(event['index'])}.{value}"
        elif event['event'] == 'axis' and kind in ('trigger', 'stick_x', 'stick_y', 'dpad'):
            value, rest = float(event.get('value', 0)), float(event.get('rest', 0))
            pattern = axis_token(kind, value, rest) if kind != 'dpad' else ('+a%d' if value > rest else '-a%d')
            token = pattern % int(event['index'])
        if token is None:
            return ''
        other = self.owner(token, kind)
        if other:
            return f'used:{other}'
        self.mapping[control] = token
        if self.pad_id is None:
            self.pad_id = event.get('id')
        self.index += 1
        return 'taken'

    def skip(self):
        if not self.done:
            self.index += 1

    def back(self):
        """One step back: the control it had is forgotten."""
        if self.index > 0:
            self.index -= 1
            self.mapping.pop(self.steps[self.index][0], None)

    def complete(self):
        return all(name in self.mapping for name in REQUIRED)

    def mapping_line(self):
        parts = [self.guid, re.sub(r'[,\r\n]', ' ', self.name).strip() or 'Controller']
        parts += [f'{name}:{self.mapping[name]}' for name in SDL_ORDER if name in self.mapping]
        parts.append('platform:Windows')
        return ','.join(parts) + ','


# -- the process ----------------------------------------------------------------------------------

def learn_exe(core):
    port = Path(core.PORT_DIR)
    for candidate in (port / 'bin' / 'KillzoneShadowFall.exe', port / 'out' / 'gow3-probe.exe'):
        if candidate.is_file():
            return candidate
    return None


class Session:
    """The Api's side: one controller setup at a time. `command` is [exe, '--gamepad-learn'] (tests give their own)."""

    def __init__(self, core, command=None):
        self.core = core
        self.command = command
        self.process = None
        self.events = queue.Queue()
        self.pads = {}            # joystick instance id -> the 'pad' event
        self.learner = None
        self.message = ''
        self.target = None        # the guid the player picked

    def start(self, guid):
        self.stop()
        command = self.command
        if command is None:
            exe = learn_exe(self.core)
            if exe is None:
                raise OSError(tr(self.core, 'no_exe'))
            command = [str(exe), '--gamepad-learn']
        self.events = queue.Queue()
        self.pads = {}
        self.target = guid.lower()
        self.learner = None
        self.message = ''
        self.process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                                        stdin=subprocess.DEVNULL, text=True, encoding='utf-8', errors='replace',
                                        creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
        threading.Thread(target=self._read, args=(self.process,), daemon=True).start()

    def _read(self, process):
        try:
            for line in process.stdout:
                event = parse_event(line)
                if event:
                    self.events.put(event)
        except (ValueError, OSError):   # stop() closed the pipe
            pass

    def stop(self):
        process, self.process = self.process, None
        if process is not None and process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
        if process is not None and process.stdout:
            try:
                process.stdout.close()
            except OSError:
                pass

    def _learner_for(self, event):
        guid = str(event.get('guid', '')).lower()
        if self.target and guid != self.target:
            return
        if not self.target and event.get('mapped'):
            return                        # no pad picked: the first one SDL has no mapping for
        self.learner = Learner(guid, str(event.get('name', '')))

    def poll(self):
        """Takes the events that came in; the page's state."""
        while True:
            try:
                event = self.events.get_nowait()
            except queue.Empty:
                break
            kind = event.get('event')
            if kind == 'pad':
                self.pads[event.get('id')] = event
                if self.learner is None:
                    self._learner_for(event)
                    if self.learner:
                        self.learner.pad_id = event.get('id')
                continue
            if kind == 'gone':
                self.pads.pop(event.get('id'), None)
                continue
            if self.learner is None:
                continue
            result = self.learner.feed(event)
            if result == 'taken':
                self.message = tr(self.core, 'taken')
            elif result.startswith('used:'):
                self.message = tr(self.core, 'used', other=result[5:])
        return self.state()

    def state(self):
        lrn = self.learner
        out = {'running': self.process is not None and self.process.poll() is None, 'message': self.message,
               'pads': [{'id': i, 'name': p.get('name', ''), 'guid': p.get('guid', '')} for i, p in self.pads.items()],
               'total': len(STEPS), 'index': 0, 'step': '', 'done': False, 'can_save': False, 'waiting': lrn is None}
        if lrn is None:
            out['message'] = out['message'] or tr(self.core, 'waiting')
            return out
        out['index'] = lrn.index
        out['done'] = lrn.done
        out['can_save'] = lrn.complete()
        if lrn.current:
            out['step'] = step_text(self.core, lrn.current[0])
            out['control'] = lrn.current[0]
        else:
            out['message'] = tr(self.core, 'complete' if lrn.complete() else 'too_few')
        return out

    def skip(self):
        if self.learner:
            self.learner.skip()
            self.message = tr(self.core, 'skipped')
        return self.state()

    def back(self):
        if self.learner:
            self.learner.back()
            self.message = ''
        return self.state()

    def save(self):
        """Writes the mapping; the text to show. ValueError when too much is missing."""
        if not self.learner or not self.learner.complete():
            raise ValueError(tr(self.core, 'too_few'))
        save_mapping(mappings_path(self.core), self.learner.mapping_line())
        self.stop()
        return tr(self.core, 'saved')

    def forget(self, guid):
        remove_mapping(mappings_path(self.core), guid)
        return tr(self.core, 'forgot')
