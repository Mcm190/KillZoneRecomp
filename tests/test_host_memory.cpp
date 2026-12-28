// SPDX-License-Identifier: GPL-2.0-or-later
// vk_host_memory.h: when the renderer treats the host as short of memory (issue #5). No game or
// Vulkan device required.
#include <cassert>
#include <cstdio>

#include "video_core/renderer_vulkan/vk_host_memory.h"
#include "video_core/renderer_vulkan/vk_job_memory.h"

using namespace Vulkan::HostMemory;

int main() {
    assert(LowThresholdMb(nullptr) == 2048 && LowThresholdMb("") == 2048 && LowThresholdMb("abc") == 2048);
    assert(LowThresholdMb("0") == 0 && LowThresholdMb("100000") == 100000);

    const uint64_t GiB = 1024 * MiB;
    assert(!IsLow(3 * GiB, 2048));
    assert(IsLow(GiB, 2048));
    assert(!IsLow(2 * GiB, 2048)); // exactly the threshold is not low
    assert(!IsLow(GiB, 0));        // 0 turns it off
    assert(!IsLow(UNKNOWN, 2048)); // unknown is never "low"
    assert(IsLow(40 * GiB, 100000)); // the test knob: low everywhere

    assert(KeepBlocks(false, 32) == 32 && KeepBlocks(true, 32) == 4 && KeepBlocks(true, 2) == 2);
    assert(IdleFrames(false, 3000) == 3000 && IdleFrames(true, 3000) == 120 && IdleFrames(true, 60) == 60);

    // The host prewarm leaves 3.5 GiB of RAM free: all of 2 GiB on a roomy PC, less on a 16 GB one.
    assert(PrewarmHostBytes(2 * GiB, 20 * GiB) == 2 * GiB);
    assert(PrewarmHostBytes(2 * GiB, 5 * GiB + 512 * MiB) == 2 * GiB);
    assert(PrewarmHostBytes(2 * GiB, 4 * GiB) == 4 * GiB - 3584 * MiB);   // 512 MiB
    assert(PrewarmHostBytes(2 * GiB, 3584 * MiB + 255 * MiB) == 0);       // under the minimum: none
    assert(PrewarmHostBytes(2 * GiB, GiB) == 0);
    assert(PrewarmHostBytes(2 * GiB, UNKNOWN) == 2 * GiB);
    const uint64_t ram_now = FreeRamBytes();
    assert(ram_now == UNKNOWN || ram_now > 16 * MiB);

    // A job's limit on the process (RAM5): what is left under it, never more than the system has.
    static_assert(CommitRoom(28413 * MiB, 0, 3000 * MiB) == 28413 * MiB, "no limit: the system's");
    static_assert(CommitRoom(28413 * MiB, 12493 * MiB, 3000 * MiB) == 9493 * MiB,
                  "a limit of 12.2 GB with 3 GB committed leaves 9.5 GB");
    static_assert(CommitRoom(5000 * MiB, 12493 * MiB, 3000 * MiB) == 5000 * MiB,
                  "the system's free commit when that is less");
    static_assert(CommitRoom(28413 * MiB, 12493 * MiB, 13000 * MiB) == 0, "over the limit: nothing");
    assert(JobCommitLimitBytes() != 0 || JobCommitRoomBytes() == UNKNOWN);

    // A refused allocation (RAM5, crash matrix cell H01): the reserve first, then a wait, then the end.
    using Reserve::AfterFailure, Reserve::OnFailure, Reserve::OnTick;
    static_assert(AfterFailure(true, 0) == OnFailure::GiveReserve, "the reserve is given back first");
    static_assert(AfterFailure(true, 10000) == OnFailure::GiveReserve, "whenever it is there");
    static_assert(AfterFailure(false, 0) == OnFailure::Wait && AfterFailure(false, 2999) == OnFailure::Wait,
                  "without it the allocation waits for what the renderer frees");
    static_assert(AfterFailure(false, 3000) == OnFailure::GiveUp, "and the game ends after the patience");
    static_assert(OnTick(true, 5000) == 0 && OnTick(true, 191) == -1, "given back when commit is nearly gone");
    static_assert(OnTick(false, 2047) == 0 && OnTick(false, 2048) == 1, "taken again when the room is back");
    // Refused video memory (a buffer, an arena block): commit is the cause only when little is free.
    using Reserve::AfterRefusal, Reserve::OnRefusal;
    static_assert(AfterRefusal(true, false, 0, 24, 0) == OnRefusal::NotCommit, "free commit unknown: the caller's error");
    static_assert(AfterRefusal(true, true, 24 + 2048, 24, 0) == OnRefusal::NotCommit, "commit to spare: the card is full");
    static_assert(AfterRefusal(false, true, 9000, 24, 5000) == OnRefusal::NotCommit, "whatever was waited");
    static_assert(AfterRefusal(true, true, 24 + 2047, 24, 0) == OnRefusal::GiveReserve, "little commit: the reserve first");
    static_assert(AfterRefusal(false, true, 700, 16, 0) == OnRefusal::Wait && AfterRefusal(false, true, 0, 24, 2999) == OnRefusal::Wait,
                  "then a wait for Windows");
    static_assert(AfterRefusal(false, true, 0, 24, 3000) == OnRefusal::GiveUp, "then the game's own end, not an assertion");
    // How far the page file can grow (the texture pack counts it as commit it may take).
    static_assert(PageFileMaxMiB(true, 0, 16384, 512000) == 49152, "system-managed: three times the RAM");
    static_assert(PageFileMaxMiB(true, 0, 16384, 240000) == 30000, "no more than an eighth of the volume");
    static_assert(PageFileMaxMiB(true, 0, 1024, 512000) == 4096, "or 4 GB on a PC with little RAM");
    static_assert(PageFileMaxMiB(false, 8192, 16384, 512000) == 8192, "a set size: its maximum");
    static_assert(PageFileGrowMiB(49152, 2432, 200000) == 46720, "what the file may still add");
    static_assert(PageFileGrowMiB(49152, 2432, 20000) == 15904, "the drive's free space less 4 GB");
    static_assert(PageFileGrowMiB(8192, 8192, 200000) == 0, "a fixed page file at its size");
    static_assert(PageFileGrowMiB(0, 0, 200000) == 0, "no page file");
    static_assert(PageFileGrowMiB(49152, 2432, 3000) == 0, "a full drive");
    (void)CommitGrowMiB();               // reads this PC's settings: must not fail
    assert(!Reserve::TakeEmergency());   // nothing happened yet
    assert(!Reserve::Give("test"));      // never armed here: nothing to give
    assert(!Reserve::VideoMemoryRefused(24ull << 20));   // not armed: the caller's own error stands
    const uint64_t free_now = FreeCommitBytes();
    assert(free_now == UNKNOWN || free_now > 16 * MiB);
    std::puts("PASS: host memory policy");
    return 0;
}
