// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <cstdio>
#include <mutex>
#include <unordered_set>

#include "shader_recompiler/device_fallbacks.h"
#include "shader_recompiler/frontend/translate/translate.h"
#include "shader_recompiler/ir/position.h"
#include "shader_recompiler/ir/reinterpret.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/runtime_info.h"

namespace Shader::Gcn {

static AmdGpu::NumberFormat NumberFormatCompressed(AmdGpu::ShaderExportFormat export_format) {
    switch (export_format) {
    case AmdGpu::ShaderExportFormat::ABGR_FP16:
        return AmdGpu::NumberFormat::Float;
    case AmdGpu::ShaderExportFormat::ABGR_UNORM16:
        return AmdGpu::NumberFormat::Unorm;
    case AmdGpu::ShaderExportFormat::ABGR_SNORM16:
        return AmdGpu::NumberFormat::Snorm;
    case AmdGpu::ShaderExportFormat::ABGR_UINT16:
        return AmdGpu::NumberFormat::Uint;
    case AmdGpu::ShaderExportFormat::ABGR_SINT16:
        return AmdGpu::NumberFormat::Sint;
    default:
        UNREACHABLE_MSG("Unimplemented compressed export format {}",
                        static_cast<u32>(export_format));
    }
}

static u32 MaskFromExportFormat(u8 mask, AmdGpu::ShaderExportFormat export_format) {
    switch (export_format) {
    case AmdGpu::ShaderExportFormat::R_32:
        // Red only
        return mask & 1;
    case AmdGpu::ShaderExportFormat::GR_32:
        // Red and Green only
        return mask & 3;
    case AmdGpu::ShaderExportFormat::AR_32:
        // Red and Alpha only
        return mask & 9;
    case AmdGpu::ShaderExportFormat::ABGR_32:
        // All components
        return mask;
    default:
        UNREACHABLE_MSG("Unimplemented uncompressed export format {}",
                        static_cast<u32>(export_format));
    }
}

/// gow3 (issue #29, the NaN mark): true on the pixels of a 32-pixel diagonal stripe pattern when
/// an interpolated input this shader read is NaN or Inf. The mark is then striped with black: the
/// NaN came into the fragment shader with its inputs (vertex data, the vertex shader, the
/// interpolation), and was not made by its own arithmetic or its textures.
IR::U1 Translator::BadInputStripes() {
    IR::U1 bad{ir.Imm1(false)};
    for (const u32 key : interp_reads) {
        const IR::Attribute attrib = IR::Attribute::Param0 + key / 4;
        // With manual interpolation the attribute is read per vertex (V_INTERP_P2_F32).
        const u32 vertices = profile.needs_manual_interpolation ? 3 : 1;
        for (u32 vertex = 0; vertex < vertices; ++vertex) {
            bad = ir.LogicalOr(bad, IR::IsNanOrInfBits(ir, ir.GetAttribute(attrib, key % 4, vertex)));
        }
    }
    const IR::U32 x{ir.ConvertFToU(32, ir.GetAttribute(IR::Attribute::FragCoord, 0))};
    const IR::U32 y{ir.ConvertFToU(32, ir.GetAttribute(IR::Attribute::FragCoord, 1))};
    const IR::U1 stripe{
        ir.INotEqual(ir.BitwiseAnd(IR::U32{ir.IAdd(x, y)}, ir.Imm32(32u)), ir.Imm32(0u))};
    return ir.LogicalAnd(bad, stripe);
}

void Translator::ExportRenderTarget(const GcnInst& inst) {
    const auto& exp = inst.control.exp;
    const IR::Attribute mrt{exp.target};
    info.mrt_mask |= 1u << static_cast<u8>(mrt);

    // Dual source blending uses MRT1 for exporting src1
    u32 color_buffer_idx = static_cast<u32>(mrt) - static_cast<u32>(IR::Attribute::RenderTarget0);
    if (runtime_info.hw.fs.dual_source_blending && mrt == IR::Attribute::RenderTarget1) {
        color_buffer_idx = 0;
    }

    const auto color_buffer = runtime_info.hw.fs.color_buffers[color_buffer_idx];
    if (color_buffer.export_format == AmdGpu::ShaderExportFormat::Zero || exp.en == 0) {
        // No export
        return;
    }

    std::array<IR::F32, 4> components{};
    if (exp.compr) {
        // Components are float16 packed into a VGPR
        const auto num_format = NumberFormatCompressed(color_buffer.export_format);
        // Export R, G
        if (exp.en & 1) {
            const IR::Value unpacked_value =
                ir.Unpack2x16(num_format, ir.GetVectorReg(IR::VectorReg(inst.src[0].code)));
            components[0] = IR::F32{ir.CompositeExtract(unpacked_value, 0)};
            components[1] = IR::F32{ir.CompositeExtract(unpacked_value, 1)};
        }
        // Export B, A
        if ((exp.en >> 2) & 1) {
            const IR::Value unpacked_value =
                ir.Unpack2x16(num_format, ir.GetVectorReg(IR::VectorReg(inst.src[1].code)));
            components[2] = IR::F32{ir.CompositeExtract(unpacked_value, 0)};
            components[3] = IR::F32{ir.CompositeExtract(unpacked_value, 1)};
        }
    } else {
        // Components are float32 into separate VGPRS
        u32 mask = MaskFromExportFormat(exp.en, color_buffer.export_format);
        for (u32 i = 0; i < 4; i++, mask >>= 1) {
            if ((mask & 1) == 0) {
                continue;
            }
            components[i] = ir.GetVectorReg<IR::F32>(IR::VectorReg(inst.src[i].code));
        }
    }

    // Metal seems to have an issue where 8-bit unorm/snorm/sRGB outputs to render target
    // need a bias applied to round correctly; detect and set the flag for that here.
    const auto needs_unorm_fixup = profile.needs_unorm_fixup &&
                                   (color_buffer.num_format == AmdGpu::NumberFormat::Unorm ||
                                    color_buffer.num_format == AmdGpu::NumberFormat::Snorm ||
                                    color_buffer.num_format == AmdGpu::NumberFormat::Srgb) &&
                                   (color_buffer.data_format == AmdGpu::DataFormat::Format8 ||
                                    color_buffer.data_format == AmdGpu::DataFormat::Format8_8 ||
                                    color_buffer.data_format == AmdGpu::DataFormat::Format8_8_8_8);

    // gow3 (issue #14, Intel compatibility): an R8 / R8G8 sRGB target this GPU holds as UNORM
    // stores what it is given: encode to sRGB here, as the target would (blending then works on
    // the encoded values, a small difference from the hardware).
    const auto& fallbacks = ActiveDeviceFallbacks();
    const u32 srgb_channels = IR::SrgbFallbackChannels(
        color_buffer.data_format, color_buffer.num_format, fallbacks.srgb_r8, fallbacks.srgb_r8g8);

    // gow3 (issue #29, Intel compatibility): NaN or Inf exported to a float target. The likely
    // cause of white dots in the main menu on an Arc A750: a NaN or Inf kept in a B10G11R11 target
    // stays white through the blur and bloom passes. The guard writes 0 for NaN and the format's
    // largest value for +-Inf (alpha: 0 or 1). Mark mode (a test on any GPU) paints the pixel in
    // the shader's own colour when any channel is NaN or Inf, striped when an input was already.
    const float guard_limit =
        fallbacks.float_guard ? FloatGuardLimit(color_buffer.data_format, color_buffer.num_format)
                              : 0.0f;
    if (guard_limit > 0.0f) {
        static std::atomic<bool> logged{false};
        if (!logged.exchange(true, std::memory_order_relaxed)) {
            std::printf("Intel compatibility: float output guard%s in fragment shaders (first: fs "
                        "%016llx, target %u, data format %u)\n",
                        fallbacks.float_guard == 2 ? " (mark: NaN/Inf pixels in the shader's colour)"
                                                   : "",
                        static_cast<unsigned long long>(info.pgm_hash), color_buffer_idx,
                        static_cast<unsigned>(color_buffer.data_format));
            std::fflush(stdout);
        }
        const MarkColor mark = MarkColorOf(info.pgm_hash);
        IR::U1 striped{};
        if (fallbacks.float_guard == 2) {
            {
                static std::mutex mutex;
                static std::unordered_set<u64> listed;
                std::scoped_lock lock{mutex};
                if (listed.insert(info.pgm_hash).second) {
                    std::printf("Intel compatibility: NaN mark of fs %016llx is %s (target %u, data "
                                "format %u)\n",
                                static_cast<unsigned long long>(info.pgm_hash), mark.name,
                                color_buffer_idx, static_cast<unsigned>(color_buffer.data_format));
                    std::fflush(stdout);
                }
            }
            striped = BadInputStripes();
        }
        // The target's alpha comes from export channel swizzle.Map(3). A target that stores no
        // alpha only blends with it.
        const u32 blend_alpha =
            FloatTargetStoresAlpha(color_buffer.data_format) ? 4u : color_buffer.swizzle.Map(3);
        IR::ApplyFloatExportGuard(ir, components, fallbacks.float_guard, guard_limit,
                                  {mark.r, mark.g, mark.b}, striped, blend_alpha);
    }

    // Swizzle components and export
    for (u32 i = 0; i < 4; ++i) {
        auto swizzled_comp = components[color_buffer.swizzle.Map(i)];
        if (swizzled_comp.IsEmpty()) {
            continue;
        }
        if (i < srgb_channels) {
            swizzled_comp = IR::ApplyLinearToGamma(ir, swizzled_comp);
        }
        auto converted = ApplyWriteNumberConversion(ir, swizzled_comp, color_buffer.num_conversion);
        if (needs_unorm_fixup) {
            // FIXME: Fix-up for GPUs where float-to-unorm rounding is off from expected.
            converted = ir.FPSub(converted, ir.Imm32(1.f / 127500.f));
        }
        ir.SetAttribute(mrt, converted, i);
    }
}

void Translator::ExportDepth(const GcnInst& inst) {
    const auto& exp = inst.control.exp;
    if (exp.en == 0) {
        // No export
        return;
    }

    std::array<IR::F32, 4> components{};
    if (exp.compr) {
        // Components are float16 packed into a VGPR
        const auto num_format = NumberFormatCompressed(runtime_info.hw.fs.z_export_format);
        // Export R, G
        if (exp.en & 1) {
            const IR::Value unpacked_value =
                ir.Unpack2x16(num_format, ir.GetVectorReg(IR::VectorReg(inst.src[0].code)));
            components[0] = IR::F32{ir.CompositeExtract(unpacked_value, 0)};
            components[1] = IR::F32{ir.CompositeExtract(unpacked_value, 1)};
        }
        // Export B, A
        if ((exp.en >> 2) & 1) {
            const IR::Value unpacked_value =
                ir.Unpack2x16(num_format, ir.GetVectorReg(IR::VectorReg(inst.src[1].code)));
            components[2] = IR::F32{ir.CompositeExtract(unpacked_value, 0)};
            // components[3] = IR::F32{ir.CompositeExtract(unpacked_value, 1)};
        }
    } else {
        // Components are float32 into separate VGPRS
        u32 mask = MaskFromExportFormat(exp.en & runtime_info.hw.fs.mrtz_mask,
                                        runtime_info.hw.fs.z_export_format);
        for (u32 i = 0; i < 4; i++, mask >>= 1) {
            if ((mask & 1) == 0) {
                continue;
            }
            components[i] = ir.GetVectorReg<IR::F32>(IR::VectorReg(inst.src[i].code));
        }
    }

    static constexpr std::array MrtzBuiltins = {IR::Attribute::Depth, IR::Attribute::StencilRef,
                                                IR::Attribute::SampleMask, IR::Attribute::Null};
    for (u32 i = 0; i < 4; ++i) {
        if (components[i].IsEmpty()) {
            continue;
        }
        ir.SetAttribute(MrtzBuiltins[i], components[i]);
    }
}

void Translator::EmitExport(const GcnInst& inst) {
    if (info.hw_stage == HwStage::Fragment && inst.control.exp.vm) {
        ir.Discard(ir.LogicalNot(ir.GetExec()));
    }

    const IR::Attribute attrib{inst.control.exp.target};
    if (IR::IsMrt(attrib)) {
        return ExportRenderTarget(inst);
    }
    if (attrib == IR::Attribute::Depth) {
        return ExportDepth(inst);
    }

    ASSERT_MSG(!inst.control.exp.compr, "Compressed exports only supported for render targets");

    const bool tess_emulated_primitive =
        info.sw_stage == SwStage::Vertex && runtime_info.sw.vs.tess_emulated_primitive;

    u32 mask = inst.control.exp.en;
    for (u32 i = 0; i < 4; i++, mask >>= 1) {
        if ((mask & 1) == 0) {
            continue;
        }
        const auto value = ir.GetVectorReg<IR::F32>(IR::VectorReg(inst.src[i].code));
        if (IsPosition(attrib)) {
            IR::ExportPosition(ir, runtime_info.hw.vs, tess_emulated_primitive, attrib, i, value);
        } else {
            ir.SetAttribute(attrib, value, i);
        }
    }
}

} // namespace Shader::Gcn
