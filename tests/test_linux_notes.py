"""The "On Linux" card (launcher/kzsf_linux_notes.py): only on Linux, the same words as README.md "On Linux",
and the greyed upscaler reasons (kzsf_platform) say the same thing."""
import sys
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'launcher'))

import kzsf_linux_notes as notes  # noqa: E402
import kzsf_platform as plat  # noqa: E402


class LinuxNotesTests(unittest.TestCase):
    def test_nothing_on_windows(self):
        with mock.patch.object(plat, 'native_linux', return_value=False), \
                mock.patch.object(plat, 'under_wine', return_value=False):
            self.assertIsNone(notes.section())
            self.assertEqual(notes.wizard_note(), '')

    def test_card_on_linux_and_under_proton(self):
        with mock.patch.object(plat, 'native_linux', return_value=True), \
                mock.patch.object(plat, 'under_wine', return_value=False):
            card = notes.section()
            self.assertEqual(card['title'], 'On Linux')
            self.assertIn('Linux build', card['help'])
            self.assertEqual([i['type'] for i in card['items']], ['help'] * 4)
            self.assertIn('Advanced > On Linux', notes.wizard_note())
        with mock.patch.object(plat, 'native_linux', return_value=False), \
                mock.patch.object(plat, 'under_wine', return_value=True):
            self.assertIn('under Proton', notes.section()['help'])

    def test_spanish_card(self):
        # Its own words since 1.4 (tests/test_linux_texts_es.py checks it point for point).
        self.assertEqual(notes.tr('title', 'es'), 'En Linux')
        self.assertEqual(len(notes.tr('same', 'es')), len(notes.tr('same', 'en')))

    def test_readme_says_the_same(self):
        readme = (ROOT / 'README.md').read_text(encoding='utf-8')
        start = readme.index('## On Linux')
        section = ' '.join(readme[start:readme.index('\n## ', start + 5)].split())
        for group in notes.GROUPS:
            for line in notes.tr(group)[1:]:
                if line[:2] in ('1.', '2.', '3.') or 'PROTON_ENABLE_NVAPI' in line:
                    continue  # the steps are written with the README's own markup
                self.assertIn(' '.join(line.split()), section, line)

    def test_the_card_is_not_behind_what_was_checked(self):
        # owl-tools/linux/PARITY-FINAL.md and STEAMDECK-TEST-1227.md (2026-12-26/27): texture packs build on Linux,
        # frame generation shows two frames per game frame, a Steam Deck ran with its profile.
        same, differs, untested = (' '.join(notes.tr(g)) for g in ('same', 'differs', 'untested'))
        self.assertIn('AI texture packs: built on Linux', same)
        self.assertIn('Frame generation (FSR 3.1, 2x): two frames shown for each game frame', same)
        self.assertNotIn('cannot be built on Linux', differs)
        self.assertNotIn('adds fewer frames', untested)
        self.assertNotIn('Frame generation', untested)
        # The Deck: what its profile does, and what nobody tried. Never FSR 3.1 or frame generation there.
        self.assertIn('Steam Deck: the Deck profile is applied on the first start (720p with FSR 1, 30 FPS). '
                      'FSR 3.1 and frame generation stay off there.', differs)
        self.assertIn('A Steam Deck by hand', untested)
        self.assertNotIn('Steam Deck', same)

    def test_greyed_reasons_use_the_card_wording(self):
        card = ' '.join(' '.join(notes.tr(g)) for g in notes.GROUPS)
        self.assertIn('DLSS and XeSS need Windows DLLs', card)
        self.assertIn('Windows DLLs', plat.text('dlss'))
        self.assertIn('Windows DLLs', plat.text('xess'))
        self.assertIn("FSR 4.1.2 uses AMD's Windows DLLs: it runs with the Windows build under Proton, not in the "
                      'Linux build', card)
        self.assertTrue(plat.text('fsr412').startswith("FSR 4.1.2 uses AMD's Windows DLLs"))


if __name__ == '__main__':
    unittest.main()
