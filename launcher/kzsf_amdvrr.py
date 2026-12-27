"""AMD FreeSync state for the pacing hint (OWL 1.4, B12): asked of the Radeon driver in a process of its own.

What it is for: on NVIDIA the game asks the driver itself whether variable refresh is active (gow3_vrr.h).
AMD's driver answers through its ADLX library (amdadlx64.dll, installed by the Radeon driver): a chain of
interface calls. That chain has not been run on a real Radeon under Windows by anyone on this project, and
there is an open report of heap corruption inside the library on this very call pattern (ADLX issue #38).
So it never runs in the game or in the launcher: the launcher starts a short-lived HELPER process
(--amd-vrr-probe <file>), waits a few seconds at most, and reads one small JSON file. A crash or a hang
of the helper costs nothing but the answer.

Rules this file keeps:
- OFF by default (launcher.json "amd_vrr_probe": true, or KZSF_AMD_VRR_PROBE=1) until it is proven on a
  real Radeon. The manual setting "My screen has variable refresh" is the working path meanwhile.
- Read-only. Only these calls are made: ADLXInitialize, IADLXSystem::GetDisplaysServices,
  IADLXDisplayServices::GetDisplays and GetFreeSync, IADLXDisplayList::Size and At,
  IADLXDisplayFreeSync::IsSupported and IsEnabled. SetEnabled (the slot after IsEnabled) is never called;
  tests/test_amd_vrr.py checks that against a stand-in library.
- Nothing of AMD's is shipped or copied: the library is the one the player's own driver installed, loaded
  from System32 only. The slot numbers below are facts about its public interface (ADLX SDK, MIT licence
  on its main branch since 2026-12-09), not code from it.
- Nothing is released or terminated on purpose: the helper writes its answer and ends at once
  (TerminateProcess), so the library's shutdown code, where the reported fault sits, never runs.
- "Enabled" is the driver's switch for that display. It is NOT "variable refresh is active for the game"
  (NVIDIA's answer); every text says so: "AMD: enabled (not proven active)".
- A hard timeout: a helper that has not answered in PROBE_TIMEOUT seconds is stopped and dropped.
"""
import ctypes
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

PROBE_TIMEOUT = 5.0   # seconds; the helper is stopped after that and the answer is "none"
MAX_DISPLAYS = 16     # more than this is not a display list we understand

LIBRARY = 'amdadlx64.dll'
# The version of the ADLX interface this code was written against, as ADLXInitialize wants it:
# (major << 48) | (minor << 32) | (release << 16) | build. 1.0.5.30 is the first public one; the calls
# used here exist since 1.0, and a driver newer than the caller is the normal case for the library.
ADLX_VERSION = (1 << 48) | (0 << 32) | (5 << 16) | 30
ADLX_OK = (0, 1, 2)   # ADLX_OK, ADLX_ALREADY_ENABLED, ADLX_ALREADY_INITIALIZED

# Virtual-method slots (0-based), in the order of the public headers' C tables.
SYSTEM_GET_DISPLAYS_SERVICES = 3   # IADLXSystemVtbl (no Acquire / Release: a singleton)
SERVICES_GET_DISPLAYS = 4          # IADLXDisplayServicesVtbl
SERVICES_GET_FREESYNC = 9
LIST_SIZE = 3                      # IADLXDisplayListVtbl
LIST_AT_DISPLAY = 11               # the display-typed At (At_DisplayList)
FREESYNC_IS_SUPPORTED = 3          # IADLXDisplayFreeSyncVtbl
FREESYNC_IS_ENABLED = 4            # slot 5 is SetEnabled: never called

# The answers the game understands (GOW3_VRR_AMD, gow3_vrr.h) and the words for the logs.
TEXTS = {
    'enabled': 'AMD: enabled (not proven active)',
    'capable': 'AMD: FreeSync possible on this screen, switched off in the driver',
    'off': 'AMD: no FreeSync on this screen',
}


class ProbeError(Exception):
    """The driver's library did not give an answer; the text says where it stopped."""


def _method(obj, slot, restype, *argtypes):
    """The virtual method in `slot` of the interface at address `obj`, bound to it."""
    table = ctypes.cast(ctypes.c_void_p(obj), ctypes.POINTER(ctypes.c_void_p))[0]
    address = ctypes.cast(ctypes.c_void_p(table), ctypes.POINTER(ctypes.c_void_p))[slot]
    function = ctypes.WINFUNCTYPE(restype, ctypes.c_void_p, *argtypes)(address)
    return lambda *args: function(obj, *args)


def _get(obj, slot, what, *args):
    """A method that hands back an interface through its last (out) argument."""
    out = ctypes.c_void_p()
    argtypes = [ctypes.c_uint if isinstance(a, int) else ctypes.c_void_p for a in args]
    result = _method(obj, slot, ctypes.c_int, *argtypes, ctypes.POINTER(ctypes.c_void_p))(*args, ctypes.byref(out))
    if result not in ADLX_OK or not out.value:
        raise ProbeError(f'{what}: result {result}')
    return out.value


def _flag(obj, slot):
    """IsSupported / IsEnabled: an adlx_bool (one byte) through a pointer; None when the call fails."""
    value = ctypes.c_uint64(0)  # room to spare around the one byte
    result = _method(obj, slot, ctypes.c_int, ctypes.c_void_p)(ctypes.byref(value))
    return bool(value.value & 0xff) if result in ADLX_OK else None


def query(library=None):
    """Asks the Radeon driver's ADLX library: {'displays': n, 'supported': a, 'enabled': b}; ProbeError.
    ONLY for the helper process (probe_main): it calls into a library this project could not test, and
    leaves it loaded and initialised. `library`: a full path, for the tests' stand-in library."""
    if sys.platform != 'win32' or ctypes.sizeof(ctypes.c_void_p) != 8:
        raise ProbeError('not 64-bit Windows')
    kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel32.LoadLibraryExW.restype = ctypes.c_void_p
    kernel32.LoadLibraryExW.argtypes = [ctypes.c_wchar_p, ctypes.c_void_p, ctypes.c_uint32]
    # The driver's own copy, from System32 only (0x800 LOAD_LIBRARY_SEARCH_SYSTEM32): never a file that
    # sits next to the launcher or on the search path.
    handle = kernel32.LoadLibraryExW(library or LIBRARY, None, 0 if library else 0x800)
    if not handle:
        raise ProbeError(f'{LIBRARY} not found (error {ctypes.get_last_error()})')
    try:
        initialize = ctypes.CDLL(library or LIBRARY, handle=handle).ADLXInitialize
    except AttributeError:
        raise ProbeError('ADLXInitialize not found') from None
    initialize.restype = ctypes.c_int
    initialize.argtypes = [ctypes.c_uint64, ctypes.POINTER(ctypes.c_void_p)]
    system = ctypes.c_void_p()
    result = initialize(ADLX_VERSION, ctypes.byref(system))
    if result not in ADLX_OK or not system.value:
        raise ProbeError(f'ADLXInitialize: result {result}')
    services = _get(system.value, SYSTEM_GET_DISPLAYS_SERVICES, 'GetDisplaysServices')
    displays = _get(services, SERVICES_GET_DISPLAYS, 'GetDisplays')
    count = _method(displays, LIST_SIZE, ctypes.c_uint)()
    if count > MAX_DISPLAYS:
        raise ProbeError(f'{count} displays')
    answer = {'displays': int(count), 'supported': 0, 'enabled': 0}
    for index in range(count):
        display = _get(displays, LIST_AT_DISPLAY, 'At', index)
        try:
            freesync = _get(services, SERVICES_GET_FREESYNC, 'GetFreeSync', ctypes.c_void_p(display))
        except ProbeError:
            continue  # no FreeSync object for this display: it counts as not supported
        if _flag(freesync, FREESYNC_IS_SUPPORTED):
            answer['supported'] += 1
            if _flag(freesync, FREESYNC_IS_ENABLED):
                answer['enabled'] += 1
    return answer


def probe_main(args, library=None):
    """--amd-vrr-probe <file>: query() as JSON in that file, then the process ends at once."""
    if len(args) != 1:
        return 2
    if sys.platform == 'win32':
        # No "has stopped working" window if the driver's library faults (SEM_FAILCRITICALERRORS |
        # SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX).
        ctypes.windll.kernel32.SetErrorMode(0x0001 | 0x0002 | 0x8000)
    try:
        answer = query(library)
    except ProbeError as error:
        answer = {'error': str(error)}
    except (OSError, ValueError, ctypes.ArgumentError) as error:
        answer = {'error': f'{type(error).__name__}: {error}'}
    Path(args[0]).write_text(json.dumps(answer), encoding='utf-8')
    if sys.platform == 'win32':
        # End here, without unloading anything: the library's own shutdown never runs (see the top).
        ctypes.windll.kernel32.TerminateProcess(ctypes.c_void_p(ctypes.windll.kernel32.GetCurrentProcess()), 0)
    return 0


def answer_of(result):
    """'enabled' / 'capable' / 'off' for the game, or None, and why in a few words.
    With several displays the answer must be the same for all of them: the library does not say which
    one is the game's screen."""
    if not isinstance(result, dict):
        return None, 'no answer'
    if result.get('error'):
        return None, str(result['error'])[:120]
    try:
        displays, supported, enabled = int(result['displays']), int(result['supported']), int(result['enabled'])
    except (KeyError, TypeError, ValueError):
        return None, 'an answer it does not understand'
    if displays <= 0 or not 0 <= enabled <= supported <= displays:
        return None, 'no display on the AMD card' if displays == 0 else 'an answer it does not understand'
    counts = f'{enabled} of {displays} display{"s" if displays != 1 else ""} enabled, {supported} can'
    if enabled == displays:
        return 'enabled', counts
    if supported == 0:
        return 'off', counts
    if enabled == 0 and supported == displays:
        return 'capable', counts
    return None, f'{counts}: the displays differ, so it cannot tell which is the game\'s'


def run_probe(core, timeout=PROBE_TIMEOUT, command=None):
    """Runs the helper process: (answer or None, text for the log). Never raises; never waits longer than
    `timeout`. `command`: the helper's command line without the file (tests)."""
    handle, name = tempfile.mkstemp(prefix='owl-amdvrr-', suffix='.json')
    os.close(handle)
    if command is None:
        command = [sys.executable] if core.FROZEN else [sys.executable, str(Path(__file__).resolve())]
        command = command + ['--amd-vrr-probe']
    started = time.monotonic()
    try:
        done = subprocess.run(command + [name], timeout=timeout, stdin=subprocess.DEVNULL, capture_output=True,
                              creationflags=core.NO_WINDOW)
        seconds = time.monotonic() - started
        text = Path(name).read_text(encoding='utf-8')
        if not text:
            return None, f'no answer (the helper process stopped with code {done.returncode} after {seconds:.1f} s)'
        answer, why = answer_of(json.loads(text))
        if answer:
            return answer, f'{TEXTS[answer]}; {why}; asked in a helper process, {seconds:.1f} s'
        return None, f'no answer ({why}); asked in a helper process, {seconds:.1f} s'
    except subprocess.TimeoutExpired:
        return None, f'no answer (the helper process did not answer in {timeout:g} s and was stopped)'
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        return None, f'no answer ({type(error).__name__})'
    finally:
        try:
            os.remove(name)
        except OSError:
            pass


def switched_on(settings, environ=None):
    """Off unless the player (or a tester) turned it on: launcher.json "amd_vrr_probe": true, or
    KZSF_AMD_VRR_PROBE=1."""
    environ = os.environ if environ is None else environ
    return bool(settings.get('amd_vrr_probe')) or environ.get('KZSF_AMD_VRR_PROBE') == '1'


def is_amd(card_name):
    name = (card_name or '').lower()
    return 'radeon' in name or 'amd' in name.split()


_asked = {}


def environment(core, settings, graphics, env):
    """Before the game starts: asks once per launcher session when it is switched on, the card is AMD,
    the player's own answer is Auto and nothing else has set the state; puts the answer into the game's
    environment (GOW3_VRR_AMD) and returns the line for game.log, or None when it did not ask."""
    env.pop('GOW3_VRR_AMD', None)
    if not core.WINDOWS or not switched_on(settings, env):
        return None
    if graphics.get('vrr_screen', 'auto') != 'auto' or env.get('GOW3_VRR'):
        return None
    try:
        card = core.graphics_card()[0]
    except Exception:  # noqa: BLE001 - whatever the card query does, the game still starts
        return None
    if not is_amd(card):
        return None
    if 'result' not in _asked:
        _asked['result'] = run_probe(core)
    answer, text = _asked['result']
    if answer:
        env['GOW3_VRR_AMD'] = answer
    return f'Variable refresh: {text}'


if __name__ == '__main__':
    if sys.argv[1:2] == ['--amd-vrr-probe']:
        sys.exit(probe_main(sys.argv[2:]))
    print(__doc__)
