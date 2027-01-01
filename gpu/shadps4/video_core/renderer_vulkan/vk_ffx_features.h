// SPDX-License-Identifier: GPL-2.0-or-later
// Linux: what the player's FSR 4.1 library (ffx_sdk_loader.h) needs of the Vulkan device. Asked for only
// when such a library is set, so every other start creates the device as before. The library itself picks
// its FP8 model (cooperative matrices, Radeon RX 9000) or its INT8 one.

#pragma once

#ifndef _WIN32

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

#include "video_core/renderer_vulkan/vk_common.h"

#include "video_core/renderer_vulkan/ffx_sdk_loader.h"

namespace Vulkan {

class FfxFeatures {
public:
    /// The device extensions to enable; empty when no library is set or the card lacks the one it cannot
    /// run without.
    std::vector<const char*> Extensions(vk::PhysicalDevice device, const std::vector<std::string>& available) {
        if (FfxSdk::FindLinuxLibrary(FfxSdk::ConfiguredFolder()).empty()) {
            return {};
        }
        const auto has = [&](std::string_view name) {
            return std::ranges::any_of(available, [&](const std::string& e) { return e == name; });
        };
        vk::PhysicalDeviceFeatures2 supported{};
        if (has(VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME)) {
            supported.pNext = &descriptor_buffer;
        }
        const bool matrices =
            has(VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME) && has(VK_EXT_SHADER_FLOAT8_EXTENSION_NAME);
        if (matrices) {
            float8.pNext = supported.pNext;
            cooperative.pNext = &float8;
            supported.pNext = &cooperative;
        }
        const bool conversions = matrices && has(VK_NV_COOPERATIVE_MATRIX_2_EXTENSION_NAME);
        if (conversions) {
            cooperative2.pNext = supported.pNext;
            supported.pNext = &cooperative2;
        }
        device.getFeatures2(&supported);
        use_descriptor_buffer = descriptor_buffer.descriptorBuffer;
        use_fp8 = use_descriptor_buffer && matrices && cooperative.cooperativeMatrix && float8.shaderFloat8 &&
                  float8.shaderFloat8CooperativeMatrix;
        use_conversions = use_fp8 && conversions && cooperative2.cooperativeMatrixConversions;
        std::vector<const char*> names;
        if (!use_descriptor_buffer) {
            std::printf("Upscaler: this graphics driver has no descriptor buffers (VK_EXT_descriptor_buffer): the FSR 4 "
                        "library cannot run\n");
            return names;
        }
        names.push_back(VK_EXT_DESCRIPTOR_BUFFER_EXTENSION_NAME);
        if (use_fp8) {
            names.push_back(VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME);
            names.push_back(VK_EXT_SHADER_FLOAT8_EXTENSION_NAME);
        }
        if (use_conversions) {
            names.push_back(VK_NV_COOPERATIVE_MATRIX_2_EXTENSION_NAME);
        }
        return names;
    }

    /// Adds the features to the device's chain. `this` must live until the device is created.
    void Append(vk::DeviceCreateInfo& create, vk::PhysicalDeviceFeatures& features,
                vk::PhysicalDeviceVulkan12Features& vk12, vk::PhysicalDeviceVulkan13Features& vk13,
                const vk::PhysicalDeviceFeatures& supported, const vk::PhysicalDeviceVulkan12Features& supported12,
                const vk::PhysicalDeviceVulkan13Features& supported13) {
        if (!use_descriptor_buffer) {
            return;
        }
        descriptor_buffer = vk::PhysicalDeviceDescriptorBufferFeaturesEXT{.descriptorBuffer = true};
        Push(create, descriptor_buffer);
        features.shaderStorageImageReadWithoutFormat = supported.shaderStorageImageReadWithoutFormat;
        vk12.runtimeDescriptorArray = supported12.runtimeDescriptorArray;
        vk13.computeFullSubgroups = supported13.computeFullSubgroups;
        vk13.subgroupSizeControl = supported13.subgroupSizeControl;
        if (use_conversions) {
            cooperative2 = vk::PhysicalDeviceCooperativeMatrix2FeaturesNV{.cooperativeMatrixConversions = true};
            Push(create, cooperative2);
        }
        if (use_fp8) {
            cooperative = vk::PhysicalDeviceCooperativeMatrixFeaturesKHR{.cooperativeMatrix = true};
            float8 = vk::PhysicalDeviceShaderFloat8FeaturesEXT{.shaderFloat8 = true,
                                                              .shaderFloat8CooperativeMatrix = true};
            Push(create, cooperative);
            Push(create, float8);
            vk12.vulkanMemoryModel = supported12.vulkanMemoryModel;
            vk12.vulkanMemoryModelDeviceScope = supported12.vulkanMemoryModelDeviceScope;
        }
        std::printf("Upscaler: device features for the FSR 4 library on (%s)\n",
                    use_fp8 ? "FP8 and INT8 models" : "INT8 model");
    }

private:
    template <typename T>
    static void Push(vk::DeviceCreateInfo& create, T& feature) {
        feature.pNext = const_cast<void*>(create.pNext);
        create.pNext = &feature;
    }

    bool use_descriptor_buffer = false, use_fp8 = false, use_conversions = false;
    vk::PhysicalDeviceDescriptorBufferFeaturesEXT descriptor_buffer{};
    vk::PhysicalDeviceCooperativeMatrixFeaturesKHR cooperative{};
    vk::PhysicalDeviceShaderFloat8FeaturesEXT float8{};
    vk::PhysicalDeviceCooperativeMatrix2FeaturesNV cooperative2{};
};

} // namespace Vulkan

#endif
