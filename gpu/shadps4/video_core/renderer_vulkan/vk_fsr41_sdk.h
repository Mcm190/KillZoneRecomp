// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: FSR 4.1.2 through AMD's FSR SDK 2.4 for Vulkan (upscaler=fsr412, off by default; backlog
// B27, owl-tools/research/FSR-4-1-2-CHECK.md). AMD's signed amd_fidelityfx_loader_vk.dll and
// amd_fidelityfx_upscaler_vk.dll are loaded at run time from the folder the launcher downloads
// them to (GOW3_FFX_DIR, ffx_sdk_loader.h); they are not in git or in the release zip. The SDK
// lists the FSR builds for this GPU and driver; OWL takes the newest FSR 4 one. Without the DLLs,
// without an FSR 4 build, or when ffxCreateContext fails, Fatal() is true with a plain reason, and
// TemporalUpscaler goes back to today's path (FSR 4 v07, else FSR 3.1).
//
// UNTESTED ON HARDWARE: written without an AMD card; nothing here has run on a GPU.
// Kept in its own translation unit: the SDK headers share names with the FSR-Vulkan ones.

#pragma once

#include <memory>
#include <string>
#include "video_core/renderer_vulkan/vk_fsr4.h"

namespace Vulkan {

class Fsr41Sdk {
public:
    Fsr41Sdk(const Instance& instance, Scheduler& scheduler);
    ~Fsr41Sdk();

    struct Frame {
        const Fsr4Upscaler::Frame& base; ///< the same inputs as FSR 4 v07 (all images in General)
        vk::Format color_format;
        vk::Format depth_format;
        bool hdr; ///< linear HDR scene color (native AA) or the tonemapped frame (quality modes)
    };

    /// Records the upscale into `frame.base.cmdbuf`; every image stays in layout General. False
    /// when it cannot run this frame (Problem() says why).
    bool Record(const Frame& frame);

    [[nodiscard]] const std::string& Problem() const noexcept;
    /// The DLLs are missing, refuse this device, offer no FSR 4, or the context failed: the SDK
    /// will not run in this session.
    [[nodiscard]] bool Fatal() const noexcept;
    /// The FSR build in use ("4.1.2"), empty before the first context.
    [[nodiscard]] const std::string& Version() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace Vulkan
