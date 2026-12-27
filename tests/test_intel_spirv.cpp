// SPDX-License-Identifier: GPL-2.0-or-later
// Intel compatibility (issue #14): writes the SPIR-V the new paths make, for spirv-val
// (tests/check_intel_spirv.sh runs both). No game, window or Vulkan device required.
//   rect-*-tcs / -tes   the tessellation RectList path (unchanged, as a reference)
//   rect-*-gs           the geometry-shader RectList path (GOW3_INTEL_RECTLIST_GS)
//   unpack-srgb.spv     a fragment shader using the B10G11R11 unpack, the sRGB fallback decode
//                       and the linear-to-sRGB encode (the IR helpers of ir/reinterpret.h)
//   float-guard*.spv    the float output guard and its mark mode (issue #29)
//   edge-*.spv          issue #29 round 3: the main menu's edge alpha (quad broadcasts, a division,
//                       min and max) with each new switch and test switch; check_intel_spirv.sh
//                       also looks for the operations each one must and must not hold
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/device_fallbacks.h"
#include "shader_recompiler/backend/spirv/emit_spirv_quad_rect.h"
#include "shader_recompiler/ir/ir_emitter.h"
#include "shader_recompiler/ir/reinterpret.h"

namespace {

bool Write(const std::filesystem::path& path, const std::vector<u32>& code) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(code.data()), code.size() * sizeof(u32));
    return bool(out) && !code.empty();
}

} // namespace

int main(int argc, char** argv) {
    using namespace Shader;
    using Backend::SPIRV::AuxShaderType;
    const std::filesystem::path dir = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(dir);
    int written = 0;

    // The rectangle helpers with no interpolated inputs and with three (one a default value,
    // which the helpers skip).
    for (const u32 inputs : {0u, 3u}) {
        HwFragmentRuntimeInfo fs{};
        fs.num_inputs = inputs;
        for (u32 i = 0; i < inputs; ++i) {
            fs.inputs[i].param_index = u8(i);
            fs.inputs[i].is_default = i == 1;
        }
        const std::string name = "rect-" + std::to_string(inputs);
        const struct {
            AuxShaderType type;
            const char* suffix;
        } shaders[] = {{AuxShaderType::RectListTCS, "-tcs.spv"},
                       {AuxShaderType::PassthroughTES, "-tes.spv"},
                       {AuxShaderType::RectListGS, "-gs.spv"}};
        for (const auto& shader : shaders) {
            if (!Write(dir / (name + shader.suffix),
                       Backend::SPIRV::EmitAuxilaryTessShader(shader.type, fs))) {
                return 1;
            }
            ++written;
        }
    }

    // The IR helpers: out = (encode(decode(unpack(bits of frag x)).r), g, b, a).
    {
        Info info{};
        info.hw_stage = HwStage::Fragment;
        info.sw_stage = SwStage::Fragment;
        RuntimeInfo runtime{};
        runtime.Initialize(info.hw_stage, info.sw_stage);
        runtime.hw.fs.color_buffers[0].num_format = AmdGpu::NumberFormat::Float;
        Common::ObjectPool<IR::Inst> pool;
        IR::Block block(pool);
        IR::IREmitter ir(block);
        info.loads.Set(IR::Attribute::FragCoord, 0);
        const IR::U32 word{ir.BitCast<IR::U32>(ir.GetAttribute(IR::Attribute::FragCoord, 0))};
        const auto unpacked = IR::UnpackB10G11R11(ir, word);
        const AmdGpu::CompMapping swizzle{AmdGpu::CompSwizzle::Red, AmdGpu::CompSwizzle::Green,
                                          AmdGpu::CompSwizzle::Blue, AmdGpu::CompSwizzle::Alpha};
        const auto decoded = IR::ApplySrgbFallbackDecode(ir, unpacked, 2, swizzle);
        for (u32 component = 0; component < 4; ++component) {
            IR::F32 value{ir.CompositeExtract(decoded, component)};
            if (component == 0) {
                value = IR::ApplyLinearToGamma(ir, value);
            }
            info.stores.Set(IR::Attribute::RenderTarget0, component);
            ir.SetAttribute(IR::Attribute::RenderTarget0, value, component);
        }
        ir.Epilogue();
        IR::Program program(info);
        program.blocks.push_back(&block);
        program.syntax_list.push_back(
            {.data = {.block = &block}, .type = IR::AbstractSyntaxNode::Type::Block});
        program.syntax_list.push_back({.type = IR::AbstractSyntaxNode::Type::Return});
        Profile profile{};
        profile.supported_spirv = 0x00010600;
        profile.support_int64 = true;
        Backend::Bindings bindings{};
        if (!Write(dir / "unpack-srgb.spv",
                   Backend::SPIRV::EmitSPIRV(profile, runtime, program, bindings))) {
            return 1;
        }
        ++written;
    }

    // Issue #29: the float output guard (mode 1, clamp) and its mark mode (2) on a B10G11R11
    // target: out = guard(frag x, y, x * y, 1).
    for (const u32 mode : {1u, 2u}) {
        Info info{};
        info.hw_stage = HwStage::Fragment;
        info.sw_stage = SwStage::Fragment;
        RuntimeInfo runtime{};
        runtime.Initialize(info.hw_stage, info.sw_stage);
        runtime.hw.fs.color_buffers[0].num_format = AmdGpu::NumberFormat::Float;
        runtime.hw.fs.color_buffers[0].data_format = AmdGpu::DataFormat::Format10_11_11;
        Common::ObjectPool<IR::Inst> pool;
        IR::Block block(pool);
        IR::IREmitter ir(block);
        info.loads.Set(IR::Attribute::FragCoord, 0);
        info.loads.Set(IR::Attribute::FragCoord, 1);
        const IR::F32 x{ir.GetAttribute(IR::Attribute::FragCoord, 0)};
        const IR::F32 y{ir.GetAttribute(IR::Attribute::FragCoord, 1)};
        std::array<IR::F32, 4> components{x, y, ir.FPMul(x, y), ir.Imm32(1.0f)};
        IR::ApplyFloatExportGuard(
            ir, components, mode,
            FloatGuardLimit(AmdGpu::DataFormat::Format10_11_11, AmdGpu::NumberFormat::Float));
        for (u32 component = 0; component < 4; ++component) {
            info.stores.Set(IR::Attribute::RenderTarget0, component);
            ir.SetAttribute(IR::Attribute::RenderTarget0, components[component], component);
        }
        ir.Epilogue();
        IR::Program program(info);
        program.blocks.push_back(&block);
        program.syntax_list.push_back(
            {.data = {.block = &block}, .type = IR::AbstractSyntaxNode::Type::Block});
        program.syntax_list.push_back({.type = IR::AbstractSyntaxNode::Type::Return});
        Profile profile{};
        profile.supported_spirv = 0x00010600;
        profile.support_int64 = true;
        Backend::Bindings bindings{};
        if (!Write(dir / (mode == 1 ? "float-guard.spv" : "float-guard-mark.spv"),
                   Backend::SPIRV::EmitSPIRV(profile, runtime, program, bindings))) {
            return 1;
        }
        ++written;
    }

    // Issue #29, round 3: the pattern of the main menu's UI shader (fs 436205b6): the derivative
    // of a value from quad broadcasts, fw = |v(lane 1) - v(lane 0)| + |v(lane 2) - v(lane 0)|, then
    // X = (1 / fw) * max(0, min(t, fw)) as alpha, once per switch.
    struct EdgeCase {
        const char* name;
        DeviceFallbacks fallbacks;
    };
    for (const EdgeCase& edge_case :
         {EdgeCase{"edge-subgroup.spv", {}},
          EdgeCase{"edge-quad-derivative.spv", {.quad_derivative = true}},
          EdgeCase{"edge-quad-self.spv", {.test_quad_self = true}},
          EdgeCase{"edge-nan-minmax.spv", {.nan_minmax = true}},
          EdgeCase{"edge-minmax-nan-test.spv", {.test_minmax_nan = true}},
          // A fix and the test switch that stands for the driver's failure: the fix decides.
          EdgeCase{"edge-quad-self-fixed.spv", {.quad_derivative = true, .test_quad_self = true}},
          EdgeCase{"edge-minmax-nan-fixed.spv", {.nan_minmax = true, .test_minmax_nan = true}},
          EdgeCase{"edge-all-guard.spv",
                   {.float_guard = 1, .nan_minmax = true, .quad_derivative = true}},
          EdgeCase{"edge-all-mark.spv",
                   {.float_guard = 2, .nan_minmax = true, .quad_derivative = true}}}) {
        const DeviceFallbacks& fallbacks = edge_case.fallbacks;
        SetDeviceFallbacks(fallbacks);
        Info info{};
        info.hw_stage = HwStage::Fragment;
        info.sw_stage = SwStage::Fragment;
        info.pgm_hash = 0x436205b6ull;
        RuntimeInfo runtime{};
        runtime.Initialize(info.hw_stage, info.sw_stage);
        runtime.hw.fs.color_buffers[0].num_format = AmdGpu::NumberFormat::Float;
        runtime.hw.fs.color_buffers[0].data_format = AmdGpu::DataFormat::Format10_11_11;
        Common::ObjectPool<IR::Inst> pool;
        IR::Block block(pool);
        IR::IREmitter ir(block);
        // What the info pass sets (shader_info_collection_pass.cpp).
        info.loads.Set(IR::Attribute::FragCoord, 0);
        info.loads.Set(IR::Attribute::FragCoord, 1);
        info.uses_group_quad = true;
        const IR::F32 x{ir.GetAttribute(IR::Attribute::FragCoord, 0)};
        const IR::F32 y{ir.GetAttribute(IR::Attribute::FragCoord, 1)};
        const auto lane = [&](u32 index) {
            return ir.BitCast<IR::F32>(ir.QuadBroadcast(ir.BitCast<IR::U32>(x), ir.Imm32(index)));
        };
        const IR::F32 lane0{lane(0)};
        const IR::F32 fw{ir.FPAdd(IR::F32{ir.FPAbs(IR::F32{ir.FPSub(lane(1), lane0)})},
                                  IR::F32{ir.FPAbs(IR::F32{ir.FPSub(lane(2), lane0)})})};
        const IR::F32 smaller{IR::MinMaxWithNanRule(ir, y, fw, IR::F32{ir.FPMin(y, fw)},
                                                    fallbacks.nan_minmax,
                                                    fallbacks.test_minmax_nan)};
        const IR::F32 zero{ir.Imm32(0.0f)};
        const IR::F32 inside{IR::MinMaxWithNanRule(ir, zero, smaller,
                                                   IR::F32{ir.FPMax(zero, smaller)},
                                                   fallbacks.nan_minmax,
                                                   fallbacks.test_minmax_nan)};
        const IR::F32 alpha{ir.FPMul(IR::F32{ir.FPDiv(ir.Imm32(1.0f), fw)}, inside)};
        // V_MED3_F32 as a clamp, under the same two switches.
        const IR::F32 clamped{IR::MedianWithNanRule(ir, fw, zero, ir.Imm32(1.0f),
                                                    fallbacks.nan_minmax,
                                                    fallbacks.test_minmax_nan)};
        std::array<IR::F32, 4> components{x, y, clamped, alpha};
        if (fallbacks.float_guard) {
            // The stripes of the mark: "an input was NaN or Inf" stands in for the translator's
            // BadInputStripes (export.cpp), which needs a game shader.
            const IR::U1 striped{ir.LogicalAnd(
                IR::IsNanOrInfBits(ir, x),
                ir.INotEqual(ir.BitwiseAnd(IR::U32{ir.ConvertFToU(32, y)}, ir.Imm32(32u)),
                             ir.Imm32(0u)))};
            const MarkColor mark = MarkColorOf(info.pgm_hash);
            IR::ApplyFloatExportGuard(
                ir, components, fallbacks.float_guard,
                FloatGuardLimit(AmdGpu::DataFormat::Format10_11_11, AmdGpu::NumberFormat::Float),
                {mark.r, mark.g, mark.b}, striped,
                FloatTargetStoresAlpha(AmdGpu::DataFormat::Format10_11_11) ? 4u : 3u);
        }
        for (u32 component = 0; component < 4; ++component) {
            info.stores.Set(IR::Attribute::RenderTarget0, component);
            ir.SetAttribute(IR::Attribute::RenderTarget0, components[component], component);
        }
        ir.Epilogue();
        IR::Program program(info);
        program.blocks.push_back(&block);
        program.syntax_list.push_back(
            {.data = {.block = &block}, .type = IR::AbstractSyntaxNode::Type::Block});
        program.syntax_list.push_back({.type = IR::AbstractSyntaxNode::Type::Return});
        Profile profile{};
        profile.supported_spirv = 0x00010600;
        profile.support_int64 = true;
        Backend::Bindings bindings{};
        if (!Write(dir / edge_case.name,
                   Backend::SPIRV::EmitSPIRV(profile, runtime, program, bindings))) {
            return 1;
        }
        ++written;
    }
    SetDeviceFallbacks({});

    // The channel counts the patching pass and the export use.
    using AmdGpu::DataFormat;
    using AmdGpu::NumberFormat;
    if (IR::SrgbFallbackChannels(DataFormat::Format8, NumberFormat::Srgb, true, false) != 1 ||
        IR::SrgbFallbackChannels(DataFormat::Format8, NumberFormat::Srgb, false, true) != 0 ||
        IR::SrgbFallbackChannels(DataFormat::Format8_8, NumberFormat::Srgb, false, true) != 2 ||
        IR::SrgbFallbackChannels(DataFormat::Format8_8, NumberFormat::Unorm, true, true) != 0 ||
        IR::SrgbFallbackChannels(DataFormat::Format8_8_8_8, NumberFormat::Srgb, true, true) != 0) {
        std::puts("intel-spirv-test: SrgbFallbackChannels gave a wrong count");
        return 1;
    }
    std::printf("intel-spirv-test: %d modules written to %s\n", written, dir.string().c_str());
    return 0;
}
