// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4): AMD Anti-Lag 2 (VK_AMD_anti_lag); see vk_anti_lag.h and gow3_anti_lag.h.

// First: vk_common.h sets the Vulkan defines (beta extensions) before vulkan_core.h is read.
#include "video_core/renderer_vulkan/vk_anti_lag.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>

#include "gow3_anti_lag.h"
#include "gow3_pacing.h"
#include "gow3_settings.h"

namespace Vulkan::AntiLag {
namespace {

Gow3AntiLag::Controller controller;
std::atomic<u32> frame_limit{0};

bool OwnLimit() {
    static const bool own = [] {
        const char* env = std::getenv("GOW3_ANTI_LAG_LIMIT");
        return !(env && env[0] == '0');
    }();
    return own;
}

} // namespace

void SetSupported(vk::Device dev) {
    const auto fn = VULKAN_HPP_DEFAULT_DISPATCHER.vkAntiLagUpdateAMD;
    const char* log = std::getenv("GOW3_ANTI_LAG_LOG");
    controller.SetReportSeconds(log && log[0] == '1' ? 5 : 30);
    controller.Attach(static_cast<VkDevice>(dev), fn);
    Gow3Settings::Get().anti_lag_supported = fn != nullptr;
    std::printf("Anti-Lag 2: %s (VK_AMD_anti_lag), setting %s\n", fn ? "available" : "unavailable",
                Gow3Settings::Get().anti_lag ? "on" : "off");
    std::fflush(stdout);
}

void LogUnavailable() {
    std::printf("Anti-Lag 2: unavailable (no VK_AMD_anti_lag on this GPU or driver), setting %s\n",
                Gow3Settings::Get().anti_lag ? "on (ignored)" : "off");
    std::fflush(stdout);
}

bool Supported() {
    return controller.Available();
}

void SetFrameLimit(u32 fps) {
    frame_limit.store(fps, std::memory_order_relaxed);
}

void BeginGuestFlip() {
    controller.FrameEnd();
}

void EndGuestFlip(bool ok) {
    if (!controller.Available()) {
        return;
    }
    controller.FrameStart(ok, Gow3Settings::Get().anti_lag.load(std::memory_order_relaxed) != 0,
                          Gow3Pacing::loading_uncapped.load(std::memory_order_relaxed),
                          OwnLimit() ? frame_limit.load(std::memory_order_relaxed) : 0u);
}

u64 OnFlipSubmitted() {
    return controller.FlipSubmitted();
}

void SetNextPresentId(u64 id) {
    controller.SetNextPresent(id);
}

void BeforeGamePresent() {
    controller.BeforeGamePresent();
}

} // namespace Vulkan::AntiLag
