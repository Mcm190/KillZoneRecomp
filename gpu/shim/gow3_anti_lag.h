// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// gow3 (OWL 1.4): AMD Anti-Lag 2 through VK_AMD_anti_lag. Written from the Vulkan registry text
// (VK_AMD_anti_lag revision 1); see owl-tools research ANTILAG2-DESIGN.md.
//
// vkAntiLagUpdateAMD is called twice per game frame with the same frame index:
//   INPUT   on the guest thread when its previous flip returns, right before the game reads the pad
//           and mouse for the next frame (the driver may sleep in this call: that wait is the
//           latency it removes, so the game reads input later and closer to the GPU);
//   PRESENT on the swap thread right before vkQueuePresentKHR of that frame's own image.
// Generated (frame generation) images get no PRESENT call: the extension has no flag for them, and
// they do not carry that frame's input. Loading screens with the limit lifted (most of their frames
// are never presented) and the setting turned off send one OFF call, then nothing.
//
// No Vulkan device here: the entry point is a function pointer (tests/test_anti_lag.cpp mocks it).
// Without the extension (NVIDIA, Intel, older AMD drivers) Attach is never called and every entry
// is one relaxed atomic load.

#include <vulkan/vulkan_core.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <mutex>

namespace Gow3AntiLag {

using Clock = std::chrono::steady_clock;

/// What the driver was asked last (for the in-game page and the log).
enum class Applied { None, On, Off };

class Controller {
public:
    /// After device creation, only when VK_AMD_anti_lag and its antiLag feature are enabled.
    void Attach(VkDevice dev, PFN_vkAntiLagUpdateAMD fn) {
        std::scoped_lock lock{mutex};
        device = dev;
        update = fn;
        available.store(fn != nullptr, std::memory_order_release);
    }

    bool Available() const {
        return available.load(std::memory_order_relaxed);
    }

    /// Guest thread, at each flip before handing it over: the current frame goes to the GPU thread.
    void FrameEnd() {
        if (!Available()) {
            return;
        }
        std::scoped_lock lock{mutex};
        if (pending.size() >= 16) {
            pending.pop_front();
        }
        pending.push_back(frame_id);
    }

    /// Guest thread, after the flip was handed over (ok: accepted). want_on: the setting; loading:
    /// a loading screen with its limit lifted; max_fps: the game-frame limit (0 none) for the
    /// driver's own limiter. Starts the next frame: the INPUT call, which may sleep.
    void FrameStart(bool ok, bool want_on, bool loading, uint32_t max_fps) {
        if (!Available()) {
            return;
        }
        const bool on = want_on && !loading;
        uint64_t id = 0;
        {
            std::scoped_lock lock{mutex};
            if (!ok) {
                // Not handed over: the frame goes on with its id.
                if (!pending.empty() && pending.back() == frame_id) {
                    pending.pop_back();
                }
                return;
            }
            ++frame_id;
            if (on) {
                if (applied != Applied::On || max_fps != applied_fps) {
                    std::printf("Anti-Lag 2: on, frame limit %u FPS (VK_AMD_anti_lag)\n", max_fps);
                    std::fflush(stdout);
                }
                if (applied != Applied::On) {
                    first_on_id = frame_id;
                    report_at = Clock::now() + ReportPeriod();
                    ResetStats();
                }
                applied = Applied::On;
                applied_fps = max_fps;
                id = frame_id;
            } else if (applied == Applied::On) {
                applied = Applied::Off;
                first_on_id = 0;
                const VkAntiLagDataAMD data{.sType = VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD, .pNext = nullptr,
                                            .mode = VK_ANTI_LAG_MODE_OFF_AMD,
                                            .maxFPS = 0,
                                            .pPresentationInfo = nullptr};
                update(device, &data);
                ++off_calls;
                std::printf("Anti-Lag 2: off%s\n", want_on ? " during the loading screen" : "");
                std::fflush(stdout);
                return;
            } else {
                return;
            }
        }
        // Outside the lock: the driver may sleep here, and the swap thread must not wait for it.
        const VkAntiLagPresentationInfoAMD info{.sType = VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD,
                                                .pNext = nullptr,
                                                .stage = VK_ANTI_LAG_STAGE_INPUT_AMD,
                                                .frameIndex = id};
        const VkAntiLagDataAMD data{.sType = VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD, .pNext = nullptr,
                                    .mode = VK_ANTI_LAG_MODE_ON_AMD,
                                    .maxFPS = max_fps,
                                    .pPresentationInfo = &info};
        const auto start = Clock::now();
        update(device, &data);
        const auto now = Clock::now();
        const double ms = std::chrono::duration<double, std::milli>(now - start).count();
        std::scoped_lock lock{mutex};
        ++input_calls;
        waited_ms += ms;
        worst_ms = std::max(worst_ms, ms);
        if (now >= report_at) {
            Report(now);
        }
    }

    /// GPU thread: the oldest flipped frame's commands were submitted. Its frame id (0 none).
    uint64_t FlipSubmitted() {
        if (!Available()) {
            return 0;
        }
        std::scoped_lock lock{mutex};
        if (pending.empty()) {
            return 0;
        }
        const uint64_t id = pending.front();
        pending.pop_front();
        return id;
    }

    /// Swap thread: the frame id of the game frame about to be presented (0: none, or reused).
    void SetNextPresent(uint64_t id) {
        next_present.store(id, std::memory_order_relaxed);
    }

    /// Swap thread, right before vkQueuePresentKHR of a game frame's own image (not a generated
    /// one). Sends PRESENT only for a frame whose INPUT went out with Anti-Lag on, once, in order.
    void BeforeGamePresent() {
        if (!Available()) {
            return;
        }
        const uint64_t id = next_present.exchange(0, std::memory_order_relaxed);
        uint32_t fps;
        {
            std::scoped_lock lock{mutex};
            if (!id || applied != Applied::On || !first_on_id || id < first_on_id ||
                id <= last_present_id) {
                return;
            }
            last_present_id = id;
            fps = applied_fps;
            ++present_calls;
        }
        const VkAntiLagPresentationInfoAMD info{.sType = VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD,
                                                .pNext = nullptr,
                                                .stage = VK_ANTI_LAG_STAGE_PRESENT_AMD,
                                                .frameIndex = id};
        const VkAntiLagDataAMD data{.sType = VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD, .pNext = nullptr,
                                    .mode = VK_ANTI_LAG_MODE_ON_AMD,
                                    .maxFPS = fps,
                                    .pPresentationInfo = &info};
        update(device, &data);
    }

    Applied State() {
        std::scoped_lock lock{mutex};
        return applied;
    }

    /// Seconds between "Anti-Lag 2:" statistics lines while it is on (GOW3_ANTI_LAG_LOG=1: 5 s).
    void SetReportSeconds(int seconds) {
        report_seconds = std::max(1, seconds);
    }

    // For tests.
    uint64_t InputCalls() {
        std::scoped_lock lock{mutex};
        return total_input + input_calls;
    }
    uint64_t PresentCalls() {
        std::scoped_lock lock{mutex};
        return total_present + present_calls;
    }
    uint64_t OffCalls() {
        std::scoped_lock lock{mutex};
        return off_calls;
    }

private:
    Clock::duration ReportPeriod() const {
        return std::chrono::seconds(report_seconds);
    }

    void ResetStats() {
        total_input += input_calls;
        total_present += present_calls;
        input_calls = present_calls = 0;
        waited_ms = worst_ms = 0;
    }

    /// Caller holds mutex.
    void Report(Clock::time_point now) {
        if (input_calls) {
            std::printf("Anti-Lag 2: on, %llu frames: the driver held the game %.2f ms per frame "
                        "before input (worst %.2f), %llu present markers\n",
                        static_cast<unsigned long long>(input_calls), waited_ms / double(input_calls),
                        worst_ms, static_cast<unsigned long long>(present_calls));
            std::fflush(stdout);
        }
        ResetStats();
        report_at = now + ReportPeriod();
    }

    std::atomic<bool> available{false};
    std::atomic<uint64_t> next_present{0};
    std::mutex mutex;
    VkDevice device = VK_NULL_HANDLE;
    PFN_vkAntiLagUpdateAMD update = nullptr;
    uint64_t frame_id = 1;        // the frame the guest is simulating
    uint64_t first_on_id = 0;     // first frame whose INPUT went out with Anti-Lag on (0: off)
    uint64_t last_present_id = 0; // last frame given a PRESENT call
    std::deque<uint64_t> pending; // flipped by the guest, not yet submitted by the GPU thread
    Applied applied = Applied::None;
    uint32_t applied_fps = 0;
    int report_seconds = 30;
    Clock::time_point report_at{};
    uint64_t input_calls = 0, present_calls = 0, off_calls = 0;
    uint64_t total_input = 0, total_present = 0;
    double waited_ms = 0, worst_ms = 0;
};

} // namespace Gow3AntiLag
