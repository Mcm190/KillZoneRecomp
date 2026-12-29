// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "gow3_toggles.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <ranges>
#include <vector>
#include "common/assert.h"
#include "video_core/renderer_vulkan/liverpool_to_vk.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_runtime.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/texture_cache/blit_helper.h"
#include "video_core/texture_cache/image.h"
#include "video_core/texture_cache/image_alloc_retry.h"
#include "video_core/texture_cache/upload_pace.h"

#include <vk_mem_alloc.h>

namespace VideoCore {

using namespace Vulkan;

Common::IncrementalIdProvider<u64> Image::global_image_uid{};

static vk::ImageUsageFlags ImageUsageFlags(const Vulkan::Instance& instance,
                                           const ImageInfo& info) {
    vk::ImageUsageFlags usage = vk::ImageUsageFlagBits::eTransferSrc |
                                vk::ImageUsageFlagBits::eTransferDst |
                                vk::ImageUsageFlagBits::eSampled;
    if (!info.props.is_block) {
        if (info.props.is_depth) {
            usage |= vk::ImageUsageFlagBits::eDepthStencilAttachment;
        } else {
            usage |= vk::ImageUsageFlagBits::eColorAttachment;
            if (instance.IsAttachmentFeedbackLoopLayoutSupported()) {
                usage |= vk::ImageUsageFlagBits::eAttachmentFeedbackLoopEXT;
            }
            // Always create images with storage flag to avoid needing re-creation in case of e.g
            // compute clears This sacrifices a bit of performance but is less work. ExtendedUsage
            // flag is also used.
            usage |= vk::ImageUsageFlagBits::eStorage;
        }
    } else {
        // Similarly to above, we specify storage usage. This is typically not supported by
        // compressed formats, but may be used for uncompressed views. In order to satisfy this,
        // we will also specify the extended usage bit.
        usage |= vk::ImageUsageFlagBits::eStorage;
    }

    return usage;
}

static vk::ImageType ConvertImageType(AmdGpu::ImageType type) noexcept {
    switch (type) {
    case AmdGpu::ImageType::Color1D:
    case AmdGpu::ImageType::Color1DArray:
        return vk::ImageType::e1D;
    case AmdGpu::ImageType::Color2D:
    case AmdGpu::ImageType::Color2DMsaa:
    case AmdGpu::ImageType::Color2DArray:
        return vk::ImageType::e2D;
    case AmdGpu::ImageType::Color3D:
        return vk::ImageType::e3D;
    default:
        UNREACHABLE();
    }
}

static vk::FormatFeatureFlags2 FormatFeatureFlags(const vk::ImageUsageFlags usage_flags) {
    vk::FormatFeatureFlags2 feature_flags{};
    if (usage_flags & vk::ImageUsageFlagBits::eTransferSrc) {
        feature_flags |= vk::FormatFeatureFlagBits2::eTransferSrc;
    }
    if (usage_flags & vk::ImageUsageFlagBits::eTransferDst) {
        feature_flags |= vk::FormatFeatureFlagBits2::eTransferDst;
    }
    if (usage_flags & vk::ImageUsageFlagBits::eSampled) {
        feature_flags |= vk::FormatFeatureFlagBits2::eSampledImage;
    }
    if (usage_flags & vk::ImageUsageFlagBits::eColorAttachment) {
        feature_flags |= vk::FormatFeatureFlagBits2::eColorAttachment;
    }
    if (usage_flags & vk::ImageUsageFlagBits::eDepthStencilAttachment) {
        feature_flags |= vk::FormatFeatureFlagBits2::eDepthStencilAttachment;
    }
    // Note: StorageImage is intentionally ignored for now since it is always set, and can mess up
    // compatibility checks.
    return feature_flags;
}

namespace {
// gow3: host images alive by format (VRAM report).
struct ImageMemory {
    std::mutex mutex;
    std::map<u32, std::pair<u64, u64>> by_format; ///< format -> (count, bytes)
    u64 count = 0, bytes = 0;
};
ImageMemory& LiveImages() {
    static ImageMemory memory;
    return memory;
}
void NoteImage(VmaAllocator allocator, VmaAllocation allocation, vk::Format format, bool created) {
    VmaAllocationInfo info{};
    vmaGetAllocationInfo(allocator, allocation, &info);
    auto& m = LiveImages();
    std::scoped_lock lock{m.mutex};
    auto& entry = m.by_format[u32(format)];
    if (created) {
        ++entry.first, entry.second += info.size, ++m.count, m.bytes += info.size;
    } else {
        --entry.first, entry.second -= info.size, --m.count, m.bytes -= info.size;
    }
}
} // namespace

LowVramStats& LowVramCounters() {
    static LowVramStats stats;
    return stats;
}

void ReportImageMemory() {
    if (const auto& low = LowVramCounters(); low.reduced.load() != 0) {
        std::printf("VRAM:   low VRAM mode: %llu images without their top mips (about %llu MiB "
                    "saved), %llu back to full (storage), %llu back to full (copy/clear)\n",
                    (unsigned long long)low.reduced.load(),
                    (unsigned long long)(low.saved_bytes.load() >> 20),
                    (unsigned long long)low.promoted_storage.load(),
                    (unsigned long long)low.promoted_runtime.load());
    }
    auto& m = LiveImages();
    std::vector<std::pair<u64, std::pair<u32, u64>>> formats;
    {
        std::scoped_lock lock{m.mutex};
        std::printf("VRAM:   host images alive %llu, %llu MiB; largest formats:", m.count,
                    (unsigned long long)(m.bytes >> 20));
        for (const auto& [format, entry] : m.by_format) {
            formats.push_back({entry.second, {format, u32(entry.first)}});
        }
    }
    std::sort(formats.rbegin(), formats.rend());
    for (size_t i = 0; i < formats.size() && i < 8; ++i) {
        std::printf(" %s x%u %llu MiB", vk::to_string(vk::Format(formats[i].second.first)).c_str(),
                    formats[i].second.second, (unsigned long long)(formats[i].first >> 20));
    }
    std::printf("\n");
}

UniqueImage::~UniqueImage() {
    if (image) {
        NoteImage(allocator, allocation, image_ci.format, false);
        vmaDestroyImage(allocator, image, allocation);
    }
}

void UniqueImage::Destroy() {
    if (image) {
        NoteImage(allocator, allocation, image_ci.format, false);
        vmaDestroyImage(allocator, image, allocation);
        image = vk::Image{};
        allocation = {};
    }
}

namespace {
// gow3 (vk_vram_budget.h): how often idle memory is given back before an image goes over the
// driver's budget.
std::mutex g_rescue_gate_mutex;
Vulkan::VramBudget::RescueGate g_rescue_gate;

u64 SteadyMs() {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
}

bool EarlyRescueAllowed() {
    if (!Vulkan::VramBudget::g_driver_budget.load(std::memory_order_relaxed)) {
        return false;
    }
    std::scoped_lock lock{g_rescue_gate_mutex};
    return g_rescue_gate.Open(SteadyMs());
}

void NoteEarlyRescue(u64 freed_mb) {
    Vulkan::VramBudget::g_counters.give_backs.fetch_add(1, std::memory_order_relaxed);
    std::scoped_lock lock{g_rescue_gate_mutex};
    g_rescue_gate.Ran(SteadyMs(), freed_mb);
}

// The device memory an image will take, before it is made (Vulkan 1.3); without that call, a
// rough size: 4 bytes a texel, a third more for the mips.
u64 ImageBytes(vk::Device device, const VkImageCreateInfo& ci) {
    if (const auto fn = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceImageMemoryRequirements) {
        const VkDeviceImageMemoryRequirements info = {
            .sType = VK_STRUCTURE_TYPE_DEVICE_IMAGE_MEMORY_REQUIREMENTS,
            .pCreateInfo = &ci,
        };
        VkMemoryRequirements2 requirements = {.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2};
        fn(static_cast<VkDevice>(device), &info, &requirements);
        return requirements.memoryRequirements.size;
    }
    const u64 texels = u64(ci.extent.width) * ci.extent.height * ci.extent.depth * ci.arrayLayers;
    return ci.mipLevels > 1 ? texels * 4 * 4 / 3 : texels * 4;
}
} // namespace

void UniqueImage::Create(const vk::ImageCreateInfo& image_ci) {
    this->image_ci = image_ci;
    ASSERT(!image);
    const VmaAllocationCreateInfo alloc_ci = {
        .flags = VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
        .requiredFlags = 0,
        .preferredFlags = 0,
        .pool = VK_NULL_HANDLE,
        .pUserData = nullptr,
    };

    // gow3: GOW3_SHADOW_LOG=1 prints the square depth images (the sun shadow maps) as they are
    // made, so a log shows the real shadow map size at every shadow_quality level.
    if (image_ci.format == vk::Format::eD32Sfloat && image_ci.extent.width == image_ci.extent.height &&
        image_ci.extent.width >= 512) {
        static const bool shadow_log = [] {
            const char* value = std::getenv("GOW3_SHADOW_LOG");
            return value && value[0] == '1';
        }();
        static std::atomic<u32> shadow_reports{0};
        if (shadow_log && shadow_reports.fetch_add(1, std::memory_order_relaxed) < 16) {
            std::printf("Shadow image: D32Sfloat %ux%u, %u layer(s), %u mip(s)\n",
                        image_ci.extent.width, image_ci.extent.height, image_ci.arrayLayers,
                        image_ci.mipLevels);
        }
    }
    const VkImageCreateInfo image_ci_unsafe = static_cast<VkImageCreateInfo>(image_ci);
    VkImage unsafe_image{};
    VmaAllocationInfo alloc_info{};
    VkResult result = VK_SUCCESS;
    // Inside the driver's budget first; over it when that is refused (Windows' budget moves with the
    // other programs open: let the driver page to system memory instead of closing the game); and
    // only then (issue #18, 4K on an 8 GB card) give back idle staging blocks and idle images, wait
    // for the GPU and try both once more. Before, a second refusal was the end of the game.
    // gow3 (vk_vram_budget.h): where the budget is the driver's own, the give-back comes first,
    // now and then: going over the budget is what makes the driver move memory out and stall.
    bool rescued = false;
    bool over_tried = false;
    bool early_rescue = false;
    // gow3 (vk_vram_budget.h): the game's own check (the allocator is not told the budget, so it
    // keeps pooling). Only near the limit is the image's size asked at all.
    namespace Budget = Vulkan::VramBudget;
    const bool own_check = Budget::OwnCheck();
    bool own_over = false;
    if (own_check) {
        // Counted in the stall diagnostics' image allocation time like the timed call below: near
        // the limit this asks the driver for the image's size and may give idle memory back first
        // (that give-back was inside the timed call before the game had its own check).
        Gow3Stats::Timer check_timer{Gow3Stats::t_image_alloc};
        auto reading = Budget::CurrentReading();
        if (reading.known && Budget::Room(reading) < Budget::ReadingCache::NearRoom) {
            const u64 size = ImageBytes(device, image_ci_unsafe);
            auto step = Budget::BeforeTaking(reading, size, EarlyRescueAllowed());
            if (step == Budget::Before::GiveBackFirst) {
                step = Budget::Before::TakeOver;
                if (const auto& rescue = ImageAllocRetry::Rescue()) {
                    rescued = true;
                    early_rescue = true;
                    const u64 freed = rescue();
                    NoteEarlyRescue(freed);
                    static std::atomic<u32> own_reports{0};
                    if (own_reports.fetch_add(1, std::memory_order_relaxed) < 20) {
                        std::printf("VRAM: image %ux%u (%llu MiB) does not fit the driver's "
                                    "budget: gave back %llu MiB of idle staging and images first\n",
                                    image_ci.extent.width, image_ci.extent.height,
                                    (unsigned long long)(size >> 20), (unsigned long long)freed);
                        std::fflush(stdout);
                    }
                    reading = Budget::CurrentReading(true);
                    if (Budget::Fits(reading, size)) {
                        step = Budget::Before::Take;
                    }
                }
            }
            own_over = step == Budget::Before::TakeOver;
        }
    }
    const auto outcome = [&] {
      Gow3Stats::Timer alloc_timer{Gow3Stats::t_image_alloc};
      return ImageAllocRetry::Allocate(
        [&](bool within_budget) {
            over_tried = over_tried || !within_budget;
            VmaAllocationCreateInfo try_ci = alloc_ci;
            if (!within_budget) {
                try_ci.flags &= ~VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT;
            }
            const auto call_start = Gow3Stats::enabled ? std::chrono::steady_clock::now()
                                                       : std::chrono::steady_clock::time_point{};
            result = ImageAllocRetry::ForcedFailure()
                         ? VK_ERROR_OUT_OF_DEVICE_MEMORY
                         : vmaCreateImage(allocator, &image_ci_unsafe, &try_ci, &unsafe_image,
                                          &allocation, &alloc_info);
            if (Gow3Stats::enabled) {
                const u64 ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                   std::chrono::steady_clock::now() - call_start)
                                   .count();
                if (ns > 250'000) {
                    Gow3Stats::image_alloc_slow.fetch_add(1, std::memory_order_relaxed);
                    Gow3Stats::t_image_alloc_slow.fetch_add(ns, std::memory_order_relaxed);
                }
            }
            return ImageAllocRetry::Step{result == VK_SUCCESS, result == VK_ERROR_OUT_OF_DEVICE_MEMORY};
        },
        [&] {
            const auto& rescue = ImageAllocRetry::Rescue();
            if (!rescue) {
                return false;
            }
            rescued = true;
            const u64 freed = rescue();
            if (!over_tried) {
                early_rescue = true;
                NoteEarlyRescue(freed);
                static std::atomic<u32> early_reports{0};
                if (early_reports.fetch_add(1, std::memory_order_relaxed) < 20) {
                    std::printf("VRAM: image %ux%u does not fit the driver's budget: gave back %llu "
                                "MiB of idle staging and images first\n",
                                image_ci.extent.width, image_ci.extent.height,
                                (unsigned long long)freed);
                }
            } else {
                std::printf("VRAM: image %ux%u refused twice: gave back %llu MiB of idle staging and "
                            "images, trying again\n",
                            image_ci.extent.width, image_ci.extent.height,
                            (unsigned long long)freed);
            }
            std::fflush(stdout);
            return true;
        },
        [own_check] { return !own_check && EarlyRescueAllowed(); });
    }();
    if (result == VK_SUCCESS) {
        auto& counters = Vulkan::VramBudget::g_counters;
        if (own_check) {
            if (own_over) {
                counters.images_over.fetch_add(1, std::memory_order_relaxed);
                counters.images_over_bytes.fetch_add(alloc_info.size, std::memory_order_relaxed);
            } else if (early_rescue) {
                counters.images_made_room.fetch_add(1, std::memory_order_relaxed);
            }
        } else if (outcome == ImageAllocRetry::Outcome::OverBudget ||
            outcome == ImageAllocRetry::Outcome::RecoveredOver) {
            counters.images_over.fetch_add(1, std::memory_order_relaxed);
            counters.images_over_bytes.fetch_add(alloc_info.size, std::memory_order_relaxed);
        } else if (outcome == ImageAllocRetry::Outcome::RecoveredWithin && early_rescue) {
            counters.images_made_room.fetch_add(1, std::memory_order_relaxed);
        }
    }
    if (outcome != ImageAllocRetry::Outcome::Within) {
        static std::atomic<u32> reports{0};
        if (reports.fetch_add(1, std::memory_order_relaxed) < 20) {
            const char* what = outcome == ImageAllocRetry::Outcome::OverBudget ? "over it instead"
                               : outcome == ImageAllocRetry::Outcome::RecoveredWithin
                                   ? "inside it after giving memory back"
                               : outcome == ImageAllocRetry::Outcome::RecoveredOver
                                   ? "over it after giving memory back"
                                   : (rescued ? "failed after giving memory back" : "failed too");
            std::printf("VRAM: image %ux%u refused by the budget; %s\n", image_ci.extent.width,
                        image_ci.extent.height, what);
        }
    }
    ASSERT_MSG(result == VK_SUCCESS, "Failed allocating image with error {}",
               vk::to_string(vk::Result{result}));
    image = vk::Image{unsafe_image};
    size_bytes = alloc_info.size;
    NoteImage(allocator, allocation, image_ci.format, true);
}

Image::Image(const Vulkan::Instance& instance, Vulkan::Runtime& runtime_,
             Common::SlotVector<ImageView>& slot_image_views_, const ImageInfo& info_)
    : guest_begin{info_.guest_address}, guest_end{info_.guest_address + info_.guest_size},
      info{info_}, runtime{&runtime_}, slot_image_views{&slot_image_views_} {
    Gow3Stats::Timer timer{Gow3Stats::t_image_create};
    if (info.pixel_format == vk::Format::eUndefined) {
        return;
    }

    image_uid = global_image_uid.Next();
    mip_hashes.resize(info.resources.levels);
    vk::ImageCreateFlags flags{vk::ImageCreateFlagBits::eMutableFormat |
                               vk::ImageCreateFlagBits::eExtendedUsage};
    if (info.props.is_volume) {
        flags |= vk::ImageCreateFlagBits::e2DArrayCompatible;
        if (instance.Is2dViewOf3dSupported()) {
            flags |= vk::ImageCreateFlagBits::e2DViewCompatibleEXT;
        }
    }
    if (info.props.is_block && instance.IsBlockTexelViewSupported()) {
        flags |= vk::ImageCreateFlagBits::eBlockTexelViewCompatible;
    }

    usage_flags = ImageUsageFlags(instance, info);
    format_features = FormatFeatureFlags(usage_flags);
    if (info.props.is_depth) {
        aspect_mask = vk::ImageAspectFlagBits::eDepth;
        if (info.props.has_stencil) {
            aspect_mask |= vk::ImageAspectFlagBits::eStencil;
        }
    }

    // gow3 (Low VRAM mode): a big block-compressed 2D texture leaves out its top mip levels, so
    // the device image holds at most Instance::GetLowVramMaxDim() texels per side. Guest mip m
    // is device mip m - host_mip_base (uploads, views and barriers translate; anything that
    // needs the whole image makes it full again: Runtime::PromoteImage).
    const bool reducible = info.props.is_block && !info.props.is_depth && !info.props.is_volume &&
                           info.type == AmdGpu::ImageType::Color2D && info.resources.layers == 1 &&
                           info.num_samples == 1 && info.guest_samples == 1;
    const u32 cap = instance.GetLowVramMaxDim();
    if (cap == 0 && reducible) {
        // gow3 (paced uploads, upload_pace.h): outside Low VRAM mode the same kind of image leaves
        // its top levels out for a few frames when this frame has copied its budget already.
        if (const u64 budget = UploadPace::Budget(); budget != 0) {
            auto& pace = UploadPace::Shared();
            if (pace.allowed.load(std::memory_order_relaxed)) {
                const u64 copied = pace.frame_bytes.load(std::memory_order_relaxed) +
                                   pace.tick_bytes.load(std::memory_order_relaxed);
                const u32 base = UploadPace::PutOffLevels(
                    budget, copied, info.guest_size, info.resources.levels, UploadPace::Levels(),
                    [&](u32 m) { return info.mips_layout[m].size; });
                if (base != 0) {
                    host_mip_base = static_cast<u8>(base);
                    paced_upload = true;
                    pace.reduced.fetch_add(1, std::memory_order_relaxed);
                    pace.put_off_bytes.fetch_add(info.mips_layout[base].offset,
                                                 std::memory_order_relaxed);
                }
            }
        }
    }
    if (cap != 0 && reducible) {
        u32 base = 0;
        while (base + 4 < info.resources.levels &&
               (std::max(info.size.width, info.size.height) >> base) > cap) {
            ++base;
        }
        host_mip_base = static_cast<u8>(base);
        if (base != 0) {
            u64 saved = 0;
            for (u32 m = 0; m < base; ++m) {
                saved += info.mips_layout[m].size;
            }
            auto& low = LowVramCounters();
            low.reduced.fetch_add(1, std::memory_order_relaxed);
            low.saved_bytes.fetch_add(saved, std::memory_order_relaxed);
        }
    }

    constexpr auto tiling = vk::ImageTiling::eOptimal;
    const auto supported_format = instance.GetSupportedFormat(info.pixel_format, format_features);
    vk::PhysicalDeviceImageFormatInfo2 format_info{
        .format = supported_format,
        .type = ConvertImageType(info.type),
        .tiling = tiling,
        .usage = usage_flags,
        .flags = flags,
    };
    auto image_format_properties = [&] {
        Gow3Stats::Timer query_timer{Gow3Stats::t_image_query};
        return instance.GetPhysicalDevice().getImageFormatProperties2(format_info);
    }();
    // gow3: storage usage is speculative (see ImageUsageFlags). Drivers that refuse it for a
    // format (AMD's Windows driver for BC6H) get the image without it: creating the unsupported
    // combination anyway loses the device a few frames later.
    if (image_format_properties.result == vk::Result::eErrorFormatNotSupported &&
        (usage_flags & vk::ImageUsageFlagBits::eStorage)) {
        format_info.usage = usage_flags & ~vk::ImageUsageFlagBits::eStorage;
        image_format_properties = instance.GetPhysicalDevice().getImageFormatProperties2(format_info);
        if (image_format_properties.result == vk::Result::eSuccess) {
            usage_flags = format_info.usage;
            format_features = FormatFeatureFlags(usage_flags);
        } else {
            format_info.usage = usage_flags;
        }
    }
    if (image_format_properties.result == vk::Result::eErrorFormatNotSupported) {
        LOG_ERROR(Render_Vulkan, "image format {} type {} is not supported (flags {}, usage {})",
                  vk::to_string(supported_format), vk::to_string(format_info.type),
                  vk::to_string(format_info.flags), vk::to_string(format_info.usage));
    }
    supported_samples = image_format_properties.result == vk::Result::eSuccess
                            ? image_format_properties.value.imageFormatProperties.sampleCounts
                            : vk::SampleCountFlagBits::e1;

    // gow3 (issue #29): the first image of each format this GPU cannot use as the image needs
    // (Instance::CollectImageFormatInfo lists the formats; this says which ones the game makes,
    // when, and how big). An image made anyway reads and renders undefined values.
    vk::FormatFeatureFlags2 missing{};
    if (!instance.IsFormatSupported(supported_format, format_features)) {
        for (u64 bit = 1; bit != 0 && bit <= u64(VkFormatFeatureFlags2(format_features)); bit <<= 1) {
            const auto flag = vk::FormatFeatureFlags2(VkFormatFeatureFlags2(bit));
            if ((format_features & flag) && !instance.IsFormatSupported(supported_format, flag)) {
                missing |= flag;
            }
        }
    }
    if (missing) {
        static std::mutex logged_mutex;
        static std::vector<vk::Format> logged;
        std::scoped_lock lock{logged_mutex};
        if (logged.size() < 16 &&
            std::find(logged.begin(), logged.end(), supported_format) == logged.end()) {
            logged.push_back(supported_format);
            std::printf("Image format: first %s image %ux%u (%s, guest 0x%llx) needs %s that this "
                        "GPU lacks\n",
                        vk::to_string(supported_format).c_str(), info.size.width, info.size.height,
                        info.props.is_depth ? "depth" : "colour",
                        static_cast<unsigned long long>(info.guest_address),
                        vk::to_string(missing).c_str());
            std::fflush(stdout);
        }
    }

    const vk::ImageCreateInfo image_ci = {
        .flags = flags,
        .imageType = ConvertImageType(info.type),
        .format = supported_format,
        .extent{
            .width = std::max(info.size.width >> host_mip_base, 1u),
            .height = std::max(info.size.height >> host_mip_base, 1u),
            .depth = info.size.depth,
        },
        .mipLevels = HostLevels(),
        .arrayLayers = static_cast<u32>(info.resources.layers),
        .samples = LiverpoolToVK::NumSamples(info.num_samples, supported_samples),
        .tiling = tiling,
        .usage = usage_flags,
        .initialLayout = vk::ImageLayout::eUndefined,
    };

    backing = &backing_images.emplace_back();
    backing->num_samples = info.num_samples;
    backing->image = UniqueImage{instance.GetDevice(), instance.GetAllocator()};
    backing->image.Create(image_ci);

    Gow3Stats::Timer name_timer{Gow3Stats::t_object_name};
    Vulkan::SetObjectName(instance.GetDevice(), GetImage(),
                          "Image {}x{}x{} {} {} {:#x}:{:#x} L:{} M:{} S:{}", info.size.width,
                          info.size.height, info.size.depth, AmdGpu::NameOf(info.tile_mode),
                          vk::to_string(info.pixel_format), info.guest_address, info.guest_size,
                          info.resources.layers, info.resources.levels, info.num_samples);
}

Image::~Image() = default;

ImageView& Image::FindView(const ImageViewInfo& view_info, bool ensure_guest_samples) {
    if (ensure_guest_samples && backing->num_samples > 1 != info.num_samples > 1) {
        runtime->SetBackingSamples(this, info.num_samples);
    }
    const auto& view_infos = backing->image_view_infos;
    if (backing->last_view < view_infos.size() && view_infos[backing->last_view] == view_info) {
        return (*slot_image_views)[backing->image_view_ids[backing->last_view]];
    }
    const auto it = std::ranges::find(view_infos, view_info);
    if (it != view_infos.end()) {
        backing->last_view = static_cast<u32>(std::distance(view_infos.begin(), it));
        const auto view_id = backing->image_view_ids[backing->last_view];
        return (*slot_image_views)[view_id];
    }
    Gow3Stats::Timer view_timer{Gow3Stats::t_image_view};
    const auto view_id = slot_image_views->insert(runtime->GetInstance(), view_info, *this);
    backing->image_view_infos.emplace_back(view_info);
    backing->image_view_ids.emplace_back(view_id);
    return (*slot_image_views)[view_id];
}

void Image::GetBarriers(Barriers& barriers, vk::ImageLayout dst_layout, vk::AccessFlags2 dst_mask,
                        vk::PipelineStageFlags2 dst_stage,
                        std::optional<SubresourceRange> subres_range) {
    auto& last_state = backing->state;
    auto& subresource_states = backing->subresource_states;

    // gow3 (Low VRAM mode): ranges come in guest levels; the device image starts at host_mip_base
    // (a range that only covers the left-out levels reads the device image's first one).
    SubresourceExtent host_resources = info.resources;
    host_resources.levels = HostLevels();
    if (subres_range && host_mip_base != 0) {
        const u32 first = subres_range->base.level;
        const u32 last = first + subres_range->extent.levels;
        const u32 host_first = first > host_mip_base ? first - host_mip_base : 0;
        const u32 host_last = last > host_mip_base ? last - host_mip_base : 1;
        subres_range->base.level = host_first;
        subres_range->extent.levels = host_last - host_first;
    }

    const bool needs_partial_transition =
        subres_range &&
        (subres_range->base != SubresourceBase{} || subres_range->extent != host_resources);
    const bool partially_transited = !subresource_states.empty();

    if (needs_partial_transition || partially_transited) {
        if (!partially_transited) {
            subresource_states.resize(host_resources.levels * info.resources.layers);
            std::fill(subresource_states.begin(), subresource_states.end(), last_state);
        }

        // In case of partial transition, we need to change the specified subresources only.
        // Otherwise all subresources need to be set to the same state so we can use a full
        // resource transition for the next time.
        const auto mips =
            needs_partial_transition
                ? std::ranges::views::iota(subres_range->base.level,
                                           subres_range->base.level + subres_range->extent.levels)
                : std::views::iota(0u, host_resources.levels);
        const auto layers =
            needs_partial_transition
                ? std::ranges::views::iota(subres_range->base.layer,
                                           subres_range->base.layer + subres_range->extent.layers)
                : std::views::iota(0u, info.resources.layers);

        for (u32 mip : mips) {
            for (u32 layer : layers) {
                // NOTE: these loops may produce a lot of small barriers.
                // If this becomes a problem, we can optimize it by merging adjacent barriers.
                const auto subres_idx = mip * info.resources.layers + layer;
                ASSERT(subres_idx < subresource_states.size());
                auto& state = subresource_states[subres_idx];

                constexpr auto write_flags = vk::AccessFlagBits2::eTransferWrite |
                                             vk::AccessFlagBits2::eShaderWrite |
                                             vk::AccessFlagBits2::eMemoryWrite;
                const bool is_write = static_cast<bool>(state.access_mask & write_flags);
                if (state.layout != dst_layout || state.access_mask != dst_mask || is_write) {
                    barriers.emplace_back(vk::ImageMemoryBarrier2{
                        .srcStageMask = state.pl_stage,
                        .srcAccessMask = state.access_mask,
                        .dstStageMask = dst_stage,
                        .dstAccessMask = dst_mask,
                        .oldLayout = state.layout,
                        .newLayout = dst_layout,
                        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                        .image = GetImage(),
                        .subresourceRange{
                            .aspectMask = aspect_mask,
                            .baseMipLevel = mip,
                            .levelCount = 1,
                            .baseArrayLayer = layer,
                            .layerCount = 1,
                        },
                    });
                    state.layout = dst_layout;
                    state.access_mask = dst_mask;
                    state.pl_stage = dst_stage;
                }
            }
        }

        if (!needs_partial_transition) {
            subresource_states.clear();
        }
    } else { // Full resource transition
        constexpr auto write_flags = vk::AccessFlagBits2::eTransferWrite |
                                     vk::AccessFlagBits2::eShaderWrite |
                                     vk::AccessFlagBits2::eMemoryWrite;
        const bool is_write = static_cast<bool>(last_state.access_mask & write_flags);
        if (last_state.layout == dst_layout && last_state.access_mask == dst_mask && !is_write) {
            return;
        }

        barriers.emplace_back(vk::ImageMemoryBarrier2{
            .srcStageMask = last_state.pl_stage,
            .srcAccessMask = last_state.access_mask,
            .dstStageMask = dst_stage,
            .dstAccessMask = dst_mask,
            .oldLayout = last_state.layout,
            .newLayout = dst_layout,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = GetImage(),
            .subresourceRange{
                .aspectMask = aspect_mask,
                .baseMipLevel = 0,
                .levelCount = VK_REMAINING_MIP_LEVELS,
                .baseArrayLayer = 0,
                .layerCount = VK_REMAINING_ARRAY_LAYERS,
            },
        });
    }

    last_state.layout = dst_layout;
    last_state.access_mask = dst_mask;
    last_state.pl_stage = dst_stage;
}

} // namespace VideoCore
