// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <atomic>
#include "common/types.h"
#include "video_core/page_state.h"

/// The page watcher bookkeeping of PageManager, without the locks and the OS call, so that a test
/// can run it against a model (tests/test_page_watch.cpp).
///
/// gow3 (level-start hitches): deferred write protection. Protecting pages costs about 150 ns a
/// page in the kernel and cannot be batched; a level's first frames register 400-700 new textures
/// (150-290 thousand pages), 18-50 ms on the thread that records the draws. A new texture's pages
/// only have to be protected before its texels are read from guest memory, and that read happens
/// on the copy threads. So tracking such a texture counts the watcher at once and marks the pages
/// "deferred"; the copy applies the protection (FlushRange) right before it reads.
///
/// What keeps this correct for everyone else: any other update of a deferred page (another
/// texture, the buffer cache, a readback, an untrack) applies the page's protection as it is due
/// then and clears the mark. Nobody ever counts on a page that is marked but not protected.
namespace VideoCore::PageWatch {

constexpr u64 PAGE_BYTES = 4096;

/// One bit per page; `words` is zero-filled storage for every page a caller can name. The bits of
/// a page are changed only under that page's lock, and pages under different locks never share a
/// word as long as a lock covers a multiple of 64 pages.
///
/// The total is kept per call, not per page (the recording thread marks and the copy threads
/// clear: a shared counter touched for each of 200 thousand pages would cost what this saves).
/// It is raised before the lock of the marked pages is released and lowered after their marks
/// are cleared, so it is never below the number of marks a thread can rely on seeing: those made
/// under a lock it holds, or made before work that names the pages was handed to it.
class DeferredPages {
public:
    explicit DeferredPages(u64* words_) : words{words_} {}

    /// False means: no page the caller could have to handle is marked.
    bool Any() const noexcept {
        return total.load(std::memory_order_acquire) != 0;
    }

    u64 Total() const noexcept {
        return total.load(std::memory_order_relaxed);
    }

    bool Test(u64 page) const noexcept {
        return (words[page >> 6] >> (page & 63)) & 1;
    }

    /// Whether the 64 pages of `page`'s word are all unmarked.
    bool NoneInWord(u64 page) const noexcept {
        return words[page >> 6] == 0;
    }

    /// Whether the page was not marked before. The caller reports the sum with Marked().
    bool Set(u64 page) noexcept {
        u64& word = words[page >> 6];
        const u64 bit = u64(1) << (page & 63);
        if (word & bit) {
            return false;
        }
        word |= bit;
        return true;
    }

    /// Whether the page was marked. The caller reports the sum with Cleared().
    bool Clear(u64 page) noexcept {
        u64& word = words[page >> 6];
        const u64 bit = u64(1) << (page & 63);
        if (!(word & bit)) {
            return false;
        }
        word &= ~bit;
        return true;
    }

    void Marked(u64 pages) noexcept {
        if (pages) {
            total.fetch_add(pages, std::memory_order_release);
        }
    }

    void Cleared(u64 pages) noexcept {
        if (pages) {
            total.fetch_sub(pages, std::memory_order_release);
        }
    }

private:
    u64* words;
    alignas(64) std::atomic<u64> total{0};
};

/// Adds (track) or removes one watcher on the pages [page, page_end) for which updated(page) is
/// true, and calls protect(first page, bytes, permission) for each run of pages whose protection
/// has to change. `pages` and `deferred` are indexed by page number.
///
/// With `defer` (write watchers being added only) no protection is applied: a page that would be
/// protected now is marked instead.
///
/// `check_deferred` is deferred.Any(), read by the caller once it holds the pages' lock (the
/// marks are only looked at when it is true, so their storage need not exist before the first
/// deferred update of a range).
template <bool track, bool is_read, typename Updated, typename ProtectFn>
void UpdateRange(PageState* pages, DeferredPages& deferred, u64 page, u64 page_end, bool defer,
                 bool check_deferred, Updated&& updated, ProtectFn&& protect) {
    auto perms = pages[page].Perms();
    u64 range_begin = 0;
    u64 range_bytes = 0;
    u64 potential_range_bytes = 0;

    const auto release_pending = [&] {
        if (range_bytes > 0) {
            // Perform pending (un)protect action
            protect(range_begin, range_bytes, perms);
            range_bytes = 0;
            potential_range_bytes = 0;
        }
    };
    u64 marked = 0;
    u64 cleared = 0;

    for (; page != page_end; ++page) {
        PageState& state = pages[page];
        const bool update = updated(page);

        // Apply the change to the page state
        const u8 new_count =
            update ? state.template AddDelta<track ? 1 : -1, is_read>()
                   : state.template AddDelta<0, is_read>();

        if (auto new_perms = state.Perms(); new_perms != perms) [[unlikely]] {
            // If the protection changed add pending (un)protect action
            release_pending();
            perms = new_perms;
        } else if (range_bytes != 0) {
            // If the protection did not change, extend the potential range
            potential_range_bytes += PAGE_BYTES;
        }

        // If the page is not being updated, skip it
        if (!update) {
            continue;
        }

        // Whether the page must be (un)protected
        bool change = (new_count == 0 && !track) || (new_count == 1 && track);
        if (defer) {
            if (change) {
                marked += deferred.Set(page);
            }
            continue;
        }
        // A protection that was put off is applied by whoever updates the page next.
        if (check_deferred && deferred.Clear(page)) [[unlikely]] {
            ++cleared;
            change = true;
        }
        if (change) {
            if (range_bytes == 0) {
                // Start a new potential range
                range_begin = page;
                potential_range_bytes = PAGE_BYTES;
            }
            // Extend current range up to potential range
            range_bytes = potential_range_bytes;
        }
    }

    // Add pending (un)protect action
    release_pending();
    deferred.Marked(marked);
    deferred.Cleared(cleared);
}

/// Applies the protection of the marked pages in [page, page_end) and clears their marks.
/// Returns how many pages that were.
template <typename ProtectFn>
u64 FlushRange(const PageState* pages, DeferredPages& deferred, u64 page, u64 page_end,
               ProtectFn&& protect) {
    u64 run_begin = 0;
    u64 run_bytes = 0;
    u64 cleared = 0;
    Core::MemoryPermission run_perms{};
    const auto release = [&] {
        if (run_bytes > 0) {
            protect(run_begin, run_bytes, run_perms);
            run_bytes = 0;
        }
    };
    while (page != page_end) {
        if ((page & 63) == 0 && page_end - page >= 64 && deferred.NoneInWord(page)) {
            release();
            page += 64;
            continue;
        }
        if (!deferred.Clear(page)) {
            release();
            ++page;
            continue;
        }
        ++cleared;
        const auto perms = pages[page].Perms();
        if (run_bytes > 0 && perms != run_perms) {
            release();
        }
        if (run_bytes == 0) {
            run_begin = page;
            run_perms = perms;
        }
        run_bytes += PAGE_BYTES;
        ++page;
    }
    release();
    deferred.Cleared(cleared);
    return cleared;
}

} // namespace VideoCore::PageWatch
