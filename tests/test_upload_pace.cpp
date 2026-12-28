// SPDX-License-Identifier: GPL-2.0-or-later
// upload_pace.h: which new textures leave their top mip levels for later frames (paced uploads,
// GOW3_UPLOAD_PACE_MB), and how its switches read. No game or Vulkan device.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "video_core/texture_cache/upload_pace.h"

using namespace VideoCore::UploadPace;

namespace {

constexpr std::uint64_t MB = 1 << 20;

// Guest level sizes of a square block-compressed texture: every level is padded to 8x8 blocks
// (micro tiles), as ImageInfo::UpdateSize lays them out.
std::vector<std::uint32_t> Chain(unsigned side, unsigned bytes_per_block, unsigned levels) {
    std::vector<std::uint32_t> sizes;
    for (unsigned m = 0; m < levels; ++m) {
        const unsigned blocks = std::max((side >> m) / 4, 1u);
        const unsigned padded = (blocks + 7) & ~7u;
        sizes.push_back(padded * padded * bytes_per_block);
    }
    return sizes;
}

std::uint64_t Total(const std::vector<std::uint32_t>& sizes) {
    std::uint64_t total = 0;
    for (const auto size : sizes) {
        total += size;
    }
    return total;
}

unsigned Decide(std::uint64_t budget, std::uint64_t frame, const std::vector<std::uint32_t>& sizes,
                unsigned max_levels = 2) {
    return PutOffLevels(budget, frame, Total(sizes), unsigned(sizes.size()), max_levels,
                        [&](unsigned m) { return sizes[m]; });
}

} // namespace

int main() {
    // GOW3_UPLOAD_PACE_MB: megabytes; anything else is off.
    assert(BudgetBytes(nullptr) == 0);
    assert(BudgetBytes("") == 0);
    assert(BudgetBytes("0") == 0);
    assert(BudgetBytes("off") == 0);
    assert(BudgetBytes("96x") == 0);
    assert(BudgetBytes("-5") == 4096 * MB); // strtoull wraps a sign: clamped, not a huge copy
    assert(BudgetBytes("96") == 96 * MB);
    assert(BudgetBytes("1") == 16 * MB);        // a budget too small to upload anything whole
    assert(BudgetBytes("99999") == 4096 * MB);  // a budget no frame reaches: as good as off
    // GOW3_UPLOAD_PACE_HOLD (test switch): frames; anything else is no hold; capped.
    assert(HoldFrames(nullptr) == 0);
    assert(HoldFrames("") == 0);
    assert(HoldFrames("0") == 0);
    assert(HoldFrames("5s") == 0);
    assert(HoldFrames("300") == 300);
    assert(HoldFrames("999999") == MaxHoldFrames);
    assert(!Held(0, 1));     // no hold: the first tick may make textures whole
    assert(Held(300, 1));
    assert(Held(300, 300));
    assert(!Held(300, 301)); // and after it the tick works as always
    // GOW3_UPLOAD_PACE_PROMOTE_MB: its own megabytes; not set or not a number: 16 MB; and
    // nothing at all while pacing is off.
    assert(PromoteBytes(nullptr, 96 * MB) == DefaultPromote);
    assert(PromoteBytes("", 96 * MB) == DefaultPromote);
    assert(PromoteBytes("0", 96 * MB) == DefaultPromote);
    assert(PromoteBytes("x", 96 * MB) == DefaultPromote);
    assert(DefaultPromote == 16 * MB);
    assert(PromoteBytes("32", 96 * MB) == 32 * MB);
    assert(PromoteBytes("4", 96 * MB) == 16 * MB); // same clamp as the budget
    assert(PromoteBytes("512", 96 * MB) == 512 * MB); // more than the budget is allowed
    assert(PromoteBytes("32", 0) == 0);
    // GOW3_UPLOAD_PACE_LEVELS: 1, everything else 2.
    assert(MaxLevels(nullptr) == 2);
    assert(MaxLevels("") == 2);
    assert(MaxLevels("1") == 1);
    assert(MaxLevels("2") == 2);
    assert(MaxLevels("3") == 2);
    assert(MaxLevels("10") == 2);

    const auto bc7_4096 = Chain(4096, 16, 13); // 16 MiB, 4 MiB, 1 MiB, ...
    const auto bc7_2048 = Chain(2048, 16, 12); // 4 MiB, 1 MiB, 256 KiB, ...
    const auto bc7_1024 = Chain(1024, 16, 11); // 1 MiB, 256 KiB, ...
    const auto bc1_512 = Chain(512, 8, 10);    // 128 KiB, ...
    assert(bc7_2048[0] == 4 * MB && bc7_2048[1] == MB && bc7_2048[2] == MB / 4);
    assert(bc1_512[0] == MB / 8);

    // Off: never, whatever the frame has copied.
    assert(Decide(0, 5000 * MB, bc7_4096) == 0);
    // Within the budget the texture is uploaded whole, as without the switch.
    assert(Decide(96 * MB, 0, bc7_2048) == 0);
    assert(Decide(96 * MB, 80 * MB, bc7_2048) == 0);
    // Exactly the budget is still whole; one byte more is not.
    const std::uint64_t whole = Total(bc7_2048);
    assert(Decide(whole + 10, 10, bc7_2048) == 0);
    assert(Decide(whole + 9, 10, bc7_2048) == 2);
    // Past the budget the big levels wait: each level of at least 512 KiB, two at most.
    assert(Decide(96 * MB, 95 * MB, bc7_2048) == 2);
    assert(Decide(96 * MB, 95 * MB, bc7_2048, 1) == 1);
    assert(Decide(96 * MB, 200 * MB, bc7_4096) == 2);
    assert(Decide(96 * MB, 200 * MB, bc7_1024) == 1); // 256 KiB is not worth a second image
    assert(Decide(96 * MB, 200 * MB, bc1_512) == 0);
    // Short chains keep four levels (the rule of the Low VRAM image this reuses).
    assert(Decide(96 * MB, 200 * MB, Chain(2048, 16, 1)) == 0);
    assert(Decide(96 * MB, 200 * MB, Chain(2048, 16, 4)) == 0);
    assert(Decide(96 * MB, 200 * MB, Chain(2048, 16, 5)) == 1);
    assert(Decide(96 * MB, 200 * MB, Chain(2048, 16, 6)) == 2);

    // What it is for: a burst of 400 such textures in one frame (2.2 GB). The frame copies its
    // budget whole and of the rest only the small levels: under a tenth of the burst.
    std::uint64_t frame = 0, put_off = 0;
    unsigned reduced = 0;
    for (int i = 0; i < 400; ++i) {
        const unsigned base = Decide(96 * MB, frame, bc7_2048);
        std::uint64_t skip = 0;
        for (unsigned m = 0; m < base; ++m) {
            skip += bc7_2048[m];
        }
        reduced += base != 0;
        put_off += skip;
        frame += whole - skip;
    }
    assert(reduced > 380 && reduced < 400);
    assert(frame < 400 * whole / 10 + 96 * MB);
    assert(frame + put_off == 400 * whole);
    // The frames after it copy at most the budget plus one texture each (the tick of
    // TextureCache::TickUploadPace: it starts another texture while under the budget).
    const std::uint64_t per_tick = 96 * MB + whole;
    assert((reduced * whole + per_tick - 1) / per_tick <= 24);

    // The tick: another texture is made whole while the frame is under the promote budget.
    assert(MayPromote(32 * MB, 0, 0, 0));
    assert(MayPromote(32 * MB, 32 * MB - 1, 5, 0));
    assert(!MayPromote(32 * MB, 32 * MB, 0, 0));
    assert(!MayPromote(32 * MB, 500 * MB, 0, StarvedTicks - 1));
    // Frames that copy more than that by themselves, tick after tick, still let one texture
    // through every few ticks, and only one.
    assert(MayPromote(32 * MB, 500 * MB, 0, StarvedTicks));
    assert(!MayPromote(32 * MB, 500 * MB, 1, StarvedTicks));
    // So a list of 100 textures drains even under a stream of such frames.
    {
        unsigned pending = 100, starved = 0, ticks = 0;
        while (pending != 0 && ticks < 10000) {
            unsigned done = 0;
            std::uint64_t used = 500 * MB;
            while (pending != 0 && MayPromote(32 * MB, used, done, starved)) {
                --pending;
                ++done;
                used += whole;
            }
            starved = done != 0 ? 0 : starved + 1;
            ++ticks;
        }
        assert(pending == 0 && ticks == 100 * (StarvedTicks + 1));
    }
    // With a quiet frame the same budget takes several per tick: 32 MiB of 5.6 MiB textures.
    {
        unsigned done = 0;
        std::uint64_t used = 0;
        while (MayPromote(32 * MB, used, done, 0)) {
            ++done;
            used += whole;
        }
        assert(done == 6 && used >= 32 * MB && used < 32 * MB + whole);
    }

    // Before the first tick nothing is reduced (a texture pack or dump may be reading).
    assert(!Shared().allowed.load());
    assert(Shared().frame_bytes.load() == 0 && Shared().tick_bytes.load() == 0);

    std::puts("upload pace test passed");
    return 0;
}
