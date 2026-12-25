// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// gow3 (OWL 1.4): the wait between a generated frame and the game's own on the present (swap) thread.
//
// Presenter::Present shows the generated frame(s), then the game's own, spread over the game's frame
// interval: it waits interval / (generated + 1) before each later present. That interval is measured
// on the same thread, between the starts of Present, so the wait is part of what it measures. When
// every present is slow and the swap thread becomes the bottleneck, the loop settles where the wait
// is half the interval (2x): interval = 2 x the presents' own time, and the game runs at half its
// rate. Seen at native 4K with DLSS frame generation and the immediate present mode on an RTX 4090:
// 30 game FPS instead of 54 (fifo) / 63 (no frame generation), GPU 47 % busy
// (owl-tools/research/NATIVE4K-FG120.md). A newer game frame already queued for the swap thread is
// exactly that case: the presents then go out without the wait (the game never waits for generated
// frames). GOW3_FG_SPACING=always keeps the old behaviour, for A/B tests.
//
// GOW3_PRESENT_TIMING=1 prints, every 5 s, where the swap thread's time went per game frame
// (acquire, submit, present call, spacing wait, waits skipped), to verify the cause on a PC.
#include <atomic>
#include <cstdint>
#include <cstdio>

namespace Gow3FgSpacing {

/// Work handed to the swap thread and not yet taken (videoout driver RunPresenter / SwapThread).
inline std::atomic<uint32_t> swap_backlog{0};

/// Whether Present waits before its next present: only while nothing newer waits for the swap
/// thread, unless `always` (GOW3_FG_SPACING=always).
inline bool ShouldWait(uint32_t backlog, bool always) {
    return always || backlog == 0;
}

/// Swap-thread time per game frame (GOW3_PRESENT_TIMING=1). Only the swap thread writes it.
struct Timing {
    double acquire_ms = 0, submit_ms = 0, present_ms = 0, wait_ms = 0;
    uint32_t frames = 0, presents = 0, skipped = 0;

    /// Adds one game frame's numbers; returns true (and prints, then starts over) every `period_s`.
    bool Add(double acquire, double submit, double present, double wait, uint32_t presented,
             uint32_t waits_skipped, double elapsed_s, double period_s = 5.0) {
        acquire_ms += acquire;
        submit_ms += submit;
        present_ms += present;
        wait_ms += wait;
        presents += presented;
        skipped += waits_skipped;
        ++frames;
        if (elapsed_s < period_s) {
            return false;
        }
        const double n = frames ? double(frames) : 1.0;
        std::printf("Present timing: per game frame %.2f ms acquire, %.2f ms submit, %.2f ms present "
                    "call, %.2f ms spacing wait; %.2f presents, %u waits skipped (newer frame "
                    "queued), %u frames\n",
                    acquire_ms / n, submit_ms / n, present_ms / n, wait_ms / n, presents / n,
                    skipped, frames);
        *this = {};
        return true;
    }
};

} // namespace Gow3FgSpacing
