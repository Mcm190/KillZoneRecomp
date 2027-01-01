// SPDX-License-Identifier: GPL-2.0-or-later
// OWL: FSR 4.1.2 through AMD's FSR SDK 2.4 for Vulkan (vk_fsr41_sdk.h). UNTESTED ON HARDWARE.
//
// The calls follow AMD's own Vulkan sample (FidelityFX-SDK v2.4.0,
// Samples/Upscalers/FidelityFX_FSR/vk/fsrapirendermodule.cpp) and the values follow OWL's FSR 3.1
// call (vk_temporal_upscaler.cpp), which is the same AMD upscaler interface: jitter in render
// pixels with FSR 3's sign, motion vectors in render pixels (scale 1), pre-exposure 1, auto
// exposure on the HDR input. Every image is in layout General: GENERIC_READ for the inputs and
// UNORDERED_ACCESS for the output, the two states AMD's Vulkan backend maps to General.

// vk_common.h first: it turns on the beta extensions before vulkan.h is seen (ffx_api_vk.h).
#include "video_core/renderer_vulkan/vk_common.h"

#include "video_core/renderer_vulkan/vk_fsr41_sdk.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "gow3_settings.h"
#include "video_core/renderer_vulkan/ffx_sdk_loader.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"

#include "../../../third_party/ffx-sdk/api/include/ffx_api_types.h"
#include "../../../third_party/ffx-sdk/api/include/vk/ffx_api_vk.h"
#include "../../../third_party/ffx-sdk/upscalers/include/ffx_upscale.h"

namespace Vulkan {

namespace {

constexpr const char* Name = Gow3Settings::Fsr412Name;
#ifdef _WIN32
constexpr uint32_t InputState = FFX_API_RESOURCE_STATE_GENERIC_READ;
#else
// The player's fsr4-vk library (ffx_sdk_loader.h): the same calls, but it takes its inputs in this state
// only, and it reads them in layout ShaderReadOnlyOptimal (InputsReadOnly).
constexpr uint32_t InputState = FFX_API_RESOURCE_STATE_COMPUTE_READ;
#endif

#ifndef _WIN32
/// The game keeps the inputs in General: to read-only for the library's commands, and back after them.
void InputsReadOnly(const Fsr41Sdk::Frame& f, bool to_read_only) {
    const auto general = vk::ImageLayout::eGeneral, read_only = vk::ImageLayout::eShaderReadOnlyOptimal;
    const auto barrier = [&](vk::Image image, vk::ImageAspectFlags aspect) {
        return vk::ImageMemoryBarrier2{
            .srcStageMask = vk::PipelineStageFlagBits2::eAllCommands,
            .srcAccessMask = to_read_only ? vk::AccessFlagBits2::eMemoryWrite : vk::AccessFlagBits2::eNone,
            .dstStageMask = vk::PipelineStageFlagBits2::eAllCommands,
            .dstAccessMask = to_read_only ? vk::AccessFlagBits2::eShaderRead
                                          : vk::AccessFlagBits2::eMemoryRead | vk::AccessFlagBits2::eMemoryWrite,
            .oldLayout = to_read_only ? general : read_only,
            .newLayout = to_read_only ? read_only : general,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = image,
            .subresourceRange = {aspect, 0, 1, 0, 1},
        };
    };
    const bool stencil = f.depth_format == vk::Format::eD32SfloatS8Uint || f.depth_format == vk::Format::eD24UnormS8Uint ||
                         f.depth_format == vk::Format::eD16UnormS8Uint;
    const auto depth = stencil ? vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil
                               : vk::ImageAspectFlags{vk::ImageAspectFlagBits::eDepth};
    const std::array barriers = {barrier(f.base.color.image, vk::ImageAspectFlagBits::eColor),
                                 barrier(f.base.depth.image, depth),
                                 barrier(f.base.motion.image, vk::ImageAspectFlagBits::eColor)};
    f.base.cmdbuf.pipelineBarrier2(
        {.imageMemoryBarrierCount = u32(barriers.size()), .pImageMemoryBarriers = barriers.data()});
}
#endif

void Message(uint32_t type, const wchar_t* message) {
    static u32 lines = 0; // one a frame is possible
    if (lines++ > 40) {
        return;
    }
    std::printf("Upscaler: FSR library %s: ", type == FFX_API_MESSAGE_TYPE_ERROR ? "error" : "message");
    for (const wchar_t* c = message ? message : L""; *c; ++c) {
        std::putchar(*c < 128 ? int(*c) : '?'); // (%ls stops at the first one the C locale lacks)
    }
    std::putchar('\n');
    std::fflush(stdout);
}

bool EnvOn(const char* name) {
    const char* v = std::getenv(name);
    return v && v[0] == '1';
}

FfxApiResource Resource(vk::Image image, vk::Format format, u32 width, u32 height, uint32_t usage,
                        uint32_t state) {
    FfxApiResource r{};
    r.resource = reinterpret_cast<void*>(VkImage(image));
    r.description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    r.description.format = ffxApiGetSurfaceFormatVK(VkFormat(format));
    r.description.width = width;
    r.description.height = height;
    r.description.depth = 1;
    r.description.mipCount = 1;
    r.description.flags = FFX_API_RESOURCE_FLAGS_NONE;
    r.description.usage =
        usage | (ffxApiIsDepthFormat(VkFormat(format)) ? FFX_API_RESOURCE_USAGE_DEPTHTARGET : 0u);
#ifndef _WIN32
    if (format == vk::Format::eD32SfloatS8Uint) {
        r.description.usage |= FFX_API_RESOURCE_USAGE_STENCILTARGET; // its views must name the real format
    }
    if (ffxApiIsDepthFormat(VkFormat(format))) {
        r.description.format = FFX_API_SURFACE_FORMAT_R32_FLOAT;
    }
#endif
    r.state = state;
    return r;
}

} // namespace

struct Fsr41Sdk::Impl {
    const Instance& instance;
    Scheduler& scheduler;
    FfxSdk::Library library;
    bool loaded = false;
    std::string problem;
    bool fatal = false;
    u32 failures = 0; ///< dispatch failures in a row
    ffxContext context = nullptr;
    u32 render_width = 0, render_height = 0, out_width = 0, out_height = 0;
    bool hdr = true;
    std::uint64_t provider_id = 0;
    std::string provider_name;
    std::string version;

    Impl(const Instance& instance_, Scheduler& scheduler_) : instance{instance_}, scheduler{scheduler_} {}

    ~Impl() {
        DestroyContext();
        // The loader stays mapped: AMD's runtime may keep driver threads in it (as for the DLSS DLLs).
    }

    void Fail(std::string reason, bool permanent) {
        if (problem != reason || (permanent && !fatal)) {
            std::printf("Upscaler: %s %s: %s\n", Name, permanent ? "unavailable" : "skipped a frame",
                        reason.c_str());
            std::fflush(stdout);
        }
        problem = std::move(reason);
        fatal |= permanent;
    }

    void DestroyContext() {
        if (context) {
            scheduler.Finish(); // the GPU may still use the context's resources
            library.api.DestroyContext(&context, nullptr);
            context = nullptr;
        }
    }

    VkDeviceContext Device() const {
        return VkDeviceContext{VkDevice(instance.GetDevice()), VkPhysicalDevice(instance.GetPhysicalDevice()),
                               VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr};
    }

    bool Load() {
        if (loaded) {
            return library.Ok();
        }
        loaded = true;
        library = FfxSdk::Load(FfxSdk::ConfiguredFolder());
        if (!library.Ok()) {
            Fail(library.problem, true);
            return false;
        }
        std::printf("Upscaler: FSR library %s\n", library.path.c_str());
        // Which FSR builds the SDK has for this GPU and driver.
        VkDeviceContext device = Device();
        std::string error;
        const auto providers = FfxSdk::QueryProviders(library.api, &device, error);
        if (!error.empty()) {
            Fail(error, true);
            return false;
        }
        std::string list;
        for (const auto& p : providers) {
            char id[32];
            std::snprintf(id, sizeof(id), " (id 0x%llx)", static_cast<unsigned long long>(p.id));
            list += (list.empty() ? "" : ", ") + p.name + id;
        }
        std::printf("Upscaler: the FSR library offers %s\n", list.empty() ? "nothing" : list.c_str());
        const FfxSdk::Choice choice = FfxSdk::ChooseProvider(providers, EnvOn("GOW3_FFX_ANY_PROVIDER"));
        if (choice.index < 0) {
            Fail(choice.problem, true);
            return false;
        }
        provider_id = providers[std::size_t(choice.index)].id;
        provider_name = providers[std::size_t(choice.index)].name;
        std::fflush(stdout);
        return true;
    }

    bool CreateContext(u32 rw, u32 rh, u32 ow, u32 oh, bool hdr_input) {
        DestroyContext();
        // The chain as AMD's sample links it: upscale desc -> Vulkan backend -> header version ->
        // the chosen FSR build.
        ffxOverrideVersion override_version{};
        override_version.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
        override_version.versionId = provider_id;
        ffxCreateContextDescUpscaleVersion header_version{};
        header_version.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
        header_version.header.pNext = &override_version.header;
        header_version.version = FFX_UPSCALER_VERSION;
        ffxCreateBackendVKDesc backend{};
        backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
#ifndef _WIN32
        // The library knows the description by its number from before SDK 2.4 (the fields are the same).
        static_assert(sizeof(ffxCreateBackendVKDesc) == sizeof(ffxCreateBackendVKDesc_DEPRECATED));
        backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK_DEPRECATED;
#endif
        backend.header.pNext = &header_version.header;
        backend.deviceContext = Device();
        ffxCreateContextDescUpscale desc{};
        desc.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        desc.header.pNext = &backend.header;
        // As OWL's FSR 3.1: native AA reads the linear HDR scene color with auto exposure; the
        // quality modes the tonemapped frame. Depth is not inverted (no flag either for FSR 3.1).
        desc.flags = hdr_input ? FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE : 0u;
#ifndef _WIN32
        // It asks for an exposure image or this flag; and as today's FSR 4 (v07), which reads both kinds
        // of frame as high dynamic range.
        desc.flags |= FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
#endif
        if (EnvOn("GOW3_FFX_DEBUG")) {
            desc.flags |= FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
        }
        desc.maxRenderSize = {rw, rh};
        desc.maxUpscaleSize = {ow, oh};
        desc.fpMessage = Message;
        const ffxReturnCode_t created = library.api.CreateContext(&context, &desc.header, nullptr);
        if (created != FFX_API_RETURN_OK || !context) {
            context = nullptr;
            Fail("ffxCreateContext failed, " + FfxSdk::ReturnCodeText(created), true);
            return false;
        }
        ffxQueryGetProviderVersion provider{};
        provider.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
        version = library.api.Query(&context, &provider.header) == FFX_API_RETURN_OK && provider.versionName
                      ? provider.versionName
                      : provider_name;
        render_width = rw;
        render_height = rh;
        out_width = ow;
        out_height = oh;
        hdr = hdr_input;
        std::printf("Upscaler: %s on, FSR build %s, %ux%u -> %ux%u (%s)\n", Name, version.c_str(), rw, rh, ow, oh,
                    hdr_input ? "HDR scene color" : "tonemapped frame");
        std::fflush(stdout);
        return true;
    }

    bool Record(const Frame& f) {
        const Fsr4Upscaler::Frame& b = f.base;
        if (fatal || !Load()) {
            return false;
        }
        if (!context || b.render_width != render_width || b.render_height != render_height ||
            b.output.width != out_width || b.output.height != out_height || f.hdr != hdr) {
            if (!CreateContext(b.render_width, b.render_height, b.output.width, b.output.height, f.hdr)) {
                return false;
            }
            std::printf("Upscaler: %s inputs: color %s, depth %s\n", Name, vk::to_string(f.color_format).c_str(),
                        vk::to_string(f.depth_format).c_str());
        }
        ffxDispatchDescUpscale d{};
        d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        d.commandList = reinterpret_cast<void*>(VkCommandBuffer(b.cmdbuf));
        d.color = Resource(b.color.image, f.color_format, b.color.width, b.color.height,
                           FFX_API_RESOURCE_USAGE_READ_ONLY, InputState);
        d.depth = Resource(b.depth.image, f.depth_format, b.depth.width, b.depth.height,
                           FFX_API_RESOURCE_USAGE_READ_ONLY, InputState);
        d.motionVectors = Resource(b.motion.image, vk::Format::eR16G16Sfloat, b.motion.width, b.motion.height,
                                   FFX_API_RESOURCE_USAGE_READ_ONLY, InputState);
        d.output = Resource(b.output.image, vk::Format::eR16G16B16A16Sfloat, b.output.width, b.output.height,
                            FFX_API_RESOURCE_USAGE_UAV, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS);
        // exposure, reactive, transparencyAndComposition: absent (zeroed, null resource).
        d.jitterOffset = {b.jitter[0], b.jitter[1]};
        d.motionVectorScale = {1.0f, 1.0f};
        d.renderSize = {b.render_width, b.render_height};
        d.upscaleSize = {b.output.width, b.output.height};
        d.enableSharpening = b.sharpen && b.sharpness > 0.0f;
        d.sharpness = b.sharpness;
        d.frameTimeDelta = b.frame_ms;
        d.preExposure = 1.0f;
        d.reset = b.reset;
        d.cameraNear = b.near_plane;
        d.cameraFar = b.far_plane;
        d.cameraFovAngleVertical = b.vertical_fov;
        d.viewSpaceToMetersFactor = 1.0f;
        d.flags = 0;
#ifndef _WIN32
        InputsReadOnly(f, true);
#endif
        const ffxReturnCode_t result = library.api.Dispatch(&context, &d.header);
#ifndef _WIN32
        InputsReadOnly(f, false);
#endif
        if (result != FFX_API_RETURN_OK) {
            // One bad frame is skipped; a run of them means it will not work in this session.
            Fail("ffxDispatch failed, " + FfxSdk::ReturnCodeText(result), ++failures >= 30);
            return false;
        }
        failures = 0;
        problem.clear();
        return true;
    }
};

Fsr41Sdk::Fsr41Sdk(const Instance& instance, Scheduler& scheduler)
    : impl{std::make_unique<Impl>(instance, scheduler)} {}

Fsr41Sdk::~Fsr41Sdk() = default;

bool Fsr41Sdk::Record(const Frame& frame) {
    return impl->Record(frame);
}

const std::string& Fsr41Sdk::Problem() const noexcept {
    return impl->problem;
}

bool Fsr41Sdk::Fatal() const noexcept {
    return impl->fatal;
}

const std::string& Fsr41Sdk::Version() const noexcept {
    return impl->version;
}

} // namespace Vulkan
