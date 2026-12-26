from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import shutil
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import game_update
from mods import is_link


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
            return game_update.create_checked_view(self.base, self.update, self.out, log=self.messages.append)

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


if __name__ == '__main__':
    unittest.main()
