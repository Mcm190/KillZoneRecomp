// Refresh-aware pacing advice and the 30 s summary (gpu/shim/gow3_refresh_advice.h, OWL 1.4, B12).
#include <cassert>
#include <cstdio>
#include <string>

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
        assert(got && got->fixed.suggest == 60 && got->fixed.game == 30 && got->fixed.game < FrameGenFloor);
        assert(got->steady.suggest == 0);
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
    // A typical frame of 17.0 ms still fits 60 (3 % tolerance) when the average holds it; 17.3 ms gives 55.
    a = SteadyLimit(119.0, 138, 17.0, 2.0);
    assert(a && a->suggest == 120);
    a = SteadyLimit(112.0, 138, 17.3, 2.0);
    assert(a && a->suggest == 110 && a->game == 55);
    // Never above what the game averages: typical 15.4 ms (65) but 124 shown on average: 120, not 130
    // (block P3's first run, where the first rule said 130).
    a = SteadyLimit(124.0, 138, 15.4, 2.0);
    assert(a && a->suggest == 120 && a->game == 60);
    a = SteadyLimit(129.0, 138, 15.4, 2.0);
    assert(a && a->suggest == 130 && a->game == 65);
    // The 120 lock held (117 of 120): nothing. Without frame generation: nothing (not measured).
    assert(!SteadyLimit(117.2, 120, 16.7, 2.0));
    assert(!SteadyLimit(59.6, 69, 16.3, 1.0));
    // No limit at all: the advice stands.
    a = SteadyLimit(119.3, 0, 16.3, 2.0);
    assert(a && a->suggest == 120);
    // Under the frame generation floor (26 ms: 35 a second): nothing.
    assert(!SteadyLimit(70.0, 138, 26.0, 2.0));
    // Many late frames (the average more than 10 % under the typical rate): not measured, nothing.
    assert(!SteadyLimit(100.0, 138, 16.3, 2.0));
    assert(!SteadyLimit(100.0, 120, 16.3, 2.0));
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
        assert(got && got->steady.suggest == 120 && got->steady.game == 60 && got->fixed.suggest == 0);
        // On the same numbers a fixed-refresh screen gets the divisor instead (72 at 144 Hz).
        Advisor fixed;
        assert(!fixed.Feed(u, 138, 144, Screen::FixedRefresh));
        const auto div = fixed.Feed(u, 138, 144, Screen::FixedRefresh);
        assert(div && div->fixed.suggest == 72 && div->fixed.divisor == 2 && div->fixed.game == 36);
        assert(div->steady.suggest == 0);
        // A screen nobody could name gets both, each for its case.
        Advisor unknown;
        assert(!unknown.Feed(u, 138, 144, Screen::Unknown));
        const auto both = unknown.Feed(u, 138, 144, Screen::Unknown);
        assert(both && both->fixed.suggest == 72 && both->steady.suggest == 120);
    }

    // The decision table: what the driver said x the player's answer (vrr_screen) x VSync.
    {
        using D = Detected;
        using C = Choice;
        // Auto follows the driver; with no answer from it, both hints (VSync) or none (no VSync).
        assert(ScreenFor(D::Variable, C::Auto, true) == Screen::Vrr);
        assert(ScreenFor(D::Variable, C::Auto, false) == Screen::Vrr);
        assert(ScreenFor(D::Fixed, C::Auto, true) == Screen::FixedRefresh);
        assert(ScreenFor(D::Fixed, C::Auto, false) == Screen::Other);
        assert(ScreenFor(D::Unknown, C::Auto, true) == Screen::Unknown);
        assert(ScreenFor(D::Unknown, C::Auto, false) == Screen::Other);
        // Yes and No win over the driver, for every vendor.
        for (const D d : {D::Unknown, D::Fixed, D::Variable}) {
            assert(ScreenFor(d, C::Yes, true) == Screen::Vrr);
            assert(ScreenFor(d, C::Yes, false) == Screen::Vrr);
            assert(ScreenFor(d, C::No, true) == Screen::FixedRefresh);
            assert(ScreenFor(d, C::No, false) == Screen::Other);
        }
        // The driver's answers: active (NVIDIA) and enabled (a driver setting) are variable refresh;
        // possible-but-off and not possible are fixed; no answer is unknown.
        assert(Gow3Vrr::ToDetected(Gow3Vrr::State::Active) == D::Variable);
        assert(Gow3Vrr::ToDetected(Gow3Vrr::State::Enabled) == D::Variable);
        assert(Gow3Vrr::ToDetected(Gow3Vrr::State::Capable) == D::Fixed);
        assert(Gow3Vrr::ToDetected(Gow3Vrr::State::NotCapable) == D::Fixed);
        assert(Gow3Vrr::ToDetected(Gow3Vrr::State::Unknown) == D::Unknown);
        // "Enabled" (AMD's driver switch) is not "active" (NVIDIA's answer): the wording says so.
        assert(std::string(Gow3Vrr::Name(Gow3Vrr::State::Enabled)) == "AMD: enabled (not proven active)");
        // The AMD helper's answer (GOW3_VRR_AMD, launcher/kzsf_amdvrr.py); anything else is no answer.
        assert(Gow3Vrr::FromAmdText("enabled") == Gow3Vrr::State::Enabled);
        assert(Gow3Vrr::FromAmdText("capable") == Gow3Vrr::State::Capable);
        assert(Gow3Vrr::FromAmdText("off") == Gow3Vrr::State::NotCapable);
        assert(Gow3Vrr::FromAmdText("") == Gow3Vrr::State::Unknown);
        assert(Gow3Vrr::FromAmdText("active") == Gow3Vrr::State::Unknown); // the helper can never say "active"
        // The NVIDIA driver's own answer wins; the AMD helper's counts only when the driver gave none.
        assert(Gow3Vrr::Choose(Gow3Vrr::State::Active, Gow3Vrr::State::NotCapable) == Gow3Vrr::State::Active);
        assert(Gow3Vrr::Choose(Gow3Vrr::State::Unknown, Gow3Vrr::State::Enabled) == Gow3Vrr::State::Enabled);
        assert(Gow3Vrr::Choose(Gow3Vrr::State::Unknown, Gow3Vrr::State::Unknown) == Gow3Vrr::State::Unknown);

        // Screen x frame generation x limit reached: which hints come out.
        Summary30::Report fg; // frame generation 2x, well under the 138 limit, typical frame 16.3 ms
        fg.windows = 6;
        fg.shown_fps = 119.3;
        fg.game_p50 = 16.3;
        fg.shown_per_game = 2.0;
        Summary30::Report plain = fg; // no frame generation: 87 shown of 120
        plain.shown_fps = 87.0;
        plain.game_p50 = 11.5;
        plain.shown_per_game = 1.0;
        Summary30::Report held = fg; // the limit is reached (within 5 %)
        held.shown_fps = 135.0;
        held.game_p50 = 14.8;
        struct Row {
            Screen screen;
            const Summary30::Report* report;
            unsigned limit, hz, fixed, steady;
        };
        const Row rows[] = {
            {Screen::Vrr, &fg, 138, 144, 0, 120},          {Screen::FixedRefresh, &fg, 138, 144, 72, 0},
            {Screen::Unknown, &fg, 138, 144, 72, 120},     {Screen::Other, &fg, 138, 144, 0, 0},
            {Screen::Vrr, &plain, 120, 120, 0, 0},         {Screen::FixedRefresh, &plain, 120, 120, 60, 0},
            {Screen::Unknown, &plain, 120, 120, 60, 0},    {Screen::Other, &plain, 120, 120, 0, 0},
            {Screen::Vrr, &held, 138, 144, 0, 0},          {Screen::FixedRefresh, &held, 138, 144, 0, 0},
            {Screen::Unknown, &held, 138, 144, 0, 0},      {Screen::Other, &held, 138, 144, 0, 0},
        };
        for (const Row& row : rows) {
            const Hint h = HintFor(*row.report, row.limit, row.hz, row.screen);
            assert(h.fixed.suggest == row.fixed);
            assert(h.steady.suggest == row.steady);
            assert(h.Any() == (row.fixed != 0 || row.steady != 0));
        }

        // The log wording. The source of the screen kind is named in the summary line.
        const auto has = [](const std::string& text, const char* part) {
            return text.find(part) != std::string::npos;
        };
        assert(has(ScreenText(Screen::Vrr, C::Auto, D::Variable), "variable-refresh screen (detected)"));
        assert(has(ScreenText(Screen::FixedRefresh, C::Auto, D::Fixed), "fixed-refresh screen (detected)"));
        assert(has(ScreenText(Screen::Unknown, C::Auto, D::Unknown), "either kind of screen (not detected"));
        assert(has(ScreenText(Screen::Vrr, C::Yes, D::Fixed), "variable-refresh screen (overridden: vrr_screen=yes)"));
        assert(has(ScreenText(Screen::FixedRefresh, C::No, D::Variable),
                   "fixed-refresh screen (overridden: vrr_screen=no)"));
        // Variable refresh: the steady limit only.
        std::string line = AdviceLine(HintFor(fg, 138, 144, Screen::Vrr), Screen::Vrr, 119.3, 138, 144, false);
        assert(has(line, "Pacing advice: the game reaches about 119 of the shown frames a second that the limit "
                         "of 138 allows"));
        assert(has(line, "a steady limit around 120 shown frames (the game itself at 60)"));
        assert(has(line, "The saved limit is unchanged. [avg=119 limit=138 hz=144 suggest=0 game=0 vrr=2 "
                         "steady=120 steady_game=60]"));
        assert(!has(line, "FreeSync"));
        // Fixed refresh: the divisor, with the frame generation caveat; "capable" adds the VRR remark.
        line = AdviceLine(HintFor(fg, 138, 144, Screen::FixedRefresh), Screen::FixedRefresh, 119.3, 138, 144, true);
        assert(has(line, "a limit of 72 shown frames (refresh / 2, the game itself at 36: low for frame generation"));
        assert(has(line, "this screen can do G-Sync / VRR, which is not active for the game"));
        assert(has(line, "[avg=119 limit=138 hz=144 suggest=72 game=36 vrr=1 steady=0 steady_game=0]"));
        // Unknown: vendor-neutral, both hints, each with its condition, and where to tell OWL.
        line = AdviceLine(HintFor(fg, 138, 144, Screen::Unknown), Screen::Unknown, 119.3, 138, 144, false);
        assert(has(line, "If your screen uses FreeSync or G-Sync, a steady limit around 120 shown frames (the game "
                         "itself at 60) works best; on a fixed-refresh screen with VSync, a limit of 72"));
        assert(has(line, "\"My screen has variable refresh\" setting"));
        assert(has(line, "[avg=119 limit=138 hz=144 suggest=72 game=36 vrr=3 steady=120 steady_game=60]"));
        // Unknown without frame generation: the divisor, and that it does not apply with FreeSync / G-Sync.
        line = AdviceLine(HintFor(plain, 120, 120, Screen::Unknown), Screen::Unknown, 87.0, 120, 120, false);
        assert(has(line, "On a fixed-refresh screen with VSync, a limit of 60 shown frames (refresh / 2) would be "
                         "steadier; if your screen uses FreeSync or G-Sync, this does not apply."));
        assert(has(line, "[avg=87 limit=120 hz=120 suggest=60 game=0 vrr=3 steady=0 steady_game=0]"));
        // No limit set: the screen's refresh is the cap in the sentence.
        line = AdviceLine(HintFor(plain, 0, 120, Screen::FixedRefresh), Screen::FixedRefresh, 87.0, 0, 120, false);
        assert(has(line, "under the screen's 120 Hz on this 120 Hz screen"));
    }
    std::printf("refresh advice test: all passed\n");
    return 0;
}
