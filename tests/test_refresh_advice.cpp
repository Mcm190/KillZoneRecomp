// Refresh-aware pacing advice and the 30 s summary (gpu/shim/gow3_refresh_advice.h, OWL 1.4, B12).
#include <cassert>
#include <cstdio>

#include "gow3_refresh_advice.h"

using namespace Gow3Refresh;

int main() {
    // 5090 report 209845: 120 Hz, limit 120, about 87 shown: suggest 60 (half refresh).
    auto a = NextDivisor(87.0, 120, 120, true);
    assert(a && a->suggest == 60 && a->divisor == 2);
    // 144 Hz, 111 shown (heavy woods, 2x): 72.
    a = NextDivisor(111.0, 144, 144, true);
    assert(a && a->suggest == 72 && a->divisor == 2);
    // 144 Hz at 60 shown: 48 would be below; 72 is above; the largest f <= 58.8 is 48.
    a = NextDivisor(60.0, 144, 144, true);
    assert(a && a->suggest == 48 && a->divisor == 3);
    // Holding the cap (within 5 %): nothing. Not Fifo (VRR / tearing allowed): nothing.
    assert(!NextDivisor(115.0, 120, 120, true));
    assert(!NextDivisor(87.0, 120, 120, false));
    // Limit 60 reached at 57 (within 5 %): nothing. Reaching only 50: 40 (120 / 3) is what it holds.
    assert(!NextDivisor(57.0, 60, 120, true));
    a = NextDivisor(50.0, 60, 120, true);
    assert(a && a->suggest == 40 && a->divisor == 3);
    // Unlimited uses the refresh as the cap.
    a = NextDivisor(87.0, 0, 120, true);
    assert(a && a->suggest == 60);
    // Floor: a game at 25 shown gets nothing (nothing at or above 30 fits).
    assert(!NextDivisor(25.0, 120, 120, true));

    // Summary30: weighted aggregation, p99 is the worst window, skipped windows do not count.
    Summary30 s;
    s.Add(300, 16.7, 16.6, 20.0, 600, 8.35, 8.3, 12.0, true);
    s.Add(300, 20.0, 19.9, 30.0, 600, 10.0, 10.0, 25.0, true);
    s.Add(100, 50.0, 50.0, 90.0, 100, 50.0, 50.0, 90.0, false); // a loading window
    s.Add(3, 5.0, 5.0, 5.0, 3, 5.0, 5.0, 5.0, true);             // too few frames
    const auto r = s.Take();
    assert(r.windows == 2);
    assert(r.game_p99 == 30.0 && r.shown_p99 == 25.0);
    assert(r.shown_per_game > 1.99 && r.shown_per_game < 2.01);
    assert(r.game_fps > 54.0 && r.game_fps < 55.0);
    assert(s.Take().windows == 0);

    // Advisor: needs two low summaries in a row, then repeats every ten.
    Advisor adv;
    Summary30::Report low;
    low.windows = 5;
    low.shown_fps = 87.0;
    assert(!adv.Feed(low, 120, 120, true));
    assert(adv.Feed(low, 120, 120, true));
    for (int i = 0; i < 9; ++i) {
        assert(!adv.Feed(low, 120, 120, true));
    }
    assert(adv.Feed(low, 120, 120, true));
    low.shown_fps = 118.0; // recovered: nothing, and the count starts over
    assert(!adv.Feed(low, 120, 120, true));
    low.shown_fps = 87.0;
    assert(!adv.Feed(low, 120, 120, true));
    assert(adv.Feed(low, 120, 120, true));
    std::printf("refresh advice test: all passed\n");
    return 0;
}
