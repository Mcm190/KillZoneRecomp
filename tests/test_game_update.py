from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import os
import shutil
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import game_update
from mods import create_junction, is_link, windows_long, windows_nt_target


def write(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content)


class GameUpdateTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.base, self.update, self.out = self.root / 'base', self.root / 'update', self.root / 'out'
        write(self.base / 'eboot.bin', 'base eboot')
        write(self.base / 'EXEC/WAD/A.WAD', 'wad')
        write(self.base / 'sce_sys/icon0.png', 'old icon')
        write(self.update / 'eboot.bin', 'update eboot')
        write(self.update / 'SCE_SYS/param.sfo', 'new sfo')
        write(self.update / 'SCE_SYS/icon0.png', 'new icon')

    def view(self, ids=('CUSA00190', 'CUSA00190')):
        with mock.patch('patches.game_title_id', side_effect=list(ids)):
            return game_update.create_view(self.base, self.update, self.out)

    def test_update_files_replace_base_files_and_the_rest_stays(self):
        view = self.view()
        self.assertEqual((view / 'eboot.bin').read_text(), 'update eboot')
        self.assertEqual((view / 'EXEC/WAD/A.WAD').read_text(), 'wad')
        self.assertEqual((view / 'sce_sys/icon0.png').read_text(), 'new icon')
        self.assertEqual((view / 'sce_sys/param.sfo').read_text(), 'new sfo')
        self.assertEqual([p.name for p in view.iterdir() if p.name.lower() == 'sce_sys'], ['sce_sys'])

    def test_folders_the_update_leaves_alone_are_linked_whole(self):
        view = self.view()
        self.assertTrue(is_link(view / 'EXEC'))
        self.assertFalse(is_link(view / 'sce_sys'))  # merged: base and update files together

    def test_removing_the_view_leaves_the_dumps_whole(self):
        view = self.view()
        game_update.remove_view(view)
        self.assertFalse(view.exists())
        self.assertEqual((self.base / 'EXEC/WAD/A.WAD').read_text(), 'wad')
        self.assertEqual((self.base / 'sce_sys/icon0.png').read_text(), 'old icon')
        self.assertEqual((self.update / 'SCE_SYS/param.sfo').read_text(), 'new sfo')

    def test_dumps_are_not_modified(self):
        self.view()
        self.assertEqual((self.base / 'eboot.bin').read_text(), 'base eboot')
        self.assertEqual((self.base / 'sce_sys/icon0.png').read_text(), 'old icon')

    def test_different_titles_and_nested_folders_are_refused(self):
        with self.assertRaises(ValueError):
            self.view(('CUSA00190', 'CUSA00002'))
        with mock.patch('patches.game_title_id', return_value='CUSA00190'):
            with self.assertRaises(ValueError):
                game_update.create_view(self.base, self.base / 'EXEC', self.out)
        self.assertEqual(list(self.out.iterdir()) if self.out.exists() else [], [])

    # -- issue #24: a view whose links cannot be read ("[Errno 22]" opening sce_module/libc.prx) --

    def make_dump_files(self):
        write(self.base / 'sce_module/libc.prx', 'base libc')
        write(self.base / 'sce_module/other.prx', 'other')
        write(self.base / 'sce_sys/param.sfo', 'base sfo')
        write(self.update / 'sce_module/libc.prx', 'update libc')

    def through_links(self, path):
        path = Path(path)
        return OSError(22, 'Invalid argument') if any(is_link(p) for p in (path, *path.parents)) else None

    def checked(self, **patches):
        with mock.patch('patches.game_title_id', return_value='CUSA00190'):
            return game_update.create_checked_view(self.base, self.update, self.out, log=self.messages.append,
                                                   spare=patches.get('spare', self.root / 'spare'))

    def test_a_view_that_reads_fine_is_left_alone(self):
        self.make_dump_files()
        self.messages = []
        view = self.checked()
        self.assertEqual(self.messages, [])
        self.assertTrue(is_link(view / 'EXEC'))
        self.assertEqual((view / 'sce_module/libc.prx').read_text(), 'update libc')

    def test_a_huge_folder_that_cannot_be_linked_is_made_of_hard_links(self):
        self.make_dump_files()
        self.messages = []
        with mock.patch.object(game_update, 'readable', self.through_links):
            # the huge folder stays a link in copy mode (the check fails there), every small one is copied;
            # the next view has real folders and hard links only, which no link policy can refuse
            with mock.patch.object(game_update, 'COPY_LIMIT', 100):
                write(self.base / 'BIG/file.bin', 'x' * 500)
                view = self.checked()
        self.assertEqual(len(self.messages), 2)
        self.assertIn('hard links', self.messages[1])
        self.assertFalse(is_link(view / 'BIG'))
        self.assertEqual((view / 'BIG/file.bin').read_text(), 'x' * 500)
        self.assertEqual((view / 'sce_module/libc.prx').read_text(), 'update libc')
        (view / 'BIG/file.bin').unlink()  # removing the view's link leaves the dump's file
        game_update.remove_view(view)
        self.assertEqual((self.base / 'BIG/file.bin').read_text(), 'x' * 500)
        self.assertEqual(list(self.out.iterdir()), [])

    def test_unreadable_links_and_no_hard_links_stop_with_a_plain_message(self):
        self.make_dump_files()
        self.messages = []
        with mock.patch.object(game_update, 'readable', self.through_links), \
                mock.patch.object(game_update.os, 'link', side_effect=OSError(18, 'Invalid cross-device link')), \
                mock.patch.object(game_update, 'COPY_LIMIT', 100):
            write(self.base / 'BIG/file.bin', 'x' * 500)
            with self.assertRaises(ValueError) as caught:
                self.checked()
        self.assertIn('BIG', str(caught.exception))
        self.assertIn('cannot be read through links', str(caught.exception))
        self.assertEqual(list(self.out.iterdir()), [])  # no view left behind
        self.assertEqual((self.base / 'BIG/file.bin').read_text(), 'x' * 500)  # the dumps are untouched
        self.assertEqual((self.update / 'sce_module/libc.prx').read_text(), 'update libc')

    def test_copy_mode_makes_a_readable_view_without_touching_the_dumps(self):
        self.make_dump_files()
        self.messages = []
        links_only = lambda path: self.through_links(path) if 'EXEC' in str(path) else None  # noqa: E731
        with mock.patch.object(game_update, 'readable', links_only):
            view = self.checked()
        self.assertEqual(len(self.messages), 1)
        self.assertIn('copying the small folders', self.messages[0])
        self.assertFalse(is_link(view / 'EXEC'))  # copied
        self.assertEqual((view / 'EXEC/WAD/A.WAD').read_text(), 'wad')
        self.assertEqual((view / 'sce_module/libc.prx').read_text(), 'update libc')
        self.assertEqual((view / 'sce_module/other.prx').read_text(), 'other')
        (view / 'sce_module/other.prx').write_text('changed in the view')
        self.assertEqual((self.base / 'sce_module/other.prx').read_text(), 'other')
        game_update.remove_view(view)
        self.assertEqual((self.base / 'EXEC/WAD/A.WAD').read_text(), 'wad')
        self.assertEqual((self.update / 'SCE_SYS/param.sfo').read_text(), 'new sfo')

    def test_the_real_check_notices_a_link_that_cannot_be_read(self):
        self.make_dump_files()
        with mock.patch('patches.game_title_id', return_value='CUSA00190'):
            view = game_update.create_view(self.base, self.update, self.out)
        self.assertEqual(game_update.view_problems(view), [])
        (view / 'sce_sys/param.sfo').unlink()
        game_update.make_link(view / 'sce_sys/param.sfo', self.root / 'nowhere')  # a dangling link
        problems = game_update.view_problems(view)
        self.assertEqual([Path(p).name for p, _ in problems], ['param.sfo'])



LUMP = 'assets_description.defaultsp_defaultsp_speech.core.patch.of.a.length.decima.gives.its.lumps.in.01.81.core'


@unittest.skipUnless(os.name == 'nt', 'Windows paths, links and drives')
class LongPathAndDriveTests(unittest.TestCase):
    """Issue #24: game, update and view past 260 characters, links Windows refuses, drives (exFAT) that
    cannot hold links. The folders below are real; LongPathsEnabled off and exFAT are simulated."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(lambda: shutil.rmtree(windows_long(self.root), True))
        deep = self.root / ('d' * 100) / ('e' * 60)
        self.base, self.update = deep / 'base', deep / 'update'
        self.out, self.spare = deep / 'out', self.root / 'spare'
        for folder, text in ((self.base, 'base'), (self.update, 'update')):
            for name in ('eboot.bin', 'sce_sys/param.sfo', 'sce_module/libc.prx'):
                self.write(folder / name, f'{text} {name}')
        self.write(self.base / 'localcachepink/lumps/english' / LUMP, 'speech')
        self.write(self.base / 'localcachepink/streams/s.stream', 'stream')
        self.messages = []
        self.assertGreater(len(str(self.base / 'localcachepink/lumps/english' / LUMP)), 300)

    @staticmethod
    def write(path, text):
        os.makedirs(windows_long(path.parent), exist_ok=True)
        with open(windows_long(path), 'w') as f:
            f.write(text)

    @staticmethod
    def read(path):
        with open(windows_long(path)) as f:
            return f.read()

    def checked(self, spare=None):
        with mock.patch('patches.game_title_id', return_value='CUSA00002'):
            return game_update.create_checked_view(self.base, self.update, self.out, log=self.messages.append,
                                                   spare=self.spare if spare is None else spare)

    def test_a_tree_past_260_characters_combines_and_reads(self):
        view = self.checked()
        self.assertEqual(self.messages, [])
        self.assertEqual(self.read(view / 'localcachepink/lumps/english' / LUMP), 'speech')
        self.assertEqual(self.read(view / 'sce_module/libc.prx'), 'update sce_module/libc.prx')
        self.assertTrue(Path(windows_long(view / 'localcachepink')).is_dir())
        game_update.remove_view(view)
        self.assertEqual(self.read(self.base / 'localcachepink/lumps/english' / LUMP), 'speech')

    def test_long_paths_off_still_gives_folder_links(self):
        # LongPathsEnabled=0: a plain path of 260 characters or more reads as missing. Before, a folder
        # there was linked as a file ("is_dir() False") and nothing inside it could be read.
        real_stat = os.stat

        def legacy_stat(path, *args, **kwargs):
            text = os.fspath(path)
            if isinstance(text, str) and not text.startswith('\\\\') and len(os.path.abspath(text)) >= 260:
                raise FileNotFoundError(2, 'The system cannot find the path specified', text)
            return real_stat(path, *args, **kwargs)
        deep = self.base / ('f' * 120)
        self.write(deep / 'inner/file.bin', 'deep')
        with mock.patch('os.stat', legacy_stat):
            view = self.checked()
        self.assertTrue(Path(windows_long(view / ('f' * 120))).is_dir())
        self.assertEqual(self.read(view / ('f' * 120) / 'inner/file.bin'), 'deep')

    def test_without_the_symlink_privilege_junctions_work_past_260_characters(self):
        # Developer Mode off: folders become junctions, made from the \\?\ form (mods.create_junction).
        with mock.patch.object(Path, 'symlink_to', side_effect=OSError(1314, 'A required privilege is not held')):
            view = self.checked()
            self.assertEqual(game_update.view_problems(view), [])
        self.assertEqual(self.read(view / 'localcachepink/lumps/english' / LUMP), 'speech')
        self.assertEqual(os.lstat(windows_long(view / 'localcachepink')).st_reparse_tag, 0xA0000003)  # a junction

    def test_a_junction_made_from_a_prefixed_path_is_the_errno_22_of_issue_24(self):
        # _winapi.CreateJunction keeps the \\?\ of its target: the junction is made, and every file read
        # through it fails with EINVAL, the "[Errno 22] Invalid argument" of the support zip. The check
        # names that file; OWL's own junction takes the same path and reads.
        import _winapi
        target = windows_long(self.base / 'sce_module')
        bad = self.root / 'bad'
        _winapi.CreateJunction(target, windows_long(bad))
        self.addCleanup(os.rmdir, windows_long(bad))
        error = game_update.readable(bad / 'libc.prx')
        self.assertIsInstance(error, OSError)
        self.assertEqual(error.errno, 22)
        good = self.root / 'good'
        create_junction(good, target)
        self.addCleanup(os.rmdir, windows_long(good))
        self.assertIsNone(game_update.readable(good / 'libc.prx'))
        self.assertEqual(self.read(good / 'libc.prx'), 'base sce_module/libc.prx')
        self.assertEqual(windows_nt_target('\\\\?\\\\\\?\\C:\\x'), '\\??\\C:\\x')
        self.assertEqual(windows_nt_target('C:\\x\\y'), '\\??\\C:\\x\\y')
        with self.assertRaises(OSError):
            windows_nt_target('\\\\server\\share\\x')

    def refuse_links_in(self, folder):
        """mods.make_link as on an exFAT drive: no link can be made in folder."""
        real = game_update.link_to

        def link(where, target, **kwargs):
            if str(folder).casefold() in windows_long(where).casefold():
                raise OSError(1, 'Incorrect function', str(where))
            return real(where, target, **kwargs)
        return mock.patch.object(game_update, 'link_to', link)

    def test_an_owl_folder_that_cannot_hold_links_uses_the_spare_folder(self):
        with self.refuse_links_in(self.out), mock.patch.object(game_update, 'COPY_LIMIT', 10):  # a big folder, like the real one
            view = self.checked()
        self.assertEqual(Path(view).parent, self.spare)
        self.assertEqual(self.read(view / 'localcachepink/lumps/english' / LUMP), 'speech')
        self.assertTrue(any('could not be made' in m for m in self.messages))
        self.assertTrue(any('instead of the OWL folder' in m for m in self.messages))
        self.assertEqual([p for p in Path(windows_long(self.out)).iterdir()], [])  # nothing left in the OWL folder
        game_update.remove_view(view)
        self.assertEqual(self.read(self.base / 'sce_module/libc.prx'), 'base sce_module/libc.prx')

    def test_when_nothing_works_the_message_names_the_link_and_exfat(self):
        with self.refuse_links_in(self.root), mock.patch.object(game_update, 'COPY_LIMIT', 10), \
                mock.patch.object(game_update, 'volumes', return_value='E: exFAT, E: exFAT, E: exFAT'):
            with self.assertRaises(ValueError) as caught:
                self.checked()
        text = str(caught.exception)
        self.assertIn('could not make the link', text)
        self.assertIn('Incorrect function', text)
        self.assertIn(str(self.spare), text)  # the exact link: the last attempt was the spare folder
        self.assertIn('exFAT and FAT32 drives cannot hold links', text)
        self.assertIn('path lengths', text)

    def test_unreadable_everywhere_names_the_file_and_the_owl_folder_link(self):
        def unreadable(path):
            return OSError(22, 'Invalid argument') if 'lumps' in str(path) or 'streams' in str(path) else None
        # localcachepink stays a link in copy mode too (above COPY_LIMIT, like the real 48 GB folder)
        # and no hard links either (the real folders of the next attempt would be readable)
        with mock.patch.object(game_update, 'readable', unreadable), mock.patch.object(game_update, 'COPY_LIMIT', 10), \
                mock.patch('os.link', side_effect=OSError(1, 'no hard links')):
            with self.assertRaises(ValueError) as caught:
                self.checked()
        text = str(caught.exception)
        self.assertIn('cannot be read through links', text)
        self.assertIn('Invalid argument, error 22', text)
        self.assertEqual(list(Path(windows_long(self.out)).iterdir()), [])
        self.assertEqual([p for p in Path(windows_long(self.spare)).iterdir()], [])

    def test_stale_views_in_the_spare_folder_are_removed_without_touching_the_dumps(self):
        with mock.patch('patches.game_title_id', return_value='CUSA00002'):
            old = game_update.create_view(self.base, self.update, self.spare)
            fresh = game_update.create_view(self.base, self.update, self.spare)
        long_ago = os.stat(windows_long(old)).st_mtime - 2 * 24 * 3600
        os.utime(windows_long(old), (long_ago, long_ago))
        game_update.remove_stale_views(self.spare)
        self.assertFalse(Path(windows_long(old)).exists())
        self.assertTrue(Path(windows_long(fresh)).exists())
        self.assertEqual(self.read(self.base / 'localcachepink/lumps/english' / LUMP), 'speech')
        game_update.remove_view(fresh)


if __name__ == '__main__':
    unittest.main()
