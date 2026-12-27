// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <utility>
#include "shader_recompiler/backend/spirv/emit_spirv_instructions.h"
#include "shader_recompiler/backend/spirv/spirv_emit_context.h"
#include "shader_recompiler/device_fallbacks.h"

namespace Shader::Backend::SPIRV {

Id SubgroupScope(EmitContext& ctx) {
    return ctx.ConstU32(static_cast<u32>(spv::Scope::Subgroup));
}

Id EmitWarpId(EmitContext& ctx) {
    UNREACHABLE();
}

Id EmitLaneId(EmitContext& ctx) {
    return ctx.OpLoad(ctx.U32[1], ctx.subgroup_local_invocation_id);
}

Id EmitQuadBroadcast(EmitContext& ctx, Id value, Id index) {
    const auto& fallbacks = ActiveDeviceFallbacks();
    if (fallbacks.quad_derivative && ctx.info.hw_stage == HwStage::Fragment) {
        // gow3 (issue #29, round 3): the value of lane `index` (bit 0: the right column, bit 1:
        // the lower row of the 2x2 quad) from this pixel's own value and its fine derivatives.
        // The lane next to the pixel in its row or column is its value plus or minus the
        // difference the derivative holds; the diagonal one is reached with both, which is exact
        // for a value that is linear over the quad. Derivatives work with helper pixels on every
        // driver; a subgroup operation need not.
        const Id flt = ctx.F32[1], sint = ctx.S32[1], boolean = ctx.U1[1];
        const Id own = ctx.OpBitcast(flt, value);
        const Id dx = ctx.OpDPdxFine(flt, own);
        const Id dy = ctx.OpDPdyFine(flt, own);
        const Id lane = ctx.OpBitcast(sint, index);
        const auto step = [&](u32 axis, Id derivative) {
            const Id coord = ctx.OpLoad(
                flt, ctx.OpAccessChain(ctx.input_f32, ctx.frag_coord, ctx.ConstU32(axis)));
            const Id here = ctx.OpBitwiseAnd(sint, ctx.OpConvertFToS(sint, coord), ctx.ConstS32(1));
            const Id there = ctx.OpBitwiseAnd(
                sint, ctx.OpShiftRightArithmetic(sint, lane, ctx.ConstS32(static_cast<s32>(axis))),
                ctx.ConstS32(1));
            const Id same = ctx.OpIEqual(boolean, here, there);
            const Id signed_step = ctx.OpSelect(flt, ctx.OpSGreaterThan(boolean, there, here),
                                                derivative, ctx.OpFNegate(flt, derivative));
            return std::pair{same, ctx.OpSelect(flt, same, ctx.ConstF32(0.0f), signed_step)};
        };
        const auto [same_x, step_x] = step(0, dx);
        const auto [same_y, step_y] = step(1, dy);
        const Id moved = ctx.OpFAdd(flt, ctx.OpFAdd(flt, own, step_x), step_y);
        // Its own lane: the value untouched, bit for bit.
        return ctx.OpSelect(ctx.U32[1], ctx.OpLogicalAnd(boolean, same_x, same_y), value,
                            ctx.OpBitcast(ctx.U32[1], moved));
    }
    if (fallbacks.test_quad_self) {
        // A test: what a driver gives that does not look into the other lanes. It stands for the
        // driver's subgroup operation, so the fix above, which does not use that, comes first.
        return value;
    }
    return ctx.OpGroupNonUniformQuadBroadcast(ctx.U32[1], SubgroupScope(ctx), value, index);
}

Id EmitReadFirstLane(EmitContext& ctx, Id value) {
    return ctx.OpGroupNonUniformBroadcastFirst(ctx.U32[1], SubgroupScope(ctx), value);
}

Id EmitShuffle(EmitContext& ctx, Id value, Id index) {
    return ctx.OpGroupNonUniformShuffle(ctx.U32[1], SubgroupScope(ctx), value, index);
}

Id EmitShuffleXor(EmitContext& ctx, Id value, Id mask) {
    return ctx.OpGroupNonUniformShuffleXor(ctx.U32[1], SubgroupScope(ctx), value, mask);
}

Id EmitReadLane(EmitContext& ctx, Id value, Id lane) {
    return ctx.OpGroupNonUniformBroadcast(ctx.U32[1], SubgroupScope(ctx), value, lane);
}

Id EmitWriteLane(EmitContext& ctx, Id value, Id write_value, u32 lane) {
    return ctx.u32_zero_value;
}

Id EmitBallot(EmitContext& ctx, Id bit) {
    const Id ballot{ctx.OpGroupNonUniformBallot(ctx.U32[4], SubgroupScope(ctx), bit)};
    return ctx.OpBitcast(ctx.U64, ctx.OpVectorShuffle(ctx.U32[2], ballot, ballot, 0, 1));
}

Id EmitBallotFindLsb(EmitContext& ctx, Id mask) {
    const Id value{ctx.OpCompositeConstruct(ctx.U32[4], ctx.OpBitcast(ctx.U32[2], mask),
                                            ctx.u32_zero_value, ctx.u32_zero_value)};
    return ctx.OpGroupNonUniformBallotFindLSB(ctx.U32[1], SubgroupScope(ctx), value);
}

Id EmitInverseBallot(EmitContext& ctx, Id mask) {
    const Id value{ctx.OpCompositeConstruct(ctx.U32[4], ctx.OpBitcast(ctx.U32[2], mask),
                                            ctx.u32_zero_value, ctx.u32_zero_value)};
    return ctx.OpGroupNonUniformInverseBallot(ctx.U1[1], SubgroupScope(ctx), value);
}

Id EmitGroupAny(EmitContext& ctx, Id bit) {
    return ctx.OpGroupNonUniformAny(ctx.U1[1], SubgroupScope(ctx), bit);
}

} // namespace Shader::Backend::SPIRV
