"""Nothing a test runs may open a window: the suite also runs while a game owns the monitor.

paths.py installs the guard once, so every test module that imports paths has it. Then:
- os.startfile and webbrowser.open refuse;
- cmd.exe /c start, and cmd.exe /c <script> where the script has a `start` line, refuse (run a copy made by
  without_start instead);
- on Windows a program that is not a PE file (a test's fake launcher .exe, also one a script names) refuses:
  Windows answers it with the 'Unsupported 16-Bit Application' dialog;
- on Windows every console child gets CREATE_NO_WINDOW, so a run from a hidden-window launcher shows no console.
"""
import os
import re
import subprocess
import webbrowser
from pathlib import Path

START = re.compile(r'^\s*@?start\b', re.I)
PROGRAM = re.compile(r'(?:^|[&|(])\s*@?"([^"]+\.(?:exe|com))"', re.I)  # a quoted program the line runs
CREATE_NO_WINDOW = 0x08000000
CREATE_NEW_CONSOLE = 0x00000010
DETACHED_PROCESS = 0x00000008
CREATIONFLAGS_AT = 12  # Popen's creationflags as a positional argument after args


class WindowRefused(AssertionError):
    """A test tried to run something that opens a window."""


def without_start(script):
    """A copy of a generated .cmd beside it (test-<name>) with every `start` line turned into a remark."""
    path = Path(script)
    lines = path.read_bytes().decode('utf-8').splitlines()
    quiet = path.with_name('test-' + path.name)
    quiet.write_bytes(''.join(('rem ' + line if START.match(line) else line) + '\r\n' for line in lines).encode('utf-8'))
    return quiet


def not_pe(program):
    """True for an existing .exe/.com on Windows that does not start with MZ."""
    path = Path(program)
    if os.name != 'nt' or path.suffix.lower() not in ('.exe', '.com'):
        return False
    try:
        with open(path, 'rb') as f:
            return f.read(2) != b'MZ'
    except OSError:
        return False


def script_problem(script):
    """Why running this .cmd/.bat would open a window, or ''."""
    try:
        lines = Path(script).read_bytes().decode('utf-8', errors='replace').splitlines()
    except OSError:
        return ''
    for line in lines:
        if re.match(r'\s*@?(rem\b|::)', line, re.I):
            continue
        if START.match(line):
            return f'{script} has a start line: {line.strip()}'
        for program in PROGRAM.findall(line):
            if not_pe(program):
                return f'{script} runs {program}, which is not a program'
    return ''


def problem(args, executable=None):
    """Why running args would open a window, or ''."""
    words = [str(word) for word in ([args] if isinstance(args, (str, bytes, os.PathLike)) else list(args))]
    if len(words) == 1 and isinstance(args, str):
        words = args.split()
    if not words:
        return ''
    program = str(executable or words[0])
    if not_pe(program):
        return f'{program} is not a program (Windows would show the 16-bit dialog)'
    if Path(program.strip('"')).name.lower() in ('cmd', 'cmd.exe'):
        rest = [word.strip('"') for word in words[1:]]
        lowered = [word.lower() for word in rest]
        if '/c' in lowered or '/k' in lowered:
            after = rest[(lowered.index('/c') if '/c' in lowered else lowered.index('/k')) + 1:]
            if after and after[0].lower() == 'start':
                return 'cmd /c start opens a window'
            for word in after:
                if Path(word).suffix.lower() in ('.cmd', '.bat'):
                    found = script_problem(word)
                    if found:
                        return found
    return ''


def _refuse(*_args, **_kwargs):
    raise WindowRefused('a test may not open a window or a browser')


def install():
    """Puts the guard on Popen, os.startfile and webbrowser (once per process)."""
    if getattr(subprocess.Popen.__init__, 'no_windows', False):
        return
    real_init = subprocess.Popen.__init__

    def guarded_init(self, args, *rest, **kwargs):
        found = problem(args, kwargs.get('executable') or (rest[1] if len(rest) > 1 else None))
        if found:
            raise WindowRefused(found)
        if os.name == 'nt' and len(rest) <= CREATIONFLAGS_AT:
            flags = kwargs.get('creationflags', 0) or 0
            if not flags & (CREATE_NEW_CONSOLE | DETACHED_PROCESS):
                kwargs['creationflags'] = flags | CREATE_NO_WINDOW
        return guarded_init.real(self, args, *rest, **kwargs)

    guarded_init.no_windows = True
    guarded_init.real = real_init
    subprocess.Popen.__init__ = guarded_init
    if hasattr(os, 'startfile'):
        os.startfile = _refuse
    for name in ('open', 'open_new', 'open_new_tab'):
        setattr(webbrowser, name, _refuse)
