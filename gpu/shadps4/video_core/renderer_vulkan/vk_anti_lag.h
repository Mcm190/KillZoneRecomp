// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4): AMD Anti-Lag 2 (VK_AMD_anti_lag), beside NVIDIA Reflex (vk_low_latency.h).
// The logic is gow3_anti_lag.h; this file connects it to the device, the settings and the flips.
//
// anti_lag in settings.ini / GOW3_ANTI_LAG: 0 off (default), 1 on. Live.
// GOW3_ANTI_LAG_EXT=0: do not enable the extension at all (as if the driver had none).
// GOW3_ANTI_LAG_LIMIT=0: Anti-Lag 2 without its own frame limiter (OWL's present thread only).
// GOW3_ANTI_LAG_LOG=1: the "Anti-Lag 2:" statistics line every 5 s instead of every 30 s.

#pragma once

#include "common/types.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Vulkan::AntiLag {

/// Instance: VK_AMD_anti_lag with antiLag was enabled on this device.
void SetSupported(vk::Device device);
/// Instance: the device has no VK_AMD_anti_lag (game.log line with the setting, which is ignored).
void LogUnavailable();
bool Supported();
/// Present thread: the game-frame limit now in force (0 = none).
void SetFrameLimit(u32 fps);

/// Guest thread, at each flip before handing it over.
void BeginGuestFlip();
/// Guest thread, after the flip (ok: accepted): the INPUT call for the next frame (may sleep).
void EndGuestFlip(bool ok);
/// GPU thread: the oldest pending flip was submitted. Its frame id (0 none).
u64 OnFlipSubmitted();

/// Swap thread: the frame id of the game frame about to be presented.
void SetNextPresentId(u64 id);
/// Swap thread: right before vkQueuePresentKHR of the game frame's own image.
void BeforeGamePresent();

} // namespace Vulkan::AntiLag
