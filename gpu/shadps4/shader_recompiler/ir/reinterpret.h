// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <array>
#include <limits>
#include "shader_recompiler/ir/ir_emitter.h"
#include "video_core/amdgpu/pixel_format.h"

namespace Shader::IR {

/// Applies a component swizzle to a vec4.
inline Value ApplySwizzle(IREmitter& ir, const Value& vector, const AmdGpu::CompMapping& swizzle) {
    // Constants are indexed as 0 and 1, and components are 4-7. Thus we can apply a swizzle
    // using two vectors and a shuffle, using one vector of constants and one of the components.
    const auto zero = ir.Imm32(0.f);
    const auto one = ir.Imm32(1.f);
    const auto constants_vec = ir.CompositeConstruct(zero, one, zero, zero);
    const auto swizzled =
        ir.CompositeShuffle(constants_vec, vector, size_t(swizzle.r), size_t(swizzle.g),
                            size_t(swizzle.b), size_t(swizzle.a));
    return swizzled;
}

/// Converts gamma corrected value to linear space
inline F32 ApplyGammaToLinear(IREmitter& ir, const F32& c) {
    const F32 a =
        ir.FPPow(ir.FPMul(ir.FPAdd(c, ir.Imm32(0.055f)), ir.Imm32(1.0f / 1.055f)), ir.Imm32(2.4f));
    const F32 b = ir.FPMul(c, ir.Imm32(1.0f / 12.92f));
    return IR::F32{ir.Select(ir.FPGreaterThan(c, ir.Imm32(0.04045f)), a, b)};
}

/// gow3 (issue #14): linear to sRGB, as an sRGB colour target stores it (input clamped to 0..1).
inline F32 ApplyLinearToGamma(IREmitter& ir, const F32& c) {
    const F32 x = ir.FPClamp(c, ir.Imm32(0.0f), ir.Imm32(1.0f));
    const F32 a = ir.FPSub(ir.FPMul(ir.FPPow(x, ir.Imm32(1.0f / 2.4f)), ir.Imm32(1.055f)),
                           ir.Imm32(0.055f));
    const F32 b = ir.FPMul(x, ir.Imm32(12.92f));
    return IR::F32{ir.Select(ir.FPGreaterThan(x, ir.Imm32(0.0031308f)), a, b)};
}

/// gow3 (issue #14): how many leading channels of an sRGB image the shader converts because the
/// GPU holds it as UNORM (Shader::DeviceFallbacks): 1 for R8, 2 for R8G8, else 0.
inline u32 SrgbFallbackChannels(AmdGpu::DataFormat data_format, AmdGpu::NumberFormat num_format,
                                bool r8, bool r8g8) {
    if (num_format != AmdGpu::NumberFormat::Srgb) {
        return 0;
    }
    if (data_format == AmdGpu::DataFormat::Format8 && r8) {
        return 1;
    }
    if (data_format == AmdGpu::DataFormat::Format8_8 && r8g8) {
        return 2;
    }
    return 0;
}

/// gow3 (issue #14): a sampled texel of an R8 / R8G8 sRGB image held as UNORM, decoded as the
/// sampler would: every component whose view swizzle reads R (or G for R8G8).
inline Value ApplySrgbFallbackDecode(IREmitter& ir, const Value& texel, u32 channels,
                                     const AmdGpu::CompMapping& swizzle) {
    if (channels == 0) {
        return texel;
    }
    const std::array<AmdGpu::CompSwizzle, 4> sources{swizzle.r, swizzle.g, swizzle.b, swizzle.a};
    std::array<F32, 4> c;
    for (u32 i = 0; i < 4; ++i) {
        c[i] = F32{ir.CompositeExtract(texel, i)};
        const bool srgb_channel = sources[i] == AmdGpu::CompSwizzle::Red ||
                                  (channels > 1 && sources[i] == AmdGpu::CompSwizzle::Green);
        if (srgb_channel) {
            c[i] = ApplyGammaToLinear(ir, c[i]);
        }
    }
    return ir.CompositeConstruct(c[0], c[1], c[2], c[3]);
}

/// gow3 (issue #14): an unsigned small float (5-bit exponent, mantissa_bits of mantissa, no sign:
/// the 11- and 10-bit channels of B10G11R11) to f32. Mirrors IntelCompat::UnpackSmallFloat
/// (vk_intel_compat.h), which the unit test checks.
inline F32 UnpackUnsignedSmallFloat(IREmitter& ir, const U32& bits, u32 mantissa_bits) {
    const U32 mantissa{ir.BitwiseAnd(bits, ir.Imm32((1u << mantissa_bits) - 1u))};
    const U32 exponent{
        ir.BitwiseAnd(U32{ir.ShiftRightLogical(bits, ir.Imm32(mantissa_bits))}, ir.Imm32(31u))};
    const U32 shifted{ir.ShiftLeftLogical(mantissa, ir.Imm32(23u - mantissa_bits))};
    const U32 normal{ir.BitwiseOr(
        U32{ir.ShiftLeftLogical(U32{ir.IAdd(exponent, ir.Imm32(112u))}, ir.Imm32(23u))}, shifted)};
    const U32 special{ir.BitwiseOr(ir.Imm32(0x7F800000u), shifted)};
    const F32 denormal{ir.FPMul(F32{ir.ConvertUToF(32, 32, mantissa)},
                                ir.Imm32(1.0f / float(1u << mantissa_bits) / 16384.0f))};
    const U32 bits_out{ir.Select(ir.IEqual(exponent, ir.Imm32(31u)), special, normal)};
    return F32{ir.Select(ir.IEqual(exponent, ir.Imm32(0u)), denormal, ir.BitCast<F32>(bits_out))};
}

/// gow3 (issue #14): a B10G11R11_UFLOAT_PACK32 word to (r, g, b, 1), as the vertex fetch would.
inline Value UnpackB10G11R11(IREmitter& ir, const U32& word) {
    const F32 r{UnpackUnsignedSmallFloat(ir, U32{ir.BitwiseAnd(word, ir.Imm32(0x7FFu))}, 6)};
    const F32 g{UnpackUnsignedSmallFloat(
        ir, U32{ir.BitwiseAnd(U32{ir.ShiftRightLogical(word, ir.Imm32(11u))}, ir.Imm32(0x7FFu))},
        6)};
    const F32 b{UnpackUnsignedSmallFloat(
        ir, U32{ir.BitwiseAnd(U32{ir.ShiftRightLogical(word, ir.Imm32(22u))}, ir.Imm32(0x3FFu))},
        5)};
    return ir.CompositeConstruct(r, g, b, ir.Imm32(1.0f));
}

/// gow3 (issue #29): NaN, or NaN / Inf, found from the bits (exponent all ones), not with float
/// compares a driver without SignedZeroInfNanPreserve may fold away.
inline U1 IsNanBits(IREmitter& ir, const F32& value) {
    return ir.IGreaterThan(U32{ir.BitwiseAnd(ir.BitCast<U32>(value), ir.Imm32(0x7FFFFFFFu))},
                           ir.Imm32(0x7F800000u), false);
}
inline U1 IsNanOrInfBits(IREmitter& ir, const F32& value) {
    return ir.IGreaterThanEqual(U32{ir.BitwiseAnd(ir.BitCast<U32>(value), ir.Imm32(0x7FFFFFFFu))},
                                ir.Imm32(0x7F800000u), false);
}

/// gow3 (issue #29, round 3): V_MIN_F32 / V_MAX_F32 with a NaN operand. `plain` is the FMin / FMax
/// of the two, whose result SPIR-V leaves undefined then. drop_nan: the other operand, as on the
/// console (Shader::NanDroppingMin / Max). test_keep_nan (a test): NaN, what a driver may return;
/// it stands for the driver, so drop_nan decides where both are set.
inline F32 MinMaxWithNanRule(IREmitter& ir, const F32& a, const F32& b, const F32& plain,
                             bool drop_nan, bool test_keep_nan) {
    if (drop_nan) {
        return F32{ir.Select(IsNanBits(ir, a), b, F32{ir.Select(IsNanBits(ir, b), a, plain)})};
    }
    if (test_keep_nan) {
        return F32{ir.Select(ir.LogicalOr(IsNanBits(ir, a), IsNanBits(ir, b)),
                             ir.Imm32(std::numeric_limits<float>::quiet_NaN()), plain)};
    }
    return plain;
}

/// gow3 (issue #29, round 3): V_MED3_F32 with a NaN among its operands. The console gives the
/// smallest of the three by the rule above (Shader::NanDroppingMedian); the FMin / FMax chain of
/// FPMedTri leaves it to the driver. The switches as in MinMaxWithNanRule.
inline F32 MedianWithNanRule(IREmitter& ir, const F32& a, const F32& b, const F32& c, bool drop_nan,
                             bool test_keep_nan) {
    const F32 plain{ir.FPMedTri(a, b, c)};
    if (!drop_nan && !test_keep_nan) {
        return plain;
    }
    const U1 any_nan{
        ir.LogicalOr(ir.LogicalOr(IsNanBits(ir, a), IsNanBits(ir, b)), IsNanBits(ir, c))};
    if (!drop_nan) {
        return F32{ir.Select(any_nan, ir.Imm32(std::numeric_limits<float>::quiet_NaN()), plain)};
    }
    const F32 ab{MinMaxWithNanRule(ir, a, b, F32{ir.FPMin(a, b)}, true, false)};
    const F32 smallest{MinMaxWithNanRule(ir, ab, c, F32{ir.FPMin(ab, c)}, true, false)};
    return F32{ir.Select(any_nan, smallest, plain)};
}

/// gow3 (issue #29): the float output guard on the exported channels (empty ones stay empty),
/// before the swizzle. mode 1: NaN to 0, +-Inf to +-limit, finite values clamped to +-limit
/// (Shader::GuardFloatExport is the reference); channel `blend_alpha` (4: none), an alpha that is
/// only a blend factor because the target stores none, gets 0 for NaN and -Inf and 1 for +Inf
/// (Shader::GuardFloatExportAlpha). mode 2 (test): when any channel is NaN or Inf the pixel is
/// painted in `mark` with alpha 1, and black where `striped` is true (the caller's "an input was
/// NaN or Inf already, and this pixel is on a stripe").
inline void ApplyFloatExportGuard(IREmitter& ir, std::array<F32, 4>& components, u32 mode,
                                  float limit, const std::array<float, 3>& mark = {1.0f, 0.0f, 1.0f},
                                  const U1& striped = U1{}, u32 blend_alpha = 4) {
    const auto magnitude = [&ir](const F32& value) {
        return U32{ir.BitwiseAnd(ir.BitCast<U32>(value), ir.Imm32(0x7FFFFFFFu))};
    };
    if (mode == 2) {
        U1 bad{ir.Imm1(false)};
        for (const auto& comp : components) {
            if (!comp.IsEmpty()) {
                bad = ir.LogicalOr(bad, IsNanOrInfBits(ir, comp));
            }
        }
        for (u32 i = 0; i < 4; ++i) {
            if (components[i].IsEmpty()) {
                continue;
            }
            F32 paint{ir.Imm32(i < 3 ? mark[i] : 1.0f)};
            if (i < 3 && !striped.IsEmpty() && mark[i] != 0.0f) {
                paint = F32{ir.Select(striped, ir.Imm32(0.0f), paint)};
            }
            components[i] = F32{ir.Select(bad, paint, components[i])};
        }
        return;
    }
    for (u32 i = 0; i < 4; ++i) {
        auto& comp = components[i];
        if (comp.IsEmpty()) {
            continue;
        }
        const U32 abs_bits{magnitude(comp)};
        const U1 special{ir.IGreaterThanEqual(abs_bits, ir.Imm32(0x7F800000u), false)};
        const U1 nan{ir.IGreaterThan(abs_bits, ir.Imm32(0x7F800000u), false)};
        const U1 negative{ir.ILessThan(ir.BitCast<U32>(comp), ir.Imm32(0u), true)};
        const F32 infinite{i == blend_alpha
                               ? ir.Select(negative, ir.Imm32(0.0f), ir.Imm32(1.0f))
                               : ir.Select(negative, ir.Imm32(-limit), ir.Imm32(limit))};
        const F32 replaced{ir.Select(nan, ir.Imm32(0.0f), infinite)};
        const F32 clamped{ir.FPClamp(comp, ir.Imm32(-limit), ir.Imm32(limit))};
        comp = F32{ir.Select(special, replaced, clamped)};
    }
}

inline Value ApplyForceDegamma(IREmitter& ir, const Value& value) {
    auto x = F32{ir.CompositeExtract(value, 0)};
    auto y = F32{ir.CompositeExtract(value, 1)};
    auto z = F32{ir.CompositeExtract(value, 2)};
    auto w = F32{ir.CompositeExtract(value, 3)};
    // Gamma correction is only applied to RGB components
    x = ApplyGammaToLinear(ir, x);
    y = ApplyGammaToLinear(ir, y);
    z = ApplyGammaToLinear(ir, z);
    return ir.CompositeConstruct(x, y, z, w);
}

/// Applies a number conversion in the read direction.
inline F32 ApplyReadNumberConversion(IREmitter& ir, const F32& value,
                                     const AmdGpu::NumberConversion& conversion) {
    switch (conversion) {
    case AmdGpu::NumberConversion::None:
        return value;
    case AmdGpu::NumberConversion::UintToUscaled:
        return ir.ConvertUToF(32, 32, ir.BitCast<U32>(value));
    case AmdGpu::NumberConversion::SintToSscaled:
        return ir.ConvertSToF(32, 32, ir.BitCast<U32>(value));
    case AmdGpu::NumberConversion::UnormToUbnorm:
        // Convert 0...1 to -1...1
        return ir.FPSub(ir.FPMul(value, ir.Imm32(2.f)), ir.Imm32(1.f));
    case AmdGpu::NumberConversion::Sint8ToSnormNz: {
        const IR::U32 additon = ir.IAdd(ir.IMul(ir.BitCast<U32>(value), ir.Imm32(2)), ir.Imm32(1));
        const IR::F32 left = ir.ConvertSToF(32, 32, additon);
        const IR::F32 max = ir.Imm32(float(std::numeric_limits<u8>::max()));
        return ir.FPDiv(left, max);
    }
    case AmdGpu::NumberConversion::Sint16ToSnormNz: {
        const IR::U32 additon = ir.IAdd(ir.IMul(ir.BitCast<U32>(value), ir.Imm32(2)), ir.Imm32(1));
        const IR::F32 left = ir.ConvertSToF(32, 32, additon);
        const IR::F32 max = ir.Imm32(float(std::numeric_limits<u16>::max()));
        return ir.FPDiv(left, max);
    }
    case AmdGpu::NumberConversion::Uint32ToUnorm: {
        const auto float_val = ir.ConvertUToF(32, 32, ir.BitCast<U32>(value));
        return ir.FPDiv(float_val, ir.Imm32(static_cast<float>(std::numeric_limits<u32>::max())));
    }
    case AmdGpu::NumberConversion::SrgbToNorm: {
        return ApplyGammaToLinear(ir, value);
    }
    default:
        UNREACHABLE();
    }
}

inline Value ApplyReadNumberConversionVec4(IREmitter& ir, const Value& value,
                                           const AmdGpu::NumberConversion& conversion) {
    if (conversion == AmdGpu::NumberConversion::None) {
        return value;
    }
    const auto x = ApplyReadNumberConversion(ir, F32{ir.CompositeExtract(value, 0)}, conversion);
    const auto y = ApplyReadNumberConversion(ir, F32{ir.CompositeExtract(value, 1)}, conversion);
    const auto z = ApplyReadNumberConversion(ir, F32{ir.CompositeExtract(value, 2)}, conversion);
    const auto w = ApplyReadNumberConversion(ir, F32{ir.CompositeExtract(value, 3)}, conversion);
    return ir.CompositeConstruct(x, y, z, w);
}

/// Applies a number conversion in the write direction.
inline F32 ApplyWriteNumberConversion(IREmitter& ir, const F32& value,
                                      const AmdGpu::NumberConversion& conversion) {
    switch (conversion) {
    case AmdGpu::NumberConversion::None:
        return value;
    case AmdGpu::NumberConversion::UintToUscaled:
        // Need to return float type to maintain IR semantics.
        return ir.BitCast<F32>(U32{ir.ConvertFToU(32, value)});
    case AmdGpu::NumberConversion::SintToSscaled:
        // Need to return float type to maintain IR semantics.
        return ir.BitCast<F32>(U32{ir.ConvertFToS(32, value)});
    case AmdGpu::NumberConversion::UnormToUbnorm:
        // Convert -1...1 to 0...1
        return ir.FPDiv(ir.FPAdd(value, ir.Imm32(1.f)), ir.Imm32(2.f));
    case AmdGpu::NumberConversion::Sint8ToSnormNz: {
        const IR::F32 max = ir.Imm32(float(std::numeric_limits<u8>::max()));
        const IR::F32 mul = ir.FPMul(ir.FPClamp(value, ir.Imm32(-1.f), ir.Imm32(1.f)), max);
        const IR::F32 left = ir.FPSub(mul, ir.Imm32(1.f));
        const IR::U32 raw = ir.ConvertFToS(32, ir.FPDiv(left, ir.Imm32(2.f)));
        return ir.BitCast<F32>(raw);
    }
    case AmdGpu::NumberConversion::Sint16ToSnormNz: {
        const IR::F32 max = ir.Imm32(float(std::numeric_limits<u16>::max()));
        const IR::F32 mul = ir.FPMul(ir.FPClamp(value, ir.Imm32(-1.f), ir.Imm32(1.f)), max);
        const IR::F32 left = ir.FPSub(mul, ir.Imm32(1.f));
        const IR::U32 raw = ir.ConvertFToS(32, ir.FPDiv(left, ir.Imm32(2.f)));
        return ir.BitCast<F32>(raw);
    }
    case AmdGpu::NumberConversion::Uint32ToUnorm: {
        const auto clamped = ir.FPClamp(value, ir.Imm32(0.f), ir.Imm32(1.f));
        const auto unnormalized =
            ir.FPMul(clamped, ir.Imm32(static_cast<float>(std::numeric_limits<u32>::max())));
        return ir.BitCast<F32>(U32{ir.ConvertFToU(32, unnormalized)});
    }
    default:
        UNREACHABLE();
    }
}

inline Value ApplyWriteNumberConversionVec4(IREmitter& ir, const Value& value,
                                            const AmdGpu::NumberConversion& conversion) {
    if (conversion == AmdGpu::NumberConversion::None) {
        return value;
    }
    const auto x = ApplyWriteNumberConversion(ir, F32{ir.CompositeExtract(value, 0)}, conversion);
    const auto y = ApplyWriteNumberConversion(ir, F32{ir.CompositeExtract(value, 1)}, conversion);
    const auto z = ApplyWriteNumberConversion(ir, F32{ir.CompositeExtract(value, 2)}, conversion);
    const auto w = ApplyWriteNumberConversion(ir, F32{ir.CompositeExtract(value, 3)}, conversion);
    return ir.CompositeConstruct(x, y, z, w);
}

} // namespace Shader::IR
