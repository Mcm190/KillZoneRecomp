# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher on Linux: its page opens in the web browser (there is no WebView2 window), the folder and
file dialogs are the desktop's own, and what the packaged launcher starts gets the player's library path."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import subprocess
import sys
import unittest
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_browser as browser  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402


class LibraryPathTests(unittest.TestCase):
    def test_the_players_value_comes_back_in_a_packaged_linux_launcher(self):
        env = {'LD_LIBRARY_PATH': '/pkg/_internal', 'LD_LIBRARY_PATH_ORIG': '/home/me/lib'}
        core.restore_library_path(env, frozen=True, windows=False)
        self.assertEqual(env, {'LD_LIBRARY_PATH': '/home/me/lib'})

    def test_no_value_of_the_player_means_no_variable(self):
        env = {'LD_LIBRARY_PATH': '/pkg/_internal', 'PATH': '/usr/bin'}
        core.restore_library_path(env, frozen=True, windows=False)
        self.assertEqual(env, {'PATH': '/usr/bin'})

    def test_windows_and_a_source_tree_are_left_alone(self):
        for frozen, windows in ((True, True), (False, False), (False, True)):
            env = {'LD_LIBRARY_PATH': '/a', 'LD_LIBRARY_PATH_ORIG': '/b'}
            core.restore_library_path(env, frozen=frozen, windows=windows)
            self.assertEqual(env, {'LD_LIBRARY_PATH': '/a', 'LD_LIBRARY_PATH_ORIG': '/b'})


class LogTests(unittest.TestCase):
    def test_on_linux_every_line_is_written_at_once(self):
        out, err = mock.Mock(), mock.Mock()
        with mock.patch.object(core, 'WINDOWS', False), mock.patch.object(core, 'FROZEN', False), \
                mock.patch.object(core, 'RECOMPLAUNCHER', False), \
                mock.patch.object(sys, 'stdout', out), mock.patch.object(sys, 'stderr', err):
            core.open_log()
        out.reconfigure.assert_called_once_with(line_buffering=True)
        err.reconfigure.assert_called_once_with(line_buffering=True)

    def test_windows_streams_are_not_touched_from_a_source_tree(self):
        out = mock.Mock()
        with mock.patch.object(core, 'WINDOWS', True), mock.patch.object(core, 'FROZEN', False), \
                mock.patch.object(core, 'RECOMPLAUNCHER', False), mock.patch.object(sys, 'stdout', out):
            core.open_log()
        out.reconfigure.assert_not_called()


class MainTests(unittest.TestCase):
    def run_main(self, shown):
        with mock.patch.object(core, 'WINDOWS', False), mock.patch.object(core, 'open_log'), \
                mock.patch.object(core, 'load_launcher', return_value={'language': 'en'}), \
                mock.patch.object(core, 'take_folder_args', side_effect=lambda args: args), \
                mock.patch.object(sys, 'argv', ['kzsf_launcher.py']), \
                mock.patch.object(kzsf_web, 'run_browser', return_value=shown) as run_browser, \
                mock.patch.object(kzsf_web, 'show') as window, mock.patch('builtins.print') as printed:
            try:
                core.main()
                code = 0
            except SystemExit as stop:
                code = stop.code
        return code, run_browser, window, ' '.join(str(c.args[0]) for c in printed.call_args_list if c.args)

    def test_linux_opens_the_page_in_the_web_browser_not_the_window(self):
        code, run_browser, window, _ = self.run_main(True)
        self.assertEqual(code, 0)
        run_browser.assert_called_once_with(core)
        window.assert_not_called()

    def test_without_a_browser_it_says_what_to_do_and_fails(self):
        code, _, window, text = self.run_main(False)
        self.assertEqual(code, 1)
        self.assertIn('--play', text)
        self.assertNotIn('for Windows', text)
        window.assert_not_called()


class DialogToolTests(unittest.TestCase):
    def test_kde_asks_kdialog_first_and_other_desktops_zenity(self):
        both = lambda name: '/usr/bin/' + name  # noqa: E731
        self.assertEqual(browser.linux_dialog_tools({'XDG_CURRENT_DESKTOP': 'KDE'}, both), ['kdialog', 'zenity'])
        self.assertEqual(browser.linux_dialog_tools({'DESKTOP_SESSION': 'plasma'}, both), ['kdialog', 'zenity'])
        self.assertEqual(browser.linux_dialog_tools({'XDG_CURRENT_DESKTOP': 'GNOME'}, both), ['zenity', 'kdialog'])
        self.assertEqual(browser.linux_dialog_tools({}, both), ['zenity', 'kdialog'])

    def test_only_installed_programs_are_tried(self):
        only_kdialog = lambda name: '/usr/bin/kdialog' if name == 'kdialog' else None  # noqa: E731
        self.assertEqual(browser.linux_dialog_tools({'XDG_CURRENT_DESKTOP': 'GNOME'}, only_kdialog), ['kdialog'])
        self.assertEqual(browser.linux_dialog_tools({}, lambda name: None), [])


class DialogCommandTests(unittest.TestCase):
    TYPES = ('Text files (*.txt)', 'Archives (*.zip;*.7z)', 'All files (*.*)')

    def test_a_folder(self):
        self.assertEqual(browser.linux_dialog_command('kdialog', 'folder', '/games/kz', title='Choose a folder'),
                         ['kdialog', '--title', 'Choose a folder', '--getexistingdirectory', '/games/kz'])
        self.assertEqual(browser.linux_dialog_command('zenity', 'folder', '/games/kz', title='Choose a folder'),
                         ['zenity', '--file-selection', '--title', 'Choose a folder', '--directory', '--filename',
                          '/games/kz/'])

    def test_a_file_to_open_with_its_types(self):
        self.assertEqual(browser.linux_dialog_command('kdialog', 'open', '/d', file_types=self.TYPES),
                         ['kdialog', '--getopenfilename', '/d', '*.txt|Text files\n*.zip *.7z|Archives\n*|All files'])
        self.assertEqual(browser.linux_dialog_command('zenity', 'open', '/d', file_types=self.TYPES),
                         ['zenity', '--file-selection', '--filename', '/d/', '--file-filter=Text files | *.txt',
                          '--file-filter=Archives | *.zip *.7z', '--file-filter=All files | *'])

    def test_a_file_to_save_starts_at_its_name(self):
        self.assertEqual(browser.linux_dialog_command('kdialog', 'save', '/d', 'Host-connection.zip'),
                         ['kdialog', '--getsavefilename', '/d/Host-connection.zip'])
        self.assertEqual(browser.linux_dialog_command('zenity', 'save', '/d', 'Host-connection.zip'),
                         ['zenity', '--file-selection', '--save', '--confirm-overwrite', '--filename',
                          '/d/Host-connection.zip'])

    def test_no_folder_given_starts_at_home(self):
        with mock.patch.object(browser.Path, 'home', return_value=browser.Path('/home/me')):
            self.assertEqual(browser.linux_dialog_command('kdialog', 'folder')[-1], str(browser.Path('/home/me')))


class DialogTests(unittest.TestCase):
    def answer(self, code, out=''):
        return subprocess.CompletedProcess([], code, out, '')

    def test_the_chosen_path_comes_back_without_its_line_end(self):
        with mock.patch.object(browser, 'linux_dialog_tools', return_value=['kdialog']), \
                mock.patch.object(browser.subprocess, 'run', return_value=self.answer(0, '/games/kz one\n')) as run:
            self.assertEqual(browser.linux_dialog('folder', '/games'), '/games/kz one')
        self.assertEqual(run.call_args.args[0][0], 'kdialog')

    def test_cancel_is_nothing_chosen_and_asks_no_second_program(self):
        with mock.patch.object(browser, 'linux_dialog_tools', return_value=['kdialog', 'zenity']), \
                mock.patch.object(browser.subprocess, 'run', return_value=self.answer(1)) as run, \
                mock.patch.object(browser, '_tk_dialog') as tk:
            self.assertIsNone(browser.linux_dialog('folder'))
        self.assertEqual(run.call_count, 1)
        tk.assert_not_called()

    def test_a_program_that_cannot_run_hands_over_to_the_next(self):
        answers = [OSError('no display'), self.answer(0, '/x\n')]
        with mock.patch.object(browser, 'linux_dialog_tools', return_value=['kdialog', 'zenity']), \
                mock.patch.object(browser.subprocess, 'run', side_effect=answers), mock.patch('builtins.print'):
            self.assertEqual(browser.linux_dialog('folder'), '/x')

    def test_without_either_program_tk_asks(self):
        with mock.patch.object(browser, 'linux_dialog_tools', return_value=[]), \
                mock.patch.object(browser, '_tk_dialog', return_value='/from/tk') as tk:
            self.assertEqual(browser.linux_dialog('folder', '/start', title='T'), '/from/tk')
        tk.assert_called_once_with('folder', '/start', '', (), 'T')

    def test_no_dialog_at_all_names_the_command_line_way(self):
        with mock.patch.object(browser, 'linux_dialog_tools', return_value=[]), \
                mock.patch.object(browser, '_tk_dialog', side_effect=RuntimeError('no display')), \
                mock.patch('builtins.print') as printed:
            self.assertIsNone(browser.linux_dialog('folder'))
        self.assertIn('--game=', printed.call_args.args[0])


class WindowTests(unittest.TestCase):
    def window(self):
        return browser.BrowserWindow(SimpleNamespace(text=lambda key: 'Choose a folder'))

    def test_on_linux_the_page_gets_what_pywebview_would_give(self):
        with mock.patch.object(browser.os, 'name', 'posix'), \
                mock.patch.object(browser, 'linux_dialog', return_value='/games/kz') as dialog:
            self.assertEqual(self.window().create_file_dialog('folder', directory='/games'), ('/games/kz',))
            dialog.assert_called_once_with('folder', '/games', '', (), 'Choose a folder')
            self.assertEqual(self.window().create_file_dialog('save', save_filename='a.zip'), '/games/kz')
            self.assertEqual(self.window().create_file_dialog('open'), ('/games/kz',))
        with mock.patch.object(browser.os, 'name', 'posix'), mock.patch.object(browser, 'linux_dialog', return_value=None):
            self.assertIsNone(self.window().create_file_dialog('folder'))

    def test_a_message_on_linux_is_printed_and_shown_without_waiting(self):
        with mock.patch.object(browser.os, 'name', 'posix'), mock.patch.dict(browser.os.environ, {}, clear=False), \
                mock.patch.object(browser, 'linux_dialog_tools', return_value=['zenity']), \
                mock.patch.object(browser.subprocess, 'Popen') as popen, mock.patch('builtins.print') as printed:
            browser.os.environ.pop('KZSF_NO_DIALOGS', None)
            browser.message_box('Copy this address')
        printed.assert_called_once_with('Copy this address')
        self.assertEqual(popen.call_args.args[0][:2], ['zenity', '--info'])
        self.assertIn('Copy this address', popen.call_args.args[0])

    def test_a_driven_run_shows_no_message_window(self):
        with mock.patch.object(browser.os, 'name', 'posix'), mock.patch.dict(browser.os.environ, {'KZSF_NO_DIALOGS': '1'}), \
                mock.patch.object(browser.subprocess, 'Popen') as popen, mock.patch('builtins.print'):
            browser.message_box('x')
        popen.assert_not_called()


if __name__ == '__main__':
    unittest.main()
