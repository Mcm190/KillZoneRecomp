// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// gow3 (issue #11): how many presenter frames frame generation keeps in its pool. The pool used to
// be the swapchain's image count (minImageCount + 2); when it runs empty the presenter drops the
// generated frame and shows only the game's own, so 2x lands at about 1.8 shown frames per game frame
// on a windowed Immediate swapchain. GOW3_FG_POOL_EXTRA=N (0..4, default 0 = unchanged) adds N frames.
// No Vulkan here (tests/test_frame_pool.cpp).

#include <algorithm>

namespace Gow3FramePool {

inline constexpr unsigned MaxExtra = 4;

/// Frames in the presenter pool. swapchain_images: the swapchain's image count; frame_gen: frame
/// generation chosen; extra: the requested extra frames (only used with frame generation).
inline unsigned PoolSize(unsigned swapchain_images, bool frame_gen, int extra) {
    if (!frame_gen || extra <= 0) {
        return swapchain_images;
    }
    return swapchain_images + std::min(static_cast<unsigned>(extra), MaxExtra);
}

} // namespace Gow3FramePool
