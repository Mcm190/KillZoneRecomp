// gow3 (issue #18 headroom): offline model of the texture VMA pool. A VMA block is returned only
// when completely empty. With textures and long-lived allocations (render targets, buffers)
// sharing blocks, a few long-lived ones pin blocks whose textures were evicted; in a pool of
// their own the textures' blocks empty out. No GPU; the numbers are a model, the real saving
// comes from the screen A/B.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>

constexpr uint64_t MiB = 1ull << 20;

struct Pool {
    uint64_t block, slot;
    std::vector<std::vector<bool>> blocks;
    Pool(uint64_t block_bytes, uint64_t slot_bytes) : block(block_bytes), slot(slot_bytes) {}
    struct Id { size_t b, i; };
    Id Alloc() {
        for (size_t b = 0; b < blocks.size(); ++b)
            for (size_t i = 0; i < blocks[b].size(); ++i)
                if (!blocks[b][i]) { blocks[b][i] = true; return {b, i}; }
        for (size_t b = 0; b < blocks.size(); ++b)
            if (blocks[b].empty()) { blocks[b].assign(block / slot, false); blocks[b][0] = true; return {b, 0}; }
        blocks.emplace_back(block / slot, false);
        blocks.back()[0] = true;
        return {blocks.size() - 1, 0};
    }
    void Free(Id id) {
        blocks[id.b][id.i] = false;
        for (bool used : blocks[id.b]) if (used) return;
        blocks[id.b].clear();
    }
    uint64_t Blocks() const { uint64_t n = 0; for (auto& b : blocks) n += b.empty() ? 0 : block; return n; }
    uint64_t Used() const { uint64_t n = 0; for (auto& b : blocks) for (bool u : b) n += u ? slot : 0; return n; }
};

int main() {
    uint64_t seed = 99;
    auto rnd = [&] { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return seed >> 33; };
    // Level load: textures (16 MiB) and long-lived allocations (16 MiB, 1 in 6) arrive interleaved.
    struct Item { bool texture; Pool::Id shared_id; Pool::Id tex_id; };
    Pool shared(256 * MiB, 16 * MiB);       // today: one default pool
    Pool tex(64 * MiB, 16 * MiB), rest(256 * MiB, 16 * MiB); // textures apart
    std::vector<Item> items;
    for (int n = 0; n < 360; ++n) {
        const bool texture = n % 6 != 5;
        Item it{texture, shared.Alloc(), {}};
        it.tex_id = texture ? tex.Alloc() : rest.Alloc();
        items.push_back(it);
    }
    // The cache evicts 3 of 4 textures at random; the long-lived ones stay.
    for (auto& it : items) {
        if (it.texture && rnd() % 4 != 0) { shared.Free(it.shared_id); tex.Free(it.tex_id); it.texture = false; it.shared_id = {}; }
    }
    const uint64_t shared_blocks = shared.Blocks();
    const uint64_t split_blocks = tex.Blocks() + rest.Blocks();
    assert(shared.Used() == tex.Used() + rest.Used()); // the same live data
    assert(split_blocks < shared_blocks);              // the split never holds more
    std::printf("texture-pool-model-test: ok (live %llu MiB; shared pool holds %llu MiB, split pools %llu MiB)\n",
                (unsigned long long)(shared.Used() / MiB), (unsigned long long)(shared_blocks / MiB),
                (unsigned long long)(split_blocks / MiB));
    return 0;
}
