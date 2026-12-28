// gow3 (B56): GOW3_PIN that lets go while another program is busy on a pinned core
// (gpu/shim/gow3_pin_watch.h): when it lets go, when and how the pins are tried again (look,
// then pin), how the waits grow when a try fails, the GOW3_PIN values and the statistics line.
// On Windows also the cycle counters the watcher subtracts.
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
static Action Feed(State& s, const Limits& l, int count, double seconds, double worst, double hot, double whole) {
    for (int i = 0; i < count; ++i) {
        const Action a = Step(s, l, seconds, worst, hot, whole);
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
    Check("other share: own larger than busy (a thread that ran elsewhere, a new thread) is 0",
          OtherPercent(900, 1000, 1000) == 0.0 && OtherPercent(900, ~0ull, 1000) == 0.0);
    Check("other share: an empty reading is 0", OtherPercent(5, 0, 0) == 0.0);
    Check("busy cycles: two CPUs, a quarter idle", BusyCycles(1000, 2, 500) == 1500);
    Check("busy cycles: counters that disagree a little give 0, never a wrap",
          BusyCycles(1000, 2, 2003) == 0 && BusyCycles(1000, 2, ~0ull) == 0);
    Check("a core that is all other programs' beside a thread at 72%: 128% of one CPU",
          OtherPercent(BusyCycles(1000, 2, 0), 720, 1000) == 128.0);

    // Play with nothing else started (block s5, GOW3_PIN=hold: 22-61% in a window, single
    // readings to 80%): never lets go.
    {
        State s;
        Check("normal play: 10 minutes at 61% keep the pins",
              Feed(s, l, 2400, 0.25, 61.0, 120.0, 240.0) == Action::None && s.phase == Pins::Held &&
                  s.let_go == 0);
        Check("normal play: readings of 84% keep the pins",
              Feed(s, l, 40, 0.25, 84.0, 150.0, 240.0) == Action::None && s.phase == Pins::Held);
        Check("pinned: readings every 250 ms", PeriodMs(s, l) == 250);
    }
    // One reading over the limit is not enough; two in a row are.
    {
        State s;
        Check("one busy reading keeps the pins", Step(s, l, 0.25, 128.0, 400.0, 550.0) == Action::None);
        Check("a quiet reading in between starts the count again",
              Step(s, l, 0.25, 40.0, 80.0, 240.0) == Action::None &&
                  Step(s, l, 0.25, 128.0, 400.0, 550.0) == Action::None);
        Check("the second busy reading in a row lets go",
              Step(s, l, 0.25, 128.0, 400.0, 550.0) == Action::LetGo && s.phase == Pins::Free && s.let_go == 1);
        Check("it remembers the load: whole PC 550%, pinned cores 400%", s.level == 550.0 && s.offender == 400.0);
        Check("let go: readings once a second, 5 s of calm wanted, tried after 30 s in any case",
              PeriodMs(s, l) == 1000 && s.need == 5.0 && s.probe == 30.0);

        // The load stays (the four processes of blocks s4 and s5): nothing for 29 s, then a look.
        Check("the same load for 29 s: nothing", Feed(s, l, 29, 1.0, 0.0, 0.0, 550.0) == Action::None);
        Check("at 30 s: a look, whatever the load",
              Step(s, l, 1.0, 0.0, 0.0, 550.0) == Action::Look && s.phase == Pins::Look && s.looks == 1);
        Check("looking: one reading of 250 ms", PeriodMs(s, l) == 250);
        Check("the look finds a core busy beyond its GPU thread's work: away again, both waits double",
              Step(s, l, 0.25, 128.0, 250.0, 550.0) == Action::Away && s.phase == Pins::Free && s.away == 1 &&
                  s.need == 10.0 && s.probe == 60.0);
        Check("that was no pin and no new let-go", s.pins == 0 && s.let_go == 1);
        Check("the load it remembers is still the first one", s.level == 550.0 && s.offender == 400.0);
        Check("the same load for 59 s more: nothing", Feed(s, l, 59, 1.0, 0.0, 0.0, 550.0) == Action::None);
        Check("at 60 s the next look, busy again: waits 20 s and 120 s",
              Step(s, l, 1.0, 0.0, 0.0, 550.0) == Action::Look &&
                  Step(s, l, 0.25, 128.0, 250.0, 550.0) == Action::Away && s.need == 20.0 && s.probe == 120.0);

        // The load drops, but by less than half of what was on the pinned cores (550 - 400/2 = 350).
        Check("a drop to 360% is not calm", Feed(s, l, 60, 1.0, 0.0, 0.0, 360.0) == Action::None && s.calm == 0.0);
        // Calm, a busy second, calm again: the count starts over.
        Check("19 s of calm at a 20 s wait: not yet", Feed(s, l, 19, 1.0, 0.0, 0.0, 240.0) == Action::None);
        Check("a busy second in between", Step(s, l, 1.0, 0.0, 0.0, 550.0) == Action::None && s.calm == 0.0);
        Check("19 s of calm again: not yet", Feed(s, l, 19, 1.0, 0.0, 0.0, 240.0) == Action::None);
        Check("the twentieth calm second in a row: a look", Step(s, l, 1.0, 0.0, 0.0, 240.0) == Action::Look);
        Check("the look finds the cores free: pins back",
              Step(s, l, 0.25, 40.0, 80.0, 240.0) == Action::Pin && s.phase == Pins::Held && s.pins == 1);
        Check("fresh pins: readings every 125 ms", PeriodMs(s, l) == 125);

        // The GPU thread was elsewhere during the look, so the look saw too little: the exact
        // reading right after pinning lets go on one reading, and the waits double again.
        Check("fresh pins and a busy core: one reading lets go",
              Step(s, l, 0.125, 128.0, 400.0, 550.0) == Action::LetGo && s.need == 40.0 && s.probe == 240.0 &&
                  s.let_go == 2);
        bool capped = true;
        for (int round = 0; round < 2; ++round) {
            capped = capped && Feed(s, l, 300, 1.0, 0.0, 0.0, 240.0) == Action::Look;
            capped = capped && Step(s, l, 0.25, 40.0, 80.0, 240.0) == Action::Pin;
            capped = capped && Step(s, l, 0.125, 128.0, 400.0, 550.0) == Action::LetGo && s.need == 60.0 &&
                     s.probe == 240.0;
        }
        Check("the waits stop at 60 s of calm and 240 s", capped);
        Check("59 s of calm at a 60 s wait: not yet", Feed(s, l, 59, 1.0, 0.0, 0.0, 240.0) == Action::None);
        Check("60 s: a look, then pins", Step(s, l, 1.0, 0.0, 0.0, 240.0) == Action::Look &&
                                             Step(s, l, 0.25, 40.0, 80.0, 240.0) == Action::Pin);

        // After the first second two readings are needed again; a pin that held 30 s starts at
        // 5 s and 30 s again.
        Check("the pins hold for 40 s",
              Feed(s, l, 160, 0.25, 40.0, 80.0, 240.0) == Action::None && s.phase == Pins::Held);
        Check("then busy: two readings, and the waits are 5 s and 30 s again",
              Step(s, l, 0.25, 128.0, 128.0, 370.0) == Action::None &&
                  Step(s, l, 0.25, 128.0, 128.0, 370.0) == Action::LetGo && s.need == 5.0 && s.probe == 30.0);
    }
    // The PC's other load grew while the pins were let go (or what set them off was never part
    // of it): no calm by the remembered load, the look at 30 s brings the pins back all the same.
    {
        State s;
        Feed(s, l, 2, 0.25, 90.0, 90.0, 240.0);
        Check("never calm by the remembered load (240 - 45 = 195%)",
              s.phase == Pins::Free && Feed(s, l, 29, 1.0, 0.0, 0.0, 250.0) == Action::None && s.calm == 0.0);
        Check("the look at 30 s and free cores: pins back",
              Step(s, l, 1.0, 0.0, 0.0, 250.0) == Action::Look && Step(s, l, 0.25, 40.0, 80.0, 250.0) == Action::Pin);
    }
    // A small offender on a busy PC: level 240%, 90% of it on a pinned core. 240 - 45 = 195%.
    {
        State s;
        Feed(s, l, 2, 0.25, 90.0, 90.0, 240.0);
        Check("197% is not calm, 195% is", Feed(s, l, 20, 1.0, 0.0, 0.0, 197.0) == Action::None &&
                                               Feed(s, l, 5, 1.0, 0.0, 0.0, 195.0) == Action::Look);
    }
    // Nearly everything was on the pinned cores (level 90%, offender 90%): the limit does not go
    // under the let-go limit itself (85%), so 80% on the whole PC is calm.
    {
        State s;
        Feed(s, l, 2, 0.25, 90.0, 90.0, 90.0);
        Check("whole PC under the let-go limit is calm",
              s.phase == Pins::Free && Feed(s, l, 4, 1.0, 0.0, 0.0, 80.0) == Action::None &&
                  Step(s, l, 1.0, 0.0, 0.0, 80.0) == Action::Look);
    }
    // At the start (never pinned again) one busy reading in the first second is not enough.
    {
        State s;
        Check("at the start one busy reading keeps the pins",
              Step(s, l, 0.25, 200.0, 300.0, 600.0) == Action::None && s.phase == Pins::Held);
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
    // The cycle counters: idle cycles of every logical CPU that only go up, never more busy
    // cycles on a CPU than the reading is long, and this thread's work shows in its own counter
    // (read through a handle the thread duplicated, as PinHot's threads do) and in the process's.
    {
        HANDLE own = nullptr;
        const bool duplicated = DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &own,
                                                0, FALSE, DUPLICATE_SAME_ACCESS);
        std::vector<unsigned long long> idle0, idle1;
        ULONG64 thread0 = 0, thread1 = 0, process0 = 0, process1 = 0;
        const unsigned long long clock0 = __rdtsc();
        const bool read0 = ReadIdleCycles(idle0) && duplicated && QueryThreadCycleTime(own, &thread0) &&
                           QueryProcessCycleTime(GetCurrentProcess(), &process0);
        volatile unsigned long long sink = 0;
        const DWORD start = GetTickCount();
        while (GetTickCount() - start < 300) {
            sink = sink + 1;
        }
        const unsigned long long clock1 = __rdtsc();
        const bool read1 = ReadIdleCycles(idle1) && duplicated && QueryThreadCycleTime(own, &thread1) &&
                           QueryProcessCycleTime(GetCurrentProcess(), &process1);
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
        Check("the process's cycles hold the thread's", read0 && read1 && process1 - process0 >= worked / 2);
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
