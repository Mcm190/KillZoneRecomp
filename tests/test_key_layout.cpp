// SPDX-License-Identifier: GPL-2.0-or-later
// The shipped shader list (warmup/variants.list.gz) and the shader cache hold StageSpecialization
// and GraphicsPipelineKey as raw bytes, and the list is written by the Windows build. Every build
// has to lay these structs out the way that build does, or the shipped recipes describe shaders
// and pipelines no draw ever asks for. Native Linux did until 2026-12-27: its compilers put
// Shader::PsColorBuffer's swizzle one byte lower (bit-fields end where their bits end there; the
// Windows build gives them the whole 32-bit unit), so every fragment shader with a colour target
// was compiled again on the first visit of a level (3.4 s of frozen frames at chapter 5, 0.2 s
// on Windows).
//
// This test pins the bytes: where each field of the raw-written structs sits, and that a new
// list element has no leftover bits (g++ keeps what would be padding as it was, so the same
// variant had other bytes on each run and the seed's top-up, which compares bytes, saw a clash).
// The expected table is the output of the Windows build from before the fix, the one that wrote
// the shipped list; `--print` prints the table of the build it runs in. It also covers the marker
// that tells a Linux cache of the old layout apart (vk_key_layout.h). Header only: no game, no
// Vulkan device.
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <boost/container/small_vector.hpp>

#include "shader_recompiler/backend/bindings.h"
#include "shader_recompiler/runtime_info.h"
#include "shader_recompiler/specialization.h"
#include "video_core/renderer_vulkan/vk_graphics_pipeline.h"
#include "video_core/renderer_vulkan/vk_key_layout.h"

namespace {

std::vector<std::pair<std::string, std::string>> facts;

void Fact(std::string name, std::string value) {
    facts.emplace_back(std::move(name), std::move(value));
}
void Fact(std::string name, std::size_t value) {
    Fact(std::move(name), std::to_string(value));
}

std::string Hex(const void* data, std::size_t size) {
    std::string out;
    char two[3];
    for (std::size_t i = 0; i < size; ++i) {
        std::snprintf(two, sizeof(two), "%02x", static_cast<const unsigned char*>(data)[i]);
        out += two;
    }
    return out;
}

/// "offset:byte" of every byte that is not zero ("-" when all are).
std::string NonZero(const void* data, std::size_t size) {
    std::string out;
    char item[24];
    for (std::size_t i = 0; i < size; ++i) {
        if (const unsigned v = static_cast<const unsigned char*>(data)[i]) {
            std::snprintf(item, sizeof(item), "%s%zu:%02x", out.empty() ? "" : " ", i, v);
            out += item;
        }
    }
    return out.empty() ? "-" : out;
}

/// The bytes a zeroed T has once `set` wrote its field(s): where the field sits.
template <class T, class F>
std::string Where(F&& set) {
    alignas(T) unsigned char raw[sizeof(T)];
    std::memset(raw, 0, sizeof(raw));
    set(*reinterpret_cast<T*>(raw));
    return NonZero(raw, sizeof(raw));
}

/// A value-initialized T built over memory full of 0xff, as a container's emplace_back() does.
template <class T>
std::string Fresh() {
    alignas(T) unsigned char raw[sizeof(T)];
    std::memset(raw, 0xff, sizeof(raw));
    T* made = ::new (static_cast<void*>(raw)) T();
    return Hex(made, sizeof(T));
}

void PoisonNow(void* memory, std::size_t size) {
    std::memset(memory, 0xff, size);
}
/// Called through a pointer the optimizer cannot follow: the fill stays.
void (*volatile poison)(void*, std::size_t) = &PoisonNow;

/// Hands out memory full of 0xff, as a heap that was used before does.
template <class T>
struct Poisoned {
    using value_type = T;
    Poisoned() = default;
    template <class U>
    Poisoned(const Poisoned<U>&) {}
    T* allocate(std::size_t count) {
        void* memory = ::operator new(count * sizeof(T));
        poison(memory, count * sizeof(T));
        return static_cast<T*>(memory);
    }
    void deallocate(T* memory, std::size_t) {
        ::operator delete(memory);
    }
    template <class U>
    bool operator==(const Poisoned<U>&) const {
        return true;
    }
};

/// The same through the container and the call the specialization uses (emplace_back() into a
/// small_vector that outgrew its own room), with one field written afterwards.
template <class T, class F>
std::string FreshInVector(F&& set) {
    boost::container::small_vector<T, 1, Poisoned<T>> list;
    list.emplace_back();
    list.emplace_back();
    auto& element = list.emplace_back();
    set(element);
    return Hex(&element, sizeof(T));
}

void Collect() {
    using namespace Shader;
    using Vulkan::GraphicsPipelineKey;

    // -- the colour target of a fragment shader: in RuntimeInfo and eight times in the pipeline key
    Fact("PsColorBuffer.size", sizeof(PsColorBuffer));
    Fact("PsColorBuffer.align", alignof(PsColorBuffer));
    Fact("PsColorBuffer.swizzle.offset", offsetof(PsColorBuffer, swizzle));
    Fact("PsColorBuffer.data_format",
         Where<PsColorBuffer>([](auto& c) { c.data_format = AmdGpu::DataFormat(0x3f); }));
    Fact("PsColorBuffer.num_format",
         Where<PsColorBuffer>([](auto& c) { c.num_format = AmdGpu::NumberFormat(0xf); }));
    Fact("PsColorBuffer.num_conversion",
         Where<PsColorBuffer>([](auto& c) { c.num_conversion = AmdGpu::NumberConversion(7); }));
    Fact("PsColorBuffer.export_format",
         Where<PsColorBuffer>([](auto& c) { c.export_format = AmdGpu::ShaderExportFormat(0xf); }));
    Fact("PsColorBuffer.blend_self_scale",
         Where<PsColorBuffer>([](auto& c) { c.blend_self_scale = 1; }));
    Fact("PsColorBuffer.swizzle", Where<PsColorBuffer>([](auto& c) {
             c.swizzle.r = AmdGpu::CompSwizzle::Red;
             c.swizzle.g = AmdGpu::CompSwizzle::Green;
             c.swizzle.b = AmdGpu::CompSwizzle::Blue;
             c.swizzle.a = AmdGpu::CompSwizzle::Alpha;
         }));
    // The entry of the note in tests/: RGBA8 with a 16-bit float export, as chapter 5 has it.
    Fact("PsColorBuffer.example", Where<PsColorBuffer>([](auto& c) {
             c.data_format = AmdGpu::DataFormat(10);
             c.export_format = AmdGpu::ShaderExportFormat(5);
             c.swizzle.r = AmdGpu::CompSwizzle::Red;
             c.swizzle.g = AmdGpu::CompSwizzle::Green;
             c.swizzle.b = AmdGpu::CompSwizzle::Blue;
             c.swizzle.a = AmdGpu::CompSwizzle::Alpha;
         }));

    // -- RuntimeInfo, written whole
    Fact("RuntimeInfo.size", sizeof(RuntimeInfo));
    Fact("RuntimeInfo.props.offset", offsetof(RuntimeInfo, props));
    Fact("RuntimeInfo.sw.offset", offsetof(RuntimeInfo, sw));
    Fact("RuntimeInfo.hw.offset", offsetof(RuntimeInfo, hw));
    Fact("HwFragmentRuntimeInfo.size", sizeof(HwFragmentRuntimeInfo));
    Fact("HwFragmentRuntimeInfo.num_inputs.offset", offsetof(HwFragmentRuntimeInfo, num_inputs));
    Fact("HwFragmentRuntimeInfo.inputs.offset", offsetof(HwFragmentRuntimeInfo, inputs));
    Fact("HwFragmentRuntimeInfo.color_buffers.offset",
         offsetof(HwFragmentRuntimeInfo, color_buffers));
    Fact("HwFragmentRuntimeInfo.z_export_format.offset",
         offsetof(HwFragmentRuntimeInfo, z_export_format));
    Fact("HwFragmentRuntimeInfo.num_samples.offset", offsetof(HwFragmentRuntimeInfo, num_samples));
    Fact("HwFragmentRuntimeInfo.motion_vectors.offset",
         offsetof(HwFragmentRuntimeInfo, motion_vectors));
    Fact("HwVertexRuntimeInfo.size", sizeof(HwVertexRuntimeInfo));
    Fact("HwVertexRuntimeInfo.user_clip_plane_mask.offset",
         offsetof(HwVertexRuntimeInfo, user_clip_plane_mask));
    Fact("HwVertexRuntimeInfo.motion_vectors.offset",
         offsetof(HwVertexRuntimeInfo, motion_vectors));
    Fact("HwGeometryRuntimeInfo.size", sizeof(HwGeometryRuntimeInfo));
    Fact("HwComputeRuntimeInfo.size", sizeof(HwComputeRuntimeInfo));
    Fact("SwVertexRuntimeInfo.size", sizeof(SwVertexRuntimeInfo));
    Fact("SwTessControlRuntimeInfo.size", sizeof(SwTessControlRuntimeInfo));
    Fact("SwTessEvalRuntimeInfo.size", sizeof(SwTessEvalRuntimeInfo));
    Fact("Bindings.size", sizeof(Backend::Bindings));

    // -- the lists of a StageSpecialization, each written as its elements' bytes
    Fact("VsAttribSpecialization.size", sizeof(VsAttribSpecialization));
    Fact("VsAttribSpecialization.num_class.offset", offsetof(VsAttribSpecialization, num_class));
    Fact("VsAttribSpecialization.dst_select.offset", offsetof(VsAttribSpecialization, dst_select));
    Fact("BufferSpecialization.size", sizeof(BufferSpecialization));
    Fact("BufferSpecialization.stride",
         Where<BufferSpecialization>([](auto& b) { b.stride = 0x3fff; }));
    Fact("BufferSpecialization.is_formatted",
         Where<BufferSpecialization>([](auto& b) { b.is_formatted = 1; }));
    Fact("BufferSpecialization.swizzle_enable",
         Where<BufferSpecialization>([](auto& b) { b.swizzle_enable = 1; }));
    Fact("BufferSpecialization.data_format",
         Where<BufferSpecialization>([](auto& b) { b.data_format = 0x3f; }));
    Fact("BufferSpecialization.num_format",
         Where<BufferSpecialization>([](auto& b) { b.num_format = 0xf; }));
    Fact("BufferSpecialization.index_stride",
         Where<BufferSpecialization>([](auto& b) { b.index_stride = 3; }));
    Fact("BufferSpecialization.element_size",
         Where<BufferSpecialization>([](auto& b) { b.element_size = 3; }));
    Fact("BufferSpecialization.dst_select.offset", offsetof(BufferSpecialization, dst_select));
    Fact("BufferSpecialization.num_conversion.offset",
         offsetof(BufferSpecialization, num_conversion));
    Fact("ImageSpecialization.size", sizeof(ImageSpecialization));
    Fact("ImageSpecialization.is_integer.offset", offsetof(ImageSpecialization, is_integer));
    Fact("ImageSpecialization.dst_select.offset", offsetof(ImageSpecialization, dst_select));
    Fact("ImageSpecialization.num_conversion.offset",
         offsetof(ImageSpecialization, num_conversion));
    Fact("ImageSpecialization.num_bindings.offset", offsetof(ImageSpecialization, num_bindings));
    Fact("FMaskSpecialization.size", sizeof(FMaskSpecialization));
    Fact("SamplerSpecialization.size", sizeof(SamplerSpecialization));
    Fact("SamplerSpecialization.force_unnormalized",
         Where<SamplerSpecialization>([](auto& s) { s.force_unnormalized = 1; }));
    Fact("SamplerSpecialization.force_degamma",
         Where<SamplerSpecialization>([](auto& s) { s.force_degamma = 1; }));

    // -- a new element has no leftover bits (the lists are filled with emplace_back())
    Fact("fresh.SamplerSpecialization", Fresh<SamplerSpecialization>());
    Fact("fresh.SamplerSpecialization.in_vector",
         FreshInVector<SamplerSpecialization>([](auto&) {}));
    Fact("fresh.SamplerSpecialization.in_vector.unnormalized",
         FreshInVector<SamplerSpecialization>([](auto& s) { s.force_unnormalized = 1; }));
    Fact("fresh.SamplerSpecialization.in_vector.degamma",
         FreshInVector<SamplerSpecialization>([](auto& s) { s.force_degamma = 1; }));
    Fact("fresh.BufferSpecialization", Fresh<BufferSpecialization>());
    Fact("fresh.BufferSpecialization.in_vector",
         FreshInVector<BufferSpecialization>([](auto&) {}));
    Fact("fresh.VsAttribSpecialization", Fresh<VsAttribSpecialization>());
    Fact("fresh.VsAttribSpecialization.in_vector",
         FreshInVector<VsAttribSpecialization>([](auto&) {}));
    Fact("fresh.ImageSpecialization", Fresh<ImageSpecialization>());
    Fact("fresh.ImageSpecialization.in_vector", FreshInVector<ImageSpecialization>([](auto&) {}));
    Fact("fresh.FMaskSpecialization", Fresh<FMaskSpecialization>());
    Fact("fresh.FMaskSpecialization.in_vector", FreshInVector<FMaskSpecialization>([](auto&) {}));

    // -- the pipeline key, written and compared whole
    Fact("GraphicsPipelineKey.size", sizeof(GraphicsPipelineKey));
    Fact("GraphicsPipelineKey.vertex_buffer_formats.offset",
         offsetof(GraphicsPipelineKey, vertex_buffer_formats));
    Fact("GraphicsPipelineKey.patch_control_points.offset",
         offsetof(GraphicsPipelineKey, patch_control_points));
    Fact("GraphicsPipelineKey.num_color_attachments.offset",
         offsetof(GraphicsPipelineKey, num_color_attachments));
    Fact("GraphicsPipelineKey.color_buffers.offset", offsetof(GraphicsPipelineKey, color_buffers));
    Fact("GraphicsPipelineKey.blend_controls.offset",
         offsetof(GraphicsPipelineKey, blend_controls));
    Fact("GraphicsPipelineKey.write_masks.offset", offsetof(GraphicsPipelineKey, write_masks));
    Fact("GraphicsPipelineKey.cb_shader_mask.offset",
         offsetof(GraphicsPipelineKey, cb_shader_mask));
    Fact("GraphicsPipelineKey.logic_op.offset", offsetof(GraphicsPipelineKey, logic_op));
    Fact("GraphicsPipelineKey.num_samples.offset", offsetof(GraphicsPipelineKey, num_samples));
    Fact("GraphicsPipelineKey.depth_samples.offset", offsetof(GraphicsPipelineKey, depth_samples));
    Fact("GraphicsPipelineKey.color_samples.offset", offsetof(GraphicsPipelineKey, color_samples));
    Fact("GraphicsPipelineKey.mrt_mask.offset", offsetof(GraphicsPipelineKey, mrt_mask));
    Fact("GraphicsPipelineKey.motion_vectors.offset",
         offsetof(GraphicsPipelineKey, motion_vectors));
    const auto key_field = [](auto&& set) {
        GraphicsPipelineKey key;
        set(key);
        return NonZero(&key, sizeof(key));
    };
    Fact("GraphicsPipelineKey.new", key_field([](auto&) {}));
    Fact("GraphicsPipelineKey.z_format",
         key_field([](auto& k) { k.z_format = AmdGpu::DepthBuffer::ZFormat(3); }));
    Fact("GraphicsPipelineKey.stencil_format",
         key_field([](auto& k) { k.stencil_format = AmdGpu::DepthBuffer::StencilFormat(1); }));
    Fact("GraphicsPipelineKey.depth_clamp_enable",
         key_field([](auto& k) { k.depth_clamp_enable = 1; }));
    Fact("GraphicsPipelineKey.prim_type",
         key_field([](auto& k) { k.prim_type = AmdGpu::PrimitiveType(0x1f); }));
    Fact("GraphicsPipelineKey.polygon_mode",
         key_field([](auto& k) { k.polygon_mode = AmdGpu::PolygonMode(3); }));
    Fact("GraphicsPipelineKey.clip_space",
         key_field([](auto& k) { k.clip_space = AmdGpu::ClipSpace(1); }));
    Fact("GraphicsPipelineKey.provoking_vtx_last",
         key_field([](auto& k) { k.provoking_vtx_last = AmdGpu::ProvokingVtxLast(1); }));
    Fact("GraphicsPipelineKey.depth_clip_enable",
         key_field([](auto& k) { k.depth_clip_enable = 1; }));
    // A colour target written field by field into a new key, as RefreshGraphicsKey does.
    Fact("GraphicsPipelineKey.color_buffers[1]", key_field([](auto& k) {
             auto& c = k.color_buffers[1];
             c.data_format = AmdGpu::DataFormat(10);
             c.num_format = AmdGpu::NumberFormat(7);
             c.num_conversion = AmdGpu::NumberConversion(1);
             c.export_format = AmdGpu::ShaderExportFormat(5);
             c.swizzle = AmdGpu::IdentityMapping;
         }));
}

/// What the Windows build (clang, x86_64-w64-windows-gnu) prints: the layout the shipped list has.
constexpr std::pair<std::string_view, std::string_view> Expected[] = {
#include "key_layout_expected.inc"
};

/// The marker of a Linux cache: missing or of another layout means "from before", this build's
/// own means current.
int TestMarker() {
    namespace Layout = Vulkan::KeyLayout;
    std::error_code error;
    const auto folder = std::filesystem::temp_directory_path() /
                        ("owl-key-layout-test-" + std::to_string(std::size_t(&facts) & 0xffffff));
    std::filesystem::remove_all(folder, error);
    std::filesystem::create_directories(folder);
    int wrong = 0;
    const auto check = [&](bool ok, const char* what) {
        if (!ok) {
            ++wrong;
            std::printf("key layout: marker: %s\n", what);
        }
    };
    const auto write = [&](const char* text) {
        std::FILE* file = std::fopen((folder / Layout::MarkerName).string().c_str(), "wb");
        std::fputs(text, file);
        std::fclose(file);
    };
    check(!Layout::IsCurrent(folder), "a cache without the marker counts as current");
    check(!Layout::IsCurrent(folder / "missing"), "a missing folder counts as current");
    check(Layout::Mark(folder) && Layout::IsCurrent(folder), "a marked cache is not current");
    check(std::filesystem::file_size(folder / Layout::MarkerName) == 2, "the marker's size");
    for (const char* other : {"", "1", "1\n", "22\n", "2 \n", " 2", "x"}) {
        write(other);
        check(!Layout::IsCurrent(folder), "another layout's marker counts as current");
    }
    write("2\r\n"); // a marker that went through a text editor
    check(Layout::IsCurrent(folder), "the marker with a Windows line end");
    check(!Layout::Mark(folder / "missing"), "a marker written into a missing folder");
    std::filesystem::remove_all(folder, error);
#ifdef _WIN32
    check(!Layout::Checked(), "Windows caches are checked");
#else
    check(Layout::Checked(), "Linux caches are not checked");
#endif
    return wrong;
}

} // namespace

int main(int argc, char** argv) {
    Collect();
    if (argc > 1 && std::string_view{argv[1]} == "--print") {
        for (const auto& [name, value] : facts) {
            std::printf("    {\"%s\", \"%s\"},\n", name.c_str(), value.c_str());
        }
        return 0;
    }
    int wrong = TestMarker();
    const std::size_t expected = std::size(Expected);
    for (std::size_t i = 0; i < facts.size() || i < expected; ++i) {
        const std::string_view name =
            i < facts.size() ? facts[i].first : std::string_view{"(none)"};
        const std::string_view value = i < facts.size() ? facts[i].second : std::string_view{};
        const std::string_view want_name = i < expected ? Expected[i].first : "(none)";
        const std::string_view want = i < expected ? Expected[i].second : std::string_view{};
        if (name != want_name || value != want) {
            ++wrong;
            std::printf("key layout: %.*s = %.*s, but the shipped list's build has %.*s = %.*s\n",
                        int(name.size()), name.data(), int(value.size()), value.data(),
                        int(want_name.size()), want_name.data(), int(want.size()), want.data());
        }
    }
    if (wrong) {
        std::printf("key layout: %d of %zu facts differ: the shipped shader list and caches made "
                    "by another build would be misread\n",
                    wrong, facts.size());
        return 1;
    }
    std::printf("key layout: ok (%zu facts)\n", facts.size());
    return 0;
}
