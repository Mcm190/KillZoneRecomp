// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4): the spacing wait of frame generation on the swap thread (gow3_fg_spacing.h).
// A model of Presenter::Present: the game hands a frame every `game_ms` (as fast as the GPU makes
// them) unless all presentation frames are taken; the swap thread presents the generated frame,
// waits until start + interval / 2 (when ShouldWait allows it), presents the game's frame, and keeps
// the interval as the smoothed time between its own starts, as Present does. With slow presents the
// old rule (always wait) settles at twice the presents' time: half the game's rate, the native-4K
// DLSS frame generation case in owl-tools/research/NATIVE4K-FG120.md. The new rule keeps the
// game's rate, and with fast presents both place the generated frame half way, as before.
#include <cassert>
#include <cstdio>
#include <deque>
#include <vector>
#include "gow3_fg_spacing.h"

namespace {

struct Result {
    double interval_ms;  ///< mean time between the game's frames reaching the swap thread
    double gap_fraction; ///< where the generated frame lands: (real - generated) / interval
};

Result Simulate(double game_ms, double generated_ms, double real_ms, bool always, int pool = 4,
                int frames = 2000) {
    double ema = 16.6, last_start = -1.0, swap_free = 0.0, made = 0.0;
    std::vector<double> starts;
    double gap_sum = 0.0;
    int gap_count = 0;
    std::deque<double> freed(pool, 0.0); // when each presentation frame comes back
    std::deque<double> queued;           // arrival times of frames waiting for the swap thread
    for (int k = 0; k < frames; ++k) {
        // The game makes frame k once the GPU allows it and a presentation frame is free.
        made = std::max(made + game_ms, freed.front());
        freed.pop_front();
        queued.push_back(made);
        // The swap thread takes the oldest queued frame.
        const double arrival = queued.front();
        queued.pop_front();
        const double start = std::max(arrival, swap_free);
        if (last_start >= 0.0) {
            const double ms = start - last_start;
            if (ms > 1.0 && ms < 100.0) {
                ema += (ms - ema) * 0.1;
            }
        }
        last_start = start;
        starts.push_back(start);
        // Frames already made by the time the swap thread starts: the next ones (k + 1 ...) the
        // game hands over while this one is presented. Approximated by the game's own rate.
        const double next_made = std::max(made + game_ms, freed.empty() ? 0.0 : freed.front());
        double t = start + generated_ms; // the generated frame's present
        const double generated_at = t;
        const uint32_t backlog = next_made <= t ? 1u : 0u;
        if (Gow3FgSpacing::ShouldWait(backlog, always)) {
            t = std::max(t, start + ema / 2);
        }
        t += real_ms; // the game's own frame (after the wait)
        gap_sum += (t - generated_at);
        ++gap_count;
        swap_free = t;
        freed.push_back(t);
    }
    double sum = 0.0;
    const int tail = frames / 2;
    for (int i = frames - tail; i < frames; ++i) {
        sum += starts[i] - starts[i - 1];
    }
    const double interval = sum / tail;
    return {interval, gap_sum / gap_count / interval};
}

} // namespace

int main() {
    // The rule itself.
    assert(Gow3FgSpacing::ShouldWait(0, false));
    assert(!Gow3FgSpacing::ShouldWait(1, false));
    assert(!Gow3FgSpacing::ShouldWait(3, false));
    assert(Gow3FgSpacing::ShouldWait(2, true)); // GOW3_FG_SPACING=always

    // Native 4K, DLSS frame generation, immediate present mode: the GPU could make a frame every
    // 15.8 ms (63 FPS without frame generation) and the present after the wait blocks ~15 ms (the
    // inferred case: a slow present before the wait overlaps it and halves nothing; the
    // GOW3_PRESENT_TIMING line shows which it is on a PC).
    const Result old_slow = Simulate(15.8, 0.5, 15.0, true);
    const Result new_slow = Simulate(15.8, 0.5, 15.0, false);
    std::printf("slow presents: old %.1f ms per game frame, new %.1f ms\n", old_slow.interval_ms,
                new_slow.interval_ms);
    assert(old_slow.interval_ms > 1.7 * 15.8); // the measured halving (30 FPS instead of 63)
    assert(new_slow.interval_ms < 1.1 * 15.8); // the game keeps its rate

    // Fast presents (1080p, or a GPU with room): no backlog, the wait is kept and the generated
    // frame lands about half way between the game's frames, with both rules.
    const Result old_fast = Simulate(25.0, 0.5, 0.5, true);
    const Result new_fast = Simulate(25.0, 0.5, 0.5, false);
    std::printf("fast presents: old %.1f ms, gap %.2f; new %.1f ms, gap %.2f\n", old_fast.interval_ms,
                old_fast.gap_fraction, new_fast.interval_ms, new_fast.gap_fraction);
    assert(old_fast.interval_ms < 1.05 * 25.0 && new_fast.interval_ms < 1.05 * 25.0);
    assert(new_fast.gap_fraction > 0.4 && new_fast.gap_fraction < 0.6);
    assert(new_fast.gap_fraction > old_fast.gap_fraction - 0.02);

    // The timing summary prints once per period and starts over.
    Gow3FgSpacing::Timing timing;
    assert(!timing.Add(0.1, 0.2, 7.0, 8.0, 2, 0, 1.0));
    assert(timing.frames == 1);
    assert(timing.Add(0.1, 0.2, 7.0, 0.0, 2, 1, 5.0));
    assert(timing.frames == 0 && timing.skipped == 0);

    std::puts("fg-spacing-test: ok");
    return 0;
}
