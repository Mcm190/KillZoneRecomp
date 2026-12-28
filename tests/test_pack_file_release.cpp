// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: a texture pack file's bytes go back to the system after its upload (texture_pack_file.h).
// Block b30 (owl-1.4, Best pack, 4K, RTX 4090): private commit 24-29 GB, free RAM down to 4.4 GB,
// because `file = {}` kept every loaded texture's file in RAM. No GPU.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "video_core/renderer_vulkan/texture_pack_file.h"

using u8 = std::uint8_t;
constexpr std::size_t MiB = std::size_t(1) << 20;

struct Entry {
    std::vector<u8> file;
};

static std::size_t Held(const std::vector<std::unique_ptr<Entry>>& entries) {
    std::size_t bytes = 0;
    for (const auto& entry : entries) {
        bytes += entry->file.capacity();
    }
    return bytes;
}

int main() {
    // What the code did: the bytes are cleared, the memory stays.
    {
        std::vector<u8> file(21 * MiB);
        file = {};
        assert(file.empty());
        assert(file.capacity() >= 21 * MiB);
    }
    // The helper gives the memory back.
    {
        std::vector<u8> file(21 * MiB);
        Vulkan::TexturePackFile::Release(file);
        assert(file.empty());
        assert(file.capacity() == 0);
        Vulkan::TexturePackFile::Release(file); // twice is harmless
        assert(file.capacity() == 0);
    }
    // The pack's life: 400 textures of 21 MiB (a 4096x4096 BC7 with its mips) read, uploaded and
    // kept in the entry map. Before: 8.2 GiB held after the uploads; after: nothing.
    for (const bool fixed : {false, true}) {
        std::vector<std::unique_ptr<Entry>> entries;
        for (int i = 0; i < 400; ++i) {
            auto& entry = *entries.emplace_back(std::make_unique<Entry>());
            entry.file.resize(21 * MiB); // the worker's read; never touched, so not in RAM here
            if (fixed) {
                Vulkan::TexturePackFile::Release(entry.file);
            } else {
                entry.file = {};
            }
        }
        const std::size_t held = Held(entries);
        std::printf("%s: %zu MiB held after 400 uploads\n", fixed ? "released" : "file = {}",
                    held / MiB);
        assert(fixed ? held == 0 : held == 400 * 21 * MiB);
    }
    // A reload after an eviction reads into an empty vector again.
    {
        std::vector<u8> file(5 * MiB, 1);
        Vulkan::TexturePackFile::Release(file);
        file.resize(5 * MiB);
        assert(file.size() == 5 * MiB && file[0] == 0);
    }
    std::printf("pack-file-release-test: OK\n");
    return 0;
}
