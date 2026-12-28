// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: Intel compatibility (issue #14, backlog B06): five switches for Intel Arc / Core Ultra
// graphics, where the game's picture comes out black or as one white wedge. Each switch turns off a
// driver path the port relies on, or decodes in the shader what the driver cannot read:
//   vertex_input_static  VK_EXT_vertex_input_dynamic_state is not enabled: pipelines carry their
//                        vertex layout (the path drivers without the extension take)
//   rectlist_gs          screen-aligned rectangles (RectList) are drawn by a geometry shader that
//                        adds the 4th corner, instead of the tessellation shaders
//   srgb_decode          R8 / R8G8 sRGB textures the driver cannot sample as sRGB (they are made as
//                        UNORM) are decoded to linear in the shader, as the hardware would
//   vertex_b10g11r11     B10G11R11 float vertex attributes the driver cannot fetch are read as
//                        32-bit words and unpacked in the vertex shader
//   float_guard          colour exports to float render targets (B10G11R11, 16- and 32-bit float)
//                        write 0 for NaN and the format's largest value for +-Inf (issue #29: white
//                        dots in the main menu on an Arc A750; the likely cause, an Inf or NaN kept in
//                        a B10G11R11 target, stays white through blur and bloom). 2 = "mark": NaN or
//                        Inf exports turn the whole pixel magenta, a test on any GPU that shows where
//                        they come from.
//
// GOW3_INTEL_COMPAT = auto (also when unset: on for Intel GPUs only) | on | off. Each switch can be
// forced for a test on any GPU: GOW3_INTEL_VERTEX_STATIC, GOW3_INTEL_RECTLIST_GS,
// GOW3_INTEL_SRGB_DECODE, GOW3_INTEL_VERTEX_B10G11R11 = 1 or 0, GOW3_INTEL_FLOAT_GUARD = 1, 0 or
// mark. GOW3_INTEL_FORCE_FALLBACKS=1 (test only) applies srgb_decode and vertex_b10g11r11 even
// where the GPU can use the format, so a GPU without those limits runs the Intel shader paths.
// The launcher's Graphics > Compatibility > "Intel compatibility" writes GOW3_INTEL_COMPAT.

#pragma once

#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

namespace Vulkan::IntelCompat {

inline constexpr std::uint32_t IntelVendorId = 0x8086;

enum class Mode { Auto, On, Off };

struct Flags {
    bool vertex_input_static{};
    bool rectlist_gs{};
    bool srgb_decode{};
    bool vertex_b10g11r11{};
    std::uint8_t float_guard{}; ///< 0 off, 1 on (NaN to 0, Inf to the largest value), 2 mark
    bool nan_minmax{};      ///< min / max drop a NaN operand, as the console does
    bool quad_derivative{}; ///< quad broadcasts from derivatives, not the subgroup operation

    bool Any() const {
        return vertex_input_static || rectlist_gs || srgb_decode || vertex_b10g11r11 ||
               float_guard != 0 || nan_minmax || quad_derivative;
    }
    bool operator==(const Flags&) const = default;
};

inline constexpr std::uint8_t FloatGuardOn = 1;
inline constexpr std::uint8_t FloatGuardMark = 2;

/// -1: not set; 0 or 1 (float_guard also 2 = mark): forced.
struct Overrides {
    int vertex_input_static = -1;
    int rectlist_gs = -1;
    int srgb_decode = -1;
    int vertex_b10g11r11 = -1;
    int float_guard = -1;
    int nan_minmax = -1;
    int quad_derivative = -1;
};

inline std::string Lower(std::string_view text) {
    std::string out{text};
    for (auto& c : out) {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

/// auto (or unset, empty, unknown) | on / 1 / yes / true | off / 0 / no / false.
inline Mode ParseMode(const char* text) {
    if (!text) {
        return Mode::Auto;
    }
    const auto value = Lower(text);
    if (value == "on" || value == "1" || value == "yes" || value == "true") {
        return Mode::On;
    }
    if (value == "off" || value == "0" || value == "no" || value == "false") {
        return Mode::Off;
    }
    return Mode::Auto;
}

/// 1 / on, 0 / off, else -1 (not set).
inline int ParseOverride(const char* text) {
    if (!text || !*text) {
        return -1;
    }
    const auto mode = ParseMode(text);
    return mode == Mode::On ? 1 : mode == Mode::Off ? 0 : -1;
}

/// As ParseOverride, plus "mark" = 2 (GOW3_INTEL_FLOAT_GUARD).
inline int ParseGuardOverride(const char* text) {
    if (text && Lower(text) == "mark") {
        return FloatGuardMark;
    }
    return ParseOverride(text);
}

inline bool AppliesTo(Mode mode, std::uint32_t vendor_id) {
    return mode == Mode::On || (mode == Mode::Auto && vendor_id == IntelVendorId);
}

/// The switches for this GPU: all five on when the mode applies, then each forced value.
inline Flags Resolve(Mode mode, std::uint32_t vendor_id, const Overrides& forced = {}) {
    const bool base = AppliesTo(mode, vendor_id);
    const auto pick = [base](int value) { return value < 0 ? base : value != 0; };
    return Flags{
        .vertex_input_static = pick(forced.vertex_input_static),
        .rectlist_gs = pick(forced.rectlist_gs),
        .srgb_decode = pick(forced.srgb_decode),
        .vertex_b10g11r11 = pick(forced.vertex_b10g11r11),
        .float_guard = std::uint8_t(forced.float_guard < 0 ? (base ? FloatGuardOn : 0)
                                                           : forced.float_guard),
        .nan_minmax = pick(forced.nan_minmax),
        .quad_derivative = pick(forced.quad_derivative),
    };
}

inline Overrides OverridesFromEnvironment() {
    return Overrides{
        .vertex_input_static = ParseOverride(std::getenv("GOW3_INTEL_VERTEX_STATIC")),
        .rectlist_gs = ParseOverride(std::getenv("GOW3_INTEL_RECTLIST_GS")),
        .srgb_decode = ParseOverride(std::getenv("GOW3_INTEL_SRGB_DECODE")),
        .vertex_b10g11r11 = ParseOverride(std::getenv("GOW3_INTEL_VERTEX_B10G11R11")),
        .float_guard = ParseGuardOverride(std::getenv("GOW3_INTEL_FLOAT_GUARD")),
        .nan_minmax = ParseOverride(std::getenv("GOW3_INTEL_NAN_MINMAX")),
        .quad_derivative = ParseOverride(std::getenv("GOW3_INTEL_QUAD_DERIVATIVE")),
    };
}

/// GOW3_INTEL_FORCE_FALLBACKS=1: test only, see the top of this file.
inline bool ForceFallbacksFromEnvironment() {
    return ParseOverride(std::getenv("GOW3_INTEL_FORCE_FALLBACKS")) == 1;
}

/// Tests on any GPU, never set for players (issue #29, round 3): what a driver may do that the
/// two switches above work around, so the NaN mark can show the picture it gives on a GPU we have.
inline bool TestQuadSelfFromEnvironment() {
    return ParseOverride(std::getenv("GOW3_TEST_QUAD_SELF")) == 1;
}
inline bool TestMinMaxNanFromEnvironment() {
    return ParseOverride(std::getenv("GOW3_TEST_MINMAX_NAN")) == 1;
}

inline const char* ModeName(Mode mode) {
    return mode == Mode::On ? "on" : mode == Mode::Off ? "off" : "auto";
}

/// The game.log line: the mode, whether this is an Intel GPU, and every switch that is on.
inline std::string Marker(Mode mode, std::uint32_t vendor_id, const Flags& flags) {
    std::string line = "Intel compatibility: ";
    line += ModeName(mode);
    line += vendor_id == IntelVendorId ? " (Intel GPU)" : " (not an Intel GPU)";
    if (!flags.Any()) {
        return line + ": all switches off";
    }
    line += ":";
    if (flags.vertex_input_static) {
        line += " vertex-input-static";
    }
    if (flags.rectlist_gs) {
        line += " rectlist-geometry-shader";
    }
    if (flags.srgb_decode) {
        line += " srgb-decode";
    }
    if (flags.vertex_b10g11r11) {
        line += " vertex-b10g11r11";
    }
    if (flags.float_guard == FloatGuardMark) {
        line += " float-guard-mark";
    } else if (flags.float_guard) {
        line += " float-guard";
    }
    if (flags.nan_minmax) {
        line += " nan-minmax";
    }
    if (flags.quad_derivative) {
        line += " quad-derivative";
    }
    return line;
}

/// The switches of this run. Set once by Instance when the device is made (before any shader or
/// pipeline): the cache versions below read them.
inline Flags& ActiveStorage() {
    static Flags flags{};
    return flags;
}
inline void SetActive(const Flags& flags) {
    ActiveStorage() = flags;
}
inline Flags Active() {
    return ActiveStorage();
}

// srgb_decode and vertex_b10g11r11 change the recompiled SPIR-V only where the GPU lacks the
// format, float_guard always: their cache bits are Shader::ShaderBinarySalt
// (shader_recompiler/device_fallbacks.h).

/// Bits for the pipeline record version: these two change what a stored pipeline holds (its vertex
/// layout, its helper shaders), so records made without them are not replayed with them.
inline std::uint32_t PipelineKeySalt(const Flags& flags) {
    return (flags.vertex_input_static ? 1u : 0u) | (flags.rectlist_gs ? 2u : 0u);
}

/// B10G11R11_UFLOAT_PACK32 as the hardware reads it: R bits 0-10 and G bits 11-21 are 11-bit
/// floats (5-bit exponent, 6-bit mantissa), B bits 22-31 a 10-bit float (5-bit mantissa), no sign.
/// The vertex shader does the same with IR operations (translate.cpp); this is the reference the
/// unit test checks it against.
inline float UnpackSmallFloat(std::uint32_t bits, std::uint32_t mantissa_bits) {
    const std::uint32_t mantissa = bits & ((1u << mantissa_bits) - 1u);
    const std::uint32_t exponent = (bits >> mantissa_bits) & 31u;
    std::uint32_t out;
    if (exponent == 0) {
        // Denormal: mantissa * 2^-14 / 2^mantissa_bits.
        const float value = float(mantissa) / float(1u << mantissa_bits) / 16384.0f;
        return value;
    } else if (exponent == 31) {
        out = 0x7F800000u | (mantissa << (23 - mantissa_bits));
    } else {
        out = ((exponent + 112u) << 23) | (mantissa << (23 - mantissa_bits));
    }
    float value;
    static_assert(sizeof(value) == sizeof(out));
    std::memcpy(&value, &out, sizeof(value));
    return value;
}

inline void UnpackB10G11R11(std::uint32_t word, float rgb[3]) {
    rgb[0] = UnpackSmallFloat(word & 0x7FFu, 6);
    rgb[1] = UnpackSmallFloat((word >> 11) & 0x7FFu, 6);
    rgb[2] = UnpackSmallFloat((word >> 22) & 0x3FFu, 5);
}

/// sRGB to linear, as the sampler does it (the shader uses the same formula: ApplyGammaToLinear).
inline float SrgbToLinear(float c) {
    if (c > 0.04045f) {
        return std::pow((c + 0.055f) / 1.055f, 2.4f);
    }
    return c / 12.92f;
}

} // namespace Vulkan::IntelCompat
