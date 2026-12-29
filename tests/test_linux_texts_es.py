# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher's words outside Windows and in Spanish (1.4 text polish, 2026-12-29): the Spanish "On Linux" card
says what the English one says, point for point; on Linux no text sends the player to Notepad or names a Windows
user name; the Spanish frame-rate help is complete; the Spanish says "tarjeta gráfica" and "fotogramas"."""
import re
import sys
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_fps  # noqa: E402
import kzsf_linux_notes as notes  # noqa: E402
import kzsf_shaders  # noqa: E402
import kzsf_support  # noqa: E402

WINDOWS_ONLY = ('Notepad', 'Bloc de notas', 'Windows user name', 'usuario de Windows', 'C:\\Users')


def bundle():
    return SimpleNamespace(when=time.localtime(), owl='1.4.0', entries=[], cap=1024, shortened=False, missing=[],
                           problems=[])


class SpanishCard(unittest.TestCase):
    def test_every_point_has_its_spanish(self):
        self.assertEqual(notes.tr('title', 'es'), 'En Linux')
        for group in notes.GROUPS:
            self.assertEqual(len(notes.TEXTS['es'][group]), len(notes.TEXTS['en'][group]), group)
        self.assertEqual(set(notes.TEXTS['es']), set(notes.TEXTS['en']))

    def test_the_steps_stay_numbered(self):
        steps = [line[:2] for line in notes.tr('steam', 'es')]
        self.assertEqual(steps[1:4], ['1.', '2.', '3.'])
        self.assertIn('PROTON_ENABLE_NVAPI=1 %command%', notes.group_text('steam', 'es'))


class LinuxWords(unittest.TestCase):
    def test_see_whats_sent_on_linux(self):
        for module in (kzsf_shaders, kzsf_support):
            for lang in ('en', 'es'):
                core = SimpleNamespace(LANG=lang)
                with mock.patch.object(module, 'ON_WINDOWS', False):
                    words = ' '.join(module.texts(core).values())
                for word in WINDOWS_ONLY:
                    self.assertNotIn(word, words, (module.__name__, lang))
                self.assertIn('editor de texto' if lang == 'es' else 'text editor', words)

    def test_windows_keeps_its_words(self):
        with mock.patch.object(kzsf_shaders, 'ON_WINDOWS', True):
            self.assertIn('Notepad', kzsf_shaders.tr(SimpleNamespace(LANG='en'), 'ask_check'))
            self.assertIn('Bloc de notas', kzsf_shaders.tr(SimpleNamespace(LANG='es'), 'ask_check'))
        with mock.patch.object(kzsf_support, 'ON_WINDOWS', True):
            core = SimpleNamespace(LANG='en')
            self.assertIn('with Notepad', kzsf_support.readme_text(core, bundle()))
            self.assertIn('C:\\Users\\<user>', kzsf_support.manifest_text(bundle()))

    def test_the_zip_texts_on_linux(self):
        with mock.patch.object(kzsf_support, 'ON_WINDOWS', False):
            for lang in ('en', 'es'):
                text = kzsf_support.readme_text(SimpleNamespace(LANG=lang), bundle()) + kzsf_support.manifest_text(bundle())
                for word in WINDOWS_ONLY:
                    self.assertNotIn(word, text, lang)
                self.assertIn('/home/<user>', text)
                self.assertIn('Linux', text)


class SpanishWords(unittest.TestCase):
    def test_frame_rate_help_is_complete(self):
        self.assertEqual(set(kzsf_fps.TEXTS['en']) - set(kzsf_fps.TEXTS['es']), set())

    def test_tarjeta_grafica_and_fotogramas(self):
        # "cuadro" stays where it means a box ("el cuadro de texto"); frames are "fotogramas", the feature
        # "Generación de frames".
        for path in sorted((ROOT / 'launcher').glob('*.py')):
            text = path.read_text(encoding='utf-8')
            self.assertIsNone(re.search(r'(?i)\bplacas?\b', text), path.name)
            self.assertIsNone(re.search(r'(?i)\bcuadros\b|generación de cuadros', text), path.name)


if __name__ == '__main__':
    unittest.main()
