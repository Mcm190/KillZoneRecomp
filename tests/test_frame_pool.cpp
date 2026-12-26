// SPDX-License-Identifier: GPL-2.0-or-later
// gow3_frame_pool.h: the presenter's frame pool with frame generation. No game or Vulkan device.
#include <cassert>

#include "gow3_frame_pool.h"

using namespace Gow3FramePool;

int main() {
    // Default (extra 0): exactly the swapchain's image count, with or without frame generation.
    assert(PoolSize(5, false, 0) == 5);
    assert(PoolSize(5, true, 0) == 5);
    // Frame generation off ignores the request.
    assert(PoolSize(4, false, 3) == 4);
    // Extra frames add, negative values do nothing, the request is capped.
    assert(PoolSize(5, true, 2) == 7);
    assert(PoolSize(5, true, -1) == 5);
    assert(PoolSize(5, true, 4) == 9);
    assert(PoolSize(5, true, 99) == 9);
    return 0;
}
