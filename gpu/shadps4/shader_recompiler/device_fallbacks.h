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
//                         format's largest value (FloatGuardLimit); where the target stores no
//                         alpha (FloatTargetStoresAlpha) the exported alpha is only a blend factor
//                         and gets 0 for NaN and -Inf and 1 for +Inf. 2 (test): a pixel with a
//                         NaN or Inf export is painted in the shader's mark colour (MarkColorOf),
//                         with black stripes when an interpolated input was NaN or Inf already.
//                         Issue #29 (white dots in the menu on Arc).
//   nan_minmax            V_MIN_F32 / V_MAX_F32, the three-operand forms and V_MED3_F32 drop a NaN
//                         operand, as the console does; SPIR-V's FMin / FMax leave that case to
//                         the driver. The legacy forms find their NaN from the bits.
//   quad_derivative       the quad broadcast of DS_SWIZZLE_B32 (the game's own derivatives, 786
//                         fragment shaders) is built from fine derivatives and the pixel's place in
//                         its 2x2 quad instead of the subgroup operation, whose result is undefined
//                         where a helper invocation is not kept alive.
//   test_quad_self,       tests on any GPU, never set for players: a quad broadcast returns the
//   test_minmax_nan       pixel's own value / min and max return NaN when an operand is NaN. They
//                         reproduce what a driver may do, so the mark can show the picture. They
//                         stand for the driver: where the matching fix is on, the fix decides.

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
    bool nan_minmax{};
    bool quad_derivative{};
    bool test_quad_self{};
    bool test_minmax_nan{};

    bool Any() const {
        return srgb_r8 || srgb_r8g8 || vertex_b10g11r11 || float_guard != 0 || nan_minmax ||
               quad_derivative || test_quad_self || test_minmax_nan;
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

/// Whether a float target keeps the alpha a shader exports. Where it does not (10_11_11,
/// 11_11_10 and the formats of one to three channels) that alpha is only the blend factor.
inline constexpr bool FloatTargetStoresAlpha(AmdGpu::DataFormat data_format) {
    return data_format == AmdGpu::DataFormat::Format16_16_16_16 ||
           data_format == AmdGpu::DataFormat::Format32_32_32_32;
}

/// What the guard (mode 1) writes for an exported alpha that is only a blend factor: an infinite
/// one times the colour gave the black and white blocks of issue #29 round 3 with the colour rule
/// (64512 x source + (1 - 64512) x target). +Inf means "covered" here, so 1; NaN and -Inf 0.
inline float GuardFloatExportAlpha(float value, float limit) {
    if (value != value) {
        return 0.0f;
    }
    if (value > std::numeric_limits<float>::max()) {
        return 1.0f;
    }
    if (value < -std::numeric_limits<float>::max()) {
        return 0.0f;
    }
    return value > limit ? limit : value < -limit ? -limit : value;
}

/// V_MIN_F32 / V_MAX_F32 on the console outside IEEE mode: a NaN operand is dropped, the other one
/// is the result (both NaN: NaN). The reference for IR::MinMaxWithNanRule.
inline float NanDroppingMin(float a, float b) {
    return a != a ? b : b != b ? a : a < b ? a : b;
}
inline float NanDroppingMax(float a, float b) {
    return a != a ? b : b != b ? a : a > b ? a : b;
}

/// V_MED3_F32 on the console: with a NaN among the three, the smallest of them by the rule above;
/// otherwise the middle one. The reference for IR::MedianWithNanRule.
inline float NanDroppingMedian(float a, float b, float c) {
    if (a != a || b != b || c != c) {
        return NanDroppingMin(NanDroppingMin(a, b), c);
    }
    const float low = a < b ? a : b, high = a < b ? b : a;
    return c < low ? low : c > high ? high : c;
}

/// The mark colour of a fragment shader (float_guard 2), so a photo of the screen names the shader
/// that wrote the NaN. The five float-target writers of the main menu (issue #29,
/// owl-tools/research/ISSUE-29-ARC-ROUND3.md) have fixed, different colours that no other shader
/// gets; every other shader is magenta or orange by its hash, and game.log lists each shader the
/// translator saw with its colour.
struct MarkColor {
    float r, g, b;
    const char* name;
};
inline constexpr MarkColor MarkColorOf(std::uint64_t pgm_hash) {
    constexpr MarkColor palette[7]{{1.0f, 0.0f, 1.0f, "magenta"}, {0.0f, 1.0f, 0.0f, "green"},
                                   {1.0f, 1.0f, 0.0f, "yellow"},  {0.0f, 1.0f, 1.0f, "cyan"},
                                   {1.0f, 0.0f, 0.0f, "red"},     {0.0f, 0.0f, 1.0f, "blue"},
                                   {1.0f, 0.5f, 0.0f, "orange"}};
    switch (pgm_hash) {
    case 0x436205b6ull: // UI with edge anti-aliasing (the suspect)
        return palette[1];
    case 0x12aa4f1eull: // UI, texture times colour
        return palette[2];
    case 0xbf6313e0ull: // 9-tap blur
        return palette[3];
    case 0xf64a47ccull: // gamma copy
        return palette[4];
    case 0x0cf20c1aull: // constant colour
        return palette[5];
    default:
        return palette[((((pgm_hash ^ (pgm_hash >> 32)) * 0x9E3779B1ull) >> 16) & 1) ? 6 : 0];
    }
}

/// Zero when nothing is on, so other GPUs keep their shader cache version. 8 and 16 were the guard
/// and the mark of Intel test build 2 (alpha like a colour, one mark colour): not used again, so a
/// cache from that build is never taken for this one.
inline constexpr std::uint32_t ShaderBinarySalt(const DeviceFallbacks& fallbacks) {
    return (fallbacks.srgb_r8 ? 1u : 0u) | (fallbacks.srgb_r8g8 ? 2u : 0u) |
           (fallbacks.vertex_b10g11r11 ? 4u : 0u) | (fallbacks.float_guard == 1 ? 32u : 0u) |
           (fallbacks.float_guard == 2 ? 64u : 0u) | (fallbacks.nan_minmax ? 128u : 0u) |
           (fallbacks.quad_derivative ? 256u : 0u) | (fallbacks.test_quad_self ? 512u : 0u) |
           (fallbacks.test_minmax_nan ? 1024u : 0u);
}
inline constexpr std::uint32_t DeviceFallbackSaltBits = 11;

/// The shader binary cache version (vk_pipeline_serialization.cpp), as separate bit fields so no
/// two combinations of settings share a version:
///   bits 0-5   the base version plus 16 x the lighting test salt (vk_lighting_test.h), below 64
///   bits 6-12  64 x the recompiler switches (Toggles::ShaderBinarySalt, ShaderBinarySaltBits);
///              bit 12 (soft shadows) only in the metas of its two shaders, never in the cache's
///   bits 13-23 8192 x the device fallbacks above (Intel compatibility)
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
