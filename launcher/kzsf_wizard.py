# SPDX-License-Identifier: GPL-2.0-or-later
"""First-run setup and the 60-second test's results and history (backlog B08 + B44,
owl-tools/research/FIRST-RUN-WIZARD.md, WAVE2-LAUNCHER.md).

The wizard is steps as data; both launcher looks only draw them (web/wave2.js):
  1. folder  - the game folder (the Home chooser; done when check_game is ok)
  2. check   - "Check my setup" (kzsf_health): problems and warnings, never blocking
  3. test    - the 60-second test (kzsf_tune), or skip it and take the settings from the card alone
  4. result  - the settings for this PC with why, "Use these settings" / "Keep mine"
  5. done    - "Press PLAY"
Shown once to a new player (launcher.json wizard_done); a player who already has a working game folder when
this version first starts never sees it unless they ask (Advanced > Setup > "Run setup again").

Every finished test is one file in user/benchmarks/ (YYYYMMDD-HHMMSS.json): the PC (graphics card, driver,
processor, screen), what was measured, the settings picked and whether they were used. The results page lists
them newest first and says what changed since the run before, so a player can test again after an upgrade.
Nothing leaves the PC; the copy-able summary goes through kzsf_report.scrub (no names, no paths).
core is the kzsf_launcher module.
"""
import datetime
import json
import os
from pathlib import Path

import kzsf_platform
import kzsf_tune

FOLDER = 'benchmarks'
SHOWN = 30               # history entries the page lists
KEYS = ('wizard_done',)  # the launcher.json keys this module writes (with the chosen settings on "Use these")

TEXTS = {
    'es': {
        'title': 'Configuración inicial',
        'again': 'Volver a hacer la configuración inicial',
        'again_help': 'Comprueba el PC, hace la prueba de 60 segundos y propone ajustes. Nada cambia sin tu clic.',
        'again_button': 'Configuración inicial…',
        'sec': 'Configuración',
        'step_folder': 'Carpeta del juego', 'step_check': 'Comprobar mi PC', 'step_test': 'Prueba de 60 segundos',
        'step_result': 'Ajustes para este PC', 'step_done': 'Listo',
        'folder_ok': 'Juego encontrado: {folder}', 'folder_todo': 'Elige la carpeta del juego en Inicio.',
        'check_ok': 'Todo en orden.', 'check_found': '{summary}. Puedes seguir igualmente; los arreglos están en '
                                                     '«Comprobar mi PC».',
        'test_text': 'OWL abre el juego, entra solo en Botzone sin conexión y mide 60 segundos (unos {minutes} '
                     'minutos en total; la primera vez más, mientras prepara los shaders). Tu pantalla es de {hz}.',
        'test_skip_text': 'Sin la prueba, los ajustes salen de la tarjeta gráfica y su memoria.',
        'test_needs_game': 'La prueba necesita la carpeta del juego: elígela en Inicio y vuelve a abrir la '
                           'configuración en Avanzado > Configuración.',
        'hz_unknown': 'frecuencia desconocida',
        'run': 'Hacer la prueba', 'skip': 'Saltar la prueba', 'next': 'Siguiente', 'back': 'Atrás',
        'close': 'Cerrar', 'stop': 'Parar',
        'use': 'Usar estos ajustes', 'keep': 'Dejar los míos', 'used': 'Ajustes aplicados. Avanzado > '
                                                                     'Configuración > Resultados… > Deshacer pone '
                                                                     'los anteriores.',
        'undo': 'Deshacer', 'undone': 'Tus ajustes de antes están de vuelta.',
        'copy': 'Copiar resumen', 'copied': 'Resumen copiado.', 'copy_by_hand': 'Pulsa Ctrl+C para copiar el texto marcado.',
        'done_text': 'Listo. Pulsa JUGAR. Puedes repetir todo esto en Avanzado > Configuración.',
        'history': 'Pruebas anteriores', 'none': 'Todavía no hay pruebas.',
        'changed': 'Desde la prueba anterior: {what}.',
        'screen': 'Pantalla: {hz}', 'hz': '{hz} Hz',
        'pack_offer': 'Tienes el pack de texturas con IA instalado: «Usar estos ajustes» lo activa.',
        'results': 'Resultados de la prueba',
        'results_label': 'Resultados de la prueba de 60 segundos',
        'results_help': 'La última prueba, las anteriores para comparar tras un cambio de PC o de driver, y un '
                        'resumen para copiar.',
        'results_button': 'Resultados…',
        'col_date': 'Fecha', 'col_pc': 'Tarjeta gráfica', 'col_settings': 'Ajustes', 'col_fps': 'FPS',
        'col_low': '1 % bajo',
        'applied_yes': 'usados',
    },
    'en': {
        'title': 'First setup',
        'again': 'Run the first setup again',
        'again_help': 'Checks the PC, runs the 60-second test and suggests settings. Nothing changes without your '
                      'click.',
        'again_button': 'First setup…',
        'sec': 'Setup',
        'step_folder': 'Game folder', 'step_check': 'Check my setup', 'step_test': '60-second test',
        'step_result': 'Settings for this PC', 'step_done': 'Done',
        'folder_ok': 'Game found: {folder}', 'folder_todo': 'Choose the game folder on Home.',
        'check_ok': 'Everything is in order.', 'check_found': '{summary}. You can go on anyway; the fixes are in '
                                                              '"Check my setup".',
        'test_text': 'OWL opens the game, goes into Offline Botzone by itself and measures 60 seconds (about '
                     '{minutes} minutes in all; longer the first time, while it prepares the shaders). Your screen runs at {hz}.',
        'test_skip_text': 'Without the test, the settings come from the graphics card and its memory.',
        'test_needs_game': 'The test needs the game folder: choose it on Home, then open the setup again from '
                           'Advanced > Setup.',
        'hz_unknown': 'an unknown refresh rate',
        'run': 'Run the test', 'skip': 'Skip the test', 'next': 'Next', 'back': 'Back', 'close': 'Close',
        'stop': 'Stop',
        'use': 'Use these settings', 'keep': 'Keep mine', 'used': 'Settings applied. Advanced > Setup > '
                                                                  'Results… > Undo puts the old ones back.',
        'undo': 'Undo', 'undone': 'Your settings from before are back.',
        'copy': 'Copy summary', 'copied': 'Summary copied.', 'copy_by_hand': 'Press Ctrl+C to copy the marked text.',
        'done_text': 'Done. Press PLAY. You can run all of this again from Advanced > Setup.',
        'history': 'Earlier tests', 'none': 'No test yet.',
        'changed': 'Since the test before: {what}.',
        'screen': 'Screen: {hz}', 'hz': '{hz} Hz',
        'pack_offer': 'You have the AI texture pack installed: "Use these settings" turns it on.',
        'results': 'Test results',
        'results_label': '60-second test results',
        'results_help': 'The last test, earlier ones to compare after a PC or driver change, and a summary to copy.',
        'results_button': 'Results…',
        'col_date': 'Date', 'col_pc': 'Graphics card', 'col_settings': 'Settings', 'col_fps': 'FPS',
        'col_low': '1% low',
        'applied_yes': 'used',
    },
}


def tr(core, key, **values):
    text = TEXTS.get(getattr(core, 'LANG', 'en'), TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def texts(core):
    """The page's strings, prefixed wz_ (and the test's own, tn_)."""
    out = {'wz_' + k: tr(core, k) for k in TEXTS['en']}
    out.update({'tn_' + k: kzsf_tune.tr(core, k) for k in kzsf_tune.TEXTS['en'] if '{' not in kzsf_tune.TEXTS['en'][k]})
    return out


# -- when to show it ------------------------------------------------------------------------------

def first_start(settings, game_ok):
    """(show the wizard now?, launcher.json changes). A player whose game folder already works when this version
    first starts is an existing player: wizard_done is set and nothing is shown."""
    if os.environ.get('KZSF_NO_DIALOGS'):
        return False, {}
    if 'wizard_done' in settings:
        return not settings.get('wizard_done'), {}
    if game_ok:
        return False, {'wizard_done': True}
    return True, {'wizard_done': False}


# -- the steps ------------------------------------------------------------------------------------

def steps(core, settings, game_ok, health, hz, last=None):
    """[{'id', 'title', 'state': 'ok' | 'warn' | 'todo', 'text'}] in order. health: kzsf_health.view() or None
    (not run yet). last: the newest history entry (the result step shows it)."""
    out = [{'id': 'folder', 'title': tr(core, 'step_folder'), 'state': 'ok' if game_ok else 'todo',
            'text': tr(core, 'folder_ok', folder=settings.get('game_dir', '')) if game_ok else tr(core, 'folder_todo')}]
    if health is None:
        out.append({'id': 'check', 'title': tr(core, 'step_check'), 'state': 'todo', 'text': ''})
    else:
        level = health.get('level')
        out.append({'id': 'check', 'title': tr(core, 'step_check'), 'state': 'ok' if level == 'ok' else 'warn',
                    'text': tr(core, 'check_ok') if level == 'ok' else tr(core, 'check_found',
                                                                           summary=health.get('summary', ''))})
    out.append({'id': 'test', 'title': tr(core, 'step_test'),
                'state': 'ok' if last and last.get('kind') == 'test' and not last.get('failure') else 'todo',
                'text': tr(core, 'test_text', minutes=kzsf_tune.minutes(),
                           hz=tr(core, 'hz', hz=hz) if hz else tr(core, 'hz_unknown'))
                + ' ' + tr(core, 'test_skip_text') + ('' if game_ok else ' ' + tr(core, 'test_needs_game'))})
    out.append({'id': 'result', 'title': tr(core, 'step_result'), 'state': 'ok' if last else 'todo', 'text': ''})
    out.append({'id': 'done', 'title': tr(core, 'step_done'), 'state': 'todo', 'text': tr(core, 'done_text')})
    return out


# -- history: user/benchmarks/*.json --------------------------------------------------------------

def folder(core):
    return Path(core.USER_DIR) / FOLDER


def make_entry(core, the_pc, system, result, rec, now=None):
    """One test (or a rules-only pick: result None) as it is saved."""
    now = now or datetime.datetime.now()
    m = (result or {}).get('measure') or None
    setup = (result or {}).get('setup')
    return {
        'version': 1, 'kind': 'test' if result else 'rules', 'date': now.strftime('%Y-%m-%d %H:%M'),
        'id': now.strftime('%Y%m%d-%H%M%S'), 'owl': kzsf_platform.build_version(core),
        'gpu': the_pc.get('name', ''), 'vram_mb': the_pc.get('mb'), 'hz': the_pc.get('hz'),
        'desktop': 'x'.join(map(str, the_pc['desktop'])) if the_pc.get('desktop') else '',
        'cpu': system.get('cpu', ''), 'windows': system.get('windows', ''), 'driver': system.get('driver', ''),
        'scene': f'Offline Botzone tile {kzsf_tune.TILE} ({(result or {}).get("map") or "?"}), '
                 f'{kzsf_tune.MEASURE_SECONDS} s' if result else '',
        'tested': kzsf_tune.summary_text(core, {**setup, 'method': rec.get('method')}) if setup else '',
        'failure': (result or {}).get('failure'), 'code': (result or {}).get('code'),
        'measure': m, 'deaths': (result or {}).get('deaths'),
        'pick': kzsf_tune.summary_text(core, rec), 'lines': [line['text'] for line in rec.get('lines', [])],
        'line_kinds': [line['kind'] for line in rec.get('lines', [])],
        'expect': rec.get('expect'),
        'apply': {'settings': rec['settings'], 'graphics': rec['graphics']},
        'applied': False,
    }


def save(core, entry):
    """Writes the entry as user/benchmarks/<id>.json (never over another file). Returns the path."""
    base = folder(core)
    base.mkdir(parents=True, exist_ok=True)
    for n in range(1, 100):
        path = base / (entry['id'] + ('' if n == 1 else f'-{n}') + '.json')
        try:
            with open(path, 'x', encoding='utf-8') as f:
                json.dump(entry, f, indent=1, ensure_ascii=False)
                f.write('\n')
            entry['file'] = path.name
            return path
        except FileExistsError:
            continue
    raise OSError('no free name in ' + str(base))


def mark_applied(core, entry):
    """Records "Use these settings" in the entry's own file."""
    path = folder(core) / entry.get('file', '')
    try:
        data = json.loads(path.read_text(encoding='utf-8'))
        data['applied'] = True
        tmp = path.with_suffix('.tmp')
        tmp.write_text(json.dumps(data, indent=1, ensure_ascii=False) + '\n', encoding='utf-8')
        os.replace(tmp, path)
        return True
    except (OSError, ValueError):
        return False


def _order(path):
    """'20261225-140200-2.json' after '20261225-140200.json' (the second test of that second)."""
    stem, _, n = path.stem.partition('-')[2].partition('-')
    return path.stem[:8], stem, int(n) if n.isdigit() else 1


def history(core, limit=SHOWN):
    """The saved tests, newest first ([] when none; unreadable files are skipped)."""
    base = folder(core)
    try:
        names = sorted(base.glob('*.json'), key=_order, reverse=True)
    except OSError:
        return []
    out = []
    for path in names:
        try:
            data = json.loads(path.read_text(encoding='utf-8'))
        except (OSError, ValueError):
            continue
        if isinstance(data, dict) and data.get('version') == 1:
            data['file'] = path.name
            out.append(data)
        if len(out) >= limit:
            break
    return out


def changes(entry, previous):
    """What differs from the test before: OWL, graphics card, driver, screen, and the frame rate."""
    if not previous:
        return []
    out = []
    for key, label in (('owl', 'OWL'), ('gpu', ''), ('driver', 'driver'), ('hz', '')):
        a, b = previous.get(key), entry.get(key)
        if a and b and a != b:
            unit = ' Hz' if key == 'hz' else ''
            out.append(f'{label + " " if label else ""}{a}{unit} → {b}{unit}')
    m0, m1 = previous.get('measure') or {}, entry.get('measure') or {}
    if m0.get('fps') and m1.get('fps') and previous.get('tested') == entry.get('tested'):
        out.append(f"{m0['fps']:.0f} → {m1['fps']:.0f} FPS (1% low {m0.get('low1') or 0:.0f} → "
                   f"{m1.get('low1') or 0:.0f}) with the same settings")
    elif m0.get('fps') and m1.get('fps'):
        out.append(f"{m0['fps']:.0f} → {m1['fps']:.0f} FPS (other settings tested)")
    return out


def summary_text(entry, previous=None):
    """The copy-able summary (English, for a forum post or a bug report; names and paths taken out)."""
    m = entry.get('measure') or {}
    lines = [f"Killzone Shadow Fall OWL {entry.get('owl')} - 60-second test, {entry.get('date')}",
             f"GPU: {entry.get('gpu', '')}" + (f" ({entry['vram_mb'] / 1024:.0f} GB)" if entry.get('vram_mb') else '')
             + (f", driver {entry['driver']}" if entry.get('driver') else ''),
             f"CPU: {entry.get('cpu', '')}", f"Windows: {entry.get('windows', '')}",
             f"Screen: {entry.get('desktop') or '?'} at {entry.get('hz') or '?'} Hz"]
    if entry.get('kind') == 'test':
        lines.append(f"Scene: {entry.get('scene', '')}")
        lines.append(f"Tested: {entry.get('tested', '')}")
        if m.get('fps') is not None:
            lines.append(f"Result: {m['fps']:.1f} FPS average, 1% low {m.get('low1') or 0:.1f}, GPU busy "
                         f"{m.get('gpu_busy') if m.get('gpu_busy') is not None else '?'}%, compile waits "
                         f"{m.get('waits', 0)}, video memory refusals {m.get('vram', 0)}")
        else:
            lines.append(f"Result: not measured ({entry.get('failure') or '?'})")
    else:
        lines.append('Not measured: settings from the graphics card only.')
    lines.append(f"Picked: {entry.get('pick', '')}" + (' (used)' if entry.get('applied') else ''))
    lines += [f'  - {line}' for line in entry.get('lines', [])]
    if previous:
        what = changes(entry, previous)
        if what:
            lines.append('Since the test before: ' + '; '.join(what))
    text = '\n'.join(lines) + '\n'
    try:
        import kzsf_report
        return kzsf_report.scrub(text)
    except ImportError:
        return text


def view(core, settings, game_ok, health, hz, running=False):
    """Everything the wizard and the results page draw."""
    entries = history(core)
    last = entries[0] if entries else None
    previous = entries[1] if len(entries) > 1 else None
    return {
        'steps': steps(core, settings, game_ok, health, hz, last), 'last': last, 'history': entries[1:],
        'changed': changes(last, previous) if last else [], 'running': running, 'hz': hz,
        'summary': summary_text(last, previous) if last else '',
        'pack_offer': bool(last and last.get('apply', {}).get('graphics', {}).get('texture_pack', '0') not in ('0', '')),
        'texts': texts(core),
    }
