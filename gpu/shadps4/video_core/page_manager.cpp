// SPDX-FileCopyrightText: Copyright 2024 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <boost/container/small_vector.hpp>
#include "gow3_toggles.h"
#include "common/assert.h"
#include "common/debug.h"
#include "common/div_ceil.h"
#include "common/error.h"
#include "common/range_lock.h"
#include "common/signal_context.h"
#include "gow3_guest_image.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>
#include <unordered_map>
#include <vector>
#include "core/emulator_settings.h"
#include "core/memory.h"
#include "core/signals.h"
#include "video_core/page_manager.h"
#include "video_core/page_state.h"
#include "video_core/page_watch.h"
#include "video_core/renderer_vulkan/vk_rasterizer.h"

#ifndef _WIN64
#include <sys/mman.h>
#include "common/adaptive_mutex.h"
#else
#include <windows.h>
#endif

#ifdef __linux__
#include <thread>
#include <fcntl.h>
#include <linux/userfaultfd.h>
#include <poll.h>
#include <unordered_set>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <mutex>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#else
#include "common/spin_lock.h"
#endif

namespace VideoCore {

constexpr size_t PM_PAGE_SIZE = 4_KB;
constexpr size_t PM_PAGE_BITS = 12;

struct PageManager::Impl {
    using PageState = VideoCore::PageState;

    static constexpr size_t ADDRESS_BITS = 40;
    static constexpr size_t NUM_ADDRESS_PAGES = 1ULL << (40 - PM_PAGE_BITS);
    static constexpr size_t NUM_ADDRESS_LOCKS = NUM_ADDRESS_PAGES / PAGES_PER_LOCK;
    inline static Vulkan::Rasterizer* rasterizer;

    Impl() = default;
    virtual ~Impl() {
#ifdef _WIN64
        VirtualFree(deferred_bits, 0, MEM_RELEASE);
#else
        munmap(deferred_bits, DEFERRED_BYTES);
#endif
    }

    virtual void OnMap(VAddr address, size_t size) {
        // No-op
    }

    virtual void OnUnmap(VAddr address, size_t size) {
        // No-op
    }

    virtual void Protect(VAddr address, size_t size, Core::MemoryPermission perms) = 0;

    // gow3: GOW3_FAULT_PROFILE=1 prints, every 5 s, the guest instructions whose faults on GPU
    // tracked pages cost the most time (game code that waits for the GPU; from iss_pc). Raw
    // addresses: subtract "Guest image base" (game.log) for guest offsets.
    struct FaultSite {
        u64 count = 0, ns = 0, caller = 0;
        std::array<u64, 4> guest_callers{};
        VAddr last = 0;
        bool write = false;
    };
    static void ProfileFault(void* context, VAddr addr, bool write, u64 ns) {
        static const bool enabled = [] {
            const char* e = std::getenv("GOW3_FAULT_PROFILE");
            return e && *e == '1';
        }();
        if (!enabled) {
            return;
        }
        static std::mutex mutex;
        static std::unordered_map<u64, FaultSite> sites;
        static auto window = std::chrono::steady_clock::now();
        const u64 rip = reinterpret_cast<u64>(Common::GetRip(context));
#ifdef _WIN32
        const u64 rsp = static_cast<EXCEPTION_POINTERS*>(context)->ContextRecord->Rsp;
#else
        const u64 rsp =
            static_cast<u64>(static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RSP]);
#endif
        // The return address at the top of the stack (right for leaf routines such as memcpy).
        const u64 caller = rsp ? *reinterpret_cast<const u64*>(rsp) : 0;
        // Deeper callers: the first guest-image addresses found in the next 64 stack words (a
        // heuristic; names the game code that called a library copy routine).
        std::array<u64, 4> guest_callers{};
        if (rsp) {
            const auto* stack = reinterpret_cast<const u64*>(rsp);
            for (u32 i = 1, found = 0; i < 64 && found < guest_callers.size(); ++i) {
                if (Gow3GuestImage::Offset(stack[i]) != ~u64{0}) {
                    guest_callers[found++] = stack[i];
                }
            }
        }
        std::scoped_lock lock{mutex};
        auto& site = sites[rip];
        ++site.count;
        site.ns += ns;
        site.last = addr;
        site.write = write;
        site.caller = caller;
        site.guest_callers = guest_callers;
        const auto now = std::chrono::steady_clock::now();
        if (now - window < std::chrono::seconds(5)) {
            return;
        }
        window = now;
        std::vector<std::pair<u64, FaultSite>> top(sites.begin(), sites.end());
        std::sort(top.begin(), top.end(),
                  [](const auto& a, const auto& b) { return a.second.ns > b.second.ns; });
        // Guest offsets where the address is in the guest image, else the host address.
        const auto name = [](u64 address) {
            const u64 offset = Gow3GuestImage::Offset(address);
            return static_cast<unsigned long long>(offset != ~u64{0} ? offset : address);
        };
        std::printf("Fault profile (5 s; guest offsets):");
        for (size_t i = 0; i < top.size() && i < 10; ++i) {
            const auto& s = top[i].second;
            std::printf(" [%s %#llx<-%#llx x%llu %.1f ms @%#llx stack", s.write ? "W" : "R",
                        name(top[i].first), name(s.caller),
                        static_cast<unsigned long long>(s.count), s.ns / 1e6,
                        static_cast<unsigned long long>(s.last));
            for (const u64 c : s.guest_callers) {
                if (c) {
                    std::printf(" %#llx", name(c));
                }
            }
            std::printf("]");
        }
        std::printf("\n");
        std::fflush(stdout);
        sites.clear();
    }

    static bool GuestFaultSignalHandler(void* context, void* fault_address) {
        const auto start = std::chrono::steady_clock::now();
        const bool handled = HandleGuestFault(context, fault_address);
        ProfileFault(context, reinterpret_cast<VAddr>(fault_address), Common::IsWriteError(context),
                     static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                          std::chrono::steady_clock::now() - start)
                                          .count()));
        return handled;
    }

    // gow3: GOW3_NOWAIT_WRITES=<offset>[,<offset>...] (guest offsets, hex; from iss_pc): guest
    // instructions whose write faults take the page over without reading the GPU data back
    // (BufferCache::NoWaitWrite). For pages the game refills while it never reads what the GPU
    // wrote there.
    static bool IsNoWaitWriteSite(void* context) {
        static const std::vector<u64> sites = [] {
            std::vector<u64> list;
            const char* e = std::getenv("GOW3_NOWAIT_WRITES");
            for (const char* p = e; p && *p;) {
                char* end = nullptr;
                const u64 offset = std::strtoull(p, &end, 16);
                if (end == p) {
                    break;
                }
                list.push_back(offset);
                p = *end ? end + 1 : end;
            }
            if (!list.empty()) {
                std::printf("No-wait writes: %zu guest instruction(s)\n", list.size());
            }
            return list;
        }();
        if (sites.empty()) {
            return false;
        }
        const u64 offset = Gow3GuestImage::Offset(reinterpret_cast<u64>(Common::GetRip(context)));
        return std::find(sites.begin(), sites.end(), offset) != sites.end();
    }

    static bool HandleGuestFault(void* context, void* fault_address) {
        const auto addr = reinterpret_cast<VAddr>(fault_address);
        // gow3: the draw recording thread handles its faults inline too (vk_draw_pipe.h).
        const auto is_gpu_thread = rasterizer->IsGpuSideThread();
        if (is_gpu_thread) {
            Gow3Stats::gpu_signal_faults.fetch_add(1, std::memory_order_relaxed);
        }
        if (Common::IsWriteError(context)) {
            Gow3Stats::Timer timer{Gow3Stats::t_write_faults};
            const bool nowait = !is_gpu_thread && IsNoWaitWriteSite(context);
            return rasterizer->OnWriteFault(addr, is_gpu_thread, nowait);
        } else {
            Gow3Stats::read_faults.fetch_add(1, std::memory_order_relaxed);
            Gow3Stats::Timer timer{Gow3Stats::t_read_faults};
            // gow3 (upstream c01ae7e6): the probe stays within the faulting page.
            const auto size = std::min<u64>(8, PageManager::GetNextPageAddr(addr) - addr);
            return rasterizer->ReadMemory(addr, size, is_gpu_thread);
        }
        return false;
    }

    template <bool track, bool is_read>
    void UpdatePageWatchers(VAddr addr, u64 size, bool defer = false) {
        RENDERER_TRACE;

        const size_t page = addr >> PM_PAGE_BITS;
        const u64 page_end = Common::DivCeil(addr + size, PM_PAGE_SIZE);

        // Acquire locks for the range of pages
        const auto lock_start = locks.begin() + (page / PAGES_PER_LOCK);
        const auto lock_end = locks.begin() + Common::DivCeil(page_end, PAGES_PER_LOCK);
        Common::RangeLockGuard lk(lock_start, lock_end);

        const u64 aligned_addr = page << PM_PAGE_BITS;
        const u64 aligned_end = page_end << PM_PAGE_BITS;
        if (!rasterizer->IsMapped(aligned_addr, aligned_end - aligned_addr)) {
            LOG_WARNING(Render,
                        "Tracking memory region {:#x} - {:#x} which is not fully GPU mapped.",
                        aligned_addr, aligned_end);
        }

        // The bookkeeping itself is in page_watch.h (unchanged from here, plus the deferred
        // protection of new textures).
        const bool check_deferred = deferred.Any();
        if (defer || check_deferred) {
            PrepareDeferredBits(page, page_end);
        }
        PageWatch::UpdateRange<track, is_read>(
            cached_pages.data(), deferred, page, page_end, defer, check_deferred,
            [](u64) { return true; },
            [this](u64 first_page, u64 bytes, Core::MemoryPermission perms) {
                RENDERER_TRACE;
                Protect(first_page << PM_PAGE_BITS, bytes, perms);
            });
    }

    template <bool track, bool is_read>
    void UpdatePageWatchersForRegion(VAddr base_addr, RegionBits& mask) {
        RENDERER_TRACE;
        auto start_range = mask.FirstRange();
        auto end_range = mask.LastRange();

        if (start_range.second == end_range.second) {
            // if all pages are contiguous, use the regular UpdatePageWatchers
            const VAddr start_addr = base_addr + (start_range.first << PM_PAGE_BITS);
            const u64 size = (start_range.second - start_range.first) << PM_PAGE_BITS;
            return UpdatePageWatchers<track, is_read>(start_addr, size);
        }

        size_t base_page = (base_addr >> PM_PAGE_BITS);
        ASSERT(base_page % PAGES_PER_LOCK == 0);
        std::scoped_lock lk(locks[base_page / PAGES_PER_LOCK]);
        const bool check_deferred = deferred.Any();
        if (check_deferred) {
            PrepareDeferredBits(base_page + start_range.first, base_page + end_range.second);
        }
        PageWatch::UpdateRange<track, is_read>(
            cached_pages.data(), deferred, base_page + start_range.first,
            base_page + end_range.second, false, check_deferred,
            [&mask, base_page](u64 page) { return mask.Get(page - base_page); },
            [this](u64 first_page, u64 bytes, Core::MemoryPermission perms) {
                RENDERER_TRACE;
                Protect(first_page << PM_PAGE_BITS, bytes, perms);
            });
    }

    /// gow3 (level-start hitches): applies the write protection that TrackDeferred put off for
    /// the pages touching [addr, addr + size); returns how many pages that were. Any thread;
    /// cheap when nothing is put off.
    u64 FlushDeferred(VAddr addr, u64 size) {
        if (!deferred.Any()) {
            return 0;
        }
        const size_t page = addr >> PM_PAGE_BITS;
        const u64 page_end = Common::DivCeil(addr + size, PM_PAGE_SIZE);
        const auto lock_start = locks.begin() + (page / PAGES_PER_LOCK);
        const auto lock_end = locks.begin() + Common::DivCeil(page_end, PAGES_PER_LOCK);
        Common::RangeLockGuard lk(lock_start, lock_end);
        PrepareDeferredBits(page, page_end);
        return PageWatch::FlushRange(
            cached_pages.data(), deferred, page, page_end,
            [this](u64 first_page, u64 bytes, Core::MemoryPermission perms) {
                Gow3Stats::Timer timer{Gow3Stats::t_protect_deferred};
                Protect(first_page << PM_PAGE_BITS, bytes, perms);
            });
    }

    /// The deferred marks: one bit per page, 32 MiB of address space. Only address space is
    /// taken here; PrepareDeferredBits backs it in pieces of 64 KiB (the marks of 2 GiB of guest
    /// addresses) where textures are, so this costs well under 1 MiB of memory.
    static constexpr size_t DEFERRED_BYTES = NUM_ADDRESS_PAGES / 8;
    static constexpr size_t DEFERRED_PIECE_BYTES = 64 * 1024;
    static constexpr u64 PAGES_PER_DEFERRED_PIECE = DEFERRED_PIECE_BYTES * 8;
    static constexpr size_t NUM_DEFERRED_PIECES = DEFERRED_BYTES / DEFERRED_PIECE_BYTES;

    static u64* ReserveDeferredBits() {
#ifdef _WIN64
        void* const memory = VirtualAlloc(nullptr, DEFERRED_BYTES, MEM_RESERVE, PAGE_READWRITE);
#else
        void* memory = mmap(nullptr, DEFERRED_BYTES, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (memory == MAP_FAILED) {
            memory = nullptr;
        }
#endif
        ASSERT_MSG(memory, "No address space for the page manager's deferred-protection marks");
        return static_cast<u64*>(memory);
    }

    /// Makes the marks of the pages [page, page_end) readable and writable (all clear when new).
    /// Any thread; called before the marks of a range are looked at or set.
    void PrepareDeferredBits(u64 page, u64 page_end) {
#ifdef _WIN64
        if (page_end <= page) {
            return;
        }
        const u64 last_piece = (page_end - 1) / PAGES_PER_DEFERRED_PIECE;
        for (u64 piece = page / PAGES_PER_DEFERRED_PIECE; piece <= last_piece; ++piece) {
            if (deferred_piece_ready[piece].load(std::memory_order_acquire)) [[likely]] {
                continue;
            }
            // Committing twice is harmless (two threads may get here together).
            void* const address =
                reinterpret_cast<u8*>(deferred_bits) + piece * DEFERRED_PIECE_BYTES;
            const void* const done =
                VirtualAlloc(address, DEFERRED_PIECE_BYTES, MEM_COMMIT, PAGE_READWRITE);
            ASSERT_MSG(done, "No memory for the page manager's deferred-protection marks");
            deferred_piece_ready[piece].store(true, std::memory_order_release);
        }
#else
        // Anonymous memory is backed on first touch.
        (void)page, (void)page_end;
#endif
    }

    std::array<PageState, NUM_ADDRESS_PAGES> cached_pages{};
#ifdef PTHREAD_ADAPTIVE_MUTEX_INITIALIZER_NP
    using LockType = Common::AdaptiveMutex;
#else
    using LockType = Common::SpinLock;
#endif
    std::array<LockType, NUM_ADDRESS_LOCKS> locks{};
    // A lock covers whole words of the deferred bits (page_watch.h).
    static_assert(PAGES_PER_LOCK % 64 == 0);
    u64* const deferred_bits = ReserveDeferredBits();
    std::array<std::atomic<bool>, NUM_DEFERRED_PIECES> deferred_piece_ready{};
    PageWatch::DeferredPages deferred{deferred_bits};
};

#ifdef __linux__
// gow3: write tracking with userfaultfd write-protection instead of mprotect. mprotect takes
// the address space lock for writing and splits mappings; while guest threads fault on
// per-frame buffers and the GPU thread re-protects uploaded pages, every page fault in the
// process (copy threads included) waits for it. UFFDIO_WRITEPROTECT changes page table bits
// under the lock for reading. Read protection (readbacks) still uses mprotect: userfaultfd
// write-protection cannot deny reads. GOW3_UFFD=1.
struct UffdImpl : public PageManager::Impl {
private:
    std::jthread ufd_thread;
    int uffd;
    std::mutex read_revoked_mutex;
    std::unordered_set<u64> read_revoked_pages; ///< 4 KiB pages denied reads with mprotect
    std::atomic<size_t> num_read_revoked{0};

public:
    UffdImpl(Vulkan::Rasterizer* rasterizer_) : Impl() {
        rasterizer = rasterizer_;
        uffd = syscall(SYS_userfaultfd, O_CLOEXEC | O_NONBLOCK | UFFD_USER_MODE_ONLY);
        if (uffd == -1) {
            LOG_ERROR(Common_Memory,
                      "userfaultfd syscall failed: {}, falling back to signal implementation",
                      Common::GetLastErrorMsg());
            throw std::runtime_error("userfaultfd");
        }

        // Guest memory is a shared memfd mapping: write-protection there needs the shmem
        // feature, and unpopulated pages must be protectable too.
        uffdio_api api{};
        api.api = UFFD_API;
        api.features =
            UFFD_FEATURE_THREAD_ID | UFFD_FEATURE_WP_HUGETLBFS_SHMEM | UFFD_FEATURE_WP_UNPOPULATED;
        if (ioctl(uffd, UFFDIO_API, &api) != 0) {
            LOG_ERROR(Common_Memory,
                      "uffdio_api call failed: {}, falling back to signal implementation",
                      Common::GetLastErrorMsg());
            close(uffd);
            throw std::runtime_error("uffdio_api");
        }

        // Read faults (readbacks) still arrive as signals.
        Core::Signals::Instance()->RegisterAccessViolationHandler(
            GuestFaultSignalHandler, std::numeric_limits<u32>::min());

        ufd_thread = std::jthread([this](std::stop_token token) { UffdHandler(token); });
        std::printf("GPU: memory tracking with userfaultfd write-protection\n");
    }

    ~UffdImpl() = default;

    void OnMap(VAddr address, size_t size) override {
        uffdio_register reg{};
        reg.range.start = address;
        reg.range.len = size;
        reg.mode = UFFDIO_REGISTER_MODE_WP;
        if (ioctl(uffd, UFFDIO_REGISTER, &reg) == -1) {
            LOG_ERROR(Common_Memory, "Uffdio register {:#x}+{:#x} failed: {}", address, size,
                      Common::GetLastErrorMsg());
        }
    }

    void OnUnmap(VAddr address, size_t size) override {
        uffdio_range range{};
        range.start = address;
        range.len = size;
        ioctl(uffd, UFFDIO_UNREGISTER, &range);
    }

    void Protect(VAddr address, size_t size, Core::MemoryPermission perms) override {
        auto& address_space = Core::Memory::Instance()->GetAddressSpace();
        const bool allow_read = True(perms & Core::MemoryPermission::Read);
        const bool allow_write = True(perms & Core::MemoryPermission::Write);
        const u64 first = address >> 12, last = (address + size + 4095) >> 12;
        if (!allow_read) {
            // Readbacks: deny all access with mprotect.
            address_space.Protect(address, size, Core::MemoryPermission::None);
            std::scoped_lock lk{read_revoked_mutex};
            for (u64 page = first; page < last; ++page) {
                read_revoked_pages.insert(page);
            }
            num_read_revoked.store(read_revoked_pages.size(), std::memory_order_release);
            return;
        }
        if (num_read_revoked.load(std::memory_order_acquire) != 0) {
            std::scoped_lock lk{read_revoked_mutex};
            bool restore = false;
            for (u64 page = first; page < last; ++page) {
                restore |= read_revoked_pages.erase(page) != 0;
            }
            num_read_revoked.store(read_revoked_pages.size(), std::memory_order_release);
            if (restore) {
                address_space.Protect(address, size, Core::MemoryPermission::ReadWrite);
            }
        }
        uffdio_writeprotect wp{};
        wp.range.start = address;
        wp.range.len = size;
        wp.mode = allow_write ? UFFDIO_WRITEPROTECT_MODE_DONTWAKE : UFFDIO_WRITEPROTECT_MODE_WP;
        if (ioctl(uffd, UFFDIO_WRITEPROTECT, &wp) == -1) {
            LOG_ERROR(Common_Memory, "Uffdio writeprotect {:#x}+{:#x} failed: {}", address, size,
                      Common::GetLastErrorMsg());
        }
    }

    void UffdHandler(std::stop_token token) {
        Common::SetCurrentThreadName("gow3:Uffd");
        while (!token.stop_requested()) {
            pollfd pollfd{};
            pollfd.fd = uffd;
            pollfd.events = POLLIN;
            // Short timeout so the stop request is seen.
            const int pollres = poll(&pollfd, 1, 100);
            if (pollres <= 0 || !(pollfd.revents & POLLIN)) {
                continue;
            }
            uffd_msg msg;
            const int readret = read(uffd, &msg, sizeof(msg));
            if (readret != sizeof(msg)) {
                continue;
            }
            if (msg.event != UFFD_EVENT_PAGEFAULT) {
                continue;
            }
            const VAddr addr = msg.arg.pagefault.address;
            const auto ptid = msg.arg.pagefault.feat.ptid;
            {
                Gow3Stats::Timer timer{Gow3Stats::t_write_faults};
                rasterizer->OnWriteFault(addr, rasterizer->IsGpuSideThreadId(ptid));
            }
            // Protect() clears with DONTWAKE (it may run for pages nobody waits on).
            uffdio_range wake{};
            wake.start = addr & ~u64(PM_PAGE_SIZE - 1);
            wake.len = PM_PAGE_SIZE;
            ioctl(uffd, UFFDIO_WAKE, &wake);
        }
    }
};
#endif // __linux__

struct SignalImpl : public PageManager::Impl {
    SignalImpl(Vulkan::Rasterizer* rasterizer_) : Impl() {
        rasterizer = rasterizer_;

        // Should be called first.
        constexpr auto priority = std::numeric_limits<u32>::min();
        Core::Signals::Instance()->RegisterAccessViolationHandler(GuestFaultSignalHandler,
                                                                  priority);
    }

    void Protect(VAddr address, size_t size, Core::MemoryPermission perms) override {
        RENDERER_TRACE;
        auto* memory = Core::Memory::Instance();
        auto& impl = memory->GetAddressSpace();
        ASSERT_MSG(perms != Core::MemoryPermission::Write,
                   "Attempted to protect region as write-only which is not a valid permission");
        impl.Protect(address, size, perms);
    }

};

PageManager::PageManager(Vulkan::Rasterizer* rasterizer_) {
#ifdef __linux__
    if (std::getenv("GOW3_UFFD") && std::getenv("GOW3_UFFD")[0] == '1') {
        try {
            impl = std::make_unique<UffdImpl>(rasterizer_);
            LOG_INFO(Config, "Memory tracking method: userfaultfd");
            return;
        } catch (const std::runtime_error& e) {
            // if uffd is unsupported, falls back to SignalImpl
        }
    }
    LOG_INFO(Config, "Memory tracking method: signals");
#endif
    impl = std::make_unique<SignalImpl>(rasterizer_);
}

PageManager::~PageManager() = default;

void PageManager::OnGpuMap(VAddr address, size_t size) {
    impl->OnMap(address, size);
}

void PageManager::OnGpuUnmap(VAddr address, size_t size) {
    impl->OnUnmap(address, size);
}

template <bool track, bool is_read>
void PageManager::UpdatePageWatchers(VAddr addr, u64 size) const {
    impl->UpdatePageWatchers<track, is_read>(addr, size);
}

template <bool track, bool is_read>
void PageManager::UpdatePageWatchersForRegion(VAddr base_addr, RegionBits& mask) const {
    impl->UpdatePageWatchersForRegion<track, is_read>(base_addr, mask);
}

void PageManager::TrackDeferred(VAddr addr, u64 size) const {
    if (Gow3Stats::enabled) {
        Gow3Stats::deferred_marked_pages.fetch_add(
            Common::DivCeil(addr + size, PM_PAGE_SIZE) - (addr >> PM_PAGE_BITS),
            std::memory_order_relaxed);
    }
    impl->UpdatePageWatchers<true, false>(addr, size, true);
}

u64 PageManager::FlushDeferred(VAddr addr, u64 size) const {
    return impl->FlushDeferred(addr, size);
}

template void PageManager::UpdatePageWatchers<true>(VAddr addr, u64 size) const;
template void PageManager::UpdatePageWatchers<false>(VAddr addr, u64 size) const;
template void PageManager::UpdatePageWatchers<true, true>(VAddr addr, u64 size) const;
template void PageManager::UpdatePageWatchers<false, true>(VAddr addr, u64 size) const;
template void PageManager::UpdatePageWatchersForRegion<true, true>(VAddr base_addr,
                                                                   RegionBits& mask) const;
template void PageManager::UpdatePageWatchersForRegion<true, false>(VAddr base_addr,
                                                                    RegionBits& mask) const;
template void PageManager::UpdatePageWatchersForRegion<false, true>(VAddr base_addr,
                                                                    RegionBits& mask) const;
template void PageManager::UpdatePageWatchersForRegion<false, false>(VAddr base_addr,
                                                                     RegionBits& mask) const;

} // namespace VideoCore
