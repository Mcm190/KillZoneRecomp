// gow3 (issue #18): the device staging ring prewarm size per card.
#include <cassert>
#include <cstdio>

#include "video_core/renderer_vulkan/vk_staging_prewarm.h"

using Vulkan::StagingPrewarm::DeviceCapMb;
using Vulkan::StagingPrewarm::DeviceMb;

using Vulkan::StagingPrewarm::ForCommit;

// Free commit with room for everything: the card rule alone.
constexpr uint64_t ROOMY = 64000;

int main() {
    assert(DeviceMb(2048, 24000, nullptr, ROOMY) == 2048); // 24 GB: as before
    assert(DeviceMb(2048, 16000, nullptr, ROOMY) == 2048);
    assert(DeviceMb(2048, 12000, nullptr, ROOMY) == 2048); // the edge keeps today's behaviour
    assert(DeviceMb(2048, 11999, nullptr, ROOMY) == 749);
    assert(DeviceMb(2048, 8144, nullptr, ROOMY) == 509);   // an 8 GB card
    assert(DeviceMb(2048, 6365, nullptr, ROOMY) == 397);   // the reporter's startup budget
    assert(DeviceMb(2048, 4096, nullptr, ROOMY) == 256);
    assert(DeviceMb(2048, 1024, nullptr, ROOMY) == 128);   // floor
    assert(DeviceMb(256, 8144, nullptr, ROOMY) == 256);    // never above what was asked
    assert(DeviceMb(2048, 0, nullptr, ROOMY) == 2048);     // no budget known: unchanged
    assert(DeviceMb(2048, 8144, "", ROOMY) == 509);
    assert(DeviceMb(2048, 8144, "1024", ROOMY) == 1024);   // override wins, both ways
    assert(DeviceMb(2048, 24000, "0", ROOMY) == 0);
    // gow3 (RAM5): video memory is commit too: the ring gets what the free commit has beyond
    // what the game still takes (12000 MiB), never under 128 MiB.
    constexpr uint64_t ROOM = Vulkan::StagingPrewarm::COMMIT_ROOM_MB;
    static_assert(ROOM == 12800);
    static_assert(ForCommit(2048, ROOM + 2048) == 2048);  // room for all of it
    static_assert(ForCommit(2048, ROOM + 2047) == 2047);
    static_assert(ForCommit(2048, ROOM + 1000) == 1000);
    static_assert(ForCommit(2048, ROOM + 100) == 128);    // floor
    static_assert(ForCommit(2048, 9000) == 128);    // the 16 GB PC of the report (8.9 GiB free)
    static_assert(ForCommit(2048, 0) == 128);
    static_assert(ForCommit(64, 9000) == 64);       // never above what was asked
    static_assert(ForCommit(2048, Vulkan::StagingPrewarm::COMMIT_UNKNOWN) == 2048);
    assert(DeviceMb(2048, 24000, nullptr, 9000) == 128);   // a big card on a PC short of commit
    assert(DeviceMb(2048, 24000, nullptr, ROOM + 1000) == 1000);
    assert(DeviceMb(2048, 8144, nullptr, ROOM + 1000) == 509);   // the smaller of the two rules
    assert(DeviceMb(2048, 8144, nullptr, ROOM + 200) == 200);
    assert(DeviceMb(2048, 24000, "2048", 9000) == 2048);   // the override still wins
    assert(DeviceMb(2048, 24000, "0", 9000) == 0);
    // The growth cap of the device ring (issue #18 headroom).
    assert(DeviceCapMb(24000, nullptr, ROOMY) == 0);        // big card: no cap
    assert(DeviceCapMb(12000, nullptr, ROOMY) == 0);
    assert(DeviceCapMb(0, nullptr, ROOMY) == 0);            // unknown budget: no cap
    assert(DeviceCapMb(11999, nullptr, ROOMY) == 1024);     // 1999 -> clamped to 1024
    assert(DeviceCapMb(8144, nullptr, ROOMY) == 1024);      // 1357 -> 1024
    assert(DeviceCapMb(6352, nullptr, ROOMY) == 1024);      // the emulated 8 GB budget: 1058 -> 1024
    assert(DeviceCapMb(5873, nullptr, ROOMY) == 978);       // the reporter's budget
    assert(DeviceCapMb(4096, nullptr, ROOMY) == 682);
    assert(DeviceCapMb(1024, nullptr, ROOMY) == 256);       // floor
    assert(DeviceCapMb(8144, "", ROOMY) == 1024);
    assert(DeviceCapMb(8144, "512", ROOMY) == 512);         // override wins, both ways
    assert(DeviceCapMb(24000, "768", ROOMY) == 768);
    assert(DeviceCapMb(8144, "0", ROOMY) == 0);
    // RAM5: little free commit when the renderer starts: the ring stops growing at 512 MiB on any
    // card (video memory is commit).
    using Vulkan::StagingPrewarm::COMMIT_ROOM_MB;
    using Vulkan::StagingPrewarm::LOW_COMMIT_CAP_MB;
    assert(LOW_COMMIT_CAP_MB == 512);
    assert(DeviceCapMb(24000, nullptr, 9000) == 512);       // the 16 GB PC of the report, big card
    assert(DeviceCapMb(0, nullptr, 9000) == 512);
    assert(DeviceCapMb(8144, nullptr, 9000) == 512);        // the smaller of the two rules
    assert(DeviceCapMb(1024, nullptr, 9000) == 256);
    assert(DeviceCapMb(24000, nullptr, COMMIT_ROOM_MB - 1) == 512);
    assert(DeviceCapMb(24000, nullptr, COMMIT_ROOM_MB) == 0);
    assert(DeviceCapMb(24000, nullptr, Vulkan::StagingPrewarm::COMMIT_UNKNOWN) == 0);
    assert(DeviceCapMb(24000, "0", 9000) == 0);             // the override still wins
    assert(DeviceCapMb(24000, "2048", 9000) == 2048);
    // The host ring's level-load fill leaves 300 flips after its last use, as the device ring's;
    // its 16 MiB blocks keep the ring's 3000, the low-RAM 120 stays, and the device ring is unchanged.
    using Vulkan::StagingPrewarm::IdleFramesFor;
    assert(IdleFramesFor(true, 3000) == 300);
    assert(IdleFramesFor(false, 3000) == 3000);
    assert(IdleFramesFor(true, 120) == 120);
    assert(IdleFramesFor(false, 120) == 120);
    assert(IdleFramesFor(true, 300) == 300);
    std::puts("staging-prewarm-test: ok");
    return 0;
}
