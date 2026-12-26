// SPDX-License-Identifier: GPL-2.0-or-later
// common/proc_memory.h: the Linux memory figures of the shader warm-up, parsed from sample /proc
// text (Steam Deck-like numbers). Runs on Windows too: no /proc is read.
#undef NDEBUG
#include <cassert>
#include <cstdio>

#include "common/proc_memory.h"

using namespace Common::ProcMemory;

static const char status[] = "Name:\tgow3-probe\n"
                             "VmPeak:\t72000000 kB\n"
                             "VmHWM:\t 9437184 kB\n"
                             "VmRSS:\t 8388608 kB\n"
                             "RssAnon:\t 6291456 kB\n"
                             "RssFile:\t 2097152 kB\n"
                             "VmSwap:\t 1048576 kB\n"
                             "Threads:\t64\n";
static const char meminfo[] = "MemTotal:       16052224 kB\n"
                              "MemFree:          524288 kB\n"
                              "MemAvailable:    4194304 kB\n"
                              "SwapTotal:       8388608 kB\n"
                              "SwapFree:        2097152 kB\n"
                              "CommitLimit:    16220160 kB\n"
                              "Committed_AS:   15171584 kB\n";

int main() {
    bool found = true;
    assert(Field(status, "VmRSS") == 8388608);
    assert(Field(status, "Threads") == 64);
    assert(Field(status, "Vm", &found) == 0 && !found);      // a prefix is not a key
    assert(Field(status, "RssShmem", &found) == 0 && !found); // missing
    assert(Field(status, "Name", &found) == 0 && found);      // present, not a number
    assert(Field("", "VmRSS") == 0 && Field(nullptr, "VmRSS") == 0);
    assert(Field("VmRSS:\t12 kB", "VmRSS") == 12); // last line without a newline

    const Figures normal = FromProc(status, meminfo, false);
    assert(normal.private_mib == 7168);         // (RssAnon + VmSwap) / 1024
    assert(normal.working_set_mib == 8192);
    assert(normal.peak_working_set_mib == 9216);
    assert(normal.peak_private_mib == 9216);    // VmHWM stands in
    assert(normal.free_ram_mib == 4096);        // MemAvailable
    assert(normal.free_commit_mib == 6144);     // MemAvailable + SwapFree

    const Figures strict = FromProc(status, meminfo, true);
    assert(strict.free_commit_mib == 1024);     // CommitLimit - Committed_AS is smaller
    assert(strict.free_ram_mib == 4096);

    const char over[] = "MemAvailable: 1024 kB\nCommitLimit: 100 kB\nCommitted_AS: 200 kB\n";
    assert(FromProc("", over, true).free_commit_mib == 0); // over the limit: nothing left
    assert(FromProc("", over, false).free_commit_mib == 1);

    const Figures empty = FromProc("", "", true); // unreadable files: all zero
    assert(empty.private_mib == 0 && empty.free_commit_mib == 0 && empty.free_ram_mib == 0);
    std::puts("PASS: /proc memory figures");
    return 0;
}
