// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (B56, 2026-12-27): GOW3_PIN lets go while another program is busy on a pinned core.
//
// PinHot (gow3_threads.h) gives the three busiest GPU threads a core each and keeps the game's
// other threads off those cores. Windows does not keep OTHER programs off them: to it the
// second hardware thread of each such core looks idle, so a build, an encoder or a scan lands
// there, stays there (no thread of the game may push it off), and the pinned thread cannot move
// away. Measured at 2:2, FOV 150, 1080p on a 5800X3D (owl-tools/research/B56-CP-PARALLELISM.md,
// blocks s3 to s5): four busy processes on two of the three cores gave 39-42 FPS (21-24 in the
// worst five seconds) with the pins and 59.5-59.8 without them; the same four on other CPUs
// cost nothing.
//
// So a small thread ("gow3:PinWatch") reads four times a second how busy each pinned core is
// and how much of that is its own GPU thread. Both come from the cycle counters (idle cycles
// of each logical CPU, cycles of a thread), so the difference is exact: the rest is other
// programs (and interrupt handling). Windows' tick accounting gives the same on average, but
// one reading of it is off by up to 25-60 points of a CPU (vtmp-cmdthread/pw/tick_vs_cycle,
// 12-27), too coarse for a decision on two readings.
//
// The pins are let go when a pinned core is FULL in two readings in a row: 5% of one logical
// CPU or less of it is idle, and other programs have 95% or more of it. Such a core cannot fit
// its GPU thread and the other programs' work: the thread has to push another program off a
// hardware thread at every wake, or wait for one. What blocks s5 and s6 measured with the pins
// held (2:2, 60 FPS cap, a GPU thread uses about 73% of one hardware thread; exact readings):
//                                     other programs' share        idle on the core  FPS
//   play, nothing else started        21-61%, readings to 102%     25% or more       60
//   one busy process on the second
//   hardware thread of one core       78-96%, readings to 115%     12% or more       59.8-60
//   four processes on two cores       153-169%, readings 164-194%  none              24-31
//   a level load (GPU thread idle)    60-93%, readings to 136%     59% or more       (loading)
// A share alone does not separate them at every frame rate: a GPU thread that is busy all the
// time leaves other programs exactly 100% of a full core. No idle time left does.
// Then the process's CPU sets are cleared and Windows may place every thread anywhere, as with
// GOW3_PIN=0.
//
// While let go, the load on those cores cannot be told from the game's own any more. So after
// 5 s the watcher looks: for a third of a second every thread of the game, the GPU threads
// too, stays off the three cores (a busy thread follows such a change within about 1 ms), and
// what is busy there is other programs and nothing else. If a core would still be full with
// its GPU thread's present work added, the CPU sets are cleared again; no frame ran with a GPU
// thread held on a full core. Otherwise the pins are set, and for one second a single full
// reading lets go again. The wait doubles after each look that finds a core full, and the
// first wait doubles each time a pin lasts under 30 s (5, 10, 20, 30 s both).
//
// The first version (079d612: 50% limit, tick readings, pins back when the whole PC's other
// load had fallen) held its pins for 22-26 s of each run in block s5, the second (e1fc8ce: 85%)
// for 19-113 of 163-169 s in block s6: both limits are inside the normal shares above.
//
// GOW3_PIN: unset or 1 = pins that let go; 0 = no pins; hold (or 2) = pins that stay whatever
// else runs (the behaviour before this file; the thread still measures, for comparisons).
// With GOW3_FRAME_STATS=1 every statistics window prints
//   "Thread pinning: held 60.0 of 60.0 s; other programs on the GPU threads' cores: busiest
//    core mean 4% of one CPU, highest reading 31%; let go 0 times (0 in the run)"
// and a change prints one "Threads: ..." line (the first ten of each kind). Windows only.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdio>

namespace Gow3PinWatch {

inline constexpr unsigned Cores = 3; ///< pinned cores (PinHot's slots)

enum class Mode { Off, Auto, Hold };

/// What a GOW3_PIN value asks for.
inline Mode ModeFrom(const char* value) {
    if (!value || !value[0]) {
        return Mode::Auto;
    }
    if (value[0] == '0') {
        return Mode::Off;
    }
    if (value[0] == '2' || value[0] == 'h' || value[0] == 'H') {
        return Mode::Hold;
    }
    return Mode::Auto;
}

/// What others took in a reading, as a percentage of one logical CPU: `busy` time minus `own`,
/// over the reading's `length` (all three in the same unit). 0 when own is the larger one.
inline double OtherPercent(unsigned long long busy, unsigned long long own, unsigned long long length) {
    if (!length || busy <= own) {
        return 0.0;
    }
    return 100.0 * double(busy - own) / double(length);
}

/// Busy cycles of `cpus` logical CPUs over a reading of `length` cycles in which they were idle
/// for `idle` cycles together (0 when the counters disagree by a little).
inline unsigned long long BusyCycles(unsigned long long length, unsigned cpus, unsigned long long idle) {
    const unsigned long long all = length * cpus;
    return all > idle ? all - idle : 0;
}

/// Idle share of a core of `cpus` logical CPUs, as a percentage of one, over a reading of
/// `length` cycles in which `used` cycles of work ran on it (or would have).
inline double IdlePercent(unsigned long long length, unsigned cpus, unsigned long long used) {
    return OtherPercent(length * cpus, used, length);
}

struct Limits {
    double idle_percent = 5.0;       ///< a pinned core with this little idle time left ...
    double busy_percent = 95.0;      ///< ... of which other programs have this much is full
    unsigned busy_readings = 2;      ///< that many full readings in a row let go
    double fresh_seconds = 1.0;      ///< after pinning again one reading is enough for this long
    double wait_seconds = 5.0;       ///< let go for this long before the first look
    double wait_seconds_max = 30.0;  ///< the waits double up to here
    double held_seconds = 30.0;      ///< a pin that lasted this long held
};

/// A pinned core that cannot fit its GPU thread and the other programs' work. `others`: what
/// other programs took of it, `idle`: what was left idle (both: percent of one logical CPU).
inline bool Full(const Limits& l, double others, double idle) {
    return idle <= l.idle_percent && others >= l.busy_percent;
}

/// Held: each GPU thread on its core, the rest of the game off the three. Free: no CPU sets.
/// Look: every thread of the game off the three cores, for one reading.
enum class Pins { Held, Free, Look };

struct State {
    Pins phase = Pins::Held;
    unsigned busy = 0;   ///< full readings in a row
    double since = 0.0;  ///< seconds held, or seconds since the pins were let go or last looked at
    double out = 0.0;    ///< seconds since the pins were let go
    double first = 5.0;  ///< the first wait after a let-go
    double wait = 5.0;   ///< seconds to the next look
    unsigned long long let_go = 0, pins = 0, looks = 0, away = 0; ///< changes so far
};

/// LetGo: the pins are cleared. Look: the game leaves the three cores for one reading. Pin: the
/// look found them free, the pins are set. Away: it found one busy, back to no CPU sets.
enum class Action { None, LetGo, Look, Pin, Away };

/// One reading `seconds` after the last. `full`: one of the three cores was full in it (while
/// looking: would be with its GPU thread on it; not looked at while let go).
inline Action Step(State& s, const Limits& l, double seconds, bool full) {
    s.since += seconds;
    if (s.phase == Pins::Held) {
        s.busy = full ? s.busy + 1 : 0;
        const bool fresh = s.pins && s.since <= l.fresh_seconds;
        if (s.busy < (fresh ? 1u : l.busy_readings)) {
            return Action::None;
        }
        // A pin that did not last: wait longer before the next try.
        s.first = s.pins && s.since < l.held_seconds ? std::min(s.first * 2.0, l.wait_seconds_max)
                                                     : l.wait_seconds;
        s.wait = s.first;
        s.phase = Pins::Free;
        s.since = s.out = 0.0;
        s.busy = 0;
        ++s.let_go;
        return Action::LetGo;
    }
    s.out += seconds;
    if (s.phase == Pins::Free) {
        if (s.since < s.wait) {
            return Action::None;
        }
        s.phase = Pins::Look;
        ++s.looks;
        return Action::Look;
    }
    if (full) {
        s.wait = std::min(s.wait * 2.0, l.wait_seconds_max);
        s.phase = Pins::Free;
        s.since = 0.0;
        ++s.away;
        return Action::Away;
    }
    s.phase = Pins::Held;
    s.since = 0.0;
    s.busy = 0;
    ++s.pins;
    return Action::Pin;
}

/// Milliseconds to the next reading: four a second while pinned (eight right after pinning
/// again and after a full reading), one for the look, one a second while let go.
inline unsigned PeriodMs(const State& s, const Limits& l) {
    if (s.phase == Pins::Free) {
        return 1000;
    }
    if (s.phase == Pins::Look) {
        return 250;
    }
    return s.busy || (s.pins && s.since < l.fresh_seconds) ? 125 : 250;
}

/// One statistics window.
struct Figures {
    Mode mode = Mode::Auto;
    double held_s = 0.0, free_s = 0.0;       ///< seconds pinned and let go
    double other_mean = 0.0, other_max = 0.0; ///< busiest pinned core per reading, while pinned
    unsigned long long let_go = 0, let_go_run = 0;
};

/// The line (owl-tools/fov150b/abtable.py reads it). Returns the length written.
inline int Format(char* text, std::size_t size, const Figures& f) {
    return std::snprintf(
        text, size,
        "Thread pinning: held %.1f of %.1f s%s; other programs on the GPU threads' cores: busiest "
        "core mean %.0f%% of one CPU, highest reading %.0f%%; let go %llu times (%llu in the run)",
        f.held_s, f.held_s + f.free_s, f.mode == Mode::Hold ? " (GOW3_PIN=hold)" : "", f.other_mean,
        f.other_max, f.let_go, f.let_go_run);
}

} // namespace Gow3PinWatch

#ifdef _WIN32
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>
#include <windows.h>
#include <intrin.h>

namespace Gow3PinWatch {

using SetSets = BOOL(WINAPI*)(HANDLE, const ULONG*, ULONG);

/// Idle cycles so far of every logical CPU of this processor group. False when the call is not
/// there or counts nothing (a stub of an emulation layer: every busy share would read 100%).
inline bool ReadIdleCycles(std::vector<unsigned long long>& idle) {
    static ULONG64 cycles[256]; // one caller: the watcher thread (and the test)
    ULONG size = sizeof(cycles);
    if (!QueryIdleProcessorCycleTime(&size, cycles)) {
        return false;
    }
    const std::size_t count = size / sizeof(ULONG64);
    idle.assign(cycles, cycles + count);
    unsigned long long any = 0;
    for (const unsigned long long one : idle) {
        any |= one;
    }
    return count != 0 && any != 0;
}

struct Watch {
    std::mutex mutex; ///< everything below
    Mode mode = Mode::Hold;
    SetSets set_default = nullptr, set_thread = nullptr;
    std::vector<ULONG> rest, hot[Cores];  ///< CPU set ids: the other threads', each pinned core's
    std::vector<unsigned> cpus[Cores];    ///< each pinned core's logical CPU numbers
    HANDLE thread[Cores] = {};
    DWORD thread_id[Cores] = {};
    State state;
    Limits limits;
    bool running = false;
    double held_s = 0.0, free_s = 0.0, other_sum = 0.0, other_max = 0.0; ///< this window
    unsigned readings = 0;
    unsigned long long let_go_window = 0;
};

inline Watch& Shared() {
    static Watch watch;
    return watch;
}

/// PinHot, on GPU thread `slot`: remembers the thread and gives it its core's CPU sets `ids`,
/// unless the pins are let go right now (then it gets them when they come back).
inline void Take(unsigned slot, SetSets set_thread, const std::vector<ULONG>& ids) {
    Watch& w = Shared();
    std::scoped_lock lock{w.mutex};
    if (slot < Cores && w.thread_id[slot] != GetCurrentThreadId()) {
        HANDLE own = nullptr;
        if (DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &own, 0, FALSE,
                            DUPLICATE_SAME_ACCESS)) {
            if (w.thread[slot]) {
                CloseHandle(w.thread[slot]);
            }
            w.thread[slot] = own;
            w.thread_id[slot] = GetCurrentThreadId();
        }
    }
    if (w.state.phase == Pins::Held || slot >= Cores) {
        set_thread(GetCurrentThread(), ids.data(), ULONG(ids.size()));
    }
}

/// Sets the CPU sets of `phase`, or clears them (the caller holds the mutex). While looking
/// the GPU threads have none of their own, so they follow the process's: off the three cores.
inline void Apply(Watch& w, Pins phase) {
    const bool sets = phase != Pins::Free, own = phase == Pins::Held;
    w.set_default(GetCurrentProcess(), sets ? w.rest.data() : nullptr, sets ? ULONG(w.rest.size()) : 0);
    for (unsigned c = 0; c < Cores; ++c) {
        if (w.thread[c]) {
            w.set_thread(w.thread[c], own ? w.hot[c].data() : nullptr, own ? ULONG(w.hot[c].size()) : 0);
        }
    }
}

struct Reading {
    unsigned long long idle[Cores] = {}, own[Cores] = {}; ///< each pinned core, its GPU thread
    unsigned long long clock = 0;                         ///< the cycle counter
    bool ok = false;
};

inline Reading Read(Watch& w) {
    Reading r;
    static std::vector<unsigned long long> idle; // the watcher thread only
    r.clock = __rdtsc();
    if (!ReadIdleCycles(idle)) {
        return r;
    }
    std::scoped_lock lock{w.mutex};
    for (unsigned c = 0; c < Cores; ++c) {
        for (const unsigned cpu : w.cpus[c]) {
            if (cpu >= idle.size()) {
                return r;
            }
            r.idle[c] += idle[cpu];
        }
        ULONG64 own = 0;
        if (w.thread[c] && QueryThreadCycleTime(w.thread[c], &own)) {
            r.own[c] = own;
        }
    }
    r.ok = true;
    return r;
}

inline void Run() {
    using Clock = std::chrono::steady_clock;
    Watch& w = Shared();
    SetThreadDescription(GetCurrentThread(), L"gow3:PinWatch");
    // A few system calls four times a second; it has to get its turn on a busy PC too.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    Reading before = Read(w);
    auto last = Clock::now();
    unsigned period = 250;
    Limits limits;
    {
        std::scoped_lock lock{w.mutex};
        limits = w.limits;
    }
    bool looking = false; // this reading is the look's: no thread of the game was on the cores
    for (;;) {
        Sleep(period);
        const Reading now = Read(w);
        const auto time = Clock::now();
        const double seconds = std::chrono::duration<double>(time - last).count();
        last = time;
        if (!now.ok || !before.ok || now.clock <= before.clock) {
            before = now;
            continue;
        }
        const unsigned long long length = now.clock - before.clock;
        double worst = 0.0; // other programs on the busiest of the three cores
        bool full = false;
        for (unsigned c = 0; c < Cores; ++c) {
            const bool known = before.own[c] && now.own[c] >= before.own[c];
            if (!known && !looking) {
                continue; // a thread that was not there at the last reading (or is a new one)
            }
            const unsigned long long own = known ? now.own[c] - before.own[c] : 0;
            const unsigned cpus = unsigned(w.cpus[c].size());
            const unsigned long long busy =
                BusyCycles(length, cpus, now.idle[c] >= before.idle[c] ? now.idle[c] - before.idle[c] : ~0ull);
            // While looking the thread was not on its core: all that was busy there is other
            // programs', and the idle share is what would be left with the thread's work added.
            const double others = OtherPercent(busy, looking ? 0 : own, length);
            const double idle = IdlePercent(length, cpus, looking ? busy + own : busy);
            worst = std::max(worst, others);
            full = full || Full(limits, others, idle);
        }
        Action action = Action::None;
        double let_go_s = 0.0;
        unsigned long long change = 0;
        {
            std::scoped_lock lock{w.mutex};
            if (w.state.phase == Pins::Held) {
                w.held_s += seconds;
                w.other_sum += worst;
                w.other_max = std::max(w.other_max, worst);
                ++w.readings;
            } else {
                w.free_s += seconds;
            }
            if (w.mode == Mode::Auto) {
                let_go_s = w.state.out + seconds;
                action = Step(w.state, limits, seconds, full);
            }
            if (action == Action::LetGo) {
                Apply(w, Pins::Free);
                ++w.let_go_window;
                change = w.state.let_go;
            } else if (action == Action::Away) {
                Apply(w, Pins::Free);
                change = w.state.away;
            } else if (action == Action::Look) {
                Apply(w, Pins::Look);
            } else if (action == Action::Pin) {
                Apply(w, Pins::Held);
                change = w.state.pins;
            }
            period = PeriodMs(w.state, limits);
        }
        if (action == Action::LetGo && change <= 10) {
            std::printf("Threads: other programs fill a core of the GPU threads (%.0f%% of one CPU is theirs): the "
                        "GPU threads may run on any core until it is over (GOW3_PIN=hold keeps them, GOW3_PIN=0 "
                        "never pins)\n",
                        worst);
        } else if (action == Action::Away && change <= 10) {
            std::printf("Threads: a core of the GPU threads is still full (%.0f%% of one CPU is other programs'): no "
                        "pins yet\n",
                        worst);
        } else if (action == Action::Pin && change <= 10) {
            std::printf("Threads: the GPU threads have their own cores again (after %.0f s)\n", let_go_s);
        }
        looking = action == Action::Look;
        if (looking) {
            // The game's threads leave the three cores within a few milliseconds: not part of
            // the look's reading.
            Sleep(100);
            before = Read(w);
            last = Clock::now();
        } else {
            before = now;
        }
    }
}

/// PinHot, once, after it set the process's CPU sets: `rest` for the other threads, `hot[i]`
/// for GPU thread i, `cpus[i]` the logical CPU numbers of that core (empty: several
/// processor groups, the pins stay as they are and nothing is measured).
inline void Start(Mode mode, SetSets set_default, SetSets set_thread, const std::vector<ULONG>& rest,
                  const std::vector<std::vector<ULONG>>& hot, const std::vector<std::vector<unsigned>>& cpus) {
    Watch& w = Shared();
    std::scoped_lock lock{w.mutex};
    if (w.running || hot.size() != Cores || cpus.size() != Cores) {
        return;
    }
    for (unsigned c = 0; c < Cores; ++c) {
        if (hot[c].empty() || cpus[c].size() != hot[c].size()) {
            return;
        }
        w.hot[c] = hot[c];
        w.cpus[c] = cpus[c];
    }
    w.mode = mode;
    w.set_default = set_default;
    w.set_thread = set_thread;
    w.rest = rest;
    w.running = true;
    std::thread(Run).detach();
}

/// Once per statistics window (the flip thread): the line, when the watcher runs.
inline void Report(FILE* out = stdout) {
    Watch& w = Shared();
    Figures f;
    {
        std::scoped_lock lock{w.mutex};
        if (!w.running) {
            return;
        }
        f.mode = w.mode;
        f.held_s = w.held_s;
        f.free_s = w.free_s;
        f.other_mean = w.readings ? w.other_sum / w.readings : 0.0;
        f.other_max = w.other_max;
        f.let_go = w.let_go_window;
        f.let_go_run = w.state.let_go;
        w.held_s = w.free_s = w.other_sum = w.other_max = 0.0;
        w.readings = 0;
        w.let_go_window = 0;
    }
    char text[320];
    Format(text, sizeof(text), f);
    std::fprintf(out, "%s\n", text);
}

} // namespace Gow3PinWatch
#else
namespace Gow3PinWatch {
inline void Report(FILE* = stdout) {}
} // namespace Gow3PinWatch
#endif
