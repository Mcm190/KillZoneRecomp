"""Starts a script in a process that refuses to follow links made by a standard user (Windows "redirection trust"),
the setting behind issue #24: a read through a junction or symlink fails with [Errno 22] Invalid argument."""
import ctypes, runpy, sys
class Policy(ctypes.Structure):
    _fields_ = [('Flags', ctypes.c_uint32)]
ctypes.windll.kernel32.SetProcessMitigationPolicy(16, ctypes.byref(Policy(Flags=1)), 4)
script = sys.argv[1]
sys.argv = sys.argv[1:]
sys.path.insert(0, str(__import__('pathlib').Path(script).parent))
runpy.run_path(script, run_name='__main__')
