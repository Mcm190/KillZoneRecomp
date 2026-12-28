// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <new>

#ifdef _WIN32
#include <windows.h>
#endif

#include "video_core/renderer_vulkan/vk_host_memory.h"
#include "video_core/renderer_vulkan/vk_job_memory.h"

namespace Vulkan::HostMemory {

uint64_t FreeCommitBytes() {
#ifdef _WIN32
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) {
        return UNKNOWN;
    }
    return std::min<uint64_t>(status.ullAvailPageFile, JobCommitRoomBytes());
#else
    FILE* file = std::fopen("/proc/meminfo", "r");
    if (!file) {
        return UNKNOWN;
    }
    uint64_t available = 0, swap = 0;
    char line[160];
    while (std::fgets(line, sizeof(line), file)) {
        unsigned long long kb = 0;
        if (std::sscanf(line, "MemAvailable: %llu kB", &kb) == 1) {
            available = kb;
        } else if (std::sscanf(line, "SwapFree: %llu kB", &kb) == 1) {
            swap = kb;
        }
    }
    std::fclose(file);
    return available ? (available + swap) * 1024 : UNKNOWN;
#endif
}

namespace Reserve {
namespace {
std::atomic<void*> block{nullptr};
std::atomic<bool> armed{false}, emergency{false};
std::atomic<uint32_t> given{0}, waits{0};

bool Take() {
#ifdef _WIN32
    if (block.load()) {
        return true;
    }
    void* mem = VirtualAlloc(nullptr, ReserveMiB * MiB, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!mem) {
        return false;
    }
    void* expected = nullptr;
    if (!block.compare_exchange_strong(expected, mem)) {
        VirtualFree(mem, 0, MEM_RELEASE);
    }
    return true;
#else
    return false;
#endif
}

[[noreturn]] void GiveUp() {
    // (No allocation here: fixed buffers, and _exit so that no teardown runs while threads draw.)
    char line[512];
    const uint64_t free_now = FreeCommitBytes();
    std::snprintf(line, sizeof(line),
                  "Runtime: out of memory: Windows refused the game more memory and nothing was "
                  "left to give back (%llu MiB of commit free; the reserve was given back %u "
                  "times). Lower the render resolution or the texture pack, or close other "
                  "programs; is the page file large enough?\n",
                  static_cast<unsigned long long>(free_now == UNKNOWN ? 0 : free_now / MiB),
                  given.load());
    std::fputs(line, stdout);
    std::fputs(line, stderr);
    std::fflush(stdout);
    std::fflush(stderr);
    std::_Exit(21);
}

void NewFailed() {
#ifdef _WIN32
    static thread_local uint64_t first = 0, last = 0;
    const uint64_t now = GetTickCount64();
    if (now - last > 1000) {
        first = now; // a new failure, not the same one tried again
    }
    last = now;
    switch (AfterFailure(block.load() != nullptr, now - first)) {
    case OnFailure::GiveReserve:
        Give("an allocation was refused");
        return;
    case OnFailure::Wait:
        emergency.store(true);
        waits.fetch_add(1);
        Sleep(20);
        return;
    case OnFailure::GiveUp:
        GiveUp();
    }
#else
    throw std::bad_alloc{};
#endif
}
} // namespace

void Arm() {
    const char* env = std::getenv("GOW3_COMMIT_RESERVE");
    if ((env && env[0] == '0') || armed.exchange(true)) {
        return;
    }
    const bool taken = Take();
    std::set_new_handler(NewFailed);
    std::printf("Memory: a reserve of %llu MiB of commit is %s: it is given back when Windows "
                "refuses the game memory, and the texture pack then gives its images back\n",
                static_cast<unsigned long long>(ReserveMiB), taken ? "held" : "not there yet");
}

bool Give(const char* why) {
#ifdef _WIN32
    void* mem = block.exchange(nullptr);
    if (!mem) {
        return false;
    }
    VirtualFree(mem, 0, MEM_RELEASE);
    emergency.store(true);
    const uint32_t n = given.fetch_add(1) + 1;
    // (A fixed buffer: this may run inside a failed allocation.)
    char line[256];
    std::snprintf(line, sizeof(line),
                  "OWL note: memory ran out (%s): the game gave back its reserve of %llu MiB and "
                  "frees what it can (time %u)\n",
                  why, static_cast<unsigned long long>(ReserveMiB), n);
    std::fputs(line, stdout);
    std::fflush(stdout);
    return true;
#else
    (void)why;
    return false;
#endif
}

void Tick(uint64_t free_commit_mib) {
    if (!armed.load()) {
        return;
    }
    const int what = OnTick(block.load() != nullptr, free_commit_mib);
    if (what < 0) {
        Give("almost no commit is free");
    } else if (what > 0 && Take() && given.load()) {
        std::printf("Memory: the reserve of %llu MiB is held again (%llu MiB of commit free)\n",
                    static_cast<unsigned long long>(ReserveMiB),
                    static_cast<unsigned long long>(free_commit_mib));
    }
}

bool TakeEmergency() {
    return emergency.exchange(false);
}
} // namespace Reserve

uint64_t FreeRamBytes() {
#ifdef _WIN32
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    return GlobalMemoryStatusEx(&status) ? uint64_t(status.ullAvailPhys) : UNKNOWN;
#else
    FILE* file = std::fopen("/proc/meminfo", "r");
    if (!file) {
        return UNKNOWN;
    }
    uint64_t available = 0;
    char line[160];
    while (std::fgets(line, sizeof(line), file)) {
        unsigned long long kb = 0;
        if (std::sscanf(line, "MemAvailable: %llu kB", &kb) == 1) {
            available = kb;
        }
    }
    std::fclose(file);
    return available ? available * 1024 : UNKNOWN;
#endif
}

uint64_t LowThresholdMb(const char* env) {
    if (!env || !*env) {
        return DEFAULT_LOW_MB;
    }
    char* end = nullptr;
    const unsigned long long value = std::strtoull(env, &end, 10);
    return end && *end == '\0' ? value : DEFAULT_LOW_MB;
}

} // namespace Vulkan::HostMemory
