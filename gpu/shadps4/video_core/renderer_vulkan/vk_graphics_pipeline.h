// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstddef>
#include <type_traits>

#include <boost/container/static_vector.hpp>
#include <xxhash.h>

#include "shader_recompiler/frontend/fetch_shader.h"
#include "video_core/amdgpu/regs_color.h"
#include "video_core/amdgpu/regs_depth.h"
#include "video_core/amdgpu/regs_primitive.h"
#include "video_core/renderer_vulkan/vk_pipeline_common.h"

namespace VideoCore {
class BufferCache;
class TextureCache;
} // namespace VideoCore

namespace Vulkan {

static constexpr u32 MaxShaderStages = static_cast<u32>(Shader::SwStage::NumLogicalStages);
static constexpr u32 MaxVertexBufferCount = 32;

class Instance;
class Scheduler;
class DescriptorHeap;

template <typename T>
using VertexInputs = boost::container::static_vector<T, MaxVertexBufferCount>;

struct GraphicsPipelineKey {
    std::array<size_t, MaxShaderStages> stage_hashes;
    std::array<vk::Format, MaxVertexBufferCount> vertex_buffer_formats;
    u32 patch_control_points;
    u32 num_color_attachments;
    std::array<Shader::PsColorBuffer, AmdGpu::NUM_COLOR_BUFFERS> color_buffers;
    std::array<AmdGpu::BlendControl, AmdGpu::NUM_COLOR_BUFFERS> blend_controls;
    std::array<vk::ColorComponentFlags, AmdGpu::NUM_COLOR_BUFFERS> write_masks;
    AmdGpu::ColorBufferMask cb_shader_mask;
    AmdGpu::ColorControl::LogicOp logic_op;
    u8 num_samples;
    u8 depth_samples;
    std::array<u8, AmdGpu::NUM_COLOR_BUFFERS> color_samples;
    u16 unused_after_samples; ///< gow3: always 0; was padding (see the checks below the struct)
    u32 mrt_mask;
    u32 motion_vectors = 0;
    struct {
        AmdGpu::DepthBuffer::ZFormat z_format : 2;
        AmdGpu::DepthBuffer::StencilFormat stencil_format : 1;
        u32 depth_clamp_enable : 1;
    };
    struct {
        AmdGpu::PrimitiveType prim_type : 5;
        AmdGpu::PolygonMode polygon_mode : 2;
        AmdGpu::ClipSpace clip_space : 1;
        AmdGpu::ProvokingVtxLast provoking_vtx_last : 1;
        u32 depth_clip_enable : 1;
    };
    u32 unused_tail; ///< gow3: always 0; was tail padding (see the checks below the struct)

    GraphicsPipelineKey() {
        std::memset(this, 0, sizeof(*this));
    }

    bool operator==(const GraphicsPipelineKey& key) const noexcept {
        return std::memcmp(this, &key, sizeof(key)) == 0;
    }

    void Serialize(Serialization::Archive& ar) const;
    bool Deserialize(Serialization::Archive& ar);
};

// gow3: the key is hashed (XXH3), compared (memcmp) and saved as raw memory, so it must not have
// padding bytes: a copy of a struct does not have to carry them. The key used to end in four
// bytes of tail padding, and clang copies such a struct without them (348 of 352 bytes; the
// Itanium ABI lets another object live in a class's tail padding). The shader preload copied
// each record's key into its build job that way, so the built pipeline was stored under a key
// whose last four bytes were whatever the stack held: the game's own key (zeroes there) did not
// find it and every preloaded pipeline was compiled again at its first draw (about 300 compile
// waits, 1.4 s, in the first frame of chapter 2), unless those stack bytes happened to be zero,
// which changed from build to build. The two gaps are named members now (always 0, as in every
// record saved so far: the size, the layout and the hashes are unchanged) and these checks keep
// the struct free of gaps.
#define GOW3_KEY_FOLLOWS(member, previous)                                                         \
    static_assert(offsetof(GraphicsPipelineKey, member) ==                                         \
                  offsetof(GraphicsPipelineKey, previous) + sizeof(GraphicsPipelineKey::previous))
static_assert(offsetof(GraphicsPipelineKey, stage_hashes) == 0);
GOW3_KEY_FOLLOWS(vertex_buffer_formats, stage_hashes);
GOW3_KEY_FOLLOWS(patch_control_points, vertex_buffer_formats);
GOW3_KEY_FOLLOWS(num_color_attachments, patch_control_points);
GOW3_KEY_FOLLOWS(color_buffers, num_color_attachments);
GOW3_KEY_FOLLOWS(blend_controls, color_buffers);
GOW3_KEY_FOLLOWS(write_masks, blend_controls);
GOW3_KEY_FOLLOWS(cb_shader_mask, write_masks);
GOW3_KEY_FOLLOWS(logic_op, cb_shader_mask);
GOW3_KEY_FOLLOWS(num_samples, logic_op);
GOW3_KEY_FOLLOWS(depth_samples, num_samples);
GOW3_KEY_FOLLOWS(color_samples, depth_samples);
GOW3_KEY_FOLLOWS(unused_after_samples, color_samples);
GOW3_KEY_FOLLOWS(mrt_mask, unused_after_samples);
GOW3_KEY_FOLLOWS(motion_vectors, mrt_mask);
#undef GOW3_KEY_FOLLOWS
// After motion_vectors: the two unnamed bit-field structs (one 32-bit word each), then the tail.
static_assert(offsetof(GraphicsPipelineKey, unused_tail) ==
              offsetof(GraphicsPipelineKey, motion_vectors) + 3 * sizeof(u32));
static_assert(sizeof(GraphicsPipelineKey) ==
              offsetof(GraphicsPipelineKey, unused_tail) + sizeof(u32));
// The size of the key in every saved record and in the shipped list (record version 5).
static_assert(sizeof(GraphicsPipelineKey) == 352);
static_assert(std::is_trivially_copyable_v<GraphicsPipelineKey>);

class GraphicsPipeline : public Pipeline {
public:
    struct SerializationSupport {
        VertexInputs<vk::VertexInputAttributeDescription> vertex_attributes{};
        VertexInputs<vk::VertexInputBindingDescription> vertex_bindings{};
        VertexInputs<vk::VertexInputBindingDivisorDescriptionEXT> divisors{};
        vk::PipelineMultisampleStateCreateInfo multisampling{};
        std::vector<u32> tcs{};
        std::vector<u32> tes{};
        std::vector<u32> fragment{};

        void Serialize(Serialization::Archive& ar) const;
        bool Deserialize(Serialization::Archive& ar);
    };

    GraphicsPipeline(const Instance& instance, Scheduler& scheduler, DescriptorHeap& desc_heap,
                     const Shader::Profile& profile, const GraphicsPipelineKey& key,
                     vk::PipelineCache pipeline_cache,
                     std::span<const Shader::Info*, MaxShaderStages> stages,
                     std::span<const Shader::RuntimeInfo, MaxShaderStages> runtime_infos,
                     std::optional<const Shader::Gcn::FetchShaderData> fetch_shader,
                     std::span<const vk::ShaderModule> modules, SerializationSupport& sdata,
                     bool preloading);
    ~GraphicsPipeline();

    // gow3: switch from compiler-owned snapshots to live stage data on publication.
    void PublishStages(std::span<const Shader::Info*, MaxShaderStages> infos) {
        std::ranges::copy(infos, stages.begin());
    }

    const std::optional<const Shader::Gcn::FetchShaderData>& GetFetchShader() const noexcept {
        return fetch_shader;
    }

    const GraphicsPipelineKey& GetGraphicsKey() const {
        return key;
    }

    /// gow3: second draw squaring a self-scaled MIN/MAX blend, or null (vk_blend_rewrite.h).
    vk::Pipeline SquarePassHandle() const noexcept {
        return *square_pipeline;
    }

    /// Gets the attributes and bindings for vertex inputs.
    template <typename Attribute, typename Binding>
    void GetVertexInputs(VertexInputs<Attribute>& attributes, VertexInputs<Binding>& bindings,
                         VertexInputs<vk::VertexInputBindingDivisorDescriptionEXT>& divisors,
                         VertexInputs<AmdGpu::Buffer>& guest_buffers, u32 step_rate_0,
                         u32 step_rate_1) const;

private:
    void BuildDescSetLayout(bool preloading);

private:
    GraphicsPipelineKey key;
    std::optional<const Shader::Gcn::FetchShaderData> fetch_shader{};
    vk::UniquePipeline square_pipeline;
};

struct ClipDistanceShaderKey {
    std::array<std::tuple<u8, u8>, 8> clip_locations;

    bool operator==(const ClipDistanceShaderKey& key) const noexcept {
        return std::memcmp(this, &key, sizeof(key)) == 0;
    }
};

} // namespace Vulkan

template <>
struct std::hash<Vulkan::GraphicsPipelineKey> {
    std::size_t operator()(const Vulkan::GraphicsPipelineKey& key) const noexcept {
        return XXH3_64bits(&key, sizeof(key));
    }
};

template <>
struct std::hash<Vulkan::ClipDistanceShaderKey> {
    std::size_t operator()(const Vulkan::ClipDistanceShaderKey& key) const noexcept {
        return XXH3_64bits(&key, sizeof(key));
    }
};
