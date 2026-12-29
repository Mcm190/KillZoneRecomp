// SPDX-License-Identifier: GPL-2.0-or-later
#include <cassert>
#include <cstdio>
#include <chrono>
#include <fstream>
#include <set>
#include <thread>
#include <xxhash.h>
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_fallback.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"
#include "video_core/renderer_vulkan/vk_warmup_memory.h"

// Match the library's Vulkan-Hpp dispatcher layout, then enable test assertions.
#undef NDEBUG
#include <cassert>

namespace {
unsigned compiled{}, restored{}, destroyed{}, released{};
bool reject_binary{}, reject_pipeline{}, fail_capture{}, fail_compile{};
VKAPI_ATTR VkResult VKAPI_CALL GetKey(VkDevice, const VkPipelineCreateInfoKHR* info,
                                      VkPipelineBinaryKeyKHR* key) {
    assert(info && info->pNext);
    key->keySize = 2;
    key->key[0] = 3;
    key->key[1] = 4;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL CreateBinaries(VkDevice, const VkPipelineBinaryCreateInfoKHR* info,
                                              const VkAllocationCallbacks*,
                                              VkPipelineBinaryHandlesInfoKHR* out) {
    if (info->pKeysAndDataInfo) {
        assert(!info->pipeline);
        assert(out->pipelineBinaryCount == 2);
        out->pPipelineBinaries[0] = reinterpret_cast<VkPipelineBinaryKHR>(uintptr_t{11});
        out->pPipelineBinaries[1] =
            reject_binary ? nullptr : reinterpret_cast<VkPipelineBinaryKHR>(uintptr_t{12});
        return reject_binary ? VK_ERROR_UNKNOWN : VK_SUCCESS;
    }
    assert(info->pipeline);
    if (fail_capture) {
        return VK_ERROR_UNKNOWN;
    }
    out->pipelineBinaryCount = 2;
    if (out->pPipelineBinaries) {
        out->pPipelineBinaries[0] = reinterpret_cast<VkPipelineBinaryKHR>(uintptr_t{11});
        out->pPipelineBinaries[1] = reinterpret_cast<VkPipelineBinaryKHR>(uintptr_t{12});
    }
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL DestroyBinary(VkDevice, VkPipelineBinaryKHR binary,
                                         const VkAllocationCallbacks*) {
    assert(binary);
    ++destroyed;
}
VKAPI_ATTR VkResult VKAPI_CALL GetData(VkDevice, const VkPipelineBinaryDataInfoKHR*,
                                       VkPipelineBinaryKeyKHR* key, size_t* size, void* data) {
    key->keySize = 1;
    key->key[0] = 5;
    *size = 2;
    if (data) {
        std::memcpy(data, "ab", 2);
    }
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL ReleaseData(VkDevice,
                                           const VkReleaseCapturedPipelineDataInfoKHR* info,
                                           const VkAllocationCallbacks*) {
    assert(info->pipeline);
    ++released;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL CreatePipeline(VkDevice, VkPipelineCache cache, uint32_t count,
                                              const VkGraphicsPipelineCreateInfo* info,
                                              const VkAllocationCallbacks*, VkPipeline* pipeline) {
    assert(count == 1);
    const auto* first = static_cast<const VkBaseInStructure*>(info->pNext);
    if (first && first->sType == VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR) {
        assert(!cache);
        const auto* binaries = reinterpret_cast<const VkPipelineBinaryInfoKHR*>(first);
        const auto* flags =
            static_cast<const VkPipelineCreateFlags2CreateInfoKHR*>(binaries->pNext);
        assert(binaries->binaryCount == 2 &&
               !(flags->flags & VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR));
        ++restored;
        if (reject_pipeline) {
            return VK_ERROR_UNKNOWN;
        }
    } else {
        ++compiled;
        if (first && first->sType == VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR) {
            assert(!cache);
            const auto* flags = reinterpret_cast<const VkPipelineCreateFlags2CreateInfoKHR*>(first);
            assert(flags->flags & VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR);
            if (fail_compile) {
                return VK_ERROR_UNKNOWN;
            }
        }
    }
    *pipeline = reinterpret_cast<VkPipeline>(uintptr_t{21});
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL DestroyPipeline(VkDevice, VkPipeline, const VkAllocationCallbacks*) {}

void TestDriverFallback(const std::filesystem::path& root) {
    // No wait between the attempts (the waits are RetryPipelineCreation's own business).
    Vulkan::PipelineFallback::g_retry_delay_ms = 0;
    auto& dispatch = VULKAN_HPP_DEFAULT_DISPATCHER;
    const auto original = dispatch;
    dispatch.vkGetPipelineKeyKHR = GetKey;
    dispatch.vkCreatePipelineBinariesKHR = CreateBinaries;
    dispatch.vkDestroyPipelineBinaryKHR = DestroyBinary;
    dispatch.vkGetPipelineBinaryDataKHR = GetData;
    dispatch.vkReleaseCapturedPipelineDataKHR = ReleaseData;
    dispatch.vkCreateGraphicsPipelines = CreatePipeline;
    dispatch.vkDestroyPipeline = DestroyPipeline;
    const vk::Device device{reinterpret_cast<VkDevice>(uintptr_t{1})};
    const vk::PipelineCache cache{reinterpret_cast<VkPipelineCache>(uintptr_t{2})};
    const vk::GraphicsPipelineCreateInfo info{};
    const Vulkan::GraphicsPipelineKey key;
    const vk::PipelineBinaryKeyKHR global{.keySize = 2, .key = std::array<u8, 32>{1, 2}};
    const auto create = [&] {
        auto result = Vulkan::CreateCachedGraphicsPipeline(device, cache, info, key, global, root);
        assert(result.result == vk::Result::eSuccess && result.value);
    };
    const auto legacy = root / "legacy";
    assert(Vulkan::PipelineBinaryCache::Save(
        legacy / "000000000000002a_0304.bin",
        Vulkan::PipelineBinaryCache::Encode({1, 2}, {3, 4}, 42,
                                            {{{5}, {6, 7}}, {{8}, {9, 10}}})));
    {
        auto result = Vulkan::CreateCachedGraphicsPipeline(device, cache, info, key, global,
                                                           legacy);
        assert(result.result == vk::Result::eSuccess);
    }
    assert(compiled == 0 && restored == 1 && destroyed == 2);
    assert(Vulkan::PipelineBinaryCache::Load(legacy / "0304.bin", {1, 2}, {3, 4}, 0));
    restored = destroyed = 0;
    create();
    assert(compiled == 1 && restored == 0 && destroyed == 2 && released == 1);
    create();
    assert(compiled == 1 && restored == 1 && destroyed == 4 && released == 1);
    // The exact driver key must survive changes to the emulator's graphics key.
    auto other_key = key;
    other_key.stage_hashes[0] = 123;
    {
        auto result = Vulkan::CreateCachedGraphicsPipeline(device, cache, info, other_key, global,
                                                           root);
        assert(result.result == vk::Result::eSuccess);
    }
    assert(compiled == 1 && restored == 2);
    restored = 1;
    destroyed -= 2;
    reject_binary = true;
    create();
    assert(compiled == 2 && restored == 1 && destroyed == 7 && released == 2);
    reject_binary = false;
    reject_pipeline = true;
    create();
    // The driver's unknown error is retried once (PipelineFallback::Attempts: a restore
    // compiles nothing, so two attempts) before the pipeline is compiled again.
    assert(compiled == 3 && restored == 3 && destroyed == 11 && released == 3);
    reject_pipeline = false;
    const auto file = std::filesystem::directory_entry(root / "0304.bin");
    {
        std::ofstream corrupt(file.path(), std::ios::binary);
        corrupt << "broken";
    }
    fail_capture = true;
    create();
    assert(compiled == 4 && released == 4 && destroyed == 11);
    fail_capture = false;
    fail_compile = true;
    create();
    assert(compiled == 10 && released == 4); // five attempts with capture, then one without
    fail_compile = false;
    {
        auto result = Vulkan::CreateCachedGraphicsPipeline(device, cache, info, key, {}, root);
        assert(result.result == vk::Result::eSuccess);
    }
    assert(compiled == 11 && released == 4);
    // A path below a file cannot be written, but pipeline creation must still succeed.
    {
        auto result = Vulkan::CreateCachedGraphicsPipeline(device, cache, info, key, global,
                                                           file.path() / "blocked");
        assert(result.result == vk::Result::eSuccess);
    }
    assert(compiled == 12 && released == 5 && destroyed == 13);
    dispatch = original;
}

void TestRealDriver(const std::filesystem::path& directory) {
    Vulkan::Instance instance(0, false);
    static vk::detail::DynamicLoader loader;
    VULKAN_HPP_DEFAULT_DISPATCHER.init(
        loader.getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr"));
    VULKAN_HPP_DEFAULT_DISPATCHER.init(instance.GetInstance());
    VULKAN_HPP_DEFAULT_DISPATCHER.init(instance.GetDevice());
    const auto device = instance.GetDevice();
    const auto& global = instance.GetPipelineBinaryGlobalKey();
    assert(global.keySize && "VK_KHR_pipeline_binary must be enabled for this smoke test");
    // GLSL 450: void main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); }
    const u32 code[]{
        0x7230203, 0x10000,    0x8000b,    0x15,       0x0,        0x20011,    0x1,
        0x6000b,   0x1,        0x4c534c47, 0x6474732e, 0x3035342e, 0x0,        0x3000e,
        0x0,       0x1,        0x6000f,    0x0,        0x4,        0x6e69616d, 0x0,
        0xd,       0x30003,    0x2,        0x1c2,      0x40005,    0x4,        0x6e69616d,
        0x0,       0x60005,    0xb,        0x505f6c67, 0x65567265, 0x78657472, 0x0,
        0x60006,   0xb,        0x0,        0x505f6c67, 0x7469736f, 0x6e6f69,   0x70006,
        0xb,       0x1,        0x505f6c67, 0x746e696f, 0x657a6953, 0x0,        0x70006,
        0xb,       0x2,        0x435f6c67, 0x4470696c, 0x61747369, 0x65636e,   0x70006,
        0xb,       0x3,        0x435f6c67, 0x446c6c75, 0x61747369, 0x65636e,   0x30005,
        0xd,       0x0,        0x30047,    0xb,        0x2,        0x50048,    0xb,
        0x0,       0xb,        0x0,        0x50048,    0xb,        0x1,        0xb,
        0x1,       0x50048,    0xb,        0x2,        0xb,        0x3,        0x50048,
        0xb,       0x3,        0xb,        0x4,        0x20013,    0x2,        0x30021,
        0x3,       0x2,        0x30016,    0x6,        0x20,       0x40017,    0x7,
        0x6,       0x4,        0x40015,    0x8,        0x20,       0x0,        0x4002b,
        0x8,       0x9,        0x1,        0x4001c,    0xa,        0x6,        0x9,
        0x6001e,   0xb,        0x7,        0x6,        0xa,        0xa,        0x40020,
        0xc,       0x3,        0xb,        0x4003b,    0xc,        0xd,        0x3,
        0x40015,   0xe,        0x20,       0x1,        0x4002b,    0xe,        0xf,
        0x0,       0x4002b,    0x6,        0x10,       0x0,        0x4002b,    0x6,
        0x11,      0x3f800000, 0x7002c,    0x7,        0x12,       0x10,       0x10,
        0x10,      0x11,       0x40020,    0x13,       0x3,        0x7,        0x50036,
        0x2,       0x4,        0x0,        0x3,        0x200f8,    0x5,        0x50041,
        0x13,      0x14,       0xd,        0xf,        0x3003e,    0x14,       0x12,
        0x100fd,   0x10038};
    auto shader = device.createShaderModuleUnique({.codeSize = sizeof(code), .pCode = code});
    assert(shader.result == vk::Result::eSuccess);
    auto layout = device.createPipelineLayoutUnique({});
    assert(layout.result == vk::Result::eSuccess);
    const vk::PipelineShaderStageCreateInfo stage{
        .stage = vk::ShaderStageFlagBits::eVertex, .module = *shader.value, .pName = "main"};
    const vk::PipelineVertexInputStateCreateInfo vertex{};
    vk::PipelineInputAssemblyStateCreateInfo assembly{.topology =
                                                          vk::PrimitiveTopology::eTriangleList};
    const vk::Viewport viewport{0, 0, 1, 1, 0, 1};
    const vk::Rect2D scissor{{0, 0}, {1, 1}};
    const vk::PipelineViewportStateCreateInfo viewport_info{
        .viewportCount = 1, .pViewports = &viewport, .scissorCount = 1, .pScissors = &scissor};
    const vk::PipelineRasterizationStateCreateInfo raster{
        .rasterizerDiscardEnable = true, .polygonMode = vk::PolygonMode::eFill, .lineWidth = 1};
    const vk::PipelineMultisampleStateCreateInfo samples{.rasterizationSamples =
                                                             vk::SampleCountFlagBits::e1};
    const vk::PipelineRenderingCreateInfo rendering{};
    const vk::GraphicsPipelineCreateInfo info{.pNext = &rendering,
                                              .stageCount = 1,
                                              .pStages = &stage,
                                              .pVertexInputState = &vertex,
                                              .pInputAssemblyState = &assembly,
                                              .pViewportState = &viewport_info,
                                              .pRasterizationState = &raster,
                                              .pMultisampleState = &samples,
                                              .layout = *layout.value};
    const Vulkan::GraphicsPipelineKey key;
    for (int variant = 0; variant < 2; ++variant) {
        assembly.topology =
            variant ? vk::PrimitiveTopology::eLineList : vk::PrimitiveTopology::eTriangleList;
        for (int run = 0; run < 2; ++run) {
            const auto started = std::chrono::steady_clock::now();
            auto pipeline =
                Vulkan::CreateCachedGraphicsPipeline(device, {}, info, key, global, directory);
            assert(pipeline.result == vk::Result::eSuccess && pipeline.value);
            std::printf("Real driver: variant %d run %d %.3f ms\n", variant, run,
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() -
                                                                  started)
                            .count());
        }
    }
    unsigned files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        files += entry.path().extension() == ".bin";
    }
    assert(files == 2);
    Vulkan::ReportPipelineBinaryCache();
}

// ---- Shared binaries: a driver whose pipelines each hold two binaries of their own and one large
// binary that is the same for all of them (NVIDIA's dictionary). ----
namespace Shared {
constexpr size_t LargeSize = 300 * 1024;
u8 pipeline_id = 1;
unsigned made_small{}, made_large{}, destroyed_small{}, destroyed_large{}, compiled{}, restored{};
unsigned plain{};         ///< made from its shaders with nothing captured
unsigned plain_sleep_ms{}; ///< how long such a creation takes (a driver cache that misses)
uintptr_t next_handle = 100;
std::set<uintptr_t> large_handles;
uintptr_t restored_large{};
std::vector<u8> LargeBytes() {
    std::vector<u8> bytes(LargeSize);
    for (size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = u8(i * 7 + (i >> 8));
    }
    return bytes;
}
VKAPI_ATTR VkResult VKAPI_CALL GetKey(VkDevice, const VkPipelineCreateInfoKHR*,
                                      VkPipelineBinaryKeyKHR* key) {
    key->keySize = 2;
    key->key[0] = 0x10;
    key->key[1] = pipeline_id;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL CreateBinaries(VkDevice, const VkPipelineBinaryCreateInfoKHR* info,
                                              const VkAllocationCallbacks*,
                                              VkPipelineBinaryHandlesInfoKHR* out) {
    if (info->pKeysAndDataInfo) {
        const auto& stored = *info->pKeysAndDataInfo;
        assert(out->pipelineBinaryCount == stored.binaryCount);
        for (u32 i = 0; i < stored.binaryCount; ++i) {
            if (stored.pPipelineBinaryData[i].dataSize >= LargeSize) {
                // The large binary is never made together with a pipeline's own.
                assert(stored.binaryCount == 1 && stored.pPipelineBinaryKeys[i].key[0] == 0x99);
                ++made_large;
                large_handles.insert(next_handle);
            } else {
                ++made_small;
            }
            out->pPipelineBinaries[i] = reinterpret_cast<VkPipelineBinaryKHR>(next_handle++);
        }
        return VK_SUCCESS;
    }
    assert(info->pipeline);
    out->pipelineBinaryCount = 3;
    if (out->pPipelineBinaries) {
        for (uintptr_t i = 0; i < 3; ++i) {
            out->pPipelineBinaries[i] = reinterpret_cast<VkPipelineBinaryKHR>(i + 1);
        }
    }
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL DestroyBinary(VkDevice, VkPipelineBinaryKHR binary,
                                         const VkAllocationCallbacks*) {
    const auto handle = reinterpret_cast<uintptr_t>(binary);
    if (handle >= 100) {
        ++(large_handles.contains(handle) ? destroyed_large : destroyed_small);
    }
}
// The captured binaries of a compiled pipeline: its own (1 and 3) and the large one (2).
VKAPI_ATTR VkResult VKAPI_CALL GetData(VkDevice, const VkPipelineBinaryDataInfoKHR* info,
                                       VkPipelineBinaryKeyKHR* key, size_t* size, void* data) {
    const auto which = reinterpret_cast<uintptr_t>(info->pipelineBinary);
    std::vector<u8> bytes;
    if (which == 2) {
        key->keySize = 1;
        key->key[0] = 0x99;
        bytes = LargeBytes();
    } else {
        key->keySize = 3;
        key->key[0] = 0x20;
        key->key[1] = pipeline_id;
        key->key[2] = u8(which);
        bytes.assign(16 + which, pipeline_id);
    }
    if (data) {
        assert(*size >= bytes.size());
        std::memcpy(data, bytes.data(), bytes.size());
    }
    *size = bytes.size();
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL ReleaseData(VkDevice, const VkReleaseCapturedPipelineDataInfoKHR*,
                                           const VkAllocationCallbacks*) {
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL CreatePipeline(VkDevice, VkPipelineCache, uint32_t,
                                              const VkGraphicsPipelineCreateInfo* info,
                                              const VkAllocationCallbacks*, VkPipeline* pipeline) {
    const auto* first = static_cast<const VkBaseInStructure*>(info->pNext);
    if (first && first->sType == VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR) {
        const auto* binaries = reinterpret_cast<const VkPipelineBinaryInfoKHR*>(first);
        // In the file's order: own, large, own.
        assert(binaries->binaryCount == 3);
        const auto large = reinterpret_cast<uintptr_t>(binaries->pPipelineBinaries[1]);
        assert(large_handles.contains(large));
        assert(!large_handles.contains(reinterpret_cast<uintptr_t>(binaries->pPipelineBinaries[0])));
        assert(!large_handles.contains(reinterpret_cast<uintptr_t>(binaries->pPipelineBinaries[2])));
        restored_large = large;
        ++restored;
    } else if (first && first->sType == VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO) {
        ++compiled; // with its data captured for the binary file
    } else {
        ++plain;
        if (plain_sleep_ms) {
            std::this_thread::sleep_for(std::chrono::milliseconds(plain_sleep_ms));
        }
    }
    *pipeline = reinterpret_cast<VkPipeline>(uintptr_t{21});
    return VK_SUCCESS;
}
} // namespace Shared

void TestSharedBinaries(const std::filesystem::path& root) {
    using namespace Vulkan::PipelineBinaryCache;
    auto& dispatch = VULKAN_HPP_DEFAULT_DISPATCHER;
    const auto original = dispatch;
    dispatch.vkGetPipelineKeyKHR = Shared::GetKey;
    dispatch.vkCreatePipelineBinariesKHR = Shared::CreateBinaries;
    dispatch.vkDestroyPipelineBinaryKHR = Shared::DestroyBinary;
    dispatch.vkGetPipelineBinaryDataKHR = Shared::GetData;
    dispatch.vkReleaseCapturedPipelineDataKHR = Shared::ReleaseData;
    dispatch.vkCreateGraphicsPipelines = Shared::CreatePipeline;
    dispatch.vkDestroyPipeline = DestroyPipeline;
    ForgetShared();
    const vk::Device device{reinterpret_cast<VkDevice>(uintptr_t{1})};
    const vk::GraphicsPipelineCreateInfo info{};
    const Vulkan::GraphicsPipelineKey key;
    const vk::PipelineBinaryKeyKHR global{.keySize = 2, .key = std::array<u8, 32>{1, 2}};
    const Key global_key{1, 2}, large_key{0x99};
    const auto create = [&](u8 id) {
        Shared::pipeline_id = id;
        auto result = Vulkan::CreateCachedGraphicsPipeline(device, {}, info, key, global, root);
        assert(result.result == vk::Result::eSuccess && result.value);
    };
    const auto file = [&](u8 id) { return root / fmt::format("10{:02x}.bin", id); };
    const auto is_reference = [&](u8 id) {
        const auto binaries = Load(file(id), global_key, Key{0x10, id}, 0);
        assert(binaries && binaries->size() == 3);
        assert(!(*binaries)[0].Shared() && !(*binaries)[2].Shared());
        if ((*binaries)[1].Shared()) {
            assert((*binaries)[1].data.empty() && (*binaries)[1].shared_size == Shared::LargeSize);
            assert(std::filesystem::file_size(file(id)) < 1024);
            return true;
        }
        assert((*binaries)[1].data == Shared::LargeBytes());
        return false;
    };
    const auto shared_file = SharedFile(root, large_key);
    assert(shared_file.filename() == "99.shared");

    // Cold: the first pipeline keeps the large binary's bytes, the second one makes it a shared
    // file, and from then on a pipeline's file has a reference.
    create(1);
    assert(Shared::compiled == 1 && !is_reference(1) && !std::filesystem::exists(shared_file));
    create(2);
    assert(Shared::compiled == 2 && is_reference(2));
    assert(LoadShared(shared_file, global_key, large_key) == Shared::LargeBytes());
    create(3);
    assert(Shared::compiled == 3 && is_reference(3) && Shared::restored == 0);
    assert(Shared::made_large == 0);

    // Warm: one handle of the large binary for every pipeline, made once, never destroyed; a
    // pipeline's own binaries are made and destroyed with each restore, as before.
    create(2);
    assert(Shared::restored == 1 && Shared::made_large == 1 && Shared::made_small == 2);
    const auto handle = Shared::restored_large;
    create(3);
    assert(Shared::restored == 2 && Shared::made_large == 1 && Shared::restored_large == handle);
    assert(Shared::destroyed_small == 4 && Shared::destroyed_large == 0);
    // The first pipeline's file still has the bytes (an older cache is all like that): it is
    // restored from the same handle and written again as a reference.
    create(1);
    assert(Shared::restored == 3 && Shared::made_large == 1 && Shared::restored_large == handle);
    assert(is_reference(1) && Shared::compiled == 3);
    create(1);
    assert(Shared::restored == 4 && Shared::made_large == 1 && Shared::compiled == 3);

    // Another start, with the shared file damaged: a pipeline whose file is a reference is
    // compiled again and the shared file comes back with the second one.
    ForgetShared();
    {
        std::ofstream damaged(shared_file, std::ios::binary | std::ios::trunc);
        damaged << "broken";
    }
    create(2);
    assert(Shared::compiled == 4 && Shared::restored == 4 && !is_reference(2));
    create(3);
    assert(Shared::compiled == 5 && Shared::restored == 4 && is_reference(3));
    assert(LoadShared(shared_file, global_key, large_key) == Shared::LargeBytes());
    create(1);
    assert(Shared::compiled == 5 && Shared::restored == 5 && Shared::made_large == 2);
    create(2); // its own bytes again: restored from the shared handle, rewritten as a reference
    assert(Shared::compiled == 5 && Shared::restored == 6 && Shared::made_large == 2);
    assert(is_reference(2) && Shared::destroyed_large == 0);

    // Another start with a good cache: the shared file is read for the first pipeline only.
    ForgetShared();
    std::filesystem::remove(file(3));
    create(1);
    create(2);
    assert(Shared::restored == 8 && Shared::made_large == 3 && Shared::compiled == 5);
    create(3); // its file is gone: compiled, and stored as a reference at once (the file is good)
    assert(Shared::compiled == 6 && is_reference(3));

    // gow3 (RAM5): a write that was killed. Save writes a sibling and renames it into place, so a
    // kill leaves that sibling (whole or cut) and no shared file, or the shared file as it was.
    // The sibling is never read. A shared file that is cut all the same (a disk that lost its
    // end, or kept its length and lost the bytes) is not used at any length: the pipeline that
    // refers to it is compiled again, and the file is written again with the next one.
    {
        const auto whole = EncodeShared(global_key, large_key, Shared::LargeBytes());
        const auto write = [](const std::filesystem::path& to, std::span<const u8> bytes) {
            std::ofstream out(to, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        };
        const auto again = [&] {
            // Pipelines 2 and 3 have references. A new start: 2 is compiled and keeps the bytes (it
            // is the only holder yet), 3 is compiled and brings the shared file back, 2 is then
            // restored from its own bytes and becomes a reference again.
            ForgetShared();
            const auto compiled = Shared::compiled, restored = Shared::restored;
            create(2);
            assert(Shared::compiled == compiled + 1 && Shared::restored == restored);
            assert(!is_reference(2));
            create(3);
            assert(Shared::compiled == compiled + 2 && Shared::restored == restored);
            assert(is_reference(3));
            assert(LoadShared(shared_file, global_key, large_key) == Shared::LargeBytes());
            create(2);
            assert(Shared::compiled == compiled + 2 && Shared::restored == restored + 1);
            assert(is_reference(2));
        };
        {
            std::ifstream in(shared_file, std::ios::binary);
            const std::vector<u8> on_disk{std::istreambuf_iterator<char>(in), {}};
            assert(on_disk == whole); // what Save left is the encoding, nothing more
        }
        // Killed before the rename: the sibling alone, whole and then cut in half.
        const std::filesystem::path sibling = shared_file.string() + ".123456.0.tmp";
        for (const size_t length : {whole.size(), whole.size() / 2}) {
            std::filesystem::remove(shared_file);
            write(sibling, std::span(whole).first(length));
            assert(!LoadShared(shared_file, global_key, large_key));
            again();
            assert(std::filesystem::file_size(sibling) == length); // left alone
        }
        std::filesystem::remove(sibling);
        // The shared file itself, cut at several lengths.
        for (const size_t length :
             {size_t{0}, size_t{1}, size_t{8}, whole.size() / 2, whole.size() - 8, whole.size() - 1}) {
            write(shared_file, std::span(whole).first(length));
            assert(!LoadShared(shared_file, global_key, large_key));
            again();
        }
        // Its whole length, the second half zeros (written, never flushed), and bytes after its end.
        auto zeros = whole;
        std::fill(zeros.begin() + zeros.size() / 2, zeros.end(), u8{0});
        write(shared_file, zeros);
        assert(!LoadShared(shared_file, global_key, large_key));
        again();
        auto longer = whole;
        longer.insert(longer.end(), 16, u8{0});
        write(shared_file, longer);
        assert(!LoadShared(shared_file, global_key, large_key));
        again();
        assert(is_reference(1) && Shared::plain == 0);
    }

    // A shared file of another driver version (global key) or binary is not taken.
    assert(!LoadShared(shared_file, Key{9, 9}, large_key));
    assert(!LoadShared(shared_file, global_key, Key{0x98}));
    assert(Shared::plain == 0); // nothing here was made without capture or binaries

    // gow3 (RAM5): a pipeline the preload keeps alive (Purpose::Keep) is made from its shaders
    // when it has a file: nothing captured, nothing restored, the file left as it is.
    ForgetShared();
    const auto compiled = Shared::compiled, restored = Shared::restored;
    const auto made_large = Shared::made_large;
    {
        const ScopedPurpose keep{Purpose::Keep};
        const auto written = std::filesystem::last_write_time(file(1));
        create(1);
        assert(Shared::plain == 1 && Shared::compiled == compiled && Shared::restored == restored);
        assert(std::filesystem::last_write_time(file(1)) == written && is_reference(1));
        // Without a file it is compiled with its data captured, and the file is written.
        create(4);
        assert(Shared::compiled == compiled + 1 && Shared::plain == 1 && is_reference(4));
        {
            // The game needs one now, inside the preload's scope: restored, the fastest way.
            const ScopedPurpose game{Purpose::Game};
            create(2);
            assert(Shared::restored == restored + 1 && Shared::made_large == made_large + 1);
        }
        create(2);
        assert(Shared::plain == 2 && Shared::restored == restored + 1);
        // The driver's own cache does not have them (each takes long): after two batches of them
        // in a row (FromShadersSlowWindows) the rest is restored from the binaries.
        Shared::plain_sleep_ms = 16;
        for (u64 i = 2; i < FromShadersSamples; ++i) {
            create(u8(1 + i % 4));
        }
        assert(Shared::plain == FromShadersSamples && Shared::restored == restored + 1);
        for (u64 i = 0; i < FromShadersSamples; ++i) {
            create(u8(1 + i % 4)); // one slow batch is not enough: still from their shaders
        }
        assert(Shared::plain == 2 * FromShadersSamples && Shared::restored == restored + 1);
        create(3);
        assert(Shared::plain == 2 * FromShadersSamples && Shared::restored == restored + 2);
        Shared::plain_sleep_ms = 0;
        create(1);
        assert(Shared::plain == 2 * FromShadersSamples && Shared::restored == restored + 3);
    }
    create(1); // outside the preload: restored, as before
    assert(Shared::restored == restored + 4 && Shared::plain == 2 * FromShadersSamples);
    // Another start: the driver's cache gets its chance again. One slow batch followed by a fast one
    // switches nothing (FromShadersSlowWindows); a fast batch changes nothing.
    ForgetShared();
    {
        const ScopedPurpose keep{Purpose::Keep};
        Shared::plain_sleep_ms = 16;
        for (u64 i = 0; i < FromShadersSamples; ++i) {
            create(u8(1 + i % 4));
        }
        Shared::plain_sleep_ms = 0;
        for (u64 i = 0; i < FromShadersSamples + 3; ++i) {
            create(u8(1 + i % 4));
        }
        assert(Shared::plain == 4 * FromShadersSamples + 3 && Shared::restored == restored + 4);
    }
    // The preload has shown that the driver's cache has the pipelines (a full batch, not slow):
    // the game's own are made from their shaders too now, until one of them takes long.
    {
        const auto plain = Shared::plain, restored_now = Shared::restored;
        create(1);
        create(2);
        assert(Shared::plain == plain + 2 && Shared::restored == restored_now);
        Shared::plain_sleep_ms = 130; // the driver's cache does not have this one
        create(3);
        Shared::plain_sleep_ms = 0;
        assert(Shared::plain == plain + 3 && Shared::restored == restored_now);
        create(1); // the rest of the session: restored, as before
        create(2);
        assert(Shared::plain == plain + 3 && Shared::restored == restored_now + 2);
        {
            const ScopedPurpose keep{Purpose::Keep}; // the preload's own are not changed by that
            create(1);
            assert(Shared::plain == plain + 4 && Shared::restored == restored_now + 2);
        }
    }
    // A pipeline the preload does not keep (Purpose::Fill) is not made when its binaries are on
    // disk: success without a pipeline and without a call into the driver but for its key.
    {
        const auto plain = Shared::plain, compiled_now = Shared::compiled;
        const auto restored_now = Shared::restored, made_small = Shared::made_small;
        const ScopedPurpose fill{Purpose::Fill};
        Shared::pipeline_id = 2;
        auto none = Vulkan::CreateCachedGraphicsPipeline(device, {}, info, key, global, root);
        assert(none.result == vk::Result::eSuccess && !none.value);
        assert(Shared::plain == plain && Shared::compiled == compiled_now &&
               Shared::restored == restored_now && Shared::made_small == made_small);
        assert(NotMadeOnDisk() == 1);
        // Without a file it is compiled and its binaries are written: that is what Fill is for.
        create(5);
        assert(Shared::compiled == compiled_now + 1 && is_reference(5) && NotMadeOnDisk() == 1);
        Shared::pipeline_id = 5;
        none = Vulkan::CreateCachedGraphicsPipeline(device, {}, info, key, global, root);
        assert(none.result == vk::Result::eSuccess && !none.value && NotMadeOnDisk() == 2);
    }
    // A file of an older cache (the large binary's bytes in every file) is written again as a
    // reference by a pipeline that is not restored from it: kept (made from its shaders) or not
    // made at all. Nothing is restored for that.
    {
        const auto make_old = [&](u8 id) {
            auto old = Load(file(id), global_key, Key{0x10, id}, 0);
            assert(old && (*old)[1].Shared());
            (*old)[1].data = Shared::LargeBytes();
            (*old)[1].shared_size = (*old)[1].shared_hash = 0;
            assert(Save(file(id), Encode(global_key, Key{0x10, id}, 0, *old)) && !is_reference(id));
        };
        const auto restored_now = Shared::restored, compiled_now = Shared::compiled;
        const auto plain = Shared::plain;
        make_old(4);
        make_old(5);
        {
            const ScopedPurpose keep{Purpose::Keep};
            create(4);
        }
        assert(is_reference(4) && Shared::plain == plain + 1);
        {
            const ScopedPurpose fill{Purpose::Fill};
            Shared::pipeline_id = 5;
            const auto none =
                Vulkan::CreateCachedGraphicsPipeline(device, {}, info, key, global, root);
            assert(none.result == vk::Result::eSuccess && !none.value);
        }
        assert(is_reference(5) && Shared::plain == plain + 1);
        assert(Shared::restored == restored_now && Shared::compiled == compiled_now);
        assert(LoadShared(shared_file, global_key, large_key) == Shared::LargeBytes());
    }
    // gow3 (RAM5): the small warm-up builds most pipelines for the disk only, so no batch of kept
    // ones has judged the driver's own cache. With commit that short (SetTightCommit) the game's
    // pipelines that have a file are made from their shaders all the same where this driver's
    // binaries carry the big shared one (a ".shared" file in the folder); a slow one ends it.
    ForgetShared();
    {
        const auto plain = Shared::plain, restored_now = Shared::restored;
        {
            const ScopedPurpose game{Purpose::Game};
            assert(!OnDisk()); // nothing made yet in this scope
            create(1);         // commit is not short: restored, as before
            assert(Shared::plain == plain && Shared::restored == restored_now + 1 && OnDisk());
        }
        ForgetShared();
        SetTightCommit(true);
        assert(std::filesystem::exists(shared_file));
        {
            const ScopedPurpose game{Purpose::Game};
            create(1);
            assert(OnDisk()); // its file is there
        }
        create(2);
        assert(Shared::plain == plain + 2 && Shared::restored == restored_now + 1);
        Shared::plain_sleep_ms = 30; // one hiccup among hits does not end it (GameFromShadersNote)
        create(3);
        Shared::plain_sleep_ms = 0;
        create(2);
        assert(Shared::plain == plain + 4 && Shared::restored == restored_now + 1);
        Shared::plain_sleep_ms = 130; // the driver's cache does not have this one
        create(3);
        Shared::plain_sleep_ms = 0;
        create(1); // the rest of the session: restored
        assert(Shared::plain == plain + 5 && Shared::restored == restored_now + 2);
        // What the preload builds for the disk only says where it is: found there, or written.
        {
            const ScopedPurpose fill{Purpose::Fill};
            assert(!OnDisk());
            Shared::pipeline_id = 2;
            const auto none =
                Vulkan::CreateCachedGraphicsPipeline(device, {}, info, key, global, root);
            assert(none.result == vk::Result::eSuccess && !none.value && OnDisk());
        }
        {
            const ScopedPurpose fill{Purpose::Fill};
            create(6); // no file yet: compiled, written
            assert(OnDisk() && is_reference(6));
        }
        // ForgetShared ends the short-commit rule too (another start): restored again.
        ForgetShared();
        const auto restored_then = Shared::restored;
        create(1);
        assert(Shared::plain == plain + 5 && Shared::restored == restored_then + 1);
    }
    static_assert(!FromShadersIsSlow(FromShadersSamples - 1, UINT64_C(1) << 40)); // too few
    static_assert(!FromShadersIsSlow(64, 64 * FromShadersSlowNs));                // 15 ms: not yet
    static_assert(FromShadersIsSlow(64, 64 * (FromShadersSlowNs + 1)));
    static_assert(!FromShadersIsSlow(64, 64 * UINT64_C(5'000'000)));              // a cache hit
    static_assert([] { // two slow windows in a row switch; a fast one between starts again
        u32 n = 0;
        return !FromShadersSwitches(n, true) && !FromShadersSwitches(n, false) &&
               !FromShadersSwitches(n, true) && FromShadersSwitches(n, true) && n == 2;
    }());
    // The game's own pipelines: a window's time together, not one pipeline's.
    {
        u64 window = 0, ns = 0;
        // One of 29.3 ms among hits of 0.4 ms (block fin7, run S2) does not end it, nor one of 86 ms.
        assert(!GameFromShadersNote(window, ns, UINT64_C(29'300'000)));
        for (int i = 0; i < 14; ++i) {
            assert(!GameFromShadersNote(window, ns, UINT64_C(400'000)));
        }
        assert(window == 15);
        assert(!GameFromShadersNote(window, ns, UINT64_C(400'000))); // the window is full: a new one
        assert(window == 0 && ns == 0);
        assert(!GameFromShadersNote(window, ns, UINT64_C(86'000'000)));
        // A second one like it in the same window does.
        assert(GameFromShadersNote(window, ns, UINT64_C(86'000'000)));
        // A pipeline the driver's cache does not have (427 ms in a player's log): at once.
        window = ns = 0;
        assert(GameFromShadersNote(window, ns, UINT64_C(427'000'000)));
        // Compiles of 30 ms each (a fast PC without the driver's cache): after five.
        window = ns = 0;
        int taken = 1;
        while (!GameFromShadersNote(window, ns, UINT64_C(30'000'000))) {
            ++taken;
        }
        assert(taken == 5);
        // Hits only: never.
        window = ns = 0;
        for (int i = 0; i < 1000; ++i) {
            assert(!GameFromShadersNote(window, ns, UINT64_C(6'000'000)));
        }
    }
    ForgetShared();
    dispatch = original;
}

// A fragment shader of `terms` sin() terms over gl_FragCoord.x (written out word by word): large
// enough that the driver packs its binary the way it packs a game shader's (NVIDIA: with the
// dictionary that then is one more binary of every such pipeline). `seed` makes each one distinct.
//   out vec4 colour; void main() { float a = 0; for each i: a += sin(gl_FragCoord.x * K[i]);
//                                  colour = vec4(a, 0, 0, 1); }
std::vector<u32> LargeFragment(u32 terms, float seed) {
    const u32 first_constant = 20, first_temp = first_constant + terms;
    const u32 result = first_temp + 3 * terms, bound = result + 1;
    std::vector<u32> w{
        0x07230203, 0x00010000, 0, bound, 0,
        (2u << 16) | 17, 1,                                           // OpCapability Shader
        (6u << 16) | 11, 8, 0x4c534c47, 0x6474732e, 0x3035342e, 0,    // %8 = "GLSL.std.450"
        (3u << 16) | 14, 0, 1,                                        // OpMemoryModel
        (7u << 16) | 15, 4, 1, 0x6e69616d, 0, 2, 9,                   // OpEntryPoint Fragment
        (3u << 16) | 16, 1, 7,                                        // OriginUpperLeft
        (4u << 16) | 71, 2, 30, 0,                                    // %2 Location 0
        (4u << 16) | 71, 9, 11, 15,                                   // %9 BuiltIn FragCoord
        (2u << 16) | 19, 3,                                           // %3 void
        (3u << 16) | 33, 4, 3,                                        // %4 void()
        (3u << 16) | 22, 5, 32,                                       // %5 float
        (4u << 16) | 23, 6, 5, 4,                                     // %6 vec4
        (4u << 16) | 32, 7, 3, 6,                                     // %7 Output vec4*
        (4u << 16) | 59, 7, 2, 3,                                     // %2 colour
        (4u << 16) | 32, 10, 1, 6,                                    // %10 Input vec4*
        (4u << 16) | 59, 10, 9, 1,                                    // %9 gl_FragCoord
        (4u << 16) | 21, 11, 32, 0,                                   // %11 uint
        (4u << 16) | 43, 11, 12, 0,                                   // %12 = 0u
        (4u << 16) | 32, 13, 1, 5,                                    // %13 Input float*
        (4u << 16) | 43, 5, 14, 0,                                    // %14 = 0.0
        (4u << 16) | 43, 5, 15, 0x3f800000};                          // %15 = 1.0
    for (u32 i = 0; i < terms; ++i) {
        const float k = seed + 0.37f * float(i);
        u32 bits;
        std::memcpy(&bits, &k, sizeof(bits));
        w.insert(w.end(), {(4u << 16) | 43, 5, first_constant + i, bits});
    }
    w.insert(w.end(), {(5u << 16) | 54, 3, 1, 0, 4,      // %1 = OpFunction
                       (2u << 16) | 248, 16,             // %16 = OpLabel
                       (5u << 16) | 65, 13, 17, 9, 12,   // %17 = &gl_FragCoord.x
                       (4u << 16) | 61, 5, 18, 17});     // %18 = OpLoad
    u32 sum = 14;
    for (u32 i = 0; i < terms; ++i) {
        const u32 product = first_temp + 3 * i, sine = product + 1, added = product + 2;
        w.insert(w.end(), {(5u << 16) | 133, 5, product, 18, first_constant + i, // OpFMul
                           (6u << 16) | 12, 5, sine, 8, 13, product,             // sin()
                           (5u << 16) | 129, 5, added, sum, sine});              // OpFAdd
        sum = added;
    }
    w.insert(w.end(), {(7u << 16) | 80, 6, result, sum, 14, 14, 15, // OpCompositeConstruct
                       (3u << 16) | 62, 2, result,                  // OpStore
                       (1u << 16) | 253, (1u << 16) | 56});         // OpReturn, OpFunctionEnd
    return w;
}

// --gpu-memory <folder> <count>: what a pipeline that stays alive costs on this driver, compiled
// (first pass) and restored from its binaries (second pass). `count` pipelines that differ in one
// constant of the vertex shader; the process's commit and working set before and after each pass.
// Run it with GOW3_SHARED_BINARIES=0 and without, each in an empty folder: the difference is what
// the shared handles save.
void TestDriverMemory(const std::filesystem::path& directory, u32 count, u32 dynamic, u32 terms) {
    Vulkan::Instance instance(0, false);
    static vk::detail::DynamicLoader loader;
    VULKAN_HPP_DEFAULT_DISPATCHER.init(
        loader.getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr"));
    VULKAN_HPP_DEFAULT_DISPATCHER.init(instance.GetInstance());
    VULKAN_HPP_DEFAULT_DISPATCHER.init(instance.GetDevice());
    const auto device = instance.GetDevice();
    const auto& global = instance.GetPipelineBinaryGlobalKey();
    assert(global.keySize && "VK_KHR_pipeline_binary must be enabled for this measurement");
    // GLSL 450: void main() { gl_Position = vec4(0.0, 0.0, 0.0, 1.0); } with the 1.0 replaced.
    std::vector<u32> code{
        0x7230203, 0x10000,    0x8000b,    0x15,       0x0,        0x20011,    0x1,
        0x6000b,   0x1,        0x4c534c47, 0x6474732e, 0x3035342e, 0x0,        0x3000e,
        0x0,       0x1,        0x6000f,    0x0,        0x4,        0x6e69616d, 0x0,
        0xd,       0x30003,    0x2,        0x1c2,      0x40005,    0x4,        0x6e69616d,
        0x0,       0x60005,    0xb,        0x505f6c67, 0x65567265, 0x78657472, 0x0,
        0x60006,   0xb,        0x0,        0x505f6c67, 0x7469736f, 0x6e6f69,   0x70006,
        0xb,       0x1,        0x505f6c67, 0x746e696f, 0x657a6953, 0x0,        0x70006,
        0xb,       0x2,        0x435f6c67, 0x4470696c, 0x61747369, 0x65636e,   0x70006,
        0xb,       0x3,        0x435f6c67, 0x446c6c75, 0x61747369, 0x65636e,   0x30005,
        0xd,       0x0,        0x30047,    0xb,        0x2,        0x50048,    0xb,
        0x0,       0xb,        0x0,        0x50048,    0xb,        0x1,        0xb,
        0x1,       0x50048,    0xb,        0x2,        0xb,        0x3,        0x50048,
        0xb,       0x3,        0xb,        0x4,        0x20013,    0x2,        0x30021,
        0x3,       0x2,        0x30016,    0x6,        0x20,       0x40017,    0x7,
        0x6,       0x4,        0x40015,    0x8,        0x20,       0x0,        0x4002b,
        0x8,       0x9,        0x1,        0x4001c,    0xa,        0x6,        0x9,
        0x6001e,   0xb,        0x7,        0x6,        0xa,        0xa,        0x40020,
        0xc,       0x3,        0xb,        0x4003b,    0xc,        0xd,        0x3,
        0x40015,   0xe,        0x20,       0x1,        0x4002b,    0xe,        0xf,
        0x0,       0x4002b,    0x6,        0x10,       0x0,        0x4002b,    0x6,
        0x11,      0x3f800000, 0x7002c,    0x7,        0x12,       0x10,       0x10,
        0x10,      0x11,       0x40020,    0x13,       0x3,        0x7,        0x50036,
        0x2,       0x4,        0x0,        0x3,        0x200f8,    0x5,        0x50041,
        0x13,      0x14,       0xd,        0xf,        0x3003e,    0x14,       0x12,
        0x100fd,   0x10038};
    const auto constant = std::ranges::find(code, 0x3f800000u);
    assert(constant != code.end());
    // A fragment shader that writes one constant colour (written out by hand):
    //   layout(location = 0) out vec4 colour; void main() { colour = vec4(K, 0.0, 0.0, 1.0); }
    std::vector<u32> fragment_code{
        0x07230203, 0x00010000, 0, 13, 0,
        (2u << 16) | 17, 1,                        // OpCapability Shader
        (3u << 16) | 14, 0, 1,                     // OpMemoryModel Logical GLSL450
        (6u << 16) | 15, 4, 1, 0x6e69616d, 0, 2,   // OpEntryPoint Fragment %1 "main" %2
        (3u << 16) | 16, 1, 7,                     // OpExecutionMode %1 OriginUpperLeft
        (4u << 16) | 71, 2, 30, 0,                 // OpDecorate %2 Location 0
        (2u << 16) | 19, 3,                        // %3 = OpTypeVoid
        (3u << 16) | 33, 4, 3,                     // %4 = OpTypeFunction %3
        (3u << 16) | 22, 5, 32,                    // %5 = OpTypeFloat 32
        (4u << 16) | 23, 6, 5, 4,                  // %6 = OpTypeVector %5 4
        (4u << 16) | 32, 7, 3, 6,                  // %7 = OpTypePointer Output %6
        (4u << 16) | 59, 7, 2, 3,                  // %2 = OpVariable %7 Output
        (4u << 16) | 43, 5, 8, 0x40000000,         // %8 = OpConstant %5 K
        (4u << 16) | 43, 5, 9, 0,                  // %9 = OpConstant %5 0.0
        (4u << 16) | 43, 5, 10, 0x3f800000,        // %10 = OpConstant %5 1.0
        (7u << 16) | 44, 6, 11, 8, 9, 9, 10,       // %11 = OpConstantComposite %6 %8 %9 %9 %10
        (5u << 16) | 54, 3, 1, 0, 4,               // %1 = OpFunction %3 None %4
        (2u << 16) | 248, 12,                      // %12 = OpLabel
        (3u << 16) | 62, 2, 11,                    // OpStore %2 %11
        (1u << 16) | 253,                          // OpReturn
        (1u << 16) | 56};                          // OpFunctionEnd
    const auto fragment_constant = std::ranges::find(fragment_code, 0x40000000u);
    assert(fragment_constant != fragment_code.end());
    auto layout = device.createPipelineLayoutUnique({});
    assert(layout.result == vk::Result::eSuccess);
    const vk::PipelineVertexInputStateCreateInfo vertex{};
    const vk::PipelineInputAssemblyStateCreateInfo assembly{
        .topology = vk::PrimitiveTopology::eTriangleList};
    const vk::Viewport viewport{0, 0, 1, 1, 0, 1};
    const vk::Rect2D scissor{{0, 0}, {1, 1}};
    // `dynamic`: how many of the game's dynamic states the pipelines have (vk_graphics_pipeline.cpp).
    const std::vector<vk::DynamicState> all_dynamic{
        vk::DynamicState::eViewportWithCount,  vk::DynamicState::eScissorWithCount,
        vk::DynamicState::eBlendConstants,     vk::DynamicState::eDepthTestEnable,
        vk::DynamicState::eDepthWriteEnable,   vk::DynamicState::eDepthCompareOp,
        vk::DynamicState::eDepthBiasEnable,    vk::DynamicState::eDepthBias,
        vk::DynamicState::eStencilTestEnable,  vk::DynamicState::eStencilReference,
        vk::DynamicState::eStencilCompareMask, vk::DynamicState::eStencilWriteMask,
        vk::DynamicState::eStencilOp,          vk::DynamicState::eCullMode,
        vk::DynamicState::eFrontFace,          vk::DynamicState::eRasterizerDiscardEnable,
        vk::DynamicState::eLineWidth,          vk::DynamicState::ePrimitiveRestartEnable,
        vk::DynamicState::eColorWriteMaskEXT,  vk::DynamicState::eVertexInputEXT};
    const std::vector<vk::DynamicState> dynamic_states(
        all_dynamic.begin(), all_dynamic.begin() + std::min<size_t>(dynamic, all_dynamic.size()));
    const vk::PipelineDynamicStateCreateInfo dynamic_info{
        .dynamicStateCount = u32(dynamic_states.size()), .pDynamicStates = dynamic_states.data()};
    const vk::PipelineViewportStateCreateInfo viewport_info{
        .viewportCount = dynamic >= 1 ? 0u : 1u,
        .pViewports = &viewport,
        .scissorCount = dynamic >= 2 ? 0u : 1u,
        .pScissors = &scissor};
    const vk::PipelineRasterizationStateCreateInfo raster{.polygonMode = vk::PolygonMode::eFill,
                                                          .lineWidth = 1};
    const vk::PipelineDepthStencilStateCreateInfo depth{};
    const vk::PipelineMultisampleStateCreateInfo samples{.rasterizationSamples =
                                                             vk::SampleCountFlagBits::e1};
    const vk::Format colour = vk::Format::eR8G8B8A8Unorm;
    const vk::PipelineRenderingCreateInfo rendering{.colorAttachmentCount = 1,
                                                    .pColorAttachmentFormats = &colour};
    const vk::PipelineColorBlendAttachmentState blend_attachment{
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA};
    const vk::PipelineColorBlendStateCreateInfo blend{.attachmentCount = 1,
                                                      .pAttachments = &blend_attachment};
    const Vulkan::GraphicsPipelineKey key;
    const auto line = [](const char* what) {
        const auto m = Vulkan::Warmup::CurrentMemoryUse();
        std::printf("Memory %s: private %llu MiB, working set %llu MiB\n", what,
                    static_cast<unsigned long long>(m.private_mib),
                    static_cast<unsigned long long>(m.working_set_mib));
        std::fflush(stdout);
        return m;
    };
    const auto pass = [&](const char* name) {
        const auto before = line("before");
        std::vector<vk::UniquePipeline> alive;
        const auto started = std::chrono::steady_clock::now();
        for (u32 i = 0; i < count; ++i) {
            const float value = 2.0f + float(i);
            std::memcpy(&*constant, &value, sizeof(value));
            auto shader = device.createShaderModuleUnique(
                {.codeSize = code.size() * sizeof(u32), .pCode = code.data()});
            assert(shader.result == vk::Result::eSuccess);
            std::memcpy(&*fragment_constant, &value, sizeof(value));
            if (terms) {
                fragment_code = LargeFragment(terms, value);
            }
            auto fragment = device.createShaderModuleUnique(
                {.codeSize = fragment_code.size() * sizeof(u32), .pCode = fragment_code.data()});
            assert(fragment.result == vk::Result::eSuccess);
            const vk::PipelineShaderStageCreateInfo stages[]{
                {.stage = vk::ShaderStageFlagBits::eVertex, .module = *shader.value, .pName = "main"},
                {.stage = vk::ShaderStageFlagBits::eFragment,
                 .module = *fragment.value,
                 .pName = "main"}};
            const vk::GraphicsPipelineCreateInfo info{.pNext = &rendering,
                                                      .stageCount = 2,
                                                      .pStages = stages,
                                                      .pVertexInputState = &vertex,
                                                      .pInputAssemblyState = &assembly,
                                                      .pViewportState = &viewport_info,
                                                      .pRasterizationState = &raster,
                                                      .pMultisampleState = &samples,
                                                      .pDepthStencilState = &depth,
                                                      .pColorBlendState = &blend,
                                                      .pDynamicState =
                                                          dynamic ? &dynamic_info : nullptr,
                                                      .layout = *layout.value};
            auto pipeline =
                Vulkan::CreateCachedGraphicsPipeline(device, {}, info, key, global, directory);
            assert(pipeline.result == vk::Result::eSuccess && pipeline.value);
            alive.push_back(std::move(pipeline.value));
        }
        const double seconds =
            std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
        const auto after = line("with the pipelines alive");
        std::printf("Driver memory: %s: %u pipelines alive in %.2f s: private +%lld MiB (%.3f MiB "
                    "each), working set +%lld MiB (%.3f MiB each)\n",
                    name, count, seconds, static_cast<long long>(after.private_mib) -
                                              static_cast<long long>(before.private_mib),
                    (double(after.private_mib) - double(before.private_mib)) / count,
                    static_cast<long long>(after.working_set_mib) -
                        static_cast<long long>(before.working_set_mib),
                    (double(after.working_set_mib) - double(before.working_set_mib)) / count);
        alive.clear();
        line("after destroying them");
        Vulkan::ReportPipelineBinaryCache();
    };
    pass("compiled");
    pass("restored from binaries");
    u64 files = 0, bytes = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (entry.path().extension() == ".bin") {
            ++files;
            bytes += entry.file_size();
        }
    }
    std::printf("Driver memory: %llu binary files, %.1f MiB on disk (%.1f KiB each)\n",
                static_cast<unsigned long long>(files), bytes / 1048576.0,
                files ? bytes / 1024.0 / files : 0.0);
}

// --device-memory <blocks> [MiB each, default 64]: what video memory costs this process in commit
// (off screen, on the real driver). Blocks of each kind of memory are allocated, bound to a buffer,
// and freed again; the lines say how the process's private commit, its working set and the system's
// free commit moved. RAM5: on NVIDIA (Windows) the game's private commit holds a block of the same
// size, never touched, for each block of video memory.
void TestDeviceMemory(u32 blocks, u32 block_mib) {
    const auto bare = Vulkan::Warmup::CurrentMemoryUse();
    Vulkan::Instance instance(0, false);
    {
        const auto made = Vulkan::Warmup::CurrentMemoryUse();
        std::printf("Device memory: the Vulkan device alone: private %llu MiB (%llu before it), "
                    "working set %llu MiB (%llu before it)\n",
                    static_cast<unsigned long long>(made.private_mib),
                    static_cast<unsigned long long>(bare.private_mib),
                    static_cast<unsigned long long>(made.working_set_mib),
                    static_cast<unsigned long long>(bare.working_set_mib));
    }
    static vk::detail::DynamicLoader loader;
    VULKAN_HPP_DEFAULT_DISPATCHER.init(
        loader.getProcAddress<PFN_vkGetInstanceProcAddr>("vkGetInstanceProcAddr"));
    VULKAN_HPP_DEFAULT_DISPATCHER.init(instance.GetInstance());
    VULKAN_HPP_DEFAULT_DISPATCHER.init(instance.GetDevice());
    const auto device = instance.GetDevice();
    const auto& properties = instance.GetMemoryProperties();
    const u64 size = u64(block_mib) << 20;
    {
        // What the driver says about pipeline binaries and its own cache.
        const auto chain = instance.GetPhysicalDevice()
                               .getProperties2<vk::PhysicalDeviceProperties2,
                                               vk::PhysicalDevicePipelineBinaryPropertiesKHR>();
        const auto& binary = chain.get<vk::PhysicalDevicePipelineBinaryPropertiesKHR>();
        std::printf("Pipeline binaries: internal cache %u, internal cache control %u, prefers its "
                    "internal cache %u, precompiled internal cache %u, compressed data %u\n",
                    binary.pipelineBinaryInternalCache, binary.pipelineBinaryInternalCacheControl,
                    binary.pipelineBinaryPrefersInternalCache,
                    binary.pipelineBinaryPrecompiledInternalCache,
                    binary.pipelineBinaryCompressedData);
    }
    for (u32 type = 0; type < properties.memoryTypeCount; ++type) {
        const auto flags = properties.memoryTypes[type].propertyFlags;
        const auto heap = properties.memoryTypes[type].heapIndex;
        const bool device_heap = bool(properties.memoryHeaps[heap].flags &
                                      vk::MemoryHeapFlagBits::eDeviceLocal);
        const auto before = Vulkan::Warmup::CurrentMemoryUse();
        std::vector<vk::UniqueDeviceMemory> memory;
        std::vector<vk::UniqueBuffer> buffers;
        bool failed = false;
        for (u32 i = 0; i < blocks && !failed; ++i) {
            auto [buffer_result, buffer] = device.createBufferUnique(
                {.size = size,
                 .usage = vk::BufferUsageFlagBits::eTransferSrc |
                          vk::BufferUsageFlagBits::eTransferDst});
            if (buffer_result != vk::Result::eSuccess ||
                !(device.getBufferMemoryRequirements(*buffer).memoryTypeBits & (1u << type))) {
                failed = true;
                break;
            }
            auto [result, block] =
                device.allocateMemoryUnique({.allocationSize = size, .memoryTypeIndex = type});
            if (result != vk::Result::eSuccess ||
                device.bindBufferMemory(*buffer, *block, 0) != vk::Result::eSuccess) {
                failed = true;
                break;
            }
            memory.push_back(std::move(block));
            buffers.push_back(std::move(buffer));
        }
        const auto held = Vulkan::Warmup::CurrentMemoryUse();
        const u64 allocated = memory.size() * u64(block_mib);
        buffers.clear();
        memory.clear();
        const auto after = Vulkan::Warmup::CurrentMemoryUse();
        std::printf("Device memory: type %u (flags 0x%x, heap %u %s): %llu MiB in %zu blocks of %u "
                    "MiB%s: private %+lld MiB, working set %+lld MiB, free commit %+lld MiB; after "
                    "freeing them: private %+lld MiB against the start\n",
                    type, static_cast<u32>(flags), heap, device_heap ? "video" : "system",
                    static_cast<unsigned long long>(allocated), memory.size() ? memory.size() : size_t(allocated / block_mib),
                    block_mib, failed ? " (stopped: this type cannot hold it)" : "",
                    static_cast<long long>(held.private_mib) - static_cast<long long>(before.private_mib),
                    static_cast<long long>(held.working_set_mib) -
                        static_cast<long long>(before.working_set_mib),
                    static_cast<long long>(held.free_commit_mib) -
                        static_cast<long long>(before.free_commit_mib),
                    static_cast<long long>(after.private_mib) - static_cast<long long>(before.private_mib));
        std::fflush(stdout);
    }
}
} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);
#endif
    if (argc >= 3 && std::string_view(argv[1]) == "--device-memory") {
        TestDeviceMemory(u32(std::strtoul(argv[2], nullptr, 10)),
                         argc > 3 ? u32(std::strtoul(argv[3], nullptr, 10)) : 64);
        return 0;
    }
    if (argc >= 4 && std::string_view(argv[1]) == "--gpu-memory") {
        TestDriverMemory(argv[2], u32(std::strtoul(argv[3], nullptr, 10)),
                         argc > 4 ? u32(std::strtoul(argv[4], nullptr, 10)) : 20,
                         argc > 5 ? u32(std::strtoul(argv[5], nullptr, 10)) : 600);
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--gpu") {
        TestRealDriver(argv[2]);
        return 0;
    }
    using namespace Vulkan::PipelineBinaryCache;
    const Key global{1, 2}, pipeline{3, 4};
    const std::vector<Binary> binaries{{{5}, {6, 7}}, {{8}, {9, 10, 11}}};
    const auto encoded = Encode(global, pipeline, 42, binaries);
    const auto decoded = Decode(encoded, global, pipeline, 42);
    assert(decoded && decoded->size() == 2);
    assert((*decoded)[0].key == binaries[0].key && (*decoded)[1].data == binaries[1].data);
    assert(!Decode(encoded, Key{2}, pipeline, 42));
    assert(!Decode(encoded, global, Key{4}, 42));
    assert(!Decode(encoded, global, pipeline, 43));
    const auto malformed = [&](size_t offset, u32 value) {
        auto bytes = encoded;
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
        const auto checksum = XXH3_64bits(bytes.data(), bytes.size() - 8);
        std::memcpy(bytes.data() + bytes.size() - 8, &checksum, 8);
        assert(!Decode(bytes, global, pipeline, 42));
    };
    malformed(4, 3);   // Unsupported version, with a valid checksum.
    malformed(4, 2);   // Version 2 has a kind before each binary's bytes: this body has none.
    malformed(16, 33); // Global key exceeds Vulkan's bound.
    malformed(28, MaxBinaries + 1);
    malformed(37, u32(MaxFileSize + 1)); // Binary data length must be bounded.
    auto trailing = encoded;
    trailing.insert(trailing.end() - 8, 0);
    const auto trailing_checksum = XXH3_64bits(trailing.data(), trailing.size() - 8);
    std::memcpy(trailing.data() + trailing.size() - 8, &trailing_checksum, 8);
    assert(!Decode(trailing, global, pipeline, 42));
    for (size_t i = 0; i < encoded.size(); ++i) {
        assert(!Decode(std::span(encoded).first(i), global, pipeline, 42));
        auto corrupt = encoded;
        corrupt[i] ^= 0x80;
        assert(!Decode(corrupt, global, pipeline, 42));
    }
    assert(Encode({}, pipeline, 42, binaries).empty());
    assert(Encode(global, pipeline, 42, {}).empty());
    {
        // gow3: a reference to a shared binary (version 2) next to a binary with its bytes.
        std::vector<Binary> mixed = binaries;
        Binary reference;
        reference.key = {7};
        reference.shared_size = 2097152;
        reference.shared_hash = 0x1122334455667788;
        mixed.insert(mixed.begin() + 1, reference);
        const auto bytes = Encode(global, pipeline, 42, mixed);
        u32 version;
        std::memcpy(&version, bytes.data() + 4, 4);
        assert(version == 2);
        const auto back = Decode(bytes, global, pipeline, 42);
        assert(back && back->size() == 3 && (*back)[0].data == binaries[0].data);
        assert((*back)[1].Shared() && (*back)[1].key == Key{7} && (*back)[1].data.empty());
        assert((*back)[1].shared_size == 2097152 && (*back)[1].shared_hash == 0x1122334455667788);
        assert(!(*back)[2].Shared() && (*back)[2].data == binaries[1].data);
        for (size_t i = 0; i < bytes.size(); ++i) {
            assert(!Decode(std::span(bytes).first(i), global, pipeline, 42));
            auto corrupt = bytes;
            corrupt[i] ^= 0x80;
            assert(!Decode(corrupt, global, pipeline, 42));
        }
        // Without a reference the file is version 1, byte for byte what it was.
        std::memcpy(&version, encoded.data() + 4, 4);
        assert(version == 1);
        // A reference with bytes, or bytes missing without a reference, is not a file.
        auto both = mixed;
        both[1].data = {1};
        assert(Encode(global, pipeline, 42, both).empty());
        auto neither = mixed;
        neither[1].shared_size = 0;
        assert(Encode(global, pipeline, 42, neither).empty());
        // The shared file: its bytes, bound to the driver version and the binary's key.
        const std::vector<u8> data{1, 2, 3, 4, 5};
        const auto shared = EncodeShared(global, Key{7}, data);
        assert(DecodeShared(shared, global, Key{7}) == data);
        assert(!DecodeShared(shared, Key{2}, Key{7}) && !DecodeShared(shared, global, Key{8}));
        for (size_t i = 0; i < shared.size(); ++i) {
            assert(!DecodeShared(std::span(shared).first(i), global, Key{7}));
            auto corrupt = shared;
            corrupt[i] ^= 0x80;
            assert(!DecodeShared(corrupt, global, Key{7}));
        }
        assert(EncodeShared(global, Key{7}, {}).empty() && EncodeShared({}, Key{7}, data).empty());
    }
    assert(Encode(global, pipeline, 42, std::vector<Binary>(MaxBinaries + 1, binaries[0])).empty());
    const auto root = std::filesystem::temp_directory_path() /
                      ("gow3-binary-test-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto file = root / "pipeline.bin";
    assert(!Load(file, global, pipeline, 42));
    assert(Save(file, encoded));
    assert(Load(file, global, pipeline, 42));
    const auto replacement = Encode(global, pipeline, 42, {binaries[1]});
    assert(Save(file, replacement));
    assert(Load(file, global, pipeline, 42)->size() == 1);
    assert(!Save(file / "blocked.bin", encoded));
    assert(Load(file, global, pipeline, 42)->size() == 1);
    {
        std::ofstream partial(file.string() + ".tmp");
        partial << "partial";
    }
    assert(Load(file, global, pipeline, 42)->size() == 1);
    {
        std::ofstream corrupt(file, std::ios::binary);
        corrupt << "broken";
    }
    assert(!Load(file, global, pipeline, 42));
    TestDriverFallback(root / "driver");
    TestSharedBinaries(root / "shared");
    std::filesystem::remove_all(root);
    std::puts("pipeline-binary-cache-test: passed");
}
