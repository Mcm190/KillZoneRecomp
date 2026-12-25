// SPDX-License-Identifier: GPL-2.0-or-later
// Intel compatibility (issue #14, vk_intel_compat.h and shader_recompiler/device_fallbacks.h): the
// switch parsing, which GPUs AUTO turns them on for, the game.log line, the cache version bits and
// the B10G11R11 / sRGB reference maths the shaders mirror. No game or Vulkan device required.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "shader_recompiler/device_fallbacks.h"
#include "video_core/renderer_vulkan/vk_intel_compat.h"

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
}

void TestResolve() {
    using IntelCompat::Flags;
    using IntelCompat::Mode;
    using IntelCompat::Resolve;
    const Flags all{true, true, true, true};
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
    assert((Resolve(Mode::Auto, IntelCompat::IntelVendorId, only_rect) ==
            Flags{.rectlist_gs = true}));
    IntelCompat::Overrides force_vertex;
    force_vertex.vertex_input_static = 1;
    assert((Resolve(Mode::Auto, Nvidia, force_vertex) == Flags{.vertex_input_static = true}));
    assert((Resolve(Mode::Off, Amd, force_vertex) == Flags{.vertex_input_static = true}));
    IntelCompat::Overrides drop_srgb;
    drop_srgb.srgb_decode = 0;
    assert((Resolve(Mode::On, Amd, drop_srgb) ==
            Flags{.vertex_input_static = true, .rectlist_gs = true, .vertex_b10g11r11 = true}));
}

void TestMarker() {
    using IntelCompat::Marker;
    using IntelCompat::Mode;
    const IntelCompat::Flags all{true, true, true, true};
    assert(Marker(Mode::Auto, IntelCompat::IntelVendorId, all) ==
           "Intel compatibility: auto (Intel GPU): vertex-input-static rectlist-geometry-shader "
           "srgb-decode vertex-b10g11r11");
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
    // The salts sit above the existing version bits (vk_pipeline_serialization.cpp: 64 x the
    // recompiler toggles, 6 bits; 1000 x the pipeline salt above PipelineKeyVersion 5).
    assert(4096u > 64u * 63u + 63u);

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

int main() {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);
#endif
    TestParse();
    TestResolve();
    TestMarker();
    TestCacheBits();
    TestB10G11R11();
    TestSrgb();
    std::puts("intel-compat-test: ok");
    return 0;
}
