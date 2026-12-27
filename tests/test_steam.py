"""Add to Steam and the Steam Input templates (launcher/kzsf_steam.py, B34): the shortcut file round trip, the
account folders, Steam running, the artwork from the player's own game folder, and the templates' structure
(compared with the ones Steam ships when Steam is installed here)."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import binascii
import os
import re
import shutil
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_steam as st  # noqa: E402


def fake_core(base, lang='en'):
    port = Path(base) / 'OWL'
    (port / 'launcher').mkdir(parents=True)
    return SimpleNamespace(PORT_DIR=port, LANG=lang)


def fake_steam(base, users=('1234',)):
    root = Path(base) / 'Steam'
    for user in users:
        (root / 'userdata' / user / 'config').mkdir(parents=True)
    (root / 'userdata' / '0').mkdir(parents=True, exist_ok=True)       # Steam's own placeholder: never an account
    (root / 'controller_base').mkdir(parents=True, exist_ok=True)
    return root


# A file in Steam's layout, byte by byte: one entry, no tags.
HAND_MADE = (b'\x00shortcuts\x00\x000\x00'
             b'\x02appid\x00' + struct.pack('<I', 0x80001234) +
             b'\x01AppName\x00Some Game\x00\x01Exe\x00"C:\\g\\g.exe"\x00\x01LaunchOptions\x00-x\x00'
             b'\x00tags\x00\x08\x08\x08\x08')


class BinaryVdf(unittest.TestCase):
    def test_reads_steams_layout(self):
        tree = st.parse_binary_vdf(HAND_MADE)
        entry = tree['shortcuts']['0']
        self.assertEqual((entry['AppName'], entry['Exe'], entry['LaunchOptions']), ('Some Game', '"C:\\g\\g.exe"', '-x'))
        self.assertEqual(entry['appid'], 0x80001234)
        self.assertEqual(entry['tags'], {})

    def test_writes_it_back_identically(self):
        self.assertEqual(st.write_binary_vdf(st.parse_binary_vdf(HAND_MADE)), HAND_MADE)

    def test_unknown_type_is_an_error_not_a_guess(self):
        with self.assertRaises(ValueError):
            st.parse_binary_vdf(b'\x07what\x00')

    def test_appid(self):
        crc = binascii.crc32(b'"C:\\x\\a.exe"Name') & 0xFFFFFFFF
        self.assertEqual(st.shortcut_appid('"C:\\x\\a.exe"', 'Name'), crc | 0x80000000)
        self.assertTrue(st.shortcut_appid('"a"', 'b') >= 0x80000000)


class Shortcut(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix='owlsteam-'))
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.vdf = self.tmp / 'config' / 'shortcuts.vdf'
        self.entry = st.shortcut_entry('C:\\OWL\\Killzone Shadow Fall.exe', st.NAME, 'C:\\OWL')

    def test_new_file(self):
        appid, added = st.add_shortcut(self.vdf, self.entry)
        self.assertTrue(added and appid == self.entry['appid'])
        tree = st.parse_binary_vdf(self.vdf.read_bytes())
        got = tree['shortcuts']['0']
        self.assertEqual((got['AppName'], got['LaunchOptions']), (st.NAME, '--play'))
        self.assertEqual(got['Exe'], '"C:\\OWL\\Killzone Shadow Fall.exe"')
        self.assertFalse((self.vdf.parent / st.BACKUP).exists())          # nothing to back up

    def test_second_click_changes_nothing(self):
        st.add_shortcut(self.vdf, self.entry)
        before = self.vdf.read_bytes()
        appid, added = st.add_shortcut(self.vdf, self.entry)
        self.assertFalse(added)
        self.assertEqual(appid, self.entry['appid'])
        self.assertEqual(self.vdf.read_bytes(), before)

    def test_other_games_are_kept_and_the_old_file_backed_up_once(self):
        self.vdf.parent.mkdir(parents=True)
        self.vdf.write_bytes(HAND_MADE)
        st.add_shortcut(self.vdf, self.entry)
        tree = st.parse_binary_vdf(self.vdf.read_bytes())
        self.assertEqual(tree['shortcuts']['0']['AppName'], 'Some Game')
        self.assertEqual(tree['shortcuts']['1']['AppName'], st.NAME)
        self.assertEqual((self.vdf.parent / st.BACKUP).read_bytes(), HAND_MADE)
        other = st.shortcut_entry('C:\\Other\\x.exe', 'X', 'C:\\Other')
        st.add_shortcut(self.vdf, other)
        self.assertEqual((self.vdf.parent / st.BACKUP).read_bytes(), HAND_MADE)   # still the first one

    def test_found_again_under_another_name(self):
        renamed = dict(self.entry, AppName='My Killzone')
        st.add_shortcut(self.vdf, renamed)
        _, added = st.add_shortcut(self.vdf, self.entry)
        self.assertFalse(added)

    def test_empty_file(self):
        self.vdf.parent.mkdir(parents=True)
        self.vdf.write_bytes(b'')
        self.assertTrue(st.add_shortcut(self.vdf, self.entry)[1])


class AddToSteam(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix='owlsteam-'))
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.core = fake_core(self.tmp)
        self.game = self.tmp / 'game'
        (self.game / 'sce_sys').mkdir(parents=True)
        try:
            from PIL import Image
            Image.new('RGB', (1920, 1080), (30, 60, 90)).save(self.game / 'sce_sys' / 'pic0.png')
            self.pillow = True
        except ImportError:
            (self.game / 'sce_sys' / 'pic0.png').write_bytes(b'\x89PNG fake')
            self.pillow = False

    def add(self, root, running=False):
        return st.add_to_steam(self.core, {'game_dir': str(self.game)}, root=root, running=lambda: running)

    def test_every_account_gets_it_with_its_pictures(self):
        root = fake_steam(self.tmp, ('1111', '2222'))
        text = self.add(root)
        self.assertIn('2 account', text)
        appid = st.shortcut_appid(f'"{st.launch_program(self.core)[0]}"', st.NAME)
        for user in ('1111', '2222'):
            config = root / 'userdata' / user / 'config'
            self.assertEqual(st.parse_binary_vdf((config / 'shortcuts.vdf').read_bytes())['shortcuts']['0']['AppName'],
                             st.NAME)
            for name in (f'{appid}.png', f'{appid}_hero.png'):
                self.assertTrue((config / 'grid' / name).is_file(), name)
        self.assertFalse((root / 'userdata' / '0' / 'config').exists())

    def test_picture_sizes(self):
        if not self.pillow:
            self.skipTest('no Pillow')
        from PIL import Image
        root = fake_steam(self.tmp)
        self.add(root)
        grid = root / 'userdata' / '1234' / 'config' / 'grid'
        sizes = {}
        for path in grid.iterdir():
            with Image.open(path) as image:
                sizes[re.sub(r'^\d+', '', path.name)] = image.size
        self.assertEqual(sizes, {'.png': (920, 430), 'p.png': (600, 900), '_hero.png': (1920, 620)})

    def test_windows_target_is_the_launcher_exe(self):
        with mock.patch.object(st.sys, 'platform', 'win32'):
            self.assertEqual(st.launch_program(self.core), (Path(self.core.PORT_DIR) / 'Killzone Shadow Fall.exe', '--play'))

    def test_linux_target_is_the_appimage_then_kzsf_sh_then_python(self):
        port = Path(self.core.PORT_DIR)
        with mock.patch.object(st.sys, 'platform', 'linux'), mock.patch.dict(os.environ, {'APPIMAGE': ''}):
            exe, options = st.launch_program(self.core)
            self.assertNotEqual(exe, port / 'Killzone Shadow Fall.exe')
            self.assertEqual(options, f'"{port / "launcher" / "kzsf_launcher.py"}" --play')
            (port / 'kzsf.sh').write_text('#!/bin/sh\n')
            self.assertEqual(st.launch_program(self.core), (port / 'kzsf.sh', '--play'))
            image = Path(self.tmp) / 'Killzone.AppImage'
            image.write_bytes(b'x')
            with mock.patch.dict(os.environ, {'APPIMAGE': str(image)}):
                self.assertEqual(st.launch_program(self.core), (image, '--play'))
            root = fake_steam(self.tmp)
            self.add(root)
            entry = st.parse_binary_vdf((root / 'userdata' / '1234' / 'config' / 'shortcuts.vdf').read_bytes())['shortcuts']['0']
            self.assertEqual((entry['Exe'], entry['LaunchOptions']), (f'"{port / "kzsf.sh"}"', '--play'))
            self.add(root)  # a second click finds the same shortcut
            self.assertEqual(len(st.parse_binary_vdf((root / 'userdata' / '1234' / 'config' / 'shortcuts.vdf').read_bytes())['shortcuts']), 1)

    def test_steam_open_changes_nothing(self):
        root = fake_steam(self.tmp)
        with self.assertRaises(st.SteamError) as caught:
            self.add(root, running=True)
        self.assertIn('Close it', str(caught.exception))
        self.assertFalse((root / 'userdata' / '1234' / 'config' / 'shortcuts.vdf').exists())

    def test_no_steam_and_no_account(self):
        with mock.patch.object(st, 'steam_root', lambda: None):
            with self.assertRaises(st.SteamError) as missing:
                st.add_to_steam(self.core, {}, running=lambda: False)
        self.assertIn('not found', str(missing.exception))
        empty = fake_steam(self.tmp, ())
        with self.assertRaises(st.SteamError) as caught:
            self.add(empty)
        self.assertIn('no account', str(caught.exception))

    def test_no_game_folder_picture(self):
        root = fake_steam(self.tmp)
        (self.game / 'sce_sys' / 'pic0.png').unlink()
        self.assertIn('No picture', self.add(root))
        self.assertTrue((root / 'userdata' / '1234' / 'config' / 'shortcuts.vdf').is_file())

    def test_twice(self):
        root = fake_steam(self.tmp)
        self.add(root)
        self.assertIn('already in Steam', self.add(root))

    def test_spanish(self):
        self.core.LANG = 'es'
        self.assertIn('Listo', self.add(fake_steam(self.tmp)))

    def test_name_is_the_games_own(self):
        self.assertEqual(st.NAME, 'Killzone Shadow Fall')
        self.assertIn('Killzone Shadow Fall (OWL)', st.OLD_NAMES)

    def old_owl_entry(self, root, user='1234', name='Killzone Shadow Fall (OWL)'):
        exe, options = st.launch_program(self.core)
        old = st.shortcut_entry(exe, name, self.core.PORT_DIR, '', options)
        config = root / 'userdata' / user / 'config'
        config.mkdir(parents=True, exist_ok=True)
        (config / 'shortcuts.vdf').write_bytes(HAND_MADE)
        st.add_shortcut(config / 'shortcuts.vdf', old)
        (config / st.BACKUP).unlink()        # as if 1.3 made the file: the backup comes from the rename
        return old, config

    def test_old_owl_entry_is_renamed_in_place_with_its_pictures(self):
        root = fake_steam(self.tmp)
        old, config = self.old_owl_entry(root)
        grid = config / 'grid'
        grid.mkdir()
        for name in (f'{old["appid"]}.png', f'{old["appid"]}p.jpg', f'{old["appid"]}_hero.png',
                     f'{old["appid"]}_logo.png', f'{old["appid"]}.json'):
            (grid / name).write_bytes(b'tool art ' + name.encode())
        (grid / '99999.png').write_bytes(b'another game')
        before = (config / 'shortcuts.vdf').read_bytes()
        text = self.add(root)
        self.assertIn('now called', text)
        shortcuts = st.parse_binary_vdf((config / 'shortcuts.vdf').read_bytes())['shortcuts']
        self.assertEqual(len(shortcuts), 2)                                   # renamed, not added
        self.assertEqual(shortcuts['0']['AppName'], 'Some Game')              # the other entry untouched
        new_id = st.shortcut_appid(old['Exe'], st.NAME)
        self.assertEqual((shortcuts['1']['AppName'], shortcuts['1']['appid']), (st.NAME, new_id))
        self.assertEqual((config / st.BACKUP).read_bytes(), before)
        for rest in ('.png', 'p.jpg', '_hero.png', '_logo.png', '.json'):
            self.assertEqual((grid / f'{new_id}{rest}').read_bytes(), b'tool art ' + f'{old["appid"]}{rest}'.encode())
            self.assertFalse((grid / f'{old["appid"]}{rest}').exists())
        self.assertEqual((grid / '99999.png').read_bytes(), b'another game')
        self.assertFalse((grid / f'{new_id}p.png').exists())                  # the tall .jpg counts: no OWL picture
        again = (config / 'shortcuts.vdf').read_bytes()
        self.assertIn('already in Steam', self.add(root))                     # idempotent
        self.assertEqual((config / 'shortcuts.vdf').read_bytes(), again)

    def test_a_name_the_player_chose_is_kept(self):
        root = fake_steam(self.tmp)
        _, config = self.old_owl_entry(root, name='My Killzone')
        before = (config / 'shortcuts.vdf').read_bytes()
        self.assertIn('already in Steam', self.add(root))
        self.assertEqual((config / 'shortcuts.vdf').read_bytes(), before)

    def test_old_name_on_another_program_is_not_ours(self):
        root = fake_steam(self.tmp)
        config = root / 'userdata' / '1234' / 'config'
        stranger = st.shortcut_entry('C:\\Emu\\emu.exe', 'Killzone Shadow Fall (OWL)', 'C:\\Emu', '', '--play')
        st.add_shortcut(config / 'shortcuts.vdf', stranger)
        self.add(root)
        names = [e['AppName'] for e in st.parse_binary_vdf((config / 'shortcuts.vdf').read_bytes())['shortcuts'].values()]
        self.assertEqual(sorted(names), ['Killzone Shadow Fall', 'Killzone Shadow Fall (OWL)'])   # added beside it

    def test_artwork_from_a_grid_tool_is_never_overwritten(self):
        root = fake_steam(self.tmp)
        exe, options = st.launch_program(self.core)
        appid = st.shortcut_appid(f'"{exe}"', st.NAME)
        grid = root / 'userdata' / '1234' / 'config' / 'grid'
        grid.mkdir(parents=True)
        (grid / f'{appid}.png').write_bytes(b'SteamGridDB wide')
        (grid / f'{appid}_hero.jpg').write_bytes(b'SteamGridDB hero')
        self.add(root)
        self.assertEqual((grid / f'{appid}.png').read_bytes(), b'SteamGridDB wide')
        self.assertEqual((grid / f'{appid}_hero.jpg').read_bytes(), b'SteamGridDB hero')
        self.assertFalse((grid / f'{appid}_hero.png').exists())
        if self.pillow:
            self.assertTrue((grid / f'{appid}p.png').is_file())             # only the missing tall one is made
        (grid / f'{appid}p.png').unlink(missing_ok=True)
        (grid / f'{appid}p.webp').write_bytes(b'tool tall')
        self.assertIn('kept', self.add(root))


def installed_templates():
    root = st.steam_root()
    folder = root / 'controller_base' / 'templates' if root else None
    return sorted(folder.glob('controller_*.vdf')) if folder and folder.is_dir() else []


class Templates(unittest.TestCase):
    def blocks(self, kind):
        return dict(st.parse_vdf_text(st.template_text(kind)))['controller_mappings']

    def groups(self, kind):
        return {dict(b)['id']: b for key, b in self.blocks(kind) if key == 'group'}

    def test_files_parse_and_round_trip(self):
        for kind in sorted(set(st.TEMPLATES.values())):
            text = st.template_text(kind)
            tree = st.parse_vdf_text(text)
            self.assertEqual(st.vdf_text(tree) + '\n', text)
            self.assertEqual(text.count('{'), text.count('}'))
            top = dict(tree)['controller_mappings']
            for key in ('version', 'title', 'description', 'controller_type', 'preset', 'localization'):
                self.assertIn(key, dict(top))

    def test_controller_types(self):
        self.assertEqual({k: dict(self.blocks(k))['controller_type'] for k in st.TEMPLATES.values()},
                         {'deck': 'controller_neptune', 'xbox360': 'controller_xbox360', 'xboxone': 'controller_xboxone',
                          'ps5': 'controller_ps5', 'ps4': 'controller_ps4', 'switch_pro': 'controller_switch_pro',
                          'generic': 'controller_generic', 'triton': 'controller_triton'})

    def test_file_names_follow_steams_pattern(self):
        for name, kind in st.TEMPLATES.items():
            ctype = dict(self.blocks(kind))['controller_type']
            self.assertTrue(name.startswith(ctype + '_'), name)

    def test_every_source_points_at_a_group(self):
        for kind in sorted(set(st.TEMPLATES.values())):
            groups = self.groups(kind)
            preset = dict(dict(self.blocks(kind))['preset'])
            for gid, source in preset['group_source_bindings'] and dict(preset['group_source_bindings']).items():
                self.assertIn(gid, groups, (kind, gid))
                self.assertTrue(source.endswith(' active'))
            ids = [dict(b)['id'] for key, b in self.blocks(kind) if key == 'group']
            self.assertEqual(len(ids), len(set(ids)))

    def test_deck_rear_buttons_are_the_owl_chord(self):
        switches = dict(self.groups('deck')['7'])['inputs']
        found = {}
        for name, body in switches:
            bindings = dict(dict(dict(body)['activators'])['Full_Press'])['bindings']
            found[name] = [value for _, value in bindings]
        chord = 'xinput_button JOYSTICK_LEFT'
        self.assertEqual(found['button_back_left_upper'], [chord, 'xinput_button dpad_up'])       # L4
        self.assertEqual(found['button_back_left'], [chord, 'xinput_button dpad_down'])            # L5
        self.assertEqual(found['button_back_right_upper'], [chord, 'xinput_button dpad_left'])    # R4
        self.assertEqual(found['button_back_right'], [chord, 'xinput_button dpad_right'])         # R5
        self.assertEqual(found['left_bumper'], ['xinput_button shoulder_left'])

    def test_xbox_style_has_no_rear_buttons_and_nothing_remapped(self):
        for kind in ('xbox360', 'xboxone'):
            switches = dict(self.groups(kind)['7'])['inputs']
            self.assertEqual([n for n, _ in switches], ['button_escape', 'button_menu', 'left_bumper', 'right_bumper'])
            face = dict(self.groups(kind)['0'])['inputs']
            buttons = [dict(dict(dict(b)['activators'])['Full_Press'])['bindings'][0][1] for _, b in face]
            self.assertEqual(buttons, [f'xinput_button {x}' for x in 'ABXY'])

    def inputs(self, kind, gid):
        found = {}
        for name, body in dict(self.groups(kind)[gid])['inputs']:
            bindings = dict(dict(dict(body)['activators'])['Full_Press'])['bindings']
            found[name] = [value for _, value in bindings]
        return found

    def test_every_template_parses_and_titles_are_unique_owl(self):
        titles = {}
        for name, kind in st.TEMPLATES.items():
            top = dict(self.blocks(kind))
            self.assertTrue(top['title'].startswith('OWL:'), name)
            spanish = dict(dict(top['localization'])['spanish'])['title']
            self.assertTrue(spanish.startswith('OWL:'), name)
            titles.setdefault(top['controller_type'], []).append(top['title'])
        for ctype, names in titles.items():
            self.assertEqual(len(names), len(set(names)), ctype)
        everything = [dict(self.blocks(k))['title'] for k in st.TEMPLATES.values()]
        self.assertEqual(len(set(everything)), len(set(st.TEMPLATES.values())) - 1)   # the two Xbox ones share it

    def test_dualsense_touchpad_and_create(self):
        chord = 'xinput_button JOYSTICK_LEFT'
        for kind in ('ps5', 'ps4'):
            self.assertEqual(self.inputs(kind, '7')['button_menu'], [st.PHOTO])
            self.assertEqual(self.inputs(kind, '10')['click'], ['xinput_button select'])
            right = self.inputs(kind, '11')
            self.assertEqual(right['dpad_north'], [chord, 'xinput_button dpad_up'])
            self.assertEqual(right['dpad_west'], [chord, 'xinput_button dpad_left'])
            preset = dict(dict(dict(self.blocks(kind))['preset'])['group_source_bindings'])
            self.assertEqual((preset['10'], preset['11']), ('left_trackpad active', 'right_trackpad active'))
            self.assertIn('Steam Input off', dict(self.blocks(kind))['description'])

    def test_paddles_hold_the_command_modifier(self):
        for kind in ('ps5', 'switch_pro', 'generic'):
            switches = self.inputs(kind, '7')
            self.assertEqual(switches['button_back_left'], ['xinput_button JOYSTICK_LEFT'], kind)
            self.assertEqual(switches['button_back_right'], ['xinput_button JOYSTICK_LEFT'], kind)
            self.assertEqual(switches['button_menu'], [st.PHOTO] if kind == 'ps5' else ['xinput_button select'])

    def test_capture_is_photo_mode_and_the_steam_controller_has_the_rear_buttons(self):
        self.assertEqual(self.inputs('switch_pro', '7')['button_capture'], [st.PHOTO])
        triton = self.inputs('triton', '7')
        self.assertEqual(triton['button_capture'], [st.PHOTO])
        self.assertEqual(triton['button_back_left_upper'], ['xinput_button JOYSTICK_LEFT', 'xinput_button dpad_up'])
        self.assertEqual(st.PHOTO.split(',')[0], 'key_press F8')

    def test_the_two_steam_pads_share_one_layout(self):
        """Steam Deck and Steam Controller: the same bindings on the same physical places and the same words;
        the Steam Controller only adds its Capture button (photo mode), which the Deck does not have."""
        deck, triton = self.inputs('deck', '7'), self.inputs('triton', '7')
        self.assertEqual(set(triton) - set(deck), {'button_capture'})
        self.assertEqual({k: v for k, v in triton.items() if k != 'button_capture'}, deck)
        for gid in ('0', '3', '4', '5', '8', '9'):
            self.assertEqual(self.groups('deck')[gid], self.groups('triton')[gid], gid)
        self.assertEqual(dict(dict(self.blocks('deck'))['preset']), dict(dict(self.blocks('triton'))['preset']))
        for lang in ('english', 'spanish'):
            d = dict(dict(dict(self.blocks('deck'))['localization'])[lang])
            t = dict(dict(dict(self.blocks('triton'))['localization'])[lang])
            self.assertEqual(d['description'].rsplit(' Steam Deck: ', 1)[0], t['description'].rsplit(' Steam Controller: ', 1)[0], lang)
            self.assertTrue(d['title'].startswith('OWL: Steam Deck, ') and t['title'].startswith('OWL: Steam Controller, '))
            self.assertEqual(d['title'].split(', ', 1)[1], t['title'].split(', ', 1)[1])

    def test_credit_and_both_languages(self):
        text = st.template_text('deck')
        self.assertIn('Hiliston', text)
        self.assertIn('"spanish"', text)
        self.assertIn('GPL-2.0', text)

    def test_texts_match(self):
        self.assertEqual(set(st.TEXTS['en']), set(st.TEXTS['es']))

    @unittest.skipUnless(installed_templates(), 'Steam is not installed here')
    def test_only_words_steams_own_templates_use(self):
        shipped = '\n'.join(p.read_text(encoding='utf-8-sig', errors='ignore') for p in installed_templates()).lower()
        words = set()
        for kind in sorted(set(st.TEMPLATES.values())):
            text = st.template_text(kind)
            # key presses: the key, not the label after the comma (Steam's own say "key_press F, Flashlight")
            # a key press by its command (Steam's controller_* templates press letters; OWL's photo mode is F8)
            words |= {re.sub(r'^key_press \w+$', 'key_press', m.split(',')[0].lower())
                      for m in re.findall(r'"binding"\t\t"([^"]+)"', text)}
            words |= {m.lower() for m in re.findall(r'"mode"\t\t"([^"]+)"', text)}
            words |= {m.lower() for m in re.findall(r'"[a-z_]+ (?:active|inactive)"', text)}
            words |= {f'"{n}"'.lower() for n in re.findall(r'^\t\t\t"(button_back_\w+|left_bumper|right_bumper|button_\w+)"$',
                                                           text, re.M)}
        for word in sorted(words):
            self.assertIn(word, shipped, word)

    def test_shipped_files_are_what_the_code_makes(self):
        for name, kind in st.TEMPLATES.items():
            shipped = (ROOT / 'docs' / 'steam-input' / name).read_text(encoding='utf-8')
            self.assertEqual(shipped, st.template_text(kind), name)

    def test_install_and_write(self):
        tmp = Path(tempfile.mkdtemp(prefix='owlsteam-'))
        self.addCleanup(shutil.rmtree, tmp, True)
        root = fake_steam(tmp)
        core = fake_core(tmp)
        self.assertIn(f'{len(st.TEMPLATES)} templates', st.install_templates(core, root))
        have = sorted(p.name for p in (root / 'controller_base' / 'templates').iterdir())
        self.assertEqual(have, sorted(st.TEMPLATES))
        self.assertEqual(st.write_templates(tmp / 'docs'), sorted(st.TEMPLATES))


class PageHooks(unittest.TestCase):
    def test_hooks_exist(self):
        web = (ROOT / 'launcher' / 'kzsf_web.py').read_text(encoding='utf-8')
        js = (ROOT / 'launcher' / 'web' / 'app.js').read_text(encoding='utf-8')
        for call in ('def steam_add', 'def steam_templates', "'id': 'steam_add'", "'id': 'steam_templates'"):
            self.assertIn(call, web)
        for call in ("case 'steam_add'", "case 'steam_templates'"):
            self.assertIn(call, js)


if __name__ == '__main__':
    unittest.main()
