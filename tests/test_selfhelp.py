"""Self-service diagnostics (issue: fewer issues, players solve it themselves): game file facts without files
(scripts/game_facts.py), the Copy summary text, the cause-first message after a failed start."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import hashlib
import os
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
sys.path.insert(1, str(ROOT))   # run.py
import game_facts  # noqa: E402
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_selfhelp as selfhelp  # noqa: E402

REAL_DUMP = Path(r'E:\Games\Killzone Shadow Fall')


class GameFactsTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.game = self.root / 'game'
        self.game.mkdir()

    def put(self, name, data, folder=None):
        path = (folder or self.game) / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        return hashlib.sha256(data).hexdigest()

    def test_known_hashes_are_the_ones_the_rest_of_owl_uses(self):
        import run
        self.assertEqual(game_facts.EBOOT_0181_SHA256, core.EBOOT_0181_SHA256)
        self.assertEqual(game_facts.EBOOT_0181_SHA256, run.US_EBOOT_SHA256)
        self.assertEqual(game_facts.EBOOT_DLCLDR_SHA256, health.EBOOT_DLCLDR_SHA256)

    def test_the_three_builds_and_a_missing_or_unreadable_eboot(self):
        sha = self.put('eboot.bin', b'a build')
        with mock.patch.dict(game_facts.KNOWN_EBOOTS, {sha: 'us0181'}):
            self.assertEqual(game_facts.collect(self.game)['eboot']['kind'], 'us0181')
        with mock.patch.dict(game_facts.KNOWN_EBOOTS, {sha: 'dlcldr'}):
            self.assertEqual(game_facts.collect(self.game)['eboot']['kind'], 'dlcldr')
        found = game_facts.collect(self.game)['eboot']
        self.assertEqual((found['kind'], found['size'], found['sha256']), ('other', 7, sha))
        with mock.patch.object(game_facts, 'sha256_of', return_value=''):
            self.assertEqual(game_facts.collect(self.game)['eboot']['kind'], 'unreadable')
        (self.game / 'eboot.bin').unlink()
        self.assertEqual(game_facts.collect(self.game)['eboot']['kind'], 'missing')
        self.assertEqual(game_facts.lines(game_facts.collect(self.game))[0], 'eboot.bin: missing')

    def test_the_updates_files_win_like_in_the_game(self):
        update = self.root / 'update'
        self.put('eboot.bin', b'base eboot')
        sha = self.put('eboot.bin', b'update eboot!', update)
        found = game_facts.collect(self.game, str(update))['eboot']
        self.assertEqual((found['sha256'], found['size']), (sha, 13))

    def test_dlcldr_and_the_discmap_patch_are_reported_with_size_and_hash(self):
        self.put('eboot.bin', b'x')
        sha = self.put('dlcldr.prx', b'not a module')
        self.put('sce_discmap_patch.plt', b'1234')
        found = game_facts.collect(self.game)
        self.assertEqual((found['dlcldr']['present'], found['dlcldr']['size'], found['dlcldr']['sha256']), (True, 12, sha))
        self.assertIsNone(found['dlcldr']['exports'])               # not a module: no guess, the reason is kept
        self.assertTrue(found['dlcldr']['exports_error'])
        text = '\n'.join(game_facts.lines(found, full=True))
        self.assertIn(f'dlcldr.prx: 12 bytes, SHA-256 {sha}', text)
        self.assertIn('could not be read', text)
        self.assertIn('sce_discmap_patch.plt: 4 bytes', text)
        self.assertNotIn('not a module', text)                      # a hash and a size, never contents

    def test_export_names_are_listed_from_the_modules_symbol_table(self):
        self.put('eboot.bin', b'x')
        self.put('dlcldr.prx', b'm')
        symbols = [dict(name='b1#L#M', section=3, identity=('b1', 'L', 'M')), dict(name='a1#L#M', section=3, identity=('a1', 'L', 'M')),
                   dict(name='imp#L#M', section=0, identity=('imp', 'L', 'M')), dict(name='plain', section=3, identity=None)]
        import link_modules
        with mock.patch.object(link_modules, 'module', return_value={'symbols': symbols}):
            found = game_facts.collect(self.game)['dlcldr']
        self.assertEqual(found['exports'], ['a1#L#M', 'b1#L#M'])    # exports only (defined, with an identity), sorted
        text = '\n'.join(game_facts.lines({'eboot': game_facts.collect(self.game)['eboot'], 'dlcldr': found,
                                          'discmap_patch': {'present': False, 'size': 0}}, full=True))
        self.assertIn('dlcldr.prx exports: 2: a1#L#M, b1#L#M', text)

    def test_a_missing_module_is_said_not_guessed(self):
        self.put('eboot.bin', b'x')
        lines = game_facts.lines(game_facts.collect(self.game))
        self.assertIn('dlcldr.prx: not there', lines)
        self.assertIn('sce_discmap_patch.plt: not there', lines)

    @unittest.skipUnless((REAL_DUMP / 'sce_module' / 'libc.prx').is_file(), 'needs the real game dump (the parser is the game\'s own)')
    def test_the_export_parser_reads_a_real_module(self):
        names, error = game_facts.prx_exports(REAL_DUMP / 'sce_module' / 'libc.prx')
        self.assertEqual(error, '')
        self.assertGreater(len(names), 1000)
        self.assertTrue(all(name.count('#') == 2 for name in names))

    @unittest.skipUnless((REAL_DUMP / 'eboot.bin').is_file(), 'needs the real game dump')
    def test_the_real_dump_is_the_01_81_build(self):
        found = game_facts.collect(REAL_DUMP)['eboot']
        self.assertEqual((found['kind'], found['size_ok']), ('us0181', True))

    def test_run_py_puts_the_facts_in_game_log_and_never_raises(self):
        import run
        self.put('eboot.bin', b'x')
        lines = run.game_file_lines(self.game)
        self.assertTrue(lines[0].startswith('eboot.bin: 1 bytes'))
        with mock.patch.object(game_facts, 'collect', side_effect=RuntimeError('boom')):
            self.assertEqual(run.game_file_lines(self.game), ['could not be read (RuntimeError)'])


class SummaryTests(unittest.TestCase):
    def test_the_last_error_line_skips_the_graphics_drivers_warnings(self):
        run = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, run, True)
        (run / 'errors.log').write_text('prepare failed: [Errno 22] Invalid argument: \'x\'\nGPU [Render.Vulkan] <Warning> a\n'
                                        'GPU [Render.Vulkan] <Warning> b\n', encoding='utf-8')
        self.assertEqual(selfhelp.last_error_line(run), "prepare failed: [Errno 22] Invalid argument: 'x'")
        (run / 'errors.log').write_text('GPU [Render.Vulkan] <Warning> only\n', encoding='utf-8')
        (run / 'game.log').write_text('a\nSTOP: first unsupported PS4 import: 4qL3yyKEXoM#dlcldr (index 194)\nb\n', encoding='utf-8')
        self.assertIn('first unsupported PS4 import', selfhelp.last_error_line(run))
        self.assertEqual(selfhelp.last_error_line(None), '')
        self.assertEqual(selfhelp.last_error_line(run / 'nothing'), '')

    def test_texts_have_the_same_keys_in_both_languages(self):
        self.assertEqual(set(selfhelp.TEXTS['en']), set(selfhelp.TEXTS['es']))
        for lang in ('en', 'es'):
            with mock.patch.object(core, 'LANG', lang):
                shown = selfhelp.texts(core)
            self.assertTrue(shown['sh_summary_button'])
            self.assertNotIn('sh_summary_select', shown)

    def test_clipboard_fallbacks_fail_politely(self):
        with mock.patch.object(sys, 'platform', 'linux'), mock.patch('subprocess.run', side_effect=OSError('no tool')):
            self.assertFalse(selfhelp.copy_to_clipboard('text'))
        with mock.patch.object(sys, 'platform', 'linux'), mock.patch('subprocess.run') as run:
            self.assertTrue(selfhelp.copy_to_clipboard('text'))
            self.assertEqual(run.call_args.kwargs['input'], b'text')


class SupportFileTests(unittest.TestCase):
    def test_the_support_file_carries_the_facts_but_never_the_file(self):
        import hashlib
        import kzsf_support
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        (root / 'eboot.bin').write_bytes(b'EBOOT-SECRET-BYTES')
        with mock.patch.object(health, 'links_allowed', return_value=True):
            entry = kzsf_support.collect_facts(core, {'game_dir': str(root), 'update_dir': ''})
        self.assertEqual(entry.name, 'game-files.txt')
        self.assertIn(hashlib.sha256(b'EBOOT-SECRET-BYTES').hexdigest(), entry.text)
        self.assertIn('18 bytes', entry.text)
        self.assertNotIn('EBOOT-SECRET-BYTES', entry.text)


class FailedStartTests(unittest.TestCase):
    def setUp(self):
        self.run = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.run, True)

    def text(self, code, lang='en', help=True, errors=''):
        (self.run / 'errors.log').write_text(errors, encoding='utf-8')
        with mock.patch.object(core, 'LANG', lang):
            return core.game_ended_text(code, self.run, help=help)

    def test_known_exit_codes_lead_with_the_cause_and_keep_the_code_as_a_footnote(self):
        for code in (1, 3, 20, 21, 22, 23):
            for lang in ('en', 'es'):
                text = self.text(code, lang)
                self.assertFalse(text.startswith(('The game closed with an error', 'El juego se cerró con un error')), (code, lang))
                self.assertIn(str(code), text.splitlines()[-1])                       # the footnote
                self.assertIn('Copy summary' if lang == 'en' else 'Copiar resumen', text)
                self.assertIn('Create support file' if lang == 'en' else 'Crear archivo de soporte', text)

    def test_the_logs_own_cause_beats_the_code_sentence(self):
        text = self.text(1, errors="prepare failed: [Errno 22] Invalid argument: 'D:\\\\OWL\\\\user\\\\out\\\\gu-abc\\\\sce_module\\\\libc.prx'\n")
        self.assertIn('libc.prx', text)
        self.assertNotIn(core.TEXTS['en']['hint_exit_1'], text)

    def test_the_other_eboot_build_names_the_summary_button(self):
        (self.run / 'game.log').write_text('STOP: first unsupported PS4 import: 4qL3yyKEXoM#dlcldr (index 194)\n', encoding='utf-8')
        with mock.patch.object(core, 'LANG', 'en'):
            text = core.game_ended_text(20, self.run, help=True)
        self.assertIn('OWL 1.4', text)
        self.assertIn('Copy summary', text)

    def test_an_unknown_code_and_the_plain_window_keep_the_old_text(self):
        self.assertTrue(self.text(139).startswith('The game closed with an error (code 139)'))
        self.assertIn('Copy summary', self.text(139))
        self.assertEqual(self.text(3, help=False).splitlines()[0], 'The game closed with an error (code 3).')

    def test_every_code_sentence_exists_in_both_languages(self):
        for code in (1, 3, 20, 21, 22, 23):
            for lang in ('en', 'es'):
                self.assertTrue(core.TEXTS[lang].get(f'hint_exit_{code}'), (code, lang))
        self.assertTrue(core.TEXTS['en']['exit_footer'] and core.TEXTS['es']['exit_footer'])


if __name__ == '__main__':
    unittest.main()
