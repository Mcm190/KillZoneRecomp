// gow3 (B56): GOW3_PIN that lets go while another program is busy on a pinned core
// (gpu/shim/gow3_pin_watch.h): when it lets go, when the pins come back, how the wait grows
// when a pin does not hold, the GOW3_PIN values and the statistics line. On Windows also the
// per-CPU reading the watcher subtracts from.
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
    Check("other share: own larger than busy (tick rounding, a new thread) is 0",
          OtherPercent(900, 1000, 1000) == 0.0 && OtherPercent(900, ~0ull, 1000) == 0.0);
    Check("other share: an empty reading is 0", OtherPercent(5, 0, 0) == 0.0);

    // A quiet PC (this one between blocks: 5-30% of a CPU on the busiest pinned core): never lets go.
    {
        State s;
        Check("quiet: 10 minutes at 30% keep the pins",
              Feed(s, l, 2400, 0.25, 30.0, 60.0, 200.0) == Action::None && s.pinned && s.let_go == 0);
        Check("quiet: readings every 250 ms", PeriodMs(s, l) == 250);
    }
    // One reading over the limit is not enough; two in a row are.
    {
        State s;
        Check("one busy reading keeps the pins", Step(s, l, 0.25, 200.0, 400.0, 550.0) == Action::None);
        Check("a quiet reading in between starts the count again",
              Step(s, l, 0.25, 10.0, 20.0, 150.0) == Action::None &&
                  Step(s, l, 0.25, 200.0, 400.0, 550.0) == Action::None);
        Check("the second busy reading in a row lets go",
              Step(s, l, 0.25, 200.0, 400.0, 550.0) == Action::LetGo && !s.pinned && s.let_go == 1);
        Check("it remembers the load: whole PC 550%, pinned cores 400%", s.level == 550.0 && s.offender == 400.0);
        Check("let go: readings once a second, 5 s of calm wanted", PeriodMs(s, l) == 1000 && s.need == 5.0);

        // The load stays (the four processes of block s4): the pins stay off.
        Check("the same load for 10 minutes: no pins", Feed(s, l, 600, 1.0, 0.0, 0.0, 550.0) == Action::None);
        // It drops, but by less than half of what was on the pinned cores (550 - 400/2 = 350).
        Check("a drop to 360%: no pins", Feed(s, l, 60, 1.0, 0.0, 0.0, 360.0) == Action::None);
        // Calm for 4 s, then busy again: the count starts over.
        Check("4 s of calm: not yet", Feed(s, l, 4, 1.0, 0.0, 0.0, 150.0) == Action::None);
        Check("a busy second in between", Step(s, l, 1.0, 0.0, 0.0, 550.0) == Action::None && s.calm == 0.0);
        Check("4 s of calm again: not yet", Feed(s, l, 4, 1.0, 0.0, 0.0, 150.0) == Action::None);
        Check("the fifth calm second in a row: pins back",
              Step(s, l, 1.0, 0.0, 0.0, 150.0) == Action::Pin && s.pinned && s.pins == 1);
        Check("fresh pins: readings every 125 ms", PeriodMs(s, l) == 125);

        // The cores are still busy: one reading is enough now, and the wait doubles.
        Check("fresh pins and a busy core: one reading lets go",
              Step(s, l, 0.125, 200.0, 400.0, 550.0) == Action::LetGo && s.need == 10.0);
        const double waits[] = {20.0, 40.0, 60.0, 60.0};
        bool doubled = true;
        for (const double wait : waits) {
            doubled = doubled && Feed(s, l, 200, 1.0, 0.0, 0.0, 150.0) == Action::Pin;
            doubled = doubled && Step(s, l, 0.125, 200.0, 400.0, 550.0) == Action::LetGo && s.need == wait;
        }
        Check("the wait doubles to 20, 40, 60 s and stays at 60", doubled);
        // Calm for 59 s is not enough at a 60 s wait.
        Check("59 s of calm at a 60 s wait: not yet", Feed(s, l, 59, 1.0, 0.0, 0.0, 150.0) == Action::None);
        Check("60 s: pins back", Step(s, l, 1.0, 0.0, 0.0, 150.0) == Action::Pin);

        // After the first second two readings are needed again; a pin that held 30 s starts at 5 s again.
        Check("the pins hold for 40 s", Feed(s, l, 160, 0.25, 20.0, 40.0, 150.0) == Action::None && s.pinned);
        Check("then busy: two readings, and the wait is 5 s again",
              Step(s, l, 0.25, 120.0, 120.0, 300.0) == Action::None &&
                  Step(s, l, 0.25, 120.0, 120.0, 300.0) == Action::LetGo && s.need == 5.0);
    }
    // A small offender on a busy PC: level 200%, 60% of it on a pinned core. 200 - 30 = 170%.
    {
        State s;
        Feed(s, l, 2, 0.25, 60.0, 60.0, 200.0);
        Check("small offender lets go", !s.pinned);
        Check("172% is not calm, 170% is", Feed(s, l, 30, 1.0, 0.0, 0.0, 172.0) == Action::None &&
                                               Feed(s, l, 5, 1.0, 0.0, 0.0, 170.0) == Action::Pin);
    }
    // Nearly everything was on the pinned cores (level 80%, offender 80%): the limit does not go
    // under the let-go limit itself (50%), so 45% on the whole PC is calm.
    {
        State s;
        Feed(s, l, 2, 0.25, 80.0, 80.0, 80.0);
        Check("whole PC under the let-go limit is calm",
              !s.pinned && Feed(s, l, 4, 1.0, 0.0, 0.0, 45.0) == Action::None &&
                  Step(s, l, 1.0, 0.0, 0.0, 45.0) == Action::Pin);
    }
    // At the start (never pinned again) one busy reading in the first second is not enough.
    {
        State s;
        Check("at the start one busy reading keeps the pins",
              Step(s, l, 0.25, 300.0, 300.0, 600.0) == Action::None && s.pinned);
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
    // The per-CPU reading: every logical CPU, clocks that run at the wall clock's rate, and this
    // thread's work shows as busy time somewhere.
    {
        std::vector<unsigned long long> busy0, clock0, busy1, clock1;
        const bool read0 = ReadCpus(busy0, clock0);
        volatile unsigned long long sink = 0;
        const DWORD start = GetTickCount();
        while (GetTickCount() - start < 300) {
            sink = sink + 1;
        }
        const bool read1 = ReadCpus(busy1, clock1);
        SYSTEM_INFO info{};
        GetSystemInfo(&info);
        Check("per-CPU reading: one record per logical CPU",
              read0 && read1 && busy0.size() == busy1.size() && busy0.size() >= 1 &&
                  busy0.size() <= info.dwNumberOfProcessors && clock0.size() == busy0.size());
        bool forward = read0 && read1;
        unsigned long long worked = 0;
        for (std::size_t i = 0; forward && i < busy0.size(); ++i) {
            const unsigned long long ticks = clock1[i] - clock0[i]; // 100 ns units
            forward = clock1[i] >= clock0[i] && busy1[i] >= busy0[i] && ticks > 1500000 && ticks < 30000000 &&
                      busy1[i] - busy0[i] <= ticks + 320000;
            worked += busy1[i] - busy0[i];
        }
        Check("per-CPU reading: clocks advance by the 300 ms, busy time never by more", forward);
        Check("per-CPU reading: this thread's 300 ms show as busy time", worked >= 1500000);
        // The watcher reads each GPU thread's times through a handle the thread duplicated.
        FILETIME created{}, exited{}, kernel{}, user{};
        HANDLE own = nullptr;
        const bool duplicated = DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &own,
                                                0, FALSE, DUPLICATE_SAME_ACCESS);
        Check("thread times read through a duplicated handle",
              duplicated && GetThreadTimes(own, &created, &exited, &kernel, &user) &&
                  FileTime(kernel) + FileTime(user) <= 600000000ull);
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
                ", per-CPU reading"
#else
                ""
#endif
    );
    return 0;
}
