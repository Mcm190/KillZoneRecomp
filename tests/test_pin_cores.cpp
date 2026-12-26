// gow3 (issue #22, hybrid CPUs): which cores GOW3_PIN gives the GPU threads, for the CPU layouts
// players report (Windows CPU sets: efficiency class, logical ids per core).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#ifdef _WIN32
#include "gow3_threads.h"

using Gow3Threads::CoreInfo;

// `fast` cores of efficiency 1 (with SMT when `smt`), then `slow` single-thread cores of class 0;
// a layout with no slow cores uses class 0 for all (AMD, older Intel).
static std::vector<CoreInfo> Layout(unsigned fast, bool smt, unsigned slow) {
    std::vector<CoreInfo> cores;
    ULONG id = 256;
    const unsigned fast_class = slow ? 1 : 0;
    for (unsigned c = 0; c < fast; ++c) {
        CoreInfo core{c, fast_class, {id++}};
        if (smt) {
            core.ids.push_back(id++);
        }
        cores.push_back(core);
    }
    for (unsigned c = 0; c < slow; ++c) {
        cores.push_back({fast + c, 0, {id++}});
    }
    return cores;
}

static int failures = 0;
static void Check(const char* name, bool ok, const char* why) {
    std::printf("%s %s: %s\n", ok ? "ok  " : "FAIL", name, why);
    failures += !ok;
}

int main() {
    char why[160];
    std::vector<std::vector<ULONG>> hot;
    std::vector<ULONG> rest;
    // i9-14900K: 8 P-cores with SMT (ids 256..271), 16 E-cores (272..287).
    {
        const auto cores = Layout(8, true, 16);
        const bool on = Gow3Threads::ChooseHotCores(cores, 3, true, hot, rest, why, sizeof(why));
        bool hot_on_p = on && hot.size() == 3;
        for (const auto& ids : hot) {
            hot_on_p = hot_on_p && ids.size() == 2 && ids[0] >= 256 && ids[1] < 272;
        }
        // The rest: the other 5 P-cores (10 ids) and the 16 E-cores.
        Check("14900K default", hot_on_p && rest.size() == 26, why);
        const bool on2 = Gow3Threads::ChooseHotCores(cores, 3, false, hot, rest, why, sizeof(why));
        bool only_p = on2 && rest.size() == 10;
        for (const ULONG id : rest) {
            only_p = only_p && id < 272;
        }
        Check("14900K GOW3_PIN_ECORES=0", only_p, why);
    }
    // i5-13400 / 12600K: 6 P-cores with SMT, 4 E-cores: 3 hot, 3 P (6 ids) + 4 E in the rest.
    {
        const bool on = Gow3Threads::ChooseHotCores(Layout(6, true, 4), 3, true, hot, rest, why, sizeof(why));
        Check("6P+4E default", on && rest.size() == 10, why);
    }
    // i5-12400: 6 cores with SMT, no E-cores (pin6 notes): 3 hot, 3 cores (6 ids) in the rest.
    {
        const bool on = Gow3Threads::ChooseHotCores(Layout(6, true, 0), 3, true, hot, rest, why, sizeof(why));
        Check("12400 (6 cores)", on && rest.size() == 6, why);
    }
    // 5800X3D: 8 cores with SMT.
    {
        const bool on = Gow3Threads::ChooseHotCores(Layout(8, true, 0), 3, true, hot, rest, why, sizeof(why));
        Check("5800X3D", on && rest.size() == 10, why);
    }
    // i5-12450H style: 4 P-cores with SMT, 4 E-cores: too few fast cores, pinning off.
    {
        const bool on = Gow3Threads::ChooseHotCores(Layout(4, true, 4), 3, true, hot, rest, why, sizeof(why));
        Check("4P+4E (off)", !on && std::strstr(why, "performance") != nullptr, why);
    }
    // Ultra 7 265K (Arrow Lake): 8 P-cores WITHOUT SMT, 12 E-cores: pinning off.
    {
        const bool on = Gow3Threads::ChooseHotCores(Layout(8, false, 12), 3, true, hot, rest, why, sizeof(why));
        Check("265K no SMT (off)", !on, why);
    }
    if (failures) {
        std::printf("FAIL: %d pinning layouts\n", failures);
        return 1;
    }
    std::printf("PASS: GOW3_PIN core choice (hybrid and plain layouts)\n");
    return 0;
}
#else
int main() {
    std::printf("PASS: GOW3_PIN core choice (Windows only)\n");
    return 0;
}
#endif
