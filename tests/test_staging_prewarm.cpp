// gow3 (issue #18): the device staging ring prewarm size per card.
#include <cassert>
#include <cstdio>

#include "video_core/renderer_vulkan/vk_staging_prewarm.h"

using Vulkan::StagingPrewarm::DeviceCapMb;
using Vulkan::StagingPrewarm::DeviceMb;

int main() {
    assert(DeviceMb(2048, 24000, nullptr) == 2048); // 24 GB: as before
    assert(DeviceMb(2048, 16000, nullptr) == 2048);
    assert(DeviceMb(2048, 12000, nullptr) == 2048); // the edge keeps today's behaviour
    assert(DeviceMb(2048, 11999, nullptr) == 749);
    assert(DeviceMb(2048, 8144, nullptr) == 509);   // an 8 GB card
    assert(DeviceMb(2048, 6365, nullptr) == 397);   // the reporter's startup budget
    assert(DeviceMb(2048, 4096, nullptr) == 256);
    assert(DeviceMb(2048, 1024, nullptr) == 128);   // floor
    assert(DeviceMb(256, 8144, nullptr) == 256);    // never above what was asked
    assert(DeviceMb(2048, 0, nullptr) == 2048);     // no budget known: unchanged
    assert(DeviceMb(2048, 8144, "") == 509);
    assert(DeviceMb(2048, 8144, "1024") == 1024);   // override wins, both ways
    assert(DeviceMb(2048, 24000, "0") == 0);
    // The growth cap of the device ring (issue #18 headroom).
    assert(DeviceCapMb(24000, nullptr) == 0);        // big card: no cap
    assert(DeviceCapMb(12000, nullptr) == 0);
    assert(DeviceCapMb(0, nullptr) == 0);            // unknown budget: no cap
    assert(DeviceCapMb(11999, nullptr) == 1024);     // 1999 -> clamped to 1024
    assert(DeviceCapMb(8144, nullptr) == 1024);      // 1357 -> 1024
    assert(DeviceCapMb(6352, nullptr) == 1024);      // the emulated 8 GB budget: 1058 -> 1024
    assert(DeviceCapMb(5873, nullptr) == 978);       // the reporter's budget
    assert(DeviceCapMb(4096, nullptr) == 682);
    assert(DeviceCapMb(1024, nullptr) == 256);       // floor
    assert(DeviceCapMb(8144, "") == 1024);
    assert(DeviceCapMb(8144, "512") == 512);         // override wins, both ways
    assert(DeviceCapMb(24000, "768") == 768);
    assert(DeviceCapMb(8144, "0") == 0);
    std::puts("staging-prewarm-test: ok");
    return 0;
}
