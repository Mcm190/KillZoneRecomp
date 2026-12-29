// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// gow3 (issue #18, 4K on an 8 GB card): ask the driver how much video memory is left BEFORE
// taking more of it.
//
// Until now video memory was taken until the driver said no. On Windows it rarely says no: past
// its limit it first moves other memory out to system memory, which can take seconds, and
// Windows then resets a driver that does not answer (device lost, exit code 23). So:
//
// - The driver's own numbers (VK_EXT_memory_budget: what this process may use, what it uses) are
//   read before a block of video memory is taken, and a reserve below the budget is left alone.
// - Buffer arena blocks (the game's memory as the GPU sees it) that no longer fit go to system
//   memory at once, where the card has a system memory type for them: slower, no stall.
// - A new image that does not fit: idle staging blocks and idle images are given back first, and
//   only then the image is taken over the budget (an image cannot live in system memory here).
// - A new device buffer that does not fit goes to system memory before it goes over the budget.
//
// Nothing here acts while the card has room, so a big card runs exactly as before; the cost is
// one driver query every 250 ms at most while the card has more than 1 GiB of room.
//
// The allocator (VMA) is NOT told the driver's budget (VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT):
// with it, near the budget VMA stops making its shared blocks and takes one driver allocation per
// image or buffer instead (first test, 6 GB card emulated at 4K: 307 driver allocations held
// against 113, and every one of them made and freed again in play), which is the "thousands of
// small allocations" the driver gets slow with. The game asks the driver itself (ReadingCache,
// below) and the allocator keeps its blocks. GOW3_VRAM_BUDGET_VMA=1 gives VMA the budget as in
// the first version (for comparisons only).
// The rules are plain functions so a test can run them without a GPU: tests/test_vram_budget.cpp.

#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <mutex>

namespace Vulkan::VramBudget {

inline constexpr uint64_t MiB = 1ull << 20;

/// GOW3_VRAM_BUDGET_CHECK=0 (or off): nothing of this file is used and video memory is taken as
/// before. Read once.
inline bool Enabled() {
    static const bool enabled = [] {
        const char* env = std::getenv("GOW3_VRAM_BUDGET_CHECK");
        return !(env && (env[0] == '0' || (env[0] == 'o' && env[1] == 'f')));
    }();
    return enabled;
}

/// What the driver says about the device-local memory right now.
struct Reading {
    uint64_t budget{}; ///< bytes this process may use (other programs already taken off)
    uint64_t usage{};  ///< bytes this process uses
    bool known{};      ///< false: the driver does not report it, and nothing is checked
};

/// Kept free below the budget: 1/16 of it, at least 256 MiB, at most 768 MiB. (The report this
/// follows froze at 6.0 of 6.3 GB on an 8 GB card: 300 MiB of room was not enough.)
inline constexpr uint64_t MinReserve = 256 * MiB;
inline constexpr uint64_t MaxReserve = 768 * MiB;
constexpr uint64_t Reserve(uint64_t budget) {
    return std::clamp(budget / 16, MinReserve, MaxReserve);
}

/// Device memory that can still be taken without touching the reserve.
constexpr uint64_t Room(const Reading& reading) {
    if (!reading.known) {
        return UINT64_MAX;
    }
    const uint64_t reserve = Reserve(reading.budget);
    const uint64_t limit = reading.budget > reserve ? reading.budget - reserve : 0;
    return reading.usage >= limit ? 0 : limit - reading.usage;
}

/// True when `size` more bytes of device memory leave the reserve alone.
constexpr bool Fits(const Reading& reading, uint64_t size) {
    return size <= Room(reading);
}

/// Giving idle memory back before an image goes over the budget costs a wait for the GPU, so it
/// is done once in a while only: 2 s after a give-back that freed memory, and twice as long
/// after each one that freed next to nothing, up to 60 s.
class RescueGate {
public:
    static constexpr uint64_t MinWaitMs = 2'000;
    static constexpr uint64_t MaxWaitMs = 60'000;
    static constexpr uint64_t UsefulMb = 32;

    /// May a give-back run now? (now_ms: any steady clock.)
    bool Open(uint64_t now_ms) const {
        return !ran || now_ms - last_ms >= wait_ms;
    }
    /// One ran at now_ms and gave back freed_mb.
    void Ran(uint64_t now_ms, uint64_t freed_mb) {
        ran = true;
        last_ms = now_ms;
        wait_ms = freed_mb >= UsefulMb ? MinWaitMs : std::min(wait_ms * 2, MaxWaitMs);
    }
    uint64_t WaitMs() const {
        return wait_ms;
    }

private:
    bool ran{};
    uint64_t last_ms{};
    uint64_t wait_ms{MinWaitMs};
};

/// What happened in this session, for the 10 s "VRAM:" lines.
struct Counters {
    std::atomic<uint64_t> images_over{};        ///< images taken over the budget
    std::atomic<uint64_t> images_over_bytes{};
    std::atomic<uint64_t> images_made_room{};   ///< images that fitted after a give-back
    std::atomic<uint64_t> give_backs{};         ///< give-backs before going over the budget
    std::atomic<uint64_t> buffers_to_system{};  ///< device buffers placed in system memory
    std::atomic<uint64_t> buffers_over{};       ///< device buffers taken over the budget
    std::atomic<uint64_t> arena_to_system{};    ///< arena allocations sent to system memory
    std::atomic<uint64_t> arena_to_system_bytes{};
    /// What the check itself costs: the allocator's budget queries to the driver, and their time
    /// (GOW3_VRAM_BUDGET_VMA=1 only).
    std::atomic<uint64_t> allocator_queries{};
    std::atomic<uint64_t> allocator_query_ns{};
    /// The same for the game's own queries (CurrentReading).
    std::atomic<uint64_t> own_queries{};
    std::atomic<uint64_t> own_query_ns{};
    /// Every vkAllocateMemory / vkFreeMemory the allocator made (VMA's device memory callbacks),
    /// and the device-local bytes it holds now.
    std::atomic<uint64_t> driver_allocs{};
    std::atomic<uint64_t> driver_frees{};
    std::atomic<uint64_t> driver_alloc_bytes{};
    std::atomic<int64_t> device_bytes_net{};
};
inline Counters g_counters;

/// True when the budget check is on (set where the allocator is made: the extension is there and
/// the GPU is a discrete one). False: the allocator's own estimate, as before (80 % of the heap,
/// its own blocks only), and none of the new orders is used.
inline std::atomic<bool> g_driver_budget{false};

/// True only with GOW3_VRAM_BUDGET_VMA=1: the allocator checks the driver's budget itself (the
/// first version), and the game's own checks before images and buffers are not used.
inline std::atomic<bool> g_allocator_budget{false};

/// GOW3_VRAM_BUDGET_VMA=1 asked for. Read once.
inline bool AllocatorBudgetAsked() {
    static const bool asked = [] {
        const char* env = std::getenv("GOW3_VRAM_BUDGET_VMA");
        return env && env[0] == '1';
    }();
    return asked;
}

/// The driver's numbers, asked again only when they can matter: when the last answer is older
/// than MaxAgeMs, or when the room it leaves (with what the allocator took since) is under
/// NearRoom, where every new allocation asks again. Between two queries, the device memory the
/// allocator took or gave back (`net`, its own count) is added to the usage.
class ReadingCache {
public:
    static constexpr uint64_t MaxAgeMs = 250;
    static constexpr uint64_t NearRoom = 1024 * MiB;

    bool Due(uint64_t now_ms, int64_t net) const {
        return !have || now_ms - at_ms >= MaxAgeMs || Room(Estimate(net)) < NearRoom;
    }
    Reading Estimate(int64_t net) const {
        Reading reading = last;
        const int64_t since = net - net_at;
        if (since >= 0) {
            reading.usage += uint64_t(since);
        } else {
            reading.usage -= std::min(reading.usage, uint64_t(-since));
        }
        return reading;
    }
    void Store(const Reading& reading, uint64_t now_ms, int64_t net) {
        last = reading;
        at_ms = now_ms;
        net_at = net;
        have = true;
    }

private:
    Reading last{};
    uint64_t at_ms{};
    int64_t net_at{};
    bool have{};
};

/// What to do before a new image or device buffer of `size` bytes (the game's own check).
enum class Before {
    Take,         ///< it fits: take it as always
    GiveBackFirst,///< it does not fit: give idle memory back, ask again, then take it
    TakeOver,     ///< it does not fit and a give-back ran too recently: take it over the budget
};
constexpr Before BeforeTaking(const Reading& reading, uint64_t size, bool give_back_open) {
    if (Fits(reading, size)) {
        return Before::Take;
    }
    return give_back_open ? Before::GiveBackFirst : Before::TakeOver;
}

/// Set by the Vulkan instance: one query of the driver's budget and usage.
using ReadFn = Reading (*)();
inline std::atomic<ReadFn> g_read_driver{nullptr};

/// The driver's numbers for a check, from ReadingCache (fresh = always ask). Unknown when the
/// check is off or the driver does not report them.
inline Reading CurrentReading(bool fresh = false) {
    static std::mutex mutex;
    static ReadingCache cache;
    const ReadFn read = g_read_driver.load(std::memory_order_relaxed);
    if (!read || !g_driver_budget.load(std::memory_order_relaxed)) {
        return {};
    }
    const auto now = std::chrono::steady_clock::now();
    const uint64_t now_ms = uint64_t(
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
    const int64_t net = g_counters.device_bytes_net.load(std::memory_order_relaxed);
    std::scoped_lock lock{mutex};
    if (!fresh && !cache.Due(now_ms, net)) {
        return cache.Estimate(net);
    }
    const Reading reading = read();
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now() - now)
                        .count();
    g_counters.own_queries.fetch_add(1, std::memory_order_relaxed);
    g_counters.own_query_ns.fetch_add(uint64_t(ns), std::memory_order_relaxed);
    cache.Store(reading, now_ms, net);
    return reading;
}

/// True when the game's own check runs before images and buffers.
inline bool OwnCheck() {
    return g_driver_budget.load(std::memory_order_relaxed) &&
           !g_allocator_budget.load(std::memory_order_relaxed);
}

} // namespace Vulkan::VramBudget
