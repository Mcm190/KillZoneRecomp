// gow3 (OWL, issue #22): the stream-out write-back ring size.
// Build: clang++ -std=c++20 -O2 -Wall -Wextra -Werror -Igpu/shim tests/test_streamout_ring.cpp -o out/streamout-ring-test
#include <cstdio>
#include <cstdlib>

#include "gow3_streamout_ring.h"

static int failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

int main() {
    using namespace Gow3StreamOutRing;
    constexpr std::uint64_t MiB = 1ull << 20;
    Check(BytesFrom(nullptr) == 8 * MiB, "unset: 8 MiB");
    Check(BytesFrom("") == 8 * MiB, "empty: 8 MiB");
    Check(BytesFrom("64") == 64 * MiB, "64");
    Check(BytesFrom("128") == 128 * MiB, "128");
    Check(BytesFrom("256") == 256 * MiB, "256: the largest");
    Check(BytesFrom("7") == 8 * MiB, "7: below the smallest -> default");
    Check(BytesFrom("257") == 8 * MiB, "257: too large -> default");
    Check(BytesFrom("0") == 8 * MiB, "0 -> default");
    Check(BytesFrom("-8") == 8 * MiB, "negative -> default");
    Check(BytesFrom("16x") == 8 * MiB, "junk after the number -> default");
    Check(BytesFrom("abc") == 8 * MiB, "junk -> default");
    Check(BytesFrom("99999999999999999999999") == 8 * MiB, "overflow -> default");
    // Each eighth of the ring must hold the largest capture, as with the 8 MiB ring (1 MiB parts,
    // 2 MiB captures spanning up to three parts): the smallest ring keeps that.
    Check(BytesFrom("8") / 4 == MaxCaptureBytes, "8 MiB ring: the capture limit is a quarter of it, as before");
    Check(MaxCaptureBytes <= BytesFrom(nullptr) / 4, "the ring holds four of the largest captures");
    // Ring::Take with a fake scheduler: ticks are submissions; `done` is the last one the GPU
    // finished, `cur` the one being recorded (never free); flush() submits it; wait() flushes
    // when needed and finishes everything.
    struct Fake {
        std::uint64_t done = 0, cur = 1;
        int waits = 0, flushes = 0;
    };
    auto take = [](Ring& r, Fake& f, std::uint64_t size, bool* waited, bool* flushed) {
        return r.Take(
            size, [&](std::uint64_t t) { return t <= f.done; },
            [&](std::uint64_t t) {
                ++f.waits;
                if (t >= f.cur) {
                    ++f.cur;
                }
                f.done = f.cur - 1;
            },
            [&] {
                ++f.flushes;
                ++f.cur;
            },
            [&] { return f.cur; }, waited, flushed);
    };
    {
        // Many captures into one part while recording: each later one submits the one before
        // (its write-back can then run) and never waits for the GPU (OWL 1.4 waited each time).
        Ring r{8 * MiB};
        Fake f;
        bool waited = true, flushed = false;
        std::uint64_t last = 0;
        for (int i = 0; i < 100; ++i) {
            const std::uint64_t at = take(r, f, 768, &waited, &flushed);
            Check(!waited, "same lap: no wait");
            Check(flushed == (i > 0), "same lap: the previous capture is submitted");
            Check(i == 0 || at > last, "same lap: new bytes each time");
            Check(at % 256 == 0, "256-byte aligned");
            last = at;
        }
        Check(f.waits == 0 && f.flushes == 99, "no waits, one submission per later capture");
    }
    {
        // Same lap, the part's last copy already submitted but not finished: nothing to do.
        Ring r{8 * MiB};
        Fake f;
        bool waited = false, flushed = false;
        take(r, f, 768, &waited, &flushed);
        ++f.cur; // submitted by someone else; GPU not done (done = 0)
        take(r, f, 768, &waited, &flushed);
        Check(!waited && !flushed, "submitted, same lap: neither wait nor flush");
    }
    {
        // A lap coming back to a part whose copies are not done waits once; finished parts don't.
        Ring r{8 * MiB};
        Fake f;
        bool waited = false, flushed = false;
        for (int i = 0; i < 8; ++i) {
            take(r, f, MiB, &waited, &flushed); // one capture per part
        }
        Check(f.waits == 0, "first lap: no waits");
        f.cur += 1; // all submitted, none finished
        take(r, f, MiB, &waited, &flushed); // lap 2, part 0 holds an unfinished copy
        Check(waited && f.waits == 1, "lap 2 into an unfinished part waits");
        Check(f.done >= 1, "after the wait the part's copies are done");
        take(r, f, MiB, &waited, &flushed); // part 1: done by now
        Check(!waited && f.waits == 1, "lap 2 into a finished part: no wait");
    }
    {
        // A capture spanning parts checks each; the end of the ring starts a new lap.
        Ring r{8 * MiB};
        Fake f;
        bool waited = false, flushed = false;
        Check(take(r, f, 2 * MiB, &waited, &flushed) == 0, "first at 0");
        Check(take(r, f, 2 * MiB, &waited, &flushed) == 2 * MiB, "next at 2 MiB");
        Check(take(r, f, 3 * MiB, &waited, &flushed) == 4 * MiB, "3 MiB at 4 MiB");
        f.done = f.cur;
        ++f.cur; // the GPU finished everything
        const std::uint64_t at = take(r, f, 2 * MiB, &waited, &flushed); // 7 + 2 > 8: wraps
        Check(at == 0 && r.lap == 2, "wraps to a new lap");
        Check(!waited && !flushed, "finished parts: nothing to do");
    }
    {
        // The default ring: Killzone's captures (<= 768 bytes, ~1-2 a frame) never wait, laps included.
        Ring r{BytesFrom(nullptr)};
        Fake f;
        bool waited = false, flushed = false;
        for (int frame = 0; frame < 200000; ++frame) {
            take(r, f, 768, &waited, &flushed);
            take(r, f, 768, &waited, &flushed);
            f.done = f.cur > 3 ? f.cur - 3 : 0; // GPU three submissions behind
            ++f.cur;
        }
        Check(f.waits == 0, "8 MiB ring, 400000 captures, GPU 3 submissions behind: no waits");
        Check(r.lap > 1, "the ring lapped during the test");
    }
    if (failures) {
        return 1;
    }
    std::printf("PASS: stream-out write-back ring (size, laps, waits)\n");
    return 0;
}
