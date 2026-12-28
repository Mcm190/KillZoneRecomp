// SPDX-License-Identifier: GPL-2.0-or-later
// Exercise the actual SPIR-V backend without opening a window or loading the game.
// Output is validated by spirv-val (see docs/upscaler.md).
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <setjmp.h>
#include <vector>
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/frontend/fetch_shader.h"
#include "shader_recompiler/ir/ir_emitter.h"
#include "video_core/renderer_vulkan/gow3_motion_preload.h"
#include "video_core/renderer_vulkan/vk_warmup_build.h"
#include "video_core/renderer_vulkan/vk_warmup_files.h"


namespace {

using namespace Shader;

/// The SPIR-V of the test's vertex or fragment shader, with or without motion vectors, for the
/// buffer addresses set at the moment.
std::vector<u32> Emit(bool vertex, bool motion) {
    Info info{};
    info.hw_stage = vertex ? HwStage::Vertex : HwStage::Fragment;
    info.sw_stage = vertex ? SwStage::Vertex : SwStage::Fragment;
    RuntimeInfo runtime{};
    runtime.Initialize(info.hw_stage, info.sw_stage);
    if (vertex) {
        runtime.hw.vs.motion_vectors = motion;
    } else {
        runtime.hw.fs.motion_vectors = motion;
        runtime.hw.fs.color_buffers[0].num_format = AmdGpu::NumberFormat::Float;
    }
    Common::ObjectPool<IR::Inst> pool;
    IR::Block block(pool);
    IR::IREmitter ir(block);
    const auto output = vertex ? IR::Attribute::Position0 : IR::Attribute::RenderTarget0;
    for (u32 component = 0; component < 4; ++component) {
        info.stores.Set(output, component);
        if (!vertex && component < 2) {
            info.loads.Set(IR::Attribute::FragCoord, component);
            ir.SetAttribute(output, ir.GetAttribute(IR::Attribute::FragCoord, component), component);
        } else {
            ir.SetAttribute(output, ir.Imm32(component == 3 ? 1.0f : 0.0f), component);
        }
    }
    ir.Epilogue();
    IR::Program program(info);
    program.blocks.push_back(&block);
    program.syntax_list.push_back({.data = {.block = &block},
                                   .type = IR::AbstractSyntaxNode::Type::Block});
    program.syntax_list.push_back({.type = IR::AbstractSyntaxNode::Type::Return});
    Profile profile{};
    profile.supported_spirv = 0x00010600;
    profile.support_int64 = true;
    Backend::Bindings bindings{};
    return Backend::SPIRV::EmitSPIRV(profile, runtime, program, bindings);
}

int Fail(const char* what) {
    std::printf("FAIL: %s\n", what);
    return 1;
}

/// The shader seed compares the recipes of a cache with the list's byte for byte (a top-up leaves
/// a differing one alone, with the pipelines that use it). A recipe read and written again must
/// come out as it went in, also one with fetch-shader attributes: an archive taken off as it is
/// keeps one spare byte behind those (Warmup::SpecBytes).
int RecipeBytes() {
    using namespace Vulkan::Warmup;
    const std::vector<u8> base = SpecBytes(StageSpecialization{});
    for (const size_t count : {size_t(1), size_t(6)}) {
        StageSpecialization spec{};
        spec.fetch_shader_data.emplace();
        spec.fetch_shader_data->attributes.resize(count);
        const std::vector<u8> bytes = SpecBytes(spec);
        // The fetch shader's size and its two registers (4 + 1 + 1), the count, the attributes.
        if (bytes.size() != base.size() + 6 + 8 + count * sizeof(Gcn::VertexAttribute)) {
            return Fail("a recipe with fetch-shader attributes is not as long as its parts");
        }
        StageSpecialization read{};
        if (!ReadSpec(bytes, read) || SpecBytes(read) != bytes) {
            return Fail("a recipe with fetch-shader attributes does not come back unchanged");
        }
    }
    // Every recipe of the shipped list (started from the repo root by the test runner).
    std::vector<u8> packed, text;
    for (const char* path : {"warmup/variants.list.gz", "../warmup/variants.list.gz",
                             "../../warmup/variants.list.gz"}) {
        if (ReadWholeFile(path, packed)) {
            break;
        }
    }
    if (packed.empty()) {
        std::printf("recipes of the shipped list: not checked (warmup/variants.list.gz not found "
                    "from here)\n");
        return 0;
    }
    List list;
    std::string error;
    if (!Gunzip(packed, text) ||
        !ParseList({reinterpret_cast<const char*>(text.data()), text.size()}, list, error)) {
        return Fail("the shipped list cannot be read");
    }
    u32 with_attributes = 0;
    for (const Variant& v : list.variants) {
        StageSpecialization spec{};
        if (!ReadSpec(v.spec, spec)) {
            return Fail("a recipe of the shipped list cannot be read");
        }
        if (SpecBytes(spec) != v.spec) {
            std::printf("%016llx_%u: %zu bytes in the list, %zu written back\n",
                        static_cast<unsigned long long>(v.pgm_hash), v.perm, v.spec.size(),
                        SpecBytes(spec).size());
            return Fail("a recipe of the shipped list does not come back unchanged");
        }
        with_attributes += spec.fetch_shader_data && !spec.fetch_shader_data->attributes.empty();
    }
    if (with_attributes == 0) {
        return Fail("the shipped list has no recipe with fetch-shader attributes any more");
    }
    std::printf("recipes: %zu of the shipped list come back unchanged (%u with fetch-shader "
                "attributes)\n",
                list.variants.size(), with_attributes);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path dir = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(dir);
    MotionVectors::params_address = 0x10000;
    MotionVectors::positions_address = 0x20000;
    std::vector<u32> kept;
    for (bool vertex : {true, false}) {
        for (bool motion : {false, true}) {
            const auto code = Emit(vertex, motion);
            if (vertex && motion) {
                kept = code;
            }
            const auto path = dir / (std::string(vertex ? "vertex" : "fragment") +
                                      (motion ? "-motion.spv" : "-plain.spv"));
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char*>(code.data()), code.size() * sizeof(u32));
            if (!out) { return 1; }
        }
    }

    // A motion vertex shader kept from one session (by play, or by the shader seed) and moved to
    // the next session's buffer addresses (gow3_motion_preload.h) must be the very shader that
    // session would compile itself: the pipeline warm-up loads it in place of a compile.
    MotionVectors::params_address = 0x7f6540321000;
    MotionVectors::positions_address = 0x7f6ff0000040;
    const std::vector<u32> fresh = Emit(true, true);
    if (fresh == kept) {
        return Fail("the motion vertex shader does not depend on the buffer addresses");
    }
    std::vector<u32> moved = kept;
    if (!Vulkan::MotionPreload::Rebase(moved)) {
        return Fail("the kept motion vertex shader was refused");
    }
    if (moved != fresh) {
        return Fail("the moved motion vertex shader is not the one this session compiles");
    }
    // The same addresses again (the seed's shaders are loaded in the session that built them).
    std::vector<u32> again = fresh;
    if (!Vulkan::MotionPreload::Rebase(again) || again != fresh) {
        return Fail("a shader of this session's own addresses was changed or refused");
    }
    // A shader without the buffers is refused and left as it is.
    const std::vector<u32> plain = Emit(true, false);
    std::vector<u32> plain_copy = plain;
    if (Vulkan::MotionPreload::Rebase(plain_copy) || plain_copy != plain) {
        return Fail("a vertex shader without motion vectors was accepted or changed");
    }
    if (RecipeBytes()) {
        return 1;
    }
    std::printf("motion-shader-test: passed\n");
    return 0;
}
