// Refresh-aware pacing advice and the 30 s summary (gpu/shim/gow3_refresh_advice.h, OWL 1.4, B12).
#include <cassert>
#include <cstdio>

#include "gow3_refresh_advice.h"
#include "gow3_vrr.h"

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
    assert(!adv.Feed(low, 120, 120, Screen::FixedRefresh));
    assert(adv.Feed(low, 120, 120, Screen::FixedRefresh));
    for (int i = 0; i < 9; ++i) {
        assert(!adv.Feed(low, 120, 120, Screen::FixedRefresh));
    }
    assert(adv.Feed(low, 120, 120, Screen::FixedRefresh));
    // With frame generation 2x the advice carries the game's own rate (60 shown: the game at 30).
    {
        Advisor fg;
        Summary30::Report two;
        two.windows = 5;
        two.shown_fps = 87.0;
        two.shown_per_game = 2.0;
        assert(!fg.Feed(two, 120, 120, Screen::FixedRefresh));
        const auto got = fg.Feed(two, 120, 120, Screen::FixedRefresh);
        assert(got && got->suggest == 60 && got->game == 30 && got->game < FrameGenFloor);
        assert(GameRate(120, 1.0) == 0 && GameRate(120, 2.97) == 40 && GameRate(72, 1.94) == 36);
    }
    // VRR flags of the NVIDIA driver: bit 0 active, bit 1 possible (0x12 = possible, as on the test PC's desktop).
    assert(Gow3Vrr::FromNvFlags(0x12) == Gow3Vrr::State::Capable);
    assert(Gow3Vrr::FromNvFlags(0x13) == Gow3Vrr::State::Active);
    assert(Gow3Vrr::FromNvFlags(0x0) == Gow3Vrr::State::NotCapable);
    low.shown_fps = 118.0; // recovered: nothing, and the count starts over
    assert(!adv.Feed(low, 120, 120, Screen::FixedRefresh));
    low.shown_fps = 87.0;
    assert(!adv.Feed(low, 120, 120, Screen::FixedRefresh));
    assert(adv.Feed(low, 120, 120, Screen::FixedRefresh));
    // Neither a fixed refresh with VSync nor VRR: no advice.
    {
        Advisor other;
        assert(!other.Feed(low, 120, 120, Screen::Other));
        assert(!other.Feed(low, 120, 120, Screen::Other));
    }

    // SteadyLimit (VRR active, frame generation). The measured case: 4K heavy woods on the RTX 4090,
    // limit out of reach (138 shown), about 119 shown, typical game frame 16.3 ms: 120 (the game at 60).
    a = SteadyLimit(119.3, 138, 16.3, 2.0);
    assert(a && a->suggest == 120 && a->game == 60 && a->divisor == 0);
    // A typical frame of 17.0 ms still fits 60 (3 % tolerance); 17.3 ms gives 55.
    a = SteadyLimit(115.4, 138, 17.0, 2.0);
    assert(a && a->suggest == 120);
    a = SteadyLimit(112.0, 138, 17.3, 2.0);
    assert(a && a->suggest == 110 && a->game == 55);
    // The 120 lock held (117 of 120): nothing. Without frame generation: nothing (not measured).
    assert(!SteadyLimit(117.2, 120, 16.7, 2.0));
    assert(!SteadyLimit(59.6, 69, 16.3, 1.0));
    // The suggestion is not under the player's limit: nothing. No limit at all: the advice stands.
    assert(!SteadyLimit(100.0, 120, 16.3, 2.0));
    a = SteadyLimit(119.3, 0, 16.3, 2.0);
    assert(a && a->suggest == 120);
    // Typical rate under the frame generation floor (26 ms: 35): nothing.
    assert(!SteadyLimit(70.0, 138, 26.0, 2.0));
    // Half the frames far too late (average over 10 % under the suggestion): a lock would not help.
    assert(!SteadyLimit(100.0, 138, 16.3, 2.0));
    // 3x: 3 shown per game frame, steps of 15 shown.
    a = SteadyLimit(150.0, 207, 19.6, 3.0);
    assert(a && a->suggest == 150 && a->game == 50);
    // Advisor on a VRR screen: the same two-in-a-row rule, the steady advice.
    {
        Advisor vrr;
        Summary30::Report u;
        u.windows = 6;
        u.shown_fps = 119.3;
        u.game_p50 = 16.3;
        u.shown_per_game = 2.0;
        assert(!vrr.Feed(u, 138, 144, Screen::Vrr));
        const auto got = vrr.Feed(u, 138, 144, Screen::Vrr);
        assert(got && got->suggest == 120 && got->game == 60 && got->divisor == 0);
        // On the same numbers a fixed-refresh screen gets the divisor instead (72 at 144 Hz).
        Advisor fixed;
        assert(!fixed.Feed(u, 138, 144, Screen::FixedRefresh));
        const auto div = fixed.Feed(u, 138, 144, Screen::FixedRefresh);
        assert(div && div->suggest == 72 && div->divisor == 2 && div->game == 36);
    }
    std::printf("refresh advice test: all passed\n");
    return 0;
}
