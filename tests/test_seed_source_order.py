# SPDX-License-Identifier: GPL-2.0-or-later
"""The order of the seed's steps that no other test can see (vk_warmup.cpp needs a GPU to run).

A top-up gives a variant of the list a new number when the cache holds another variant at the
list's number. That number must be above every number the program has in the cache, or the list's
variant overwrites one of the player's. Two things make it so, and both are pinned here:
PipelineCache::CheckCacheProfile() fills next_permutation from the shader files on disk and runs
before the seed reads the list, and the top-up raises it by the metas it has read itself.
"""
import re
import unittest

from paths import ROOT

VULKAN = ROOT / 'gpu' / 'shadps4' / 'video_core' / 'renderer_vulkan'


def function_body(text, signature):
    start = text.index(signature)
    return text[start:text.index('\n}', start)]


class SeedOrderTests(unittest.TestCase):
    def setUp(self):
        self.seed = function_body((VULKAN / 'vk_warmup.cpp').read_text(encoding='utf-8'),
                                  'bool PipelineCache::RunShaderWarmup(')

    def test_the_seed_is_found(self):
        self.assertGreater(len(self.seed), 5000)
        self.assertIn('Warmup::TopUpNumbers', self.seed)

    def test_the_cache_is_opened_once_before_the_top_up_reads_or_numbers_anything(self):
        self.assertEqual(self.seed.count('CheckCacheProfile();'), 1)
        opened = self.seed.index('CheckCacheProfile();')
        for step in ('cached = CachedSpecs(', 'numbers.emplace(', '->Place(', 'BuildAll('):
            self.assertIn(step, self.seed)
            self.assertLess(opened, self.seed.index(step), step)

    def test_a_fresh_number_is_taken_from_the_cache_s_next_free_number(self):
        place = re.search(r'auto& next = next_permutation\[v\.pgm_hash\];(.*?)->Place\((.*?)\)\s*\.perm;',
                          self.seed, re.S)
        self.assertIsNotNone(place)
        # Raised by the metas the top-up read, then handed to Place as its last argument.
        self.assertIn('cached.next.find(v.pgm_hash)', place.group(1))
        self.assertIn('next = std::max<size_t>(next, own->second);', place.group(1))
        self.assertTrue(place.group(2).rstrip().endswith('next'), place.group(2))

    def test_check_cache_profile_takes_the_numbers_from_the_shader_files(self):
        text = (VULKAN / 'vk_pipeline_serialization.cpp').read_text(encoding='utf-8')
        body = function_body(text.replace('\r\n', '\n'), 'bool PipelineCache::CheckCacheProfile() {')
        names = body.index('ForEachBlobName(')
        self.assertIn('Storage::BlobType::ShaderBinary', body[names:names + 120])
        self.assertRegex(body[names:], r'auto& next = next_permutation\[parsed\.hash\];\s*'
                                       r'next = std::max<size_t>\(next, parsed\.index \+ 1\);')


if __name__ == '__main__':
    unittest.main()
