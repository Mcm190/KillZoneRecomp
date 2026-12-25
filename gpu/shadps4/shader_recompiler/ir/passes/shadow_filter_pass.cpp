// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: "Softer shadow edges" (GOW3_SOFT_SHADOWS=1, setting soft_shadows). Killzone Shadow Fall's
// sun shadow resolve (pixel shaders 566b9758 and 14caf2b6) filters cascade 0 with a 5x5 PCF: nine
// depth-compare gathers at offsets -2, 0, 2 in x and y, combined with the bilinear weights of the
// sample position and scaled by 1/25. The kernel is fixed in texels, so a larger shadow map
// (Shadow quality Ultra) makes the penumbra narrower, not softer. This pass replaces that sum by a
// 7x7 PCF: sixteen gathers at offsets -3, -1, 1, 3, the same bilinear weights, scaled by 1/49.
// The result keeps the game's own shape (the shader squares it afterwards), only wider.
//
// The pass looks for the exact pattern of the game's shader and does nothing when any part is
// missing (another game build, another recompiler version), so a mismatch leaves the shader as it
// was. See owl-tools/research/SHADOW-FILTER-14.md for the disassembly this follows.

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <vector>
#include "shader_recompiler/ir/basic_block.h"
#include "shader_recompiler/ir/ir_emitter.h"
#include "shader_recompiler/ir/passes/ir_passes.h"
#include "shader_recompiler/ir/passes/shadow_filter_taps.h"
#include "shader_recompiler/ir/program.h"

namespace Shader::Optimization {

namespace {

using ShadowFilter::Kernel;

bool IsImmF32(const IR::Value& value, f32 wanted) {
    return value.IsImmediate() && value.Type() == IR::Type::F32 &&
           std::bit_cast<u32>(value.F32()) == std::bit_cast<u32>(wanted);
}

/// The two immediate offsets of a gather, false if the offset is not a constant pair.
bool ConstantOffset(const IR::Value& offset, int& x, int& y) {
    if (offset.IsEmpty() || offset.IsImmediate()) {
        return false;
    }
    const IR::Inst* inst = offset.TryInst();
    if (!inst || inst->GetOpcode() != IR::Opcode::CompositeConstructU32x2 ||
        !inst->AreAllArgsImmediates()) {
        return false;
    }
    x = static_cast<s32>(inst->Arg(0).U32());
    y = static_cast<s32>(inst->Arg(1).U32());
    return true;
}

/// The same position: one value, or two constructs of the same two components (the game builds
/// the coordinate pair again for every gather).
bool SameCoords(const IR::Value& a, const IR::Value& b) {
    if (a == b) {
        return true;
    }
    const IR::Inst* ia = a.IsImmediate() ? nullptr : a.TryInst();
    const IR::Inst* ib = b.IsImmediate() ? nullptr : b.TryInst();
    return ia && ib && ia->GetOpcode() == IR::Opcode::CompositeConstructF32x2 &&
           ib->GetOpcode() == IR::Opcode::CompositeConstructF32x2 && ia->Arg(0) == ib->Arg(0) &&
           ia->Arg(1) == ib->Arg(1);
}

/// `floor(p) * k` -> p (the game computes the gather coordinate as floor(uv * size + 0.5) / size).
IR::Value FlooredPosition(const IR::Value& coord) {
    const IR::Inst* mul = coord.IsImmediate() ? nullptr : coord.TryInst();
    if (!mul || mul->GetOpcode() != IR::Opcode::FPMul32) {
        return {};
    }
    for (u32 i = 0; i < 2; ++i) {
        const IR::Inst* floor = mul->Arg(i).IsImmediate() ? nullptr : mul->Arg(i).TryInst();
        if (floor && floor->GetOpcode() == IR::Opcode::FPFloor32) {
            return floor->Arg(0);
        }
    }
    return {};
}

} // namespace

namespace {

/// Widens every block of the program that holds `original`'s gathers and scale; the number done.
u32 WidenKernel(IR::Program& program, const Kernel& original, const Kernel& wide,
                const char* cascades) {
    u32 done = 0;
    for (IR::Block* const block : program.blocks) {
        std::vector<IR::Inst*> gathers;
        IR::Inst* scale = nullptr; // the multiply by 1/25 behind the nine gathers
        // A kernel without a scale constant (the single gather of cascades 2 and 3): the game
        // squares the weighted sum right away, so the sum is the value to replace.
        const bool squared = original.scale == 1.0f;
        IR::Value old_sum{};
        for (IR::Inst& inst : block->Instructions()) {
            if (inst.GetOpcode() == IR::Opcode::ImageGatherDref) {
                gathers.push_back(&inst);
            } else if (squared && inst.GetOpcode() == IR::Opcode::FPMul32 &&
                       !inst.Arg(0).IsImmediate() && inst.Arg(0) == inst.Arg(1) &&
                       inst.Arg(0).Inst()->GetOpcode() == IR::Opcode::FPAdd32) {
                if (scale) {
                    scale = nullptr;
                    gathers.clear();
                    break;
                }
                scale = &inst;
                old_sum = inst.Arg(0);
            } else if (!squared && inst.GetOpcode() == IR::Opcode::FPMul32 &&
                       (IsImmF32(inst.Arg(0), original.scale) ||
                        IsImmF32(inst.Arg(1), original.scale))) {
                if (scale) {
                    scale = nullptr;
                    gathers.clear();
                    break;
                }
                scale = &inst;
            }
        }
        if (!scale || gathers.size() != original.Count()) {
            continue;
        }
        // Nine gathers of one image and one position at the offsets of the 5x5 kernel.
        const IR::Inst& first = *gathers.front();
        std::array<bool, 16> seen{};
        bool matches = true;
        for (const IR::Inst* gather : gathers) {
            int x = 0;
            int y = 0;
            if (gather->Arg(0) != first.Arg(0) || !SameCoords(gather->Arg(1), first.Arg(1)) ||
                gather->Arg(3) != first.Arg(3) || !ConstantOffset(gather->Arg(2), x, y) ||
                !original.Has(x, y) || seen[original.Index(x, y)]) {
                matches = false;
                break;
            }
            seen[original.Index(x, y)] = true;
        }
        if (!matches) {
            continue;
        }
        const IR::Value coords = first.Arg(1);
        const IR::Inst* coord_inst = coords.IsImmediate() ? nullptr : coords.TryInst();
        if (!coord_inst || coord_inst->GetOpcode() != IR::Opcode::CompositeConstructF32x2) {
            continue;
        }
        const IR::Value px = FlooredPosition(coord_inst->Arg(0));
        const IR::Value py = FlooredPosition(coord_inst->Arg(1));
        if (px.IsEmpty() || py.IsEmpty()) {
            continue;
        }
        // The new sum, inserted in front of the old scale (one block, one scale: the first block
        // to match is widened, the old gathers die as dead code).
        IR::IREmitter ir{*block, IR::Block::InstructionList::s_iterator_to(*scale)};
        const IR::F32 one = ir.Imm32(1.0f);
        const IR::F32 fx{ir.FPSub(IR::F32{px}, ir.FPFloor(IR::F32{px}))};
        const IR::F32 fy{ir.FPSub(IR::F32{py}, ir.FPFloor(IR::F32{py}))};
        const std::array<IR::F32, 2> lower{IR::F32{ir.FPSub(one, fx)}, IR::F32{ir.FPSub(one, fy)}}; // first texel
        const std::array<IR::F32, 2> upper{fx, fy};                                // last texel
        const auto weight = [&](u32 axis, int column) -> IR::F32 {
            const int kind = wide.EdgeKind(column);
            if (kind < 0) {
                return lower[axis];
            }
            return kind > 0 ? upper[axis] : IR::F32{};
        };
        const auto texel_flags = first.Flags<IR::TextureInstInfo>();
        const IR::F32 dref{first.Arg(3)};
        IR::F32 sum{};
        for (int iy = 0; iy < wide.n; ++iy) {
            for (int ix = 0; ix < wide.n; ++ix) {
                const int oy = wide.offsets[iy];
                const int ox = wide.offsets[ix];
                const IR::Value offset = ir.CompositeConstruct(ir.Imm32(static_cast<s32>(ox)),
                                                               ir.Imm32(static_cast<s32>(oy)));
                const IR::Value texels =
                    ir.ImageGatherDref(first.Arg(0), coords, offset, dref, texel_flags);
                // Vulkan gather: x (left, j1), y (right, j1), z (right, j0), w (left, j0).
                const int left = ox - 1;
                const int right = ox;
                const int row0 = oy - 1;
                const int row1 = oy;
                const std::array<std::array<int, 2>, 4> at{{{left, row1}, {right, row1},
                                                           {right, row0}, {left, row0}}};
                for (u32 c = 0; c < 4; ++c) {
                    IR::F32 term{ir.CompositeExtract(texels, c)};
                    const IR::F32 wx = weight(0, at[c][0]);
                    const IR::F32 wy = weight(1, at[c][1]);
                    if (!wx.IsEmpty()) {
                        term = IR::F32{ir.FPMul(term, wx)};
                    }
                    if (!wy.IsEmpty()) {
                        term = IR::F32{ir.FPMul(term, wy)};
                    }
                    sum = sum.IsEmpty() ? term : IR::F32{ir.FPAdd(sum, term)};
                }
            }
        }
        const IR::F32 scaled{ir.FPMul(sum, ir.Imm32(wide.scale))};
        if (squared) {
            old_sum.Inst()->ReplaceUsesWith(IR::Value{scaled});
        } else {
            scale->ReplaceUsesWith(IR::Value{scaled});
        }
        std::printf("Shader: softer shadow edges, %ux%u PCF for %s in %016llx\n", wide.Width(),
                    wide.Width(), cascades, static_cast<unsigned long long>(program.info.pgm_hash));
        ++done;
    }
    return done;
}

} // namespace

bool ShadowFilterPass(IR::Program& program, const Kernel& wide) {
    const u32 far0 = WidenKernel(program, ShadowFilter::Original(), wide, "cascade 0");
    // Cascades 1 and 4 (3x3 in the game) get the 5x5 kernel: the first step of the far cascades.
    const u32 near = WidenKernel(program, ShadowFilter::OriginalNear(), ShadowFilter::WideNear(),
                                 "cascades 1 and 4");
    // Cascades 2 and 3 (one bilinear compare in the game) get the 3x3 kernel.
    const u32 far = WidenKernel(program, ShadowFilter::OriginalFar(), ShadowFilter::WideFar(),
                                "cascades 2 and 3");
    if (!far0) {
        static u32 logged = 0;
        if (logged++ < 4) {
            std::printf("Shader: softer shadow edges: cascade 0 pattern not found in %016llx, "
                        "left as is\n", static_cast<unsigned long long>(program.info.pgm_hash));
        }
    }
    return far0 != 0 || near != 0 || far != 0;
}

} // namespace Shader::Optimization
