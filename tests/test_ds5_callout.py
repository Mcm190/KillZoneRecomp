# SPDX-License-Identifier: GPL-2.0-or-later
"""The DualSense callout: what OWL drives on a DualSense and that it needs Steam Input off for the game.
In the launcher (Controls page, DualSense section: kzsf_launcher.TEXTS 'dualsense_callout', an item of
type "callout" in kzsf_web, drawn by web/app.js) and in the game (OWL tab, Controller and DualSense page:
gpu/shim/gow3_ds5_callout.h, one info row in gow3_overlay.cpp). Both say the same facts, name only what
is built, link to nothing and are always shown."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import re
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402

WEB = ROOT / 'launcher' / 'web'
SHIM = ROOT / 'gpu' / 'shim'
# What both texts have to say, as lower-case words.
FACTS = ('adaptive triggers', 'light bar', 'health', 'player lights', 'touchpad swipes', 'steam input',
         'properties > controller > disable steam input', 'non-steam shortcut', 'xbox pad')
# Not built, or not allowed in the line: no promises and no links.
NOT_IN_IT = ('haptic', 'rumble', 'gyro', 'speaker', 'microphone', 'soon', 'will ', 'http', 'www.', '.com')


def literal_at(text, start):
    """The C string that starts at text[start] (adjacent literals joined)."""
    out, piece = '', re.compile(r'\s*"((?:[^"\\]|\\.)*)"')
    while True:
        m = piece.match(text, start)
        if not m:
            return out
        out, start = out + m.group(1), m.end()


def header_text(name):
    source = (SHIM / 'gow3_ds5_callout.h').read_text(encoding='utf-8')
    return literal_at(source, source.index('=', source.index(f'{name} =')) + 1)


class LauncherTextTests(unittest.TestCase):
    def test_it_says_what_works_and_the_steam_input_rule(self):
        text = core.TEXTS['en']['dualsense_callout']
        for fact in FACTS + ('per weapon', 'off', 'on'):
            self.assertIn(fact, text.lower(), fact)
        self.assertIn('Steam Input is OFF', text)
        self.assertIn('With Steam Input ON the game only sees a normal Xbox pad', text)

    def test_nothing_that_is_not_built_and_no_link(self):
        for word in NOT_IN_IT:
            self.assertNotIn(word, core.TEXTS['en']['dualsense_callout'].lower(), word)

    def test_it_is_short(self):
        # Three lines in the launcher's window as it opens (1180 x 780: the note is about 830 px wide,
        # 13 px text; measured in both looks with this text of 348 characters), four in the smallest
        # window (960 x 640).
        self.assertLessEqual(len(core.TEXTS['en']['dualsense_callout']), 350)

    def test_spanish_says_the_same(self):
        # 2026-12-29: the Spanish launcher has its own line (it showed the English one before).
        text = core.TEXTS['es']['dualsense_callout']
        for fact in ('gatillos adaptativos', 'según el arma', 'barra de luz', 'salud', 'luces de jugador',
                     'panel táctil', 'steam input desactivado', 'propiedades > mando > desactivar steam input',
                     'no es de steam', 'steam input activado', 'mando xbox'):
            self.assertIn(fact, text.lower(), fact)
        for word in NOT_IN_IT + ('vibración', 'giroscopio', 'altavoz', 'micrófono', 'pronto'):
            self.assertNotIn(word, text.lower(), word)
        with mock.patch.object(core, 'LANG', 'es'):
            self.assertEqual(core.tr('dualsense_callout'), text)


class LauncherPageTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        user = Path(self.temp.name) / 'user'
        user.mkdir()
        probe = {'error': '', 'devices': []}
        for patcher in (mock.patch.object(core, 'USER_DIR', user),
                        mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'),
                        mock.patch.object(core, 'LAUNCHER_FILE', user / 'launcher.json'),
                        mock.patch.object(core, 'LANG', 'en'),
                        mock.patch.object(core, 'graphics_card', lambda: ('NVIDIA GeForce RTX 4090', 24564)),
                        mock.patch.object(kzsf_web.kzsf_health, 'probe_result', lambda: probe),
                        mock.patch.object(kzsf_web.kzsf_health, 'gpu_info', lambda core, fresh=False: probe)):
            patcher.start()
            self.addCleanup(patcher.stop)

    def section(self, lang):
        with mock.patch.object(core, 'LANG', lang):
            pages = kzsf_web.Api(core).get_state()['pages']
            title = core.tr('sec_dualsense')
        found = []

        def walk(sections):
            for s in sections or []:
                if s.get('title') == title and any(i.get('key') == 'adaptive_triggers' for i in s.get('items', [])):
                    found.append(s)
                walk(s.get('sections'))
        for page in pages:
            walk(page.get('sections'))
            for tab in page.get('tabs') or []:
                walk(tab.get('sections'))
        self.assertEqual(len(found), 1, 'one DualSense section in the pages')
        return found[0]

    def test_first_in_the_dualsense_section_and_always_shown(self):
        for lang in ('en', 'es'):
            items = self.section(lang)['items']
            self.assertEqual(items[0], {'type': 'callout', 'text': core.TEXTS[lang]['dualsense_callout']}, lang)
            self.assertNotIn('show_if', items[0])
            self.assertEqual(items[1]['key'], 'adaptive_triggers')
            self.assertEqual([i['type'] for i in items].count('callout'), 1)

    def test_the_page_draws_it_in_both_looks(self):
        script = (WEB / 'app.js').read_text(encoding='utf-8')
        self.assertIn("if (item.type === 'callout') return h('div.row-callout', h('div.banner.info', icon('info'), "
                      "h('div', item.text)));", script)
        # In full view: not through helpText(), which folds a text after two lines.
        self.assertNotIn("helpText(item.text)", script)
        for sheet in ('style.css', 'style2.css'):
            css = (WEB / sheet).read_text(encoding='utf-8')
            self.assertIn('.row-callout {', css, sheet)
            self.assertIn('.row-callout .banner {', css, sheet)
            self.assertIn('.banner.info', css, sheet)


class GameTextTests(unittest.TestCase):
    def test_the_same_facts_as_the_launcher(self):
        line = ' '.join(header_text(name) for name in ('Label', 'Value', 'Help')).lower()
        for fact in FACTS:
            self.assertIn(fact, line, fact)
        self.assertEqual(header_text('Label'), 'DualSense features')
        self.assertEqual(header_text('Value'), 'need Steam Input off')

    def test_nothing_that_is_not_built_and_no_link(self):
        line = ' '.join(header_text(name) for name in ('Label', 'Value', 'Help')).lower()
        for word in NOT_IN_IT:
            self.assertNotIn(word, line, word)

    def test_plain_characters(self):
        # The header is used as it is in both languages: no escapes, nothing outside ASCII.
        for name in ('Label', 'Value', 'Help'):
            text = header_text(name)
            self.assertTrue(text and text.isascii() and '\\' not in text, name)

    def test_the_help_fits_the_panel_like_the_longest_one_of_the_page(self):
        source = (SHIM / 'gow3_overlay.cpp').read_text(encoding='utf-8')
        page = source[source.index('case OwlPageController: {'):]
        page = page[:page.index('case OwlPageInterface: {')]
        longest = max(len(literal_at(page, m.end() - 1)) for m in re.finditer(r'T\(\s*"', page))
        self.assertGreater(longest, 150)  # the swipes help: two lines of the panel
        self.assertLessEqual(len(header_text('Help')), longest)

    def test_one_row_right_under_the_dualsense_header(self):
        source = (SHIM / 'gow3_overlay.cpp').read_text(encoding='utf-8')
        self.assertIn('#include "gow3_ds5_callout.h"', source)
        row = 'info(Gow3Ds5Callout::Label, Gow3Ds5Callout::Value, OwlStatus::None, Gow3Ds5Callout::Help);'
        self.assertEqual(source.count(row), 1)
        head, first = source.index('header("DUALSENSE");'), source.index('setting("adaptive_triggers"')
        self.assertTrue(head < source.index(row) < first)
        between = source[head:first]
        self.assertNotIn('if (', between)  # always shown
        self.assertNotIn('setting(', between)


if __name__ == '__main__':
    unittest.main()
