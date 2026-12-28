# SPDX-License-Identifier: GPL-2.0-or-later
"""The shader seed's one-time top-up (vk_warmup.cpp): what it reads of the cache.

Block b21 (LEVELSTART-14.md 4.13): a top-up on a cache of 10423 variants took 70 s, nearly all of it
opening every .meta twice and every .spv once. Needs neither the game nor a GPU; the size rule
itself (WholeBinary) is checked in tests/test_warmup_index.cpp.
"""
from paths import ROOT
import re
import unittest

RV = ROOT / 'gpu/shadps4/video_core/renderer_vulkan'


class TopUpReads(unittest.TestCase):
    def setUp(self):
        warm = (RV / 'vk_warmup.cpp').read_text(encoding='utf-8')
        self.warm = warm
        self.seed = warm[warm.index('bool PipelineCache::RunShaderWarmup('):]

    def test_shader_binaries_are_listed_not_read(self):
        # Two reads of a .spv stay: the check of a built shader against the cache's, and the path
        # after an interrupted seed. The top-up takes names and sizes from the folder.
        self.assertEqual(len(re.findall(r'db\.Load\(Storage::BlobType::ShaderBinary\b', self.warm)), 2)
        self.assertIn('db.ForEachBlobSize(Storage::BlobType::ShaderBinary', self.seed)
        self.assertIn('if (Warmup::WholeBinary(bytes)) {', self.seed)
        self.assertNotIn('db.ForEachBlobName(Storage::BlobType::ShaderBinary', self.seed)

    def test_a_meta_is_read_once(self):
        # CachedSpecs reads every .meta; the loop over the list reads one only after an interruption.
        self.assertEqual(self.seed.count('db.Load(Storage::BlobType::ShaderMeta'), 1)
        self.assertTrue(re.search(r'if \(interrupted\) \{\s*std::vector<u8> meta;', self.seed),
                        'the .meta read must be on the interrupted path only')

    def test_the_prefetch_starts_before_the_top_up_reads(self):
        self.assertLess(self.seed.index('db.StartPrefetch();'), self.seed.index('cached = CachedSpecs();'))

    def test_the_size_rule(self):
        files = (RV / 'vk_warmup_files.h').read_text(encoding='utf-8')
        self.assertIn('return bytes >= 5 * sizeof(u32) && bytes % sizeof(u32) == 0;', files)

    def test_storage_gives_sizes_for_both_layouts(self):
        text = (ROOT / 'gpu/shadps4/video_core/cache_storage.cpp').read_text(encoding='utf-8')
        body = text[text.index('void DataBase::ForEachBlobSize('):]
        body = body[:body.index('void DataBase::StartPrefetch()')]
        self.assertIn('m_uncomp_size', body)  # the zip archive
        self.assertIn('file_size(size_error)', body)  # plain files
        self.assertIn('size_error ? 0 :', body)  # unreadable counts as missing


if __name__ == '__main__':
    unittest.main()
