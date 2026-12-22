// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: memory figures from Linux /proc text (/proc/self/status, /proc/meminfo). Pure text parsing,
// so the unit test (tests/test_proc_memory.cpp) runs on Windows too; only Linux reads the files.
//
// What maps to the Windows figures of the shader warm-up (vk_warmup_memory.h):
// - private ~ RssAnon + VmSwap: anonymous memory the process has touched. Linux charges untouched
//   mappings to nothing under the default overcommit, so this is the counterpart of PrivateUsage
//   that matters; peak private has no Linux counter and uses VmHWM (peak resident), an upper bound.
// - free commit ~ MemAvailable + SwapFree (as vk_host_memory.cpp's FreeCommitBytes). Under strict
//   overcommit (vm.overcommit_memory=2) CommitLimit - Committed_AS is the real limit: the smaller
//   of the two is used then.

#pragma once

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace Common::ProcMemory {

/// The number after "<key>:" on its own line of /proc text (kB for the memory fields); `found`
/// tells a missing key from a real 0.
inline uint64_t Field(const char* text, const char* key, bool* found = nullptr) {
    const size_t length = std::strlen(key);
    for (const char* line = text; line && *line;) {
        if (!std::strncmp(line, key, length) && line[length] == ':') {
            if (found) {
                *found = true;
            }
            return std::strtoull(line + length + 1, nullptr, 10);
        }
        line = std::strchr(line, '\n');
        if (line) {
            ++line;
        }
    }
    if (found) {
        *found = false;
    }
    return 0;
}

struct Figures {
    uint64_t private_mib = 0;
    uint64_t peak_private_mib = 0;
    uint64_t working_set_mib = 0;
    uint64_t peak_working_set_mib = 0;
    uint64_t free_commit_mib = 0;
    uint64_t free_ram_mib = 0;
};

/// `status`: /proc/self/status, `meminfo`: /proc/meminfo (either may be empty: its figures stay 0),
/// `strict_overcommit`: /proc/sys/vm/overcommit_memory is 2.
inline Figures FromProc(const char* status, const char* meminfo, bool strict_overcommit) {
    Figures out;
    const uint64_t anon = Field(status, "RssAnon"), swapped = Field(status, "VmSwap");
    out.private_mib = (anon + swapped) >> 10;
    out.working_set_mib = Field(status, "VmRSS") >> 10;
    out.peak_working_set_mib = Field(status, "VmHWM") >> 10;
    out.peak_private_mib = out.peak_working_set_mib;
    const uint64_t available = Field(meminfo, "MemAvailable");
    out.free_ram_mib = available >> 10;
    out.free_commit_mib = (available + Field(meminfo, "SwapFree")) >> 10;
    bool have_limit = false, have_committed = false;
    const uint64_t limit = Field(meminfo, "CommitLimit", &have_limit);
    const uint64_t committed = Field(meminfo, "Committed_AS", &have_committed);
    if (strict_overcommit && have_limit && have_committed) {
        const uint64_t left = limit > committed ? (limit - committed) >> 10 : 0;
        if (left < out.free_commit_mib) {
            out.free_commit_mib = left;
        }
    }
    return out;
}

} // namespace Common::ProcMemory
