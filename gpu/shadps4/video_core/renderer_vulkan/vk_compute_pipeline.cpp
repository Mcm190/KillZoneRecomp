// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <boost/container/small_vector.hpp>

#include "shader_recompiler/info.h"
#include "video_core/renderer_vulkan/vk_compute_pipeline.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_fallback.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"

namespace Vulkan {

ComputePipeline::ComputePipeline(const Instance& instance, Scheduler& scheduler,
                                 DescriptorHeap& desc_heap, const Shader::Profile& profile,
                                 vk::PipelineCache pipeline_cache, ComputePipelineKey compute_key_,
                                 const Shader::Info& info_, vk::ShaderModule module,
                                 SerializationSupport& sdata, bool preloading /*=false*/)
    : Pipeline{instance, scheduler, desc_heap, profile, pipeline_cache, true},
      compute_key{compute_key_} {
    auto& info = stages[int(Shader::SwStage::Compute)];
    info = &info_;
    const auto debug_str = GetDebugString();

    const vk::PipelineShaderStageRequiredSubgroupSizeCreateInfo subgroup_size_ci = {
        .requiredSubgroupSize = 64,
    };
    const vk::PipelineShaderStageCreateInfo shader_ci = {
        .pNext = instance.IsSubgroupSize64Supported() ? &subgroup_size_ci : nullptr,
        .stage = vk::ShaderStageFlagBits::eCompute,
        .module = module,
        .pName = "main",
    };

    u32 binding{};
    boost::container::small_vector<vk::DescriptorSetLayoutBinding, 32> bindings;
    for (const auto& buffer : info->buffers) {
        // During deserialization, we don't have access to the UD to fetch sharp data. To address
        // this properly we need to track shaprs or portion of them in `sdata`, but since we're
        // interested only in "is storage" flag (which is not even effective atm), we can take a
        // shortcut there.
        const auto sharp = preloading ? AmdGpu::Buffer{} : buffer.GetSharp(*info);
        bindings.push_back({
            .binding = binding++,
            .descriptorType = vk::DescriptorType::eStorageBuffer,
            .descriptorCount = 1,
            .stageFlags = vk::ShaderStageFlagBits::eCompute,
        });
    }
    for (const auto& image : info->images) {
        const u32 num_bindings = image.NumBindings(*info);
        bindings.push_back({
            .binding = binding,
            .descriptorType = image.is_written ? vk::DescriptorType::eStorageImage
                                               : vk::DescriptorType::eSampledImage,
            .descriptorCount = num_bindings,
            .stageFlags = vk::ShaderStageFlagBits::eCompute,
        });
        binding += num_bindings;
    }
    for (const auto& sampler : info->samplers) {
        bindings.push_back({
            .binding = binding++,
            .descriptorType = vk::DescriptorType::eSampler,
            .descriptorCount = 1,
            .stageFlags = vk::ShaderStageFlagBits::eCompute,
        });
    }

    const vk::PushConstantRange push_constants = {
        .stageFlags = vk::ShaderStageFlagBits::eCompute,
        .offset = 0,
        .size = sizeof(Shader::PushData),
    };

    uses_push_descriptors = binding < instance.MaxPushDescriptors();
    const auto flags = uses_push_descriptors
                           ? vk::DescriptorSetLayoutCreateFlagBits::ePushDescriptorKHR
                           : vk::DescriptorSetLayoutCreateFlagBits{};
    const vk::DescriptorSetLayoutCreateInfo desc_layout_ci = {
        .flags = flags,
        .bindingCount = static_cast<u32>(bindings.size()),
        .pBindings = bindings.data(),
    };
    const auto device = instance.GetDevice();
    auto [descriptor_set_result, descriptor_set] =
        device.createDescriptorSetLayoutUnique(desc_layout_ci);
    ASSERT_MSG(descriptor_set_result == vk::Result::eSuccess,
               "Failed to create compute descriptor set layout: {}",
               vk::to_string(descriptor_set_result));
    desc_layout = std::move(descriptor_set);

    const vk::DescriptorSetLayout set_layout = *desc_layout;
    const vk::PipelineLayoutCreateInfo layout_info = {
        .setLayoutCount = 1U,
        .pSetLayouts = &set_layout,
        .pushConstantRangeCount = 1U,
        .pPushConstantRanges = &push_constants,
    };
    auto [layout_result, layout] = instance.GetDevice().createPipelineLayoutUnique(layout_info);
    ASSERT_MSG(layout_result == vk::Result::eSuccess,
               "Failed to create compute pipeline layout: {}", vk::to_string(layout_result));
    pipeline_layout = std::move(layout);
    SetObjectName(device, *pipeline_layout, "Compute PipelineLayout {}", debug_str);

    const vk::ComputePipelineCreateInfo compute_pipeline_ci = {
        .stage = shader_ci,
        .layout = *pipeline_layout,
    };
    // gow3: with the driver's VkPipelineCache, then without it; a pipeline the driver makes in
    // neither way is skipped where it was asked for instead of stopping the game
    // (vk_pipeline_fallback.h).
    namespace Fallback = PipelineFallback;
    Fallback::NoteDriver(instance);
    // The hash the pipeline cache knows it by (its skipped pipelines, the fail test).
    const u64 key_hash = std::hash<ComputePipelineKey>{}(compute_key);
    const std::string name = fmt::format("{:#x}", key_hash);
    const std::function<std::string()> subject = [&] {
        return fmt::format("{:#x} ({}; shader {})", key_hash,
                           preloading ? "for the preload" : "for a dispatch", debug_str);
    };
    const Fallback::ScopedSubject fallback_subject{subject};
    const auto create = [&](vk::PipelineCache used_cache, Fallback::Variant variant) {
        const u32 attempts =
            Fallback::Attempts(variant, variant == Fallback::Variant::Cached,
                               Fallback::g_state.ManyRejected(), preloading,
                               Fallback::RefusedBefore(key_hash));
        const auto once = [&]() -> vk::ResultValue<vk::UniquePipeline> {
            if (Fallback::TestFails(variant, key_hash)) {
                // GOW3_PIPELINE_FAIL_TEST: the driver is not asked.
                return {vk::Result::eErrorInitializationFailed, vk::UniquePipeline{}};
            }
            return instance.GetDevice().createComputePipelineUnique(used_cache,
                                                                    compute_pipeline_ci);
        };
        auto result = once();
        for (u32 attempt = 1; RetryPipelineCreation(result.result, attempt, "compute",
                                                    Fallback::Name(variant), attempts);
             ++attempt) {
            result = once();
        }
        return result;
    };
    auto created = create(pipeline_cache, Fallback::Variant::Cached);
    if (created.result != vk::Result::eSuccess) {
        const auto cached_answer = created.result;
        created = create(nullptr, Fallback::Variant::Plain);
        if (created.result != vk::Result::eSuccess) {
            throw Fallback::Reject("compute", key_hash, vk::to_string(created.result),
                                   preloading);
        }
        Fallback::LogRebuilt("compute", name, Fallback::Variant::Cached,
                             vk::to_string(cached_answer), Fallback::Variant::Plain, false);
    }
    Fallback::NoteMade();
    pipeline = std::move(created.value);
    extern std::atomic<u64> g_gow3_driver_pipelines_created;
    g_gow3_driver_pipelines_created.fetch_add(1, std::memory_order_relaxed);
    SetObjectName(device, *pipeline, "Compute Pipeline {}", debug_str);
    RecordWaveSizes();
}

ComputePipeline::~ComputePipeline() = default;

} // namespace Vulkan
