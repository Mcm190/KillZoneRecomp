"""Two launch failures read from support zips (owl-tools/research/ISSUES-24-5.md):
#24 "prepare failed: [Errno 22] Invalid argument: ...\\gu-xxxx\\sce_module\\libc.prx" (the combined game + update
folder), and #5 "error 20" on a PC whose free commit (RAM + page file) is under the shader warm-up's need."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import game_update
import mods

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402

REPORTER_LINE = ("prepare failed: [Errno 22] Invalid argument: "
                 "'C:\\\\Users\\\\jef\\\\OWL\\\\user\\\\out\\\\gu-utori3r1\\\\sce_module\\\\libc.prx'\n")


def write(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content)


class LinkKindTests(unittest.TestCase):
    """A target past MAX_PATH in its plain form reads as "not a folder" on a PC without long paths; the view must
    ask the long form, or a folder is linked as a file link and nothing under it opens (Errno 22)."""

    def test_make_link_takes_the_callers_answer_over_target_is_dir(self):
        link, target = mock.MagicMock(), mock.MagicMock()
        target.is_dir.return_value = False  # what a plain path past MAX_PATH answers
        mods.make_link(link, target, is_dir=True)
        link.symlink_to.assert_called_once_with(target, target_is_directory=True)
        link.reset_mock()
        mods.make_link(link, target)  # nothing said: the target's own answer, as before
        link.symlink_to.assert_called_once_with(target, target_is_directory=False)

    def test_the_view_asks_the_long_form_whether_the_target_is_a_folder(self):
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        write(root / 'base/sce_module/libc.prx', 'x')
        calls = []
        with mock.patch.object(game_update, 'link_to', lambda link, target, is_dir=None: calls.append(is_dir)):
            game_update.make_link(root / 'link', game_update.long_path(root / 'base/sce_module'))
            game_update.make_link(root / 'link2', game_update.long_path(root / 'base/sce_module/libc.prx'))
        self.assertEqual(calls, [True, False])


class ReadWholeTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)

    def test_a_small_file_is_read_whole_not_one_byte(self):
        """The preparation reads libc.prx whole: a read that works for one byte and fails for the rest is a problem."""
        path = self.root / 'libc.prx'
        path.write_bytes(b'x' * 1000)
        self.assertIsNone(game_update.readable(path))
        real_open = open

        class Failing:
            def __init__(self, stream):
                self.stream = stream

            def __enter__(self):
                return self

            def __exit__(self, *exc):
                self.stream.close()

            def seek(self, *args):
                return self.stream.seek(*args)

            def read(self, size=-1):
                if size == 1:
                    return self.stream.read(1)
                raise OSError(22, 'Invalid argument')

        with mock.patch.object(game_update, 'open', lambda p, mode='rb': Failing(real_open(p, mode)), create=True):
            error = game_update.readable(path)
        self.assertIsInstance(error, OSError)
        self.assertEqual(error.errno, 22)

    def test_a_big_file_is_read_at_its_two_ends_only(self):
        path = self.root / 'lump.bin'
        path.write_bytes(b'abcdef')
        with mock.patch.object(game_update, 'FULL_READ', 3):
            self.assertIsNone(game_update.readable(path))
        with mock.patch.object(game_update, 'FULL_READ', 3), mock.patch.object(game_update, 'open', create=True,
                                                                                side_effect=OSError(22, 'bad')):
            self.assertEqual(game_update.readable(path).errno, 22)

    def test_a_missing_file_is_reported(self):
        self.assertEqual(game_update.readable(self.root / 'nowhere.prx').errno, 2)


class CheckedViewTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.base, self.update, self.out = self.root / 'base', self.root / 'update', self.root / 'out'
        write(self.base / 'eboot.bin', 'base')
        write(self.base / 'sce_sys/param.sfo', 'sfo')
        write(self.base / 'sce_module/libc.prx', 'libc')
        write(self.base / 'EXEC/A.WAD', 'wad')
        write(self.update / 'eboot.bin', 'update')
        write(self.update / 'sce_sys/param.sfo', 'new sfo')
        self.messages = []
        title = mock.patch('patches.game_title_id', return_value='CUSA00190')
        title.start()
        self.addCleanup(title.stop)

    def checked(self):
        return game_update.create_checked_view(self.base, self.update, self.out, log=self.messages.append)

    def test_a_link_the_file_system_refuses_falls_back_to_copies(self):
        """The first view cannot even be made (Errno 22 on a link): the small folders are copied instead."""
        real = game_update.create_view
        calls = []

        def create_view(base, update, out, copy=False, tree=False):
            calls.append(copy)
            if not copy:
                raise OSError(22, 'Invalid argument', str(self.base / 'sce_module'))
            return real(base, update, out, copy=copy, tree=tree)

        with mock.patch.object(game_update, 'create_view', create_view):
            view = self.checked()
        self.assertEqual(calls, [False, True])
        self.assertEqual((view / 'sce_module/libc.prx').read_text(), 'libc')
        self.assertIn('Invalid argument', self.messages[0])
        self.assertIn('Errno 22', self.messages[0])
        self.assertEqual((self.base / 'sce_module/libc.prx').read_text(), 'libc')  # the dump is untouched

    def test_when_copies_fail_too_the_message_names_file_folders_and_what_to_do(self):
        error = OSError(22, 'Invalid argument', str(self.update / 'sce_module/libc.prx'))
        with mock.patch.object(game_update, 'create_view', side_effect=error):
            with self.assertRaises(ValueError) as caught:
                self.checked()
        text = str(caught.exception)
        self.assertIn('cannot be read through links', text)  # the phrase the launcher's hint looks for
        self.assertIn('libc.prx', text)
        self.assertIn('Errno 22', text)
        for folder in (self.base, self.update, self.out):
            self.assertIn(str(folder), text)
        self.assertIn('What to do', text)
        self.assertIn('Always keep on this device', text)


class TreeViewTests(unittest.TestCase):
    """Real folders and hard links: no junction or symlink for a policy to refuse."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.base, self.update, self.out = self.root / 'base', self.root / 'update', self.root / 'out'
        write(self.base / 'eboot.bin', 'base')
        write(self.base / 'sce_module/libc.prx', 'libc')
        write(self.base / 'localcachepink/lumps/english/a.core', 'lump')
        write(self.update / 'eboot.bin', 'update')
        write(self.update / 'sce_sys/param.sfo', 'sfo')
        title = mock.patch('patches.game_title_id', return_value='CUSA00190')
        title.start()
        self.addCleanup(title.stop)

    def test_every_folder_is_real_and_every_file_a_hard_link(self):
        view = game_update.create_view(self.base, self.update, self.out, tree=True)
        for folder in ('sce_module', 'localcachepink', 'localcachepink/lumps/english'):
            self.assertTrue((view / folder).is_dir())
            self.assertFalse((view / folder).is_symlink())
            self.assertFalse(mods.is_link(view / folder))
        self.assertEqual((view / 'localcachepink/lumps/english/a.core').read_text(), 'lump')
        self.assertEqual((view / 'eboot.bin').read_text(), 'update')  # the update's file over the game's
        self.assertTrue(os.path.samefile(view / 'sce_module/libc.prx', self.base / 'sce_module/libc.prx'))
        self.assertEqual(game_update.view_problems(view), [])
        game_update.remove_view(view)
        self.assertEqual(list(self.out.iterdir()), [])
        self.assertEqual((self.base / 'localcachepink/lumps/english/a.core').read_text(), 'lump')  # the dump is whole
        self.assertEqual((self.base / 'eboot.bin').read_text(), 'base')

    def test_a_read_only_file_of_the_dump_keeps_its_attribute(self):
        target = self.base / 'sce_module/libc.prx'
        os.chmod(target, stat.S_IREAD)
        self.addCleanup(os.chmod, target, stat.S_IWRITE | stat.S_IREAD)
        view = game_update.create_view(self.base, self.update, self.out, tree=True)
        game_update.remove_view(view)
        self.assertEqual(list(self.out.iterdir()), [])
        self.assertFalse(os.stat(target).st_mode & stat.S_IWRITE)  # still read-only in the dump
        self.assertEqual(target.read_text(), 'libc')

    def test_a_file_that_cannot_be_linked_is_copied_when_small_and_refused_when_big(self):
        with mock.patch.object(game_update.os, 'link', side_effect=OSError(18, 'Invalid cross-device link')):
            view = game_update.create_view(self.base, self.update, self.out, tree=True)
            self.assertEqual((view / 'sce_module/libc.prx').read_text(), 'libc')  # copied
            self.assertFalse(os.path.samefile(view / 'sce_module/libc.prx', self.base / 'sce_module/libc.prx'))
            game_update.remove_view(view)
            with mock.patch.object(game_update, 'COPY_LIMIT', 2):
                with self.assertRaises(OSError) as caught:
                    game_update.create_view(self.base, self.update, self.out, tree=True)
        self.assertIn('same drive', str(caught.exception))
        self.assertEqual(list(self.out.iterdir()), [])  # the half-made view is gone

    def test_the_view_next_to_the_game_only_when_the_drives_differ(self):
        with mock.patch.object(game_update.os, 'name', 'nt'):
            same = game_update.alternative_out('D:\\Games\\KZ\\game', 'D:\\OWL\\user\\out')
            other = game_update.alternative_out('D:\\Games\\KZ\\game', 'C:\\OWL\\user\\out')
            network = game_update.alternative_out('\\\\nas\\games\\kz', 'C:\\OWL\\user\\out')
        self.assertIsNone(same)
        self.assertIsNone(network)
        self.assertEqual(other.name, '.owl-view')
        self.assertEqual(other.parent.name, 'KZ')


@unittest.skipUnless(os.name == 'nt', 'Windows redirection trust')
class RefusedLinksTests(unittest.TestCase):
    """The setup of issue #24 made real: a child process that refuses links made by a standard user (what turns a
    read through a junction into [Errno 22] Invalid argument), no symlink privilege, a separate update folder."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.base, self.update, self.out = self.root / 'base', self.root / 'update', self.root / 'out'
        write(self.base / 'eboot.bin', 'base')
        write(self.base / 'sce_sys/param.sfo', 'sfo')
        write(self.base / 'sce_module/libc.prx', 'libc')
        write(self.base / 'localcachepink/lumps/english/a.core', 'x' * 400)
        write(self.update / 'eboot.bin', 'update')
        title = mock.patch('patches.game_title_id', return_value='CUSA00190')
        title.start()
        self.addCleanup(title.stop)
        # No symlink privilege (Developer Mode off): junctions for folders, hard links for files.
        refuse = mock.patch.object(Path, 'symlink_to', side_effect=OSError(1314, 'A required privilege is not held'))
        refuse.start()
        self.addCleanup(refuse.stop)
        # Every probe process started by the view code refuses links, as the reporter's preparation did.
        real_run = subprocess.run
        shim = str(Path(__file__).with_name('redirection_shim.py'))

        def run(command, *args, **kwargs):
            return real_run([command[0], shim, *command[1:]], *args, **kwargs)

        patch = mock.patch.object(game_update.subprocess, 'run', run)
        patch.start()
        self.addCleanup(patch.stop)

    def refuses_links(self):
        """True when this Windows really refuses (skips the test on a build without the mitigation)."""
        with mock.patch('patches.game_title_id', return_value='CUSA00190'):
            view = game_update.create_view(self.base, self.update, self.out)
        try:
            return bool(game_update.child_problems(view))
        finally:
            game_update.remove_view(view)

    def test_the_old_view_fails_exactly_like_the_report_and_the_checked_one_works(self):
        if not self.refuses_links():
            self.skipTest('this Windows build does not refuse links made by a standard user')
        with mock.patch.object(game_update, 'COPY_LIMIT', 100):  # the lumps are "big": a junction when copying
            view = game_update.create_view(self.base, self.update, self.out)
            problems = game_update.child_problems(view)
            self.assertTrue(problems)
            self.assertEqual(problems[0][1].errno, 22)   # [Errno 22] Invalid argument, as in the report
            self.assertIn('libc.prx', ' '.join(path for path, _ in problems))
            game_update.remove_view(view)
            messages = []
            view = game_update.create_checked_view(self.base, self.update, self.out, log=messages.append)
            self.assertEqual(game_update.child_problems(view), [])
            self.assertEqual((view / 'sce_module/libc.prx').read_text(), 'libc')
            self.assertEqual((view / 'localcachepink/lumps/english/a.core').read_text(), 'x' * 400)
            self.assertEqual((view / 'eboot.bin').read_text(), 'update')
            self.assertTrue(any('hard links' in message for message in messages), messages)
            game_update.remove_view(view)
        self.assertEqual((self.base / 'sce_module/libc.prx').read_text(), 'libc')  # the dump is whole
        self.assertEqual(list(self.out.iterdir()), [])


class LauncherHintTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        lang = mock.patch.object(core, 'LANG', 'en')
        lang.start()
        self.addCleanup(lang.stop)

    def run_dir(self, errors):
        run = self.root / '2026-12-24_20-15-41'
        run.mkdir(exist_ok=True)
        (run / 'errors.log').write_text(errors, encoding='utf-8')
        return run

    def test_the_reporters_line_names_the_file_and_the_steps(self):
        hint = core.crash_hint(self.run_dir(REPORTER_LINE))
        self.assertIn('C:\\Users\\jef\\OWL\\user\\out\\gu-utori3r1\\sce_module\\libc.prx', hint)  # real backslashes
        self.assertIn('Invalid argument', hint)
        self.assertIn('code 22', hint)
        self.assertIn('merge the update into the game folder', hint)
        self.assertIn('Always keep on this device', hint)
        self.assertIn('antivirus', hint)
        text = core.game_ended_text(1, self.run_dir(REPORTER_LINE))
        self.assertIn('libc.prx', text)  # the dialog is not just "error code 1"

    def test_spanish(self):
        with mock.patch.object(core, 'LANG', 'es'):
            hint = core.crash_hint(self.run_dir(REPORTER_LINE))
        self.assertIn('libc.prx', hint)
        self.assertIn('Mantener siempre en este dispositivo', hint)
        self.assertNotIn('Always keep', hint)

    def test_a_file_outside_the_combined_folder_gets_the_plain_hint(self):
        line = "prepare failed: [Errno 13] Permission denied: 'D:\\\\Games\\\\KZ\\\\sce_sys\\\\param.sfo'\n"
        hint = core.crash_hint(self.run_dir(line))
        self.assertIn('D:\\Games\\KZ\\sce_sys\\param.sfo', hint)
        self.assertIn('Permission denied', hint)
        self.assertNotIn('combined', hint)

    def test_a_winerror_line_and_other_messages(self):
        line = "prepare failed: [WinError 123] The filename is invalid: 'E:\\\\x\\\\out\\\\gu-ab12\\\\eboot.bin'\n"
        self.assertEqual(core.unreadable_file(line), ('E:\\x\\out\\gu-ab12\\eboot.bin', 'The filename is invalid', '123'))
        self.assertIsNone(core.unreadable_file('prepare failed: eboot.bin is empty (0 bytes): the game files are incomplete\n'))
        self.assertEqual(core.crash_hint(self.run_dir('prepare failed: bad SFO signature\n')), '')

    def test_the_view_error_of_run_py_shows_the_folders(self):
        error = OSError(22, 'Invalid argument', 'D:\\KZ\\upd\\sce_module\\libc.prx')
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        write(root / 'g/eboot.bin', 'x')
        write(root / 'u/eboot.bin', 'y')
        with mock.patch.object(game_update, 'create_view', side_effect=error), \
                mock.patch('patches.game_title_id', return_value='CUSA00190'):
            with self.assertRaises(ValueError) as caught:
                game_update.create_checked_view(root / 'g', root / 'u', root / 'o', log=lambda m: None)
        hint = core.crash_hint(self.run_dir(str(caught.exception) + '\n'))
        self.assertIn('could not read the game and its update through links', hint)
        self.assertIn('D:\\KZ\\upd\\sce_module\\libc.prx', hint)
        self.assertIn(str(root / 'g'), hint)
        self.assertIn(str(root / 'u'), hint)


class PagefileAdviceTests(unittest.TestCase):
    """Issue #5: 16 GB of RAM, a 2.9 GB page file, 9.3 GB of free commit: the warm-up (12000 MiB) is skipped."""

    def note(self, status, lang='en'):
        with mock.patch('guest_memory.memory_status', return_value=status), mock.patch.object(core, 'LANG', lang):
            return health.warmup_note(core)

    def test_a_small_page_file_is_named_next_to_the_low_memory_note(self):
        status = {'ram': 16269, 'commit_limit': 19213, 'commit_free': 9331, 'ram_free': 9238}
        note = self.note(status)
        self.assertIn('9.1 GB', note)  # the free memory shown, as before
        self.assertIn('page file is small (2.9 GB)', note)
        self.assertIn('Automatically manage paging file size', note)
        self.assertIn('Virtual memory', self.note(status, 'en'))
        self.assertIn('archivo de paginación de Windows es pequeño (2.9 GB)', self.note(status, 'es'))

    def test_a_big_page_file_or_enough_memory_adds_nothing(self):
        big = {'ram': 32000, 'commit_limit': 60000, 'commit_free': 11000, 'ram_free': 16000}
        self.assertNotIn('page file', self.note(big))
        plenty = {'ram': 16269, 'commit_limit': 19213, 'commit_free': 19000, 'ram_free': 12000}
        self.assertEqual(self.note(plenty), '')

    def test_check_my_setup_carries_it_too(self):
        status = {'ram': 16269, 'commit_limit': 19213, 'commit_free': 9331, 'ram_free': 9238}
        ctx = health.Context(core, {'game_dir': ''}, {}, 'web', {'error': '', 'devices': []})
        with mock.patch('guest_memory.memory_status', return_value=status), mock.patch.object(core, 'LANG', 'en'):
            result = health.check_warmup(ctx)
        self.assertEqual(result.status, 'warn')
        self.assertIn('Close other programs', result.fix)
        self.assertIn('page file is small', result.fix)


if __name__ == '__main__':
    unittest.main()
