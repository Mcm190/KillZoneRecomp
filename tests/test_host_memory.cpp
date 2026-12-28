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
    const uint64_t free_now = FreeCommitBytes();
    assert(free_now == UNKNOWN || free_now > 16 * MiB);
    std::puts("PASS: host memory policy");
    return 0;
}
