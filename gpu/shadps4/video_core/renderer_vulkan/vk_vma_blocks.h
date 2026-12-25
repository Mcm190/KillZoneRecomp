// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <cstdlib>

// gow3 (issue #18 follow-up): the size of the memory blocks VMA carves images and buffers from.
// VMA's default is 256 MiB (first blocks 32, 64, 128). In the 8 GB emulated runs the device blocks
// held 3.7-3.9 GB for 2.2 GB of live allocations: evicted textures leave holes, and one small
// long-lived allocation keeps a whole 256 MiB block (it is freed only when completely empty).
// Smaller blocks pin less, and anything over half a block gets a dedicated allocation of exactly
// its size, freed at once. Cards with room keep VMA's default.
namespace Vulkan::VmaBlocks {

inline constexpr uint64_t BIG_CARD_MB = 12000; ///< from this budget on: VMA's default (0)

/// Preferred block size in MiB, 0 = VMA's default. env: GOW3_VMA_BLOCK_MB (a number, 0 = default).
/// budget_mb: the device budget the game plans with (0 = unknown). Integrated GPUs share system
/// memory: default.
inline uint64_t PreferredMb(uint64_t budget_mb, bool integrated, const char* env) {
    if (env && env[0] != '\0') {
        return std::strtoull(env, nullptr, 10);
    }
    if (integrated || budget_mb == 0 || budget_mb >= BIG_CARD_MB) {
        return 0;
    }
    return budget_mb <= 4096 ? 32 : 64;
}

} // namespace Vulkan::VmaBlocks
