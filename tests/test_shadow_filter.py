# SPDX-License-Identifier: GPL-2.0-or-later
"""Softer shadow edges (setting soft_shadows, env GOW3_SOFT_SHADOWS): 7x7 instead of 5x5 PCF for
cascade 0 of the sun shadow resolve (shader_recompiler/ir/passes/shadow_filter_pass.cpp).

Needs neither the game nor a GPU, except the last class, which rebuilds the two shaders from a game
folder when GOW3_TEST_SHIP, GOW3_TEST_GAME and a built warmup-build-test are given:

  GOW3_TEST_BUILD_TEST=out/gpu/warmup-build-test.exe GOW3_TEST_SHIP=<ship folder> \
  GOW3_TEST_GAME=<game folder> python3 -m unittest tests/test_shadow_filter.py
"""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402

TAPS = ROOT / 'gpu/shadps4/shader_recompiler/ir/passes/shadow_filter_taps.h'
TOGGLES = ROOT / 'gpu/shadps4/shader_recompiler/recompiler_toggles.h'


def kernels():
    """(offsets, scale) of Original() and Wide(), read from the C++ header the pass uses."""
    text = TAPS.read_text(encoding='utf-8')
    found = {}
    for name in ('Original', 'Wide', 'OriginalNear', 'OriginalFar'):
        m = re.search(r'constexpr Kernel %s\(\) \{\s*return Kernel\{\{([^}]*)\}, (\d+), ([^}]+)\};' % name, text)
        offsets = [int(x) for x in m.group(1).split(',')]
        n = int(m.group(2))
        scale = eval(m.group(3).strip().replace('f', ''))
        found[name] = (offsets[:n], scale)
    return found


def recipe(offsets, gather, fx, fy):
    """What the pass emits: gathers at the offsets, first texel of the kernel weighted 1 - f, last f."""
    first, last = offsets[0] - 1, offsets[-1]

    def w(column, f):
        return (1 - f) if column == first else f if column == last else 1.0

    total = 0.0
    for oy in offsets:
        for ox in offsets:
            g = gather(ox, oy)  # Vulkan order: (left, j1), (right, j1), (right, j0), (left, j0)
            at = [(ox - 1, oy), (ox, oy), (ox, oy - 1), (ox - 1, oy - 1)]
            for c, (x, y) in enumerate(at):
                total += g[c] * w(x, fx) * w(y, fy)
    return total


def box(width, texel, fx, fy):
    """Brute force: the share of every texel [i, i+1] inside a width x width box centred on the sample
    (the sample sits at t + f - 0.5 in texel units; t is the integer the shader gathers at)."""
    lo, hi = -(width + 1) / 2, (width - 1) / 2
    total = 0.0
    for j in range(-6, 6):
        for i in range(-6, 6):
            cover_x = max(0.0, min(i + 1, hi + fx) - max(i, lo + fx))
            cover_y = max(0.0, min(j + 1, hi + fy) - max(j, lo + fy))
            total += texel(i, j) * cover_x * cover_y
    return total


class Kernels(unittest.TestCase):
    def test_header_values(self):
        k = kernels()
        self.assertEqual(k['Original'][0], [-2, 0, 2])
        self.assertAlmostEqual(k['Original'][1], 0.04)  # 0x3d23d70a, the constant of the game's shader
        self.assertEqual(k['Wide'][0], [-3, -1, 1, 3])
        self.assertAlmostEqual(k['Wide'][1], 1 / 49)
        # Cascades 1 and 4: the game's 3x3 (2x2 gathers at -1, 1, 1/9 = 0x3de38e39) widened to the 5x5
        self.assertEqual(k['OriginalNear'][0], [-1, 1])
        self.assertAlmostEqual(k['OriginalNear'][1], 1 / 9)
        self.assertEqual(k['OriginalFar'], ([0], 1.0))  # cascades 2 and 3: one bilinear compare
        self.assertRegex(TAPS.read_text(encoding='utf-8'), r'WideFar\(\) \{\s*return OriginalNear\(\);')
        self.assertRegex(TAPS.read_text(encoding='utf-8'),
                         r'WideNear\(\) \{\s*return Original\(\);')

    def test_recipes_are_box_filters(self):
        k = kernels()
        rng = random.Random(14)
        for name, width in (('Original', 5), ('Wide', 7), ('OriginalNear', 3), ('OriginalFar', 1)):
            offsets, scale = k[name]
            self.assertAlmostEqual(scale * width * width, 1.0, places=6)
            for _ in range(100):
                grid = {(i, j): float(rng.random() < 0.5) for i in range(-8, 8) for j in range(-8, 8)}

                def texel(i, j):
                    return grid[(i, j)]

                def gather(ox, oy):
                    return [texel(ox - 1, oy), texel(ox, oy), texel(ox, oy - 1), texel(ox - 1, oy - 1)]

                fx, fy = rng.random(), rng.random()
                self.assertAlmostEqual(recipe(offsets, gather, fx, fy), box(width, texel, fx, fy), places=9)

    def test_lit_stays_lit(self):
        for name in ('Original', 'Wide'):
            offsets, scale = kernels()[name]
            lit = recipe(offsets, lambda ox, oy: [1.0] * 4, 0.37, 0.81) * scale
            self.assertAlmostEqual(lit, 1.0, places=6)

    def test_wider_is_softer(self):
        """A shadow edge (texels left of x=0 shadowed): the 7x7 ramp is wider than the 5x5 one."""
        k = kernels()

        def width_of_ramp(name, size):
            offsets, scale = k[name]
            values = []
            for step in range(-80, 81):
                s = step / 10.0  # edge position in texels
                t = int(s // 1)
                f = s - t

                def texel(i, j):
                    return 1.0 if i + t >= 0 else 0.0

                def gather(ox, oy):
                    return [texel(ox - 1, oy), texel(ox, oy), texel(ox, oy - 1), texel(ox - 1, oy - 1)]

                values.append(recipe(offsets, gather, f, 0.5) * scale)
            inside = [v for v in values if 0.001 < v < 0.999]
            return len(inside) / 10.0

        self.assertAlmostEqual(width_of_ramp('Original', 5), 5.0, delta=0.2)
        self.assertAlmostEqual(width_of_ramp('Wide', 7), 7.0, delta=0.2)


class Wiring(unittest.TestCase):
    def test_default_is_off(self):
        text = TOGGLES.read_text(encoding='utf-8')
        m = re.search(r'inline bool SoftShadowEdges\(\) \{\s*static const bool enabled = Detail::EnvFlag\("GOW3_SOFT_SHADOWS", '
                      r'\[\] \{ return false; \}\);', text)
        self.assertTrue(m, 'GOW3_SOFT_SHADOWS must default to off')
        self.assertEqual(core.GRAPHICS_DEFAULTS['soft_shadows'], '0')

    def test_cache_key_has_the_variant(self):
        text = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_pipeline_serialization.cpp').read_text(encoding='utf-8')
        self.assertIn('SoftShadowVariant(pgm_hash) ? "s" : ""', text)
        warm = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_warmup.cpp').read_text(encoding='utf-8')
        self.assertEqual(warm.count('ShaderBinaryName('), 2)
        self.assertNotIn('"{:#018x}_{}"', warm)

    def test_setting_stays_out_of_the_cache_version(self):
        # SOFTSHADOW-CACHE-14.md: with the switch in the version of the whole cache, turning it on or
        # off recompiled every shader (and skipped the warm-up). Only its two shaders' metas carry it.
        toggles = TOGGLES.read_text(encoding='utf-8')
        m = re.search(r'inline std::uint32_t ShaderBinarySalt\(\) \{(.*?)\n\}', toggles, re.S)
        self.assertTrue(m)
        self.assertNotIn('SoftShadowEdges()', m.group(1))
        self.assertIn('ReadFirstLaneAll(), false);', m.group(1))
        ser = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_pipeline_serialization.cpp').read_text(encoding='utf-8')
        self.assertIn('meta.Write(ShaderBinaryNames::MetaBinaryVersion(CurrentShaderBinaryVersion(),', ser)
        # write, early check (plain, soft shadow and light tile metas), exact check (LIGHT-TILE-4K-141.md:
        # the light tile classification shader's meta carries its own bit the same way) and the reader
        # of either light tile position (ReadLightTileMeta, for the warm-up's in-place rebuild)
        self.assertEqual(ser.count('ShaderBinaryNames::MetaBinaryVersion('), 5)
        self.assertIn('LightTileVariant(info.pgm_hash)));', ser)
        self.assertNotIn('LightTileBoundsFix()', m.group(1))
        self.assertIn('ShaderBinaryNames::Parse(name, parsed)', ser)
        self.assertNotIn('binary_version != CurrentShaderBinaryVersion()', ser)
        names = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_shader_binary_name.h').read_text(encoding='utf-8')
        self.assertIn("index_text.back() == 's'", names)
        warm = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_warmup.cpp').read_text(encoding='utf-8')
        self.assertIn('.spv_hash = SoftShadowVariant(info.pgm_hash)', warm)

    def test_other_setting_records_are_kept(self):
        # SOFTSHADOW-CACHE-14.md (fix1 run): the precompile removed every record it could not preload,
        # so the plain shadow pipelines went while the switch was on and were compiled again after it.
        ser = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_pipeline_serialization.cpp').read_text(encoding='utf-8')
        load = ser[ser.index('bool LoadShaderMeta('):ser.index('// Motion vertex shaders embed')]
        self.assertIn('IsSoftShadowShader(info.pgm_hash)', load)
        self.assertIn('g_meta_other_soft_setting = true;', load)
        visit = ser[ser.index('const auto visit = [&]'):ser.index('std::unordered_set<std::string> visited;')]
        self.assertIn('g_meta_other_soft_setting = false;', visit)
        self.assertLess(visit.index('g_meta_other_soft_setting = false;'), visit.index('LoadGraphicsPipeline(ar)'))
        self.assertLess(visit.index('} else if (g_meta_other_soft_setting) {'), visit.index('stale.emplace_back(name);'))

    def test_launcher_and_game_settings(self):
        with tempfile.TemporaryDirectory() as folder:
            ini = Path(folder) / 'settings.ini'
            for written, expected in (('maybe', '0'), ('1', '1'), ('0', '0')):
                ini.write_text('soft_shadows=%s\n' % written, encoding='utf-8')
                with mock.patch.object(core, 'SETTINGS_FILE', ini):
                    self.assertEqual(core.load_graphics()['soft_shadows'], expected)
        for lang in ('en', 'es'):
            self.assertIn('soft_shadows', kzsf_web.WEB_TEXTS[lang])
            self.assertIn('soft_shadows_help', kzsf_web.WEB_TEXTS[lang])
        settings = (ROOT / 'gpu/shim/gow3_settings.cpp').read_text(encoding='utf-8')
        self.assertIn('{"GOW3_SOFT_SHADOWS", "soft_shadows"}', settings)
        self.assertIn('soft_shadows=%d', settings)
        overlay = (ROOT / 'gpu/shim/gow3_overlay.cpp').read_text(encoding='utf-8')
        self.assertIn('on_off("soft_shadows", "0"', overlay)


@unittest.skipUnless(os.environ.get('GOW3_TEST_BUILD_TEST') and os.environ.get('GOW3_TEST_SHIP') and
                     os.environ.get('GOW3_TEST_GAME'), 'needs warmup-build-test, a ship folder and a game folder')
class RebuiltShaders(unittest.TestCase):
    """The two shaders rebuilt from the game files with and without the setting: spirv-val passes and
    the nine gathers of cascade 0 give way to sixteen."""

    HASHES = ('566b9758', '14caf2b6')

    def build(self, soft):
        out = Path(tempfile.mkdtemp(prefix='softshadow'))
        self.addCleanup(shutil.rmtree, out, True)
        env = dict(os.environ, GOW3_SOFT_SHADOWS='1' if soft else '0')
        for h in self.HASHES:
            subprocess.run([os.environ['GOW3_TEST_BUILD_TEST'], os.environ['GOW3_TEST_SHIP'], os.environ['GOW3_TEST_GAME'],
                            '--only', h, '--dump', str(out / h)], env=env, capture_output=True, timeout=900)  # exit 1 when the SPIR-V differs from the list's hash: wanted
        return out

    @staticmethod
    def disassemble(path):
        val = shutil.which('spirv-val') or r'C:\msys64\clang64\bin\spirv-val.exe'
        dis = shutil.which('spirv-dis') or r'C:\msys64\clang64\bin\spirv-dis.exe'
        checked = subprocess.run([val, '--target-env', 'vulkan1.3', str(path)], capture_output=True, text=True)
        text = subprocess.run([dis, str(path)], capture_output=True, text=True).stdout
        return checked.returncode, checked.stdout + checked.stderr, text

    def test_gather_counts_and_validation(self):
        base, soft = self.build(False), self.build(True)
        for h in self.HASHES:
            before = sorted((base / h).glob('*.spv'))
            after = sorted((soft / h).glob('*.spv'))
            self.assertTrue(before and len(before) == len(after))
            for a, b in zip(before, after):
                code, message, text_a = self.disassemble(a)
                self.assertEqual(code, 0, message)
                code, message, text_b = self.disassemble(b)
                self.assertEqual(code, 0, message)
                # cascade 0: nine gathers give way to sixteen (+7); cascades 1 and 4: four to nine each (+5, +5);
                # cascades 2 and 3: one to four each (+3, +3) = +23 at best; a few old ones stay while a leftover
                # register still reads them (+26 seen); the loop must never emit more than 16 + 9 + 9 + 4 + 4
                more = text_b.count('OpImageDrefGather') - text_a.count('OpImageDrefGather')
                self.assertTrue(23 <= more <= 42, more)
                self.assertNotEqual(text_a, text_b)


if __name__ == '__main__':
    unittest.main()
