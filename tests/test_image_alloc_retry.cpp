// gow3 (issue #18): the order of an image allocation when the card is full. No GPU.
#include <cassert>
#include <cstdio>
#include <vector>

#include "video_core/texture_cache/image_alloc_retry.h"

using namespace VideoCore::ImageAllocRetry;

int main() {
    // Inside the budget: nothing else is touched.
    {
        int rescues = 0;
        std::vector<bool> calls;
        const auto outcome = Allocate(
            [&](bool within) { calls.push_back(within); return Step{true, false}; }, [&] { ++rescues; return true; });
        assert(outcome == Outcome::Within && calls == std::vector<bool>{true} && rescues == 0);
    }
    // Refused inside the budget, fine over it (the old behaviour): no rescue.
    {
        int rescues = 0;
        const auto outcome = Allocate(
            [&](bool within) { return within ? Step{false, true} : Step{true, false}; }, [&] { ++rescues; return true; });
        assert(outcome == Outcome::OverBudget && rescues == 0);
    }
    // Both refused: give memory back, then the retry works inside the budget.
    {
        int rescues = 0;
        const auto outcome = Allocate(
            [&](bool within) { return rescues && within ? Step{true, false} : Step{false, true}; },
            [&] { ++rescues; return true; });
        assert(outcome == Outcome::RecoveredWithin && rescues == 1);
    }
    // Both refused, and after giving back only over the budget works.
    {
        int rescues = 0;
        const auto outcome = Allocate(
            [&](bool within) { return rescues && !within ? Step{true, false} : Step{false, true}; },
            [&] { ++rescues; return true; });
        assert(outcome == Outcome::RecoveredOver && rescues == 1);
    }
    // Still full after the rescue: the failure is reported once, with exactly four tries and one rescue.
    {
        int rescues = 0, tries = 0;
        const auto outcome = Allocate([&](bool) { ++tries; return Step{false, true}; }, [&] { ++rescues; return true; });
        assert(outcome == Outcome::Failed && rescues == 1 && tries == 4);
    }
    // Nothing to give back (no rescue installed / it declines): two tries, no retry.
    {
        int tries = 0;
        const auto outcome = Allocate([&](bool) { ++tries; return Step{false, true}; }, [&] { return false; });
        assert(outcome == Outcome::Failed && tries == 2);
    }
    // A failure that is not out of memory is never retried (and never rescued).
    {
        int tries = 0, rescues = 0;
        const auto outcome = Allocate([&](bool) { ++tries; return Step{false, false}; }, [&] { ++rescues; return true; });
        assert(outcome == Outcome::Failed && tries == 1 && rescues == 0);
    }
    // Unset hooks: no forced failure, no rescue function.
    assert(!ForcedFailure());
    assert(!Rescue());
    std::puts("image-alloc-retry-test: ok");
    return 0;
}
