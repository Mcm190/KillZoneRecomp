// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: what the shader warm-up costs in memory, and how much it may still take.
//
// Commit (private bytes plus the pagefile-backed guest section) is what runs out on a PC with
// little RAM and a default page file; the working set is only what is resident now. Linux has no
// such limit by default: its figures come from /proc (common/proc_memory.h says how they map).

#pragma once

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_warmup_files.h"

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <fstream>
#include <sstream>
#include <string>

#include "common/proc_memory.h"
#endif

namespace Vulkan::Warmup {

struct MemoryUse {
    u64 private_mib = 0;      ///< commit this process owns now
    u64 peak_private_mib = 0; ///< its peak
    u64 working_set_mib = 0;
    u64 peak_working_set_mib = 0;
    u64 free_commit_mib = 0;  ///< what the system can still commit (limit - used)
    u64 free_ram_mib = 0;
    u64 total_ram_mib = 0;
};

#ifndef _WIN32
/// A small /proc file as text ("" when it cannot be read).
inline std::string ReadProcText(const char* path) {
    std::ifstream file(path);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}
#endif

inline MemoryUse CurrentMemoryUse() {
    MemoryUse out;
#ifndef _WIN32
    const std::string status = ReadProcText("/proc/self/status");
    const std::string meminfo = ReadProcText("/proc/meminfo");
    const bool strict = ReadProcText("/proc/sys/vm/overcommit_memory").rfind('2', 0) == 0;
    const Common::ProcMemory::Figures f =
        Common::ProcMemory::FromProc(status.c_str(), meminfo.c_str(), strict);
    out.private_mib = f.private_mib;
    out.peak_private_mib = f.peak_private_mib;
    out.working_set_mib = f.working_set_mib;
    out.peak_working_set_mib = f.peak_working_set_mib;
    out.free_commit_mib = f.free_commit_mib;
    out.free_ram_mib = f.free_ram_mib;
    return out;
#else
    PROCESS_MEMORY_COUNTERS_EX pmc{.cb = sizeof(pmc)};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),
                                sizeof(pmc))) {
        out.private_mib = pmc.PrivateUsage >> 20;
        out.peak_private_mib = pmc.PeakPagefileUsage >> 20;
        out.working_set_mib = pmc.WorkingSetSize >> 20;
        out.peak_working_set_mib = pmc.PeakWorkingSetSize >> 20;
    }
    MEMORYSTATUSEX status{.dwLength = sizeof(status)};
    if (GlobalMemoryStatusEx(&status)) {
        out.free_commit_mib = status.ullAvailPageFile >> 20;
        out.free_ram_mib = status.ullAvailPhys >> 20;
        out.total_ram_mib = status.ullTotalPhys >> 20;
    }
    return out;
#endif
}

/// One log line: "Warm-up memory <phase>: private X MiB (peak Y), working set ..., free commit ...".
inline void LogMemory(const char* phase) {
    const MemoryUse m = CurrentMemoryUse();
    std::printf("Warm-up memory %s: private %llu MiB (peak %llu), working set %llu MiB (peak %llu), "
                "free commit %llu MiB, free RAM %llu MiB\n",
                phase, static_cast<unsigned long long>(m.private_mib),
                static_cast<unsigned long long>(m.peak_private_mib),
                static_cast<unsigned long long>(m.working_set_mib),
                static_cast<unsigned long long>(m.peak_working_set_mib),
                static_cast<unsigned long long>(m.free_commit_mib),
                static_cast<unsigned long long>(m.free_ram_mib));
    std::fflush(stdout);
}

/// GOW3_WARMUP_MEMORY: "auto" (default), "low" (behave as a PC without memory: no warm-up),
/// "small" (the small warm-up whatever is free: tests) or "off" (no memory checks: the old behaviour).
inline const char* MemoryMode() {
    const char* env = std::getenv("GOW3_WARMUP_MEMORY");
    return env && *env ? env : "auto";
}

/// Which warm-up this machine's free commit allows now (SizeForCommit): None when the game would not
/// get its guest memory afterwards (pipelines then compile when they are needed, as without a
/// warm-up), Small between that and the full warm-up's 12000 MiB.
inline WarmupSize SizeNow() {
    const char* mode = MemoryMode();
    if (!std::strcmp(mode, "low")) {
        return WarmupSize::None;
    }
    if (!std::strcmp(mode, "small")) {
        return WarmupSize::Small;
    }
    if (!std::strcmp(mode, "off")) {
        return WarmupSize::Full;
    }
    return SizeForCommit(CurrentMemoryUse().free_commit_mib);
}

/// The small warm-up's stop line (MiB of free commit), 0 while the warm-up is not the small one.
/// GOW3_WARMUP_SMALL_STOP_MB=N overrides SmallStopCommitMiB (tests: a stop in the middle of a preload).
inline std::atomic<u64> g_small_stop_mib{0};
inline void StartSmallWarmup() {
    const char* env = std::getenv("GOW3_WARMUP_SMALL_STOP_MB");
    const u64 stop = env && *env ? std::strtoull(env, nullptr, 10) : SmallStopCommitMiB;
    g_small_stop_mib.store(std::max<u64>(stop, 1));
}
inline bool SmallWarmup() {
    return g_small_stop_mib.load(std::memory_order_relaxed) != 0;
}

/// The free RAM the preload leaves for the game (KeepRamReserveMiB of this PC's RAM).
/// GOW3_WARMUP_RAM_RESERVE_MB=N overrides (tests, A/B; 2500 is the 1.3 rule).
inline std::atomic<u64> g_pack_expected_mib{0};
/// The selected texture pack's expected RAM (PackExpectedRamMiB), set before the preload keeps anything.
inline void SetPackExpectedMiB(u64 mib) {
    g_pack_expected_mib.store(mib);
}

inline u64 RamReserveMiB() {
    static const u64 reserve = [] {
        const char* env = std::getenv("GOW3_WARMUP_RAM_RESERVE_MB");
        if (env && *env) {
            return std::max<u64>(std::strtoull(env, nullptr, 10), KeepRamMiB);
        }
        return KeepRamReserveMiB(CurrentMemoryUse().total_ram_mib, g_pack_expected_mib.load());
    }();
    return reserve;
}

/// Fewer warm-up threads when RAM is short: each building pipeline holds driver memory.
inline u32 ThreadsForMemory(u32 wanted) {
    if (!std::strcmp(MemoryMode(), "off")) {
        return wanted;
    }
    return ThreadsForRam(CurrentMemoryUse().free_ram_mib, wanted);
}

/// Decides for each pipeline the preload has built whether to keep it. A kept pipeline stays in
/// the driver (memory: 0.7-2.7 MiB each on the RTX 4090 test PC, 10,000 of them is up to 28 GiB);
/// one that is not kept has still filled the driver's pipeline cache, so the game builds it from
/// there in milliseconds when it needs it. Free memory is read every 16 pipelines; once it is
/// below the limits no more are kept (the preload never takes the memory the game needs later:
/// RamReserveMiB of RAM stays free). The pipelines the player used most are built first
/// (owl-pipeline-use.txt, below), so they are the ones kept.
/// GOW3_WARMUP_KEEP=all|none|auto overrides (tests, A/B).
class KeepGate {
public:
    KeepGate() {
        const char* env = std::getenv("GOW3_WARMUP_KEEP");
        if (env && !std::strcmp(env, "all")) {
            mode = 1;
        } else if (env && !std::strcmp(env, "none")) {
            mode = 2;
        } else if (!std::strcmp(MemoryMode(), "off")) {
            mode = 1;
        }
    }
    bool Keep() {
        if (mode) {
            return mode == 1;
        }
        if (SmallWarmup()) {
            return false; // the driver's cache only
        }
        if ((calls.fetch_add(1, std::memory_order_relaxed) & 15u) == 0) {
            const MemoryUse m = CurrentMemoryUse();
            keep.store(KeepPipeline(m.free_commit_mib, m.free_ram_mib, RamReserveMiB()),
                       std::memory_order_relaxed);
        }
        return keep.load(std::memory_order_relaxed);
    }
    /// The small warm-up: whether the preload has to stop here (the free commit, read on every call,
    /// is under the stop line). Once it stops it stays stopped: what is left is built in game.
    bool Stopped() {
        const u64 stop = g_small_stop_mib.load(std::memory_order_relaxed);
        if (!stop) {
            return false;
        }
        if (!stopped.load(std::memory_order_relaxed) &&
            SmallPreloadStops(CurrentMemoryUse().free_commit_mib, stop)) {
            stopped.store(true, std::memory_order_relaxed);
        }
        return stopped.load(std::memory_order_relaxed);
    }
    /// One pipeline the small warm-up left for the game to build; `queued`: its record was read (and
    /// counted as a pipeline of the preload) before the stop.
    void CountLeft(bool queued) {
        (queued ? left_queued : left_unread).fetch_add(1, std::memory_order_relaxed);
    }
    u32 Left() const {
        return left_queued.load(std::memory_order_relaxed) + left_unread.load(std::memory_order_relaxed);
    }
    u32 LeftQueued() const {
        return left_queued.load(std::memory_order_relaxed);
    }

private:
    int mode = 0; ///< 0 auto, 1 all, 2 none
    std::atomic<u32> calls{0};
    std::atomic<bool> keep{true};
    std::atomic<bool> stopped{false};
    std::atomic<u32> left_queued{0}, left_unread{0};
};

/// The pipeline use file (ParseUses) in the cache folder.
inline std::filesystem::path UseFile(const std::filesystem::path& folder) {
    return folder / "owl-pipeline-use.txt";
}

/// Reads the use file, most used first, and writes it back compacted (one line per pipeline):
/// each session then appends only the pipelines it uses for the first time in that session.
inline PipelineUses LoadUses(const std::filesystem::path& folder) {
    std::ifstream in{UseFile(folder), std::ios::binary};
    if (!in) {
        return {};
    }
    std::stringstream text;
    text << in.rdbuf();
    in.close();
    PipelineUses uses = ParseUses(text.str());
    if (uses.size() > MaxUseNames) {
        uses.resize(MaxUseNames);
    }
    const auto temp = UseFile(folder).concat(".new");
    {
        std::ofstream out{temp, std::ios::binary | std::ios::trunc};
        out << FormatUses(uses, MaxUseNames);
    }
    std::error_code error;
    std::filesystem::rename(temp, UseFile(folder), error);
    return uses;
}

/// Appends this session's newly used pipelines (record names) to the use file.
inline void AppendUses(const std::filesystem::path& folder, const std::vector<std::string>& names) {
    if (names.empty() || folder.empty()) {
        return;
    }
    std::ofstream out{UseFile(folder), std::ios::binary | std::ios::app};
    for (const auto& name : names) {
        out << name << '\n';
    }
}

/// The plain-language line for the player when the preload stopped keeping pipelines for memory.
/// Prefix "OWL note: RAM is tight" (the launcher looks for it); when the commit limit, not the RAM,
/// stopped the keep, "OWL note: Windows' memory limit is tight" (the page file advice) instead.
inline void LogTightMemory(u32 kept, u32 total, u32 driver_only) {
    const MemoryUse m = CurrentMemoryUse();
    if (CommitStoppedKeep(m.free_commit_mib, m.free_ram_mib, RamReserveMiB())) {
        std::printf("OWL note: Windows' memory limit is tight: only %llu MB of it (RAM + page file) is "
                    "free after the shader preload, though %llu MB of RAM is free. OWL kept %u of %u "
                    "shaders ready (the ones you use most first) and builds the other %u when the game "
                    "needs them (a few ms each). To help: close other programs before playing, or let "
                    "Windows manage the page file size (Settings > System > About > Advanced system "
                    "settings > Performance > Advanced > Virtual memory).\n",
                    static_cast<unsigned long long>(m.free_commit_mib),
                    static_cast<unsigned long long>(m.free_ram_mib), kept, total, driver_only);
        std::fflush(stdout);
        return;
    }
    std::printf("OWL note: RAM is tight: %llu MB free of %llu MB after the shader preload. OWL kept "
                "%u of %u shaders ready (the ones you use most first) and builds the other %u when the "
                "game needs them (a few ms each); the texture pack waits while free RAM is under %llu "
                "MB. To help: close other programs before playing (browser, Discord, other launchers "
                "and their in-game overlays), or choose the Balanced texture pack.\n",
                static_cast<unsigned long long>(m.free_ram_mib),
                static_cast<unsigned long long>(m.total_ram_mib), kept, total, driver_only,
                static_cast<unsigned long long>(PackStopRamMiB));
    std::fflush(stdout);
}

/// The player's line after a small warm-up (SizeForCommit): how many pipelines are in the driver's
/// cache and how many were left for the game. The same prefix as the page-file note above.
inline void LogSmallMemory(u32 built, u32 left) {
    const MemoryUse m = CurrentMemoryUse();
    std::printf("OWL note: Windows' memory limit is tight: %llu MB of it (RAM + page file) is free "
                "after the shader preload, which ran in its small mode: %u shaders are ready in the "
                "graphics driver's cache (the ones you use most first)",
                static_cast<unsigned long long>(m.free_commit_mib), built);
    if (left) {
        std::printf(" and %u more are built when the game needs them, which can stutter the first "
                    "time",
                    left);
    }
    std::printf(". To help: close other programs before playing, or let Windows manage the page file "
                "size (Settings > System > About > Advanced system settings > Performance > Advanced > "
                "Virtual memory).\n");
    std::fflush(stdout);
}

} // namespace Vulkan::Warmup
