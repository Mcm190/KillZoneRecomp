// SPDX-License-Identifier: GPL-2.0-or-later

#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

#include "video_core/renderer_vulkan/vk_host_memory.h"
#include "video_core/renderer_vulkan/vk_job_memory.h"

namespace Vulkan::HostMemory {

uint64_t CommitGrowMiB() {
#ifdef _WIN32
    if (JobCommitLimitBytes() != 0) {
        return 0; // a job's limit does not move
    }
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) {
        return 0;
    }
    const uint64_t ram_mib = status.ullTotalPhys / MiB;
    const uint64_t current_mib =
        status.ullTotalPageFile > status.ullTotalPhys
            ? (status.ullTotalPageFile - status.ullTotalPhys) / MiB : 0;
    // PagingFiles: one string a page file, "<path> [<min MB> <max MB>]". "?:\pagefile.sys" and
    // "<path> 0 0" are system-managed; no string at all is a PC without a page file.
    wchar_t list[2048]{};
    DWORD size = sizeof(list) - 2 * sizeof(wchar_t);
    if (RegGetValueW(HKEY_LOCAL_MACHINE,
                     L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management",
                     L"PagingFiles", RRF_RT_REG_MULTI_SZ, nullptr, list, &size) != ERROR_SUCCESS) {
        return 0;
    }
    wchar_t windows[MAX_PATH]{};
    GetSystemWindowsDirectoryW(windows, MAX_PATH);
    uint64_t max_mib = 0, disk_mib = 0;
    for (const wchar_t* entry = list; *entry; entry += std::wcslen(entry) + 1) {
        const std::wstring text{entry};
        unsigned long long set_min = 0, set_max = 0;
        if (const size_t space = text.find(L' '); space != std::wstring::npos) {
            std::swscanf(text.c_str() + space, L"%llu %llu", &set_min, &set_max);
        }
        const wchar_t root[] = {text[0] == L'?' ? windows[0] : text[0], L':', L'\\', 0};
        ULARGE_INTEGER free_bytes{}, total_bytes{};
        if (!GetDiskFreeSpaceExW(root, &free_bytes, &total_bytes, nullptr)) {
            continue;
        }
        max_mib += PageFileMaxMiB(set_max == 0, set_max, ram_mib, total_bytes.QuadPart / MiB);
        disk_mib += free_bytes.QuadPart / MiB;
    }
    return PageFileGrowMiB(max_mib, current_mib, disk_mib);
#else
    return 0;
#endif
}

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

#ifdef _WIN32
// Only the Windows paths give up (elsewhere a refused allocation throws std::bad_alloc), so on
// Linux this is not built: -Werror=unused-function stopped host-memory-test there.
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
#endif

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

bool VideoMemoryRefused(uint64_t bytes) {
#ifdef _WIN32
    if (!armed.load()) {
        return false;
    }
    static thread_local uint64_t first = 0, last = 0;
    const uint64_t now = GetTickCount64();
    if (now - last > 1000) {
        first = now; // a new refusal, not the same one tried again
    }
    last = now;
    const uint64_t free_now = FreeCommitBytes();
    switch (AfterRefusal(block.load() != nullptr, free_now != UNKNOWN,
                         free_now == UNKNOWN ? 0 : free_now / MiB, bytes / MiB, now - first)) {
    case OnRefusal::NotCommit:
        return false;
    case OnRefusal::GiveReserve:
        Give("video memory was refused");
        return true;
    case OnRefusal::Wait:
        emergency.store(true);
        waits.fetch_add(1);
        Sleep(25);
        return true;
    case OnRefusal::GiveUp:
        GiveUp();
    }
    return false;
#else
    (void)bytes;
    return false;
#endif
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
