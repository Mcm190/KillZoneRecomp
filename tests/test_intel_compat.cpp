// SPDX-License-Identifier: GPL-2.0-or-later
// Intel compatibility (issue #14, vk_intel_compat.h and shader_recompiler/device_fallbacks.h): the
// switch parsing, which GPUs AUTO turns them on for, the game.log line, the cache version bits and
// the B10G11R11 / sRGB reference maths the shaders mirror. No game or Vulkan device required.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <limits>
#include <string_view>
#include <vector>

#include "shader_recompiler/device_fallbacks.h"
#include "video_core/renderer_vulkan/vk_intel_compat.h"
#include "video_core/renderer_vulkan/vk_lighting_test.h"

using namespace Vulkan;

namespace {

constexpr std::uint32_t Nvidia = 0x10DE;
constexpr std::uint32_t Amd = 0x1002;

bool Near(float a, float b, float tolerance = 1e-6f) {
    return std::fabs(a - b) <= tolerance * std::fmax(1.0f, std::fabs(b));
}

void TestParse() {
    using IntelCompat::Mode;
    using IntelCompat::ParseMode;
    assert(ParseMode(nullptr) == Mode::Auto);
    assert(ParseMode("") == Mode::Auto);
    assert(ParseMode("auto") == Mode::Auto);
    assert(ParseMode("AUTO") == Mode::Auto);
    assert(ParseMode("bogus") == Mode::Auto);
    for (const char* on : {"on", "1", "yes", "true", "On", "TRUE"}) {
        assert(ParseMode(on) == Mode::On);
    }
    for (const char* off : {"off", "0", "no", "false", "OFF"}) {
        assert(ParseMode(off) == Mode::Off);
    }
    assert(IntelCompat::ParseOverride(nullptr) == -1);
    assert(IntelCompat::ParseOverride("") == -1);
    assert(IntelCompat::ParseOverride("auto") == -1);
    assert(IntelCompat::ParseOverride("1") == 1);
    assert(IntelCompat::ParseOverride("0") == 0);
    // GOW3_INTEL_FLOAT_GUARD also takes "mark"; the other switches do not.
    assert(IntelCompat::ParseGuardOverride("mark") == IntelCompat::FloatGuardMark);
    assert(IntelCompat::ParseGuardOverride("MARK") == IntelCompat::FloatGuardMark);
    assert(IntelCompat::ParseGuardOverride("1") == 1);
    assert(IntelCompat::ParseGuardOverride("off") == 0);
    assert(IntelCompat::ParseGuardOverride(nullptr) == -1);
    assert(IntelCompat::ParseOverride("mark") == -1);
}

void TestResolve() {
    using IntelCompat::Flags;
    using IntelCompat::Mode;
    using IntelCompat::Resolve;
    const Flags all{true, true, true, true, IntelCompat::FloatGuardOn, true, true};
    const Flags none{};
    // AUTO: Intel only.
    assert(Resolve(Mode::Auto, IntelCompat::IntelVendorId) == all);
    assert(Resolve(Mode::Auto, Nvidia) == none);
    assert(Resolve(Mode::Auto, Amd) == none);
    // ON / OFF: any GPU.
    assert(Resolve(Mode::On, Nvidia) == all);
    assert(Resolve(Mode::Off, IntelCompat::IntelVendorId) == none);
    // A forced switch wins over the mode, the others follow it.
    IntelCompat::Overrides only_rect;
    only_rect.vertex_input_static = 0;
    only_rect.srgb_decode = 0;
    only_rect.vertex_b10g11r11 = 0;
    only_rect.float_guard = 0;
    only_rect.nan_minmax = 0;
    only_rect.quad_derivative = 0;
    assert((Resolve(Mode::Auto, IntelCompat::IntelVendorId, only_rect) ==
            Flags{.rectlist_gs = true}));
    IntelCompat::Overrides force_vertex;
    force_vertex.vertex_input_static = 1;
    assert((Resolve(Mode::Auto, Nvidia, force_vertex) == Flags{.vertex_input_static = true}));
    assert((Resolve(Mode::Off, Amd, force_vertex) == Flags{.vertex_input_static = true}));
    IntelCompat::Overrides drop_srgb;
    drop_srgb.srgb_decode = 0;
    assert((Resolve(Mode::On, Amd, drop_srgb) ==
            Flags{.vertex_input_static = true, .rectlist_gs = true, .vertex_b10g11r11 = true,
                  .float_guard = IntelCompat::FloatGuardOn, .nan_minmax = true,
                  .quad_derivative = true}));
    // Issue #29: the float guard is on with the others on Intel, off elsewhere, and its mark mode
    // can be forced alone on any GPU (the 4090 test).
    IntelCompat::Overrides mark;
    mark.float_guard = IntelCompat::FloatGuardMark;
    assert((Resolve(Mode::Auto, Nvidia, mark) ==
            Flags{.float_guard = IntelCompat::FloatGuardMark}));
    IntelCompat::Overrides no_guard;
    no_guard.float_guard = 0;
    assert((Resolve(Mode::Auto, IntelCompat::IntelVendorId, no_guard) ==
            Flags{true, true, true, true, 0, true, true}));
    // Issue #29, round 3: the two shader-arithmetic switches follow the mode like the others and
    // can be taken out or forced one by one (the reporter's A/B starts).
    IntelCompat::Overrides no_quad;
    no_quad.quad_derivative = 0;
    assert((Resolve(Mode::Auto, IntelCompat::IntelVendorId, no_quad) ==
            Flags{true, true, true, true, IntelCompat::FloatGuardOn, true, false}));
    IntelCompat::Overrides only_minmax;
    only_minmax.nan_minmax = 1;
    assert((Resolve(Mode::Auto, Nvidia, only_minmax) == Flags{.nan_minmax = true}));
    assert((Flags{.quad_derivative = true}.Any()) && (Flags{.nan_minmax = true}.Any()));
}

void TestMarker() {
    using IntelCompat::Marker;
    using IntelCompat::Mode;
    const IntelCompat::Flags all{true, true, true, true, IntelCompat::FloatGuardOn, true, true};
    assert(Marker(Mode::Auto, IntelCompat::IntelVendorId, all) ==
           "Intel compatibility: auto (Intel GPU): vertex-input-static rectlist-geometry-shader "
           "srgb-decode vertex-b10g11r11 float-guard nan-minmax quad-derivative");
    assert((Marker(Mode::Auto, Nvidia, IntelCompat::Flags{.float_guard = IntelCompat::FloatGuardMark}) ==
            "Intel compatibility: auto (not an Intel GPU): float-guard-mark"));
    assert(Marker(Mode::Auto, Nvidia, {}) ==
           "Intel compatibility: auto (not an Intel GPU): all switches off");
    assert(Marker(Mode::Off, IntelCompat::IntelVendorId, {}) ==
           "Intel compatibility: off (Intel GPU): all switches off");
    assert((Marker(Mode::On, Amd, IntelCompat::Flags{.rectlist_gs = true}) ==
            "Intel compatibility: on (not an Intel GPU): rectlist-geometry-shader"));
}

void TestCacheBits() {
    // Off: the versions stay those of every other GPU.
    assert(IntelCompat::PipelineKeySalt({}) == 0);
    assert(Shader::ShaderBinarySalt({}) == 0);
    // Only the switches that change a stored pipeline / the SPIR-V take a bit, each its own.
    assert((IntelCompat::PipelineKeySalt({.vertex_input_static = true}) == 1));
    assert((IntelCompat::PipelineKeySalt({.rectlist_gs = true}) == 2));
    assert((IntelCompat::PipelineKeySalt({.srgb_decode = true, .vertex_b10g11r11 = true}) == 0));
    assert((Shader::ShaderBinarySalt({.srgb_r8 = true}) == 1));
    assert((Shader::ShaderBinarySalt({.srgb_r8g8 = true}) == 2));
    assert((Shader::ShaderBinarySalt({.vertex_b10g11r11 = true}) == 4));
    // The pipeline salt goes above PipelineKeyVersion 5 (1000 x, vk_pipeline_serialization.cpp);
    // the shader binary version fields are checked in TestShaderBinaryVersionFields.

    // The active switches, as Instance sets them.
    IntelCompat::SetActive({.rectlist_gs = true});
    assert(IntelCompat::Active().rectlist_gs && !IntelCompat::Active().vertex_input_static);
    IntelCompat::SetActive({});
    Shader::SetDeviceFallbacks({.vertex_b10g11r11 = true});
    assert(Shader::IsB10G11R11VertexFallback(Shader::ActiveDeviceFallbacks(),
                                             AmdGpu::DataFormat::Format10_11_11,
                                             AmdGpu::NumberFormat::Float));
    assert(!Shader::IsB10G11R11VertexFallback(Shader::ActiveDeviceFallbacks(),
                                              AmdGpu::DataFormat::Format10_11_11,
                                              AmdGpu::NumberFormat::Unorm));
    assert(!Shader::IsB10G11R11VertexFallback(Shader::ActiveDeviceFallbacks(),
                                              AmdGpu::DataFormat::Format8_8_8_8,
                                              AmdGpu::NumberFormat::Float));
    assert(!Shader::IsB10G11R11VertexFallback({}, AmdGpu::DataFormat::Format10_11_11,
                                              AmdGpu::NumberFormat::Float));
    Shader::SetDeviceFallbacks({});
}

// The shader binary cache version is base + 16 x lighting salt + 64 x recompiler switches + 8192 x
// device fallbacks (Shader::ComposeShaderBinaryVersion). Every bit of every salt must land on its
// own bit of the version, so no two settings combinations share a version: before 2026-12-26 the
// fallbacks were 4096 x, and soft shadows on (64 x 64) equalled the R8 sRGB fallback alone.
void TestShaderBinaryVersionFields() {
    using Shader::ComposeShaderBinaryVersion;
    constexpr std::uint32_t base = 8;  // Serialization::ShaderBinaryVersion
    constexpr std::uint32_t lighting_salts = 4, toggle_salts = 1u << Shader::Toggles::ShaderBinarySaltBits,
                            fallback_salts = 1u << Shader::DeviceFallbackSaltBits;

    // Each single bit of each salt sets exactly one version bit, and no two share it.
    std::uint32_t used = 0;
    const auto take = [&used](std::uint32_t version) {
        const std::uint32_t bit = version ^ base;
        assert(bit != 0 && (bit & (bit - 1)) == 0);  // a single bit
        assert((used & bit) == 0);                   // not taken by another salt bit
        assert(bit >= 16);                           // above the base version
        used |= bit;
    };
    for (std::uint32_t b = 1; b < lighting_salts; b <<= 1) {
        take(LightingTest::ShaderBinaryVersion(base, b));
    }
    for (std::uint32_t b = 1; b < toggle_salts; b <<= 1) {
        take(ComposeShaderBinaryVersion(base, b, 0));
    }
    for (std::uint32_t b = 1; b < fallback_salts; b <<= 1) {
        take(ComposeShaderBinaryVersion(base, 0, b));
    }
    // The single-bit salts of the switches themselves.
    assert(Shader::Toggles::ComposeShaderBinarySalt(false, false, false, true, false, false, true) ==
           64u);
    assert((Shader::ShaderBinarySalt({.srgb_r8 = true}) == 1u));
    // 8 and 16 were the guard and the mark of Intel test build 2: never given out again, so that
    // build's shader cache is not taken for the changed guard and mark.
    assert((Shader::ShaderBinarySalt({.float_guard = 1}) == 32u));
    assert((Shader::ShaderBinarySalt({.float_guard = 2}) == 64u));
    assert((Shader::ShaderBinarySalt({.nan_minmax = true}) == 128u));
    assert((Shader::ShaderBinarySalt({.quad_derivative = true}) == 256u));
    assert((Shader::ShaderBinarySalt({.test_quad_self = true}) == 512u));
    assert((Shader::ShaderBinarySalt({.test_minmax_nan = true}) == 1024u));
    assert((Shader::ShaderBinarySalt({.srgb_r8 = true,
                                      .srgb_r8g8 = true,
                                      .vertex_b10g11r11 = true,
                                      .float_guard = 2,
                                      .nan_minmax = true,
                                      .quad_derivative = true,
                                      .test_quad_self = true,
                                      .test_minmax_nan = true}) ==
            (1u << Shader::DeviceFallbackSaltBits) - 1u - 8u - 16u - 32u));
    assert((Shader::DeviceFallbacks{.test_quad_self = true}.Any()));

    // Every combination gives its own version.
    std::vector<bool> seen(Shader::DeviceFallbackSaltUnit << Shader::DeviceFallbackSaltBits);
    for (std::uint32_t l = 0; l < lighting_salts; ++l) {
        for (std::uint32_t t = 0; t < toggle_salts; ++t) {
            for (std::uint32_t f = 0; f < fallback_salts; ++f) {
                const std::uint32_t v =
                    ComposeShaderBinaryVersion(LightingTest::ShaderBinaryVersion(base, l), t, f);
                assert(v < seen.size() && !seen[v]);
                seen[v] = true;
            }
        }
    }

    // The collision this fixes: soft shadows on (no fallback) is never a fallback-only version, with
    // any lighting salt and any other switches.
    const std::uint32_t soft = Shader::Toggles::ComposeShaderBinarySalt(false, false, false, true,
                                                                        false, false, true);
    for (std::uint32_t l = 0; l < lighting_salts; ++l) {
        const std::uint32_t lit = LightingTest::ShaderBinaryVersion(base, l);
        for (std::uint32_t t = 0; t < toggle_salts; ++t) {
            for (std::uint32_t f = 1; f < fallback_salts; ++f) {
                assert(ComposeShaderBinaryVersion(lit, t | soft, 0) !=
                       ComposeShaderBinaryVersion(lit, t & ~soft, f));
            }
        }
    }
    // Nothing on still gives the plain version, and soft shadows alone keeps 4104 (caches made with
    // "Softer shadow edges" before this fix stay valid).
    assert(ComposeShaderBinaryVersion(base, 0, 0) == base);
    assert(ComposeShaderBinaryVersion(base, soft, 0) == 4104u);
    assert(ComposeShaderBinaryVersion(base, 0, 1) == 8200u);
}

void TestB10G11R11() {
    using IntelCompat::UnpackSmallFloat;
    // 11-bit floats (6-bit mantissa): 1.0, 2.0, 0.5, the largest normal, the smallest denormal.
    assert(UnpackSmallFloat(15u << 6, 6) == 1.0f);
    assert(UnpackSmallFloat(16u << 6, 6) == 2.0f);
    assert(UnpackSmallFloat(14u << 6, 6) == 0.5f);
    assert(UnpackSmallFloat((15u << 6) | 32u, 6) == 1.5f);
    assert(UnpackSmallFloat((30u << 6) | 63u, 6) == 65024.0f);
    assert(UnpackSmallFloat(1u, 6) == std::ldexp(1.0f, -20));
    assert(UnpackSmallFloat(63u, 6) == 63.0f * std::ldexp(1.0f, -20));
    assert(UnpackSmallFloat(0u, 6) == 0.0f);
    assert(std::isinf(UnpackSmallFloat(31u << 6, 6)));
    assert(std::isnan(UnpackSmallFloat((31u << 6) | 1u, 6)));
    // 10-bit floats (5-bit mantissa).
    assert(UnpackSmallFloat(15u << 5, 5) == 1.0f);
    assert(UnpackSmallFloat((15u << 5) | 16u, 5) == 1.5f);
    assert(UnpackSmallFloat((30u << 5) | 31u, 5) == 64512.0f);
    assert(UnpackSmallFloat(1u, 5) == std::ldexp(1.0f, -19));

    // The packed word: R bits 0-10, G bits 11-21, B bits 22-31.
    const std::uint32_t word = (15u << 6) | ((16u << 6) << 11) | ((14u << 5) << 22);
    float rgb[3];
    IntelCompat::UnpackB10G11R11(word, rgb);
    assert(rgb[0] == 1.0f && rgb[1] == 2.0f && rgb[2] == 0.5f);
    IntelCompat::UnpackB10G11R11(0xFFFFFFFFu, rgb);
    assert(std::isnan(rgb[0]) && std::isnan(rgb[1]) && std::isnan(rgb[2]));
}

void TestSrgb() {
    using IntelCompat::SrgbToLinear;
    assert(SrgbToLinear(0.0f) == 0.0f);
    assert(Near(SrgbToLinear(1.0f), 1.0f));
    assert(Near(SrgbToLinear(0.04045f), 0.04045f / 12.92f));
    // 188/255 is about 0.5 linear: the usual mid-grey check.
    assert(Near(SrgbToLinear(188.0f / 255.0f), 0.5029f, 1e-3f));
    assert(Near(SrgbToLinear(0.5f), 0.21404f, 1e-4f));
}

} // namespace

// Issue #29: what the float output guard writes, and for which targets.
void TestFloatGuard() {
    using AmdGpu::DataFormat;
    using AmdGpu::NumberFormat;
    using Shader::FloatGuardLimit;
    using Shader::GuardFloatExport;
    // Float targets only, with the largest value each format holds (all channels of B10G11R11 at
    // the 10-bit channel's 64512, which the unpack reference agrees is its largest normal).
    assert(FloatGuardLimit(DataFormat::Format10_11_11, NumberFormat::Float) == 64512.0f);
    assert(FloatGuardLimit(DataFormat::Format11_11_10, NumberFormat::Float) == 64512.0f);
    assert(IntelCompat::UnpackSmallFloat((30u << 5) | 31u, 5) == 64512.0f);
    assert(FloatGuardLimit(DataFormat::Format16_16_16_16, NumberFormat::Float) == 65504.0f);
    assert(FloatGuardLimit(DataFormat::Format16, NumberFormat::Float) == 65504.0f);
    assert(FloatGuardLimit(DataFormat::Format32, NumberFormat::Float) ==
           std::numeric_limits<float>::max());
    assert(FloatGuardLimit(DataFormat::Format8_8_8_8, NumberFormat::Unorm) == 0.0f);
    assert(FloatGuardLimit(DataFormat::Format10_11_11, NumberFormat::Unorm) == 0.0f);
    assert(FloatGuardLimit(DataFormat::Format16_16_16_16, NumberFormat::Unorm) == 0.0f);
    assert(FloatGuardLimit(DataFormat::Format2_10_10_10, NumberFormat::Float) == 0.0f);
    // NaN to 0, Inf to the limit, everything finite inside it unchanged.
    const float limit = 64512.0f;
    const float inf = std::numeric_limits<float>::infinity();
    assert(GuardFloatExport(std::numeric_limits<float>::quiet_NaN(), limit) == 0.0f);
    assert(GuardFloatExport(-std::numeric_limits<float>::quiet_NaN(), limit) == 0.0f);
    assert(GuardFloatExport(inf, limit) == limit);
    assert(GuardFloatExport(-inf, limit) == -limit);
    assert(GuardFloatExport(1.0e9f, limit) == limit);
    for (const float v : {0.0f, -0.0f, 1.0f, 0.25f, -3.5f, 64512.0f, 1.0e-30f}) {
        assert(GuardFloatExport(v, limit) == v);
    }
    // f32 targets: only NaN and Inf change.
    const float fmax = std::numeric_limits<float>::max();
    assert(GuardFloatExport(inf, fmax) == fmax);
    assert(GuardFloatExport(3.0e38f, fmax) == 3.0e38f);
}

// Issue #29, round 3: the alpha rule of the guard, min / max with a NaN operand, the mark colours.
void TestRound3() {
    const float inf = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float limit = 64512.0f;
    using Shader::GuardFloatExportAlpha;
    // Alpha is a blend factor: +Inf is "covered", NaN and -Inf nothing; finite values as colour.
    assert(GuardFloatExportAlpha(nan, limit) == 0.0f);
    assert(GuardFloatExportAlpha(inf, limit) == 1.0f);
    assert(GuardFloatExportAlpha(-inf, limit) == 0.0f);
    for (const float v : {0.0f, 0.25f, 1.0f, -1.0f, 2.5f, 64512.0f}) {
        assert(GuardFloatExportAlpha(v, limit) == v);
        assert(GuardFloatExportAlpha(v, limit) == Shader::GuardFloatExport(v, limit));
    }
    assert(GuardFloatExportAlpha(1.0e9f, limit) == limit);
    // The colour rule is unchanged.
    assert(Shader::GuardFloatExport(inf, limit) == limit);
    // The alpha rule is for targets that store no alpha: there the exported alpha only blends.
    using AmdGpu::DataFormat;
    using Shader::FloatTargetStoresAlpha;
    assert(FloatTargetStoresAlpha(DataFormat::Format16_16_16_16));
    assert(FloatTargetStoresAlpha(DataFormat::Format32_32_32_32));
    for (const auto format : {DataFormat::Format10_11_11, DataFormat::Format11_11_10,
                              DataFormat::Format16, DataFormat::Format16_16, DataFormat::Format32,
                              DataFormat::Format32_32, DataFormat::Format32_32_32}) {
        assert(!FloatTargetStoresAlpha(format));
    }

    // The console's V_MIN_F32 / V_MAX_F32: a NaN operand is dropped, whichever side it is on.
    using Shader::NanDroppingMax;
    using Shader::NanDroppingMin;
    assert(NanDroppingMin(nan, 2.0f) == 2.0f && NanDroppingMin(2.0f, nan) == 2.0f);
    assert(NanDroppingMax(nan, 2.0f) == 2.0f && NanDroppingMax(2.0f, nan) == 2.0f);
    assert(NanDroppingMin(1.0f, 2.0f) == 1.0f && NanDroppingMax(1.0f, 2.0f) == 2.0f);
    assert(NanDroppingMin(inf, 2.0f) == 2.0f && NanDroppingMax(-inf, 2.0f) == 2.0f);
    assert(NanDroppingMin(nan, nan) != NanDroppingMin(nan, nan)); // both NaN: NaN
    // V_MED3_F32: the middle one; with a NaN among them the smallest of the others.
    using Shader::NanDroppingMedian;
    assert(NanDroppingMedian(1.0f, 3.0f, 2.0f) == 2.0f && NanDroppingMedian(3.0f, 2.0f, 1.0f) == 2.0f);
    assert(NanDroppingMedian(2.0f, 0.0f, 1.0f) == 1.0f && NanDroppingMedian(-1.0f, 0.0f, 1.0f) == 0.0f);
    assert(NanDroppingMedian(nan, 0.0f, 1.0f) == 0.0f && NanDroppingMedian(2.0f, nan, 1.0f) == 1.0f);
    assert(NanDroppingMedian(0.5f, 0.0f, nan) == 0.0f && NanDroppingMedian(nan, nan, 1.0f) == 1.0f);
    assert(NanDroppingMedian(nan, nan, nan) != NanDroppingMedian(nan, nan, nan));
    // The main-menu edge alpha of issue #29: X = (1 / fw) * max(0, min(t, fw)); with fw = 0 it is
    // Inf * 0 = NaN, and alpha = min(X_u, X_v) keeps the other axis only when the NaN is dropped.
    const float x_u = (1.0f / 0.0f) * NanDroppingMax(0.0f, NanDroppingMin(0.25f, 0.0f));
    assert(x_u != x_u);
    assert(NanDroppingMin(x_u, 0.75f) == 0.75f && NanDroppingMin(0.75f, x_u) == 0.75f);

    // Mark colours: the five float-target writers of the main menu differ, and none is black.
    using Shader::MarkColorOf;
    const std::uint64_t menu[]{0x436205b6ull, 0x12aa4f1eull, 0xbf6313e0ull, 0xf64a47ccull,
                               0x0cf20c1aull};
    for (const auto a : menu) {
        for (const auto b : menu) {
            assert(a == b || std::string_view{MarkColorOf(a).name} != MarkColorOf(b).name);
        }
    }
    assert(std::string_view{MarkColorOf(0x436205b6ull).name} == "green");
    // Every other shader is magenta or orange: a menu colour always names its menu shader.
    bool magenta = false, orange = false;
    for (std::uint64_t hash = 1; hash < 4000; hash += 7) {
        // Program hashes are 32 bits wide.
        const auto color = MarkColorOf((hash * 2654435761ull) & 0xFFFFFFFFull);
        assert(color.r + color.g + color.b >= 1.0f && color.name[0] != 0);
        const std::string_view name{color.name};
        assert(name == "magenta" || name == "orange");
        magenta |= name == "magenta";
        orange |= name == "orange";
    }
    assert(magenta && orange);
}

int main() {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);
#endif
    TestParse();
    TestResolve();
    TestMarker();
    TestCacheBits();
    TestShaderBinaryVersionFields();
    TestB10G11R11();
    TestSrgb();
    TestFloatGuard();
    TestRound3();
    std::puts("intel-compat-test: ok");
    return 0;
}
