// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (RAM5): the commit limit a Windows job puts on this process.
//
// A job may limit what a process commits: a launcher's or a sandbox's limit, and tools\job_limit.py,
// which gives the game alone a hard commit limit that no page file lifts (the crash matrix's "PC whose
// page file cannot grow"). GlobalMemoryStatusEx does not show such a limit (measured: a process in a
// job of 1,024 MiB read 28,413 MiB of free commit and its commit failed at 960 MiB), so the game
// would plan with commit it cannot have. Header only: it is read where the free commit is read.

#pragma once

#include <cstdint>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace Vulkan::HostMemory {

/// The limit a job puts on this process's commit, in bytes; 0 when there is none (or not Windows).
/// A limit for the whole job counts as one for this process (its other processes are not asked).
/// (Asked every time: a job can be put on a running process, and the answer costs one system call.)
inline uint64_t JobCommitLimitBytes() {
#ifdef _WIN32
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    if (!QueryInformationJobObject(nullptr, JobObjectExtendedLimitInformation, &info, sizeof(info),
                                   nullptr)) {
        return 0; // in no job
    }
    const DWORD flags = info.BasicLimitInformation.LimitFlags;
    uint64_t limit = 0;
    if (flags & JOB_OBJECT_LIMIT_PROCESS_MEMORY) {
        limit = info.ProcessMemoryLimit;
    }
    if ((flags & JOB_OBJECT_LIMIT_JOB_MEMORY) && (limit == 0 || info.JobMemoryLimit < limit)) {
        limit = info.JobMemoryLimit;
    }
    return limit;
#else
    return 0;
#endif
}

/// What is left under a limit of `limit` bytes for a process that has `own` bytes committed, and no
/// more than the system's `system_free`; `limit` 0 = no limit.
constexpr uint64_t CommitRoom(uint64_t system_free, uint64_t limit, uint64_t own) {
    if (limit == 0) {
        return system_free;
    }
    const uint64_t room = limit > own ? limit - own : 0;
    return room < system_free ? room : system_free;
}

/// What this process may still commit under its job's limit; UINT64_MAX when there is none.
inline uint64_t JobCommitRoomBytes() {
#ifdef _WIN32
    const uint64_t limit = JobCommitLimitBytes();
    if (limit == 0) {
        return UINT64_MAX;
    }
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(),
                                 reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        return UINT64_MAX;
    }
    return CommitRoom(UINT64_MAX, limit, pmc.PrivateUsage);
#else
    return UINT64_MAX;
#endif
}

} // namespace Vulkan::HostMemory
