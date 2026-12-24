// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: "GPU busy" lines in game.log (issue #22): how long the GPU actually works per frame,
// next to the frame time of the Pacing lines, so a log tells a GPU limit (busy close to the
// frame time) from a CPU limit (busy well below it). The GOW3_GPU_PROFILE totals cannot: they
// run from the first timestamp of a frame to the last and include the GPU waiting for work.
//
// Each command buffer gets a timestamp where it starts and one where it ends (all commands, so
// a start waits for the previous submission's work: the pairs never overlap). Their sum is the
// time the GPU spent on submitted work; the gaps between submissions are not counted. Results
// are read without waiting, every 100 ms, from a ring of 16384 pairs, and printed every 5 s.
// Two timestamps and a two-query reset per submission, no extra synchronization.
// GOW3_GPU_BUSY=0 turns it off.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "common/types.h"
#include "gow3_pacing.h"
#include "video_core/renderer_vulkan/vk_common.h"
#include "video_core/renderer_vulkan/vk_instance.h"

namespace Vulkan::GpuBusy {

inline constexpr u64 None = ~0ull;
inline constexpr u32 Pairs = 16384;

struct State {
    vk::Device device;
    vk::QueryPool pool;
    double period_ns = 1.0;
    u64 mask = ~0ull;
    std::atomic<u64> next{0};      // pairs handed out
    std::atomic<u64> collected{0}; // pairs read back (Collect, under the submit lock)
    double busy_ns = 0;
    u64 submissions = 0;
    u64 skipped = 0;
    std::chrono::steady_clock::time_point window{};
    std::chrono::steady_clock::time_point last_collect{};
    u32 window_frames = 0; // Gow3Pacing::flips: game frames, as in the Pacing lines
};
inline State* state = nullptr;

inline void Init(const Instance& instance) {
    const char* env = std::getenv("GOW3_GPU_BUSY");
    if ((env && env[0] == '0') || state) {
        return;
    }
    const auto families = instance.GetPhysicalDevice().getQueueFamilyProperties();
    const u32 family = instance.GetGraphicsQueueFamilyIndex();
    const u32 bits = family < families.size() ? families[family].timestampValidBits : 0;
    if (bits == 0) {
        std::printf("GPU busy: off (no timestamps on the graphics queue)\n");
        return;
    }
    const vk::QueryPoolCreateInfo info = {
        .queryType = vk::QueryType::eTimestamp,
        .queryCount = 2 * Pairs,
    };
    const auto [result, pool] = instance.GetDevice().createQueryPool(info);
    if (result != vk::Result::eSuccess) {
        std::printf("GPU busy: off (query pool: %s)\n", vk::to_string(result).c_str());
        return;
    }
    auto* s = new State{};
    s->device = instance.GetDevice();
    s->pool = pool;
    s->period_ns = instance.GetPhysicalDevice().getProperties().limits.timestampPeriod;
    s->mask = bits >= 64 ? ~0ull : (1ull << bits) - 1;
    s->window = s->last_collect = std::chrono::steady_clock::now();
    s->window_frames = Gow3Pacing::flips.load(std::memory_order_relaxed);
    state = s;
    std::printf("GPU busy: on (GPU time per frame every 5 s; GOW3_GPU_BUSY=0 turns it off)\n");
}

/// Right after a command buffer begins: its start timestamp. Returns the pair, or None.
inline u64 Begin(vk::CommandBuffer cmdbuf) {
    State* s = state;
    if (!s || s->next.load(std::memory_order_relaxed) -
                      s->collected.load(std::memory_order_acquire) >= Pairs - 64) {
        return None; // not on, or the ring is full: this submission is not counted
    }
    const u64 pair = s->next.fetch_add(1, std::memory_order_relaxed);
    const u32 query = 2 * u32(pair % Pairs);
    cmdbuf.resetQueryPool(s->pool, query, 2);
    cmdbuf.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, s->pool, query);
    return pair;
}

/// Right before the command buffer ends (no render pass open): its end timestamp.
inline void End(vk::CommandBuffer cmdbuf, u64 pair) {
    if (pair == None || !state) {
        return;
    }
    cmdbuf.writeTimestamp2(vk::PipelineStageFlagBits2::eAllCommands, state->pool,
                           2 * u32(pair % Pairs) + 1);
}

/// After a submission, under the submit lock: reads finished pairs, prints every 5 s.
inline void Collect() {
    State* s = state;
    if (!s) {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - s->last_collect < std::chrono::milliseconds(100)) {
        return;
    }
    s->last_collect = now;
    u64 done = s->collected.load(std::memory_order_relaxed);
    const u64 handed = s->next.load(std::memory_order_relaxed);
    u64 results[4];
    // The newest pair belongs to the command buffer being recorded: never read it.
    while (done + 1 < handed) {
        const u32 query = 2 * u32(done % Pairs);
        const auto r = s->device.getQueryPoolResults(
            s->pool, query, 2, sizeof(results), results, 2 * sizeof(u64),
            vk::QueryResultFlagBits::e64 | vk::QueryResultFlagBits::eWithAvailability);
        const bool ready = (r == vk::Result::eSuccess || r == vk::Result::eNotReady) &&
                           results[1] != 0 && results[3] != 0;
        if (!ready) {
            // A command buffer that is never submitted (shutdown) must not stall the ring.
            if (done + 256 < handed) {
                ++s->skipped;
                ++done;
                continue;
            }
            break;
        }
        s->busy_ns += double((results[2] - results[0]) & s->mask) * s->period_ns;
        ++s->submissions;
        ++done;
    }
    s->collected.store(done, std::memory_order_release);

    const double seconds = std::chrono::duration<double>(now - s->window).count();
    if (seconds < 5.0) {
        return;
    }
    const u32 frames_now = Gow3Pacing::flips.load(std::memory_order_relaxed);
    const u32 frames = frames_now - s->window_frames;
    if (frames) {
        std::printf("GPU busy: %.2f ms per frame (%.0f%% of %.1f s, %llu frames, %llu "
                    "submissions%s)\n",
                    s->busy_ns / 1e6 / double(frames), 100.0 * s->busy_ns / 1e9 / seconds,
                    seconds, static_cast<unsigned long long>(frames),
                    static_cast<unsigned long long>(s->submissions),
                    s->skipped ? ", some not read" : "");
    }
    s->busy_ns = 0;
    s->submissions = 0;
    s->skipped = 0;
    s->window = now;
    s->window_frames = frames_now;
}

} // namespace Vulkan::GpuBusy
