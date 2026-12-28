// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>

// gow3 (issue #5, low RAM): what the host side of the renderer may do while Windows has little
// free commit (RAM + page file). The guest memory alone takes 4.8-5.6 GiB of it; the staging rings
// grew by 16 MiB blocks (1.9 GiB in the level load of chapter 2) while the GPU still held the
// others. Below the threshold the rings stop growing (they wait for the oldest block) and give
// idle blocks back sooner. PCs with room never see a difference.
namespace Vulkan::HostMemory {

inline constexpr uint64_t MiB = UINT64_C(1) << 20;
inline constexpr uint64_t DEFAULT_LOW_MB = 2048;
inline constexpr uint64_t UNKNOWN = UINT64_MAX;

/// Free commit in bytes (Windows: RAM + page file not yet charged; Linux: MemAvailable + SwapFree);
/// UNKNOWN when the system does not say. On Windows never more than a job leaves this process
/// (vk_job_memory.h: JobCommitRoomBytes).
uint64_t FreeCommitBytes();

/// Free physical RAM in bytes (Windows: available = free + standby; Linux: MemAvailable); UNKNOWN when not said.
uint64_t FreeRamBytes();

/// RAM left free for the game (and the texture pack, which stops loading under 2.5 GB and resumes at
/// 3.5 GB) while the loading screen fills the host staging ring with zeroed pages.
inline constexpr uint64_t PREWARM_RAM_KEEP_MB = 3584;
/// What the host prewarm may fill to, from the free RAM: the full target when the PC has the room (a
/// 32 GB PC), less on a PC with little RAM (a 16 GB one), nothing under MIN_PREWARM_MB. The ring only
/// saves allocation stalls during the load: a smaller one costs a little load time, never a pixel.
inline constexpr uint64_t MIN_PREWARM_MB = 256;
constexpr uint64_t PrewarmHostBytes(uint64_t target_bytes, uint64_t free_ram_bytes) {
    if (free_ram_bytes == UINT64_MAX) {
        return target_bytes; // unknown: as before
    }
    const uint64_t keep = PREWARM_RAM_KEEP_MB * MiB;
    const uint64_t room = free_ram_bytes > keep ? free_ram_bytes - keep : 0;
    const uint64_t bytes = room < target_bytes ? room : target_bytes;
    return bytes < MIN_PREWARM_MB * MiB ? 0 : bytes;
}

/// GOW3_HOST_LOW_MB: low when the free commit is under this many MiB. 0 never; unset 2048.
/// A large value (100000) makes the low-memory paths run on any PC, for testing.
uint64_t LowThresholdMb(const char* env);

constexpr bool IsLow(uint64_t free_commit_bytes, uint64_t threshold_mb) {
    return threshold_mb != 0 && free_commit_bytes != UNKNOWN && free_commit_bytes < threshold_mb * MiB;
}

/// Blocks a ring keeps beyond their idle time, and the idle time, while memory is low.
constexpr uint64_t KeepBlocks(bool low, uint64_t normal) {
    return low ? std::min<uint64_t>(normal, 4) : normal;
}
constexpr uint64_t IdleFrames(bool low, uint64_t normal) {
    return low ? std::min<uint64_t>(normal, 120) : normal;
}

} // namespace Vulkan::HostMemory
