# SPDX-License-Identifier: GPL-2.0-or-later
"""The texture pack gives a file's bytes back after its upload (vk_texture_pack.cpp).

`entry.file = {}` is vector::operator=(initializer_list): the bytes are cleared, the memory stays.
Every pack texture loaded kept its file in RAM for the session (block b30: Best pack, 4K, 24-29 GB of
private commit). The helper itself is tested in tests/test_pack_file_release.cpp.
"""
from paths import ROOT
import re
import unittest

RV = ROOT / 'gpu/shadps4/video_core/renderer_vulkan'


class PackFileBytes(unittest.TestCase):
    def setUp(self):
        self.pack = (RV / 'vk_texture_pack.cpp').read_text(encoding='utf-8')

    def test_no_vector_is_cleared_with_braces(self):
        self.assertIsNone(re.search(r'\bfile\s*=\s*\{\s*\}', self.pack))

    def test_every_path_after_a_read_releases(self):
        upload = self.pack[self.pack.index('void TexturePack::Upload('):self.pack.index('void TexturePack::Dump(')]
        # cannot load, put off for room, uploaded
        self.assertEqual(upload.count('TexturePackFile::Release(entry.file);'), 3)
        tick = self.pack[self.pack.index('void TexturePack::Tick('):self.pack.index('void TexturePack::Evict(')]
        self.assertIn('TexturePackFile::Release(done.front()->file);', tick)

    def test_the_helper_swaps_with_an_empty_vector(self):
        helper = (RV / 'texture_pack_file.h').read_text(encoding='utf-8')
        self.assertIn('std::vector<T>{}.swap(bytes);', helper)


if __name__ == '__main__':
    unittest.main()
