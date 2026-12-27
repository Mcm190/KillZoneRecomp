// gow3: a failed GPU-library assertion inside a speculative read does not stop the game.
//
// A draw-preparation worker builds the shader specialization of a draw ahead of the GPU thread,
// from descriptors it reads through pointers in the registers. The game may already have reused
// that memory, so a descriptor can hold any bytes. A read that faults is caught
// (runtime_fault_recover); a descriptor whose bytes fail an assertion about their contents is the
// same event (seen in chapter 2: MapNumberConversion, SnormNz with an 11_11_10 or 2_10_10_10
// format, "Unreachable code! data_fmt = 7" and the game stopped with exit code 23).
//
// Between Begin and End on a thread that has a recovery point, a failed assertion returns to the
// recovery point with JumpValue and writes nothing to the log. The worker then gives the draw
// back to the GPU thread, which reads the descriptor in command order: if the descriptor is
// invalid there too, the assertion stops the game exactly as before.
#pragma once
#include <atomic>
#include <cstdint>
#include "gow3_toggles.h"

#ifdef _WIN32
extern "C" __attribute__((noreturn)) void gow3_longjmp(sigjmp_buf buffer, int value);
#endif
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
// Test builds: the jump leaves frames without returning; tell the sanitizer (as longjmp does).
extern "C" void __asan_handle_no_return(void);
#define GOW3_GUARDED_ASSERT_ASAN 1
#endif
#endif

namespace Gow3GuardedAssert {

/// What the recovery point's sigsetjmp returns for a recovered assertion (a fault returns 1).
inline constexpr int JumpValue = 2;

inline thread_local bool t_enabled = false;
/// Assertions recovered on all threads since the start.
inline std::atomic<std::uint64_t> g_recovered{0};

[[noreturn]] inline void JumpTo(sigjmp_buf* recover, int value) {
#ifdef GOW3_GUARDED_ASSERT_ASAN
    __asan_handle_no_return();
#endif
#ifdef _WIN32
    gow3_longjmp(*recover, value);
#else
    siglongjmp(*recover, value);
#endif
}

/// The jump Recover takes. Begin sets it, so only code that has a recovery point (and with it
/// the loader's jump helpers) refers to them: the assertion and log code only read the pointer.
inline std::atomic<void (*)(sigjmp_buf*, int)> g_jump{nullptr};

inline void Begin() noexcept {
    g_jump.store(&JumpTo, std::memory_order_relaxed);
    t_enabled = true;
}

inline void End() noexcept {
    t_enabled = false;
}

/// True while this thread's reads are speculative and an assertion would be recovered.
inline bool Speculative() noexcept {
    return t_enabled && runtime_fault_recover != nullptr;
}

/// First step of a failed assertion: returns only when the assertion is to stop the game.
inline void Recover() noexcept {
    const auto jump = g_jump.load(std::memory_order_relaxed);
    if (!Speculative() || !jump) {
        return;
    }
    sigjmp_buf* const recover = runtime_fault_recover;
    runtime_fault_recover = nullptr;
    t_enabled = false;
    g_recovered.fetch_add(1, std::memory_order_relaxed);
    jump(recover, JumpValue);
}

} // namespace Gow3GuardedAssert
