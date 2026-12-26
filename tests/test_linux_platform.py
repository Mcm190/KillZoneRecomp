# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher on native Linux and under Proton (kzsf_platform, LINUX-PLAN.md 9.5): the choices the Linux build
cannot run are greyed out with the reason, Auto picks FSR 3.1 on a GeForce there, Check my setup says NVIDIA on Linux
is experimental (NVK warned), and under Proton a failed NGX start points at PROTON_ENABLE_NVAPI=1. On Windows all of
it changes nothing."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_platform as plat  # noqa: E402
import kzsf_web  # noqa: E402

METHODS = [['upscale', 'FSR 3.1', {}], ['fsr4', 'FSR 4', {}], ['dlss', 'DLSS', {}], ['xess', 'XeSS', {}],
           ['fsr412', 'FSR 4.1.2', {}]]
RTX = 'NVIDIA GeForce RTX 4090'
RADEON = 'AMD Radeon RX 9070 XT (RADV GFX1201)'


def greyed(options):
    return {o[0]: o[2]['short'] for o in options if len(o) > 2 and o[2].get('off')}


class Options(unittest.TestCase):
    def test_windows_keeps_every_choice(self):
        with mock.patch.object(plat.sys, 'platform', 'win32'):
            self.assertIs(plat.grey_options(METHODS, 'res_method', RTX), METHODS)
            self.assertEqual(plat.unavailable('frame_gen', 'dlss', RTX), '')

    def test_linux_greys_what_the_build_cannot_run(self):
        with mock.patch.object(plat.sys, 'platform', 'linux'):
            self.assertEqual(greyed(plat.grey_options(METHODS, 'res_method', RTX)),
                             {'fsr4': 'Radeon RX 9000', 'dlss': 'Windows or Proton', 'xess': 'Proton only',
                              'fsr412': 'Proton only'})
            self.assertEqual(set(greyed(plat.grey_options(METHODS, 'res_method', RADEON))), {'dlss', 'xess', 'fsr412'})
            self.assertEqual(set(greyed(plat.grey_options(METHODS, 'res_method', ''))), {'dlss', 'xess', 'fsr412'})
            frame = plat.grey_options([['off', 'Off'], ['fsr3', 'FSR 3.1'], ['dlss', 'DLSS']], 'frame_gen', RADEON)
            self.assertEqual(greyed(frame), {'dlss': 'Windows or Proton'})
            self.assertEqual(frame[0], ['off', 'Off'])
            spanish = plat.grey_options(METHODS, 'res_method', RTX, 'es')
            self.assertIn('Proton', next(o for o in spanish if o[0] == 'dlss')[2]['why'])

    def test_the_greyed_xess_reason_is_the_linux_one(self):
        missing = [['xess', 'XeSS', {'off': True, 'why': 'libxess.dll is missing', 'short': 'not installed'}]]
        with mock.patch.object(plat.sys, 'platform', 'linux'):
            self.assertEqual(plat.grey_options(missing, 'res_method', RADEON)[0][2]['short'], 'Proton only')

    def test_card_names(self):
        self.assertTrue(plat.is_nvk('NVIDIA GeForce RTX 4090 (NVK AD102)'))
        self.assertFalse(plat.is_nvk(RTX))
        self.assertTrue(plat.is_nvidia(RTX))
        self.assertTrue(plat.is_radeon(RADEON))
        self.assertTrue(plat.is_radeon('AMD Custom GPU 0405 (RADV VANGOGH)'))
        self.assertFalse(plat.is_radeon(RTX))

    def test_wine_is_never_seen_off_windows_and_not_on_this_windows(self):
        with mock.patch.object(plat.sys, 'platform', 'linux'):
            self.assertFalse(plat.under_wine())
        if sys.platform == 'win32':
            self.assertIsInstance(plat.under_wine(), bool)  # False on real Windows, True only inside Wine


class Page(unittest.TestCase):
    def fake(self, card=RTX):
        return SimpleNamespace(_card=lambda: (card, 24564), _core=SimpleNamespace(LANG='en'))

    def test_windows_page_is_untouched(self):
        item = {'options': [list(o) for o in METHODS]}
        with mock.patch.object(plat, 'native_linux', return_value=False):
            out = kzsf_web.Api._linux_select(self.fake(), item, 'res_method')
        self.assertIs(out, item)
        self.assertEqual(out['options'], [list(o) for o in METHODS])

    def test_linux_page_greys(self):
        item = {'options': [list(o) for o in METHODS]}
        with mock.patch.object(plat.sys, 'platform', 'linux'):
            out = kzsf_web.Api._linux_select(self.fake(), item, 'res_method')
        self.assertEqual(set(greyed(out['options'])), {'fsr4', 'dlss', 'xess', 'fsr412'})

    def test_a_card_that_cannot_be_read_never_breaks_the_page(self):
        broken = SimpleNamespace(_card=mock.Mock(side_effect=OSError), _core=SimpleNamespace(LANG='en'))
        with mock.patch.object(plat.sys, 'platform', 'linux'):
            out = kzsf_web.Api._linux_select(broken, {'options': [list(o) for o in METHODS]}, 'res_method')
        self.assertEqual(set(greyed(out['options'])), {'dlss', 'xess', 'fsr412'})


class Auto(unittest.TestCase):
    def test_auto_takes_fsr31_on_a_geforce_on_linux_only(self):
        with mock.patch.object(plat.sys, 'platform', 'win32'):
            self.assertEqual(core.auto_preset((RTX, 24564))[1], 'dlss')
        with mock.patch.object(plat.sys, 'platform', 'linux'):
            self.assertEqual(core.auto_preset((RTX, 24564))[1], 'upscale')
            self.assertEqual(core.auto_preset((RADEON, 16304))[1], 'fsr4')


def probe(name, vendor=0x10de):
    return {'error': '', 'devices': [{'name': name, 'type': 2, 'api': (1 << 22) | (3 << 12), 'vendor': vendor,
                                      'driver': 0, 'vram_mb': 24564, 'missing': []}]}


class Health(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp(prefix='owlplat-'))
        self.addCleanup(shutil.rmtree, self.tmp, True)
        for patcher in (mock.patch.object(core, 'LANG', 'en'), mock.patch.object(core, 'LOGS_DIR', self.tmp / 'logs')):
            patcher.start()
            self.addCleanup(patcher.stop)

    def ctx(self, name=RTX, vendor=0x10de, **settings):
        return health.Context(core, {'game_dir': '', **settings}, {}, 'web', probe(name, vendor))

    def test_native_nvidia_is_experimental_and_nvk_is_warned(self):
        with mock.patch.object(plat, 'native_linux', return_value=True):
            result = health.check_linux_gpu(self.ctx())
            self.assertEqual(result.status, 'warn')
            self.assertIn('experimental', result.detail)
            self.assertIn('Proton', result.fix)
            nvk = health.check_linux_gpu(self.ctx('NVIDIA GeForce RTX 4090 (NVK AD102)'))
            self.assertIn('NVK', nvk.detail)
            self.assertIsNone(health.check_linux_gpu(self.ctx(RADEON, 0x1002)))
        with mock.patch.object(plat, 'native_linux', return_value=False):
            self.assertIsNone(health.check_linux_gpu(self.ctx()))
        self.assertIn(health.check_linux_gpu, health.CHECKS)
        self.assertNotIn(health.check_linux_gpu, health.PROBLEM_CHECKS)

    def write_log(self, text):
        folder = self.tmp / 'logs' / '2026-12-25_20-00-00'
        folder.mkdir(parents=True)
        (folder / 'game.log').write_text(text, encoding='utf-8')

    def test_proton_hint_when_ngx_did_not_start(self):
        self.write_log('GPU: ready\nDLSS: unavailable (NVIDIA NGX initialization failed (update the GPU driver))\n')
        with mock.patch.object(plat, 'under_wine', return_value=True):
            result = health.check_proton_dlss(self.ctx(res_method='dlss'))
            self.assertEqual(result.status, 'warn')
            self.assertIn('PROTON_ENABLE_NVAPI=1', result.fix)
            self.assertIn('NVIDIA NGX initialization failed (update the GPU driver)', result.detail)
            self.assertIsNone(health.check_proton_dlss(self.ctx(res_method='upscale')))
        with mock.patch.object(plat, 'under_wine', return_value=False):
            self.assertIsNone(health.check_proton_dlss(self.ctx(res_method='dlss')))
        self.assertIn(health.check_proton_dlss, health.CHECKS)

    def test_no_hint_when_dlss_started_or_no_log(self):
        with mock.patch.object(plat, 'under_wine', return_value=True):
            self.assertIsNone(health.check_proton_dlss(self.ctx(frame_gen='dlss')))
            self.write_log('DLSS: ready, Super Resolution\n')
            self.assertIsNone(health.check_proton_dlss(self.ctx(frame_gen='dlss')))


if __name__ == '__main__':
    unittest.main()
