# SPDX-License-Identifier: GPL-2.0-or-later
"""The texture pack's suggested preset off Windows (Linux, Steam Deck): no registry, the card's memory from
the launcher's Vulkan probe. The launcher page (kzsf_web._texpack_row) asks for it on every page build."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import subprocess
import sys
import unittest
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_texpack  # noqa: E402


class TexpackLinuxTests(unittest.TestCase):
    def setUp(self):
        kzsf_texpack.suggested_preset.cache_clear()
        self.addCleanup(kzsf_texpack.suggested_preset.cache_clear)

    def suggest(self, platform, card):
        core = SimpleNamespace(graphics_card=lambda: card)
        with mock.patch.object(kzsf_texpack.subprocess, 'run', side_effect=FileNotFoundError('nvidia-smi')), \
                mock.patch.object(kzsf_texpack.sys, 'platform', platform), \
                mock.patch.dict(sys.modules, {'kzsf_launcher': core}), \
                mock.patch.object(kzsf_texpack, '_vram_from_registry', side_effect=AssertionError('registry')) as reg:
            if platform == 'win32':
                reg.side_effect = None
                reg.return_value = 4096
            return kzsf_texpack.suggested_preset(), reg.called

    def test_linux_uses_the_vulkan_card_and_never_the_registry(self):
        for card, preset in ((('AMD Radeon RX 9070 XT (RADV GFX1201)', 16304), 'best'),
                             (('AMD Radeon RX 7600 (RADV NAVI33)', 8176), 'balanced'),
                             (('AMD Custom GPU 0405 (RADV VANGOGH)', 4096), 'quick'),
                             (('', 0), 'balanced')):
            kzsf_texpack.suggested_preset.cache_clear()
            self.assertEqual(self.suggest('linux', card), (preset, False), card)

    def test_linux_without_the_launcher_loaded_is_unknown(self):
        with mock.patch.object(kzsf_texpack.subprocess, 'run', side_effect=FileNotFoundError('nvidia-smi')), \
                mock.patch.object(kzsf_texpack.sys, 'platform', 'linux'), \
                mock.patch.dict(sys.modules, {'kzsf_launcher': None}):
            self.assertEqual(kzsf_texpack.suggested_preset(), 'balanced')

    def test_windows_still_reads_the_registry(self):
        self.assertEqual(self.suggest('win32', ('ignored', 99999)), ('quick', True))

    def test_nvidia_smi_wins_where_it_answers(self):
        done = subprocess.CompletedProcess([], 0, stdout='24564\n')
        with mock.patch.object(kzsf_texpack.subprocess, 'run', return_value=done), \
                mock.patch.object(kzsf_texpack.sys, 'platform', 'linux'):
            self.assertEqual(kzsf_texpack.suggested_preset(), 'best')


if __name__ == '__main__':
    unittest.main()
