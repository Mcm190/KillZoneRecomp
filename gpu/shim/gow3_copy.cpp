// SPDX-License-Identifier: GPL-2.0-or-later
#include "gow3_copy.h"
#include "gow3_threads.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "gow3_toggles.h"
#include "common/thread.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace Gow3Copy {
namespace {

thread_local bool in_copy_thread = false;

class Pool {
public:
    Pool() {
        // Copies are on the critical path (fences wait for them): normal priority, a quarter
        // of the hardware threads available to the process (Steam Deck 2).
        unsigned count = std::clamp(Gow3Threads::Available() / 4, 1u, 4u);
        if (const char* env = std::getenv("GOW3_COPY_THREADS")) {
            count = static_cast<unsigned>(std::clamp(std::atoi(env), 0, 16));
        }
        epochs.emplace_back();
        for (unsigned i = 0; i < count; ++i) {
            threads.emplace_back([this, i] { Loop(i); });
        }
    }
    ~Pool() {
        {
            std::scoped_lock lk{mutex};
            stop = true;
        }
        cv.notify_all();
        for (auto& thread : threads) {
            thread.join();
        }
    }

    bool Enabled() const {
        return !threads.empty();
    }

    void Async(std::function<void()> task) {
        {
            std::scoped_lock lk{mutex};
            const u64 epoch = epoch_base + epochs.size() - 1;
            ++epochs.back().pending;
            ++pending;
            async_tasks.push_back({std::move(task), epoch});
        }
        cv.notify_one();
    }

    void AfterCopies(std::function<void()> callback) {
        {
            std::unique_lock lk{mutex};
            if (epochs.size() > 1 || epochs.back().pending != 0 || draining) {
                // Runs once every copy issued so far is done, in order with earlier ones.
                epochs.back().callbacks.push_back(std::move(callback));
                epochs.emplace_back();
                return;
            }
        }
        callback();
    }

    void WaitAll() {
        // The waiting thread helps instead of only spinning.
        while (true) {
            Task task;
            {
                std::scoped_lock lk{mutex};
                if (pending == 0 && epochs.size() == 1 && !draining) {
                    return;
                }
                if (!async_tasks.empty()) {
                    task = std::move(async_tasks.front());
                    async_tasks.pop_front();
                }
            }
            if (task.run) {
                RunAsync(task);
            } else {
                std::this_thread::yield();
            }
        }
    }

    void Run(std::size_t count, const std::function<void(std::size_t)>& task) {
        auto job = std::make_shared<Job>();
        job->task = &task;
        job->count = count;
        {
            std::scoped_lock lk{mutex};
            current = job;
            ++generation;
        }
        cv.notify_all();
        Work(*job);
        // Workers only call the task for indices below count, all done before this returns.
        while (job->done.load(std::memory_order_acquire) < count) {
            std::this_thread::yield();
        }
        std::scoped_lock lk{mutex};
        if (current == job) {
            current.reset();
        }
    }

private:
    using u64 = unsigned long long;
    struct Task {
        std::function<void()> run;
        u64 epoch{};
    };
    /// Copies issued between two AfterCopies() calls, and the callbacks waiting for them.
    struct Epoch {
        std::size_t pending = 0;
        std::vector<std::function<void()>> callbacks;
    };
    struct Job {
        const std::function<void(std::size_t)>* task{};
        std::size_t count{};
        std::atomic<std::size_t> next{0};
        std::atomic<std::size_t> done{0};
    };

    void RunAsync(Task& task) {
        const bool was = in_copy_thread;
        in_copy_thread = true;
        task.run();
        in_copy_thread = was;
        Complete(task.epoch);
    }

    /// Retires a task and runs the callbacks of epochs with nothing left, oldest first. One
    /// thread drains at a time so the callbacks keep their order.
    void Complete(u64 epoch) {
        std::unique_lock lk{mutex};
        --epochs[epoch - epoch_base].pending;
        --pending;
        if (draining) {
            return;
        }
        draining = true;
        while (true) {
            std::vector<std::function<void()>> ready;
            while (epochs.size() > 1 && epochs.front().pending == 0) {
                for (auto& callback : epochs.front().callbacks) {
                    ready.push_back(std::move(callback));
                }
                epochs.pop_front();
                ++epoch_base;
            }
            if (ready.empty()) {
                break;
            }
            lk.unlock();
            for (auto& callback : ready) {
                callback();
            }
            lk.lock();
        }
        draining = false;
    }

    static void Work(Job& job) {
        const bool was = in_copy_thread;
        in_copy_thread = true;
        for (std::size_t i; (i = job.next.fetch_add(1, std::memory_order_relaxed)) < job.count;) {
            (*job.task)(i);
            job.done.fetch_add(1, std::memory_order_release);
        }
        in_copy_thread = was;
    }

    void Loop(unsigned index) {
        Common::SetCurrentThreadName(("gow3:Copy" + std::to_string(index)).c_str());
        u64 seen = 0;
        std::unique_lock lk{mutex};
        while (true) {
            cv.wait(lk, [&] {
                return stop || !async_tasks.empty() || (generation != seen && current);
            });
            if (stop) {
                return;
            }
            if (!async_tasks.empty()) {
                Task task = std::move(async_tasks.front());
                async_tasks.pop_front();
                lk.unlock();
                RunAsync(task);
                lk.lock();
                continue;
            }
            seen = generation;
            const auto job = current;
            lk.unlock();
            Work(*job);
            lk.lock();
        }
    }

    std::vector<std::thread> threads;
    std::mutex mutex;
    std::condition_variable cv;
    std::shared_ptr<Job> current;
    u64 generation = 0;
    bool stop = false;
    std::deque<Task> async_tasks;
    std::deque<Epoch> epochs; ///< back() is open for new copies
    u64 epoch_base = 0;       ///< epoch number of epochs.front()
    std::size_t pending = 0;
    bool draining = false;
};

Pool& GetPool() {
    static Pool pool;
    return pool;
}

struct Batch {
    std::vector<Item> items;
    unsigned long long bytes = 0;
};
thread_local Batch batch;

} // namespace

bool Enabled() {
    return GetPool().Enabled() && !Gow3Toggle::Disabled(Gow3Toggle::ParallelCopies);
}

void Async(std::function<void()> task) {
    if (!Enabled()) {
        task();
        return;
    }
    GetPool().Async(std::move(task));
}

void FlushBatch() {
    if (batch.items.empty()) {
        return;
    }
    auto items = std::make_shared<std::vector<Item>>(std::move(batch.items));
    batch.items = {};
    batch.items.reserve(256);
    batch.bytes = 0;
    Async([items] {
        for (const auto& item : *items) {
            item.run(item);
        }
    });
}

void QueueCopy(const Item& item) {
    if (!Enabled()) {
        item.run(item);
        return;
    }
    // Smaller batches (32 items / 64 KiB, done before the next fence) measured slower.
    batch.items.push_back(item);
    batch.bytes += item.size;
    if (batch.bytes >= 512 * 1024 || batch.items.size() >= 256) {
        FlushBatch();
    }
}

void AfterCopies(std::function<void()> callback) {
    FlushBatch();
    GetPool().AfterCopies(std::move(callback));
}

void WaitAsync() {
    // The caller's own batch runs here: handing it over only to wait for it costs a wakeup.
    if (!batch.items.empty()) {
        for (const auto& item : batch.items) {
            item.run(item);
        }
        batch.items.clear();
        batch.bytes = 0;
    }
    GetPool().WaitAll();
}

void ParallelFor(std::size_t count, const std::function<void(std::size_t)>& task) {
    if (count <= 1 || in_copy_thread || !Enabled()) {
        for (std::size_t i = 0; i < count; ++i) {
            task(i);
        }
        return;
    }
    GetPool().Run(count, task);
}

unsigned long PageProtection(const void* address) {
#ifdef _WIN32
    MEMORY_BASIC_INFORMATION info{};
    return VirtualQuery(address, &info, sizeof(info)) ? info.Protect : 0;
#else
    (void)address;
    return 0;
#endif
}

bool ProbeEnabled() {
    static const bool on = [] {
        const char* env = std::getenv("GOW3_COPY_PROBE");
        return env && env[0] == '1';
    }();
    return on;
}

unsigned long long AbsentPages(unsigned long long address, unsigned long long size) {
#ifdef _WIN32
    constexpr unsigned long long Page = 4096;
    unsigned long long absent = 0;
    PSAPI_WORKING_SET_EX_INFORMATION info[256];
    const HANDLE process = GetCurrentProcess();
    unsigned long long page = address & ~(Page - 1);
    const unsigned long long end = address + size;
    while (page < end) {
        DWORD count = 0;
        for (; count < 256 && page < end; ++count, page += Page) {
            info[count].VirtualAddress = reinterpret_cast<PVOID>(page);
        }
        if (!K32QueryWorkingSetEx(process, info, count * sizeof(info[0]))) {
            break;
        }
        for (DWORD i = 0; i < count; ++i) {
            absent += info[i].VirtualAttributes.Valid ? 0 : 1;
        }
    }
    return absent;
#else
    (void)address;
    (void)size;
    return 0;
#endif
}

unsigned long long AbsentMap(unsigned long long address, unsigned long long size,
                             std::vector<unsigned char>& map) {
    constexpr unsigned long long Page = 4096;
    const unsigned long long first = address & ~(Page - 1);
    map.assign((address + size - first + Page - 1) / Page, 0);
    unsigned long long absent = 0;
#ifdef _WIN32
    PSAPI_WORKING_SET_EX_INFORMATION info[256];
    const HANDLE process = GetCurrentProcess();
    for (std::size_t index = 0; index < map.size();) {
        DWORD count = 0;
        for (; count < 256 && index + count < map.size(); ++count) {
            info[count].VirtualAddress = reinterpret_cast<PVOID>(first + (index + count) * Page);
        }
        if (!K32QueryWorkingSetEx(process, info, count * sizeof(info[0]))) {
            break;
        }
        for (DWORD i = 0; i < count; ++i) {
            if (!info[i].VirtualAttributes.Valid) {
                map[index + i] = 1;
                ++absent;
            }
        }
        index += count;
    }
#endif
    return absent;
}

unsigned long long ZeroPages(unsigned long long address, unsigned long long size,
                             const std::vector<unsigned char>& map) {
    constexpr unsigned long long Page = 4096;
    const unsigned long long first = address & ~(Page - 1);
    const unsigned long long end = address + size;
    unsigned long long zero = 0;
    for (std::size_t index = 0; index < map.size(); ++index) {
        if (!map[index]) {
            continue;
        }
        // Only the part of the page inside the range: the rest is not this copy's memory.
        const unsigned long long from = std::max(first + index * Page, address);
        const unsigned long long to = std::min(first + (index + 1) * Page, end);
        const auto* bytes = reinterpret_cast<const unsigned char*>(from);
        zero += std::all_of(bytes, bytes + (to - from), [](unsigned char b) { return b == 0; });
    }
    return zero;
}

namespace {
struct ProbeUpload {
    unsigned long long address, size;
    std::string text, kind;
    unsigned long long bytes = 0;
    unsigned long long absent = 0, zero = 0;
    unsigned copies = 0, reports = 0;
};
std::mutex probe_mutex;
std::vector<ProbeUpload> probe_uploads;
unsigned long long probe_other_absent = 0, probe_other_zero = 0;
} // namespace

void ProbeDescribe(unsigned long long address, unsigned long long size, std::string text,
                   std::string kind, unsigned long long bytes) {
    std::scoped_lock lock{probe_mutex};
    probe_uploads.push_back({address, size, std::move(text), std::move(kind), bytes});
}

void ProbeNote(unsigned long long address, unsigned long long size, unsigned long long absent,
               unsigned long long zero) {
    std::scoped_lock lock{probe_mutex};
    // The newest upload that holds the copy: an address can be uploaded again.
    for (auto it = probe_uploads.rbegin(); it != probe_uploads.rend(); ++it) {
        if (address >= it->address && address + size <= it->address + it->size) {
            it->absent += absent;
            it->zero += zero;
            ++it->copies;
            return;
        }
    }
    probe_other_absent += absent;
    probe_other_zero += zero;
}

void ProbeReport(bool print, unsigned lines) {
    std::scoped_lock lock{probe_mutex};
    if (print) {
        // The census: every upload described since the last report (an upload that stayed for a
        // second report was counted in the first).
        struct Kind {
            const std::string* name;
            unsigned long long uploads = 0, bytes = 0;
        };
        std::vector<Kind> kinds;
        std::vector<const ProbeUpload*> fresh;
        unsigned long long census_bytes = 0;
        for (const auto& upload : probe_uploads) {
            if (upload.reports != 0 || upload.kind.empty()) {
                continue;
            }
            fresh.push_back(&upload);
            census_bytes += upload.bytes;
            auto kind = std::find_if(kinds.begin(), kinds.end(),
                                     [&](const Kind& k) { return *k.name == upload.kind; });
            if (kind == kinds.end()) {
                kinds.push_back({&upload.kind});
                kind = kinds.end() - 1;
            }
            ++kind->uploads;
            kind->bytes += upload.bytes;
        }
        if (census_bytes >= 32ull << 20) {
            std::sort(kinds.begin(), kinds.end(),
                      [](const Kind& a, const Kind& b) { return a.bytes > b.bytes; });
            std::sort(fresh.begin(), fresh.end(),
                      [](const auto* a, const auto* b) { return a->bytes > b->bytes; });
            std::printf("       upload census: %zu image uploads copy %.1f MB; %zu kinds, by "
                        "bytes:\n",
                        fresh.size(), census_bytes / 1e6, kinds.size());
            for (std::size_t i = 0; i < kinds.size() && i < 16; ++i) {
                std::printf("         %8.1f MB in %4llu: %s\n", kinds[i].bytes / 1e6,
                            kinds[i].uploads, kinds[i].name->c_str());
            }
            for (std::size_t i = 0; i < fresh.size() && i < 8; ++i) {
                std::printf("         largest: %.1f MB: %s\n", fresh[i]->bytes / 1e6,
                            fresh[i]->text.c_str());
            }
        }
        std::vector<const ProbeUpload*> hit;
        unsigned long long absent = 0, zero = 0, bytes = 0, all_zero_uploads = 0, all_zero_bytes = 0;
        for (const auto& upload : probe_uploads) {
            if (upload.absent == 0) {
                continue;
            }
            hit.push_back(&upload);
            absent += upload.absent;
            zero += upload.zero;
            bytes += upload.size;
            // Every page of the upload was outside the working set and held zeros: nothing had
            // written the memory this upload read.
            if (upload.zero * 4096 + 4096 > upload.size && upload.zero == upload.absent) {
                ++all_zero_uploads;
                all_zero_bytes += upload.size;
            }
        }
        if (!hit.empty() || probe_other_absent) {
            std::printf("       copy probe: %zu uploads (%.1f MB) had %llu source pages outside the "
                        "working set, %llu of them all zero; %llu uploads (%.1f MB) were zeros from "
                        "end to end; copies that are no image upload: %llu such pages, %llu zero\n",
                        hit.size(), bytes / 1e6, absent, zero, all_zero_uploads, all_zero_bytes / 1e6,
                        probe_other_absent, probe_other_zero);
            std::sort(hit.begin(), hit.end(),
                      [](const auto* a, const auto* b) { return a->absent > b->absent; });
            for (std::size_t i = 0; i < hit.size() && i < lines; ++i) {
                std::printf("         %#llx %llu KiB: %llu pages, %llu zero: %s\n", hit[i]->address,
                            hit[i]->size >> 10, hit[i]->absent, hit[i]->zero, hit[i]->text.c_str());
            }
        }
    }
    // An upload whose copy has not run yet stays for one more report.
    std::erase_if(probe_uploads, [](const ProbeUpload& upload) {
        return upload.copies != 0 || upload.reports != 0;
    });
    for (auto& upload : probe_uploads) {
        ++upload.reports;
    }
    probe_other_absent = 0;
    probe_other_zero = 0;
}

} // namespace Gow3Copy
