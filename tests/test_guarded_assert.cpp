// SPDX-License-Identifier: GPL-2.0-or-later
// gow3_guarded_assert.h: a failed assertion inside a speculative read (a draw-preparation worker
// reading a descriptor ahead of the GPU thread) returns to the thread's recovery point and writes
// nothing; the same assertion anywhere else stops the process with exit code 23 and names the
// thread. Uses the descriptor the game stopped on in chapter 2: SnormNz with an 11_11_10 format.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif
#include "common/assert.h"
#include "common/logging/log.h"
#include "common/thread.h"
#include "gow3_guarded_assert.h"
#include "video_core/amdgpu/pixel_format.h"
#include "video_core/amdgpu/resource.h"

namespace {

int failures = 0;

void Check(bool ok, const char* what) {
    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}

volatile AmdGpu::NumberConversion sink;

[[gnu::noinline]] void ReadBuffer(AmdGpu::NumberFormat num, AmdGpu::DataFormat data) {
    AmdGpu::Buffer sharp{};
    sharp.num_format = u32(num);
    sharp.data_format = u32(data);
    sink = sharp.GetNumberConversion();
}

[[gnu::noinline]] void ReadImage(AmdGpu::NumberFormat num, AmdGpu::DataFormat data) {
    AmdGpu::Image sharp{};
    sharp.num_format = u32(num);
    sharp.data_format = u32(data);
    sink = sharp.GetNumberConversion();
}

using Read = void (*)(AmdGpu::NumberFormat, AmdGpu::DataFormat);

/// Runs `read` the way a worker does. Returns what sigsetjmp gave back: 0 when the read returned.
[[gnu::noinline]] int Guarded(Read read, AmdGpu::NumberFormat num, AmdGpu::DataFormat data) {
    sigjmp_buf recover;
    if (const int jumped = sigsetjmp(recover, 0)) {
        return jumped;
    }
    runtime_fault_recover = &recover;
    Gow3GuardedAssert::Begin();
    read(num, data);
    Gow3GuardedAssert::End();
    runtime_fault_recover = nullptr;
    return 0;
}

void TestRecovery() {
    using AmdGpu::DataFormat;
    using AmdGpu::NumberFormat;
    const auto recovered = [] { return Gow3GuardedAssert::g_recovered.load(); };

    Check(!Gow3GuardedAssert::Speculative(), "not speculative at start");
    Check(Common::Log::ShouldLog(Common::Log::Level::critical), "critical is logged normally");

    // The two descriptors seen in the game (data_fmt = 7 and data_fmt = 9).
    Check(Guarded(ReadBuffer, NumberFormat::SnormNz, DataFormat::Format11_11_10) ==
              Gow3GuardedAssert::JumpValue,
          "buffer SnormNz 11_11_10 returns to the recovery point");
    Check(recovered() == 1, "one recovery counted");
    Check(runtime_fault_recover == nullptr, "recovery point cleared by the jump");
    Check(!Gow3GuardedAssert::t_enabled, "guard cleared by the jump");
    Check(Guarded(ReadImage, NumberFormat::SnormNz, DataFormat::Format2_10_10_10) ==
              Gow3GuardedAssert::JumpValue,
          "image SnormNz 2_10_10_10 returns to the recovery point");
    Check(recovered() == 2, "second recovery counted");

    // A descriptor the conversion accepts: no jump, the value comes back, nothing is counted.
    sink = AmdGpu::NumberConversion::None;
    Check(Guarded(ReadBuffer, NumberFormat::SnormNz, DataFormat::Format8_8_8_8) == 0,
          "valid SnormNz descriptor returns normally");
    Check(sink == AmdGpu::NumberConversion::Sint8ToSnormNz, "valid descriptor gives its conversion");
    Check(recovered() == 2, "nothing counted for a valid descriptor");
    Check(!Gow3GuardedAssert::Speculative(), "not speculative after the guarded read");

    // While speculative nothing is logged; with only one of the two conditions it is.
    sigjmp_buf recover;
    runtime_fault_recover = &recover;
    Check(Common::Log::ShouldLog(Common::Log::Level::critical),
          "a recovery point alone (warmup, table check) still logs");
    Gow3GuardedAssert::Begin();
    Check(Gow3GuardedAssert::Speculative(), "speculative with guard and recovery point");
    Check(!Common::Log::ShouldLog(Common::Log::Level::critical), "a speculative read logs nothing");
    runtime_fault_recover = nullptr;
    Check(!Gow3GuardedAssert::Speculative(), "not speculative without a recovery point");
    Check(Common::Log::ShouldLog(Common::Log::Level::critical),
          "the guard alone still logs");
    Gow3GuardedAssert::Recover(); // must return: there is no recovery point
    Check(recovered() == 2, "Recover without a recovery point does nothing");
    Gow3GuardedAssert::End();
}

/// Child process: the same read where it must stop the process. `mode` picks what is set.
[[noreturn]] void Child(const char* mode, const char* output) {
    if (!std::freopen(output, "w", stderr)) {
        std::_Exit(90);
    }
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    Common::SetCurrentThreadName("guard-probe");
    static sigjmp_buf recover;
    if (!std::strcmp(mode, "point-only")) {
        // A recovery point without the guard (shader warmup, table check): still a stop.
        if (sigsetjmp(recover, 0)) {
            std::_Exit(91);
        }
        runtime_fault_recover = &recover;
    } else if (!std::strcmp(mode, "guard-only")) {
        Gow3GuardedAssert::Begin();
    }
    ReadImage(AmdGpu::NumberFormat::SnormNz, AmdGpu::DataFormat::Format11_11_10);
    std::_Exit(92); // the read came back
}

int RunChild(const char* mode, const char* output) {
#ifdef _WIN32
    char self[MAX_PATH];
    if (!GetModuleFileNameA(nullptr, self, sizeof(self))) {
        return -1;
    }
    return int(_spawnl(_P_WAIT, self, "guarded-assert-test", mode, output, nullptr));
#else
    const pid_t pid = fork();
    if (pid == 0) {
        Child(mode, output);
    }
    int status = 0;
    if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) {
        return -1;
    }
    return WEXITSTATUS(status);
#endif
}

void TestStop(const char* mode) {
    const std::string output = std::string{"guarded-assert-"} + mode + ".txt";
    std::remove(output.c_str());
    const int code = RunChild(mode, output.c_str());
    if (code != 23) {
        std::printf("FAIL: %s: exit code %d, expected 23\n", mode, code);
        ++failures;
    }
    std::ifstream file{output};
    const std::string text{std::istreambuf_iterator<char>{file}, std::istreambuf_iterator<char>{}};
    file.close(); // Windows does not delete a file that is still open
    const auto has = [&](const char* part) { return text.find(part) != std::string::npos; };
    if (!has("Unreachable code!") || !has("data_fmt = 7") ||
        !has("GPU library assertion failed") || !has("thread guard-probe")) {
        std::printf("FAIL: %s: stop text is:\n%s\n", mode, text.c_str());
        ++failures;
    }
    if (std::remove(output.c_str()) != 0) {
        std::printf("FAIL: %s: %s was left behind\n", mode, output.c_str());
        ++failures;
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 3) {
        Child(argv[1], argv[2]);
    }
    TestRecovery();
    TestStop("plain");
    TestStop("point-only");
    TestStop("guard-only");
    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("guarded assert: ok\n");
    return 0;
}
