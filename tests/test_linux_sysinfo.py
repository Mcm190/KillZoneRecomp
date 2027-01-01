# SPDX-License-Identifier: GPL-2.0-or-later
"""The bug report's system.txt on Linux and the Steam Deck (launcher/kzsf_report.py): the system's name from
/etc/os-release, the processor from /proc/cpuinfo and the graphics card from the launcher's Vulkan probe (or the
kernel's /sys/class/drm), where Windows reads the registry. Files and the probe are made up, so this runs on any
machine; LINUX is switched by hand."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_health  # noqa: E402
import kzsf_platform  # noqa: E402
import kzsf_report  # noqa: E402

CPUINFO = '''processor\t: 0
vendor_id\t: AuthenticAMD
model name\t: AMD Custom APU 0405
core id\t\t: 0

processor\t: 1
model name\t: AMD Custom APU 0405
core id\t\t: 1
'''
# What the probe gives on a Steam Deck (RADV, Mesa 25.2.3 as VK_MAKE_VERSION) and on an RX 9070 XT.
DECK = {'name': 'AMD Custom GPU 0405 (RADV VANGOGH)', 'type': 1, 'api': (1 << 22) | (4 << 12) | 318,
        'vendor': 0x1002, 'driver': (25 << 22) | (2 << 12) | 3, 'vram_mb': 4096}
RX = {'name': 'AMD Radeon RX 9070 XT (RADV GFX1201)', 'type': 2, 'api': (1 << 22) | (4 << 12) | 318,
      'vendor': 0x1002, 'driver': (25 << 22) | (2 << 12) | 3, 'vram_mb': 16304}
# Mesa's software renderer, which the probe also lists next to a real card (type 4 = CPU).
LLVMPIPE = {'name': 'llvmpipe (LLVM 23.1.8, 256 bits)', 'type': 4, 'api': (1 << 22) | (4 << 12) | 318,
            'vendor': 0x10005, 'driver': (25 << 22) | (2 << 12) | 3, 'vram_mb': 0}


class Folder(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.root = Path(self.dir.name)

    def tearDown(self):
        self.dir.cleanup()

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding='utf-8')
        return path


class OsName(Folder):
    def test_pretty_name_and_kernel(self):
        path = self.write('os-release', 'NAME="Bazzite"\nVERSION_ID=43\nPRETTY_NAME="Bazzite 43 (KDE Plasma)"\n')
        with mock.patch.object(kzsf_platform, 'steam_deck', return_value=False), \
                mock.patch.object(kzsf_report.platform, 'release', return_value='6.17.7-ba14.fc43.x86_64'):
            self.assertEqual(kzsf_report.linux_version(path), 'Bazzite 43 (KDE Plasma), kernel 6.17.7-ba14.fc43.x86_64')

    def test_name_and_version_without_pretty_name_and_the_deck(self):
        path = self.write('os-release', "NAME='SteamOS'\nVERSION_ID=3.7\n")
        with mock.patch.object(kzsf_platform, 'steam_deck', return_value=True), \
                mock.patch.object(kzsf_report.platform, 'release', return_value='6.11.11-valve'):
            self.assertEqual(kzsf_report.linux_version(path), 'SteamOS 3.7, kernel 6.11.11-valve, Steam Deck')

    def test_steamos_pretty_name_gets_the_version(self):
        path = self.write('os-release', 'NAME="SteamOS"\nPRETTY_NAME="SteamOS"\nVERSION_ID=3.9.10\n')
        with mock.patch.object(kzsf_platform, 'steam_deck', return_value=True), \
                mock.patch.object(kzsf_report.platform, 'release', return_value='7.2.15-valve'):
            self.assertEqual(kzsf_report.linux_version(path), 'SteamOS 3.9.10, kernel 7.2.15-valve, Steam Deck')

    def test_the_decks_account_name_is_not_scrubbed(self):
        # every Steam Deck's login is "deck": scrubbing it would turn "Steam Deck" into "Steam <user>"
        text = 'Linux: SteamOS 3.9.10, Steam Deck\nDeck profile applied\nalice was here'
        self.assertEqual(kzsf_report.scrub(text, users={'deck', 'alice'}, machines=set()),
                         'Linux: SteamOS 3.9.10, Steam Deck\nDeck profile applied\n<user> was here')

    def test_an_account_named_like_the_system(self):
        # Bazzite: an account named "bazzite" made system.txt read "Linux: <user> 45". The system's own name
        # stays; the account's folders still go, by their path.
        path = self.write('os-release', 'NAME="Nobara Linux"\nID=nobara\nID_LIKE="rhel centos fedora"\n')
        real = kzsf_report.system_words
        text = ('Linux: Nobara Linux 42, kernel 7.3\n/var/home/nobara/owl/a.log, /home/nobara/b.txt, '
                '/run/media/nobara/Games/c, /media/alice/d\nalice was here')
        with mock.patch.object(kzsf_report, 'LINUX', True), \
                mock.patch.object(kzsf_report, 'system_words', lambda: real(path)):
            self.assertEqual(kzsf_report.system_words(), {'nobara', 'linux', 'rhel', 'centos', 'fedora'})
            self.assertEqual(kzsf_report.scrub(text, users={'nobara', 'alice'}, machines={'nobara'}),
                             'Linux: Nobara Linux 42, kernel 7.3\n/var/home/<user>/owl/a.log, /home/<user>/b.txt, '
                             '/run/media/<user>/Games/c, /media/<user>/d\n<user> was here')
        with mock.patch.object(kzsf_report, 'LINUX', False):  # Windows: no system words, the name goes
            self.assertEqual(kzsf_report.system_words(), set())
            self.assertEqual(kzsf_report.scrub('nobara was here', users={'nobara'}, machines=set()),
                             '<user> was here')

    def test_var_home_reads_like_home(self):
        # Bazzite: HOME is /home/alice, a link to /var/home/alice, and the game logs the /var form
        text = 'Output: /var/home/alice/owl/user/out\nSettings: /home/alice/owl/user/settings.ini\n/var/home/alice/x'
        with mock.patch.object(kzsf_report.Path, 'home', return_value=Path('/home/alice')):
            self.assertEqual(kzsf_report.home_outside_users(text).replace('\\', '/'),
                             'Output: %USERPROFILE%/owl/user/out\nSettings: %USERPROFILE%/owl/user/settings.ini\n'
                             '%USERPROFILE%/x')
        self.assertEqual(kzsf_report.replace_roots(text, [('/home/alice/owl', '<OWL_DIR>')]),
                         'Output: <OWL_DIR>/user/out\nSettings: <OWL_DIR>/user/settings.ini\n/var/home/alice/x')

    def test_a_web_address_is_not_a_home_folder(self):
        text = 'see https://example.com/media/x and http://host/home/page'
        self.assertEqual(kzsf_report.scrub(text, users=set(), machines=set()), text)

    def test_no_file(self):
        with mock.patch.object(kzsf_platform, 'steam_deck', return_value=False):
            self.assertTrue(kzsf_report.linux_version(self.root / 'none').startswith('unknown distribution, kernel '))

    def test_label_and_dispatch(self):
        with mock.patch.object(kzsf_report, 'LINUX', True), \
                mock.patch.object(kzsf_report, 'linux_version', return_value='Bazzite 43'):
            self.assertEqual((kzsf_report.os_label(), kzsf_report.windows_version()), ('Linux', 'Bazzite 43'))
        with mock.patch.object(kzsf_report, 'LINUX', False):
            self.assertEqual(kzsf_report.os_label(), 'Windows')


class Cpu(Folder):
    def test_model_name_from_cpuinfo(self):
        path = self.write('cpuinfo', CPUINFO)
        real = kzsf_health.linux_cpu_info
        with mock.patch.object(kzsf_report, 'LINUX', True), \
                mock.patch.object(kzsf_health, 'linux_cpu_info', lambda: real(path)):
            self.assertEqual(kzsf_report.cpu_name(), 'AMD Custom APU 0405')

    def test_never_empty(self):
        with mock.patch.object(kzsf_report, 'LINUX', True), \
                mock.patch.object(kzsf_health, 'linux_cpu_info', return_value={'name': ''}), \
                mock.patch.object(kzsf_report.platform, 'processor', return_value=''):
            self.assertEqual(kzsf_report.cpu_name(), 'unknown')


class Gpu(Folder):
    def test_from_the_probe_with_core(self):
        core = SimpleNamespace()
        with mock.patch.object(kzsf_health, 'gpu_info', return_value={'error': '', 'devices': [DECK]}) as asked:
            self.assertEqual(kzsf_report.linux_gpu_list(core, self.root),
                             ['AMD Custom GPU 0405 (RADV VANGOGH), driver 25.2.3, Vulkan 1.4.318'])
            asked.assert_called_once_with(core)

    def test_without_core_only_an_answer_already_there(self):
        with mock.patch.object(kzsf_health, 'gpu_info') as asked, \
                mock.patch.object(kzsf_health, 'probe_result', return_value={'devices': [RX, RX]}):
            self.assertEqual(kzsf_report.linux_gpu_list(None, self.root),
                             ['AMD Radeon RX 9070 XT (RADV GFX1201), driver 25.2.3, Vulkan 1.4.318'])
            asked.assert_not_called()

    def test_the_software_renderer_only_when_it_is_all_there_is(self):
        with mock.patch.object(kzsf_health, 'gpu_info', return_value={'error': '', 'devices': [RX, LLVMPIPE]}):
            self.assertEqual(kzsf_report.linux_gpu_list(SimpleNamespace(), self.root),
                             ['AMD Radeon RX 9070 XT (RADV GFX1201), driver 25.2.3, Vulkan 1.4.318'])
        with mock.patch.object(kzsf_health, 'gpu_info', return_value={'error': '', 'devices': [LLVMPIPE]}):
            self.assertEqual(kzsf_report.linux_gpu_list(SimpleNamespace(), self.root),
                             ['llvmpipe (LLVM 23.1.8, 256 bits), driver 25.2.3, Vulkan 1.4.318'])

    def test_kernel_ids_when_the_probe_has_nothing(self):
        self.write('card1/device/vendor', '0x1002\n')
        self.write('card1/device/device', '0x7550\n')
        (self.root / 'drivers' / 'amdgpu').mkdir(parents=True)
        try:
            (self.root / 'card1' / 'device' / 'driver').symlink_to(self.root / 'drivers' / 'amdgpu')
        except OSError:
            self.skipTest('no symlinks here')
        self.write('card1-DP-1/status', 'connected\n')
        with mock.patch.object(kzsf_health, 'gpu_info', return_value={'error': 'crash', 'devices': []}):
            self.assertEqual(kzsf_report.linux_gpu_list(SimpleNamespace(), self.root),
                             ['PCI 1002:7550, kernel driver amdgpu'])

    def test_a_broken_probe_does_not_stop_the_report(self):
        with mock.patch.object(kzsf_health, 'gpu_info', side_effect=RuntimeError):
            self.assertEqual(kzsf_report.linux_gpu_list(SimpleNamespace(), self.root), [])


class SystemText(unittest.TestCase):
    def test_linux_lines(self):
        core = SimpleNamespace(OWL_VERSION='1.4.0', VERSION='0.8.1', load_launcher=lambda: {},
                               texture_pack_ram_line=lambda settings: '')
        with mock.patch.object(kzsf_report, 'LINUX', True), \
                mock.patch.object(kzsf_report, 'linux_version', return_value='SteamOS 3.7, kernel 6.11, Steam Deck'), \
                mock.patch.object(kzsf_report, 'cpu_name', return_value='AMD Custom APU 0405'), \
                mock.patch.object(kzsf_report, 'linux_gpu_list', return_value=['AMD Custom GPU 0405 (RADV VANGOGH), driver 25.2.3, Vulkan 1.4.318']) as gpus:
            text = kzsf_report.system_text(core)
            gpus.assert_called_once_with(core)
        self.assertEqual(text, 'OWL 1.4.0 (KillZoneRecomp) (port 0.8.1)\nLinux: SteamOS 3.7, kernel 6.11, Steam Deck\n'
                               'CPU: AMD Custom APU 0405\nGPU: AMD Custom GPU 0405 (RADV VANGOGH), driver 25.2.3, Vulkan 1.4.318\n')
        self.assertNotIn('Windows', text)

    def test_wave2_still_finds_the_driver(self):
        # kzsf_wave2_api._w2_system splits the first GPU line at ", driver ".
        line = 'AMD Custom GPU 0405 (RADV VANGOGH), driver 25.2.3, Vulkan 1.4.318'
        self.assertEqual(line.split(', driver ', 1)[1].split(',')[0], '25.2.3')


if __name__ == '__main__':
    unittest.main()
