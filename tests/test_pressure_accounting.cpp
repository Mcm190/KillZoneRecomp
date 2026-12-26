// gow3 (issue #18 follow-up): pressure accounting with a fragmentation model. No GPU.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "video_core/texture_cache/pressure_accounting.h"

using namespace VideoCore::PressureAccounting;
constexpr uint64_t MiB = 1ull << 20;

// A VMA-like pool: 256 MiB blocks cut into equal slots; a block is returned only when empty.
struct Pool {
    static constexpr uint64_t BLOCK = 256 * MiB;
    uint64_t slot;
    std::vector<std::vector<bool>> blocks; // slot used?
    explicit Pool(uint64_t slot_bytes) : slot(slot_bytes) {}
    struct Id { size_t block, index; };
    Id Alloc() {
        for (size_t b = 0; b < blocks.size(); ++b)
            for (size_t i = 0; i < blocks[b].size(); ++i)
                if (!blocks[b][i]) { blocks[b][i] = true; return {b, i}; }
        blocks.emplace_back(BLOCK / slot, false);
        blocks.back()[0] = true;
        return {blocks.size() - 1, 0};
    }
    void Free(Id id) {
        blocks[id.block][id.index] = false;
        bool empty = true;
        for (bool used : blocks[id.block]) empty = empty && !used;
        if (empty) blocks[id.block].clear(); // returned (keeps indices of the others valid)
    }
    uint64_t BlockBytes() const {
        uint64_t n = 0;
        for (const auto& b : blocks) n += b.empty() ? 0 : BLOCK;
        return n;
    }
    uint64_t Allocated() const {
        uint64_t n = 0;
        for (const auto& b : blocks) for (bool used : b) n += used ? slot : 0;
        return n;
    }
};

int main() {
    // Mode words.
    assert(ParseMode(nullptr) == Mode::Process);
    assert(ParseMode("") == Mode::Process);
    assert(ParseMode("process") == Mode::Process);
    assert(ParseMode("live") == Mode::Live);
    assert(ParseMode("garbage") == Mode::Process);

    // Plain numbers.
    Reading r = Measure(4000 * MiB, 3000 * MiB, 2000 * MiB, 8000 * MiB);
    assert(r.slack == 1000 * MiB && r.live == 3000 * MiB && !r.guarded);
    assert(Accounted(Mode::Process, r) == 4000 * MiB && Accounted(Mode::Live, r) == 3000 * MiB);
    // No VMA numbers: nothing is taken off.
    r = Measure(4000 * MiB, 0, 0, 8000 * MiB);
    assert(r.slack == 0 && r.live == 4000 * MiB);
    // Allocated above blocks (never, but counters can race): no negative slack.
    r = Measure(4000 * MiB, 100 * MiB, 200 * MiB, 0);
    assert(r.slack == 0 && r.live == 4000 * MiB);
    // Slack larger than the process number is clamped, live never wraps.
    r = Measure(500 * MiB, 3000 * MiB, 100 * MiB, 0);
    assert(r.slack == 500 * MiB && r.live == 0);
    // Safety net: within 5 % of the driver's budget the process number is used again.
    r = Measure(6100 * MiB, 3922 * MiB, 2262 * MiB, 6352 * MiB);
    assert(r.guarded && r.live == r.process);
    r = Measure(6000 * MiB, 3922 * MiB, 2262 * MiB, 6352 * MiB); // 94.5 %: not guarded
    assert(!r.guarded && r.live == 6000 * MiB - 1660 * MiB);

    // Fragmentation scenario (the 8 GB emulated run, scaled): fill ~4.7 GB of 16 MiB images in 256
    // MiB blocks, the level moves on and 3 of every 4 images are evicted. Blocks that become empty
    // are returned; the others keep their holes.
    Pool pool(16 * MiB);
    std::vector<Pool::Id> ids;
    for (int i = 0; i < 300; ++i) ids.push_back(pool.Alloc()); // 4800 MiB
    const uint64_t other = 400 * MiB;                          // rings, arena, FSR 4 (not VMA)
    const uint64_t peak_process = pool.BlockBytes() + other;
    uint64_t seed = 12345;
    for (size_t i = 0; i < ids.size(); ++i) {
        seed = seed * 6364136223846793005ull + 1442695040888963407ull;
        if ((seed >> 33) % 4 != 0) pool.Free(ids[i]);
    }
    const uint64_t process = pool.BlockBytes() + other;
    const Reading frag = Measure(process, pool.BlockBytes(), pool.Allocated(), 8000 * MiB);
    // Roughly a quarter of the images live, yet most blocks are still held.
    assert(pool.Allocated() < 1300 * MiB);
    assert(process > peak_process / 2);          // far more than half of the peak stays reserved
    assert(frag.slack > 2000 * MiB);             // the holes
    assert(frag.live == process - frag.slack);   // live = allocations + non-VMA memory
    assert(frag.live == pool.Allocated() + other);
    // The cache's marks (budget 6352: pressure 2540, critical 5081 in the real log): the process
    // number sits above the pressure mark and keeps the cache evicting; the live number does not.
    const uint64_t pressure_mark = 2540 * MiB;
    assert(Accounted(Mode::Process, frag) >= pressure_mark);
    assert(Accounted(Mode::Live, frag) < pressure_mark);
    std::printf("pressure-accounting-test: ok (process %llu MiB, slack %llu MiB, live %llu MiB)\n",
                (unsigned long long)(frag.process >> 20), (unsigned long long)(frag.slack >> 20),
                (unsigned long long)(frag.live >> 20));
    return 0;
}
