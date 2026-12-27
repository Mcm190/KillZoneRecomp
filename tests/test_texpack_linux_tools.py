# SPDX-License-Identifier: GPL-2.0-or-later
"""Build texture pack on Linux (kzsf_texpack): the tool paths per platform, texconv from bin/ (never
downloaded off Windows), the upscaler archive unpacked with its executable bit, and a clear refusal while
the Linux archive's SHA-256 is not pinned."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import io
import os
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_texpack  # noqa: E402


def fake_zip(exe_name):
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, 'w') as z:
        z.writestr(f'realesrgan-ncnn-vulkan-20220424-x/{exe_name}', b'binary')
        z.writestr('realesrgan-ncnn-vulkan-20220424-x/models/realesrgan-x4plus.bin', b'model')
        z.writestr('../escape.txt', b'no')
    return buffer.getvalue()


class TexpackToolsTests(unittest.TestCase):
    def setUp(self):
        self.port = Path(tempfile.mkdtemp())
        self.stop = threading.Event()

    def platform(self, name):
        return mock.patch.object(kzsf_texpack.sys, 'platform', name)

    def test_paths_per_platform(self):
        with self.platform('win32'):
            self.assertEqual(kzsf_texpack.texconv_path(self.port), self.port / 'tools' / 'texconv' / 'texconv.exe')
            self.assertEqual(kzsf_texpack.upscaler_path(self.port).name, 'realesrgan-ncnn-vulkan.exe')
            self.assertEqual(kzsf_texpack.extractor_path(self.port), self.port / 'bin' / 'kz_texextract.exe')
        with self.platform('linux'):
            self.assertEqual(kzsf_texpack.texconv_path(self.port), self.port / 'bin' / 'texconv')
            self.assertEqual(kzsf_texpack.upscaler_path(self.port), self.port / 'tools' / 'realesrgan' / 'realesrgan-ncnn-vulkan')
            self.assertEqual(kzsf_texpack.extractor_path(self.port), self.port / 'bin' / 'kz_texextract')

    def test_linux_runs_owls_upscaler_build_with_the_release_models(self):
        with self.platform('linux'):
            self.assertEqual(kzsf_texpack.run_upscaler_path(self.port), kzsf_texpack.upscaler_path(self.port))
            (self.port / 'bin').mkdir()
            (self.port / 'bin' / 'realesrgan-ncnn-vulkan').write_bytes(b'x')
            self.assertEqual(kzsf_texpack.run_upscaler_path(self.port), self.port / 'bin' / 'realesrgan-ncnn-vulkan')
        with self.platform('win32'):
            self.assertEqual(kzsf_texpack.run_upscaler_path(self.port), kzsf_texpack.upscaler_path(self.port))

    def test_estimates_only_for_measured_cards(self):
        with self.platform('win32'):
            self.assertEqual(kzsf_texpack.estimate_minutes('balanced', self.port, 'NVIDIA GeForce RTX 4090'), 205)
            self.assertEqual(kzsf_texpack.estimate_minutes('best', self.port, 'AMD Radeon RX 9070 XT'), 385)
            self.assertIsNone(kzsf_texpack.estimate_minutes('best', self.port, 'NVIDIA GeForce RTX 3060'))
            self.assertIsNone(kzsf_texpack.estimate_minutes('best', self.port, 'AMD Radeon RX 9070'))
        with self.platform('linux'):
            card = 'AMD Radeon RX 9070 XT (RADV GFX1201)'
            self.assertEqual(kzsf_texpack.estimate_minutes('quick', self.port, card), 9)   # 2022 upscaler
            (self.port / 'bin').mkdir(exist_ok=True)
            (self.port / 'bin' / 'realesrgan-ncnn-vulkan').write_bytes(b'x')
            self.assertEqual(kzsf_texpack.estimate_minutes('balanced', self.port, card), 245)   # OWL's build
            self.assertIsNone(kzsf_texpack.estimate_minutes('balanced', self.port, 'NVIDIA GeForce RTX 4090'))

    def test_linux_never_downloads_texconv(self):
        with self.platform('linux'), mock.patch.object(kzsf_texpack, '_download') as download:
            with self.assertRaisesRegex(OSError, 'comes with OWL for Linux'):
                kzsf_texpack.download_tools(self.port, lambda *a: None, self.stop)
            download.assert_not_called()

    def test_linux_refuses_an_unpinned_upscaler(self):
        (self.port / 'bin').mkdir()
        (self.port / 'bin' / 'texconv').write_bytes(b'x')
        with self.platform('linux'), mock.patch.object(kzsf_texpack, 'REALESRGAN_LINUX', ('https://example.invalid/x.zip', None)), \
                mock.patch.object(kzsf_texpack, '_download') as download:
            with self.assertRaisesRegex(OSError, 'not checked yet'):
                kzsf_texpack.download_tools(self.port, lambda *a: None, self.stop)
            download.assert_not_called()

    def test_linux_unpacks_the_upscaler_executable(self):
        (self.port / 'bin').mkdir()
        (self.port / 'bin' / 'texconv').write_bytes(b'x')

        def download(url, sha256, dest, progress, stop):
            self.assertEqual(sha256, 'a' * 64)
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(fake_zip('realesrgan-ncnn-vulkan'))
        with self.platform('linux'), mock.patch.object(kzsf_texpack, 'REALESRGAN_LINUX', ('https://example.invalid/x.zip', 'a' * 64)), \
                mock.patch.object(kzsf_texpack, '_download', side_effect=download):
            kzsf_texpack.download_tools(self.port, lambda *a: None, self.stop)
            exe = kzsf_texpack.upscaler_path(self.port)
        self.assertTrue(exe.is_file())
        self.assertTrue((exe.parent / 'models' / 'realesrgan-x4plus.bin').is_file())   # the wrapping folder lifted
        self.assertFalse((self.port / 'tools' / 'escape.txt').exists())
        self.assertFalse((self.port / 'escape.txt').exists())
        self.assertFalse((self.port / 'tools' / 'realesrgan.zip').exists())
        if os.name != 'nt':
            self.assertTrue(os.access(exe, os.X_OK))

    def test_windows_downloads_both_as_before(self):
        calls = []

        def download(url, sha256, dest, progress, stop):
            calls.append(url)
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(fake_zip('realesrgan-ncnn-vulkan.exe') if url.endswith('.zip') else b'exe')
        with self.platform('win32'), mock.patch.object(kzsf_texpack, '_download', side_effect=download):
            kzsf_texpack.download_tools(self.port, lambda *a: None, self.stop)
        self.assertEqual(calls, [kzsf_texpack.TEXCONV[0], kzsf_texpack.REALESRGAN[0]])

    def test_read_only_port_downloads_into_the_user_folder(self):
        user = Path(tempfile.mkdtemp())
        core = mock.Mock(PORT_DIR=str(self.port), USER_DIR=str(user))
        (self.port / 'bin').mkdir()
        (self.port / 'bin' / 'texconv').write_bytes(b'elf')

        def download(url, sha256, dest, progress, stop):
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(fake_zip('realesrgan-ncnn-vulkan'))
        with self.platform('linux'), mock.patch.object(kzsf_texpack.os, 'access', return_value=False), \
                mock.patch.object(kzsf_texpack, '_download', side_effect=download):
            root = kzsf_texpack.download_root(core)
            self.assertEqual(root, user)
            kzsf_texpack.download_tools(self.port, lambda *a: None, self.stop, root)
        self.assertTrue((user / 'tools' / 'realesrgan' / 'realesrgan-ncnn-vulkan').exists())
        self.assertFalse((self.port / 'tools').exists())
        with self.platform('linux'), mock.patch.object(kzsf_texpack.os, 'access', return_value=True):
            self.assertEqual(kzsf_texpack.download_root(core), self.port)


if __name__ == '__main__':
    unittest.main()
