// gow3 (issue #18 follow-up): VMA block size per card.
#include <cassert>
#include <cstdio>

#include "video_core/renderer_vulkan/vk_vma_blocks.h"

using Vulkan::VmaBlocks::PreferredMb;

int main() {
    assert(PreferredMb(23000, false, nullptr) == 0);   // big card: VMA default
    assert(PreferredMb(12000, false, nullptr) == 0);
    assert(PreferredMb(11999, false, nullptr) == 64);
    assert(PreferredMb(6352, false, nullptr) == 64);   // the emulated 8 GB card
    assert(PreferredMb(4096, false, nullptr) == 32);
    assert(PreferredMb(2048, false, nullptr) == 32);
    assert(PreferredMb(0, false, nullptr) == 0);       // unknown
    assert(PreferredMb(6000, true, nullptr) == 0);     // integrated
    assert(PreferredMb(6352, false, "") == 64);
    assert(PreferredMb(6352, false, "0") == 0);        // override: default
    assert(PreferredMb(23000, false, "128") == 128);   // override: any card
    std::puts("vma-blocks-test: ok");
    return 0;
}
