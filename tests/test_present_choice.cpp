// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4): the Auto present mode and the swap thread's timing summary (gow3_present_choice.h).
#include <cassert>
#include <cstdio>
#include "gow3_present_choice.h"

int main() {
    using Gow3PresentChoice::Auto;
    using Mode = Gow3PresentChoice::Mode;

    // VSync on: Fifo, with and without frame generation.
    assert(Auto(true, false, true, true) == Mode::Fifo);
    assert(Auto(true, true, true, true) == Mode::Fifo);
    assert(Auto(true, true, true, true, true) == Mode::Fifo);

    // VSync off, no frame generation: unchanged (Mailbox, else Immediate, else Fifo).
    assert(Auto(false, false, true, true) == Mode::Mailbox);
    assert(Auto(false, false, false, true) == Mode::Immediate);
    assert(Auto(false, false, false, false) == Mode::Fifo);

    // VSync off with frame generation: Fifo now (Immediate halved the game rate at native 4K,
    // Mailbox drops generated frames), whatever the driver offers.
    assert(Auto(false, true, true, true) == Mode::Fifo);
    assert(Auto(false, true, false, true) == Mode::Fifo);
    assert(Auto(false, true, true, false) == Mode::Fifo);

    // GOW3_FG_PRESENT=immediate: the choice before (Immediate, else Mailbox, else Fifo).
    assert(Auto(false, true, true, true, true) == Mode::Immediate);
    assert(Auto(false, true, true, false, true) == Mode::Mailbox);
    assert(Auto(false, true, false, false, true) == Mode::Fifo);
    // ... and it changes nothing without frame generation.
    assert(Auto(false, false, true, true, true) == Mode::Mailbox);

    // The timing summary prints once per period, as means per game frame, and starts over.
    Gow3PresentChoice::Timing timing;
    assert(!timing.Add(0.1, 0.2, 26.0, 1.0, 2, 1.0));
    assert(timing.frames == 1 && timing.presents == 2);
    assert(!timing.Add(0.1, 0.2, 28.0, 3.0, 2, 4.9));
    assert(timing.frames == 2 && timing.present_ms == 54.0);
    assert(timing.Add(0.1, 0.2, 27.0, 2.0, 1, 5.0));
    assert(timing.frames == 0 && timing.presents == 0 && timing.present_ms == 0.0);

    std::puts("present-choice-test: ok");
    return 0;
}
