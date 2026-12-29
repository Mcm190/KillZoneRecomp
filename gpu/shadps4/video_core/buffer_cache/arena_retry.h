// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <cstdlib>

// gow3 (issue #18): how a buffer arena slab is allocated when the card is full. The order is
// fixed here so a test can run it without a GPU: device memory, then system memory, and only when
// both are refused, give back what the renderer can (idle staging blocks, idle images), wait for
// the GPU, and try both once more. Only then the caller treats the failure as fatal.
namespace VideoCore::ArenaRetry {

struct Step {
    bool ok{};  ///< the allocation succeeded
    bool oom{}; ///< it failed with an out-of-memory error (anything else is not retried)
};

enum class Outcome : uint8_t {
    Device,            ///< device memory, first try
    Fallback,          ///< system memory, first try (the card is full)
    RecoveredDevice,   ///< device memory after reclaiming
    RecoveredFallback, ///< system memory after reclaiming
    Failed,            ///< all four tries failed
    BudgetFallback,    ///< system memory first: the driver's budget had no room for the block
};

/// device() / fallback() try one allocation; has_fallback is false when the card has no system
/// type to use; reclaim() frees what it can and returns true if it freed anything or waited.
/// system_first (vk_vram_budget.h): the driver's budget says the block no longer fits in device
/// memory, so system memory is asked first and device memory only when that is refused.
template <typename Device, typename Fallback, typename Reclaim>
Outcome Allocate(Device&& device, Fallback&& fallback, bool has_fallback, Reclaim&& reclaim,
                 bool system_first = false) {
    if (system_first && has_fallback) {
        Step first = fallback();
        if (first.ok) {
            return Outcome::BudgetFallback;
        }
        if (!first.oom) {
            return Outcome::Failed;
        }
        first = device();
        if (first.ok) {
            return Outcome::Device;
        }
        if (!first.oom) {
            return Outcome::Failed;
        }
        reclaim();
        first = fallback();
        if (first.ok) {
            return Outcome::RecoveredFallback;
        }
        if (!first.oom) {
            return Outcome::Failed;
        }
        first = device();
        return first.ok ? Outcome::RecoveredDevice : Outcome::Failed;
    }
    Step step = device();
    if (step.ok) {
        return Outcome::Device;
    }
    if (!step.oom) {
        return Outcome::Failed;
    }
    if (has_fallback) {
        step = fallback();
        if (step.ok) {
            return Outcome::Fallback;
        }
        if (!step.oom) {
            return Outcome::Failed;
        }
    }
    reclaim();
    step = device();
    if (step.ok) {
        return Outcome::RecoveredDevice;
    }
    if (!step.oom) {
        return Outcome::Failed;
    }
    if (has_fallback) {
        step = fallback();
        if (step.ok) {
            return Outcome::RecoveredFallback;
        }
    }
    return Outcome::Failed;
}

/// GOW3_TEST_ARENA_FAIL=N: the first N arena allocations (each device or system try counts)
/// report out of memory without asking the driver, to run the reclaim path on any GPU. 0 / unset:
/// off. Read once.
inline uint32_t TestFailCount() {
    static const uint32_t count = [] {
        const char* env = std::getenv("GOW3_TEST_ARENA_FAIL");
        return env ? static_cast<uint32_t>(std::strtoul(env, nullptr, 10)) : 0u;
    }();
    return count;
}

/// GOW3_TEST_ARENA_FAIL_SKIP=M: the failures above start after the first M tries (to fail in a
/// level load, not at the menu). Read once.
inline uint32_t TestFailSkip() {
    static const uint32_t skip = [] {
        const char* env = std::getenv("GOW3_TEST_ARENA_FAIL_SKIP");
        return env ? static_cast<uint32_t>(std::strtoul(env, nullptr, 10)) : 0u;
    }();
    return skip;
}

} // namespace VideoCore::ArenaRetry
