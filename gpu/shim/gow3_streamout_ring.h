// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL, issue #22): the stream-out write-back ring: its size and where each capture goes (vk_stream_out.cpp).
#pragma once

#include <array>
#include <cstdint>
#include <cstdlib>

namespace Gow3StreamOutRing {

/// The largest capture copied back (a quarter of the 8 MiB ring, as before).
constexpr std::uint64_t MaxCaptureBytes = 2ull << 20;
/// The ring stays 8 MiB: Killzone's captures are at most 768 bytes, so it laps about every
/// 100 s and a lap never finds unfinished copies; the waits of issue #22 were within a lap (see
/// Ring). GOW3_STREAMOUT_RING_MB (8-256) is for tests only.
constexpr std::uint64_t DefaultMiB = 8;
constexpr std::uint64_t MinMiB = 8;
constexpr std::uint64_t MaxMiB = 256;

/// The ring size in bytes from GOW3_STREAMOUT_RING_MB (tests only): a whole number of MiB in
/// MinMiB..MaxMiB; anything else (unset, empty, junk, out of range) gives the default.
inline std::uint64_t BytesFrom(const char* env) {
    std::uint64_t mib = DefaultMiB;
    if (env && *env) {
        char* end = nullptr;
        const unsigned long long v = std::strtoull(env, &end, 10);
        if (end && *end == '\0' && *env != '-' && v >= MinMiB && v <= MaxMiB) {
            mib = v;
        }
    }
    return mib << 20;
}

/// Where the captures go in the ring, in eighths ("parts") that remember the scheduler tick of
/// their last copy and the lap it was made in.
/// - A part that still holds the previous lap's copies whose GPU work is not done is waited for
///   (their write-backs read those bytes).
/// - Within a lap copies take new bytes, so nothing needs to wait; but when the part's last copy is
///   still in the command buffer being recorded it is submitted (flush), so that its write-back
///   runs as soon as the GPU gets there: the game's CPU waits for the captured triangles while the
///   GPU command stream may wait for the game (a test build that skipped this hung at the first
///   captures). OWL 1.3 / 1.4 flushed AND waited for the GPU there, about once a frame at FOV 150
///   in chapter 2 (3-12 ms each: issue #22).
struct Ring {
    std::uint64_t bytes;
    std::uint64_t head = 0;
    std::uint64_t lap = 1;
    std::array<std::uint64_t, 8> ticks{};
    std::array<std::uint64_t, 8> laps{};

    /// Takes `size` bytes (0 < size <= bytes / 4) at a 256-byte aligned offset, which it returns.
    /// is_free(tick): the GPU has finished it; wait(tick): wait for it (may flush); flush(): submit
    /// the command buffer being recorded; current(): the tick being recorded (read after each).
    /// Sets *waited / *flushed when it did.
    template <class IsFree, class Wait, class Flush, class Current>
    std::uint64_t Take(std::uint64_t size, IsFree&& is_free, Wait&& wait, Flush&& flush,
                       Current&& current, bool* waited, bool* flushed) {
        if (head + size > bytes) {
            head = 0;
            ++lap;
        }
        const std::uint64_t at = head;
        head = (head + size + 255) & ~std::uint64_t{255};
        const std::uint64_t part_bytes = bytes / 8;
        *waited = false;
        *flushed = false;
        for (std::uint64_t part = at / part_bytes; part <= (at + size - 1) / part_bytes; ++part) {
            const std::uint64_t tick = ticks[part];
            if (tick != 0 && !is_free(tick)) {
                if (laps[part] != lap) {
                    wait(tick);
                    *waited = true;
                } else if (tick >= current()) {
                    flush();
                    *flushed = true;
                }
            }
            laps[part] = lap;
            ticks[part] = current();
        }
        return at;
    }
};

} // namespace Gow3StreamOutRing
