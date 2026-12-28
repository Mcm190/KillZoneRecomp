// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <vector>

namespace Vulkan::TexturePackFile {

/// Gives a texture pack file's bytes back to the system once its image is uploaded (or the load is
/// put off or refused). `file = {}` does not: it is vector::operator=(initializer_list), which only
/// clears the elements and keeps the capacity, so every pack texture loaded kept its whole file in
/// RAM for the rest of the session (with the Best pack about 8 GB of private commit at 4K on a 4090,
/// on top of the images in video memory).
template <typename T>
void Release(std::vector<T>& bytes) {
    std::vector<T>{}.swap(bytes);
}

} // namespace Vulkan::TexturePackFile
