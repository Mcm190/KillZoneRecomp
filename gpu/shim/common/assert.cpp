// gow3: GPU-side assertion failures stop the port with exit code 23.
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include "common/assert.h"
#include "common/logging/log.h"
#include "common/thread.h"
#include "gow3_guarded_assert.h"

void assert_fail_impl() {
    // A draw-preparation worker reading ahead of the GPU thread: back to its recovery point.
    Gow3GuardedAssert::Recover();
    std::fflush(stdout);
    // The thread tells a read in command order (GPU command thread) from anything else.
    std::fprintf(stderr, "STOP: GPU library assertion failed (see GPU log above); thread %s\n",
                 Common::GetCurrentThreadName().c_str());
    std::_Exit(23);
}

[[noreturn]] void unreachable_impl() {
    assert_fail_impl();
    throw std::runtime_error("Unreachable code");
}

void assert_fail_debug_msg(const char* msg) {
    LOG_CRITICAL(Debug, "Assertion Failed!\n{}", msg);
    assert_fail_impl();
}
