// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <cstdlib>
#include <functional>

// gow3 (issue #18, 4K on an 8 GB card): how a texture-cache image is allocated when the card is
// full. Until now: within the driver's budget, then over it, and a second refusal closed the game
// ("image 512x512 refused by the budget; over it failed too", then the crash). The order is fixed
// here so a test can run it without a GPU: within budget, over budget, and only when both are
// refused give back what the renderer can (idle staging blocks, idle images), wait for the GPU,
// and try both once more. Only then the caller treats the failure as fatal.
namespace VideoCore::ImageAllocRetry {

struct Step {
    bool ok{};  ///< the allocation succeeded
    bool oom{}; ///< it failed with an out-of-memory error (anything else is not retried)
};

enum class Outcome : uint8_t {
    Within,          ///< inside the budget, first try
    OverBudget,      ///< over the budget, first round
    RecoveredWithin, ///< inside the budget after giving memory back
    RecoveredOver,   ///< over the budget after giving memory back
    Failed,
};

/// attempt(within_budget) tries one allocation; rescue() frees what it can and returns true when it
/// did something worth another try.
/// early() (vk_vram_budget.h): asked once, when the budget refused the image: true = give memory
/// back BEFORE the image is taken over the budget (the budget is the driver's own and a give-back
/// is due). The rescue runs once per image at most.
template <typename Attempt, typename Rescue, typename Early>
Outcome Allocate(Attempt&& attempt, Rescue&& rescue, Early&& early) {
    Step step = attempt(true);
    if (step.ok) {
        return Outcome::Within;
    }
    if (!step.oom) {
        return Outcome::Failed;
    }
    bool rescued = false;
    if (early() && rescue()) {
        rescued = true;
        step = attempt(true);
        if (step.ok) {
            return Outcome::RecoveredWithin;
        }
        if (!step.oom) {
            return Outcome::Failed;
        }
    }
    step = attempt(false);
    if (step.ok) {
        return rescued ? Outcome::RecoveredOver : Outcome::OverBudget;
    }
    if (!step.oom || rescued || !rescue()) {
        return Outcome::Failed;
    }
    step = attempt(true);
    if (step.ok) {
        return Outcome::RecoveredWithin;
    }
    if (!step.oom) {
        return Outcome::Failed;
    }
    step = attempt(false);
    return step.ok ? Outcome::RecoveredOver : Outcome::Failed;
}

/// The order without the early give-back (the allocator's budget is its own estimate).
template <typename Attempt, typename Rescue>
Outcome Allocate(Attempt&& attempt, Rescue&& rescue) {
    return Allocate(attempt, rescue, [] { return false; });
}

/// Test hook: GOW3_TEST_IMAGE_FAIL=N fails N attempts (as out of memory) after
/// GOW3_TEST_IMAGE_FAIL_SKIP (default 0) attempts went through. 0 / unset: never.
inline bool ForcedFailure() {
    static const uint64_t fail = [] {
        const char* env = std::getenv("GOW3_TEST_IMAGE_FAIL");
        return env ? std::strtoull(env, nullptr, 10) : 0ull;
    }();
    static const uint64_t skip = [] {
        const char* env = std::getenv("GOW3_TEST_IMAGE_FAIL_SKIP");
        return env ? std::strtoull(env, nullptr, 10) : 0ull;
    }();
    static uint64_t attempts = 0;
    if (fail == 0) {
        return false;
    }
    const uint64_t n = attempts++;
    return n >= skip && n < skip + fail;
}

/// Set by the texture cache: gives back idle staging blocks and images; returns the MiB freed.
/// Called on the thread that creates images (the GPU thread).
using RescueFn = std::function<uint64_t()>;
inline RescueFn& Rescue() {
    static RescueFn rescue;
    return rescue;
}

} // namespace VideoCore::ImageAllocRetry
