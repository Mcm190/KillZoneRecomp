// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: the light classification above 1080p (light_tile_bounds.h has the whole story). The game's
// pixel shader ddeea567 loads two texels at the same integer coordinate (x, y): the depth bounds
// (a float image, far depth in y) and the light-tile mask it writes (a uint image). This pass
// replaces the bounds load by two loads at the grid rows under mask row y and their larger far
// depth; the row arithmetic uses both images' sizes, so it follows any scene size, and it gives
// row y itself whenever the mask has no more rows than the grid (1080p and below: the game's own
// result). Any other shape of the shader (another game build, another recompiler) is left as is.

#include <cstdio>
#include <vector>
#include "shader_recompiler/ir/basic_block.h"
#include "shader_recompiler/ir/ir_emitter.h"
#include "shader_recompiler/ir/passes/ir_passes.h"
#include "shader_recompiler/ir/passes/light_tile_bounds.h"
#include "shader_recompiler/ir/program.h"

namespace Shader::Optimization {

namespace {

bool IsUintImage(const IR::Program& program, const IR::Inst& read) {
    const IR::Value handle = read.Arg(0);
    if (!handle.IsImmediate()) {
        return false;
    }
    const u32 binding = handle.U32() & 0xFFFF;
    if (binding >= program.info.images.size()) {
        return false;
    }
    return program.info.images[binding].GetSharp(program.info).GetNumberFmt() ==
           AmdGpu::NumberFormat::Uint;
}

const IR::Inst* CoordPair(const IR::Inst& read) {
    const IR::Value coords = read.Arg(1);
    const IR::Inst* inst = coords.IsImmediate() ? nullptr : coords.TryInst();
    return inst && inst->GetOpcode() == IR::Opcode::CompositeConstructU32x2 ? inst : nullptr;
}

void Report(const IR::Program& program, const char* what) {
    static u32 logged = 0;
    if (logged++ < 4) {
        std::printf("Shader: light tile bounds: %s in %016llx, left as is\n", what,
                    static_cast<unsigned long long>(program.info.pgm_hash));
    }
}

} // namespace

bool LightTileBoundsPass(IR::Program& program) {
    std::vector<IR::Inst*> reads;
    for (IR::Block* const block : program.blocks) {
        for (IR::Inst& inst : block->Instructions()) {
            if (inst.GetOpcode() == IR::Opcode::ImageRead) {
                reads.push_back(&inst);
            }
        }
    }
    if (reads.size() != 2) {
        Report(program, "not two texel loads");
        return false;
    }
    const bool first_mask = IsUintImage(program, *reads[0]);
    const bool second_mask = IsUintImage(program, *reads[1]);
    if (first_mask == second_mask) {
        Report(program, "no bounds / mask pair");
        return false;
    }
    IR::Inst* const bounds = first_mask ? reads[1] : reads[0];
    IR::Inst* const mask = first_mask ? reads[0] : reads[1];
    const IR::Inst* const bounds_xy = CoordPair(*bounds);
    const IR::Inst* const mask_xy = CoordPair(*mask);
    if (!bounds_xy || !mask_xy || bounds_xy->Arg(0) != mask_xy->Arg(0) ||
        bounds_xy->Arg(1) != mask_xy->Arg(1)) {
        Report(program, "loads at different coordinates");
        return false;
    }

    IR::IREmitter ir{*bounds->GetParent(), IR::Block::InstructionList::s_iterator_to(*bounds)};
    const auto bounds_info = bounds->Flags<IR::TextureInstInfo>();
    const auto mask_info = mask->Flags<IR::TextureInstInfo>();
    const IR::Value handle = bounds->Arg(0);
    const IR::U32 x{bounds_xy->Arg(0)};
    const IR::U32 y{bounds_xy->Arg(1)};
    const IR::U32 zero = ir.Imm32(0u);
    const IR::U32 one = ir.Imm32(1u);
    const IR::U32 bounds_rows{ir.CompositeExtract(
        ir.ImageQueryDimension(handle, zero, ir.Imm1(false), bounds_info), 1)};
    const IR::U32 mask_rows{ir.CompositeExtract(
        ir.ImageQueryDimension(mask->Arg(0), zero, ir.Imm1(false), mask_info), 1)};
    // LightTile::FirstBoundsRow / LastBoundsRow (the divisor is never 0 where it is selected).
    const IR::U1 finer = ir.IGreaterThan(mask_rows, bounds_rows, false);
    const IR::U32 divisor{ir.Select(finer, mask_rows, one)};
    const IR::U32 first{ir.Select(finer, ir.IDiv(ir.IMul(y, bounds_rows), divisor), y)};
    const IR::U32 last{ir.Select(
        finer, ir.IDiv(ir.ISub(ir.IMul(ir.IAdd(y, one), bounds_rows), one), divisor), y)};

    const IR::U32 lod = bounds->Arg(2).IsEmpty() ? IR::U32{} : IR::U32{bounds->Arg(2)};
    const IR::U32 ms = bounds->Arg(3).IsEmpty() ? IR::U32{} : IR::U32{bounds->Arg(3)};
    const IR::Value near_texel =
        ir.ImageRead(handle, ir.CompositeConstruct(x, first), lod, ms, bounds_info);
    const IR::Value far_texel =
        ir.ImageRead(handle, ir.CompositeConstruct(x, last), lod, ms, bounds_info);
    const IR::F32 far_depth{ir.FPMax(IR::F32{ir.CompositeExtract(near_texel, 1)},
                                     IR::F32{ir.CompositeExtract(far_texel, 1)})};
    const IR::Value merged =
        ir.CompositeConstruct(ir.CompositeExtract(near_texel, 0), far_depth,
                              ir.CompositeExtract(near_texel, 2), ir.CompositeExtract(near_texel, 3));
    bounds->ReplaceUsesWith(merged);

    static u32 logged = 0;
    if (logged++ < 2) {
        std::printf("Shader: light tile bounds: classification %016llx reads the depth-bounds rows "
                    "under each mask row\n",
                    static_cast<unsigned long long>(program.info.pgm_hash));
    }
    return true;
}

} // namespace Shader::Optimization
