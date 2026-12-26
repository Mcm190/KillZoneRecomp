// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>

// gow3 (issue #18): how much of the device-local staging ring the loading screen may fill. Until
// 1.3 it was 2048 MiB on every card; on an 8 GB card that is a quarter of the memory, held while
// the level it was filled for loads its textures, and the texture cache cannot evict it. The
// reporter's log: ring 1984 MiB, budget 5873 MiB, then the arena allocation failed.
namespace Vulkan::StagingPrewarm {

inline constexpr uint64_t BIG_CARD_MB = 12000; ///< from here the requested size is used as before
inline constexpr uint64_t MIN_MB = 128;

/// Device ring prewarm in MiB. requested_mb: what the ring would fill to (2048, or
/// GOW3_STAGING_PREWARM_MB). budget_mb: the device-local budget the driver reports.
/// override_env: GOW3_STAGING_DEVICE_PREWARM_MB (a number in MiB, 0 = no device prewarm, wins over
/// everything); nullptr / empty = the rule. Under BIG_CARD_MB the ring gets 1/16 of the budget
/// (8144 -> 509 MiB, 6365 -> 397), never under 128 MiB and never above requested_mb.
inline uint64_t DeviceMb(uint64_t requested_mb, uint64_t budget_mb, const char* override_env) {
    if (override_env && override_env[0] != '\0') {
        return std::strtoull(override_env, nullptr, 10);
    }
    if (budget_mb == 0 || budget_mb >= BIG_CARD_MB) {
        return requested_mb; // unknown budget (integrated, no report) or a big card: as before
    }
    return std::min(requested_mb, std::max<uint64_t>(MIN_MB, budget_mb / 16));
}

/// Cap (MiB) of the device staging ring while it grows during a level load, 0 = none. The ring
/// grew to 1856 MiB (116 blocks) at the chapter 2 load peak of an 8 GB budget (nothing else
/// stopped it until usage reached 75 % of the budget) and the texture cache then had to evict
/// 800-1300 images per report. Under BIG_CARD_MB: 1/6 of the budget, between 256 and 1024 MiB.
/// override_env: GOW3_STAGING_DEVICE_CAP_MB (a number in MiB, 0 = no cap, wins).
inline uint64_t DeviceCapMb(uint64_t budget_mb, const char* override_env) {
    if (override_env && override_env[0] != '\0') {
        return std::strtoull(override_env, nullptr, 10);
    }
    if (budget_mb == 0 || budget_mb >= BIG_CARD_MB) {
        return 0;
    }
    return std::clamp<uint64_t>(budget_mb / 6, 256, 1024);
}

} // namespace Vulkan::StagingPrewarm
