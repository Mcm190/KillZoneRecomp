from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import gzip
import hashlib
import json
import os
import shutil
import sys
import tempfile
import unittest
from collections import namedtuple
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import dlc_scan  # noqa: E402
import guest_memory  # noqa: E402
import hook_scan  # noqa: E402
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402

LUMP = 'localcachepink/lumps/levels.a.core'
STREAM = 'localcachepink/streams/effects.b.corestream'
MODULE = 'prx/assets.c.prx'
SPEECH = 'assets_description.defaultsp_defaultsp_speech.core'
PATCH_LUMP = 'localcachepink/lumps/english/assets_description.x.core.patch'
DiskUsage = namedtuple('DiskUsage', 'total used free')
VULKAN_13 = (1 << 22) | (3 << 12) | 280
PLENTY = {'ram': 32000, 'commit_limit': 60000, 'commit_free': 40000}
LOW_COMMIT = {'ram': 16000, 'commit_limit': 20000, 'commit_free': 6000}


def write(path, content=b'0123456789'):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)


def gpu(**changes):
    device = {'name': 'NVIDIA GeForce RTX 3070', 'type': 2, 'api': VULKAN_13, 'vendor': 0x10de,
              'driver': (560 << 22) | (94 << 14), 'vram_mb': 8192, 'missing': []}
    device.update(changes)
    return {'error': '', 'devices': [device]}


def fake_sfo(path):
    try:
        return json.loads(Path(path).read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return None


class HealthTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.game, self.port = self.root / 'game', self.root / 'owl'
        self.port.mkdir()
        manifest = self.root / 'files.tsv.gz'
        with gzip.open(manifest, 'wt', encoding='utf-8') as f:
            f.write(f'10\t{LUMP}\n10\t{STREAM}\n0\t{MODULE}\n')
        user = self.port / 'user'
        self.saved = []
        for patcher in (mock.patch.object(core, 'PORT_DIR', self.port), mock.patch.object(core, 'USER_DIR', user),
                        mock.patch.object(core, 'PS4_DIR', user / 'ps4'),
                        mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'),
                        mock.patch.object(core, 'LANG', 'en'), mock.patch.object(core, 'read_sfo', fake_sfo),
                        mock.patch.object(dlc_scan, 'read_sfo', fake_sfo),
                        mock.patch.object(core, 'missing_streams', self.missing_streams),
                        mock.patch.object(core, 'save_launcher', lambda s: self.saved.append(dict(s))),
                        mock.patch.object(health, 'MANIFEST', manifest),
                        mock.patch.object(guest_memory, 'memory_status', return_value=PLENTY),
                        mock.patch.object(guest_memory, 'system_drive_free_mb', return_value=200000)):
            patcher.start()
            self.addCleanup(patcher.stop)
        self.make_game()

    def missing_streams(self, game_dir, update_dir=''):
        return [] if (Path(game_dir) / STREAM).is_file() else [STREAM.rsplit('/', 1)[-1]]

    def make_game(self, title='CUSA00190', version='01.81'):
        for name in ('eboot.bin', 'sce_module/libc.prx', LUMP, STREAM, MODULE, 'sce_discmap.plt',
                     'sce_discmap_patch.plt', 'localcachepink/lumps/english/x.core', PATCH_LUMP,
                     'localcachepink/lumps/english/' + SPEECH):
            write(self.game / name)
        write(self.game / 'sce_sys/param.sfo',
              json.dumps({'TITLE_ID': title, 'APP_VER': version, 'TITLE': 'Killzone'}).encode())

    def context(self, probe=None, graphics=None, ui='web', **settings):
        return health.Context(core, {'game_dir': str(self.game), 'update_dir': '', **settings},
                              graphics or {}, ui, probe or gpu())

    def run_one(self, check, **kwargs):
        return check(self.context(**kwargs))

    # -- game folder --------------------------------------------------------------------------

    # -- self-service help: facts, "when to open an issue", texture pack and RAM ----------------------

    def test_facts_name_the_build_without_any_file(self):
        import game_facts
        sha = hashlib.sha256((self.game / 'eboot.bin').read_bytes()).hexdigest()
        with mock.patch.object(health, 'links_allowed', return_value=True):
            other = self.run_one(health.check_facts)
            with mock.patch.dict(game_facts.KNOWN_EBOOTS, {sha: 'us0181'}):
                us = self.run_one(health.check_facts)
            with mock.patch.dict(game_facts.KNOWN_EBOOTS, {sha: 'dlcldr'}):
                dlcldr = self.run_one(health.check_facts)
        self.assertEqual((other.status, us.status, dlcldr.status), ('warn', 'ok', 'ok'))
        self.assertIn('a build OWL has not seen', other.detail)
        self.assertIn('Copy summary', other.fix)
        self.assertIn('the US 01.81 build OWL is made for', us.detail)
        self.assertIn('loads dlcldr.prx', dlcldr.detail)
        self.assertIn('10 bytes', us.detail)
        self.assertIn(sha[:8], us.detail)
        self.assertNotIn(sha, us.detail)            # the page shows the short form, the support file the whole hash
        self.assertIn('dlcldr.prx: not there.', us.detail)
        self.assertIn('sce_discmap_patch.plt: 10 bytes.', us.detail)
        self.assertIn('Symbolic links: allowed.', us.detail)

    def test_facts_with_dlcldr_prx_and_without_links(self):
        write(self.game / 'dlcldr.prx', b'abc')
        import link_modules
        with mock.patch.object(health, 'links_allowed', return_value=False), \
                mock.patch.object(link_modules, 'module', return_value={'symbols': [
                    dict(name='n#L#M', section=2, identity=('n', 'L', 'M'))]}):
            result = self.run_one(health.check_facts)
        self.assertIn('dlcldr.prx: 3 bytes', result.detail)
        self.assertIn('1 exports', result.detail)
        self.assertIn('Developer Mode is off', result.detail)

    def test_facts_unreadable_eboot_is_a_problem_with_the_antivirus_hint(self):
        import game_facts
        with mock.patch.object(game_facts, 'sha256_of', return_value=''):
            result = self.run_one(health.check_facts)
        self.assertEqual(result.status, 'problem')
        self.assertIn('antivirus', result.detail + result.fix)
        self.assertTrue(result.when)

    def test_facts_say_nothing_without_a_game_folder_or_eboot(self):
        self.assertIsNone(health.check_facts(health.Context(core, {'game_dir': ''}, {})))
        (self.game / 'eboot.bin').unlink()
        self.assertIsNone(self.run_one(health.check_facts))

    def test_facts_report_has_the_full_hashes_for_the_support_file(self):
        with mock.patch.object(health, 'links_allowed', return_value=True):
            lines = health.facts_report(core, {'game_dir': str(self.game), 'update_dir': ''})
        sha = hashlib.sha256((self.game / 'eboot.bin').read_bytes()).hexdigest()
        self.assertIn(f'SHA-256 {sha}', lines[0])
        self.assertEqual(lines[-1], 'Symbolic links: allowed')
        self.assertEqual(health.facts_report(core, {'game_dir': ''}), ['Game files: no game folder chosen'])

    def test_every_warning_and_problem_says_when_to_open_an_issue(self):
        for lang in ('en', 'es'):
            with mock.patch.object(core, 'LANG', lang):
                ctx = self.context()
                for cid in ('version', 'files', 'update', 'dlcldr', 'pathlen', 'view', 'names', 'onedrive', 'drive', 'write', 'gpu',
                            'vram', 'disk', 'memory', 'warmup', 'network', 'layers', 'hooks', 'facts', 'texpack', 'webview'):
                    ctx_check = ctx.check(cid, 'warn', 'x') if (cid + '_title') in health.TEXTS[lang] else None
                    self.assertIsNotNone(ctx_check, (cid, lang))
                    self.assertTrue(ctx_check.when, (cid, lang))
                    self.assertIn('when_' + cid, health.TEXTS[lang], (cid, lang))   # its own sentence, not the default
                self.assertEqual(ctx.check('files', 'ok', 'x').when, '')           # nothing to do: nothing to add

    def test_the_issue_hint_is_in_the_report_and_the_page_text(self):
        result = self.run_one(health.check_files)
        self.assertEqual(result.status, 'ok')
        (self.game / LUMP).unlink()
        result = self.run_one(health.check_files)
        shown = health.view(core, [result])
        self.assertTrue(shown['items'][0]['when'].startswith('Only if'))
        self.assertEqual(health.texts(core)['health_when_label'], 'When to open an issue:')

    def test_the_16_gb_texture_pack_case(self):
        import kzsf_packram
        for ram, preset, expected in ((16000, 'best', 'warn'), (23961, 'best', None), (32000, 'best', None),
                                      (16000, 'balanced', None), (8000, 'balanced', 'warn'), (16000, '', None)):
            with mock.patch.object(guest_memory, 'physical_memory_mb', return_value=ram), \
                    mock.patch.object(kzsf_packram, 'total_ram_mb', return_value=ram), \
                    mock.patch.object(health, 'active_texture_pack', return_value=('pack' if preset else '', preset)):
                result = self.run_one(health.check_texpack_ram)
            self.assertEqual(result.status if result else None, expected, (ram, preset))
        with mock.patch.object(kzsf_packram, 'total_ram_mb', return_value=16077), \
                mock.patch.object(health, 'active_texture_pack', return_value=('pack', 'best')):
            result = self.run_one(health.check_texpack_ram)
        # The launcher's own warning, word for word: one message in two places.
        self.assertEqual(result.detail, kzsf_packram.note('en', 'best', 16077))
        self.assertIn('This PC has 16 GB.', result.detail)
        self.assertIn('Balanced is recommended.', result.detail)
        self.assertEqual(result.action, 'texture_pack_off')
        self.assertIn('Balanced', result.fix)
        with mock.patch.object(kzsf_packram, 'total_ram_mb', return_value=None), \
                mock.patch.object(health, 'active_texture_pack', return_value=('pack', 'best')):
            self.assertIsNone(self.run_one(health.check_texpack_ram))

    def test_the_summary_has_what_a_helper_needs_and_no_file_contents(self):
        import kzsf_selfhelp
        run = self.port / 'user' / 'logs' / '2026-12-26_10-00-00'
        run.mkdir(parents=True)
        (run / 'errors.log').write_text('GPU [Render.Vulkan] <Warning> ext\nSTOP: out of guest memory\n', encoding='utf-8')
        (self.game / 'eboot.bin').write_bytes(b'SECRET-EBOOT-CONTENT')
        settings = {'game_dir': str(self.game), 'update_dir': ''}
        with mock.patch.object(health, 'links_allowed', return_value=False):
            results = health.view(core, health.run_checks(self.context(), (health.check_version, health.check_facts)))
            text = kzsf_selfhelp.summary_text(core, settings, {}, run, results)
        self.assertIn(f'OWL {core.OWL_VERSION}', text)
        self.assertIn('eboot.bin: 20 bytes', text)
        self.assertIn('SHA-256 ' + hashlib.sha256(b'SECRET-EBOOT-CONTENT').hexdigest(), text)
        self.assertNotIn('SECRET-EBOOT-CONTENT', text)
        self.assertIn('Symbolic links: not allowed (Developer Mode off)', text)
        self.assertIn('Check my setup: 1 finding(s):', text)           # the unknown build of the fake eboot
        self.assertIn('Last error line: STOP: out of guest memory', text)
        self.assertIn('Folders: game local', text)

    def test_the_summary_button_copies_or_hands_the_text_back(self):
        import kzsf_selfhelp
        import kzsf_web
        api = kzsf_web.Api.__new__(kzsf_web.Api)
        api._core, api._settings, api._graphics, api._run_dir, api._process = core, {}, {}, None, None
        with mock.patch.object(kzsf_selfhelp, 'summary_text', return_value='SUMMARY\n'), \
                mock.patch.object(kzsf_selfhelp, 'copy_to_clipboard', return_value=True):
            done = api.summary_copy()
        self.assertEqual((done['copied'], done['text']), (True, 'SUMMARY\n'))
        self.assertIn('copied', done['message'])
        with mock.patch.object(kzsf_selfhelp, 'summary_text', return_value='SUMMARY\n'), \
                mock.patch.object(kzsf_selfhelp, 'copy_to_clipboard', return_value=False):
            done = api.summary_copy()
        self.assertFalse(done['copied'])
        self.assertIn('SUMMARY', done['message'])
        with mock.patch.object(kzsf_selfhelp, 'summary_text', side_effect=RuntimeError('boom')):
            self.assertIn('RuntimeError', api.summary_copy()['error'])

    def test_a_good_dump_passes(self):
        for check in (health.check_version, health.check_files, health.check_update_copy):
            self.assertEqual(self.run_one(check).status, 'ok', check.__name__)
        self.assertIsNone(self.run_one(health.check_dlcldr))

    def test_no_folder_and_wrong_folder(self):
        result = health.check_version(health.Context(core, {'game_dir': ''}, {}))
        self.assertEqual((result.status, result.action), ('problem', 'choose_game'))
        result = health.check_version(health.Context(core, {'game_dir': str(self.port)}, {}))
        self.assertEqual(result.status, 'problem')
        self.assertIsNone(health.check_files(health.Context(core, {'game_dir': str(self.port)}, {})))

    def test_old_version_asks_for_the_update(self):
        self.make_game(version='01.00')
        (self.game / PATCH_LUMP).unlink()  # an unmerged base game has no patch lumps
        result = self.run_one(health.check_version)
        self.assertEqual((result.status, result.action), ('problem', 'choose_update'))

    def test_missing_lump_and_stream_are_problems(self):
        for name in (LUMP, STREAM, MODULE):
            self.make_game()
            (self.game / name).unlink()
            result = self.run_one(health.check_files)
            self.assertEqual(result.status, 'problem', name)
            self.assertIn(name.rsplit('/', 1)[-1], result.detail)

    def test_empty_and_truncated_files(self):
        write(self.game / LUMP, b'')
        self.assertEqual(self.run_one(health.check_files).status, 'problem')
        write(self.game / LUMP, b'0123')
        self.assertEqual(self.run_one(health.check_files).status, 'warn')
        write(self.game / LUMP, b'longer than the original')  # a mod
        self.assertEqual(self.run_one(health.check_files).status, 'ok')

    def test_missing_eboot_module_or_language(self):
        (self.game / 'sce_module/libc.prx').unlink()
        self.assertEqual(self.run_one(health.check_files).status, 'problem')
        self.make_game()
        shutil.rmtree(self.game / 'localcachepink/lumps/english')
        self.assertEqual(self.run_one(health.check_files).status, 'problem')

    # -- languages: the speech lump decides (EU release; Lesca #47, #53, #108) -----------------

    def lumps(self, **languages):
        """The language folders of the game: {name: [files]}; the update's when called with a root."""
        shutil.rmtree(self.game / 'localcachepink/lumps/english')
        for name, files in languages.items():
            (self.game / 'localcachepink/lumps' / name).mkdir(parents=True, exist_ok=True)
            for file in files:
                write(self.game / 'localcachepink/lumps' / name / file)

    def test_a_language_counts_only_with_its_speech_lump(self):
        self.lumps(english=['x.core'], french=[SPEECH], german=[SPEECH + '.patch'], spanish=['x.core'],
                   italian=[])
        names = lambda: [entry[0] for entry in core.game_languages(str(self.game))]  # noqa: E731
        self.assertEqual(names(), ['french', 'german'])
        self.assertEqual(core.incomplete_languages(str(self.game)), ['english', 'spanish', 'italian'])
        self.assertEqual(core.game_languages('', ''), [])

    def test_the_update_folder_can_complete_a_language(self):
        self.lumps(english=['x.core'], french=[SPEECH])
        update = self.root / 'update'
        write(update / 'sce_sys/param.sfo', b'{}')
        write(update / 'localcachepink/lumps/english' / (SPEECH + '.patch'))
        write(update / 'localcachepink/lumps/german/y.core')
        self.assertEqual([e[0] for e in core.game_languages(str(self.game), str(update))], ['english', 'french'])
        self.assertEqual(core.incomplete_languages(str(self.game), str(update)), ['german'])
        self.assertEqual([e[0] for e in core.game_languages(str(self.game))], ['french'])

    def test_a_saved_incomplete_language_falls_back_like_automatic(self):
        self.lumps(english=['x.core'], french=[SPEECH], german=[SPEECH])
        settings = {'game_dir': str(self.game), 'update_dir': ''}
        with mock.patch.object(core, 'WINDOWS', False):
            self.assertEqual(core.game_language_id({**settings, 'game_language': 'german'}), 4)  # complete: kept
            # english has the folder but not the speech lump: Automatic's answer (no English: the first
            # complete one), not the broken language.
            self.assertEqual(core.game_language_id({**settings, 'game_language': 'english'}), 2)
            self.assertEqual(core.game_language_id({**settings, 'game_language': 'auto'}), 2)
        self.assertEqual(core.game_language_id({'game_dir': str(self.root / 'nothing')}), 1)

    def test_check_files_names_the_incomplete_languages(self):
        self.lumps(english=['x.core'])  # the EU dump's state
        result = self.run_one(health.check_files)
        self.assertEqual((result.status, result.action), ('problem', 'choose_game'))
        self.assertIn('english', result.detail)
        self.assertIn(SPEECH, result.detail)
        self.assertIsNone(self.run_one(health.check_lang))  # check_files already speaks
        shutil.rmtree(self.game / 'localcachepink/lumps/english')
        self.assertNotIn(SPEECH, self.run_one(health.check_files).detail)  # no folder at all: the old text

    def test_check_lang_warns_only_for_a_mix(self):
        self.assertIsNone(self.run_one(health.check_lang))  # complete
        self.lumps(english=[SPEECH], german=['x.core'], italian=[])
        result = self.run_one(health.check_lang)
        self.assertEqual(result.status, 'warn')
        self.assertIn('german, italian', result.detail)
        self.assertEqual(self.run_one(health.check_files).status, 'ok')
        self.assertIn(health.check_lang, health.CHECKS)
        self.assertIsNone(health.check_lang(health.Context(core, {'game_dir': ''}, {})))

    def test_hong_kong_release_is_accepted_as_untested(self):
        self.make_game(title='CUSA00065')
        ok, message, needs_update = core.check_game(self.game, '')
        self.assertEqual((ok, needs_update), (True, False))
        self.assertIn('CUSA00065', message)
        self.assertIn('untested', message)
        result = self.run_one(health.check_version)
        self.assertEqual(result.status, 'warn')
        self.assertIn('CUSA00065', result.detail)
        self.assertIn('CUSA00065', core.TITLE_IDS)
        self.assertIn('CUSA00065', core.TEXTS['en']['game_folder_help'])

    def test_saves_of_the_hong_kong_release_are_adopted(self):
        savedata = core.PS4_DIR / 'savedata' / '1'
        write(savedata / 'CUSA00065' / 'sdimg_SPRJ0005')
        core.adopt_region_saves()
        self.assertTrue((savedata / core.TITLE_ID / 'sdimg_SPRJ0005').is_file())
        self.assertTrue((savedata / 'CUSA00065' / 'sdimg_SPRJ0005').is_file())  # copied, not moved

    def test_other_region_warns_and_tolerates_other_lumps(self):
        self.make_game(title='CUSA00002')
        self.assertEqual(self.run_one(health.check_version).status, 'warn')
        (self.game / LUMP).unlink()
        self.assertEqual(self.run_one(health.check_files).status, 'warn')
        (self.game / STREAM).unlink()
        self.assertEqual(self.run_one(health.check_files).status, 'problem')

    # -- the update is read from the files, not only param.sfo (Lesca #114) -------------------

    def verdict(self, **settings):
        return core.check_game(self.game, settings.get('update_dir', ''))

    def test_merged_dump_with_an_old_param_sfo_is_01_81(self):
        self.make_game(version='01.00')  # the merge tool kept the base game's param.sfo
        ok, message, needs_update = self.verdict()
        self.assertEqual((ok, needs_update), (True, False))
        self.assertIn('01.81', message)
        self.assertNotIn('⚠', message)
        for check in (health.check_version, health.check_update_copy):
            result = self.run_one(check)
            self.assertEqual(result.status, 'ok', check.__name__)
        self.assertIn('01.81', result.detail)

    def test_the_01_81_eboot_alone_is_enough(self):
        self.make_game(version='01.00')
        (self.game / PATCH_LUMP).unlink()
        self.assertFalse(core.check_game(self.game, '')[0])  # no patch lumps, wrong eboot
        with mock.patch.object(core, 'EBOOT_0181_SIZE', 10), mock.patch.object(
                core, 'EBOOT_0181_SHA256', hashlib.sha256(b'0123456789').hexdigest()):
            self.assertTrue(core.eboot_is_0181(self.game))
            self.assertEqual(core.check_game(self.game, '')[0::2], (True, False))
            write(self.game / 'eboot.bin', b'0123456780')  # same size, other content
            self.assertFalse(core.eboot_is_0181(self.game))

    def test_the_eboot_is_hashed_only_when_its_size_fits(self):
        with mock.patch('hashlib.sha256', side_effect=AssertionError('hashed')):
            self.assertFalse(core.eboot_is_0181(self.game))  # 10 bytes
            self.assertFalse(core.eboot_is_0181(self.root / 'no such folder'))
        self.assertEqual((core.EBOOT_0181_SIZE, len(core.EBOOT_0181_SHA256)), (30105638, 64))

    def test_a_merge_without_sce_discmap_patch_is_not_partial(self):
        (self.game / 'sce_discmap_patch.plt').unlink()
        ok, message, needs_update = self.verdict()
        self.assertEqual((ok, needs_update), (True, False))
        self.assertNotIn('⚠', message)
        self.assertFalse(core.partial_update(self.game))
        self.assertEqual(self.run_one(health.check_update_copy).status, 'ok')
        # Any region: patch lumps in the lumps folder itself count, and in a language folder.
        self.make_game(title='CUSA00002')
        (self.game / PATCH_LUMP).unlink()
        write(self.game / 'localcachepink/lumps/assets_description.y.core.patch')
        self.assertFalse(core.partial_update(self.game))

    def test_a_partial_copy_still_warns(self):
        # Only sce_sys copied: param.sfo says 01.81, but no patch lump and not the 01.81 eboot.
        (self.game / PATCH_LUMP).unlink()
        ok, message, needs_update = self.verdict()
        self.assertEqual((ok, needs_update), (True, False))
        self.assertIn('⚠', message)
        self.assertTrue(core.partial_update(self.game))
        result = self.run_one(health.check_update_copy)
        self.assertEqual((result.status, result.action), ('problem', 'choose_game'))
        self.assertNotIn('sce_discmap_patch', result.detail)

    def test_an_unmerged_base_game_still_asks_for_the_update(self):
        self.make_game(version='01.00')
        (self.game / PATCH_LUMP).unlink()
        ok, message, needs_update = self.verdict()
        self.assertEqual((ok, needs_update), (False, True))
        self.assertEqual(self.run_one(health.check_version).action, 'choose_update')
        update = self.root / 'update'
        write(update / 'sce_sys/param.sfo', json.dumps({'TITLE_ID': 'CUSA00190', 'APP_VER': '01.81'}).encode())
        write(update / 'eboot.bin')
        self.assertEqual(self.verdict(update_dir=str(update))[0::2], (True, True))

    def test_unreadable_update_links_have_a_plain_hint(self):
        # Issue #24: run.py stops with this sentence when the view of game + update cannot be read.
        run = self.root / 'run'
        write(run / 'errors.log', b'The game and its update cannot be read through links in the OWL folder: x (y)')
        for lang in ('en', 'es'):
            with mock.patch.object(core, 'LANG', lang):
                hint = core.crash_hint(run)
            self.assertIn('NTFS', hint)
            self.assertNotIn('hint_view_links', hint)

    def test_memory_refused_in_play_names_the_options_to_lower(self):
        # vk_host_memory.cpp, Reserve: the game's clean stop when Windows refuses it memory in play
        # (crash matrix cell H01: 4K, the Best pack, a commit limit that cannot move).
        run = self.root / 'run'
        write(run / 'errors.log', b'Runtime: out of memory: Windows refused the game more memory and nothing was '
                                  b'left to give back (0 MiB of commit free; the reserve was given back 1 times). '
                                  b'Lower the render resolution or the texture pack, or close other programs; is '
                                  b'the page file large enough?\n')
        for lang, words in (('en', 'Render resolution'), ('es', 'Resolución de render')):
            with mock.patch.object(core, 'LANG', lang):
                hint = core.crash_hint(run)
                text = core.game_ended_text(21, run)
            self.assertIn(words, hint)
            self.assertNotIn('1450', hint)  # not the start-up hint of the guest memory
            self.assertNotIn('21', text)    # the game's own clean stop: no "error code" wording
        # The guest memory's own stop keeps its hint.
        write(run / 'errors.log', b'Runtime: cannot create 6080 MiB of guest memory (error 1450)\n')
        with mock.patch.object(core, 'LANG', 'en'):
            self.assertIn('1450', core.crash_hint(run))

    def test_a_driver_that_makes_no_pipeline_has_its_own_hint(self):
        # vk_pipeline_common.cpp, PipelineFallback::Reject: the stop line of a driver that rejects everything.
        run = self.root / 'run'
        write(run / 'errors.log', b'STOP: the GPU driver could not create any of the 32 pipelines the game asked '
                                  b'for (the last one: graphics pipeline 0x1, answer ErrorInitializationFailed); '
                                  b'driver x. Update the GPU driver or reinstall it cleanly, restart the PC and '
                                  b'start the game again.\n')
        for lang, words in (('en', 'graphics driver rejected every shader'), ('es', 'controlador gráfico rechazó')):
            with mock.patch.object(core, 'LANG', lang):
                hint = core.crash_hint(run)
            self.assertIn(words, hint)
            self.assertNotIn('hint_pipeline_driver', hint)
        # One rejected pipeline is not a stop: the old renderer line keeps its own hint.
        write(run / 'errors.log', b'STOP: GPU library assertion failed (see GPU log above); thread x\n')
        with mock.patch.object(core, 'LANG', 'en'):
            self.assertIn('renderer check failed', core.crash_hint(run))

    def test_a_view_that_cannot_be_made_has_the_same_hint(self):
        run = self.root / 'run'
        write(run / 'errors.log', b'The game and its update cannot be combined: Windows could not make the link x (y)')
        self.assertIn('NTFS', core.crash_hint(run))

    def test_a_missing_data_file_of_another_copy_names_the_file_and_the_version(self):
        # The EU support case: the runtime and probe.c name the file and say the copy is not the US one.
        run = self.root / 'run'
        write(run / 'errors.log', b'Game fatal error: could not load the data file cache:lumps/english/a.core\n'
                                  b'  game file: E:\\KZ\\localcachepink\\lumps\\english\\a.core (not there)\n'
                                  b'Game version: this build is for the US 01.81 version (CUSA00190); the EU version '
                                  b'CUSA00002 is not confirmed (this copy: CUSA00002, eboot.bin 1234abcd)\n')
        for lang, words in (('en', 'not confirmed'), ('es', 'no está confirmada')):
            with mock.patch.object(core, 'LANG', lang):
                hint = core.crash_hint(run)
            self.assertIn('cache:lumps/english/a.core', hint)
            self.assertIn('E:\\KZ\\localcachepink\\lumps\\english\\a.core (not there)', hint)
            self.assertIn('CUSA00190', hint)
            self.assertIn('CUSA00002, eboot.bin 1234abcd', hint)
            self.assertIn(words, hint)
            self.assertNotIn('hint_', hint)

    def test_the_runtime_version_line_alone_still_gives_the_version_hint(self):
        run = self.root / 'run'
        write(run / 'errors.log', b'Fault: exception 0xc0000005\n')
        write(run / 'game.log', b'Runtime: open(/app0/x.core) -> not found: E:\\KZ\\x.core\n'
                                b'Runtime: game version: this build is for the US 01.81 version (CUSA00190); the EU '
                                b'version CUSA00002 is not confirmed (this copy: CUSA00002, eboot.bin 1234abcd)\n')
        self.assertIn('CUSA00002, eboot.bin 1234abcd', core.crash_hint(run))
        write(run / 'game.log', b'Runtime: open(/app0/x.core) -> not found: E:\\KZ\\x.core\n')
        self.assertEqual(core.crash_hint(run), '')  # the US copy: no version sentence

    def test_language_folders_are_read_past_260_characters(self):
        if os.name != 'nt':
            self.skipTest('Windows paths')
        deep = self.root / ('g' * 120) / ('h' * 60)
        folder = '\\\\?\\' + str(deep / 'localcachepink/lumps/spanish')
        os.makedirs(folder)
        with open(folder + '\\' + core.LANGUAGE_MARKERS[0], 'w') as f:
            f.write('x')
        real_stat = os.stat

        def legacy_stat(path, *args, **kwargs):  # LongPathsEnabled off: long plain paths read as missing
            text = os.fspath(path)
            if isinstance(text, str) and not text.startswith('\\\\') and len(os.path.abspath(text)) >= 260:
                raise FileNotFoundError(2, 'not found', text)
            return real_stat(path, *args, **kwargs)
        with mock.patch('os.stat', legacy_stat):
            self.assertEqual(core.language_folders(str(deep)), {'spanish': True})

    def test_dlcldr_stop_in_game_log_has_a_plain_hint(self):
        # Issues #5/#19/#129: the runtime stops with error 20 at an import of dlcldr.prx.
        run = self.root / 'run2'
        write(run / 'game.log', b'STOP: first unsupported PS4 import: 4qL3yyKEXoM#dlcldr (index 194)\n')
        write(run / 'errors.log', b'')
        for lang in ('en', 'es'):
            with mock.patch.object(core, 'LANG', lang):
                hint = core.crash_hint(run)
            self.assertIn('30,105,638' if lang == 'en' else '30.105.638', hint)
        write(run / 'game.log', b'STOP: first unsupported PS4 import: abc#libkernel (index 1)\n')
        self.assertEqual(core.crash_hint(run), '')  # other imports: no dlcldr advice

    def test_stray_dlcldr_only_informs(self):
        write(self.game / 'dlcldr.prx')
        self.assertEqual(self.run_one(health.check_dlcldr).status, 'ok')

    def test_dlcldr_with_the_other_eboot_warns(self):
        # Issues #5/#19/#129: the PKG-extractor eboot.bin (sha256 ed2ca08d...) loads dlcldr.prx.
        write(self.game / 'dlcldr.prx')
        write(self.game / 'eboot.bin', b'not the real eboot')
        with mock.patch.object(health, 'EBOOT_DLCLDR_SHA256', hashlib.sha256(b'not the real eboot').hexdigest()):
            check = self.run_one(health.check_dlcldr)
        self.assertEqual(check.status, 'warn')
        self.assertIn('434e9ac1', check.fix)
        self.assertEqual(self.run_one(health.check_dlcldr).status, 'ok')  # another eboot: only informs
        (self.game / 'dlcldr.prx').unlink()
        with mock.patch.object(health, 'EBOOT_DLCLDR_SHA256', hashlib.sha256(b'not the real eboot').hexdigest()):
            self.assertIsNone(self.run_one(health.check_dlcldr))  # no dlcldr.prx: nothing to say

    # -- folders and disk ---------------------------------------------------------------------

    def test_path_length(self):
        self.assertEqual(self.run_one(health.check_path_length).status, 'ok')
        with mock.patch.object(health, 'MAX_PATH', 20):
            self.assertEqual(self.run_one(health.check_path_length).status, 'warn')
        with mock.patch.object(core, 'PORT_DIR', self.port / ('x' * 160)):
            self.assertEqual(self.run_one(health.check_path_length).status, 'warn')

    # -- issue #24: the game + update view before the first start ---------------------------

    def with_update(self):
        """An unmerged 01.00 game plus a separate 01.81 update folder (the case of issue #24)."""
        self.make_game(version='01.00')
        (self.game / PATCH_LUMP).unlink()
        update = self.root / 'update'
        write(update / 'sce_sys/param.sfo', json.dumps({'TITLE_ID': 'CUSA00190', 'APP_VER': '01.81'}).encode())
        write(update / 'eboot.bin')
        write(update / PATCH_LUMP)
        title = mock.patch('patches.game_title_id', return_value='CUSA00190')
        title.start()
        self.addCleanup(title.stop)
        import game_update  # the folder a view moves to when OWL's cannot hold it: the test's own
        spare = mock.patch.object(game_update, 'spare_folder', return_value=self.root / 'spare')
        spare.start()
        self.addCleanup(spare.stop)
        return update

    def test_update_view_only_with_an_update_folder(self):
        self.assertIsNone(self.run_one(health.check_update_view))

    def test_update_view_reads_through_the_links(self):
        update = self.with_update()
        result = self.run_one(health.check_update_view, update_dir=str(update))
        self.assertEqual(result.status, 'ok', result.detail)
        self.assertEqual(result.title, 'Game + update')
        for text in (str(self.game), str(update), str(core.USER_DIR / 'out'), 'characters', 'eboot.bin'):
            self.assertIn(text, result.detail)
        self.assertFalse((core.USER_DIR / 'out' / 'health-view').exists())  # the scratch view is gone
        self.assertTrue((update / 'eboot.bin').is_file() and (self.game / LUMP).is_file())  # dumps untouched

    def test_update_view_links_that_cannot_be_read(self):
        import game_update
        update = self.with_update()
        bad = [('view/sce_module/libc.prx', OSError(22, 'Invalid argument'))]
        # The links fail, the copies work: it plays, but copies at every start.
        with mock.patch.object(game_update, 'view_problems', side_effect=[bad, []]):
            result = self.run_one(health.check_update_view, update_dir=str(update))
        self.assertEqual(result.status, 'warn')
        self.assertIn('copies the small folders', result.detail)
        # Both fail: the start would stop.
        with mock.patch.object(game_update, 'view_problems', return_value=bad):
            result = self.run_one(health.check_update_view, update_dir=str(update))
        self.assertEqual(result.status, 'warn')
        self.assertIn('will not start', result.detail)
        self.assertIn('libc.prx', result.detail)
        for text in ('Replace the files', 'NTFS', 'C:\\Games\\KZ'):
            self.assertIn(text, result.fix)
        self.assertFalse((core.USER_DIR / 'out' / 'health-view').exists())
        with mock.patch.object(game_update, 'create_view', side_effect=OSError(5, 'Access is denied')):
            result = self.run_one(health.check_update_view, update_dir=str(update))
        self.assertEqual(result.status, 'warn')
        self.assertIn('Access is denied', result.detail)

    def test_an_owl_folder_that_cannot_hold_links_moves_the_view(self):
        # exFAT: no link can be made in OWL's folder; the view is made in the spare folder instead.
        import game_update
        update = self.with_update()
        real = game_update.create_view

        def create(base, upd, out, copy=False, tree=False):
            if Path(out) != self.root / 'spare':
                raise OSError(1, 'Incorrect function', str(Path(out) / 'gu-x' / 'sce_module'))
            return real(base, upd, out, copy=copy, tree=tree)
        with mock.patch.object(game_update, 'create_view', create):
            result = self.run_one(health.check_update_view, update_dir=str(update))
        self.assertEqual(result.status, 'warn')
        self.assertIn('exFAT', result.detail)
        self.assertIn('temporary folder', result.detail)
        self.assertEqual(list((self.root / 'spare').iterdir()), [])  # the scratch view is gone again

    def test_update_view_texts_in_both_languages(self):
        update = self.with_update()
        for lang in ('en', 'es'):
            with mock.patch.object(core, 'LANG', lang):
                results = health.run_checks(self.context(update_dir=str(update)),
                                            (health.check_update_view, health.check_path_length))
                with mock.patch.object(health, 'MAX_PATH', 20):
                    results += health.run_checks(self.context(update_dir=str(update)), (health.check_path_length,))
            self.assertEqual(sorted(r.id for r in results), ['pathlen', 'pathlen', 'view'])
            for r in results:
                for text in (r.title, r.detail, r.fix):
                    self.assertNotRegex(text, r'\b(view|pathlen)_[a-z_]+\b', (lang, text))
                    self.assertNotIn('{', text)
        self.assertIn(health.check_update_view, health.CHECKS)

    def test_path_length_counts_the_update_and_the_view(self):
        update = self.with_update()
        result = self.run_one(health.check_path_length, update_dir=str(update))
        self.assertEqual(result.status, 'ok', result.detail)
        self.assertIn('update folder', result.detail)
        self.assertIn("OWL's combined view", result.detail)
        longest = len(STREAM)  # the longest name of the fake dump (the manifest's)
        view = len(str(core.USER_DIR / 'out')) + 1 + health.VIEW_NAME_LENGTH + 1 + longest
        self.assertIn(f'combined view {view}', result.detail)
        self.assertIn(f'game folder {len(str(self.game)) + 1 + longest}', result.detail)
        # A long update folder: named as the longest.
        deep = self.root / ('u' * 120) / ('v' * 100)
        shutil.copytree(update, deep)
        # 250 on Windows; lower where the temporary folder is shorter (Linux /tmp), so the folder still passes it.
        with mock.patch.object(health, 'MAX_PATH', min(250, len(str(deep)))):
            result = self.run_one(health.check_path_length, update_dir=str(deep))
        self.assertEqual(result.status, 'warn')
        self.assertIn('in the update folder', result.detail)
        self.assertIn('one drive', result.fix)
        # A long OWL user folder: the view is the longest (the port folder itself stays under 150).
        long_user = self.port / ('w' * 140) / ('x' * 100)
        with mock.patch.object(core, 'USER_DIR', long_user), \
                mock.patch.object(health, 'MAX_PATH', min(300, len(str(long_user / 'out')))):
            result = self.run_one(health.check_path_length, update_dir=str(update))
        self.assertEqual(result.status, 'warn')
        self.assertIn('view OWL builds in its folder', result.detail)

    def test_non_ascii_names(self):
        with mock.patch.object(core, 'PORT_DIR', self.root / 'Juegos Peña'):
            result = self.run_one(health.check_names)
        self.assertEqual(result.status, 'warn')
        self.assertIn('the OWL folder', result.detail)

    def test_writable(self):
        self.assertEqual(self.run_one(health.check_writable).status, 'ok')
        with mock.patch.object(health.tempfile, 'mkstemp', side_effect=PermissionError):
            self.assertEqual(self.run_one(health.check_writable).status, 'problem')

    def test_disk_space(self):
        for free, status in ((1, 'problem'), (5, 'warn'), (50, 'ok')):
            with mock.patch.object(health.shutil, 'disk_usage', return_value=DiskUsage(0, 0, free << 30)):
                self.assertEqual(self.run_one(health.check_disk).status, status, free)

    def test_memory_check(self):
        result = self.run_one(health.check_memory)
        self.assertEqual(result.status, 'ok')
        with mock.patch.object(guest_memory, 'memory_status', return_value=LOW_COMMIT):
            result = self.run_one(health.check_memory)
            self.assertEqual((result.status, result.id), ('warn', 'memory'))
            self.assertIn('error 1450', result.detail)
            self.assertIn('Automatically manage paging file size for all drives', result.fix)
            with mock.patch.object(guest_memory, 'system_drive_free_mb', return_value=500):
                result = self.run_one(health.check_memory)
                self.assertIn('Windows drive has only 0.5 GB free', result.detail)
            with mock.patch.object(core, 'LANG', 'es'):
                self.assertIn('1450', self.run_one(health.check_memory).detail)
        with mock.patch.object(guest_memory, 'memory_status', return_value=None):
            self.assertIsNone(self.run_one(health.check_memory))

    def test_memory_is_in_the_setup_check_but_never_a_problem(self):
        self.assertIn(health.check_memory, health.CHECKS)
        self.assertNotIn(health.check_memory, health.PROBLEM_CHECKS)

    def test_play_warns_about_low_commit_once_and_does_not_block(self):
        settings = {'game_dir': str(self.game), 'update_dir': ''}
        with mock.patch.object(health, 'gpu_info', return_value=gpu()), \
                mock.patch.object(guest_memory, 'memory_status', return_value=LOW_COMMIT):
            text = health.play_warning(core, settings, {}, 'web')
            self.assertIn('Windows virtual memory', text)
            self.assertEqual(health.play_warning(core, settings, {}, 'web'), '')

    def test_memory_error_message_for_exit_21(self):
        run = self.root / 'run'
        write(run / 'errors.log', b'Runtime: cannot create 5632 MiB of guest memory (error 1450); is the page file '
                                  b'large enough?\n')
        for lang, words in (('en', 'automatically managed page file'), ('es', 'archivo de paginaci')):
            with mock.patch.object(core, 'LANG', lang):
                text = core.game_ended_text(21, run)
                self.assertIn(words, text)
                self.assertIn('1450', text)
                self.assertNotIn('code 21', text)
                self.assertNotIn('digo 21', text)
        with mock.patch.object(core, 'LANG', 'en'):  # another code keeps the usual heading
            self.assertIn('(code 3)', core.game_ended_text(3, run))

    # -- graphics card ------------------------------------------------------------------------

    def test_graphics_card(self):
        cases = (({}, 'ok'), ({'api': (1 << 22) | (2 << 12)}, 'problem'), ({'missing': ['VK_EXT_robustness2']}, 'problem'),
                 ({'type': 4}, 'problem'), ({'type': 1}, 'warn'))
        for changes, status in cases:
            self.assertEqual(self.run_one(health.check_gpu, probe=gpu(**changes)).status, status, changes)
        for error, status in (('no_loader', 'problem'), ('no_driver', 'problem'), ('crash', 'problem'),
                              ('unknown', 'warn')):
            probe = {'error': error, 'devices': []}
            self.assertEqual(self.run_one(health.check_gpu, probe=probe).status, status, error)

    def test_driver_versions(self):
        self.assertEqual(health.driver_text(0x10de, (560 << 22) | (94 << 14)), '560.94')
        self.assertEqual(health.api_text(VULKAN_13), '1.3.280')

    def test_the_game_s_card_is_the_discrete_one(self):
        integrated = gpu(name='iGPU', type=1, vram_mb=16000)['devices']
        self.assertEqual(health.game_gpu(integrated + gpu()['devices'])['name'], 'NVIDIA GeForce RTX 3070')

    def test_video_memory_against_preset_resolution_and_pack(self):
        self.assertEqual(self.run_one(health.check_vram, graphics_preset='high').status, 'warn')  # 8 GB: medium
        self.assertEqual(self.run_one(health.check_vram, graphics_preset='medium').status, 'ok')
        self.assertEqual(self.run_one(health.check_vram, probe=gpu(vram_mb=2048)).status, 'warn')
        self.assertEqual(self.run_one(health.check_vram, probe=gpu(vram_mb=6144),
                                      graphics={'render_resolution': '4K'}).status, 'warn')
        pack = core.USER_DIR / 'texpack' / 'OWL AI pack - Best'
        write(pack / 'index.txt')
        write(core.SETTINGS_FILE, b'texture_pack=1\n')
        result = self.run_one(health.check_vram)
        self.assertEqual((result.status, result.action), ('warn', 'texture_pack_off'))
        health.perform(core, 'texture_pack_off', {}, {})
        self.assertEqual(self.run_one(health.check_vram).status, 'ok')

    def test_automatic_preset_button(self):
        settings, graphics = {'graphics_preset': 'ultra'}, {}
        with mock.patch.object(core, 'graphics_card', return_value=('NVIDIA GeForce RTX 3070', 8192)):
            health.perform(core, 'apply_auto_preset', settings, graphics)
        self.assertEqual((settings['graphics_preset'], settings['upscale_quality']), ('auto', 'balanced'))
        self.assertEqual(graphics['anisotropy'], '8')

    # -- Radeon RX 5000/6000 and FSR 3.1 (Lesca #102, #107, #41, #68, #73, #80) ----------------

    @mock.patch('kzsf_platform.native_linux', new=lambda: False)  # the Windows choices (Linux: test_linux_platform)
    def test_card_names_decide_the_automatic_upscaler(self):
        for name, method in (('AMD Radeon RX 6600', 'native'), ('AMD Radeon RX 6700 XT', 'native'),
                             ('AMD Radeon(TM) RX 5700 XT', 'native'), ('Radeon RX 6800M', 'native'),
                             ('AMD Radeon RX 7900 XT', 'upscale'), ('AMD Radeon RX 580', 'upscale'),
                             ('AMD Radeon RX 9070 XT', 'fsr4'), ('NVIDIA GeForce RTX 3070', 'dlss'),
                             ('NVIDIA GeForce RTX 5070', 'dlss'), ('NVIDIA GeForce GTX 1060', 'upscale'),
                             ('Intel(R) Arc(TM) A770', 'upscale'), ('', 'upscale')):
            self.assertEqual(core.auto_preset((name, 8192))[1], method, name)
            self.assertEqual(core.is_radeon_rdna12(name), method == 'native', name)

    def test_linux_radv_names(self):
        # Linux reports Vulkan's names: RADV names the chip (the Steam Deck is VANGOGH). The lost card of RDNA 1 and 2
        # is from AMD's Windows driver: Mesa's gets FSR 3.1, but for the Deck's chip.
        for name, method in (('AMD Custom GPU 0405 (RADV VANGOGH)', 'native'), ('AMD Custom GPU 0932 (RADV VANGOGH)', 'native'),
                             ('AMD Radeon Graphics (RADV REMBRANDT)', 'upscale'), ('AMD Radeon RX 6800 XT (RADV NAVI21)', 'upscale'),
                             ('AMD Radeon RX 5700 XT (RADV NAVI10)', 'upscale'), ('AMD Radeon RX 6600', 'native'),
                             ('AMD Radeon RX 7900 XTX (RADV NAVI31)', 'upscale'), ('AMD Radeon 780M (RADV GFX1103_R1)', 'upscale'),
                             ('AMD Radeon RX 9070 XT (RADV GFX1201)', 'fsr4'), ('AMD Custom GPU 0405', 'upscale')):
            self.assertEqual(core.auto_preset((name, 4096))[1], method, name)

    def test_linux_graphics_card_asks_vulkan_once(self):
        probe = {'error': '', 'devices': [
            {'name': 'llvmpipe (LLVM 19, 256 bits)', 'type': 4, 'api': 4210688, 'vram_mb': 32000},
            {'name': 'AMD Custom GPU 0405 (RADV VANGOGH)', 'type': 1, 'api': 4210688, 'vram_mb': 1024}]}
        with mock.patch.object(core, 'WINDOWS', False), mock.patch.object(core, '_LINUX_CARD', None), \
                mock.patch.object(core.kzsf_health, 'run_probe', return_value=probe) as run_probe:
            self.assertEqual(core.linux_graphics_card(), ('AMD Custom GPU 0405 (RADV VANGOGH)', 1024))
            self.assertEqual(core.linux_graphics_card(), ('AMD Custom GPU 0405 (RADV VANGOGH)', 1024))
            self.assertEqual(run_probe.call_count, 1)
            self.assertEqual(core.auto_preset(core.linux_graphics_card())[1], 'native')

    def test_native_auto_keeps_the_memory_preset_and_turns_fsr_off(self):
        settings = {'upscale_quality': 'ultra', 'frame_gen': 'fsr3', 'res_method': 'upscale'}
        values, method = core.apply_preset('auto', settings, ('AMD Radeon RX 6600', 8192))
        self.assertEqual(method, 'native')
        self.assertEqual((settings['upscale_quality'], settings['frame_gen']), ('native', 'off'))
        self.assertEqual((values['render_resolution'], values['anisotropy']), ('native', '8'))  # 8 GB: medium
        self.assertEqual(core.fsr3_in_use(settings, values), (False, False))
        # The other cards keep their upscaler and the preset's quality.
        settings = {'frame_gen': 'fsr3'}
        values, method = core.apply_preset('auto', settings, ('AMD Radeon RX 7900 XT', 20480))
        self.assertEqual((method, settings['res_method'], settings['upscale_quality']), ('upscale', 'upscale', 'full'))
        self.assertNotIn('render_resolution', values)
        self.assertEqual(settings['frame_gen'], 'fsr3')

    def test_fsr_check_warns_on_rx_6000_only(self):
        rx = gpu(name='AMD Radeon RX 6600', vendor=0x1002)
        result = self.run_one(health.check_fsr, probe=rx, upscale_quality='quality')
        self.assertEqual((result.status, result.action), ('warn', 'native_render'))
        self.assertIn('upscaling', result.detail)
        self.assertNotIn('frame generation', result.detail)
        self.assertIn('frame generation', self.run_one(health.check_fsr, probe=rx, frame_gen='fsr3').detail)
        self.assertIn('frame generation', self.run_one(health.check_fsr, probe=rx, frame_gen='dlss').detail)
        result = self.run_one(health.check_fsr, probe=rx, graphics={'render_resolution': '4K'}, frame_gen='fsr3')
        self.assertIn('upscaling and frame generation', result.detail)
        self.assertEqual(self.run_one(health.check_fsr, probe=rx).status, 'ok')
        self.assertEqual(self.run_one(health.check_fsr, probe=rx, res_method='fsr4',
                                      graphics={'render_resolution': '4K'}).status, 'ok')
        # Other cards: nothing to say.
        for name in ('AMD Radeon RX 7900 XT', 'AMD Radeon RX 9070 XT', 'NVIDIA GeForce RTX 3070'):
            self.assertIsNone(self.run_one(health.check_fsr, probe=gpu(name=name), upscale_quality='quality',
                                           frame_gen='fsr3'), name)
        self.assertIn(health.check_fsr, health.CHECKS)

    def test_native_render_button(self):
        settings, graphics = {'upscale_quality': 'quality', 'frame_gen': 'fsr3'}, {'render_resolution': '4K'}
        health.perform(core, 'native_render', settings, graphics)
        self.assertEqual((settings['upscale_quality'], settings['frame_gen'], graphics['render_resolution']),
                         ('native', 'off', 'native'))
        self.assertEqual(core.fsr3_in_use(settings, graphics), (False, False))

    # -- the same choice under Mesa's driver (Linux, the Steam Deck): a precaution, and worded as one --------

    DECK_CHIP = 'AMD Custom GPU 0405 (RADV VANGOGH)'

    def test_mesa_names_are_told_from_amd_s_own_driver(self):
        for name, mesa in ((self.DECK_CHIP, True), ('AMD Radeon RX 6600 (RADV NAVI23)', True),
                           ('AMD Radeon Graphics (RADV REMBRANDT)', True), ('AMD Radeon RX 6600', False),
                           ('AMD Radeon(TM) RX 5700 XT', False), ('NVIDIA GeForce RTX 3070', False), ('', False)):
            self.assertEqual(core.is_mesa_radv(name), mesa, name)

    def test_fsr_check_under_mesa_is_worded_as_a_precaution(self):
        # Every device-loss report is a Windows PC with AMD's driver. Under Mesa nothing was seen: one FSR 3.1
        # upscaling run on a Steam Deck (2026-12-27) ran to its end; frame generation never ran there.
        deck = gpu(name=self.DECK_CHIP, vendor=0x1002, type=1)
        with mock.patch('kzsf_platform.steam_deck', return_value=False):
            ok = self.run_one(health.check_fsr, probe=deck)
            up = self.run_one(health.check_fsr, probe=deck, upscale_quality='quality')
            fg = self.run_one(health.check_fsr, probe=deck, frame_gen='fsr3')
            both = self.run_one(health.check_fsr, probe=deck, graphics={'render_resolution': '4K'}, frame_gen='fsr3')
            pc = gpu(name='AMD Radeon RX 6600 (RADV NAVI23)', vendor=0x1002)
            desktop = self.run_one(health.check_fsr, probe=pc, upscale_quality='quality', frame_gen='fsr3')
            with mock.patch('kzsf_platform.native_linux', return_value=True):  # what Auto picks: nothing to say
                self.assertIsNone(self.run_one(health.check_fsr, probe=pc, upscale_quality='quality'))
        self.assertEqual((ok.status, up.status, fg.status, both.status), ('ok', 'warn', 'warn', 'warn'))
        for result in (ok, up, fg, both, desktop):
            self.assertEqual(result.title, 'FSR 3.1 on this Radeon chip')
            self.assertIn('precaution', result.detail)
            self.assertIn('RADV', result.detail)                      # the card's own name
            self.assertNotIn('can make the game lose', result.detail)  # the Windows warning: a crash that was seen
            self.assertNotIn('RX 5000/6000', result.title + result.detail)
        for result in (up, fg, both, desktop):
            self.assertIn('on Windows, Radeon RX 6000 cards can lose the graphics card', result.detail)
            self.assertEqual(result.action, 'native_render')
        self.assertIn('On Linux that has not been seen', up.detail)
        self.assertIn('frame generation has not been tested', fg.detail)
        self.assertIn('frame generation has not been tested', both.detail)
        # Windows names keep their warning word for word.
        rx = self.run_one(health.check_fsr, probe=gpu(name='AMD Radeon RX 6600', vendor=0x1002), upscale_quality='quality')
        self.assertEqual(rx.title, 'FSR on Radeon RX 5000/6000')
        self.assertIn('it can make the game lose the graphics card ("device lost", error 23) and close', rx.detail)
        self.assertNotIn('precaution', rx.detail)
        # Spanish says the same.
        with mock.patch.object(core, 'LANG', 'es'), mock.patch('kzsf_platform.steam_deck', return_value=False):
            es = self.run_one(health.check_fsr, probe=deck, upscale_quality='quality')
        self.assertEqual(es.title, 'FSR 3.1 en este chip Radeon')
        self.assertIn('por precaución', es.detail)
        self.assertNotIn('puede hacer que el juego', es.detail)

    def test_fsr_texts_have_the_same_placeholders_in_both_languages(self):
        import string
        keys = [k for k in health.TEXTS['en'] if k.startswith('fsr_')]
        self.assertGreaterEqual(len(keys), 12)
        names = lambda s: sorted({f[1] for f in string.Formatter().parse(s) if f[1]})  # noqa: E731
        for key in keys:
            self.assertEqual(names(health.TEXTS['en'][key]), names(health.TEXTS['es'][key]), key)

    def test_fsr_check_on_a_steam_deck_goes_back_to_the_profile_s_picture(self):
        # 'native' is a 1080p scene on a Deck, slower there than FSR 3.1 itself (22 against 28 FPS in the heavy
        # view, 2026-12-27), so the button sets the Deck profile's picture instead.
        deck = gpu(name=self.DECK_CHIP, vendor=0x1002, type=1)
        with mock.patch('kzsf_platform.steam_deck', return_value=True):
            result = self.run_one(health.check_fsr, probe=deck, upscale_quality='performance')
            self.assertEqual((result.status, result.action, result.action_label),
                             ('warn', 'deck_render', "Use the Deck profile's picture"))
            self.assertIn('720p', result.fix)
            self.assertIn('precaution', result.detail)
            as_shipped = self.run_one(health.check_fsr, probe=deck, upscale_quality='native', frame_gen='off',
                                      res_method='upscale', graphics={'render_resolution': '720p', 'fsr1': '1'})
            self.assertEqual((as_shipped.status, as_shipped.action), ('ok', ''))
        settings = {'upscale_quality': 'performance', 'frame_gen': 'fsr3'}
        graphics = {'render_resolution': 'native', 'fsr1': '0'}
        health.perform(core, 'deck_render', settings, graphics)
        self.assertEqual((settings['upscale_quality'], settings['frame_gen']), ('native', 'off'))
        self.assertEqual((graphics['render_resolution'], graphics['fsr1']), ('720p', '1'))
        self.assertEqual(core.fsr3_in_use(settings, graphics), (False, False))
        # The same values the Deck profile ships.
        profile = (ROOT / 'packaging' / 'deck' / 'deck-profile.ini').read_text(encoding='utf-8')
        self.assertIn('\nrender_resolution=720p\n', profile)
        self.assertIn('\nfsr1=1\n', profile)
        shipped = json.loads((ROOT / 'packaging' / 'deck' / 'deck-launcher.json').read_text(encoding='utf-8'))
        self.assertEqual((shipped['upscale_quality'], shipped['frame_gen']), ('native', 'off'))

    # -- the rest -----------------------------------------------------------------------------

    @unittest.skipUnless(sys.platform == 'win32', 'Windows only')
    def test_webview_check(self):
        with mock.patch('kzsf_web.webview2_version', return_value=''):
            self.assertEqual(self.run_one(health.check_webview).status, 'warn')
        with mock.patch('kzsf_web.webview2_version', return_value='141.0'):
            self.assertEqual(self.run_one(health.check_webview).status, 'ok')

    def test_overlays(self):
        paths = [r'C:\Program Files (x86)\Steam\SteamOverlayVulkanLayer64.json', r'C:\x\RTSSVkLayer64.json',
                 r'C:\x\ReShade64.json']
        self.assertEqual(health.suspect_layers(paths), ['RivaTuner / MSI Afterburner'])

    @unittest.skipUnless(sys.platform == 'win32', 'Windows only')
    def test_overlay_check_points_to_turn_off_overlays(self):
        with mock.patch.object(health, 'implicit_layers', return_value=[r'C:\x\RTSSVkLayer64.json']):
            found = self.run_one(health.check_layers)
        self.assertEqual(found.status, 'warn')
        self.assertIn('Turn off overlays', found.fix)
        with mock.patch.object(health, 'implicit_layers', return_value=[r'C:\x\ReShade64.json']):
            reshade = self.run_one(health.check_layers)
        self.assertEqual(reshade.status, 'ok')
        self.assertIn('Turn off overlays', reshade.fix)
        with mock.patch.object(health, 'implicit_layers', return_value=[r'C:\x\nvidia.json']):
            self.assertEqual(self.run_one(health.check_layers).fix, '')

    def test_a_check_that_fails_does_not_stop_the_others(self):
        with mock.patch.object(health, 'free_space', side_effect=OSError('boom')):
            results = health.run_checks(self.context(), (health.check_disk, health.check_version))
        self.assertEqual([(r.id, r.status) for r in results], [('disk', 'warn'), ('version', 'ok')])

    def test_problems_come_first_and_are_counted(self):
        (self.game / LUMP).unlink()
        view = health.view(core, health.run_checks(self.context(), (health.check_version, health.check_files)))
        self.assertEqual(view['items'][0]['id'], 'files')
        self.assertEqual(view['level'], 'problem')

    def test_report_text(self):
        home = self.root
        with mock.patch.object(health, 'gpu_info', return_value=gpu()), \
                mock.patch.object(health.Path, 'home', return_value=home), \
                mock.patch.object(health.tempfile, 'mkstemp', side_effect=PermissionError):
            text = health.report_text(core, {'game_dir': str(self.game), 'update_dir': ''}, {})
        self.assertIn('[PROBLEM] OWL folder', text)
        self.assertIn('[OK] Game files', text)
        self.assertIn('%USERPROFILE%', text)
        self.assertNotIn(str(home), text)
        with mock.patch.object(core, 'load_launcher', side_effect=OSError):
            self.assertIn('failed', health.report_text(core))

    def test_play_warns_once_per_problem(self):
        settings = {'game_dir': str(self.game), 'update_dir': ''}
        warn = lambda: health.play_warning(core, settings, {}, 'web')  # noqa: E731
        with mock.patch.object(health, 'gpu_info', return_value=gpu()):
            self.assertEqual(warn(), '')
            (self.game / LUMP).unlink()
            self.assertIn('Game files', warn())
            self.assertEqual(warn(), '')
            write(self.game / LUMP)
            self.assertEqual(warn(), '')
            self.assertEqual(settings['health_seen'], [])
            (self.game / LUMP).unlink()  # it came back: said again
            self.assertIn('Game files', warn())

    # -- languages of the copy, saved language (Jan's 15 Dec pass) ----------------------------

    def test_languages_line_lists_complete_and_incomplete(self):
        self.lumps(english=[SPEECH], french=[SPEECH + '.patch'], german=['x.core'], spanish=[])
        result = self.run_one(health.check_langs)
        self.assertEqual(result.status, 'ok')  # info: check_lang is the one that warns
        self.assertIn('Complete: English, French.', result.detail)
        self.assertIn('Incomplete: Spanish, German.', result.detail)
        self.assertIn(SPEECH, result.detail)
        self.assertEqual(self.run_one(health.check_lang).status, 'warn')

    def test_languages_line_when_all_complete_or_none(self):
        self.assertNotIn('Incomplete', self.run_one(health.check_langs).detail)
        self.lumps(english=['x.core'])
        self.assertTrue(self.run_one(health.check_langs).detail.startswith('Incomplete: English.'))
        shutil.rmtree(self.game / 'localcachepink/lumps/english')
        self.assertIsNone(self.run_one(health.check_langs))  # check_files speaks
        self.assertIsNone(health.check_langs(health.Context(core, {}, {}, 'web', gpu())))

    def test_saved_language_that_is_incomplete_or_missing_warns(self):
        self.lumps(english=[SPEECH], german=['x.core'])
        self.assertIsNone(self.run_one(health.check_savedlang))  # auto
        self.assertIsNone(self.run_one(health.check_savedlang, game_language='english'))
        broken = self.run_one(health.check_savedlang, game_language='german')
        self.assertEqual(broken.status, 'warn')
        self.assertIn('incomplete', broken.detail)
        self.assertIn('existing save keeps it', broken.fix)
        gone = self.run_one(health.check_savedlang, game_language='french')
        self.assertEqual(gone.status, 'warn')
        self.assertIn('not in this copy', gone.detail)

    # -- OWL's hooks in another region's eboot.bin -------------------------------------------

    def hooks(self, **missing):
        found = {hook: [] for hook in ('mouse_look', 'fov', 'aim_set', 'free_camera', 'cheats', 'lod')}
        found.update({hook: ['site'] for hook in missing})
        return mock.patch.object(hook_scan, 'scan_game', return_value=found)

    def test_hooks_are_only_checked_for_other_regions(self):
        with self.hooks(lod=1) as scan:
            self.assertIsNone(self.run_one(health.check_hooks))  # CUSA00190
            scan.assert_not_called()

    def test_hooks_found_in_another_region(self):
        self.make_game(title='CUSA00002')
        with self.hooks():
            result = self.run_one(health.check_hooks)
        self.assertEqual(result.status, 'ok')
        self.assertIn('CUSA00002', result.detail)

    def test_hooks_missing_in_another_region_are_named(self):
        self.make_game(title='CUSA00002')
        with self.hooks(lod=1, fov=1, cheats=1):
            result = self.run_one(health.check_hooks)
        self.assertEqual(result.status, 'warn')
        for name in ('field of view (FOV)', 'level of detail (LOD)', 'cheats'):
            self.assertIn(name, result.detail)
        self.assertNotIn('mouse look', result.detail)

    def test_an_unreadable_eboot_is_left_to_check_files(self):
        self.make_game(title='CUSA00002')  # the fake eboot.bin is not a SELF file
        self.assertIsNone(self.run_one(health.check_hooks))

    # -- DLC (plan row 1) ---------------------------------------------------------------------

    def addon(self, folder, label, title='Killzone Shadow Fall Map Pack', category='ac', data=True,
              service='UP9000-CUSA00190_00', title_id='CUSA00190', parent=None):
        """A fake add-on folder: its info file and, with data, a lump of the game's levels."""
        path = (parent or self.dlc) / folder / label
        write(path / 'sce_sys/param.sfo', json.dumps({
            'CATEGORY': category, 'CONTENT_ID': f'{service}-{label}', 'TITLE': title,
            'TITLE_ID': title_id}).encode())
        if data:
            write(path / 'localcachepink/lumps/levels.multi_player.mp_dlc04.x.core')
        return path

    def dlc_context(self, *folders, **settings):
        return self.context(dlc_dirs=[str(f) for f in folders], **settings)

    def setup_dlc_game(self):
        self.dlc = self.root / 'dlc'
        sfo = json.loads((self.game / 'sce_sys/param.sfo').read_text())
        sfo['CONTENT_ID'] = 'UP9000-CUSA00190_00-0000000000000000'
        write(self.game / 'sce_sys/param.sfo', json.dumps(sfo).encode())

    def test_no_dlc_is_information_only(self):
        result = self.run_one(health.check_dlc)
        self.assertEqual(result.status, 'ok')
        self.assertIn('without add-ons', result.detail)

    def test_dlc_lists_name_and_type_and_notes_co_op_needs_online(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001', title='KILLZONE SHADOW FALL - The Canyon Map Pack')
        self.addon('CUSA00190', 'COOPEXPANSION000', title='KILLZONE SHADOW FALL Intercept Expansion Pack')
        self.addon('CUSA00190', 'SKINCOW00000B022', title='KILLZONE SHADOW FALL Cow Skin', data=False)
        result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertEqual(result.status, 'ok')
        self.assertEqual(result.fix, '')
        self.assertIn('Add-ons found: 3.', result.detail)
        self.assertIn('Maps: The Canyon Map Pack', result.detail)
        self.assertIn('Co-op: Intercept Expansion Pack', result.detail)
        self.assertIn('Unlocks: 1 (Cow Skin)', result.detail)
        self.assertIn('Co-op (Intercept) is played online', result.detail)

    def test_co_op_note_only_with_a_co_op_add_on(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001')
        self.assertNotIn('online', health.check_dlc(self.dlc_context(self.dlc)).detail)

    def test_a_missing_or_empty_dlc_folder_warns(self):
        self.setup_dlc_game()
        (self.root / 'empty').mkdir()
        result = health.check_dlc(self.dlc_context(self.root / 'gone', self.root / 'empty'))
        self.assertEqual(result.status, 'warn')
        self.assertIn('does not exist', result.detail)
        self.assertIn('is empty or holds no add-on', result.detail)
        self.assertTrue(result.fix)

    def test_add_ons_of_another_region_or_game_are_named_and_ignored(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001')
        self.addon('EU', 'FREECONTENT00002', service='EP9000-CUSA00002_00')
        result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertEqual(result.status, 'warn')
        self.assertIn('Add-ons found: 1.', result.detail)
        self.assertIn('another region or game, ignored (EP9000-CUSA00002_00)', result.detail)
        # without the game's own param.sfo to compare with, the title id decides
        other = self.addon('X', 'FREECONTENT00009', title_id='CUSA12345', parent=self.root / 'other')
        result = health.check_dlc(self.dlc_context(self.root / 'other', game_dir=''))
        self.assertIn('(CUSA12345)', result.detail)
        self.assertTrue(other.is_dir())

    def test_an_incomplete_pack_is_named(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001', title='KILLZONE SHADOW FALL Canyon Map Pack', data=False)  # no data at all
        path = self.addon('CUSA00190', 'FREECONTENT00002', title='KILLZONE SHADOW FALL Statue Map Pack')
        for file in (path / 'localcachepink').rglob('*.core'):
            file.unlink()  # a data folder with nothing in it
        path = self.addon('CUSA00190', 'COOPEXPANSION001', title='KILLZONE SHADOW FALL Checkpoint Map Pack')
        write(path / 'localcachepink/lumps/levels.multi_player.dlc_coop_05.y.core', b'')  # a failed copy
        self.addon('CUSA00190', 'MPEXPANSION00001', title='KILLZONE SHADOW FALL Unlock', data=False)  # info only: fine
        result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertEqual(result.status, 'warn')
        self.assertIn('Incomplete add-on: Canyon Map Pack (its info file is there, but its data (localcachepink) '
                      'is missing)', result.detail)
        self.assertIn('Statue Map Pack (its info file is there, but its data folder is empty)', result.detail)
        self.assertIn('Checkpoint Map Pack (its info file is there, but its data has 0-byte files)', result.detail)
        self.assertNotIn('Unlock (its', result.detail)
        self.assertEqual(result.detail.count('Incomplete add-on'), 3)

    def test_a_duplicate_pack_is_named(self):
        self.setup_dlc_game()
        first = self.addon('CUSA00190', 'FREECONTENT00001')
        second = self.addon('copy', 'FREECONTENT00001', parent=self.root / 'dlc2')
        result = health.check_dlc(self.dlc_context(self.dlc, self.root / 'dlc2'))
        self.assertEqual(result.status, 'warn')
        self.assertIn(f'Duplicate add-on: {second}', result.detail)
        self.assertIn(f'using {first}', result.detail)
        self.assertIn('Add-ons found: 1.', result.detail)

    def test_an_unreadable_info_file_is_named(self):
        self.setup_dlc_game()
        write(self.dlc / 'A/B/sce_sys/param.sfo', b'not json')
        result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertEqual(result.status, 'warn')
        self.assertIn('cannot be read', result.detail)

    def test_the_new_checks_run_with_the_others_and_have_both_languages(self):
        self.setup_dlc_game()
        self.addon('CUSA00190', 'FREECONTENT00001')
        ids = {r.id for r in health.run_checks(self.dlc_context(self.dlc), (health.check_langs, health.check_dlc))}
        self.assertEqual(ids, {'langs', 'dlc'})
        with mock.patch.object(core, 'LANG', 'es'):
            result = health.check_dlc(self.dlc_context(self.dlc))
        self.assertIn('DLC encontrados: 1.', result.detail)
        self.assertEqual(result.title, 'Contenido adicional (DLC)')

    def test_both_languages_have_the_same_texts(self):
        self.assertEqual(set(health.TEXTS['es']), set(health.TEXTS['en']))


class ManifestTests(unittest.TestCase):
    def test_the_shipped_list_names_the_release_s_files(self):
        names = [name for name, _ in health.load_manifest()]
        self.assertEqual(len(names), len(set(names)))
        self.assertGreater(sum(n.startswith('localcachepink/lumps/') for n in names), 1000)
        self.assertGreater(sum(n.startswith('localcachepink/streams/') for n in names), 4000)
        self.assertFalse([n for n in names if '/localized.' in n])


class DriveAndGpuPickTests(unittest.TestCase):
    """B05: a spinning disk under the game folder or the shader cache; the card the game uses on a PC with more
    than one (gpu_index -> GOW3_GPU_ID). Fake drives and a fake card list: nothing here asks the real hardware."""
    setUp, make_game, missing_streams = HealthTests.setUp, HealthTests.make_game, HealthTests.missing_streams
    context, run_one = HealthTests.context, HealthTests.run_one

    def drive(self, spinning):
        """seek_penalty() by folder: the game folder answers spinning['game'], the cache spinning['cache']."""
        def answer(folder):
            return spinning['game'] if str(folder).startswith(str(self.game)) else spinning['cache']
        return mock.patch.object(health, 'seek_penalty', answer)

    def test_a_spinning_disk_is_a_warning_that_names_the_folder(self):
        with self.drive({'game': True, 'cache': False}):
            result = self.run_one(health.check_drive)
        self.assertEqual(result.status, 'warn')
        self.assertIn('the game folder', result.detail)
        self.assertNotIn('the shader cache (', result.detail)
        self.assertIn('SSD', result.fix)
        with self.drive({'game': False, 'cache': True}):
            self.assertIn('the shader cache (', self.run_one(health.check_drive).detail)

    def test_ssds_pass_and_unknown_drives_say_nothing(self):
        with self.drive({'game': False, 'cache': False}):
            self.assertEqual(self.run_one(health.check_drive).status, 'ok')
        with self.drive({'game': None, 'cache': None}):
            self.assertIsNone(self.run_one(health.check_drive))
        with self.drive({'game': None, 'cache': False}):  # one unknown: no "both on an SSD" claim
            self.assertIsNone(self.run_one(health.check_drive))

    def test_seek_penalty_never_raises(self):
        self.assertIsNone(health.seek_penalty(''))
        self.assertIsNone(health.seek_penalty('\\\\server\\share\\games'))
        with mock.patch.object(health, '_seek_penalty_windows', side_effect=OSError('no')), \
                mock.patch.object(health.os, 'name', 'nt'):
            self.assertIsNone(health.seek_penalty('C:\\Games'))
        with mock.patch.object(health.os, 'name', 'posix'):
            self.assertIsNone(health.seek_penalty('/home/x'))

    def test_the_check_is_in_the_list(self):
        self.assertIn(health.check_drive, health.CHECKS)
        self.assertNotIn(health.check_drive, health.PROBLEM_CHECKS)  # a warning only, never blocks Play

    def two_cards(self):
        igpu = {**gpu()['devices'][0], 'name': 'Intel(R) Arc(TM) Graphics', 'type': 1, 'vendor': 0x8086, 'vram_mb': 2048}
        dgpu = {**gpu()['devices'][0], 'name': 'NVIDIA GeForce RTX 4060 Laptop GPU', 'type': 2, 'vram_mb': 8188}
        cpu = {**gpu()['devices'][0], 'name': 'llvmpipe', 'type': 4, 'vram_mb': 4096}
        return {'error': '', 'devices': [igpu, dgpu, cpu]}  # the iGPU first, as Windows often lists it

    def test_automatic_uses_the_dedicated_card(self):
        probe = self.two_cards()
        device, chosen, gone = health.chosen_gpu(probe['devices'], 'auto')
        self.assertEqual((device['name'], chosen, gone), ('NVIDIA GeForce RTX 4060 Laptop GPU', False, False))
        self.assertEqual(self.run_one(health.check_gpu, probe=probe, gpu_index='auto').status, 'ok')
        self.assertEqual([i for i, _ in health.gpu_choices(probe['devices'])], [0, 1])  # no software renderer

    def test_choosing_the_integrated_card_next_to_a_dedicated_one_warns(self):
        result = self.run_one(health.check_gpu, probe=self.two_cards(), gpu_index='0')
        self.assertEqual(result.status, 'warn')
        self.assertIn('You chose it in Advanced', result.detail)
        self.assertIn('Automatic', result.fix)

    def test_a_chosen_card_that_is_gone(self):
        device, chosen, gone = health.chosen_gpu(self.two_cards()['devices'], '7')
        self.assertTrue(gone)
        self.assertEqual(device['type'], 2)
        result = self.run_one(health.check_gpu, probe=self.two_cards(), gpu_index='7')
        self.assertEqual(result.status, 'warn')
        self.assertIn('no longer there', result.detail)

    def test_the_game_gets_the_index_only_when_chosen(self):
        base = dict(core.LAUNCHER_DEFAULTS)
        self.assertNotIn('GOW3_GPU_ID', core.game_env(base, dict(core.GRAPHICS_DEFAULTS), False))
        env = core.game_env({**base, 'gpu_index': '1'}, dict(core.GRAPHICS_DEFAULTS), False)
        self.assertEqual(env['GOW3_GPU_ID'], '1')
        self.assertNotIn('GOW3_GPU_ID', core.game_env({**base, 'gpu_index': 'x'}, dict(core.GRAPHICS_DEFAULTS), False))
        self.assertEqual(core.LAUNCHER_DEFAULTS['gpu_index'], 'auto')

    def test_spanish_texts_have_the_same_placeholders(self):
        import string
        keys = [k for k in health.TEXTS['en'] if k.startswith(('drive_', 'gpu_pick', 'gpu_integrated_chosen',
                                                               'gpu_fix_chosen'))]
        self.assertGreaterEqual(len(keys), 12)
        names = lambda s: sorted({f[1] for f in string.Formatter().parse(s) if f[1]})  # noqa: E731
        for key in keys:
            self.assertEqual(names(health.TEXTS['en'][key]), names(health.TEXTS['es'][key]), key)


    def test_the_overlays_check_links_the_guide(self):
        for paths in ([r'C:\x\RTSSVkLayer64.json'], [r'C:\x\ReShade64.json'], [r'C:\x\nvidia.json']):
            with mock.patch.object(health, 'implicit_layers', return_value=paths), mock.patch.object(health.os, 'name', 'nt'):
                result = self.run_one(health.check_layers)
            self.assertEqual(result.action, 'overlay_guide', paths)
            self.assertEqual(result.action_label, 'Read the overlays guide')
        self.assertTrue(health.OVERLAY_GUIDE_URL.endswith('/docs/OVERLAYS.md'))
        self.assertTrue((ROOT / 'docs' / 'OVERLAYS.md').is_file())
        with mock.patch.object(health.webbrowser, 'open') as opened:
            health.perform(core, 'overlay_guide', {}, {})
        opened.assert_called_once_with(health.OVERLAY_GUIDE_URL)

class LinuxTextTests(unittest.TestCase):
    """Check my setup on the native Linux build: no Windows words, the processor and memory from /proc
    (Steam Deck test, 2026-12-27)."""

    def test_cpuinfo(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'cpuinfo'
            blocks = []
            for n in range(8):
                blocks.append(f'processor\t: {n}\nvendor_id\t: AuthenticAMD\nmodel name\t: AMD Custom APU  0405\n'
                              f'physical id\t: 0\ncore id\t\t: {n // 2}\n')
            path.write_text('\n'.join(blocks), encoding='utf-8')
            self.assertEqual(health.linux_cpu_info(path), {'name': 'AMD Custom APU 0405', 'cores': 4, 'threads': 8})
            self.assertEqual(health.linux_cpu_info(Path(tmp) / 'missing'), {'name': '', 'cores': 0, 'threads': 0})
            meminfo = Path(tmp) / 'meminfo'
            meminfo.write_text('MemTotal:       14540800 kB\nMemFree:  100 kB\nMemAvailable:   9227468 kB\n', encoding='utf-8')
            self.assertEqual(health.linux_memory(meminfo), {'ram': 14200, 'available': 9011})
            self.assertIsNone(health.linux_memory(Path(tmp) / 'missing'))

    def test_steam_deck(self):
        """A Deck is a Valve board named Jupiter or Galileo; every case is in tests/test_deck_detect.py."""
        import kzsf_platform
        with tempfile.TemporaryDirectory() as tmp:
            dmi = Path(tmp)
            (dmi / 'board_vendor').write_bytes(b'Valve\n')
            (dmi / 'product_name').write_bytes(b'Jupiter\n')
            with mock.patch.object(kzsf_platform, 'native_linux', return_value=True):
                self.assertTrue(kzsf_platform.steam_deck(dmi, {}))
                (dmi / 'product_name').write_bytes(b'Another machine\n')
                self.assertFalse(kzsf_platform.steam_deck(dmi, {}))  # Valve's, but not a Deck
                (dmi / 'product_name').write_bytes(b'Jupiter\n')
                (dmi / 'board_vendor').write_bytes(b'ASUSTeK COMPUTER INC.\n')
                self.assertFalse(kzsf_platform.steam_deck(dmi, {}))
                self.assertFalse(kzsf_platform.steam_deck(dmi / 'missing', {}))
            with mock.patch.object(kzsf_platform, 'native_linux', return_value=False):
                (dmi / 'board_vendor').write_bytes(b'Valve\n')
                self.assertFalse(kzsf_platform.steam_deck(dmi, {}))

    def test_linux_texts_name_no_windows(self):
        for lang in ('en', 'es'):
            for key in ('names_ok_linux', 'names_fix_linux', 'names_user_linux', 'gpu_integrated_linux',
                        'gpu_fix_integrated_linux', 'gpu_deck', 'cpu_memory_linux'):
                text = health.TEXTS[lang][key]
                self.assertNotIn('Windows', text, (lang, key))
                self.assertNotIn('C:\\', text, (lang, key))


if __name__ == '__main__':
    unittest.main()
