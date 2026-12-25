// gow3 (issue #22): Gow3ThreadTimes names the busiest thread of a long frame.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#endif
#include "gow3_thread_times.h"

int main() {
#ifdef _WIN32
    std::atomic<bool> stop{false};
    std::thread busy([&] {
        SetThreadDescription(GetCurrentThread(), L"test-busy-thread");
        volatile unsigned long long x = 0;
        while (!stop.load(std::memory_order_relaxed)) {
            x = x + 1;
        }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    Gow3ThreadTimes::OnFlip(false); // first flip: thread list, clock calibration starts
    std::this_thread::sleep_for(std::chrono::milliseconds(600)); // past the 500 ms calibration
    Gow3ThreadTimes::OnFlip(false); // the frame before the long one
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    FILE* f = std::tmpfile();
    if (!f) {
        std::printf("FAIL: no temporary file\n");
        return 1;
    }
    Gow3ThreadTimes::OnFlip(true, f);
    stop = true;
    busy.join();
    char line[1024] = {};
    std::rewind(f);
    const bool read = std::fgets(line, sizeof(line), f) != nullptr;
    std::fclose(f);
    if (!read) {
        std::printf("FAIL: nothing printed\n");
        return 1;
    }
    // The busy thread is listed first, with about the 200 ms it spun (generous bounds).
    const char* at = std::strstr(line, "Stall threads: test-busy-thread ");
    const double ms = at ? std::atof(at + std::strlen("Stall threads: test-busy-thread ")) : 0.0;
    if (!at || ms < 100.0 || ms > 400.0) {
        std::printf("FAIL: %s", line);
        return 1;
    }
    std::printf("PASS: thread times (busiest thread %.0f ms of 200)\n", ms);
#else
    std::printf("PASS: thread times (Windows only)\n");
#endif
    return 0;
}
