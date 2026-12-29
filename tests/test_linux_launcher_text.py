# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher's own words on Linux (owl-14-linux, 2026-12-28): the page said "Native Windows port" and the
texture pack error named a Windows path (localcachepink\\lumps). Nothing here needs a Linux machine."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_platform  # noqa: E402
import kzsf_texpack  # noqa: E402
import kzsf_web  # noqa: E402


class PortText(unittest.TestCase):
    def texts(self, lang, linux):
        with tempfile.TemporaryDirectory() as temp, \
                mock.patch.object(core, 'LAUNCHER_FILE', Path(temp) / 'launcher.json'), \
                mock.patch.object(core, 'SETTINGS_FILE', Path(temp) / 'settings.ini'), \
                mock.patch.object(core, 'graphics_card', lambda: ('', 0)), \
                mock.patch.object(kzsf_web.kzsf_health, 'probe_result', lambda: {'error': '', 'devices': []}), \
                mock.patch.object(kzsf_web.kzsf_health, 'gpu_info', lambda core, fresh=False: {'error': '', 'devices': []}), \
                mock.patch.object(core, 'LANG', lang), \
                mock.patch.object(kzsf_platform, 'native_linux', lambda: linux):
            return kzsf_web.Api(core)._texts()

    def test_linux_says_native_linux_port(self):
        for lang, word in (('en', 'Native Linux port'), ('es', 'Port nativo para Linux')):
            texts = self.texts(lang, True)
            self.assertEqual(texts['home_sub'], word, lang)
            self.assertTrue(texts['footer_hint'].startswith(word), lang)
            self.assertNotIn('Windows', texts['home_sub'] + texts['footer_hint'], lang)

    def test_windows_is_unchanged(self):
        for lang, word in (('en', 'Native Windows port'), ('es', 'Port nativo para Windows')):
            texts = self.texts(lang, False)
            self.assertEqual(texts['home_sub'], word, lang)
            self.assertTrue(texts['footer_hint'].startswith(word), lang)


class PackError(unittest.TestCase):
    def test_the_path_uses_the_systems_separator(self):
        self.assertEqual(kzsf_texpack.shown_path('localcachepink', 'lumps', sep='/'), 'localcachepink/lumps')
        self.assertEqual(kzsf_texpack.shown_path('localcachepink', 'lumps', sep='\\'), 'localcachepink\\lumps')
        with mock.patch.object(kzsf_texpack.os, 'sep', '/'):
            self.assertEqual(kzsf_texpack.shown_path('localcachepink', 'lumps'), 'localcachepink/lumps')

    def test_the_build_error_names_it_that_way(self):
        src = (ROOT / 'launcher' / 'kzsf_texpack.py').read_text(encoding='utf-8')
        self.assertIn("shown_path('localcachepink', 'lumps')", src)
        self.assertNotIn("localcachepink\\\\lumps')", src)


if __name__ == '__main__':
    unittest.main()
