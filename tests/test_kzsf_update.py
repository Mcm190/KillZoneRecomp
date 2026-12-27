from paths import ROOT
import hashlib
import http.server
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import zipfile
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_update as u  # noqa: E402
import no_windows  # noqa: E402

EXE = 'Killzone Shadow Fall.exe'


def release(tag, asset=True, draft=False):
    assets = [{'name': f'KillzoneShadowFall-OWL-{tag.lstrip("v")}-windows.zip', 'browser_download_url': f'https://x/{tag}.zip',
               'size': 10}] if asset else []
    return {'tag_name': tag, 'draft': draft, 'html_url': f'https://x/{tag}', 'body': 'notes', 'assets': assets}


class UpdateTests(unittest.TestCase):
    def test_versions_compare_numerically(self):
        self.assertGreater(u.parse_version('v0.10.0'), u.parse_version('v0.9.9'))
        self.assertEqual(u.parse_version('0.2'), (0, 2, 0))
        self.assertIsNone(u.parse_version('nightly'))

    def test_newest_release_skips_drafts_and_releases_without_zip(self):
        best = u.newest_release([release('v0.1.1'), release('v0.3.0', draft=True), release('v0.2.5', asset=False),
                                 release('v0.2.0')])
        self.assertEqual(best['version'], '0.2.0')
        self.assertEqual(best['url'], 'https://x/v0.2.0.zip')

    def test_original_port_zip_is_not_an_owl_update(self):
        # Lesca's release zip would replace OWL with the original port.
        lesca = {'tag_name': 'v9.0.0', 'draft': False, 'html_url': 'https://x', 'body': '',
                 'assets': [{'name': 'KillzoneShadowFall-v9.0.0-windows.zip', 'browser_download_url': 'https://x/l.zip'}]}
        self.assertEqual(u.newest_release([lesca, release('v1.1')])['version'], '1.1.0')

    def test_unsafe_zip_is_rejected(self):
        with tempfile.TemporaryDirectory() as d:
            bad = Path(d) / 'bad.zip'
            with zipfile.ZipFile(bad, 'w') as z:
                z.writestr('../evil.txt', 'x')
            with self.assertRaises(ValueError):
                u.extract(bad, Path(d) / 'out', EXE)

    @unittest.skipUnless(sys.platform == 'win32', 'the update script is a Windows .cmd')
    def test_update_waits_for_launcher_and_keeps_user_folder(self):
        # The restarted "launcher" may still run when the folder goes away.
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
            port = Path(d) / 'port Ñ'
            (port / 'user').mkdir(parents=True)
            (port / 'user' / 'save.txt').write_text('save')
            (port / 'old.txt').write_text('old')
            (port / EXE).write_bytes(b'')
            archive = Path(d) / 'KillzoneShadowFall-v9.9.9-windows.zip'
            with zipfile.ZipFile(archive, 'w') as z:
                z.writestr('Killzone Shadow Fall/old.txt', 'new')
                z.write(r'C:\Windows\System32\whoami.exe', f'Killzone Shadow Fall/{EXE}')
            work = port / 'user' / 'update'
            source = u.extract(archive, work / 'new', EXE)
            launcher = subprocess.Popen(['ping', '-n', '3', '127.0.0.1'], stdout=subprocess.DEVNULL)
            script = u.install_script(source, port, launcher.pid, EXE, work, cleanup=(work / 'new', archive))
            start = time.time()
            self.assertIn('start ""', script.read_text(encoding='utf-8'))
            u.run_script(no_windows.without_start(script)).wait(timeout=60)  # the restart would open a console
            launcher.wait()
            self.assertGreater(time.time() - start, 1.5)  # waited for the launcher to exit
            self.assertEqual((port / 'old.txt').read_text(), 'new')
            self.assertEqual((port / 'user' / 'save.txt').read_text(), 'save')
            self.assertFalse((work / 'new').exists() or archive.exists())
            self.assertFalse(u.failed_update(work))


ZIP_NAME = 'KillzoneShadowFall-OWL-9.9.9-windows.zip'
ZIP_BYTES = b'PK-not-a-real-zip-' + bytes(range(256)) * 40
ZIP_SHA = hashlib.sha256(ZIP_BYTES).hexdigest()
WRONG_SHA = hashlib.sha256(b'another file').hexdigest()


class ChecksumNamesTests(unittest.TestCase):
    """Which SHA-256 the release lists: the API's digest of the asset, or a "<zip name>.sha256" asset."""

    def api_release(self, digest=None, checksum_asset=False):
        asset = {'name': ZIP_NAME, 'browser_download_url': 'https://x/owl.zip', 'size': len(ZIP_BYTES)}
        if digest is not None:
            asset['digest'] = digest
        assets = [asset]
        if checksum_asset:
            assets.insert(0, {'name': ZIP_NAME + '.sha256', 'browser_download_url': 'https://x/owl.zip.sha256', 'size': 101})
        return {'tag_name': 'v9.9.9', 'draft': False, 'html_url': 'https://x', 'body': '', 'assets': assets}

    def test_the_digest_of_the_api(self):
        best = u.newest_release([self.api_release('sha256:' + ZIP_SHA.upper())])
        self.assertEqual(best['digest'], ZIP_SHA)
        self.assertEqual(best['digest_url'], '')

    def test_a_digest_that_is_no_sha256_does_not_count(self):
        for digest in (None, '', 'sha256:abc', 'md5:' + 'a' * 32, 'sha512:' + 'a' * 128, ZIP_SHA, 'sha256:' + 'g' * 64):
            self.assertEqual(u.newest_release([self.api_release(digest)])['digest'], '', digest)

    def test_the_checksum_asset_is_found_and_is_never_taken_for_the_zip(self):
        best = u.newest_release([self.api_release(checksum_asset=True)])
        self.assertEqual(best['name'], ZIP_NAME)
        self.assertEqual(best['url'], 'https://x/owl.zip')
        self.assertEqual(best['digest_url'], 'https://x/owl.zip.sha256')

    def test_checksum_file_forms(self):
        for text in (ZIP_SHA, ZIP_SHA + '\n', f'{ZIP_SHA}  {ZIP_NAME}\n', f'{ZIP_SHA} *{ZIP_NAME}\r\n',
                     f'\ufeff{ZIP_SHA.upper()}  {ZIP_NAME}', f'{ZIP_SHA}  dist/{ZIP_NAME}',
                     f'{WRONG_SHA}  other.zip\n{ZIP_SHA}  {ZIP_NAME}\n'):
            self.assertEqual(u.parse_checksum_file(text, ZIP_NAME), ZIP_SHA, text)

    def test_checksum_file_that_does_not_name_the_zip(self):
        for text in ('', 'not a checksum', f'{ZIP_SHA}  other.zip', ZIP_SHA[:63], '<html>404</html>'):
            self.assertEqual(u.parse_checksum_file(text, ZIP_NAME), '', text)


class Server:
    """A pretended release page on this PC: path -> bytes (a missing path answers 404)."""

    def __init__(self, files):
        self.files, self.asked = files, []
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                outer.asked.append(self.path)
                body = outer.files.get(self.path)
                self.send_response(200 if body is not None else 404)
                self.send_header('Content-Length', str(len(body or b'')))
                self.end_headers()
                self.wfile.write(body or b'')

            def log_message(self, *args):
                pass

        self.server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        self.url = f'http://127.0.0.1:{self.server.server_address[1]}'
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def close(self):
        self.server.shutdown()
        self.server.server_close()


class ChecksumDownloadTests(unittest.TestCase):
    """The update's zip against the SHA-256 the release lists, with a pretended release page."""

    def setUp(self):
        self.server = Server({'/owl.zip': ZIP_BYTES})
        self.addCleanup(self.server.close)
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        (self.folder / 'kept.txt').write_text('the version in use')
        proxy = mock.patch.dict('os.environ', {'NO_PROXY': '127.0.0.1', 'no_proxy': '127.0.0.1'})
        proxy.start()
        self.addCleanup(proxy.stop)

    def release(self, digest='', checksum_file=None, size=len(ZIP_BYTES)):
        if checksum_file is not None:
            self.server.files['/owl.zip.sha256'] = checksum_file
        return {'name': ZIP_NAME, 'url': self.server.url + '/owl.zip', 'size': size, 'version': '9.9.9', 'digest': digest,
                'digest_url': self.server.url + '/owl.zip.sha256' if checksum_file is not None else ''}

    def left(self):
        return sorted(p.name for p in self.folder.iterdir())

    def refused(self, release, words):
        with self.assertRaises(u.ChecksumError) as caught:
            u.download(release, self.folder)
        self.assertIsInstance(caught.exception, OSError)  # the launcher's "update failed" path takes it
        self.assertIn(words, str(caught.exception))
        self.assertIn('nothing was installed', str(caught.exception))
        self.assertEqual(self.left(), ['kept.txt'])  # no zip and no half file left to unpack
        self.assertNotIn('checked', release)

    def test_the_right_zip_by_the_api_digest(self):
        release = self.release(digest=ZIP_SHA)
        target = u.download(release, self.folder)
        self.assertEqual(target.read_bytes(), ZIP_BYTES)
        self.assertEqual(release['checked'], 'sha256')
        self.assertEqual(self.server.asked, ['/owl.zip'])  # the checksum file is not asked for when the API has one

    def test_a_zip_that_is_not_the_listed_one_is_refused(self):
        self.refused(self.release(digest=WRONG_SHA), 'SHA-256 checksum differs')

    def test_a_changed_zip_of_the_same_size_is_refused(self):
        # The size check alone would let this through.
        self.server.files['/owl.zip'] = ZIP_BYTES[:-1] + b'!'
        self.refused(self.release(digest=ZIP_SHA), 'SHA-256 checksum differs')

    def test_the_checksum_asset_when_the_api_has_no_digest(self):
        release = self.release(checksum_file=f'{ZIP_SHA}  {ZIP_NAME}\n'.encode())
        u.download(release, self.folder)
        self.assertEqual(release['checked'], 'sha256')
        self.assertEqual(self.server.asked, ['/owl.zip', '/owl.zip.sha256'])
        self.assertEqual(self.left(), [ZIP_NAME, 'kept.txt'])

    def test_a_wrong_checksum_asset_refuses_the_zip(self):
        self.refused(self.release(checksum_file=f'{WRONG_SHA}  {ZIP_NAME}\n'.encode()), 'SHA-256 checksum differs')

    def test_a_checksum_asset_that_cannot_be_read_refuses_the_zip(self):
        release = self.release(checksum_file=b'')
        del self.server.files['/owl.zip.sha256']  # listed by the release, 404 when asked for
        self.refused(release, 'could not be downloaded')
        self.refused(self.release(checksum_file=b'<html>not a checksum</html>'), 'does not name its zip')
        self.refused(self.release(checksum_file=(ZIP_SHA + '\n').encode() * 200), 'does not name its zip')  # too long

    def test_a_release_without_any_checksum_is_checked_by_size_as_before(self):
        release = self.release()
        u.download(release, self.folder)
        self.assertEqual(release['checked'], 'size')
        self.assertEqual(self.left(), [ZIP_NAME, 'kept.txt'])

    def test_a_cut_download_is_still_an_incomplete_download(self):
        with self.assertRaises(OSError) as caught:
            u.download(self.release(digest=ZIP_SHA, size=len(ZIP_BYTES) + 5), self.folder)
        self.assertNotIsInstance(caught.exception, u.ChecksumError)
        self.assertIn('incomplete download', str(caught.exception))  # kzsf_rollback reads these words
        self.assertEqual(self.left(), ['kept.txt'])

    def test_other_callers_without_a_digest_are_unchanged(self):
        # kzsf_rollback and kzsf_keep pass their own release and check the SHA-256 themselves.
        target = u.download({'url': self.server.url + '/owl.zip', 'name': ZIP_NAME, 'size': len(ZIP_BYTES)}, self.folder)
        self.assertEqual(target.read_bytes(), ZIP_BYTES)

    def test_the_launcher_says_it_in_both_languages(self):
        import kzsf_launcher as core
        for lang, word in (('en', 'SHA-256 checksum'), ('es', 'SHA-256')):
            text = core.TEXTS[lang]['update_bad_sum']
            self.assertIn(word, text)
            self.assertIn('{error}', core.TEXTS[lang]['update_failed'])
        self.assertIn('your current version stays', core.TEXTS['en']['update_bad_sum'])
        # A release that lists no checksum: the launcher says the download was checked by size only.
        self.assertIn('only the size', core.TEXTS['en']['update_unpacking_unchecked'])
        self.assertIn('solo se comprobó el tamaño', core.TEXTS['es']['update_unpacking_unchecked'])
        web = (ROOT / 'launcher' / 'kzsf_web.py').read_text(encoding='utf-8')
        self.assertIn("'update_unpacking' if checked else 'update_unpacking_unchecked'", web)
        self.assertIn("c.tr('update_bad_sum') if isinstance(e, c.kzsf_update.ChecksumError)", web)
        self.assertIn('tu versión actual queda', core.TEXTS['es']['update_bad_sum'])


if __name__ == '__main__':
    unittest.main()
