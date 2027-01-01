"""The Linux package takes its version from ONE place: OWL_VERSION in launcher/kzsf_launcher.py.

packaging/linux/build-kzsf-folder.sh reads that line and writes it into the archive's name and into
VERSION.txt (which install.sh, undo-update.sh and the README point at). A release whose launcher says 1.4.0
therefore shows 1.4.0 everywhere; a test build may carry a label of its own (OWL_PACKAGE_LABEL) in the archive
name and the 'package:' line, never in the 'launcher:' line."""
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from paths import ROOT  # the repo's root; also installs the no-window guard for the bash it starts

SCRIPT = ROOT / 'packaging' / 'linux' / 'build-kzsf-folder.sh'
LAUNCHER = ROOT / 'launcher' / 'kzsf_launcher.py'
VERSION_LINE = re.compile(r"^OWL_VERSION = '([^']*)'.*$", re.M)


def bash():
    """A bash that runs scripts here: never Windows' own bash.exe, which only starts WSL."""
    found = [shutil.which('bash'), r'C:\msys64\usr\bin\bash.exe', r'C:\Program Files\Git\bin\bash.exe']
    for path in found:
        if path and Path(path).is_file() and 'system32' not in path.lower():
            return path
    return None


def script_lines():
    return SCRIPT.read_text(encoding='utf-8').splitlines()


def one(lines, start):
    """The only line of the script that starts with `start`."""
    hits = [line for line in lines if line.startswith(start)]
    assert len(hits) == 1, (start, hits)
    return hits[0]


class OnePlaceTests(unittest.TestCase):
    def test_the_launcher_names_its_version_once(self):
        self.assertEqual(len(VERSION_LINE.findall(LAUNCHER.read_text(encoding='utf-8'))), 1)

    def test_the_script_reads_that_line_and_nothing_else(self):
        lines = script_lines()
        version = one(lines, 'version=')
        self.assertIn('launcher/kzsf_launcher.py', version)
        self.assertIn('^OWL_VERSION = ', version)
        self.assertEqual(one(lines, 'label='), 'label=${OWL_PACKAGE_LABEL:-$version}')
        self.assertEqual(one(lines, 'name='), 'name=KillzoneShadowFall-OWL-$label-linux-x86_64')
        self.assertEqual(one(lines, 'package:'), 'package:   $label')
        self.assertEqual(one(lines, 'launcher:'), 'launcher:  OWL $version')

    def test_no_version_number_is_written_into_the_packaging_files(self):
        # Neither today's number nor the next one: a literal there would be a second place to bump.
        now = VERSION_LINE.search(LAUNCHER.read_text(encoding='utf-8')).group(1)
        for number in {now, '1.3.0', '1.4.0'}:
            literal = re.compile(r'(?<![\d.])' + re.escape(number) + r'(?![\d.])')
            for folder in ('linux', 'deck'):
                for path in sorted((ROOT / 'packaging' / folder).rglob('*')):
                    if path.is_file():
                        text = path.read_text(encoding='utf-8', errors='replace')
                        self.assertIsNone(literal.search(text), f'{path.relative_to(ROOT)} names {number}')

    def test_the_installed_copy_asks_version_txt(self):
        folder = ROOT / 'packaging' / 'linux' / 'kzsf-folder'
        self.assertIn('field package "$here/VERSION.txt"', (folder / 'install.sh').read_text(encoding='utf-8'))
        self.assertIn('field package "$here/app/VERSION.txt"', (folder / 'undo-update.sh').read_text(encoding='utf-8'))

    def test_game_log_gets_the_same_number(self):
        self.assertIn("'KZSF_OWL_VERSION': kzsf_platform.shown_version(", LAUNCHER.read_text(encoding='utf-8'))


@unittest.skipUnless(bash(), 'no bash to run the packaging script lines with')
class ShownVersionTests(unittest.TestCase):
    """The script's own lines, run by bash against a launcher file that says 1.4.0."""

    def shown(self, launcher_version, label=None):
        lines = script_lines()
        program = '\n'.join([
            'set -euo pipefail', one(lines, 'version='), one(lines, 'label='), one(lines, 'name='),
            'echo "archive:   $name.tar.gz"', 'cat <<VERSION', one(lines, 'package:'), one(lines, 'launcher:'),
            'VERSION', ''])
        text, count = VERSION_LINE.subn(f"OWL_VERSION = '{launcher_version}'", LAUNCHER.read_text(encoding='utf-8'))
        self.assertEqual(count, 1)
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'launcher').mkdir()
            (Path(tmp) / 'launcher' / 'kzsf_launcher.py').write_bytes(text.encode('utf-8'))
            (Path(tmp) / 'lines.sh').write_bytes(program.encode('utf-8'))
            env = {k: v for k, v in os.environ.items() if k != 'OWL_PACKAGE_LABEL'}
            if label:
                env['OWL_PACKAGE_LABEL'] = label
            done = subprocess.run([bash(), 'lines.sh'], cwd=tmp, env=env, capture_output=True, text=True, timeout=60)
        self.assertEqual(done.returncode, 0, done.stderr)
        return dict(line.split(':', 1) for line in done.stdout.splitlines())

    def test_a_release_shows_1_4_0_everywhere(self):
        shown = self.shown('1.4.0')
        self.assertEqual(shown['archive'].strip(), 'KillzoneShadowFall-OWL-1.4.0-linux-x86_64.tar.gz')
        self.assertEqual(shown['package'].strip(), '1.4.0')
        self.assertEqual(shown['launcher'].strip(), 'OWL 1.4.0')

    def test_a_test_build_keeps_the_launcher_number(self):
        shown = self.shown('1.4.0', label='1.4-test-abc1234')
        self.assertEqual(shown['archive'].strip(), 'KillzoneShadowFall-OWL-1.4-test-abc1234-linux-x86_64.tar.gz')
        self.assertEqual(shown['package'].strip(), '1.4-test-abc1234')
        self.assertEqual(shown['launcher'].strip(), 'OWL 1.4.0')

    def test_today_it_shows_what_the_launcher_says(self):
        now = VERSION_LINE.search(LAUNCHER.read_text(encoding='utf-8')).group(1)
        self.assertEqual(self.shown(now)['launcher'].strip(), f'OWL {now}')


if __name__ == '__main__':
    unittest.main()
