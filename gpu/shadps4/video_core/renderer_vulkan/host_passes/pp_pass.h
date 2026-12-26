//  SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
//  SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Vulkan {
class Frame;
}

namespace Vulkan::HostPasses {

class PostProcessingPass {
public:
    struct Settings {
        float gamma = 1.0f;
        u32 hdr = 0; ///< 0 SDR, 1 guest HDR (passed through), 2 gow3: SDR expanded to HDR10, 3 the same from an encoded picture
        u32 srgb_input = 0;
        float paper_white = 200.0f; ///< gow3 (hdr 2): nits of SDR white
        float peak = 1000.0f;       ///< gow3 (hdr 2): nits the brightest values reach
        u32 hud_split = 0;          ///< gow3 (hdr 2): binding 1 holds the HUD-free picture
        // gow3 (OWL 1.4, B25/B62): picture adjustments, as Gow3Graphics::Picture (gow3_graphics.h).
        // adjust 0 (the default): the pass runs its old steps, the picture is untouched.
        u32 adjust = 0; ///< bit 0 brightness/contrast/saturation/gamma, bit 1 CAS, bit 2 colour vision
        float brightness = 0.0f, contrast = 1.0f, saturation = 1.0f, picture_gamma = 1.0f, cas = 0.0f;
        float vision[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}; ///< mat3, columns padded to vec4
    };
    static_assert(sizeof(Settings) == 96, "post_process.frag push constants");

    void Create(vk::Device device, vk::Format surface_format);

    void Render(vk::CommandBuffer cmdbuf, vk::ImageView input, vk::Extent2D input_size,
                Frame& output, Settings settings, vk::ImageView hudless = {},
                vk::ImageView real = {}, bool input_general = false);

private:
    vk::UniquePipeline pipeline{};
    vk::UniquePipeline pipeline_hdr{}; ///< gow3: for 10-bit (HDR) frames
    vk::UniquePipelineLayout pipeline_layout{};
    vk::UniqueDescriptorSetLayout desc_set_layout{};
    vk::UniqueSampler sampler{};
};

} // namespace Vulkan::HostPasses
