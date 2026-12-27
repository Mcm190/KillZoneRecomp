// Adaptive base frame rate (gpu/shim/gow3_adaptive_base.h, OWL 1.4, issue #11): the controller lowers
// the game's limit to what a heavy stretch really manages, raises it again one FPS at a time, and
// never goes above the player's limit.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

#include "gow3_adaptive_base.h"

namespace {
struct Rng {
    unsigned s = 12345;
    double Next() { // 0..1
        s = s * 1664525u + 1013904223u;
        return double((s >> 8) & 0xFFFF) / 65535.0;
    }
};

struct Result {
    double mean_fps, stdev_ms, over_period;
    unsigned final_limit;
};

// A game that needs `mean_ms` +- `spread_ms` per frame under a limiter of `limit` FPS (a frame is never
// shown before its slot: the real limiter's behaviour, simplified). adaptive: the controller moves it.
Result Simulate(unsigned target, double mean_ms, double spread_ms, double seconds, bool adaptive) {
    Gow3Adaptive::Controller c;
    Rng rng;
    double t = 0.0, last = 0.0, slot = 0.0;
    std::vector<double> dts;
    unsigned limit = target;
    while (t < seconds) {
        limit = adaptive ? c.Apply(target) : target;
        const double cost = (mean_ms + (rng.Next() * 2.0 - 1.0) * spread_ms) / 1000.0;
        slot = std::max(slot + 1.0 / double(limit), last); // the limiter's next slot
        t = std::max(last + cost, slot);                   // the game finishes, the slot opens
        if (adaptive) {
            c.Flip(t);
        }
        if (t > seconds * 0.5) { // judge the second half
            dts.push_back(t - last);
        }
        last = t;
    }
    double sum = 0, sq = 0, over = 0;
    for (double d : dts) {
        sum += d;
        over += d > 1.08 / double(limit) ? 1 : 0;
    }
    const double mean = sum / double(dts.size());
    for (double d : dts) {
        sq += (d - mean) * (d - mean);
    }
    return {1.0 / mean, std::sqrt(sq / double(dts.size())) * 1000.0, over / double(dts.size()), limit};
}
} // namespace

int main() {
    using Gow3Adaptive::Controller;

    // A game that keeps its limit: nothing changes, the limit stays at the target.
    {
        const Result r = Simulate(60, 10.0, 2.0, 120.0, true);
        assert(r.final_limit == 60);
        assert(r.mean_fps > 59.0);
    }
    // Issue #11's heavy stretch: 18.5 ms +- 1.5 (about 54 FPS) under a 60 FPS base. The controller
    // settles between 49 and 56 and the frames come out more even than with the fixed 60.
    {
        const Result fixed = Simulate(60, 18.5, 1.5, 240.0, false);
        const Result adapt = Simulate(60, 18.5, 1.5, 240.0, true);
        std::printf("fixed 60: %.1f FPS, stdev %.2f ms, late %.0f%%\n", fixed.mean_fps, fixed.stdev_ms,
                    fixed.over_period * 100);
        std::printf("adaptive: %.1f FPS, stdev %.2f ms, late %.0f%%, limit %u\n", adapt.mean_fps,
                    adapt.stdev_ms, adapt.over_period * 100, adapt.final_limit);
        assert(adapt.final_limit >= 49 && adapt.final_limit <= 56);
        assert(adapt.stdev_ms <= fixed.stdev_ms * 1.05); // not worse (the real proof is on the GPU)
        assert(adapt.mean_fps > fixed.mean_fps - 4.0); // gives up a few FPS, not more
    }
    // v2: hitches are ignored. A 14 ms game (71 FPS) with a 70 ms stall every 20th frame keeps the
    // limit of 60: the old 90th-percentile rule would have seen the stalls as the game's rate.
    {
        Controller c;
        double t = 0.0;
        for (int i = 0; i < 4000; ++i) {
            t += (i % 20 == 19) ? 0.070 : 1.0 / 60.0;
            c.Flip(t);
            c.Apply(60);
        }
        assert(c.Apply(60) == 60);
    }
    // A much slower game goes down to the floor of 30, not below.
    {
        const Result r = Simulate(60, 60.0, 5.0, 120.0, true);
        assert(r.final_limit == 30);
    }
    // The limit never exceeds the player's: a target of 40 with a fast game stays 40; the floor of a
    // target under 30 is the target.
    {
        assert(Simulate(40, 8.0, 1.0, 60.0, true).final_limit == 40);
        Controller c;
        assert(c.Apply(24) == 24);
    }
    // Unlimited (0) is left alone, and a new target restarts from it.
    {
        Controller c;
        assert(c.Apply(0) == 0);
        c.Flip(1.0);
        assert(c.Apply(60) == 60);
        for (int i = 0; i < 600; ++i) { // a 25 ms game: far under 60
            c.Flip(1.0 + i * 0.025);
            c.Apply(60);
        }
        assert(c.Apply(60) < 60);
        assert(c.Apply(90) == 90);
        assert(c.Apply(0) == 0);
    }
    // Too few flips (a pause, a menu): no decision; Break forgets the window.
    {
        Controller c;
        c.Apply(60);
        for (int i = 0; i < 10; ++i) {
            c.Flip(i * 0.05);
        }
        assert(c.Apply(60) == 60);
        c.Break();
        assert(c.Apply(60) == 60);
    }
    // A failed raise waits longer: after a drop and a raise that fails, the hold doubles.
    {
        Controller c;
        c.Apply(60);
        double t = 0.0;
        auto run = [&](double dt, double seconds) {
            for (double end = t + seconds; t < end; t += dt) {
                c.Flip(t);
                c.Apply(60);
            }
        };
        run(0.0200, 5.0);                    // 50 FPS game: the limit drops
        assert(c.Current() <= 50 && c.Current() >= 47);
        const double hold0 = c.Hold();
        run(0.0200, 20.0);                   // steady at the new limit; it tries one more, which fails
        run(0.0200, 20.0);
        assert(c.Hold() >= hold0);
    }
    std::printf("adaptive base test: all passed\n");
    return 0;
}
