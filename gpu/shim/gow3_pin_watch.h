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
// The limit is 85% of one logical CPU on one core in two readings in a row: the core's second
// hardware thread is other programs' nearly all the time, or more. In play with nothing else
// started the busiest pinned core has 22-61% in a five-second window at a steady 60 FPS (work
// that follows the GPU threads: the driver, the system, this PC's background); the four
// processes read 153-169% (block s5, GOW3_PIN=hold). A GPU thread that is busy all the time
// leaves other programs exactly 100% of its core, so the limit has to be under that. Over the
// limit the pins are let go: the process's CPU sets are cleared and Windows may place every
// thread anywhere, as with GOW3_PIN=0.
//
// While let go, the load on those cores cannot be told from the game's own any more. The pins
// are tried again when the load of all other programs on the whole PC has fallen by at least
// half of what was on the pinned cores (or is under the limit altogether) for 5 s, and in any
// case after 30 s (the load elsewhere may have grown meanwhile: in block s5 the first version,
// without this, never pinned again). A try has two steps, so that cores that are still busy
// cost no slow frames:
//   look: the game's other threads leave the three cores and each GPU thread may use its own
//         core or the others' cores. After 100 ms one reading of 250 ms: what is busy on a core
//         beyond ALL the work of its GPU thread is other programs for certain. At the limit or
//         over: let go again, the pins were never set.
//   pin:  otherwise each GPU thread gets its core alone, and for one second a single reading
//         (125 ms) over the limit lets go again.
// A try that fails either way doubles both waits (calm for 10, 20, 40, 60 s; in any case after
// 60, 120, 240 s) until a pin has held for 30 s.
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

struct Limits {
    double busy_percent = 85.0;       ///< other programs on one pinned core, of one logical CPU
    unsigned busy_readings = 2;       ///< that many readings in a row let go
    double fresh_seconds = 1.0;       ///< after pinning again one reading is enough for this long
    double calm_seconds = 5.0;        ///< calm for this long before the pins are tried again
    double calm_seconds_max = 60.0;   ///< it doubles up to here when a try failed
    double probe_seconds = 30.0;      ///< let go for this long: tried again whatever the load
    double probe_seconds_max = 240.0; ///< it doubles up to here when a try failed
    double held_seconds = 30.0;       ///< a pin that lasted this long held
};

/// Held: each GPU thread on its core, the rest of the game off the three. Free: no CPU sets.
/// Look: the rest of the game off the three, each GPU thread on its own core or the others'.
enum class Pins { Held, Free, Look };

struct State {
    Pins phase = Pins::Held;
    unsigned busy = 0;     ///< readings over the limit in a row
    double since = 0.0;    ///< seconds held, or seconds since the pins were let go or last tried
    double calm = 0.0;     ///< calm seconds in a row while let go
    double need = 5.0;     ///< calm seconds wanted this time
    double probe = 30.0;   ///< seconds after which the pins are tried again in any case
    double level = 0.0;    ///< other programs on the whole PC when the pins were let go
    double offender = 0.0; ///< of that on the pinned cores (both: percent of one CPU)
    unsigned long long let_go = 0, pins = 0, looks = 0, away = 0; ///< changes so far
};

/// LetGo: the pins are cleared. Look: the first step of a try. Pin: the second, the pins are
/// set. Away: the look found the cores busy, back to no CPU sets.
enum class Action { None, LetGo, Look, Pin, Away };

/// One reading `seconds` after the last. `worst_core`: what other programs took of the busiest
/// pinned core (while looking: what they took at least) and `hot_cores` of all three together.
/// `whole_pc`: what other programs took on the whole PC. All as a percentage of one logical CPU.
inline Action Step(State& s, const Limits& l, double seconds, double worst_core, double hot_cores,
                   double whole_pc) {
    s.since += seconds;
    const auto failed = [&] { // a try that did not hold: both waits double
        s.need = std::min(s.need * 2.0, l.calm_seconds_max);
        s.probe = std::min(s.probe * 2.0, l.probe_seconds_max);
    };
    const auto free = [&] {
        s.phase = Pins::Free;
        s.since = s.calm = 0.0;
        s.busy = 0;
    };
    if (s.phase == Pins::Held) {
        s.busy = worst_core >= l.busy_percent ? s.busy + 1 : 0;
        const bool fresh = s.pins && s.since <= l.fresh_seconds;
        if (s.busy < (fresh ? 1u : l.busy_readings)) {
            return Action::None;
        }
        if (s.pins && s.since < l.held_seconds) {
            failed();
        } else {
            s.need = l.calm_seconds;
            s.probe = l.probe_seconds;
        }
        s.level = whole_pc;
        s.offender = hot_cores;
        free();
        ++s.let_go;
        return Action::LetGo;
    }
    if (s.phase == Pins::Free) {
        const double limit = std::max(s.level - s.offender / 2.0, l.busy_percent);
        s.calm = whole_pc <= limit ? s.calm + seconds : 0.0;
        if (s.calm < s.need && s.since < s.probe) {
            return Action::None;
        }
        s.phase = Pins::Look;
        ++s.looks;
        return Action::Look;
    }
    if (worst_core >= l.busy_percent) {
        failed();
        free();
        ++s.away;
        return Action::Away;
    }
    s.phase = Pins::Held;
    s.since = 0.0;
    s.busy = 0;
    ++s.pins;
    return Action::Pin;
}

/// Milliseconds to the next reading: quick while pinned (quicker right after pinning again)
/// and for the look, once a second while let go.
inline unsigned PeriodMs(const State& s, const Limits& l) {
    if (s.phase == Pins::Free) {
        return 1000;
    }
    return s.phase == Pins::Held && s.pins && s.since < l.fresh_seconds ? 125 : 250;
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
    std::vector<ULONG> look[Cores];       ///< rest and the core's own: a GPU thread's while looking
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

/// The CPU sets GPU thread `slot` has in `phase` (null: none of its own).
inline const std::vector<ULONG>* SetsOf(const Watch& w, unsigned slot, Pins phase) {
    return phase == Pins::Held ? &w.hot[slot] : phase == Pins::Look ? &w.look[slot] : nullptr;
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
    } else if (const std::vector<ULONG>* sets = SetsOf(w, slot, w.state.phase); sets && !sets->empty()) {
        set_thread(GetCurrentThread(), sets->data(), ULONG(sets->size()));
    }
}

/// Sets the CPU sets of `phase`, or clears them (the caller holds the mutex).
inline void Apply(Watch& w, Pins phase) {
    const bool sets = phase != Pins::Free;
    w.set_default(GetCurrentProcess(), sets ? w.rest.data() : nullptr, sets ? ULONG(w.rest.size()) : 0);
    for (unsigned c = 0; c < Cores; ++c) {
        if (w.thread[c]) {
            const std::vector<ULONG>* own = SetsOf(w, c, phase);
            w.set_thread(w.thread[c], own ? own->data() : nullptr, own ? ULONG(own->size()) : 0);
        }
    }
}

struct Reading {
    unsigned long long idle[Cores] = {}, own[Cores] = {}; ///< each pinned core, its GPU thread
    unsigned long long clock = 0;                         ///< the cycle counter
    unsigned long long idle_all = 0, self = 0;            ///< every CPU's idle cycles, this process's
    unsigned count = 0;                                   ///< logical CPUs
    bool ok = false;
};

inline Reading Read(Watch& w) {
    Reading r;
    static std::vector<unsigned long long> idle; // the watcher thread only
    ULONG64 self = 0;
    r.clock = __rdtsc();
    if (!ReadIdleCycles(idle) || !QueryProcessCycleTime(GetCurrentProcess(), &self)) {
        return r;
    }
    r.self = self;
    r.count = unsigned(idle.size());
    for (const unsigned long long one : idle) {
        r.idle_all += one;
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
    for (;;) {
        Sleep(period);
        const Reading now = Read(w);
        const auto time = Clock::now();
        const double seconds = std::chrono::duration<double>(time - last).count();
        last = time;
        if (!now.ok || !before.ok || now.clock <= before.clock || now.idle_all < before.idle_all) {
            before = now;
            continue;
        }
        const unsigned long long length = now.clock - before.clock;
        double worst = 0.0, sum = 0.0;
        for (unsigned c = 0; c < Cores; ++c) {
            // A thread that was not there at the last reading (or is a new one) counts as all own.
            const unsigned long long own =
                before.own[c] && now.own[c] >= before.own[c] ? now.own[c] - before.own[c] : ~0ull;
            const unsigned long long idle = now.idle[c] >= before.idle[c] ? now.idle[c] - before.idle[c] : ~0ull;
            const double other = OtherPercent(BusyCycles(length, unsigned(w.cpus[c].size()), idle), own, length);
            worst = std::max(worst, other);
            sum += other;
        }
        const double whole = OtherPercent(BusyCycles(length, now.count, now.idle_all - before.idle_all),
                                          now.self >= before.self ? now.self - before.self : ~0ull, length);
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
                let_go_s = w.state.since + seconds;
                action = Step(w.state, w.limits, seconds, worst, sum, whole);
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
            period = PeriodMs(w.state, w.limits);
        }
        if (action == Action::LetGo && change <= 10) {
            std::printf("Threads: another program is busy on a core of the GPU threads (%.0f%% of one CPU): they may "
                        "run on any core until it is over (GOW3_PIN=hold keeps them, GOW3_PIN=0 never pins)\n",
                        worst);
        } else if (action == Action::Away && change <= 10) {
            std::printf("Threads: a core of the GPU threads is still busy with another program (%.0f%% of one CPU or "
                        "more): no pins yet\n",
                        worst);
        } else if (action == Action::Pin && change <= 10) {
            std::printf("Threads: the GPU threads have their own cores again (after %.0f s)\n", let_go_s);
        }
        if (action == Action::Look) {
            // The game's other threads leave the three cores at their next switch: not part of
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
        w.look[c] = rest;
        w.look[c].insert(w.look[c].end(), hot[c].begin(), hot[c].end());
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
