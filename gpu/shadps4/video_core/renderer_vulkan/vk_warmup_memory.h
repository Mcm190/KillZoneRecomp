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
#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_job_memory.h"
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
        // (Never more than a job lets this process commit: vk_job_memory.h.)
        out.free_commit_mib =
            std::min<u64>(status.ullAvailPageFile, HostMemory::JobCommitRoomBytes()) >> 20;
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
/// "tiny" / "small" (that warm-up whatever is free: tests) or "off" (no memory checks: the old
/// behaviour).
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
    if (!std::strcmp(mode, "tiny")) {
        return WarmupSize::Tiny;
    }
    if (!std::strcmp(mode, "small")) {
        return WarmupSize::Small;
    }
    if (!std::strcmp(mode, "off")) {
        return WarmupSize::Full;
    }
    return SizeForCommit(CurrentMemoryUse().free_commit_mib);
}

/// The free commit (MiB) down to which this start's preload keeps pipelines alive (KeepLineFor of the
/// free commit when the warm-up was chosen; KeepCommitMiB until then).
inline std::atomic<u64> g_keep_line_mib{KeepCommitMiB};
inline void SetKeepLine(u64 free_commit_mib) {
    g_keep_line_mib.store(KeepLineFor(free_commit_mib));
}

/// The small warm-up's stop line (MiB of free commit), 0 while the warm-up is not the small one:
/// SmallStopCommitMiB, under which it stops (what is left is for a later start or the game). The
/// pipelines the game used before are kept down to the keep line above it (g_keep_line_mib); the
/// others are built once for the disk (SmallStepFor).
/// GOW3_WARMUP_SMALL_STOP_MB=N overrides it (tests: a stop in the middle of a preload).
inline std::atomic<u64> g_small_stop_mib{0};
inline void StartSmallWarmup() {
    const char* env = std::getenv("GOW3_WARMUP_SMALL_STOP_MB");
    const u64 stop = env && *env ? std::strtoull(env, nullptr, 10) : SmallStopCommitMiB;
    g_small_stop_mib.store(std::max<u64>(stop, 1));
}
inline bool SmallWarmup() {
    return g_small_stop_mib.load(std::memory_order_relaxed) != 0;
}
/// The tiny warm-up (SizeForCommit): the small one's machinery with its own stop line, and only the
/// pipelines the game used before (the preload's reader reads no more after them).
inline std::atomic<bool> g_tiny_warmup{false};
inline void StartTinyWarmup(u64 free_commit_mib) {
    const char* env = std::getenv("GOW3_WARMUP_SMALL_STOP_MB");
    const u64 stop = env && *env ? std::strtoull(env, nullptr, 10) : TinyStopFor(free_commit_mib);
    g_small_stop_mib.store(std::max<u64>(stop, 1));
    g_tiny_warmup.store(true);
}
inline bool TinyWarmup() {
    return g_tiny_warmup.load(std::memory_order_relaxed);
}
/// The free commit under which the preload's reader reads no more (what the log names): the stop
/// line, and for the tiny warm-up SmallStopSlackMiB under it (TinyReaderStops).
inline u64 ReaderStopLineMiB() {
    const u64 stop = g_small_stop_mib.load(std::memory_order_relaxed);
    return TinyWarmup() ? stop - std::min<u64>(stop, SmallStopSlackMiB) : stop;
}

/// The prepare pass (PrepareWanted). AllowPrepare: the presenter found that this start may be one.
/// StartPrepare: the preload found that it is one (enough records are not on disk): the small
/// warm-up's machinery with the prepare pass's stop line, and nothing is kept (KeepGate).
/// GOW3_WARMUP_PREPARE_STOP_MB=N overrides the line (tests).
inline std::atomic<bool> g_prepare_allowed{false};
inline std::atomic<bool> g_prepare_pass{false};
inline void AllowPrepare() {
    g_prepare_allowed.store(true);
}
inline bool PrepareIsAllowed() {
    return g_prepare_allowed.load();
}
inline void StartPrepare() {
    const char* env = std::getenv("GOW3_WARMUP_PREPARE_STOP_MB");
    const u64 stop = env && *env ? std::strtoull(env, nullptr, 10) : PrepareStopCommitMiB;
    g_small_stop_mib.store(std::max<u64>(stop, 1));
    g_tiny_warmup.store(false);
    g_prepare_pass.store(true);
}
inline bool PreparePass() {
    return g_prepare_pass.load(std::memory_order_relaxed);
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

/// Decides for each pipeline of the preload whether to keep it. A kept pipeline stays in the
/// driver (memory on the RTX 4090 test PC: 0.13 MiB each made from its shaders, 2.6 MiB each
/// restored from its binaries, which is why a kept one is made from its shaders:
/// PipelineBinaryCache::Purpose); one that is not kept has still filled the driver's pipeline cache
/// and its binaries on disk, so the game makes it in milliseconds when it needs it. Free memory is
/// read every 16 pipelines; once it is below the limits no more are kept (the preload never takes
/// the memory the game needs later: RamReserveMiB of RAM stays free, and the free commit stays
/// above g_keep_line_mib). The pipelines the player used most are built first
/// (owl-pipeline-use.txt, below), so they are the ones kept. The small warm-up keeps the pipelines
/// the game used before down to its keep line, builds the others for the disk only and stops at
/// its stop line (SmallStepFor, Stopped); the tiny one keeps what it builds and stops at its line.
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
    /// `used_before`: the game drew with this pipeline in an earlier session (the use file).
    bool Keep(bool used_before = true) {
        if (PreparePass()) {
            return false; // it only builds for the disk: the game is started again afterwards
        }
        if (mode) {
            return mode == 1;
        }
        if (TinyWarmup()) {
            return true; // until it stops (Stopped, which every job asks first)
        }
        if (SmallWarmup()) {
            // Once the keep line is reached no more are kept: the rest is built for the disk.
            if (!used_before || keep_closed.load(std::memory_order_relaxed)) {
                return false;
            }
            if (SmallStepFor(true, CurrentMemoryUse().free_commit_mib,
                             g_keep_line_mib.load(std::memory_order_relaxed), 0) !=
                SmallStep::Keep) {
                keep_closed.store(true, std::memory_order_relaxed);
                return false;
            }
            return true;
        }
        if ((calls.fetch_add(1, std::memory_order_relaxed) & 15u) == 0) {
            const MemoryUse m = CurrentMemoryUse();
            keep.store(KeepPipeline(m.free_commit_mib, m.free_ram_mib, RamReserveMiB(),
                                    g_keep_line_mib.load(std::memory_order_relaxed)),
                       std::memory_order_relaxed);
        }
        return keep.load(std::memory_order_relaxed);
    }
    /// The small warm-up: whether the preload has to stop here (the free commit, read on every call,
    /// is under the stop line). Once it stops it stays stopped: what is left is built in game.
    /// This is what a job asks before it builds: other pipelines are being made at that moment,
    /// so only a free commit well under the line stops it (SmallStopSlackMiB).
    bool Stopped() {
        const u64 stop = g_small_stop_mib.load(std::memory_order_relaxed);
        if (!stop) {
            return false;
        }
        if (!stopped.load(std::memory_order_relaxed) &&
            SmallPreloadStops(CurrentMemoryUse().free_commit_mib, stop, true)) {
            stopped.store(true, std::memory_order_relaxed);
        }
        return stopped.load(std::memory_order_relaxed);
    }
    /// What the record reader asks before it reads one more: under the line it first waits for
    /// the pipelines that are being made (`wait_idle`) and looks again, so that the memory they
    /// hold for a moment does not end the preload.
    template <typename WaitIdle>
    bool StoppedForReader(WaitIdle&& wait_idle, u32 read = 0) {
        const u64 stop = g_small_stop_mib.load(std::memory_order_relaxed);
        if (!stop) {
            return false;
        }
        if (stopped.load(std::memory_order_relaxed)) {
            return true;
        }
        // (The tiny warm-up: `read` records are its budget, and its line has a job's slack.)
        const auto under = [&] {
            const u64 free = CurrentMemoryUse().free_commit_mib;
            return TinyWarmup() ? TinyReaderStops(read, free, stop) : SmallPreloadStops(free, stop);
        };
        if (!under()) {
            return false;
        }
        wait_idle();
        if (under()) {
            stopped.store(true, std::memory_order_relaxed);
        }
        return stopped.load(std::memory_order_relaxed);
    }
    /// Whether it has stopped (asks nothing of the system: what Stopped and StoppedForReader found).
    bool WasStopped() const {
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
    /// A pipeline record whose pipeline is on disk now (built for the disk only, or found there):
    /// it goes into the list of ParseFilled. TakeFilled hands over the ones noted since the last call.
    void NoteFilled(std::string&& record) {
        if (record.empty()) {
            return;
        }
        std::scoped_lock lock{filled_mutex};
        filled.push_back(std::move(record));
        ++filled_count;
    }
    std::vector<std::string> TakeFilled() {
        std::scoped_lock lock{filled_mutex};
        return std::exchange(filled, {});
    }
    u32 Filled() const {
        return filled_count.load(std::memory_order_relaxed);
    }

private:
    int mode = 0; ///< 0 auto, 1 all, 2 none
    std::atomic<u32> calls{0};
    std::atomic<bool> keep{true};
    std::atomic<bool> stopped{false};
    std::atomic<bool> keep_closed{false};
    std::atomic<u32> left_queued{0}, left_unread{0};
    std::mutex filled_mutex;
    std::vector<std::string> filled;
    std::atomic<u32> filled_count{0};
};

/// The list of pipeline records that are on disk for this driver (ParseFilled) in the cache folder.
inline std::filesystem::path FilledFile(const std::filesystem::path& folder) {
    return folder / "owl-pipeline-filled.txt";
}

/// Reads the list; one of another driver, or a damaged one, is started again with this driver's
/// header (its entries say nothing about this driver's files).
inline std::vector<std::string> LoadFilled(const std::filesystem::path& folder, u64 driver_tag) {
    std::string text;
    {
        std::ifstream in{FilledFile(folder), std::ios::binary};
        if (in) {
            std::stringstream buffer;
            buffer << in.rdbuf();
            text = buffer.str();
        }
    }
    const std::string header = FilledHeader(driver_tag);
    if (text.compare(0, header.size(), header) != 0 || text.size() <= header.size() ||
        text[header.size()] != '\n') {
        std::ofstream out{FilledFile(folder), std::ios::binary | std::ios::trunc};
        out << header << '\n';
        return {};
    }
    return ParseFilled(text, driver_tag);
}

/// Appends record names to the list (LoadFilled wrote its header).
inline void AppendFilled(const std::filesystem::path& folder, const std::vector<std::string>& names) {
    if (names.empty() || folder.empty()) {
        return;
    }
    std::ofstream out{FilledFile(folder), std::ios::binary | std::ios::app};
    for (const auto& name : names) {
        out << name << '\n';
    }
}

/// The prepare pass's state (ParsePrepare) in the cache folder.
inline std::filesystem::path PrepareFile(const std::filesystem::path& folder) {
    return folder / "owl-prepare.txt";
}
inline void LoadPrepare(const std::filesystem::path& folder, bool& after_prepare, u32& floor) {
    after_prepare = false;
    floor = 0;
    std::ifstream in{PrepareFile(folder), std::ios::binary};
    if (in) {
        std::stringstream buffer;
        buffer << in.rdbuf();
        ParsePrepare(buffer.str(), after_prepare, floor);
    }
}
inline void SavePrepare(const std::filesystem::path& folder, bool after_prepare, u32 floor) {
    std::ofstream out{PrepareFile(folder), std::ios::binary | std::ios::trunc};
    out << PrepareState(after_prepare, floor);
}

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
    if (CommitStoppedKeep(m.free_commit_mib, m.free_ram_mib, RamReserveMiB(),
                          g_keep_line_mib.load())) {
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

/// The player's line after a small warm-up (SizeForCommit): how many pipelines are ready, how many
/// more are on disk and how many were left for the game. The same prefix as the page-file note above.
inline void LogSmallMemory(u32 built, u32 on_disk, u32 left) {
    const MemoryUse m = CurrentMemoryUse();
    std::printf("OWL note: Windows' memory limit is tight: %llu MB of it (RAM + page file) is free "
                "after the shader preload, which ran in its %s mode: %s",
                static_cast<unsigned long long>(m.free_commit_mib),
                TinyWarmup() ? "smallest" : "small", SmallNoteText(built, on_disk, left).c_str());
    std::printf(". To help: close other programs before playing, or let Windows manage the page file "
                "size (Settings > System > About > Advanced system settings > Performance > Advanced > "
                "Virtual memory).\n");
    std::fflush(stdout);
}

} // namespace Vulkan::Warmup
