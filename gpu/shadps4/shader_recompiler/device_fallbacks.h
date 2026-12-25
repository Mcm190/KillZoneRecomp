// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (issue #14, Intel compatibility): formats the GPU cannot use as the game asks, which the
// recompiled shaders work around. Set once by Vulkan::Instance when the device is made, from the
// Intel compatibility switches (vk_intel_compat.h) and the driver's format support, before any
// shader is compiled. Kept out of Shader::Profile on purpose: Profile's size is part of every
// pipeline cache and of the shipped warm-up list, and a new field there would rebuild the cache of
// every player on every GPU. The shader binary cache version takes ShaderBinarySalt instead.
//
//   srgb_r8 / srgb_r8g8   R8 / R8G8 sRGB images are made as UNORM on this GPU (Instance::
//                         GetSupportedFormat): sampling decodes them to linear in the shader and
//                         colour exports to them encode to sRGB, so memory holds what the game
//                         expects and reads give what the hardware would return.
//   vertex_b10g11r11      B10G11R11 float vertex attributes are bound as R32_UINT and unpacked in
//                         the vertex shader.

#pragma once

#include <cstdint>

#include "video_core/amdgpu/pixel_format.h"

namespace Shader {

struct DeviceFallbacks {
    bool srgb_r8{};
    bool srgb_r8g8{};
    bool vertex_b10g11r11{};

    bool Any() const {
        return srgb_r8 || srgb_r8g8 || vertex_b10g11r11;
    }
    bool operator==(const DeviceFallbacks&) const = default;
};

inline DeviceFallbacks& DeviceFallbacksStorage() {
    static DeviceFallbacks fallbacks{};
    return fallbacks;
}

inline void SetDeviceFallbacks(const DeviceFallbacks& fallbacks) {
    DeviceFallbacksStorage() = fallbacks;
}

inline const DeviceFallbacks& ActiveDeviceFallbacks() {
    return DeviceFallbacksStorage();
}

/// A vertex attribute the pipeline binds as R32_UINT and the vertex shader unpacks.
inline bool IsB10G11R11VertexFallback(const DeviceFallbacks& fallbacks,
                                      AmdGpu::DataFormat data_format,
                                      AmdGpu::NumberFormat num_format) {
    return fallbacks.vertex_b10g11r11 && data_format == AmdGpu::DataFormat::Format10_11_11 &&
           num_format == AmdGpu::NumberFormat::Float;
}

/// Zero when nothing is on, so other GPUs keep their shader cache version.
inline std::uint32_t ShaderBinarySalt(const DeviceFallbacks& fallbacks) {
    return (fallbacks.srgb_r8 ? 1u : 0u) | (fallbacks.srgb_r8g8 ? 2u : 0u) |
           (fallbacks.vertex_b10g11r11 ? 4u : 0u);
}

} // namespace Shader
