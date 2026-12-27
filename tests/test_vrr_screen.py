from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_fps as fps  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402
from graphics_options import read_ini, write_keys  # noqa: E402


class VrrScreenTests(unittest.TestCase):
    """Display -> "My screen has variable refresh (G-Sync, FreeSync or VRR)" (vrr_screen, OWL 1.4 B12): Auto / Yes /
    No, Auto by default. It only picks which pacing hint is shown (gow3_refresh_advice.h ScreenFor)."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        (self.root / 'logs').mkdir()
        patches = [mock.patch.object(core, 'USER_DIR', self.root), mock.patch.object(core, 'LOGS_DIR', self.root / 'logs'),
                   mock.patch.object(core, 'SETTINGS_FILE', self.root / 'settings.ini'),
                   mock.patch.object(core, 'LAUNCHER_FILE', self.root / 'launcher.json'),
                   mock.patch.object(core, 'LANG', 'en'),
                   mock.patch.object(core, 'graphics_card', lambda: ('AMD Radeon RX 9070 XT', 16000)),
                   mock.patch.object(fps, '_windows_refresh', lambda: 144),
                   mock.patch.dict('os.environ', clear=False)]
        for patcher in patches:
            patcher.start()
            self.addCleanup(patcher.stop)
        fps._cached.clear()
        self.addCleanup(fps._cached.clear)

    def item(self, api):
        page = next(p for p in api.get_state()['pages'] if p['id'] == 'display')
        items = [i for s in page['sections'] for i in s['items']]
        keys = [i.get('key') or i['type'] for i in items]
        return next(i for i in items if i.get('key') == 'vrr_screen'), keys

    def test_auto_by_default_and_three_answers(self):
        self.assertEqual(core.GRAPHICS_DEFAULTS['vrr_screen'], 'auto')
        self.assertEqual(core.VRR_SCREENS, ('auto', 'yes', 'no'))
        self.assertEqual(core.load_graphics()['vrr_screen'], 'auto')

    def test_an_unknown_value_reads_as_auto(self):
        write_keys(core.SETTINGS_FILE, {'vrr_screen': 'maybe'})
        self.assertEqual(core.load_graphics()['vrr_screen'], 'auto')
        write_keys(core.SETTINGS_FILE, {'vrr_screen': 'no'})
        self.assertEqual(core.load_graphics()['vrr_screen'], 'no')

    def test_control_on_the_display_page(self):
        item, keys = self.item(kzsf_web.Api(core))
        self.assertEqual(item['type'], 'select')
        self.assertEqual(item['options'], [['auto', 'Auto'], ['yes', 'Yes'], ['no', 'No']])
        self.assertEqual(item['label'], 'My screen has variable refresh (G-Sync, FreeSync or VRR)')
        self.assertTrue(item['label'].startswith(fps.VRR_SETTING['en']))  # the advice sentence names it
        # Right under the frame-limit explanation, where the pacing hint is shown.
        self.assertEqual(keys[keys.index('vrr_screen') - 1], 'fps_explain')
        # One plain sentence: it must also be on in the driver and in the monitor; and what it does not do.
        self.assertIn('must also be switched on in the graphics driver and in the monitor', item['help'])
        self.assertIn('changes no pacing', item['help'])
        self.assertIn('Linux', item['help'])

    def test_spanish_texts(self):
        with mock.patch.object(core, 'LANG', 'es'):
            item, _ = self.item(kzsf_web.Api(core))
        self.assertEqual([o[1] for o in item['options']], ['Automático', 'Sí', 'No'])
        self.assertTrue(item['label'].startswith(fps.VRR_SETTING['es']))
        self.assertIn('menú del monitor', item['help'])

    def test_setting_it_saves_the_key_and_nothing_about_pacing(self):
        api = kzsf_web.Api(core)
        before = core.load_graphics()
        api.set('vrr_screen', 'yes')
        self.assertEqual(read_ini(core.SETTINGS_FILE)['vrr_screen'], 'yes')
        after = core.load_graphics()
        changed = {k for k in after if after[k] != before[k]}
        self.assertEqual(changed, {'vrr_screen'})


if __name__ == '__main__':
    unittest.main()
