// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>

// gow3 (issue #5, low RAM): what the host side of the renderer may do while Windows has little
// free commit (RAM + page file). The guest memory alone takes 4.8-5.6 GiB of it; the staging rings
// grew by 16 MiB blocks (1.9 GiB in the level load of chapter 2) while the GPU still held the
// others. Below the threshold the rings stop growing (they wait for the oldest block) and give
// idle blocks back sooner. PCs with room never see a difference.
namespace Vulkan::HostMemory {

inline constexpr uint64_t MiB = UINT64_C(1) << 20;
inline constexpr uint64_t DEFAULT_LOW_MB = 2048;
inline constexpr uint64_t UNKNOWN = UINT64_MAX;

/// Free commit in bytes (Windows: RAM + page file not yet charged; Linux: MemAvailable + SwapFree);
/// UNKNOWN when the system does not say. On Windows never more than a job leaves this process
/// (vk_job_memory.h: JobCommitRoomBytes).
uint64_t FreeCommitBytes();

/// How far Windows can still raise the commit limit by growing the page file, in MiB.
/// Microsoft's rule for a system-managed page file: it grows up to three times the RAM or 4 GB,
/// whichever is larger, and no further than one eighth of its volume ("Introduction to the page
/// file", learn.microsoft.com); a page file of a set size grows to its set maximum.
constexpr uint64_t PageFileMaxMiB(bool system_managed, uint64_t set_max_mib, uint64_t ram_mib,
                                  uint64_t volume_mib) {
    return system_managed ? std::min(std::max<uint64_t>(3 * ram_mib, 4096), volume_mib / 8)
                          : set_max_mib;
}
/// Disk space the estimate leaves alone on the page file's drive.
inline constexpr uint64_t PageFileDiskKeepMiB = 4096;
constexpr uint64_t PageFileGrowMiB(uint64_t max_mib, uint64_t current_mib, uint64_t disk_free_mib) {
    const uint64_t by_file = max_mib > current_mib ? max_mib - current_mib : 0;
    const uint64_t by_disk = disk_free_mib > PageFileDiskKeepMiB ? disk_free_mib - PageFileDiskKeepMiB : 0;
    return std::min(by_file, by_disk);
}
/// The same for this PC, read from Windows' page file settings and the drives' free space. 0 when
/// the limit cannot move: no page file, one at its maximum, a full drive, or a job's limit on the
/// process (and where it is not known: Linux).
uint64_t CommitGrowMiB();

/// gow3 (RAM5): what the game does when Windows refuses it memory. Under a commit limit that
/// cannot move (a fixed page file, a full disk; tools\job_limit.py) the game ended with an uncaught
/// std::bad_alloc when a level started at 4K with the Best pack (crash matrix cell H01). Now:
///  - the game holds a reserve of commit it never touches (ReserveMiB). When an allocation fails
///    the reserve is given back, so the allocation goes through, and the renderer is told
///    (TakeEmergency): the texture pack gives its images back and idle staging memory goes;
///  - a failed allocation with the reserve gone waits for that memory (PatienceMs at most);
///  - only then the game ends, with a line that says why and exit code 21, not with a crash;
///  - the reserve is taken again when RearmMiB of commit are free.
namespace Reserve {
inline constexpr uint64_t ReserveMiB = 384, LowMiB = 192, RearmMiB = 2048, PatienceMs = 3000;
enum class OnFailure : uint8_t { GiveReserve, Wait, GiveUp };
/// What a failed allocation does: `held` = the reserve is still there; `waited_ms` = how long this
/// thread has been failing in a row.
constexpr OnFailure AfterFailure(bool held, uint64_t waited_ms, uint64_t patience_ms = PatienceMs) {
    return held ? OnFailure::GiveReserve
                : waited_ms < patience_ms ? OnFailure::Wait : OnFailure::GiveUp;
}
/// What the once-a-second check does with the reserve: +1 take it (again), -1 give it back (commit
/// is nearly gone: an allocation is about to fail), 0 nothing.
constexpr int OnTick(bool held, uint64_t free_commit_mib) {
    return held ? (free_commit_mib < LowMiB ? -1 : 0) : (free_commit_mib >= RearmMiB ? 1 : 0);
}
/// What a refused allocation of video memory does. Video memory is commit on Windows, so a PC out
/// of commit refuses it as a full card does. Commit is the cause when less than the request and
/// VideoMarginMiB is free (the driver commits in blocks larger than the request): the reserve goes
/// back, then the game waits, then it ends with its out-of-memory line. With commit to spare the
/// card itself is full and the caller's own error stands.
inline constexpr uint64_t VideoMarginMiB = 2048;
enum class OnRefusal : uint8_t { NotCommit, GiveReserve, Wait, GiveUp };
constexpr OnRefusal AfterRefusal(bool held, bool commit_known, uint64_t free_commit_mib,
                                 uint64_t need_mib, uint64_t waited_ms,
                                 uint64_t patience_ms = PatienceMs) {
    if (!commit_known || free_commit_mib >= need_mib + VideoMarginMiB) {
        return OnRefusal::NotCommit;
    }
    return held ? OnRefusal::GiveReserve
                : waited_ms < patience_ms ? OnRefusal::Wait : OnRefusal::GiveUp;
}
/// Takes the reserve and makes failed allocations come here (once; GOW3_COMMIT_RESERVE=0: off).
void Arm();
/// Gives the reserve back; true when it was there. `why` goes to game.log.
bool Give(const char* why);
/// The once-a-second check (the GPU thread), with the free commit in MiB.
void Tick(uint64_t free_commit_mib);
/// True once after the reserve was given back or an allocation had to wait: the caller frees
/// what it can (the GPU thread).
bool TakeEmergency();
/// The driver refused `bytes` of video memory (a buffer, a block of the buffer arena), on any
/// thread. True: try again (the reserve was given back, or the game waited a moment: PatienceMs
/// in all, then it ends with the out-of-memory line, exit 21). False: commit is not the cause, or
/// the reserve is off: the caller's own error.
bool VideoMemoryRefused(uint64_t bytes);
} // namespace Reserve

/// Free physical RAM in bytes (Windows: available = free + standby; Linux: MemAvailable); UNKNOWN when not said.
uint64_t FreeRamBytes();

/// RAM left free for the game (and the texture pack, which stops loading under 2.5 GB and resumes at
/// 3.5 GB) while the loading screen fills the host staging ring with zeroed pages.
inline constexpr uint64_t PREWARM_RAM_KEEP_MB = 3584;
/// What the host prewarm may fill to, from the free RAM: the full target when the PC has the room (a
/// 32 GB PC), less on a PC with little RAM (a 16 GB one), nothing under MIN_PREWARM_MB. The ring only
/// saves allocation stalls during the load: a smaller one costs a little load time, never a pixel.
inline constexpr uint64_t MIN_PREWARM_MB = 256;
constexpr uint64_t PrewarmHostBytes(uint64_t target_bytes, uint64_t free_ram_bytes) {
    if (free_ram_bytes == UINT64_MAX) {
        return target_bytes; // unknown: as before
    }
    const uint64_t keep = PREWARM_RAM_KEEP_MB * MiB;
    const uint64_t room = free_ram_bytes > keep ? free_ram_bytes - keep : 0;
    const uint64_t bytes = room < target_bytes ? room : target_bytes;
    return bytes < MIN_PREWARM_MB * MiB ? 0 : bytes;
}

/// GOW3_HOST_LOW_MB: low when the free commit is under this many MiB. 0 never; unset 2048.
/// A large value (100000) makes the low-memory paths run on any PC, for testing.
uint64_t LowThresholdMb(const char* env);

constexpr bool IsLow(uint64_t free_commit_bytes, uint64_t threshold_mb) {
    return threshold_mb != 0 && free_commit_bytes != UNKNOWN && free_commit_bytes < threshold_mb * MiB;
}

/// Blocks a ring keeps beyond their idle time, and the idle time, while memory is low.
constexpr uint64_t KeepBlocks(bool low, uint64_t normal) {
    return low ? std::min<uint64_t>(normal, 4) : normal;
}
constexpr uint64_t IdleFrames(bool low, uint64_t normal) {
    return low ? std::min<uint64_t>(normal, 120) : normal;
}

} // namespace Vulkan::HostMemory
