// The page watcher bookkeeping with deferred write protection (video_core/page_watch.h), run
// against a model: random sequences of track / untrack (write and read watchers, whole ranges
// and masked ranges), deferred tracks and flushes on a small address space. After every step:
//
//  - a page that is not marked "deferred" has exactly the protection its watcher counts ask for
//    (what PageManager guaranteed before deferral existed);
//  - a marked page has a write watcher and is either protected as asked or still fully
//    accessible (the protection that was put off), never anything else;
//  - a deferred track applies no protection at all;
//  - a flush leaves no marked page in its range, and the total of marked pages is exact.
//
// The scenario the deferral must never break is spelled out at the end: the buffer cache adds a
// watcher to a page whose protection a texture put off, and must find it protected afterwards.
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
#include "video_core/page_state.h"
#include "video_core/page_watch.h"

using Core::MemoryPermission;
using VideoCore::PageState;
namespace PageWatch = VideoCore::PageWatch;

namespace {

constexpr u64 Pages = 256; // four words of deferred bits

struct World {
    std::vector<PageState> pages = std::vector<PageState>(Pages);
    std::vector<u64> bits = std::vector<u64>(Pages / 64);
    PageWatch::DeferredPages deferred{bits.data()};
    std::vector<MemoryPermission> applied = std::vector<MemoryPermission>(Pages, MemoryPermission::ReadWrite);
    unsigned protect_calls = 0;

    auto Protector() {
        return [this](u64 first, u64 bytes, MemoryPermission perms) {
            assert(bytes != 0 && bytes % PageWatch::PAGE_BYTES == 0);
            assert(perms != MemoryPermission::Write); // not a valid protection (page_manager.cpp)
            ++protect_calls;
            for (u64 page = first; page < first + bytes / PageWatch::PAGE_BYTES; ++page) {
                assert(page < Pages);
                applied[page] = perms;
            }
        };
    }

    void Check(const char* step) const {
        u64 marked = 0;
        for (u64 page = 0; page < Pages; ++page) {
            const auto wanted = pages[page].Perms();
            if (!deferred.Test(page)) {
                if (applied[page] != wanted) {
                    std::printf("FAIL after %s: page %llu has protection %u, counts ask for %u\n",
                                step, (unsigned long long)page, unsigned(applied[page]),
                                unsigned(wanted));
                    assert(false);
                }
                continue;
            }
            ++marked;
            assert(pages[page].num_write_watchers > 0);
            assert(applied[page] == wanted || applied[page] == MemoryPermission::ReadWrite);
        }
        assert(marked == deferred.Total());
        assert((marked != 0) == deferred.Any());
    }
};

template <bool track, bool is_read>
void Update(World& w, u64 first, u64 last, bool defer) {
    PageWatch::UpdateRange<track, is_read>(w.pages.data(), w.deferred, first, last, defer,
                                           w.deferred.Any(), [](u64) { return true; },
                                           w.Protector());
}

void Scenarios() {
    // A texture's protection is put off; the buffer cache then watches one of its pages.
    {
        World w;
        Update<true, false>(w, 10, 20, true);
        assert(w.protect_calls == 0 && w.deferred.Total() == 10);
        assert(w.applied[12] == MemoryPermission::ReadWrite);
        Update<true, false>(w, 12, 13, false); // count 1 -> 2: no protection was due before
        assert(w.applied[12] == MemoryPermission::Read && !w.deferred.Test(12));
        assert(w.applied[11] == MemoryPermission::ReadWrite && w.deferred.Test(11));
        w.Check("buffer cache on a deferred page");
        // The copy reads pages 10-15 first, then the rest.
        PageWatch::FlushRange(w.pages.data(), w.deferred, 10, 16, w.Protector());
        for (u64 page = 10; page < 16; ++page) {
            assert(w.applied[page] == MemoryPermission::Read);
        }
        assert(w.deferred.Total() == 4);
        PageWatch::FlushRange(w.pages.data(), w.deferred, 10, 20, w.Protector());
        assert(!w.deferred.Any());
        w.Check("flush");
    }
    // Untracked before any copy ran: nothing stays protected and nothing stays marked.
    {
        World w;
        Update<true, false>(w, 0, 64, true);
        Update<false, false>(w, 0, 64, false);
        assert(!w.deferred.Any());
        w.Check("untrack before the flush");
        const unsigned calls = w.protect_calls;
        PageWatch::FlushRange(w.pages.data(), w.deferred, 0, 64, w.Protector());
        assert(w.protect_calls == calls);
    }
    // A readback (read watcher) on a deferred page denies all access at once.
    {
        World w;
        Update<true, false>(w, 5, 6, true);
        Update<true, true>(w, 5, 6, false);
        assert(w.applied[5] == MemoryPermission::None && !w.deferred.Any());
        Update<false, true>(w, 5, 6, false);
        assert(w.applied[5] == MemoryPermission::Read);
        w.Check("readback on a deferred page");
    }
    // Two textures on one page, both put off; one goes away: the page is still due.
    {
        World w;
        Update<true, false>(w, 7, 8, true);
        Update<true, false>(w, 7, 8, true);
        Update<false, false>(w, 7, 8, false);
        assert(w.pages[7].num_write_watchers == 1 && w.applied[7] == MemoryPermission::Read);
        w.Check("one of two deferred textures untracked");
    }
}

} // namespace

int main() {
    Scenarios();

    std::mt19937 rng{20261227};
    for (int round = 0; round < 400; ++round) {
        World w;
        // What the model holds: per page, how many write and read watchers were added.
        std::vector<int> writes(Pages), reads(Pages);
        for (int step = 0; step < 300; ++step) {
            u64 first = rng() % Pages;
            u64 last = first + 1 + rng() % 40;
            if (last > Pages) {
                last = Pages;
            }
            const unsigned calls = w.protect_calls;
            const auto all = [&](auto&& predicate) {
                for (u64 page = first; page < last; ++page) {
                    if (!predicate(page)) {
                        return false;
                    }
                }
                return true;
            };
            switch (rng() % 8) {
            case 0:
            case 1: // a new texture: deferred
                if (all([&](u64 p) { return writes[p] < 200; })) {
                    Update<true, false>(w, first, last, true);
                    assert(w.protect_calls == calls);
                    for (u64 p = first; p < last; ++p) ++writes[p];
                    w.Check("deferred track");
                }
                break;
            case 2: // another watcher: at once
                if (all([&](u64 p) { return writes[p] < 200; })) {
                    Update<true, false>(w, first, last, false);
                    for (u64 p = first; p < last; ++p) ++writes[p];
                    for (u64 p = first; p < last; ++p) assert(!w.deferred.Test(p));
                    w.Check("track");
                }
                break;
            case 3: // untrack
                if (all([&](u64 p) { return writes[p] > 0; })) {
                    Update<false, false>(w, first, last, false);
                    for (u64 p = first; p < last; ++p) --writes[p];
                    for (u64 p = first; p < last; ++p) assert(!w.deferred.Test(p));
                    w.Check("untrack");
                }
                break;
            case 4: // readback starts
                if (all([&](u64 p) { return reads[p] < 200; })) {
                    Update<true, true>(w, first, last, false);
                    for (u64 p = first; p < last; ++p) ++reads[p];
                    w.Check("read track");
                }
                break;
            case 5: // readback ends
                if (all([&](u64 p) { return reads[p] > 0; })) {
                    Update<false, true>(w, first, last, false);
                    for (u64 p = first; p < last; ++p) --reads[p];
                    w.Check("read untrack");
                }
                break;
            case 6: { // the buffer cache's masked update inside one lock's pages
                const u64 mask = (u64(rng()) << 32) | rng();
                const bool track = rng() & 1;
                const u64 base = first & ~u64(63);
                const auto wanted = [&](u64 p) { return (mask >> (p - base)) & 1; };
                bool possible = true;
                for (u64 p = base; p < base + 64; ++p) {
                    if (wanted(p) && (track ? writes[p] >= 200 : writes[p] <= 0)) {
                        possible = false;
                    }
                }
                if (!possible || !mask) {
                    break;
                }
                u64 lo = base, hi = base + 64;
                while (!wanted(lo)) ++lo;
                while (!wanted(hi - 1)) --hi;
                if (track) {
                    PageWatch::UpdateRange<true, false>(w.pages.data(), w.deferred, lo, hi, false,
                                                        w.deferred.Any(), wanted, w.Protector());
                } else {
                    PageWatch::UpdateRange<false, false>(w.pages.data(), w.deferred, lo, hi, false,
                                                         w.deferred.Any(), wanted, w.Protector());
                }
                for (u64 p = lo; p < hi; ++p) {
                    if (wanted(p)) {
                        writes[p] += track ? 1 : -1;
                        assert(!w.deferred.Test(p));
                    }
                }
                w.Check("masked update");
                break;
            }
            case 7: // a copy is about to read
                PageWatch::FlushRange(w.pages.data(), w.deferred, first, last, w.Protector());
                for (u64 p = first; p < last; ++p) assert(!w.deferred.Test(p));
                w.Check("flush");
                break;
            }
            for (u64 p = 0; p < Pages; ++p) {
                assert(w.pages[p].num_write_watchers == writes[p]);
                assert(w.pages[p].num_read_watchers == reads[p]);
            }
        }
        PageWatch::FlushRange(w.pages.data(), w.deferred, 0, Pages, w.Protector());
        assert(!w.deferred.Any());
        w.Check("final flush");
    }
    std::printf("page watch: ok\n");
    return 0;
}
