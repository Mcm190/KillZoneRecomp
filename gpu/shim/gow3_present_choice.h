// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// gow3 (OWL 1.4): the Auto present mode (vk_swapchain.cpp FindPresentMode) and the swap thread's
// timing (GOW3_PRESENT_TIMING=1, vk_presenter.cpp).
//
// Auto with frame generation and VSync off was Immediate (issue #106: Mailbox drops the generated
// frame). On an RTX 4090 at native 4K with DLSS frame generation, Immediate in a window halved the
// game rate: 32 game FPS instead of 54 with Fifo (63 without frame generation), GPU 48 % busy,
// 100 stalls over 50 ms in 3 min. GOW3_PRESENT_TIMING showed where: each vkQueuePresentKHR call
// (with the queue lock) took ~13 ms, two per game frame, while the spacing wait between them was
// 1-3 ms (owl-tools/research/NATIVE4K-FG120.md). So Auto now uses Fifo for frame generation at
// VSync off as well: no tearing, no dropped generated frames, and the frame limit still sets the
// rate below the refresh. GOW3_FG_PRESENT=immediate gives the old choice (A/B tests); a present
// mode chosen in the settings is kept as it is.
#include <cstdint>
#include <cstdio>

namespace Gow3PresentChoice {

enum class Mode { Fifo, Mailbox, Immediate };

/// The Auto present mode. `fg_immediate`: GOW3_FG_PRESENT=immediate (the choice before this).
inline Mode Auto(bool vsync, bool frame_gen, bool has_mailbox, bool has_immediate,
                 bool fg_immediate = false) {
    if (vsync) {
        return Mode::Fifo;
    }
    if (frame_gen) {
        if (!fg_immediate) {
            return Mode::Fifo;
        }
        return has_immediate ? Mode::Immediate : has_mailbox ? Mode::Mailbox : Mode::Fifo;
    }
    return has_mailbox ? Mode::Mailbox : has_immediate ? Mode::Immediate : Mode::Fifo;
}

/// Swap-thread time per game frame (GOW3_PRESENT_TIMING=1). Only the swap thread writes it.
struct Timing {
    double acquire_ms = 0, submit_ms = 0, present_ms = 0, wait_ms = 0;
    uint32_t frames = 0, presents = 0;

    /// Adds one game frame's numbers; returns true (and prints, then starts over) every `period_s`.
    bool Add(double acquire, double submit, double present, double wait, uint32_t presented,
             double elapsed_s, double period_s = 5.0) {
        acquire_ms += acquire;
        submit_ms += submit;
        present_ms += present;
        wait_ms += wait;
        presents += presented;
        ++frames;
        if (elapsed_s < period_s) {
            return false;
        }
        const double n = frames ? double(frames) : 1.0;
        std::printf("Present timing: per game frame %.2f ms acquire, %.2f ms submit, %.2f ms present "
                    "call (with the queue lock), %.2f ms spacing wait; %.2f presents, %u frames\n",
                    acquire_ms / n, submit_ms / n, present_ms / n, wait_ms / n, presents / n,
                    frames);
        *this = {};
        return true;
    }
};

} // namespace Gow3PresentChoice
