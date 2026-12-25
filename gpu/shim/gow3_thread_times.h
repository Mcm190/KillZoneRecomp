// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (issue #22): which threads ran during a long frame. With GOW3_FRAME_STATS=1 every flip
// reads each thread's CPU cycles (QueryThreadCycleTime: exact, unlike GetThreadTimes' 15.6 ms
// steps), and a Stall line is followed by the busiest threads of that frame:
//   "Stall threads: shadPS4:GpuCommandProcessor 38.1 ms, GameMain 16.0 ms, ..."
// A thread near the frame time is the one the frame waited for. The thread list is refreshed
// every 5 s on a background thread at idle priority (a Toolhelp walk of every thread on the
// system takes 50-70 ms: on the flip thread it made a hitch every 5 s); a flip costs one cheap
// call per thread. Windows only.
#pragma once

#include <cstdio>

#ifdef _WIN32
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>
#include <intrin.h>
#include <tlhelp32.h>

namespace Gow3ThreadTimes {

struct Entry {
    DWORD id;
    HANDLE handle;
    ULONG64 last;
    ULONG64 delta;
    std::string name;
};

inline std::string NameOf(HANDLE thread, DWORD id) {
    using GetDescription = HRESULT(WINAPI*)(HANDLE, PWSTR*);
    static const auto get = reinterpret_cast<GetDescription>(reinterpret_cast<void*>(
        GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetThreadDescription")));
    std::string name;
    PWSTR wide = nullptr;
    if (get && SUCCEEDED(get(thread, &wide)) && wide) {
        char text[96];
        const int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, sizeof(text), nullptr, nullptr);
        if (n > 1) {
            name.assign(text, size_t(n - 1));
        }
        LocalFree(wide);
    }
    return name.empty() ? "thread " + std::to_string(id) : name;
}

/// The process's threads (id, name): a Toolhelp walk of the whole system, so off the flip thread.
inline std::vector<std::pair<DWORD, std::string>> Scan() {
    std::vector<std::pair<DWORD, std::string>> threads;
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return threads;
    }
    const DWORD pid = GetCurrentProcessId();
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL ok = Thread32First(snap, &entry); ok; ok = Thread32Next(snap, &entry)) {
        if (entry.th32OwnerProcessID != pid) {
            continue;
        }
        if (const HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID)) {
            threads.emplace_back(entry.th32ThreadID, NameOf(thread, entry.th32ThreadID));
            CloseHandle(thread);
        }
    }
    CloseHandle(snap);
    return threads;
}

/// Flip thread: takes a new scan into `list` (opens threads that started, closes ones that ended).
inline void Merge(std::vector<Entry>& list, const std::vector<std::pair<DWORD, std::string>>& threads) {
    for (auto it = list.begin(); it != list.end();) {
        const bool alive = std::any_of(threads.begin(), threads.end(),
                                       [&](const auto& t) { return t.first == it->id; });
        if (!alive) {
            CloseHandle(it->handle);
            it = list.erase(it);
        } else {
            ++it;
        }
    }
    for (const auto& [id, name] : threads) {
        if (std::any_of(list.begin(), list.end(), [&](const Entry& e) { return e.id == id; })) {
            continue;
        }
        if (const HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, id)) {
            ULONG64 cycles = 0;
            QueryThreadCycleTime(thread, &cycles);
            list.push_back({id, thread, cycles, 0, name});
        }
    }
}

/// Scans in the background every 5 s; Take() hands over the newest scan once.
struct Scanner {
    std::mutex mutex;
    std::vector<std::pair<DWORD, std::string>> latest;
    bool fresh = false;
    Scanner() {
        std::thread([this] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_IDLE);
            for (;;) {
                auto threads = Scan();
                {
                    std::scoped_lock lock{mutex};
                    latest = std::move(threads);
                    fresh = true;
                }
                std::this_thread::sleep_for(std::chrono::seconds(5));
            }
        }).detach();
    }
    bool Take(std::vector<std::pair<DWORD, std::string>>& out) {
        std::scoped_lock lock{mutex};
        if (!fresh) {
            return false;
        }
        out = latest;
        fresh = false;
        return true;
    }
};

/// Once per flip (frame stats on). `stall`: print the busiest threads of the frame just ended
/// (to `out`: game.log's stdout; tests pass a file).
inline void OnFlip(bool stall, FILE* out = stdout) {
    using Clock = std::chrono::steady_clock;
    static std::vector<Entry> list;
    static Scanner* scanner = new Scanner; // lives as long as the process (detached thread)
    static const Clock::time_point start = Clock::now();
    static const unsigned long long tsc_start = __rdtsc();
    const auto now = Clock::now();
    if (std::vector<std::pair<DWORD, std::string>> threads; scanner->Take(threads)) {
        Merge(list, threads);
    }
    for (auto& e : list) {
        ULONG64 cycles = e.last;
        QueryThreadCycleTime(e.handle, &cycles);
        e.delta = cycles - e.last;
        e.last = cycles;
    }
    if (!stall) {
        return;
    }
    // Thread cycles count at the time-stamp counter's rate: calibrated against the clock.
    const double ms = std::chrono::duration<double, std::milli>(now - start).count();
    if (ms < 500.0) {
        return;
    }
    const double cycles_per_ms = double(__rdtsc() - tsc_start) / ms;
    std::vector<const Entry*> top;
    for (const auto& e : list) {
        top.push_back(&e);
    }
    const size_t n = std::min<size_t>(6, top.size());
    std::partial_sort(top.begin(), top.begin() + n, top.end(),
                      [](const Entry* a, const Entry* b) { return a->delta > b->delta; });
    std::string line = "       Stall threads:";
    for (size_t i = 0; i < n; ++i) {
        char item[160];
        std::snprintf(item, sizeof(item), "%s %s %.1f ms", i ? "," : "", top[i]->name.c_str(),
                      double(top[i]->delta) / cycles_per_ms);
        line += item;
    }
    std::fprintf(out, "%s\n", line.c_str());
}

} // namespace Gow3ThreadTimes
#else
namespace Gow3ThreadTimes {
inline void OnFlip(bool, FILE* = stdout) {}
} // namespace Gow3ThreadTimes
#endif
