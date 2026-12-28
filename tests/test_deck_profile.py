"""The Steam Deck profile (packaging/deck/deck-profile.ini): values the launcher accepts, the frame rate and field
of view the 2026-12-27 Deck measurements settled (owl-tools/linux/DECK-SETTINGS-LADDER-1227.md), no claim that
fps_limit=-1 gives 40 FPS, and no shipped text that says the Deck loses its graphics chip with FSR 3.1 or that it
gets FSR 3.1 or frame generation."""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_fps  # noqa: E402
import kzsf_launcher as launcher  # noqa: E402

PROFILE = ROOT / 'packaging' / 'deck' / 'deck-profile.ini'
README = ROOT / 'packaging' / 'deck' / 'README-Deck.md'


def pairs():
    out = {}
    for line in PROFILE.read_text(encoding='utf-8').splitlines():
        line = line.strip()
        if line and not line.startswith(('#', ';')) and '=' in line:
            key, value = line.split('=', 1)
            out[key.strip()] = value.strip()
    return out


class DeckProfileTests(unittest.TestCase):
    def test_values_the_launcher_accepts(self):
        p = pairs()
        self.assertIn(p['render_resolution'], launcher.RENDER_RESOLUTIONS)
        self.assertIn(p['fps_limit'], launcher.FPS_LIMITS)
        self.assertIn(p['anisotropy'], launcher.ANISOTROPY)
        self.assertIn(p['lod_distance'], launcher.LOD_DISTANCES)
        self.assertIn(p['shadow_quality'], launcher.SHADOW_QUALITIES)

    def test_thirty_fps_and_the_games_own_field_of_view(self):
        p = pairs()
        self.assertEqual(p['fps_limit'], '30')  # 40 does not hold on the LCD (heavy scenes: 32 to 35 FPS unlimited)
        self.assertEqual(p['fov'], '100')       # Jan, 2026-12-27: never below 100; above it costs frames
        self.assertEqual(launcher.fov_percent(p['fov']), 100)

    def test_no_forty_through_the_display_rate(self):
        # gpu/shim/gow3gpu.cpp Gow3DisplayRefreshHz: the display rate is at least 60, so fps_limit=-1 is 60 on a
        # 40 Hz panel. The profile and the README must not send players there for 40 FPS.
        self.assertIn('40', kzsf_fps.BASE_FPS)
        shim = (ROOT / 'gpu' / 'shim' / 'gow3gpu.cpp').read_text(encoding='utf-8')
        self.assertIn('return std::max<u32>(rate, 60);', shim)
        for path in (PROFILE, README):
            text = ' '.join(path.read_text(encoding='utf-8').split())
            self.assertIsNone(re.search(r'40 Hz,? (and|then) (set )?(Graphics -> FPS limit to \*refresh\*|fps_limit=-1)', text), path.name)
            self.assertIn('base_fps', text, path.name)  # where a real 40 limit lives (kzsf_fps.BASE_FPS)

    SHIPPED = ('packaging/deck/kzsf.sh', 'packaging/deck/deck-profile.ini', 'packaging/deck/README-Deck.md',
               'packaging/deck/apply-profile.py', 'packaging/linux/kzsf-folder/kzsf.sh',
               'packaging/linux/kzsf-folder/README-Linux.md', 'packaging/linux/build-kzsf-folder.sh',
               'launcher/kzsf_launcher.py', 'launcher/kzsf_health.py', 'launcher/kzsf_linux_notes.py')

    def test_no_shipped_text_says_the_deck_loses_its_graphics_chip(self):
        # The device loss with FSR 3.1 is reported on Windows PCs with Radeon RX 6000 cards. On a Deck it was not
        # seen (one FSR 3.1 upscaling run, 2026-12-27): the profile keeps FSR 3.1 off as a precaution and because
        # it ran slower there.
        for rel in self.SHIPPED:
            text = ' '.join((ROOT / rel).read_text(encoding='utf-8').split())
            for wrong in (r'device-loss path', r'lose the GPU on its', r'RDNA 2 loses the GPU',
                          r'loses? the (GPU|graphics card|card) on (a|the) (Steam )?Deck'):
                self.assertIsNone(re.search(wrong, text), (rel, wrong))

    def test_the_profile_and_the_linux_texts_keep_fsr_3_1_and_frame_generation_off_on_a_deck(self):
        import json
        shipped = json.loads((ROOT / 'packaging' / 'deck' / 'deck-launcher.json').read_text(encoding='utf-8'))
        self.assertEqual((shipped['frame_gen'], shipped['upscale_quality']), ('off', 'native'))
        p = pairs()
        self.assertEqual((p['render_resolution'], p['fsr1']), ('720p', '1'))
        self.assertEqual(launcher.fsr3_in_use(shipped, p), (False, False))
        linux_readme = (ROOT / 'packaging' / 'linux' / 'kzsf-folder' / 'README-Linux.md').read_text(encoding='utf-8')
        self.assertIn('On a Steam Deck, FSR 3.1 and frame generation stay off', linux_readme)
        deck_readme = ' '.join(README.read_text(encoding='utf-8').split())
        self.assertIn('Frame generation is off and stays off for now', deck_readme)
        # No shipped text offers either of them to a Deck.
        for rel in self.SHIPPED:
            text = ' '.join((ROOT / rel).read_text(encoding='utf-8').split())
            self.assertIsNone(re.search(r'(?i)deck[^.]{0,60}\b(gets|has|uses|supports|runs)\b[^.]{0,40}'
                                        r'(FSR 3\.1|frame generation)', text), rel)


if __name__ == '__main__':
    unittest.main()
