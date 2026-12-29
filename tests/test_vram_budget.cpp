// gow3 (issue #18): the video memory budget check. The rules run against a fake card: no GPU.
#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

#include "video_core/buffer_cache/arena_retry.h"
#include "video_core/renderer_vulkan/vk_vram_budget.h"
#include "video_core/texture_cache/image_alloc_retry.h"

using namespace Vulkan::VramBudget;
namespace Arena = VideoCore::ArenaRetry;
namespace Image = VideoCore::ImageAllocRetry;

namespace {

/// A card as Windows shows it: device memory is never refused. Past the budget the driver moves
/// other memory out instead (the stall this work is about), which the fake only counts.
struct FakeCard {
    uint64_t budget;
    uint64_t usage;
    uint64_t system_free;
    uint64_t over_budget_bytes = 0;
    uint64_t device_allocations = 0;
    uint64_t system_allocations = 0;

    Reading Read() const {
        return {budget, usage, true};
    }
    Arena::Step Device(uint64_t size) {
        if (usage + size > budget) {
            over_budget_bytes += usage + size - std::max(usage, budget);
        }
        usage += size;
        ++device_allocations;
        return {true, false};
    }
    Arena::Step System(uint64_t size) {
        if (size > system_free) {
            return {false, true};
        }
        system_free -= size;
        ++system_allocations;
        return {true, false};
    }
};

/// A level load: `slabs` arena slabs of 16 MiB, each placed by the rule under test.
void LoadLevel(FakeCard& card, int slabs, bool check) {
    const uint64_t slab = 16 * MiB;
    for (int i = 0; i < slabs; ++i) {
        const bool system_first = check && !Fits(card.Read(), slab);
        const auto outcome = Arena::Allocate([&] { return card.Device(slab); },
                                             [&] { return card.System(slab); }, true,
                                             [] { return true; }, system_first);
        assert(outcome == Arena::Outcome::Device || outcome == Arena::Outcome::BudgetFallback);
    }
}

void TestReserveAndRoom() {
    assert(Reserve(3300 * MiB) == 256 * MiB);          // a 4 GB card: the least
    assert(Reserve(6400 * MiB) == 400 * MiB);          // an 8 GB card: 1/16
    assert(Reserve(23000 * MiB) == 768 * MiB);         // a 24 GB card: the most
    assert(Reserve(0) == 256 * MiB);

    // The report this follows: 6.0 of 6.3 GB used and the driver stalled. No room by this rule.
    const Reading report{6300 * MiB, 6000 * MiB, true};
    assert(Room(report) == 0 && !Fits(report, 16 * MiB) && !Fits(report, 1));
    // A GB below that: room down to the reserve, and not a byte more.
    const Reading calm{6300 * MiB, 5000 * MiB, true};
    const uint64_t room = 6300 * MiB - Reserve(6300 * MiB) - 5000 * MiB;
    assert(Room(calm) == room && Fits(calm, room) && !Fits(calm, room + 1));
    // A big card in a level: everything fits.
    assert(Fits(Reading{23000 * MiB, 9000 * MiB, true}, 4096 * MiB));
    // A budget smaller than the reserve, or usage over the budget: no room, no underflow.
    assert(Room(Reading{100 * MiB, 0, true}) == 0);
    assert(Room(Reading{6300 * MiB, 7000 * MiB, true}) == 0);
    // The driver reports nothing: nothing is checked.
    assert(Room(Reading{}) == UINT64_MAX && Fits(Reading{}, UINT64_MAX));
    assert(Fits(Reading{6300 * MiB, 6300 * MiB, false}, 1024 * MiB));
}

void TestArenaOrder() {
    using Arena::Outcome;
    using Arena::Step;
    // No room: system memory is asked first, and device memory is not touched.
    {
        std::string calls;
        const auto outcome = Arena::Allocate([&] { calls += 'd'; return Step{true, false}; },
                                             [&] { calls += 's'; return Step{true, false}; }, true,
                                             [&] { calls += 'r'; return true; }, true);
        assert(outcome == Outcome::BudgetFallback && calls == "s");
    }
    // System memory refused (the commit limit): device memory after all.
    {
        std::string calls;
        const auto outcome = Arena::Allocate([&] { calls += 'd'; return Step{true, false}; },
                                             [&] { calls += 's'; return Step{false, true}; }, true,
                                             [&] { calls += 'r'; return true; }, true);
        assert(outcome == Outcome::Device && calls == "sd");
    }
    // Both refused: give back, then the same order once more.
    {
        std::string calls;
        bool reclaimed = false;
        const auto outcome = Arena::Allocate(
            [&] { calls += 'd'; return Step{false, true}; },
            [&] { calls += 's'; return Step{reclaimed, !reclaimed}; }, true,
            [&] { calls += 'r'; reclaimed = true; return true; }, true);
        assert(outcome == Outcome::RecoveredFallback && calls == "sdrs");
    }
    {
        std::string calls;
        bool reclaimed = false;
        const auto outcome = Arena::Allocate(
            [&] { calls += 'd'; return Step{reclaimed, !reclaimed}; },
            [&] { calls += 's'; return Step{false, true}; }, true,
            [&] { calls += 'r'; reclaimed = true; return true; }, true);
        assert(outcome == Outcome::RecoveredDevice && calls == "sdrsd");
    }
    // Nothing helps: four tries, one give-back, then the caller's failure.
    {
        std::string calls;
        const auto outcome = Arena::Allocate([&] { calls += 'd'; return Step{false, true}; },
                                             [&] { calls += 's'; return Step{false, true}; }, true,
                                             [&] { calls += 'r'; return true; }, true);
        assert(outcome == Outcome::Failed && calls == "sdrsd");
    }
    // A failure that is not out of memory is not retried.
    {
        std::string calls;
        const auto outcome = Arena::Allocate([&] { calls += 'd'; return Step{true, false}; },
                                             [&] { calls += 's'; return Step{false, false}; }, true,
                                             [&] { calls += 'r'; return true; }, true);
        assert(outcome == Outcome::Failed && calls == "s");
    }
    // No system memory type on this card (NVIDIA's sparse buffers): the order as before.
    {
        std::string calls;
        const auto outcome = Arena::Allocate([&] { calls += 'd'; return Step{true, false}; },
                                             [&] { calls += 's'; return Step{true, false}; }, false,
                                             [&] { calls += 'r'; return true; }, true);
        assert(outcome == Outcome::Device && calls == "d");
    }
    // Room on the card: the order as before (device memory first).
    {
        std::string calls;
        const auto outcome = Arena::Allocate([&] { calls += 'd'; return Step{false, true}; },
                                             [&] { calls += 's'; return Step{true, false}; }, true,
                                             [&] { calls += 'r'; return true; });
        assert(outcome == Outcome::Fallback && calls == "ds");
    }
}

void TestLevelLoadOnAFakeCard() {
    // An 8 GB card, 6.3 GB allowed, 5.7 GB used when the level starts to load 100 slabs (1.6 GB).
    FakeCard before{6300 * MiB, 5700 * MiB, 32768 * MiB};
    LoadLevel(before, 100, false);
    // Without the check everything lands in device memory, 1 GB of it past the budget.
    assert(before.device_allocations == 100 && before.system_allocations == 0);
    assert(before.over_budget_bytes == 1000 * MiB);

    FakeCard after{6300 * MiB, 5700 * MiB, 32768 * MiB};
    LoadLevel(after, 100, true);
    // With it: device memory down to the reserve (206 MiB of room = 12 slabs), then system
    // memory. Nothing goes past the budget, and the reserve is still free.
    assert(after.over_budget_bytes == 0);
    assert(after.device_allocations == 12 && after.system_allocations == 88);
    assert(after.usage <= after.budget - Reserve(after.budget));

    // A 24 GB card in the same level: nothing changes.
    FakeCard big{23000 * MiB, 9000 * MiB, 32768 * MiB};
    LoadLevel(big, 100, true);
    assert(big.device_allocations == 100 && big.system_allocations == 0);
    assert(big.over_budget_bytes == 0);

    // System memory runs out too (a small commit limit): device memory again, the game goes on.
    FakeCard tight{6300 * MiB, 6200 * MiB, 64 * MiB};
    LoadLevel(tight, 10, true);
    assert(tight.system_allocations == 4 && tight.device_allocations == 6);
}

void TestRescueGate() {
    RescueGate gate;
    assert(gate.Open(0) && gate.Open(123456));
    gate.Ran(1000, 300); // freed 300 MiB: useful
    assert(!gate.Open(1000) && !gate.Open(2999) && gate.Open(3000));
    gate.Ran(3000, 0); // freed nothing: twice as long
    assert(gate.WaitMs() == 4000 && !gate.Open(6999) && gate.Open(7000));
    gate.Ran(7000, 31); // next to nothing
    assert(gate.WaitMs() == 8000);
    uint64_t now = 7000;
    for (int i = 0; i < 10; ++i) {
        now += gate.WaitMs();
        assert(gate.Open(now));
        gate.Ran(now, 0);
    }
    assert(gate.WaitMs() == RescueGate::MaxWaitMs); // never longer than a minute
    gate.Ran(now + 60000, 32); // a useful one: back to 2 s
    assert(gate.WaitMs() == RescueGate::MinWaitMs);
}

void TestImageOrder() {
    using Image::Outcome;
    using Image::Step;
    // It fits: nothing else happens, the gate is not even asked.
    {
        int asked = 0, rescues = 0;
        std::vector<bool> calls;
        const auto outcome = Image::Allocate(
            [&](bool within) { calls.push_back(within); return Step{true, false}; },
            [&] { ++rescues; return true; }, [&] { ++asked; return true; });
        assert(outcome == Outcome::Within && asked == 0 && rescues == 0 && calls.size() == 1);
    }
    // It does not fit and a give-back is due: room is made, the image is taken INSIDE the budget
    // and the budget is never exceeded.
    {
        int rescues = 0;
        std::vector<bool> calls;
        const auto outcome = Image::Allocate(
            [&](bool within) { calls.push_back(within); return Step{rescues > 0, rescues == 0}; },
            [&] { ++rescues; return true; }, [] { return true; });
        assert(outcome == Outcome::RecoveredWithin && rescues == 1);
        assert(calls == (std::vector<bool>{true, true}));
    }
    // The give-back did not make enough room: over the budget, as before, with one give-back.
    {
        int rescues = 0;
        std::vector<bool> calls;
        const auto outcome = Image::Allocate(
            [&](bool within) { calls.push_back(within); return Step{!within, within}; },
            [&] { ++rescues; return true; }, [] { return true; });
        assert(outcome == Outcome::RecoveredOver && rescues == 1);
        assert(calls == (std::vector<bool>{true, true, false}));
    }
    // Nothing to give back: over the budget at once (no second inside try).
    {
        std::vector<bool> calls;
        const auto outcome = Image::Allocate(
            [&](bool within) { calls.push_back(within); return Step{!within, within}; },
            [] { return false; }, [] { return true; });
        assert(outcome == Outcome::OverBudget && calls == (std::vector<bool>{true, false}));
    }
    // No give-back due (the gate is closed, or the budget is only the allocator's estimate):
    // exactly the order as before.
    {
        int rescues = 0;
        std::vector<bool> calls;
        const auto outcome = Image::Allocate(
            [&](bool within) { calls.push_back(within); return Step{!within, within}; },
            [&] { ++rescues; return true; }, [] { return false; });
        assert(outcome == Outcome::OverBudget && rescues == 0);
        assert(calls == (std::vector<bool>{true, false}));
    }
    {
        int rescues = 0, tries = 0;
        const auto outcome = Image::Allocate([&](bool) { ++tries; return Step{false, true}; },
                                             [&] { ++rescues; return true; }, [] { return false; });
        assert(outcome == Outcome::Failed && rescues == 1 && tries == 4);
    }
    // A give-back first and the card still refuses everything: three tries, one give-back.
    {
        int rescues = 0, tries = 0;
        const auto outcome = Image::Allocate([&](bool) { ++tries; return Step{false, true}; },
                                             [&] { ++rescues; return true; }, [] { return true; });
        assert(outcome == Outcome::Failed && rescues == 1 && tries == 3);
    }
    // A failure that is not out of memory is never retried.
    {
        int rescues = 0, tries = 0;
        const auto outcome = Image::Allocate([&](bool) { ++tries; return Step{false, false}; },
                                             [&] { ++rescues; return true; }, [] { return true; });
        assert(outcome == Outcome::Failed && rescues == 0 && tries == 1);
    }
}

void TestReadingCache() {
    constexpr uint64_t GiB = 1024 * MiB;
    ReadingCache cache;
    // Nothing asked yet: ask.
    assert(cache.Due(0, 0));
    // A 24 GB card with 17 GB of room: asked again only after 250 ms.
    cache.Store({23 * GiB, 5 * GiB, true}, 1000, 0);
    assert(!cache.Due(1000, 0) && !cache.Due(1249, 0) && cache.Due(1250, 0));
    // What the allocator took since is added to the usage; what it gave back is taken off.
    assert(cache.Estimate(512 * MiB).usage == 5 * GiB + 512 * MiB);
    assert(cache.Estimate(-int64_t(GiB)).usage == 4 * GiB);
    assert(cache.Estimate(-int64_t(9 * GiB)).usage == 0);
    // Taking 16.5 GB between two queries brings the room under 1 GiB: ask before the next one
    // (16 GB leaves 1.25 GiB above the 768 MiB reserve: not yet).
    assert(!cache.Due(1001, int64_t(16 * GiB)));
    assert(cache.Due(1001, int64_t(16 * GiB + 512 * MiB)));
    // Near the limit (an 8 GB card at 6.0 of 6.3 GB, the report this follows): always ask.
    cache.Store({6451 * MiB, 6144 * MiB, true}, 2000, 0);
    assert(Room(cache.Estimate(0)) == 0 && cache.Due(2000, 0));
    // The count it starts from is kept with each answer.
    cache.Store({23 * GiB, 5 * GiB, true}, 3000, int64_t(GiB));
    assert(cache.Estimate(int64_t(GiB)).usage == 5 * GiB && !cache.Due(3000, int64_t(GiB)));
}

void TestBeforeTaking() {
    // 8 GB card: budget 6.3 GB, reserve 403 MiB.
    const Reading room{6451 * MiB, 4096 * MiB, true};
    const Reading full{6451 * MiB, 6000 * MiB, true};
    assert(BeforeTaking(room, 64 * MiB, true) == Before::Take);
    assert(BeforeTaking(room, 64 * MiB, false) == Before::Take);
    assert(BeforeTaking(full, 64 * MiB, true) == Before::GiveBackFirst);
    assert(BeforeTaking(full, 64 * MiB, false) == Before::TakeOver);
    // A driver that does not report: never stops anything.
    assert(BeforeTaking(Reading{}, 4096 * MiB, true) == Before::Take);
}

void TestDefaults() {
    // Nothing acts until the allocator is made with the driver's budget.
    assert(!g_driver_budget.load() && !g_allocator_budget.load() && !OwnCheck());
    assert(Enabled()); // GOW3_VRAM_BUDGET_CHECK unset
    assert(!AllocatorBudgetAsked()); // GOW3_VRAM_BUDGET_VMA unset: the game checks, not VMA
    assert(g_counters.images_over.load() == 0 && g_counters.arena_to_system.load() == 0);
    // No driver to ask: unknown, and nothing is queried.
    assert(!CurrentReading().known && g_counters.own_queries.load() == 0);
}

// The game's own query through CurrentReading: cached on a big card, asked each time near the
// limit, never when the check is off.
int g_fake_reads = 0;
Reading g_fake_reading{};
Reading FakeRead() {
    ++g_fake_reads;
    return g_fake_reading;
}

void TestCurrentReading() {
    constexpr uint64_t GiB = 1024 * MiB;
    g_read_driver.store(&FakeRead);
    // Check off: no query.
    const Reading off = CurrentReading();
    assert(!off.known && g_fake_reads == 0);
    g_driver_budget.store(true);
    assert(OwnCheck());
    g_fake_reading = {23 * GiB, 5 * GiB, true};
    const Reading first = CurrentReading();
    assert(first.known && first.usage == 5 * GiB && g_fake_reads == 1);
    // Room: the next ones (within 250 ms) come from the cache.
    uint64_t same = 0;
    for (int i = 0; i < 100; ++i) {
        same += CurrentReading().usage == 5 * GiB ? 1 : 0;
    }
    assert(same == 100 && g_fake_reads == 1 && g_counters.own_queries.load() == 1);
    // The allocator takes 512 MiB: the cached answer shows it without a query.
    g_counters.device_bytes_net.fetch_add(int64_t(512 * MiB));
    const Reading taken = CurrentReading();
    assert(taken.usage == 5 * GiB + 512 * MiB && g_fake_reads == 1);
    // fresh = always ask.
    g_fake_reading = {6451 * MiB, 6100 * MiB, true};
    const Reading fresh = CurrentReading(true);
    assert(fresh.usage == 6100 * MiB && g_fake_reads == 2);
    // Near the limit: every call asks.
    CurrentReading();
    CurrentReading();
    assert(g_fake_reads == 4 && g_counters.own_queries.load() == 4);
    g_driver_budget.store(false);
    g_read_driver.store(nullptr);
    g_counters.device_bytes_net.store(0);
}

} // namespace

int main() {
    TestReserveAndRoom();
    TestArenaOrder();
    TestLevelLoadOnAFakeCard();
    TestRescueGate();
    TestImageOrder();
    TestReadingCache();
    TestBeforeTaking();
    TestDefaults();
    TestCurrentReading();
    std::puts("vram-budget-test: ok");
    return 0;
}
