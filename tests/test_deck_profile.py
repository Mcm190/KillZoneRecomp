"""The Steam Deck profile (packaging/deck/deck-profile.ini): values the launcher accepts, the frame rate and field
of view the 2026-12-27 Deck measurements settled (owl-tools/linux/DECK-SETTINGS-LADDER-1227.md), and no claim that
fps_limit=-1 gives 40 FPS."""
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


if __name__ == '__main__':
    unittest.main()
