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
//   float_guard           1: colour exports to float targets write 0 for NaN and clamp to the
//                         format's largest value (FloatGuardLimit); 2 (test): NaN or Inf exports
//                         make the pixel magenta. Issue #29 (white dots in the menu on Arc).

#pragma once

#include <cstdint>
#include <limits>

#include "shader_recompiler/recompiler_toggles.h"
#include "video_core/amdgpu/pixel_format.h"

namespace Shader {

struct DeviceFallbacks {
    bool srgb_r8{};
    bool srgb_r8g8{};
    bool vertex_b10g11r11{};
    std::uint8_t float_guard{}; ///< 0 off, 1 on, 2 mark (vk_intel_compat.h FloatGuardOn / Mark)

    bool Any() const {
        return srgb_r8 || srgb_r8g8 || vertex_b10g11r11 || float_guard != 0;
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

/// The largest finite value a float colour target of this format holds, or 0 when the format is
/// not a float target the guard covers. B10G11R11 / R11G11B10: the 10-bit channel's 64512 (the
/// 11-bit ones reach 65024; one limit for the three keeps the shader simple). 16-bit: 65504.
/// 32-bit: the f32 maximum (only NaN and Inf change).
inline constexpr float FloatGuardLimit(AmdGpu::DataFormat data_format,
                                       AmdGpu::NumberFormat num_format) {
    if (num_format != AmdGpu::NumberFormat::Float) {
        return 0.0f;
    }
    switch (data_format) {
    case AmdGpu::DataFormat::Format10_11_11:
    case AmdGpu::DataFormat::Format11_11_10:
        return 64512.0f;
    case AmdGpu::DataFormat::Format16:
    case AmdGpu::DataFormat::Format16_16:
    case AmdGpu::DataFormat::Format16_16_16_16:
        return 65504.0f;
    case AmdGpu::DataFormat::Format32:
    case AmdGpu::DataFormat::Format32_32:
    case AmdGpu::DataFormat::Format32_32_32:
    case AmdGpu::DataFormat::Format32_32_32_32:
        return std::numeric_limits<float>::max();
    default:
        return 0.0f;
    }
}

/// What the guard (mode 1) writes for one exported channel: the shader does the same with IR
/// operations (export.cpp); this is the reference the unit test checks.
inline float GuardFloatExport(float value, float limit) {
    if (value != value) {
        return 0.0f;
    }
    return value > limit ? limit : value < -limit ? -limit : value;
}

/// Zero when nothing is on, so other GPUs keep their shader cache version.
inline constexpr std::uint32_t ShaderBinarySalt(const DeviceFallbacks& fallbacks) {
    return (fallbacks.srgb_r8 ? 1u : 0u) | (fallbacks.srgb_r8g8 ? 2u : 0u) |
           (fallbacks.vertex_b10g11r11 ? 4u : 0u) | (fallbacks.float_guard == 1 ? 8u : 0u) |
           (fallbacks.float_guard == 2 ? 16u : 0u);
}
inline constexpr std::uint32_t DeviceFallbackSaltBits = 5;

/// The shader binary cache version (vk_pipeline_serialization.cpp), as separate bit fields so no
/// two combinations of settings share a version:
///   bits 0-5   the base version plus 16 x the lighting test salt (vk_lighting_test.h), below 64
///   bits 6-12  64 x the recompiler switches (Toggles::ShaderBinarySalt, ShaderBinarySaltBits);
///              bit 12 (soft shadows) only in the metas of its two shaders, never in the cache's
///   bits 13-17 8192 x the device fallbacks above (Intel compatibility)
/// The fallbacks were 4096 x until 2026-12-26: once "Softer shadow edges" took the toggles' 7th bit
/// (64 x 64 = 4096), soft shadows on and the R8 sRGB fallback alone gave the same version.
inline constexpr std::uint32_t ToggleSaltUnit = 64u;
inline constexpr std::uint32_t DeviceFallbackSaltUnit = ToggleSaltUnit
                                                        << Toggles::ShaderBinarySaltBits;
static_assert(DeviceFallbackSaltUnit == 8192u);

inline constexpr std::uint32_t ComposeShaderBinaryVersion(std::uint32_t base_with_lighting,
                                                          std::uint32_t toggles,
                                                          std::uint32_t fallbacks) {
    return base_with_lighting + ToggleSaltUnit * toggles + DeviceFallbackSaltUnit * fallbacks;
}

} // namespace Shader
