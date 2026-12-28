// gow3 (B56): GOW3_PIN that lets go while another program is busy on a pinned core
// (gpu/shim/gow3_pin_watch.h): when it lets go, when it looks at the cores again, when the pins
// come back, how the waits grow, the GOW3_PIN values and the statistics line. On Windows also
// the cycle counters the watcher subtracts.
#include <cstdio>
#include <cstring>
#include <vector>
#include "gow3_pin_watch.h"

using namespace Gow3PinWatch;

static int failures = 0;
static void Check(const char* name, bool ok) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", name);
    failures += !ok;
}

/// Feeds the same reading `count` times; returns the first action that is not None (and stops).
static Action Feed(State& s, const Limits& l, int count, double seconds, bool full) {
    for (int i = 0; i < count; ++i) {
        const Action a = Step(s, l, seconds, full);
        if (a != Action::None) {
            return a;
        }
    }
    return Action::None;
}

int main() {
    const Limits l;
    // GOW3_PIN values.
    Check("GOW3_PIN unset, 1, on: pins that let go",
          ModeFrom(nullptr) == Mode::Auto && ModeFrom("") == Mode::Auto && ModeFrom("1") == Mode::Auto &&
              ModeFrom("on") == Mode::Auto);
    Check("GOW3_PIN=0: off", ModeFrom("0") == Mode::Off);
    Check("GOW3_PIN=hold, Hold, 2: pins that stay",
          ModeFrom("hold") == Mode::Hold && ModeFrom("Hold") == Mode::Hold && ModeFrom("2") == Mode::Hold);

    // What others took of a core: busy minus own, of the reading's length.
    Check("other share: half a CPU", OtherPercent(1500, 1000, 1000) == 50.0);
    Check("other share: two CPUs busy beside the thread", OtherPercent(3000, 1000, 1000) == 200.0);
    Check("other share: own larger than busy (a new thread) is 0",
          OtherPercent(900, 1000, 1000) == 0.0 && OtherPercent(900, ~0ull, 1000) == 0.0);
    Check("other share: an empty reading is 0", OtherPercent(5, 0, 0) == 0.0);
    Check("busy cycles: two CPUs, a quarter idle", BusyCycles(1000, 2, 500) == 1500);
    Check("busy cycles: counters that disagree a little give 0, never a wrap",
          BusyCycles(1000, 2, 2003) == 0 && BusyCycles(1000, 2, ~0ull) == 0);
    Check("a core that is all other programs' beside a thread at 72%: 128% of one CPU",
          OtherPercent(BusyCycles(1000, 2, 0), 720, 1000) == 128.0);
    Check("the look: no thread of the game on the core, both hardware threads busy is 200%",
          OtherPercent(BusyCycles(1000, 2, 0), 0, 1000) == 200.0);
    Check("idle share: one hardware thread busy, the other at 72%", IdlePercent(1000, 2, 1720) == 28.0);
    Check("idle share: more work than the core holds is 0", IdlePercent(1000, 2, 2720) == 0.0);

    // A full core, with what blocks s5 and s6 measured with the pins held (other programs'
    // share, idle share; a GPU thread uses about 73% of one hardware thread at the 60 FPS cap).
    Check("play, nothing else started (61%, and 102% in one reading): not full",
          !Full(l, 61.0, 66.0) && !Full(l, 102.0, 25.0));
    Check("one busy process on the second hardware thread (96%, and 115% in one reading): not full",
          !Full(l, 96.0, 31.0) && !Full(l, 115.0, 12.0));
    Check("four processes on two cores (128% at the start, 153-194% later): full",
          Full(l, 128.0, 0.0) && Full(l, 153.0, 0.0) && Full(l, 194.0, 0.0));
    Check("a level load with the GPU thread idle (136% in one reading): not full", !Full(l, 136.0, 59.0));
    Check("a GPU thread busy all the time beside two busy processes (100%): full", Full(l, 100.0, 0.0));
    Check("a core all its own thread's (no second hardware thread, 28% others): not full", !Full(l, 28.0, 0.0));
    Check("the limits: 5% idle and 95% others is full, 5.1% or 94.9% is not",
          Full(l, 95.0, 5.0) && !Full(l, 95.0, 5.1) && !Full(l, 94.9, 5.0));
    // The look: the core without the game, plus the GPU thread's work wherever it ran.
    Check("the look: two busy processes and a thread at 72% would be full",
          Full(l, OtherPercent(BusyCycles(1000, 2, 0), 0, 1000), IdlePercent(1000, 2, 2000 + 720)));
    Check("the look: one busy process and a thread at 72% would not",
          !Full(l, OtherPercent(BusyCycles(1000, 2, 1000), 0, 1000), IdlePercent(1000, 2, 1000 + 720)));
    Check("the look: one busy process and a thread busy all the time would be full",
          Full(l, OtherPercent(BusyCycles(1000, 2, 1000), 0, 1000), IdlePercent(1000, 2, 1000 + 1000)));

    // Readings that are not full never let go.
    {
        State s;
        Check("10 minutes without a full reading keep the pins",
              Feed(s, l, 2400, 0.25, false) == Action::None && s.phase == Pins::Held && s.let_go == 0);
        Check("pinned: readings every 250 ms", PeriodMs(s, l) == 250);
    }
    // One full reading is not enough; two in a row are.
    {
        State s;
        Check("one full reading keeps the pins", Step(s, l, 0.25, true) == Action::None);
        Check("the next reading comes after 125 ms", PeriodMs(s, l) == 125);
        Check("a reading that is not full starts the count again",
              Step(s, l, 0.125, false) == Action::None && PeriodMs(s, l) == 250 &&
                  Step(s, l, 0.25, true) == Action::None);
        Check("the second full reading in a row lets go",
              Step(s, l, 0.125, true) == Action::LetGo && s.phase == Pins::Free && s.let_go == 1);
        Check("let go: a reading a second, the first look after 5 s", PeriodMs(s, l) == 1000 && s.wait == 5.0);

        // The load stays (the four processes of blocks s4 to s6): looks that find it, further apart.
        Check("4 s: nothing, whatever the reading", Feed(s, l, 4, 1.0, true) == Action::None);
        Check("5 s: a look", Step(s, l, 1.0, false) == Action::Look && s.phase == Pins::Look && s.looks == 1);
        Check("the look is one reading of 250 ms", PeriodMs(s, l) == 250);
        Check("it finds a core full: away again, the next look after 10 s",
              Step(s, l, 0.25, true) == Action::Away && s.phase == Pins::Free && s.away == 1 && s.wait == 10.0);
        Check("that was no pin and no new let-go", s.pins == 0 && s.let_go == 1);
        Check("9 s: nothing", Feed(s, l, 9, 1.0, false) == Action::None);
        bool grows = Step(s, l, 1.0, false) == Action::Look && Step(s, l, 0.25, true) == Action::Away && s.wait == 20.0;
        grows = grows && Feed(s, l, 19, 1.0, false) == Action::None && Step(s, l, 1.0, false) == Action::Look &&
                Step(s, l, 0.25, true) == Action::Away && s.wait == 30.0;
        grows = grows && Feed(s, l, 29, 1.0, false) == Action::None && Step(s, l, 1.0, false) == Action::Look &&
                Step(s, l, 0.25, true) == Action::Away && s.wait == 30.0;
        Check("the next looks after 10, 20, 30 and 30 s", grows);

        // The load is gone.
        Check("the look after it finds no core full: pins back",
              Feed(s, l, 29, 1.0, false) == Action::None && Step(s, l, 1.0, false) == Action::Look &&
                  Step(s, l, 0.25, false) == Action::Pin && s.phase == Pins::Held && s.pins == 1);
        Check("the seconds without pins count through the looks: 5+10+20+30+30 and five looks",
              s.out > 96.24 && s.out < 96.26);
        Check("fresh pins: readings every 125 ms", PeriodMs(s, l) == 125);

        // A load that is only there with the GPU thread on its core: the reading right after
        // pinning lets go by itself, and the first wait doubles each time.
        Check("fresh pins and a full core: one reading lets go, the look after 10 s",
              Step(s, l, 0.125, true) == Action::LetGo && s.first == 10.0 && s.wait == 10.0 && s.let_go == 2 &&
                  s.out == 0.0);
        const double firsts[] = {20.0, 30.0, 30.0};
        bool doubled = true;
        for (const double first : firsts) {
            doubled = doubled && Feed(s, l, 40, 1.0, false) == Action::Look && Step(s, l, 0.25, false) == Action::Pin;
            // It holds for 10 s this time, then two full readings.
            doubled = doubled && Feed(s, l, 40, 0.25, false) == Action::None;
            doubled = doubled && Step(s, l, 0.25, true) == Action::None && Step(s, l, 0.125, true) == Action::LetGo;
            doubled = doubled && s.first == first && s.wait == first;
        }
        Check("pins that last under 30 s: the first wait doubles to 20, 30 and stays at 30 s", doubled);
        Check("29 s at a 30 s wait: not yet", Feed(s, l, 29, 1.0, false) == Action::None);
        Check("30 s: a look, then pins",
              Step(s, l, 1.0, false) == Action::Look && Step(s, l, 0.25, false) == Action::Pin);

        // After the first second two readings are needed again; a pin that held 30 s starts
        // at 5 s again.
        Check("the pins hold for 40 s", Feed(s, l, 160, 0.25, false) == Action::None && s.phase == Pins::Held);
        Check("then full: two readings, and the first look is after 5 s again",
              Step(s, l, 0.25, true) == Action::None && Step(s, l, 0.125, true) == Action::LetGo && s.first == 5.0 &&
                  s.wait == 5.0);
        // A look that finds a core full does not change the first wait of the next let-go.
        Check("full looks grow this wait only",
              Feed(s, l, 5, 1.0, false) == Action::Look && Step(s, l, 0.25, true) == Action::Away && s.wait == 10.0 &&
                  s.first == 5.0);
    }
    // At the start (never pinned again) one full reading in the first second is not enough.
    {
        State s;
        Check("at the start one full reading keeps the pins",
              Step(s, l, 0.25, true) == Action::None && s.phase == Pins::Held);
    }

    // The statistics line, as abtable.py reads it.
    {
        Figures f;
        f.held_s = 42.5;
        f.free_s = 17.5;
        f.other_mean = 3.6;
        f.other_max = 212.4;
        f.let_go = 1;
        f.let_go_run = 3;
        char text[320];
        Format(text, sizeof(text), f);
        Check("statistics line",
              !std::strcmp(text, "Thread pinning: held 42.5 of 60.0 s; other programs on the GPU threads' cores: "
                                 "busiest core mean 4% of one CPU, highest reading 212%; let go 1 times (3 in the "
                                 "run)"));
        f.mode = Mode::Hold;
        Format(text, sizeof(text), f);
        Check("statistics line says GOW3_PIN=hold", std::strstr(text, "of 60.0 s (GOW3_PIN=hold);") != nullptr);
    }

#ifdef _WIN32
    // The cycle counters: idle cycles of every logical CPU that only go up, never more idle
    // cycles on a CPU than the reading is long, and this thread's work shows in its own counter
    // (read through a handle the thread duplicated, as PinHot's threads do).
    {
        HANDLE own = nullptr;
        const bool duplicated = DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &own,
                                                0, FALSE, DUPLICATE_SAME_ACCESS);
        std::vector<unsigned long long> idle0, idle1;
        ULONG64 thread0 = 0, thread1 = 0;
        const unsigned long long clock0 = __rdtsc();
        const bool read0 = ReadIdleCycles(idle0) && duplicated && QueryThreadCycleTime(own, &thread0);
        volatile unsigned long long sink = 0;
        const DWORD start = GetTickCount();
        while (GetTickCount() - start < 300) {
            sink = sink + 1;
        }
        const unsigned long long clock1 = __rdtsc();
        const bool read1 = ReadIdleCycles(idle1) && duplicated && QueryThreadCycleTime(own, &thread1);
        SYSTEM_INFO info{};
        GetSystemInfo(&info);
        Check("idle cycles: one counter per logical CPU",
              read0 && read1 && idle0.size() == idle1.size() && idle0.size() >= 1 &&
                  idle0.size() <= info.dwNumberOfProcessors);
        const unsigned long long length = clock1 - clock0;
        bool forward = read0 && read1 && clock1 > clock0;
        for (std::size_t i = 0; forward && i < idle0.size(); ++i) {
            // Idle for no longer than the reading (the two counters are read a moment apart).
            forward = idle1[i] >= idle0[i] && idle1[i] - idle0[i] <= length + length / 20;
        }
        Check("idle cycles: only up, and by no more than the reading's length", forward);
        const unsigned long long worked = thread1 - thread0;
        // At idle priority on a busy PC it may get little of the 300 ms, but never more than all.
        Check("thread cycles through a duplicated handle: some of the 300 ms, never more",
              read0 && read1 && thread1 > thread0 && worked <= length + length / 20);
        if (own) {
            CloseHandle(own);
        }
    }
#endif
    if (failures) {
        std::printf("FAIL: %d pin watcher checks\n", failures);
        return 1;
    }
    std::printf("PASS: GOW3_PIN lets go for other programs and comes back (decisions, line%s)\n",
#ifdef _WIN32
                ", cycle counters"
#else
                ""
#endif
    );
    return 0;
}
