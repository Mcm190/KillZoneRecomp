// gow3 (issue #18): the arena allocation order, with fake allocators.
#include <cassert>
#include <cstdio>
#include <vector>

#include "video_core/buffer_cache/arena_retry.h"

using namespace VideoCore::ArenaRetry;

namespace {
struct Fake {
    int device_fail = 0; ///< device tries that fail with OOM before one succeeds
    int system_fail = 0;
    bool hard_error = false; ///< device fails with a non-OOM error
    int reclaims = 0;
    int device_calls = 0;
    int system_calls = 0;
    bool reclaim_helps = true;
    Outcome Run(bool has_fallback = true) {
        return Allocate(
            [&] {
                ++device_calls;
                if (hard_error) return Step{false, false};
                if (device_fail > 0) { --device_fail; return Step{false, true}; }
                return Step{true, false};
            },
            [&] {
                ++system_calls;
                if (system_fail > 0) { --system_fail; return Step{false, true}; }
                return Step{true, false};
            },
            has_fallback, [&] {
                ++reclaims;
                if (reclaim_helps) { device_fail = 0; system_fail = 0; }
                return true;
            });
    }
};
} // namespace

int main() {
    { Fake f; assert(f.Run() == Outcome::Device); assert(f.reclaims == 0); }
    { Fake f; f.device_fail = 1; assert(f.Run() == Outcome::Fallback); assert(f.reclaims == 0); }
    // The case of issue #18: both refuse, reclaim, then it works.
    { Fake f; f.device_fail = 1; f.system_fail = 1; assert(f.Run() == Outcome::RecoveredDevice);
      assert(f.reclaims == 1 && f.device_calls == 2 && f.system_calls == 1); }
    { Fake f; f.device_fail = 3; f.system_fail = 1; f.reclaim_helps = false;
      // after reclaim device fails again (2 left), system now works
      assert(f.Run() == Outcome::RecoveredFallback); assert(f.reclaims == 1); }
    // Nothing helps: fails after exactly one reclaim, no endless loop.
    { Fake f; f.device_fail = 99; f.system_fail = 99; f.reclaim_helps = false;
      assert(f.Run() == Outcome::Failed); assert(f.reclaims == 1);
      assert(f.device_calls == 2 && f.system_calls == 2); }
    // A card with no system type still reclaims once.
    { Fake f; f.device_fail = 1; assert(f.Run(false) == Outcome::RecoveredDevice);
      assert(f.reclaims == 1 && f.system_calls == 0); }
    // A hard error (not OOM) is not retried and does not reclaim.
    { Fake f; f.hard_error = true; assert(f.Run() == Outcome::Failed); assert(f.reclaims == 0);
      assert(f.device_calls == 1); }
    std::puts("arena-retry-test: ok");
    return 0;
}
