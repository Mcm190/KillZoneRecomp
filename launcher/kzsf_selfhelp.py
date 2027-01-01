# SPDX-License-Identifier: GPL-2.0-or-later
"""Self-service help: the "Copy summary" button and what goes in it.

One click puts a short plain-text summary on the clipboard (OWL version, Windows, graphics card and driver,
memory, facts about the game files, the Check my setup findings, the last error line) so a player can paste it
in a GitHub issue without making the zip. Always English (the people reading an issue read English), scrubbed
like the support file (kzsf_report.scrub: user name, PC name, addresses), and NEVER file contents: the game
files appear only as sizes and SHA-256 hashes (scripts/game_facts.py).

core is the kzsf_launcher module. Nothing here is sent anywhere: the text only goes to the clipboard.
"""
import os
from pathlib import Path
import subprocess
import sys

import kzsf_health
import kzsf_platform
import kzsf_report

TEXTS = {
    'es': {
        'summary_button': 'Copiar resumen',
        'summary_copied': 'Resumen copiado. Pégalo en tu issue de GitHub (Ctrl+V).',
        'summary_select': 'No se pudo usar el portapapeles. Selecciona este texto, cópialo y pégalo en tu issue de '
                          'GitHub:\n\n{text}',
        'summary_help': 'Copia al portapapeles un resumen corto (versión de OWL, Windows, tarjeta gráfica, memoria, '
                        'datos de los archivos del juego y el último error) para pegarlo en un issue. No envía nada '
                        'ni incluye archivos del juego.',
    },
    'en': {
        'summary_button': 'Copy summary',
        'summary_copied': 'Summary copied. Paste it in your GitHub issue (Ctrl+V).',
        'summary_select': 'The clipboard could not be used. Select this text, copy it and paste it in your GitHub '
                          'issue:\n\n{text}',
        'summary_help': 'Copies a short summary (OWL version, Windows, graphics card, memory, facts about the game '
                        'files and the last error) to the clipboard, to paste in an issue. Nothing is sent and no '
                        'game file is included.',
    },
}
ERROR_LINE_CAP = 300
SKIP_PREFIXES = ('GPU [', 'GPU:')   # the Vulkan driver's extension warnings fill every errors.log


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def texts(core):
    """The page's own words (T('sh_...'))."""
    return {'sh_' + key: tr(core, key) for key in TEXTS['en'] if key != 'summary_select'}


def last_run(core):
    """The newest run folder with a game.log or errors.log (user/logs/<run>), or None."""
    root = Path(core.USER_DIR) / 'logs'
    try:
        runs = sorted((p for p in root.iterdir() if p.is_dir()), key=lambda p: p.name, reverse=True)
    except OSError:
        return None
    return next((p for p in runs if (p / 'game.log').is_file() or (p / 'errors.log').is_file()), None)


def last_error_line(run_dir):
    """The last meaningful line of the run's errors.log (not the graphics driver's warnings), else the last STOP /
    fatal line of game.log, else ''."""
    if not run_dir:
        return ''
    for name in ('errors.log', 'game.log'):
        try:
            text = (Path(run_dir) / name).read_text(encoding='utf-8', errors='replace')[-200000:]
        except OSError:
            continue
        lines = [line.strip() for line in text.splitlines() if line.strip()]
        if name == 'errors.log':
            lines = [line for line in lines if not line.startswith(SKIP_PREFIXES)]
        else:
            lines = [line for line in lines if line.startswith(('STOP:', 'Game fatal error', 'Runtime: STOP'))
                     or 'first unsupported PS4 import' in line]
        if lines:
            return lines[-1][:ERROR_LINE_CAP]
    return ''


def summary_text(core, settings, graphics, run_dir=None, results=None):
    """The summary as one scrubbed plain-text block. results: Check my setup results (a kzsf_health.view dict) when
    the page already has them, else they are run now (no window)."""
    lines = [f'OWL {kzsf_platform.shown_version(core)}' + (' (RecompLauncher)' if os.environ.get('RECOMPLAUNCHER') else '')]
    try:
        lines.append(kzsf_report.system_text(core).strip())
    except Exception as error:  # noqa: BLE001  (the summary goes out without it)
        lines.append(f'System facts unavailable ({type(error).__name__})')
    try:
        import guest_memory
        status = guest_memory.memory_status()
        if status:
            lines.append(f"Memory: RAM {status['ram'] // 1024} GB ({status['ram_free'] / 1024:.1f} free), commit limit "
                         f"{status['commit_limit'] / 1024:.1f} GB ({status['commit_free'] / 1024:.1f} free)")
    except Exception:  # noqa: BLE001
        pass
    try:
        lines.extend(kzsf_health.facts_report(core, settings))
    except Exception as error:  # noqa: BLE001
        lines.append(f'Game files: could not be read ({type(error).__name__})')
    game, update = str(settings.get('game_dir') or ''), str(settings.get('update_dir') or '')
    where = ', '.join(f'{name} {"on a network share" if p.startswith(chr(92) * 2) else "local"}'
                      for name, p in (('game', game), ('update', update)) if p)
    lines.append(f'Folders: {where or "none chosen"}; OWL folder path length {len(str(core.PORT_DIR))}')
    try:
        shown = results or kzsf_health.view(core, kzsf_health.run_checks(
            kzsf_health.Context(core, settings, graphics, 'web')))
        findings = [item for item in shown['items'] if item['status'] != 'ok']
        lines.append(f"Check my setup: {len(findings)} finding(s)" + (':' if findings else ''))
        lines.extend(f"- [{item['status'].upper()}] {item['title']}: {item['detail']}"[:400] for item in findings)
    except Exception as error:  # noqa: BLE001
        lines.append(f'Check my setup: failed ({type(error).__name__})')
    error_line = last_error_line(run_dir if run_dir is not None else last_run(core))
    lines.append(f'Last error line: {error_line}' if error_line else 'Last error line: none (no error logged)')
    text = '\n'.join(lines) + '\n'
    try:
        text = kzsf_report.scrub_all(text, kzsf_report.folder_roots(core, settings))
    except Exception:  # noqa: BLE001
        text = kzsf_report.scrub(text)
    return text


def copy_to_clipboard(text):
    """Puts text on the clipboard: Windows through the API (Unicode text), else xclip / wl-copy / pbcopy when one is
    there. True when it worked, False otherwise (the page then shows the text to select)."""
    try:
        if sys.platform == 'win32':
            import ctypes
            from ctypes import wintypes
            user32, kernel32 = ctypes.WinDLL('user32', use_last_error=True), ctypes.WinDLL('kernel32', use_last_error=True)
            user32.OpenClipboard.argtypes = [wintypes.HWND]
            user32.SetClipboardData.argtypes = [wintypes.UINT, wintypes.HANDLE]
            user32.SetClipboardData.restype = wintypes.HANDLE
            kernel32.GlobalAlloc.argtypes = [wintypes.UINT, ctypes.c_size_t]
            kernel32.GlobalAlloc.restype = wintypes.HGLOBAL
            kernel32.GlobalLock.argtypes = [wintypes.HGLOBAL]
            kernel32.GlobalLock.restype = wintypes.LPVOID
            kernel32.GlobalUnlock.argtypes = [wintypes.HGLOBAL]
            data = (text.replace('\r\n', '\n').replace('\n', '\r\n') + '\0').encode('utf-16-le')
            handle = kernel32.GlobalAlloc(0x0002, len(data))  # GMEM_MOVEABLE
            if not handle:
                return False
            pointer = kernel32.GlobalLock(handle)
            ctypes.memmove(pointer, data, len(data))
            kernel32.GlobalUnlock(handle)
            for _ in range(10):  # another program may hold the clipboard for a moment
                if user32.OpenClipboard(None):
                    break
                import time
                time.sleep(0.05)
            else:
                return False
            try:
                user32.EmptyClipboard()
                return bool(user32.SetClipboardData(13, handle))  # CF_UNICODETEXT; the system owns the memory now
            finally:
                user32.CloseClipboard()
        for command in (['pbcopy'], ['wl-copy'], ['xclip', '-selection', 'clipboard']):
            try:
                subprocess.run(command, input=text.encode('utf-8'), check=True, timeout=5,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                return True
            except (OSError, subprocess.SubprocessError):
                continue
    except Exception:  # noqa: BLE001
        pass
    return False
