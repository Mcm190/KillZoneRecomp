# SPDX-License-Identifier: GPL-2.0-or-later
"""The page calls of the first setup, the 60-second test and the previous version (kzsf_wizard, kzsf_tune,
kzsf_keep; web/wave2.js). A mixin of kzsf_web.Api: it uses the Api's _core, _settings, _graphics, _process,
_health, _card(), _emit(), _values(), _pages(), _fps_view() and get_state(), and adds nothing to its __init__
(every attribute it keeps starts with _w2 and is made on first use). Both launcher looks use the same calls.
"""
import json
import os
import sys
import threading
import urllib.request
import zipfile
from pathlib import Path

import kzsf_bench
import kzsf_fps
import kzsf_health
import kzsf_keep
import kzsf_linux_notes
import kzsf_tune
import kzsf_undo
import kzsf_wizard

UNDO_NAME = 'tune'
GRAPHICS_EXTRA = ('texture_pack',)   # settings.ini keys the pick may write that GRAPHICS_DEFAULTS does not list


def tune_enabled():
    """The 60-second test can be turned off with KZSF_TUNE=0 (the wizard then offers the card-only settings)."""
    return os.environ.get('KZSF_TUNE', '1') != '0'


class Wave2Api:
    # -- state the page gets at start (kzsf_web.Api.get_state) ----------------------------------------

    def _w2_state(self):
        c = self._core
        ok = self._w2_game_ok()
        show, change = kzsf_wizard.first_start(self._settings, ok)
        if change:
            self._settings.update(change)
            try:
                c.save_launcher(self._settings)
            except OSError:
                pass
        note = None if c.RECOMPLAUNCHER else kzsf_keep.update_note(c, self._settings)
        failed = kzsf_keep.failed_back(c)
        return {'wizard': bool(show), 'kept_note': note, 'back_failed': failed}

    def _w2_game_ok(self):
        try:
            ok, _, _ = self._core.check_game(self._settings.get('game_dir', ''), self._settings.get('update_dir', ''))
        except (OSError, ValueError, KeyError):
            ok = False
        return bool(ok)

    def _w2_advanced(self):
        """The Advanced page section Setup: run the first setup again."""
        c = self._core
        t = lambda k: kzsf_wizard.tr(c, k)  # noqa: E731
        return [{'title': t('sec'), 'items': [
            {'type': 'button', 'label': t('again'), 'help': t('again_help'), 'button': t('again_button'),
             'id': 'wizard', 'icon': 'bolt'},
            {'type': 'button', 'label': t('results_label'), 'help': t('results_help'), 'button': t('results_button'),
             'id': 'tune_results', 'icon': 'bolt'}]}]

    def _w2_keep_items(self):
        """The "Go back to OWL <version>" entry of Advanced > Previous version (kept copy, or a download of the
        previous release; with neither known yet the button asks GitHub after the click)."""
        c = self._core
        info = kzsf_keep.item(c, getattr(self, '_w2_previous', None))
        return [{'type': 'button', 'label': info['label'], 'help': info['help'], 'button': info['button'],
                 'id': 'go_back', 'icon': 'reset'}]

    # -- the wizard and the results page ---------------------------------------------------------------

    def _w2_pc(self):
        c = self._core
        return kzsf_tune.pc(c, self._card(), hz=kzsf_fps.refresh_hz(c), desktop=kzsf_tune.desktop_size())

    def _w2_running(self):
        thread = getattr(self, '_w2_thread', None)
        return thread is not None and thread.is_alive()

    def wizard_view(self):
        c = self._core
        view = kzsf_wizard.view(c, self._settings, self._w2_game_ok(), self._health, kzsf_fps.refresh_hz(c),
                                self._w2_running())
        view['can_test'] = tune_enabled() and self._w2_game_ok()
        view['can_undo'] = kzsf_undo.has_copy(c, UNDO_NAME)
        view['platform_note'] = kzsf_linux_notes.wizard_note(c.LANG)  # '' on Windows
        view['health_items'] = [{k: i.get(k, '') for k in ('title', 'detail', 'fix', 'status')}
                                for i in (self._health or {}).get('items', []) if i.get('status') != 'ok']
        return view

    def wizard_check(self):
        """Check my setup, for the wizard's second step (the same checks as the Check page)."""
        c = self._core
        self._health = kzsf_health.check_all(c, dict(self._settings), dict(self._graphics), 'web')
        return self.wizard_view()

    def wizard_finish(self):
        self._settings['wizard_done'] = True
        self._core.save_launcher(self._settings)
        return {}

    def tune_skip(self):
        """No test: the settings from the card alone, kept as a 'rules' entry so the results page shows them."""
        c = self._core
        the_pc = self._w2_pc()
        rec = kzsf_tune.recommend(c, the_pc, dict(self._settings), None, kzsf_tune.installed_packs(c),
                                  self._graphics.get('texture_pack', '0'))
        entry = kzsf_wizard.make_entry(c, the_pc, self._w2_system(), None, rec)
        kzsf_wizard.save(c, entry)
        return self.wizard_view()

    def _w2_system(self):
        try:
            import kzsf_report
            gpus = kzsf_report.gpu_list()
            first = gpus[0] if gpus else ''
            driver = first.split(', driver ', 1)[1].split(',')[0] if ', driver ' in first else ''
            return {'cpu': kzsf_report.cpu_name(), 'windows': kzsf_report.windows_version(), 'driver': driver}
        except Exception:  # noqa: BLE001 - the history must be written even without these
            return {}

    def tune_run(self):
        """Starts the 60-second test in the background: 'wave2' events {'kind': 'tune', ...}."""
        c = self._core
        if not tune_enabled():
            return {'error': 'The 60-second test is turned off (KZSF_TUNE=0).'}
        if not self._w2_game_ok():
            return {'error': kzsf_wizard.tr(c, 'test_needs_game')}
        if self._process is not None or self._w2_running() or (
                getattr(self, '_bench_thread', None) is not None and self._bench_thread.is_alive()):
            return {'error': kzsf_keep.tr(c, 'busy')}
        the_pc = self._w2_pc()
        setup = kzsf_tune.test_setup(c, the_pc, dict(self._settings))
        self._w2_stop = threading.Event()
        driver = kzsf_tune.BotzoneDriver(c, self._w2_stop)
        settings, graphics = dict(self._settings), dict(self._graphics)

        def progress(step):
            self._emit('wave2', {'kind': 'tune', 'running': True,
                                 'text': kzsf_tune.tr(c, 'running', what=kzsf_tune.tr(c, step))})

        def work():
            error = None
            try:
                result = kzsf_tune.QuickRunner(c, driver, setup, settings, graphics, progress).run()
                if result.get('failure') != 'stopped':
                    rec = kzsf_tune.recommend(c, the_pc, settings, result.get('measure'),
                                              kzsf_tune.installed_packs(c), graphics.get('texture_pack', '0'), setup)
                    entry = kzsf_wizard.make_entry(c, the_pc, self._w2_system(), result, rec)
                    kzsf_wizard.save(c, entry)
                    if result.get('failure'):
                        code = result.get('code')
                        error = kzsf_tune.tr(c, result['failure'], code=code if code is not None else '?')
            except Exception as e:  # noqa: BLE001 - the page must hear the end of the run
                error = f'{type(e).__name__}: {e}'
            self._emit('wave2', {'kind': 'tune', 'running': False, 'error': error, 'view': self.wizard_view()})
        self._w2_thread = threading.Thread(target=work, daemon=True)
        self._w2_thread.start()
        return {'started': True, 'text': kzsf_tune.tr(c, 'running', what=kzsf_tune.tr(c, 'step_start'))}

    def tune_stop(self):
        stop = getattr(self, '_w2_stop', None)
        if stop is not None:
            stop.set()
        return {}

    def tune_apply(self, file=''):
        """Puts a test's pick into the options (kzsf_undo keeps the files before, for "Undo")."""
        c = self._core
        entries = kzsf_wizard.history(c)
        entry = next((e for e in entries if e.get('file') == file), entries[0] if entries else None)
        apply = (entry or {}).get('apply')
        if not apply:
            return {'error': kzsf_tune.tr(c, 'nodata')}
        if self._process is not None:
            return {'error': c.tr('busy_running')}
        c.save_launcher(self._settings)
        c.save_graphics(dict(self._graphics))
        undo = kzsf_undo.keep_before(c, UNDO_NAME)
        allowed_json = set(c.LAUNCHER_DEFAULTS) | {'frame_gen'}
        self._settings.update({k: v for k, v in (apply.get('settings') or {}).items() if k in allowed_json})
        self._settings['graphics_preset'] = 'custom'
        self._settings['wizard_done'] = True
        c.save_launcher(self._settings)
        graphics = {k: str(v) for k, v in (apply.get('graphics') or {}).items()
                    if k in c.GRAPHICS_DEFAULTS or k in GRAPHICS_EXTRA}
        if graphics:
            self._graphics.update(graphics)
            c.save_graphics(graphics)
        kzsf_wizard.mark_applied(c, entry)
        return {'values': self._values(), 'pages': self._pages(), 'fps': self._fps_view(), 'undo': undo,
                'text': kzsf_wizard.tr(c, 'used'), 'view': self.wizard_view()}

    def tune_undo(self):
        c = self._core
        if self._process is not None:
            return {'error': c.tr('busy_running')}
        if not kzsf_undo.has_copy(c, UNDO_NAME):
            return {'error': kzsf_bench.tr(c, 'undo_none')}
        done = kzsf_undo.restore(c, UNDO_NAME)
        if done:
            kzsf_undo.drop(c, UNDO_NAME)
        self._settings = c.load_launcher()
        self._graphics = c.load_graphics()
        return {'state': self.get_state(), 'ok': done,
                'text': kzsf_wizard.tr(c, 'undone') if done else kzsf_bench.tr(c, 'undo_failed')}

    def tune_summary(self, file=''):
        """The copy-able text of one test (the page puts it on the clipboard)."""
        entries = kzsf_wizard.history(self._core)
        for i, entry in enumerate(entries):
            if entry.get('file') == file or not file:
                return {'text': kzsf_wizard.summary_text(entry, entries[i + 1] if i + 1 < len(entries) else None)}
        return {'text': ''}

    # -- the previous version (kzsf_keep) --------------------------------------------------------------

    def keep_info(self):
        """The go-back dialog for the newest kept copy, or the download offer when there is none."""
        c = self._core
        if self._process is not None:
            return {'error': kzsf_keep.tr(c, 'busy')}
        entry = kzsf_keep.newest_kept(c)
        if entry:
            plan = kzsf_keep.plan_back(c, entry)
            if not plan['ok']:
                return {'error': kzsf_keep.tr(c, 'no_space', need=c.human_size(plan['space']['need']),
                                              drive=plan['space']['drive'],
                                              free=c.human_size(plan['space']['free']))}
            return {'state': 'kept', 'version': entry['version'], 'text': plan['text'], 'choices': plan['choices'],
                    'space': plan['space_text'], 'go': kzsf_keep.tr(c, 'go', version=entry['version']),
                    'cancel': kzsf_keep.tr(c, 'cancel')}
        release = self._w2_previous_release()
        if isinstance(release, str):
            return {'error': release}
        if not release:
            return {'error': kzsf_keep.tr(c, 'fetch_none')}
        self._w2_release = release
        return {'state': 'fetch', 'version': release['version'], 'text': kzsf_keep.fetch_text(c, release),
                'go': kzsf_keep.tr(c, 'fetch_go'), 'cancel': kzsf_keep.tr(c, 'cancel'),
                'bad': release['sha256'] == 'mismatch'}

    def _w2_previous_release(self):
        """The previous release from GitHub (asked only after the player's click); a text on failure."""
        import kzsf_update
        c = self._core
        request = urllib.request.Request(kzsf_update.RELEASES_API, headers={
            'User-Agent': kzsf_update.USER_AGENT, 'Accept': 'application/vnd.github+json'})
        try:
            with urllib.request.urlopen(request, timeout=10) as response:
                releases = json.load(response)
        except (OSError, ValueError) as error:
            return kzsf_keep.tr(c, 'fetch_failed', error=error)
        found = kzsf_keep.previous_release(releases, c.OWL_VERSION)
        if found:
            self._w2_previous = found['version']
        return found

    def keep_fetch(self):
        """Downloads the previous release as a kept copy: 'wave2' events {'kind': 'fetch', ...}."""
        import kzsf_update
        c = self._core
        release = getattr(self, '_w2_release', None)
        if not release or self._w2_running():
            return {'error': kzsf_keep.tr(c, 'fetch_none')}
        self._w2_stop = threading.Event()
        stop = self._w2_stop

        def progress(step, done, total):
            pct = int(done * 100 / total) if total else 0
            text = kzsf_keep.tr(c, step, version=release['version'], pct=pct) if step == 'fetching' else \
                kzsf_keep.tr(c, step)
            self._emit('wave2', {'kind': 'fetch', 'running': True, 'text': text, 'pct': pct if total else None})

        def work():
            try:
                kzsf_keep.fetch(c, release, kzsf_update.download, kzsf_update.extract, progress, stop.is_set)
                self._emit('wave2', {'kind': 'fetch', 'running': False, 'info': self.keep_info(),
                                     'pages': self._pages()})
            except kzsf_keep.FetchError as e:
                text = kzsf_keep.tr(c, e.key, **e.values) if e.key != 'stopped' else ''
                self._emit('wave2', {'kind': 'fetch', 'running': False, 'error': text})
            except (OSError, ValueError, zipfile.BadZipFile) as e:
                self._emit('wave2', {'kind': 'fetch', 'running': False,
                                     'error': kzsf_keep.tr(c, 'fetch_failed', error=e)})
        self._w2_thread = threading.Thread(target=work, daemon=True)
        self._w2_thread.start()
        return {'started': True}

    def keep_cancel(self):
        return self.tune_stop()

    def keep_go(self, choice='kept'):
        """Goes back: the script waits for this launcher to close, then copies the kept version in."""
        import kzsf_update
        c = self._core
        if self._process is not None:
            return {'error': kzsf_keep.tr(c, 'busy')}
        entry = kzsf_keep.newest_kept(c)
        if not entry:
            return {'error': kzsf_keep.tr(c, 'failed', error='no kept copy')}
        if not c.FROZEN:  # running from source: git checks out the old version
            return {'error': kzsf_keep.tr(c, 'failed', error='the launcher runs from source (use git)')}
        try:
            c.save_launcher(self._settings)
            prep = kzsf_keep.prepare_back(c, entry, choice if choice in ('kept', 'today') else 'kept')
            script = kzsf_keep.back_script(c, entry, prep, os.getpid(), Path(sys.executable).name)
            kzsf_update.run_script(script)
        except OSError as e:
            return {'error': kzsf_keep.tr(c, 'failed', error=e)}
        if self._window is not None:
            self._window.destroy()
        kzsf_update.exit_for_update()
        return {'started': True}

    def keep_note_seen(self):
        self._settings['kept_note_seen'] = self._core.OWL_VERSION
        self._core.save_launcher(self._settings)
        return {}

    def _w2_keep_for_update(self, release):
        """For kzsf_web.Api.install_update: (keep argument or None, the text to show)."""
        c = self._core
        if c.RECOMPLAUNCHER:
            return None, ''
        try:
            plan = kzsf_keep.plan_update(c, int(release.get('size') or 0))
            if not plan['keep']:
                return None, plan['text']
            c.save_launcher(self._settings)
            return kzsf_keep.prepare_keep(c, plan['size']), plan['text']
        except OSError:
            return None, ''
