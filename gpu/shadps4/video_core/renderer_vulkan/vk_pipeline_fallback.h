// SPDX-License-Identifier: GPL-2.0-or-later
//
// gow3: what happens when the driver refuses to create a pipeline.
//
// A player's report (Radeon RX 9070 XT, Adrenalin 26.11.2, OWL 1.3.0; 1.2.0 works for him):
// creating some graphics pipeline failed with ErrorInitializationFailed at every attempt, also
// with an emptied cache, and the game stopped with "Failed to create graphics pipeline" (exit
// code 23) during shader compilation. Which pipeline his driver refuses and why is not known (no
// such card here): the lines written here name it (SubjectText), and the game no longer depends
// on the answer.
//
// One pipeline is now tried in this order, and the first way that works is used:
//   Restore  from the pipeline binaries saved on disk (VK_KHR_pipeline_binary)
//   Capture  from its shaders, with its binaries captured to save them
//   Cached   from its shaders with the driver's VkPipelineCache (drivers without binaries)
//   Plain    from its shaders with no cache of ours at all
// A saved binary the driver rejects is dropped (that one file, never the cache) and the pipeline
// is made again from its shaders. When no way works the pipeline is skipped: the preload leaves
// it out, the game's draws that need it are not drawn, and the game goes on. Such a pipeline of
// the game is tried again a little later, twice (RetryState): the driver fails a create now and
// then while many are compiled at once or while memory is short. Only a driver that
// has made no pipeline at all and rejects `HopelessRun` of the game's in a row stops the game,
// with a line that names the driver and the pipeline: nothing could be drawn with it.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include "common/types.h"

namespace Vulkan {
class Instance;
}

namespace Vulkan::PipelineFallback {

enum class Variant : u8 { Restore, Capture, Cached, Plain };

constexpr std::string_view Name(Variant variant) {
    switch (variant) {
    case Variant::Restore:
        return "from its saved binaries";
    case Variant::Capture:
        return "from its shaders (binaries captured)";
    case Variant::Cached:
        return "from its shaders (driver cache)";
    case Variant::Plain:
        return "from its shaders (no cache)";
    }
    return "?";
}

/// The retry budget of the first compile of a pipeline, as before this file: the driver fails a
/// create now and then while many are compiled at once, and the same create works a little later.
inline constexpr u32 FullAttempts = 5;
/// From this many pipelines that no way could make, the driver's "no" is taken as final sooner:
/// the waits between the attempts were 1 s for each such pipeline.
inline constexpr u32 ManyRejected = 3;

/// How often one way of making a pipeline is tried (RetryPipelineCreation waits 100 ms times the
/// attempt's number in between).
/// - Restore compiles nothing: one more try, then the saved binaries are taken as bad.
/// - The first compile of the chain gets the full budget, a later one a single retry: what a
///   wait can cure had its second by then.
/// - Once many pipelines were rejected: the preload tries each way once (the game makes a left
///   out pipeline again when it needs it); the game keeps one retry for its first compile.
/// - `again`: a pipeline the driver refused before in this session (RefusedBefore): one the
///   game skipped and tries again later (RetryState), or one the preload was refused and a draw
///   now needs. That try is its retry: each way once, so no wait holds up the draws.
constexpr u32 Attempts(Variant variant, bool first_compile, bool many_rejected, bool preload,
                       bool again = false) {
    if (again) {
        return 1;
    }
    if (variant == Variant::Restore) {
        return many_rejected ? 1 : 2;
    }
    if (many_rejected) {
        return first_compile && !preload ? 2 : 1;
    }
    return first_compile ? FullAttempts : 2;
}

/// GOW3_PIPELINE_FAIL_TEST (tests only): makes the named ways fail with ErrorInitializationFailed
/// without asking the driver. "restore", "capture", "cached", "plain", several with '+', or
/// "all"; ":N" after it limits that to one pipeline in N, chosen by the pipeline's hash: the
/// same pipelines fail in every way and at every start, as with a driver that cannot make them;
/// "xK" after that ends the failures of a pipeline once the game has skipped it K times (a
/// failure that passes). Examples: "restore" (every saved binary is rejected), "all:40" (one
/// pipeline in 40 cannot be made at all), "all:40x1" (one in 40 fails until the game has skipped
/// it once: the later try makes it), "all" (the driver makes nothing: the stop line).
struct FailTest {
    u8 mask = 0;
    u32 every = 1;
    u32 times = 0; ///< 0: always; else only until the game has skipped the pipeline this often
    constexpr bool Active() const {
        return mask != 0;
    }
    /// `id`: the pipeline's hash.
    constexpr bool Hits(Variant variant, u64 id) const {
        return (mask >> u8(variant) & 1) != 0 && Bucket(id) % every == 0;
    }
    /// The hash through a mixer once more: its low bits alone need not be evenly spread.
    static constexpr u64 Bucket(u64 id) {
        id ^= id >> 33;
        id *= 0xff51afd7ed558ccdull;
        id ^= id >> 33;
        return id;
    }
};

constexpr FailTest ParseFailTest(std::string_view text) {
    FailTest test;
    const auto colon = text.find(':');
    std::string_view names = text.substr(0, colon);
    while (!names.empty()) {
        const auto plus = names.find('+');
        const std::string_view name = names.substr(0, plus);
        names = plus == std::string_view::npos ? std::string_view{} : names.substr(plus + 1);
        if (name == "all") {
            test.mask |= 0xf;
        } else if (name == "restore") {
            test.mask |= 1u << u8(Variant::Restore);
        } else if (name == "capture") {
            test.mask |= 1u << u8(Variant::Capture);
        } else if (name == "cached") {
            test.mask |= 1u << u8(Variant::Cached);
        } else if (name == "plain") {
            test.mask |= 1u << u8(Variant::Plain);
        } else {
            return {}; // an unknown word: no test at all, never a half one
        }
    }
    if (colon != std::string_view::npos) {
        // "N" or "NxK": two numbers, each 1 to 999999999.
        const auto number = [](std::string_view digits) -> u32 {
            if (digits.empty() || digits.size() > 9) {
                return 0;
            }
            u32 value = 0;
            for (const char c : digits) {
                if (c < '0' || c > '9') {
                    return 0;
                }
                value = value * 10 + u32(c - '0');
            }
            return value;
        };
        const std::string_view numbers = text.substr(colon + 1);
        const auto x = numbers.find('x');
        test.every = number(numbers.substr(0, x));
        if (test.every == 0) {
            return {};
        }
        if (x != std::string_view::npos) {
            test.times = number(numbers.substr(x + 1));
            if (test.times == 0) {
                return {};
            }
        }
    }
    return test;
}

/// A number for "this GPU with this driver version", never 0 (0: not known). Saved pipeline
/// binaries carry it, and the driver's saved VkPipelineCache has the version in its file name:
/// after a driver update neither is given to the new driver, whatever the driver's own keys say.
constexpr u64 DriverTagOf(u32 vendor_id, u32 device_id, u32 driver_id, u32 driver_version) {
    u64 x = (u64(vendor_id) << 32 | device_id) ^ 0x9e3779b97f4a7c15ull;
    const auto mix = [&x](u64 value) {
        x ^= value + 0x9e3779b97f4a7c15ull + (x << 6) + (x >> 2);
        x ^= x >> 30;
        x *= 0xbf58476d1ce4e5b9ull;
        x ^= x >> 27;
        x *= 0x94d049bb133111ebull;
        x ^= x >> 31;
    };
    mix(driver_id);
    mix(driver_version);
    return x ? x : 1;
}

/// The name of the driver's saved VkPipelineCache file. `with_driver_version` false: the name
/// before 1.4 (the driver's UUID alone told its versions apart).
inline std::string DriverCacheFileName(u32 vendor_id, u32 device_id, std::string_view uuid_hex,
                                       u32 driver_version, bool with_driver_version = true) {
    static constexpr char digits[] = "0123456789abcdef";
    const auto hex = [](u32 value, int width) {
        std::string text(size_t(width), '0');
        for (int i = width - 1; i >= 0; --i, value >>= 4) {
            text[size_t(i)] = digits[value & 0xf];
        }
        return text;
    };
    std::string name = "vk_pipeline_cache_" + hex(vendor_id & 0xffff, 4) + "_" +
                       hex(device_id & 0xffff, 4) + "_" + std::string{uuid_hex};
    if (with_driver_version) {
        name += "_" + hex(driver_version, 8);
    }
    return name + ".vkc";
}

/// A streak counter with a limit: after `limit` failures in a row it is "off" for the session.
struct Breaker {
    u32 limit;
    std::atomic<u32> run{0};
    std::atomic<bool> off{false};
    /// True when this failure turned it off (once: the caller logs it).
    bool Fail() {
        return run.fetch_add(1, std::memory_order_relaxed) + 1 >= limit &&
               !off.exchange(true, std::memory_order_relaxed);
    }
    void Ok() {
        run.store(0, std::memory_order_relaxed);
    }
    bool Off() const {
        return off.load(std::memory_order_relaxed);
    }
};

/// Pipelines the game asked for that no way could make, while the driver has made none at all:
/// at this many the game stops (Reject), since nothing can be drawn. The preload's pipelines do
/// not count (the game does not need those yet); one pipeline that is made ends the rule for the
/// session, so a driver that rejects only some pipelines never stops the game.
inline constexpr u32 HopelessRun = 32;

/// The session's numbers.
struct State {
    std::atomic<u32> rejected{0};  ///< pipelines no way could make
    std::atomic<u32> rebuilt{0};   ///< made by a later way after an earlier one failed
    std::atomic<u32> dropped{0};   ///< saved binary files dropped
    std::atomic<u32> skipped{0};   ///< pipelines left out (preload) or left empty (game)
    /// Saved binaries rejected in a row, each of a pipeline that could then be made from its
    /// shaders: after 8 the session restores none (every pipeline is made from its shaders and
    /// its file written again) instead of paying a retry for each.
    Breaker restore{8};
    /// Creates that failed with their binaries captured and worked without, in a row: after 3
    /// the session captures none (no pipeline binaries, as on a driver without them).
    Breaker capture{3};
    std::atomic<u32> reported{0}; ///< rejected + rebuilt at the last Report line
    std::atomic<u32> made{0};          ///< pipelines made (NoteMade)
    std::atomic<u32> game_rejected{0}; ///< rejected ones the game asked for (not the preload)
    /// Draws and dispatches not done because their pipeline is one the driver refused.
    std::atomic<u64> draws_skipped{0};
    std::atomic<u64> reported_draws{0}; ///< draws_skipped at the last Report line

    bool ManyRejected() const {
        return rejected.load(std::memory_order_relaxed) >= PipelineFallback::ManyRejected;
    }
};
inline State g_state;
/// (vk_pipeline_common.cpp) No pipeline has been skipped: tests.
void ForgetSkipped();
/// (vk_pipeline_common.cpp) How often the game has skipped the pipeline `hash`.
u32 TimesSkipped(u64 hash);
/// (vk_pipeline_common.cpp) The driver refused the pipeline `hash` before in this session, for the
/// preload or for a draw: the next ask tries each way once (Attempts' `again`).
bool RefusedBefore(u64 hash);
/// Tests start from a session in which nothing has happened.
inline void ResetForTests() {
    ForgetSkipped();
    for (auto* counter : {&g_state.rejected, &g_state.rebuilt, &g_state.dropped, &g_state.skipped,
                          &g_state.reported, &g_state.restore.run, &g_state.capture.run,
                          &g_state.made, &g_state.game_rejected}) {
        counter->store(0);
    }
    g_state.restore.off.store(false);
    g_state.capture.off.store(false);
    g_state.draws_skipped.store(0);
    g_state.reported_draws.store(0);
}

/// Each kind of line is written in full this many times, then only counted (Report).
inline constexpr u32 LoggedInFull = 12;
/// The lines that name a pipeline the driver refused in every way are what tells which
/// pipelines a driver cannot make: more of those are written, the preload's and the draws' each
/// with this budget, and straight to the error output (the logger keeps 20 messages of one
/// source line and drops the rest).
inline constexpr u32 RefusedInFull = 100;
inline bool LogThis(std::atomic<u32>& counter, u32 limit = LoggedInFull) {
    return counter.fetch_add(1, std::memory_order_relaxed) < limit;
}

inline FailTest EnvFailTest() {
    static const FailTest test = [] {
        const char* env = std::getenv("GOW3_PIPELINE_FAIL_TEST");
        return env ? ParseFailTest(env) : FailTest{};
    }();
    return test;
}
/// Tests set it directly.
inline std::atomic<u16> g_test_override{0}; ///< 0: the variable; else mask | 0x100
inline std::atomic<u32> g_test_every{1};
inline std::atomic<u32> g_test_times{0};
inline bool TestFails(Variant variant, u64 pipeline_hash) {
    const u16 forced = g_test_override.load(std::memory_order_relaxed);
    const FailTest test =
        forced ? FailTest{u8(forced & 0xff), g_test_every.load(std::memory_order_relaxed),
                          g_test_times.load(std::memory_order_relaxed)}
               : EnvFailTest();
    return test.Active() && test.Hits(variant, pipeline_hash) &&
           (test.times == 0 || TimesSkipped(pipeline_hash) < test.times);
}

/// The wait between two attempts, times the attempt's number (tests set 0).
inline std::atomic<u32> g_retry_delay_ms{100};

/// The pipeline being made on this thread belongs to the preload (ScopedPreload).
inline thread_local bool t_preload = false;
struct ScopedPreload {
    explicit ScopedPreload(bool preload) : before{t_preload} {
        t_preload = preload;
    }
    ~ScopedPreload() {
        t_preload = before;
    }
    ScopedPreload(const ScopedPreload&) = delete;
    ScopedPreload& operator=(const ScopedPreload&) = delete;
    bool before;
};

/// The pipeline being made on this thread in words, for the log lines: its hash, who asked for
/// it (the preload or a draw), its shaders (stage and program hash) and, for a graphics pipeline,
/// the formats it draws to. Set by the pipeline constructors (ScopedSubject); the text is built
/// only when a line is written.
inline thread_local const std::function<std::string()>* t_subject = nullptr;
struct ScopedSubject {
    explicit ScopedSubject(const std::function<std::string()>& subject) : before{t_subject} {
        t_subject = &subject;
    }
    ~ScopedSubject() {
        t_subject = before;
    }
    ScopedSubject(const ScopedSubject&) = delete;
    ScopedSubject& operator=(const ScopedSubject&) = delete;
    const std::function<std::string()>* before;
};
/// Empty when no constructor is at work (the create functions alone, in tests).
inline std::string SubjectText() {
    return t_subject && *t_subject ? (*t_subject)() : std::string{};
}

/// The GPU and driver, for the log lines and the saved files (SetDriver: once, by the first
/// pipeline; tests call it themselves).
struct Driver {
    std::string text; ///< driver name and info, driverVersion, driverID, GPU name and ids
    u64 tag = 0;      ///< DriverTagOf, 0 until SetDriver
};
inline std::mutex g_driver_mutex;
inline Driver g_driver;
inline std::atomic<u64> g_driver_tag{0};

inline void SetDriver(u32 vendor_id, u32 device_id, u32 driver_id, u32 driver_version,
                      std::string text) {
    std::scoped_lock lock{g_driver_mutex};
    g_driver.text = std::move(text);
    g_driver.tag = DriverTagOf(vendor_id, device_id, driver_id, driver_version);
    g_driver_tag.store(g_driver.tag, std::memory_order_release);
}
inline u64 DriverTag() {
    return g_driver_tag.load(std::memory_order_acquire);
}
inline std::string DriverText() {
    std::scoped_lock lock{g_driver_mutex};
    return g_driver.text.empty() ? std::string{"driver not known"} : g_driver.text;
}

/// Thrown by the pipeline constructors when the driver made the pipeline in no way. Caught where
/// the pipeline was asked for: the preload leaves it out, the game leaves its slot empty.
class Rejected : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// vk_pipeline_common.cpp:
/// Reads the GPU and driver from `instance` once (SetDriver).
void NoteDriver(const Instance& instance);
/// A way failed and a later one made the pipeline: counted, and logged for the first ones.
/// `dropped`: the pipeline's saved binary file was removed.
void LogRebuilt(std::string_view kind, std::string_view name, Variant failed,
                std::string_view failed_result, Variant worked, bool dropped);
/// No way made the pipeline: counted; the exception to throw. Its text names the pipeline
/// (SubjectText, else the hash; `note` after it), the driver's last answer and the driver.
/// `preload`: the preload asked for it, not a draw; its hash is kept (RefusedBefore). Does not
/// return when the driver makes nothing the game asks for (HopelessRun): the game stops.
Rejected Reject(std::string_view kind, u64 hash, std::string_view result, bool preload,
                std::string_view note = {});
/// A pipeline was made (the pipeline constructors).
inline void NoteMade() {
    if (g_state.made.load(std::memory_order_relaxed) == 0) {
        g_state.made.store(1, std::memory_order_relaxed);
    }
}
/// Tests: called with the stop line instead of stopping the process.
inline std::atomic<void (*)(const std::string&)> g_on_hopeless{nullptr};
/// A rejected pipeline was left out: counted, and logged for the first ones. `hash` 0: not known
/// (the preload's: the game makes that one again when it needs it). With a hash it is one the
/// game needed: its failures are counted for RetryState.
void NoteSkipped(std::string_view kind, u64 hash, std::string_view why,
                 std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());

/// A pipeline the game needed and could not get is tried again later: the driver fails a create
/// now and then while many are compiled at once or while memory is short, and what it draws
/// would stay away until the next start. RetryAfterS after a failure; after MaxTries failures no
/// more in this session.
inline constexpr u32 MaxTries = 3;
constexpr u32 RetryAfterS(u32 failures) {
    return failures <= 1 ? 10 : 60;
}
enum class Retry : u8 { Wait, Now, Never };
/// What to do with the empty slot of the pipeline `hash`. Now: answered once per failure; the
/// caller empties the slot, so the next draw that needs the pipeline builds it again.
Retry RetryState(u64 hash, std::chrono::steady_clock::time_point now);
/// One line with the session's numbers, when they moved since the last one. Called at 1, 2, 4,
/// 8, ... refusals, and by the pipeline cache every 5 s (the skipped draws move them too).
void Report();

/// A pipeline the game needs now, built on the calling thread: null when the driver cannot make
/// it. The caller leaves its slot empty, so the draws that need it are skipped from then on.
template <typename T, typename... Args>
std::unique_ptr<T> MakeOrSkip(std::string_view kind, u64 hash, Args&&... args) {
    try {
        return std::make_unique<T>(std::forward<Args>(args)...);
    } catch (const Rejected& rejected) {
        NoteSkipped(kind, hash, rejected.what());
        return nullptr;
    }
}

} // namespace Vulkan::PipelineFallback
