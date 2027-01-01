# SPDX-License-Identifier: GPL-2.0-or-later
"""FSR 4.1.2 through AMD's FSR SDK in the launcher (launcher/kzsf_ffx.py, backlog B27): the download is pinned
to the v2.4.0 commit, every file must match its SHA-256 (a wrong one is deleted, nothing half-written stays),
AMD's licence text is saved beside the DLLs, the game gets GOW3_FFX_DIR only for this choice and only when the
files check out (otherwise today's FSR 4), the choice is off by default, rollback to 1.2.0 maps it to FSR 4,
the texts exist in both languages and AMD's DLLs are never in git. No AMD file is downloaded or used: the
tests swap the pinned hashes for those of stand-in bytes."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_ffx as ffx  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_rollback  # noqa: E402
import kzsf_web  # noqa: E402

STAND_IN = {name: f'stand-in for {name}\n'.encode() * (i + 1) for i, (name, *_) in enumerate(ffx.FILES)}


def stand_in_files():
    """FILES with the stand-in bytes' hashes and sizes in place of AMD's."""
    return tuple((name, path, hashlib.sha256(STAND_IN[name]).hexdigest(), len(STAND_IN[name]))
                 for name, path, *_ in ffx.FILES)


class FakeServer:
    """urlopen stand-in: serves STAND_IN by URL, or other bytes for the names in `wrong`."""

    def __init__(self, wrong=()):
        self.urls, self.wrong = [], set(wrong)

    def __call__(self, request, timeout=None):
        url = request.full_url
        self.urls.append(url)
        name = next(n for n, path, *_ in ffx.FILES if url.endswith('/' + path))
        return io.BytesIO(b'not what AMD published' if name in self.wrong else STAND_IN[name])


class PinTests(unittest.TestCase):
    def test_pinned_to_the_v2_4_0_commit(self):
        self.assertEqual(ffx.TAG, 'v2.4.0')
        self.assertRegex(ffx.COMMIT, r'^[0-9a-f]{40}$')
        self.assertTrue(ffx.BASE.startswith('https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/'))
        self.assertIn(ffx.COMMIT, ffx.BASE)  # a commit, not a branch or a movable tag

    def test_the_two_vulkan_dlls_and_amds_licence(self):
        names = [name for name, *_ in ffx.FILES]
        self.assertEqual(names, ['amd_fidelityfx_loader_vk.dll', 'amd_fidelityfx_upscaler_vk.dll',
                                 ffx.LICENSE_NAME])
        for name, path, digest, size in ffx.FILES:
            self.assertRegex(digest, r'^[0-9a-f]{64}$')
            self.assertGreater(size, 0)
        self.assertTrue(dict((n, p) for n, p, *_ in ffx.FILES)[ffx.LICENSE_NAME].endswith('docs/license.md'))
        self.assertEqual(ffx.TOTAL_MB, 36)


class DownloadTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        patcher = mock.patch.object(ffx, 'FILES', stand_in_files())
        patcher.start()
        self.addCleanup(patcher.stop)
        ffx._checked.clear()
        self.folder = ffx.folder(self.root)

    def test_folder_is_next_to_the_port(self):
        self.assertEqual(self.folder, self.root / 'ffx_sdk')

    def test_missing_until_downloaded(self):
        state = ffx.status(self.folder)
        self.assertFalse(state['ok'])
        self.assertEqual(len(state['missing']), 3)

    def test_download_checks_and_keeps_the_licence(self):
        server = FakeServer()
        steps = []
        self.assertEqual(ffx.download(self.folder, lambda d, t: steps.append((d, t)), opener=server), 3)
        self.assertEqual(steps, [(1, 3), (2, 3), (3, 3)])
        self.assertTrue(ffx.status(self.folder)['ok'])
        self.assertEqual((self.folder / ffx.LICENSE_NAME).read_bytes(), STAND_IN[ffx.LICENSE_NAME])
        self.assertTrue(all(ffx.COMMIT in url for url in server.urls))
        self.assertEqual(list(self.folder.glob('*.part')), [])
        # Nothing to do the second time.
        self.assertEqual(ffx.download(self.folder, opener=FakeServer()), 0)

    def test_a_file_that_does_not_match_is_deleted(self):
        with self.assertRaises(OSError) as raised:
            ffx.download(self.folder, opener=FakeServer(wrong={'amd_fidelityfx_upscaler_vk.dll'}))
        self.assertIn('SHA-256', str(raised.exception))
        self.assertFalse((self.folder / 'amd_fidelityfx_upscaler_vk.dll').exists())
        self.assertEqual(list(self.folder.glob('*.part')), [])
        self.assertFalse(ffx.status(self.folder)['ok'])

    def test_a_changed_file_is_bad_and_fetched_again(self):
        ffx.download(self.folder, opener=FakeServer())
        dll = self.folder / 'amd_fidelityfx_loader_vk.dll'
        dll.write_bytes(b'x' * len(STAND_IN[dll.name]))  # same size, other bytes
        state = ffx.status(self.folder)
        self.assertEqual(state['bad'], [dll.name])
        server = FakeServer()
        self.assertEqual(ffx.download(self.folder, opener=server), 1)
        self.assertEqual(len(server.urls), 1)
        self.assertTrue(ffx.status(self.folder)['ok'])

    def test_a_failed_connection_leaves_no_part_file(self):
        def broken(request, timeout=None):
            raise OSError('connection refused')
        with self.assertRaises(OSError):
            ffx.download(self.folder, opener=broken)
        self.assertEqual(list(self.folder.glob('*')), [])


class GameEnvTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.graphics = {**core.GRAPHICS_DEFAULTS, 'render_resolution': '4K'}
        self.base = {**core.LAUNCHER_DEFAULTS, 'game_dir': 'x', 'upscale_quality': 'quality'}
        for patcher in (mock.patch.object(core.kzsf_platform, 'native_linux', return_value=False),
                        mock.patch.dict('os.environ', {}), mock.patch.object(ffx, 'FILES', stand_in_files()),
                        mock.patch.object(core, 'FFX_DIR', self.root / 'ffx_sdk')):
            patcher.start()
            self.addCleanup(patcher.stop)
        os.environ.pop('GOW3_FFX_DIR', None)
        ffx._checked.clear()

    def env(self, **settings):
        return core.game_env({**self.base, **settings}, dict(self.graphics), False)

    def test_off_by_default(self):
        self.assertEqual(core.LAUNCHER_DEFAULTS['res_method'], 'upscale')
        self.assertEqual(core.RES_METHODS[-1], 'fsr412')
        self.assertEqual(core.RES_METHODS[:4], ('upscale', 'fsr4', 'dlss', 'xess'))
        for card in (('AMD Radeon RX 9070 XT', 16384), ('AMD Radeon RX 7900 XTX', 24576),
                     ('NVIDIA GeForce RTX 4090', 24564), ('', 0)):
            self.assertNotEqual(core.auto_preset(card)[1], 'fsr412')

    def test_without_the_files_it_is_todays_fsr4(self):
        env = self.env(res_method='fsr412')
        self.assertEqual(env['GOW3_UPSCALER'], 'fsr4')
        self.assertNotIn('GOW3_FFX_DIR', env)

    def test_with_the_files_the_game_gets_the_folder(self):
        ffx.download(core.FFX_DIR, opener=FakeServer())
        env = self.env(res_method='fsr412')
        self.assertEqual(env['GOW3_UPSCALER'], 'fsr412')
        self.assertEqual(env['GOW3_FFX_DIR'], str(core.FFX_DIR))
        self.assertEqual(core.fsr3_in_use({**self.base, 'res_method': 'fsr412'}, self.graphics), (False, False))

    def test_other_methods_never_get_the_folder(self):
        ffx.download(core.FFX_DIR, opener=FakeServer())
        os.environ['GOW3_FFX_DIR'] = str(core.FFX_DIR)  # left over from somewhere
        for method, upscaler in (('upscale', 'fsr3'), ('fsr4', 'fsr4'), ('dlss', 'dlss')):
            env = self.env(res_method=method)
            self.assertEqual(env['GOW3_UPSCALER'], upscaler)
            self.assertNotIn('GOW3_FFX_DIR', env)

    def test_a_saved_value_survives_loading(self):
        self.assertEqual(core.SHARED_SETTINGS['res_method'][1]('fsr412'), 'fsr412')


class RollbackTests(unittest.TestCase):
    def test_1_2_0_gets_fsr4(self):
        data, ini = kzsf_rollback.safe_settings(core, {'res_method': 'fsr412'}, 'upscaler=fsr412\nother=1\n')
        self.assertIn('"res_method": "fsr4"', data)
        self.assertEqual(ini, 'upscaler=fsr4\nother=1\n')


class TextTests(unittest.TestCase):
    KEYS = ('ffx_files', 'ffx_ready', 'ffx_missing', 'ffx_bad', 'ffx_download', 'ffx_downloading', 'ffx_failed',
            'ffx_help')

    def test_texts_in_both_languages(self):
        for lang in ('en', 'es'):
            for key in self.KEYS:
                self.assertTrue(core.TEXTS[lang].get(key), (lang, key))
            self.assertTrue(kzsf_web.WEB_TEXTS[lang].get('res_method_fsr412'))
        self.assertIn('untested', kzsf_web.WEB_TEXTS['en']['res_method_fsr412'])
        self.assertIn('NOT TESTED', core.TEXTS['en']['ffx_help'])
        self.assertIn('{mb}', core.TEXTS['en']['ffx_missing'])

    def test_the_upscaler_list_and_the_files_row(self):
        source = (ROOT / 'launcher' / 'kzsf_web.py').read_text(encoding='utf-8')
        self.assertIn("t('res_method_fsr412')", source)
        self.assertIn("'type': 'ffx'", source)
        self.assertIn("'show_if': {'key': 'res_method', 'in': ['fsr412']}", source)
        script = (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8')
        self.assertIn("case 'ffx': control = ffxControl()", script)
        self.assertIn('api().ffx_download()', script)


class NotInGitTests(unittest.TestCase):
    def test_amds_dlls_are_never_committed(self):
        tracked = subprocess.run(['git', 'ls-files'], cwd=ROOT, capture_output=True, text=True, check=True).stdout
        self.assertNotIn('amd_fidelityfx', tracked.lower())
        ignored = subprocess.run(['git', 'check-ignore', '-q', 'ffx_sdk/amd_fidelityfx_upscaler_vk.dll'], cwd=ROOT)
        self.assertEqual(ignored.returncode, 0)


if __name__ == '__main__':
    unittest.main()
