# SPDX-License-Identifier: GPL-2.0-or-later
"""The 4K light tile fix (GOW3_LIGHT_TILE_FIX, ir/passes/light_tile_bounds_pass.cpp) changes one shader,
the light classification ps ddeea567. Its variants in a cache of OWL 1.4.0 (or of a start with the switch
in the other position) are rebuilt by the shader warm-up, at their own numbers, before the pipeline
preload: the first level then has no compile wait for it (1.4.1 candidate: one wait of 242 ms on an
RTX 4090, the first start after the update). Needs neither the game nor a GPU.
"""
from paths import ROOT
import re
import unittest

VK = ROOT / 'gpu/shadps4/video_core/renderer_vulkan'


def read(path):
    return path.read_text(encoding='utf-8')


def function_body(text, signature):
    start = text.index(signature)
    open_at = text.index('{', start)
    depth = 0
    for i in range(open_at, len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[open_at:i + 1]
    raise AssertionError('unbalanced ' + signature)


class RefreshTests(unittest.TestCase):
    def setUp(self):
        self.warm = read(VK / 'vk_warmup.cpp')
        self.run = function_body(self.warm, 'bool PipelineCache::RunShaderWarmup(')
        self.refresh = function_body(self.warm, 'u32 RefreshLightTileVariants(')

    def test_runs_after_the_profile_check_and_before_the_seed(self):
        run = self.run
        call = run.index('RefreshLightTileVariants(shipped, profile, folder, light->second, progress);')
        # next_permutation is filled by CheckCacheProfile (a cache of another GPU is cleared there)
        self.assertLess(run.index('CheckCacheProfile();'), call)
        self.assertLess(run.index('LoadShipped(shipped)'), call)
        # every way out of the seed comes after it: "seeded already", "not empty", GOW3_WARMUP_SEED=0
        for later in ('if (verify) {', 'if (!seed) {', 'this cache was seeded already',
                      'the cache is not empty, nothing seeded'):
            self.assertLess(call, run.index(later), later)
        self.assertIn('next_permutation.find(Shader::Optimization::LightTile::ClassifyShaderHash)', run)

    def test_the_warmup_comes_before_the_pipeline_preload(self):
        presenter = read(VK / 'vk_presenter.cpp')
        self.assertLess(presenter.index('RunShaderWarmup(loading)'),
                        presenter.index('Pipeline startup: precompiling the cached pipelines before the game'))

    def test_rebuilds_in_place(self):
        r = self.refresh
        # the variant keeps its number, so the pipeline records that name its stage hash stay valid
        self.assertIn('.perm = u32(perm),', r)
        self.assertIn('RegisterShaderBinary(std::move(rebuilt.output.spv), v.pgm_hash, v.perm);', r)
        self.assertIn('HashCombine(v.pgm_hash, u64(v.perm)), v.perm);', r)
        self.assertIn('perm_idx != perm', r)
        # only stale ones, never a second number for a variant this position already holds
        self.assertIn('if (!other) {', r)
        self.assertIn('std::erase_if(stale,', r)
        self.assertIn('if (stale.empty()) {\n        return 0;', r)
        # its own CrashGuard, the game code of that one shader only
        self.assertIn('CrashGuard guard{folder};', r)
        self.assertIn('LoadCode(shipped.index, WantedCode(stale), files, progress)', r)
        self.assertIn('db.Flush();', r)

    def test_reads_both_positions_of_that_shader_only(self):
        ser = read(VK / 'vk_pipeline_serialization.cpp')
        body = function_body(ser, 'bool ReadLightTileMeta(')
        self.assertIn('MetaBinaryVersion(cache_version, false, true)', body)
        self.assertIn('binary_version != cache_version', body)
        self.assertIn('IsClassifyShader(info.pgm_hash)', body)
        self.assertIn('other = written_fixed != Shader::Toggles::LightTileBoundsFix();', body)
        # the same layout RegisterShaderMeta writes: versions, perm hash, perm index, spec, info
        order = [body.index(s) for s in ('meta.Read(meta_version)', 'meta.Read(binary_version)',
                                         'meta.Read(perm_hash_ar)', 'meta.Read(perm_idx)',
                                         'spec.Deserialize(ar)', 'info.Deserialize(ar)')]
        self.assertEqual(order, sorted(order))
        write = function_body(ser, 'void RegisterShaderMeta(')
        worder = [write.index(s) for s in ('meta.Write(Serialization::ShaderMetaVersion)',
                                           'meta.Write(ShaderBinaryNames::MetaBinaryVersion(',
                                           'meta.Write(perm_hash)', 'meta.Write(perm_idx)',
                                           'spec.Serialize(ar)', 'info.Serialize(ar)')]
        self.assertEqual(worder, sorted(worder))

    def test_one_shader_hash(self):
        header = read(ROOT / 'gpu/shadps4/shader_recompiler/ir/passes/light_tile_bounds.h')
        self.assertIn('inline constexpr std::uint64_t ClassifyShaderHash = 0xddeea567ull;', header)
        self.assertIn('return pgm_hash == ClassifyShaderHash;', header)
        self.assertEqual(len(re.findall(r'0xddeea567', self.warm)), 0)


if __name__ == '__main__':
    unittest.main()
