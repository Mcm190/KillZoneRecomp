// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include "video_core/renderer_vulkan/vk_host_memory.h"

// gow3 (issue #18): how much of the device-local staging ring the loading screen may fill. Until
// 1.3 it was 2048 MiB on every card; on an 8 GB card that is a quarter of the memory, held while
// the level it was filled for loads its textures, and the texture cache cannot evict it. The
// reporter's log: ring 1984 MiB, budget 5873 MiB, then the arena allocation failed.
namespace Vulkan::StagingPrewarm {

inline constexpr uint64_t BIG_CARD_MB = 12000; ///< from here the requested size is used as before
inline constexpr uint64_t MIN_MB = 128;

// gow3 (RAM5): video memory is commit too. On NVIDIA (Windows) every MiB of device-local memory
// is a MiB of the process's private commit, never touched (pipeline-binary-cache-test
// --device-memory: 1024 MiB of video memory = +1026 MiB private, +0 working set). The 2048 MiB
// device ring was a 2 GiB step of commit while a level loads: with 9 GiB of commit free at the
// start (a 16 GB PC) the game went down to 0.4 GiB free in that step and Windows had to grow the
// page file by 4 GiB (owl-tools/research/RAM5-14.md). COMMIT_ROOM_MB is what the game still takes
// after the renderer starts: guest memory, the level's video memory and its own heaps (11.4 GiB
// in chapter 2 at 1080p with the ring at 128 MiB) and what the shader warm-up may keep
// (Warmup::KeepBudgetMiB). The ring gets what the free commit has beyond it, never under MIN_MB.
// The ring only saves allocation stalls while a level loads: a smaller one can cost a little
// load time, never a pixel (vk_host_memory.h says the same of the host ring). What it costs in
// load time was not measured: the test script's clock is too coarse for that.
inline constexpr uint64_t COMMIT_ROOM_MB = 12800;
inline constexpr uint64_t COMMIT_UNKNOWN = UINT64_MAX;
/// With less free commit than COMMIT_ROOM_MB the ring also stops growing here while a level loads
/// and recycles its blocks (DeviceCapMb): measured, the peak of the load was 630 MiB lower and
/// Windows grew the page file by 2.1 GiB instead of 3.1.
inline constexpr uint64_t LOW_COMMIT_CAP_MB = 512;

/// What is left of a ring of `mb` MiB when `free_commit_mb` MiB of commit are free at the start.
constexpr uint64_t ForCommit(uint64_t mb, uint64_t free_commit_mb) {
    if (free_commit_mb == COMMIT_UNKNOWN || free_commit_mb >= COMMIT_ROOM_MB + mb) {
        return mb;
    }
    const uint64_t room = free_commit_mb > COMMIT_ROOM_MB ? free_commit_mb - COMMIT_ROOM_MB : 0;
    return std::min(mb, std::max<uint64_t>(MIN_MB, room));
}

/// The system's free commit in MiB now (Windows; elsewhere unknown: the rule was measured there).
inline uint64_t FreeCommitMbNow() {
#ifdef _WIN32
    const uint64_t bytes = HostMemory::FreeCommitBytes();
    return bytes == HostMemory::UNKNOWN ? COMMIT_UNKNOWN : bytes >> 20;
#else
    return COMMIT_UNKNOWN;
#endif
}

/// Device ring prewarm in MiB. requested_mb: what the ring would fill to (2048, or
/// GOW3_STAGING_PREWARM_MB). budget_mb: the device-local budget the driver reports.
/// override_env: GOW3_STAGING_DEVICE_PREWARM_MB (a number in MiB, 0 = no device prewarm, wins over
/// everything); nullptr / empty = the rule. Under BIG_CARD_MB the ring gets 1/16 of the budget
/// (8144 -> 509 MiB, 6365 -> 397), never under 128 MiB and never above requested_mb.
/// free_commit_mb: the system's free commit when the renderer starts (ForCommit); the caller in
/// the staging pool leaves it out and gets what the system says now.
inline uint64_t DeviceMb(uint64_t requested_mb, uint64_t budget_mb, const char* override_env,
                         uint64_t free_commit_mb = FreeCommitMbNow()) {
    if (override_env && override_env[0] != '\0') {
        return std::strtoull(override_env, nullptr, 10);
    }
    const uint64_t card =
        budget_mb == 0 || budget_mb >= BIG_CARD_MB
            ? requested_mb // unknown budget (integrated, no report) or a big card: as before
            : std::min(requested_mb, std::max<uint64_t>(MIN_MB, budget_mb / 16));
    const uint64_t mb = ForCommit(card, free_commit_mb);
    if (mb < card) {
        std::printf("Staging: device ring filled to %llu MiB instead of %llu: %llu MiB of commit "
                    "are free and video memory counts as commit\n",
                    static_cast<unsigned long long>(mb), static_cast<unsigned long long>(card),
                    static_cast<unsigned long long>(free_commit_mb));
    }
    return mb;
}

/// Cap (MiB) of the device staging ring while it grows during a level load, 0 = none. The ring
/// grew to 1856 MiB (116 blocks) at the chapter 2 load peak of an 8 GB budget (nothing else
/// stopped it until usage reached 75 % of the budget) and the texture cache then had to evict
/// 800-1300 images per report. Under BIG_CARD_MB: 1/6 of the budget, between 256 and 1024 MiB.
/// override_env: GOW3_STAGING_DEVICE_CAP_MB (a number in MiB, 0 = no cap, wins).
/// free_commit_mb: the system's free commit when the renderer starts; under COMMIT_ROOM_MB the cap
/// is LOW_COMMIT_CAP_MB at most, on any card (video memory is commit).
inline uint64_t DeviceCapMb(uint64_t budget_mb, const char* override_env,
                            uint64_t free_commit_mb = FreeCommitMbNow()) {
    if (override_env && override_env[0] != '\0') {
        return std::strtoull(override_env, nullptr, 10);
    }
    const uint64_t card = budget_mb == 0 || budget_mb >= BIG_CARD_MB
                              ? 0
                              : std::clamp<uint64_t>(budget_mb / 6, 256, 1024);
    if (free_commit_mb == COMMIT_UNKNOWN || free_commit_mb >= COMMIT_ROOM_MB) {
        return card;
    }
    return card == 0 ? LOW_COMMIT_CAP_MB : std::min(card, LOW_COMMIT_CAP_MB);
}

/// gow3 (12-28, blocks pa1 / ps1, Best pack): the host ring's level-load fill (the big prewarm blocks)
/// stayed RING_IDLE_FRAMES (3000 flips, 50 s) after the level's first frames, so its 1.5-2 GB of
/// commit was still held when the texture pack loaded 6-7 GB about 30 s in. The device ring's
/// fill already leaves 300 flips after its last use; the host ring's big blocks now do the same.
/// The 16 MiB ring blocks keep their own idle time, and the fill still serves the first frames.
inline constexpr uint64_t BIG_BLOCK_IDLE_FRAMES = 300;
constexpr uint64_t IdleFramesFor(bool big_block, uint64_t ring_idle_frames) {
    return big_block ? std::min(ring_idle_frames, BIG_BLOCK_IDLE_FRAMES) : ring_idle_frames;
}

} // namespace Vulkan::StagingPrewarm
