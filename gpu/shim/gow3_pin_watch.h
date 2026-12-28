// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (B56, 2026-12-27): GOW3_PIN lets go while another program is busy on a pinned core.
//
// PinHot (gow3_threads.h) gives the three busiest GPU threads a core each and keeps the game's
// other threads off those cores. Windows does not keep OTHER programs off them: to it the
// second hardware thread of each such core looks idle, so a build, an encoder or a scan lands
// there, stays there (no thread of the game may push it off), and the pinned thread cannot move
// away. Measured at 2:2, FOV 150, 1080p on a 5800X3D (owl-tools/research/B56-CP-PARALLELISM.md,
// blocks s3 and s4): four busy processes on two of the three cores gave 39 FPS (21 in the worst
// five seconds) with the pins and 59.5 without them; the same four on other CPUs cost nothing.
//
// So a small thread ("gow3:PinWatch") reads four times a second how busy each pinned core is
// and how much of that is its own GPU thread. Both come from Windows' tick accounting, so they
// subtract: the rest is other programs (and interrupt handling). When that is half a logical
// CPU or more on one core in two readings in a row, the pins are let go: the process's CPU
// sets are cleared and Windows may place every thread anywhere, as with GOW3_PIN=0.
//
// While let go, the load on those cores cannot be told from the game's own any more. The pins
// come back when the load of all other programs on the whole PC has fallen by at least half of
// what was on the pinned cores (or is under the limit altogether) for 5 s. Right after that
// the pinned cores are measured exactly again; if they are still busy one reading is enough to
// let go, and the wait doubles each time (10, 20, 40, 60 s) until a pin has held for 30 s.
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

struct Limits {
    double busy_percent = 50.0;      ///< other programs on one pinned core, of one logical CPU
    unsigned busy_readings = 2;      ///< that many readings in a row let go
    double fresh_seconds = 1.0;      ///< after pinning again one reading is enough for this long
    double calm_seconds = 5.0;       ///< calm for this long before pinning again
    double calm_seconds_max = 60.0;  ///< it doubles up to here when a pin did not hold
    double held_seconds = 30.0;      ///< a pin that lasted this long held
};

struct State {
    bool pinned = true;
    unsigned busy = 0;     ///< readings over the limit in a row
    double since = 0.0;    ///< seconds in the current state
    double calm = 0.0;     ///< calm seconds in a row while let go
    double need = 5.0;     ///< calm seconds wanted this time
    double level = 0.0;    ///< other programs on the whole PC when the pins were let go
    double offender = 0.0; ///< of that on the pinned cores (both: percent of one CPU)
    unsigned long long let_go = 0, pins = 0; ///< changes so far
};

enum class Action { None, LetGo, Pin };

/// One reading `seconds` after the last. While pinned: `worst_core` is what other programs
/// took of the busiest pinned core and `hot_cores` of all of them together. `whole_pc`: what
/// other programs took on the whole PC. All three as a percentage of one logical CPU.
inline Action Step(State& s, const Limits& l, double seconds, double worst_core, double hot_cores,
                   double whole_pc) {
    s.since += seconds;
    if (s.pinned) {
        s.busy = worst_core >= l.busy_percent ? s.busy + 1 : 0;
        const bool fresh = s.pins && s.since <= l.fresh_seconds;
        if (s.busy < (fresh ? 1u : l.busy_readings)) {
            return Action::None;
        }
        s.need = s.pins && s.since < l.held_seconds ? std::min(s.need * 2.0, l.calm_seconds_max)
                                                    : l.calm_seconds;
        s.level = whole_pc;
        s.offender = hot_cores;
        s.pinned = false;
        s.since = s.calm = 0.0;
        s.busy = 0;
        ++s.let_go;
        return Action::LetGo;
    }
    const double limit = std::max(s.level - s.offender / 2.0, l.busy_percent);
    s.calm = whole_pc <= limit ? s.calm + seconds : 0.0;
    if (s.calm < s.need) {
        return Action::None;
    }
    s.pinned = true;
    s.since = 0.0;
    s.busy = 0;
    ++s.pins;
    return Action::Pin;
}

/// Milliseconds to the next reading: quick while pinned (quicker right after pinning again),
/// once a second while let go.
inline unsigned PeriodMs(const State& s, const Limits& l) {
    if (!s.pinned) {
        return 1000;
    }
    return s.pins && s.since < l.fresh_seconds ? 125 : 250;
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

namespace Gow3PinWatch {

using SetSets = BOOL(WINAPI*)(HANDLE, const ULONG*, ULONG);

/// Layout of SYSTEM_PROCESSOR_PERFORMANCE_INFORMATION (NtQuerySystemInformation class 8).
struct CpuRecord {
    LARGE_INTEGER idle, kernel, user, dpc, interrupt;
    ULONG interrupts;
};

inline unsigned long long FileTime(const FILETIME& t) {
    return (static_cast<unsigned long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
}

/// Every logical CPU of this processor group: its busy time so far (kernel and user without
/// idle) and its clock (the same with idle). False when the call is not there.
inline bool ReadCpus(std::vector<unsigned long long>& busy, std::vector<unsigned long long>& clock) {
    using Query = LONG(WINAPI*)(int, void*, ULONG, ULONG*);
    static const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQuerySystemInformation")));
    static CpuRecord records[256]; // one caller: the watcher thread (and the test)
    ULONG size = 0;
    if (!query || query(8, records, sizeof(records), &size) < 0) {
        return false;
    }
    const std::size_t count = size / sizeof(CpuRecord);
    busy.resize(count);
    clock.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        // The kernel time includes the idle time.
        const auto all = static_cast<unsigned long long>(records[i].kernel.QuadPart + records[i].user.QuadPart);
        const auto idle = static_cast<unsigned long long>(records[i].idle.QuadPart);
        clock[i] = all;
        busy[i] = all > idle ? all - idle : 0;
    }
    return count != 0;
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
    if (w.state.pinned) {
        set_thread(GetCurrentThread(), ids.data(), ULONG(ids.size()));
    }
}

/// Sets or clears the CPU sets (the caller holds the mutex).
inline void Apply(Watch& w, bool pinned) {
    w.set_default(GetCurrentProcess(), pinned ? w.rest.data() : nullptr, pinned ? ULONG(w.rest.size()) : 0);
    for (unsigned c = 0; c < Cores; ++c) {
        if (w.thread[c]) {
            w.set_thread(w.thread[c], pinned ? w.hot[c].data() : nullptr, pinned ? ULONG(w.hot[c].size()) : 0);
        }
    }
}

struct Reading {
    unsigned long long busy[Cores] = {}, own[Cores] = {}; ///< each pinned core, its GPU thread
    unsigned long long clock = 0;                         ///< one CPU's time so far
    unsigned long long all = 0, self = 0;                 ///< every CPU's busy time, this process's
    bool ok = false;
};

inline Reading Read(Watch& w) {
    Reading r;
    static std::vector<unsigned long long> busy, clock; // the watcher thread only
    FILETIME idle{}, kernel{}, user{}, created{}, exited{}, own_kernel{}, own_user{};
    if (!ReadCpus(busy, clock) || !GetSystemTimes(&idle, &kernel, &user) ||
        !GetProcessTimes(GetCurrentProcess(), &created, &exited, &own_kernel, &own_user)) {
        return r;
    }
    const unsigned long long all = FileTime(kernel) + FileTime(user), idle_time = FileTime(idle);
    r.all = all > idle_time ? all - idle_time : 0;
    r.self = FileTime(own_kernel) + FileTime(own_user);
    std::scoped_lock lock{w.mutex};
    for (unsigned c = 0; c < Cores; ++c) {
        for (const unsigned cpu : w.cpus[c]) {
            if (cpu >= busy.size()) {
                return r;
            }
            r.busy[c] += busy[cpu];
        }
        FILETIME k{}, u{};
        if (w.thread[c] && GetThreadTimes(w.thread[c], &created, &exited, &k, &u)) {
            r.own[c] = FileTime(k) + FileTime(u);
        }
    }
    r.clock = clock[w.cpus[0][0]];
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
        if (!now.ok || !before.ok || now.clock <= before.clock) {
            before = now;
            continue;
        }
        const unsigned long long length = now.clock - before.clock;
        double worst = 0.0, sum = 0.0;
        for (unsigned c = 0; c < Cores; ++c) {
            // A thread that was not there at the last reading (or is a new one) counts as all own.
            const unsigned long long own =
                before.own[c] && now.own[c] >= before.own[c] ? now.own[c] - before.own[c] : ~0ull;
            const double other = OtherPercent(now.busy[c] - before.busy[c], own, length);
            worst = std::max(worst, other);
            sum += other;
        }
        const double whole = OtherPercent(now.all - before.all, now.self - before.self, length);
        Action action = Action::None;
        double let_go_s = 0.0;
        unsigned long long change = 0;
        {
            std::scoped_lock lock{w.mutex};
            if (w.state.pinned) {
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
                Apply(w, false);
                ++w.let_go_window;
                change = w.state.let_go;
            } else if (action == Action::Pin) {
                Apply(w, true);
                change = w.state.pins;
            }
            period = PeriodMs(w.state, w.limits);
        }
        if (action == Action::LetGo && change <= 10) {
            std::printf("Threads: another program is busy on a core of the GPU threads (%.0f%% of one CPU): they may "
                        "run on any core until it is over (GOW3_PIN=hold keeps them, GOW3_PIN=0 never pins)\n",
                        worst);
        } else if (action == Action::Pin && change <= 10) {
            std::printf("Threads: the GPU threads have their own cores again (after %.0f s)\n", let_go_s);
        }
        if (action == Action::Pin) {
            // The game's other threads leave the pinned cores at their next switch: not part
            // of the first reading.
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
