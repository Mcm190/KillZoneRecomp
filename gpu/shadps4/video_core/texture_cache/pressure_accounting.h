// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// gow3 (issue #18 follow-up): what the texture cache compares with its pressure marks.
//
// Process: the driver's usage of the whole process (every heap the game allocates from). It
// includes the holes VMA keeps inside partly used blocks: after the cache evicts textures, blocks
// stay (a block is returned only when completely empty), and in the 8 GB emulated runs about
// 1.6 GB of 3.9 GB of device blocks was such slack for the rest of the level. That space is
// reusable by later allocations, but the cache treats it as used and keeps evicting.
// Live: the same number minus the slack (VMA block bytes - allocated bytes on the device heaps),
// so only memory that really holds something counts.
//
// Safety net: the slack is only reusable by allocations that fit the holes. When the process is
// within 5 % of what the driver currently allows, the full process usage is used again.
namespace VideoCore::PressureAccounting {

enum class Mode : uint8_t { Process, Live };

/// GOW3_PRESSURE_ACCOUNTING: "live" or "process". Anything else, or unset: Process (the rule
/// before this change, until a multi-chapter A/B on the screen says otherwise).
inline Mode ParseMode(const char* env) {
    if (env && (std::strcmp(env, "live") == 0 || std::strcmp(env, "LIVE") == 0)) {
        return Mode::Live;
    }
    return Mode::Process;
}

inline const char* Name(Mode mode) {
    return mode == Mode::Live ? "live" : "process";
}

struct Reading {
    uint64_t process{};   ///< driver usage of the process (what Process mode uses)
    uint64_t slack{};     ///< VMA block bytes not holding an allocation (device heaps)
    uint64_t live{};      ///< process - slack, or process again inside the safety margin
    bool guarded{};       ///< the safety margin applied
};

/// vma_blocks / vma_allocated: bytes of VMA blocks and of allocations in them on the device
/// heaps. budget_now: the driver's current budget (0 = unknown, no guard).
inline Reading Measure(uint64_t process, uint64_t vma_blocks, uint64_t vma_allocated,
                       uint64_t budget_now) {
    Reading r;
    r.process = process;
    r.slack = vma_blocks > vma_allocated ? vma_blocks - vma_allocated : 0;
    r.slack = std::min(r.slack, process);
    r.guarded = budget_now != 0 && process >= budget_now / 100 * 95;
    r.live = r.guarded ? process : process - r.slack;
    return r;
}

/// The number the cache compares with its marks.
inline uint64_t Accounted(Mode mode, const Reading& reading) {
    return mode == Mode::Live ? reading.live : reading.process;
}

} // namespace VideoCore::PressureAccounting
