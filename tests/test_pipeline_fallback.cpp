// SPDX-License-Identifier: GPL-2.0-or-later
// A pipeline the driver rejects (vk_pipeline_fallback.h): retried, made another way, and skipped
// when no way works. The driver here is a fake behind the Vulkan-Hpp dispatcher: each way of
// making a pipeline can be told to fail, and the calls are counted.
#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_pipeline_fallback.h"
#include "video_core/renderer_vulkan/vk_pipeline_serialization.h"

// Match the library's Vulkan-Hpp dispatcher layout, then enable test assertions.
#undef NDEBUG
#include <cassert>

namespace {
namespace Fallback = Vulkan::PipelineFallback;
using Fallback::Variant;

constexpr VkResult Rejects = VK_ERROR_INITIALIZATION_FAILED; // the player's error

unsigned calls[4]{};          // creates the driver saw, per way
VkResult answer[4]{};         // what each way answers (VK_SUCCESS: it works)
VkResult binaries_answer{};   // vkCreatePipelineBinariesKHR from saved data
unsigned Calls(Variant variant) {
    return calls[unsigned(variant)];
}
void Answer(Variant variant, VkResult result) {
    answer[unsigned(variant)] = result;
}
void AnswerAll(VkResult result) {
    for (auto& a : answer) {
        a = result;
    }
}

VKAPI_ATTR VkResult VKAPI_CALL GetKey(VkDevice, const VkPipelineCreateInfoKHR*,
                                      VkPipelineBinaryKeyKHR* key) {
    key->keySize = 2;
    key->key[0] = 3;
    key->key[1] = 4;
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL CreateBinaries(VkDevice, const VkPipelineBinaryCreateInfoKHR* info,
                                              const VkAllocationCallbacks*,
                                              VkPipelineBinaryHandlesInfoKHR* out) {
    if (info->pKeysAndDataInfo) {
        if (binaries_answer != VK_SUCCESS) {
            return binaries_answer;
        }
        for (uint32_t i = 0; i < out->pipelineBinaryCount; ++i) {
            out->pPipelineBinaries[i] = reinterpret_cast<VkPipelineBinaryKHR>(uintptr_t{11} + i);
        }
        return VK_SUCCESS;
    }
    out->pipelineBinaryCount = 1;
    if (out->pPipelineBinaries) {
        out->pPipelineBinaries[0] = reinterpret_cast<VkPipelineBinaryKHR>(uintptr_t{11});
    }
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL DestroyBinary(VkDevice, VkPipelineBinaryKHR,
                                         const VkAllocationCallbacks*) {}
VKAPI_ATTR VkResult VKAPI_CALL GetData(VkDevice, const VkPipelineBinaryDataInfoKHR*,
                                       VkPipelineBinaryKeyKHR* key, size_t* size, void* data) {
    key->keySize = 1;
    key->key[0] = 5;
    *size = 2;
    if (data) {
        std::memcpy(data, "ab", 2);
    }
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL ReleaseData(VkDevice, const VkReleaseCapturedPipelineDataInfoKHR*,
                                           const VkAllocationCallbacks*) {
    return VK_SUCCESS;
}
VKAPI_ATTR VkResult VKAPI_CALL CreatePipeline(VkDevice, VkPipelineCache cache, uint32_t,
                                              const VkGraphicsPipelineCreateInfo* info,
                                              const VkAllocationCallbacks*, VkPipeline* pipeline) {
    const auto* first = static_cast<const VkBaseInStructure*>(info->pNext);
    Variant variant;
    if (first && first->sType == VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR) {
        variant = Variant::Restore;
        assert(!cache);
    } else if (first &&
               first->sType == VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR) {
        variant = Variant::Capture;
        assert(!cache);
    } else {
        // The last way must not use any cache of ours.
        variant = cache ? Variant::Cached : Variant::Plain;
    }
    ++calls[unsigned(variant)];
    if (answer[unsigned(variant)] != VK_SUCCESS) {
        return answer[unsigned(variant)];
    }
    *pipeline = reinterpret_cast<VkPipeline>(uintptr_t{21});
    return VK_SUCCESS;
}
VKAPI_ATTR void VKAPI_CALL DestroyPipeline(VkDevice, VkPipeline, const VkAllocationCallbacks*) {}

unsigned stops = 0;
std::string stop_line;
void OnHopeless(const std::string& line) {
    ++stops;
    stop_line = line;
}

/// What GraphicsPipeline's constructor does with the chain's answer: it says what the pipeline
/// is (ScopedSubject) and throws what Reject gives it.
struct Probe {
    explicit Probe(vk::Result result, bool preload = false, u64 hash = 0x1) {
        const std::function<std::string()> subject = [&] {
            return std::string{"0x1 ("} + (preload ? "for the preload" : "for a draw") +
                   "; shaders vs_0x11,fs_0x22; colour R8G8B8A8Unorm; depth D32Sfloat)";
        };
        const Fallback::ScopedSubject scope{subject};
        if (result != vk::Result::eSuccess) {
            throw Fallback::Reject("graphics", hash, vk::to_string(result), preload);
        }
        Fallback::NoteMade();
    }
};

struct Session {
    explicit Session(const std::filesystem::path& folder) : directory{folder} {
        std::filesystem::remove_all(directory);
        Fallback::ResetForTests();
        Fallback::g_test_override = 0;
        Fallback::g_test_every = 1;
        std::memset(calls, 0, sizeof(calls));
        AnswerAll(VK_SUCCESS);
        binaries_answer = VK_SUCCESS;
    }
    /// `stage_hash`: tells the pipelines apart (another key, another pipeline hash).
    static Vulkan::GraphicsPipelineKey Key(u64 stage_hash) {
        Vulkan::GraphicsPipelineKey key;
        key.stage_hashes[0] = stage_hash;
        return key;
    }
    vk::Result Create(bool binaries = true, u64 stage_hash = 0) {
        const vk::Device device{reinterpret_cast<VkDevice>(uintptr_t{1})};
        const vk::PipelineCache cache{reinterpret_cast<VkPipelineCache>(uintptr_t{2})};
        const vk::GraphicsPipelineCreateInfo info{};
        const Vulkan::GraphicsPipelineKey key = Key(stage_hash);
        const vk::PipelineBinaryKeyKHR global{.keySize = 2, .key = std::array<u8, 32>{1, 2}};
        const vk::PipelineBinaryKeyKHR none{};
        auto result = Vulkan::CreateCachedGraphicsPipeline(device, cache, info, key,
                                                           binaries ? global : none, directory);
        assert((result.result == vk::Result::eSuccess) == bool(result.value));
        return result.result;
    }
    std::filesystem::path File() const {
        return directory / "0304.bin";
    }
    bool HasFile() const {
        return std::filesystem::exists(File());
    }
    std::filesystem::path directory;
};

const Vulkan::PipelineBinaryCache::Key Global{1, 2}, Pipeline{3, 4};

void TestRules() {
    using Fallback::Attempts;
    // A normal session: restore twice, the first compile five times as before, a later one twice.
    static_assert(Attempts(Variant::Restore, false, false, false) == 2);
    static_assert(Attempts(Variant::Capture, true, false, false) == 5);
    static_assert(Attempts(Variant::Cached, true, false, true) == 5);
    static_assert(Attempts(Variant::Plain, false, false, false) == 2);
    // Many pipelines were rejected: the preload asks once each way, the game keeps one retry.
    static_assert(Attempts(Variant::Restore, false, true, false) == 1);
    static_assert(Attempts(Variant::Capture, true, true, true) == 1);
    static_assert(Attempts(Variant::Capture, true, true, false) == 2);
    static_assert(Attempts(Variant::Plain, false, true, false) == 1);
    static_assert(Fallback::ManyRejected == 3 && Fallback::FullAttempts == 5);
    // A pipeline that is tried again later: each way once.
    static_assert(Attempts(Variant::Restore, false, false, false, true) == 1 &&
                  Attempts(Variant::Capture, true, false, false, true) == 1 &&
                  Attempts(Variant::Plain, false, false, false, true) == 1);

    using Fallback::ParseFailTest;
    static_assert(!ParseFailTest("").Active() && !ParseFailTest("off").Active());
    static_assert(ParseFailTest("restore").mask == 1 && ParseFailTest("restore").every == 1);
    static_assert(ParseFailTest("all:40").mask == 0xf && ParseFailTest("all:40").every == 40);
    static_assert(ParseFailTest("restore+plain").Hits(Variant::Plain, 7) &&
                  !ParseFailTest("restore+plain").Hits(Variant::Capture, 7));
    // One pipeline in 40, picked by its hash: the same ones every time, in every way.
    unsigned hits = 0;
    for (u64 id = 1; id <= 40000; ++id) {
        const bool hit = ParseFailTest("all:40").Hits(Variant::Plain, id * 0x10001);
        assert(hit == ParseFailTest("all:40").Hits(Variant::Restore, id * 0x10001));
        assert(hit == (Fallback::FailTest::Bucket(id * 0x10001) % 40 == 0));
        hits += hit;
    }
    assert(hits > 800 && hits < 1200); // 1000 expected
    static_assert(ParseFailTest("all:40x1").every == 40 && ParseFailTest("all:40x1").times == 1 &&
                  ParseFailTest("all:40").times == 0 && ParseFailTest("plain:3x12").times == 12);
    // A value that is not understood tests nothing: never a half test.
    static_assert(!ParseFailTest("all:0").Active() && !ParseFailTest("all:").Active() &&
                  !ParseFailTest("all:4x").Active() && !ParseFailTest("restore+bad").Active() &&
                  !ParseFailTest("all:99999999999").Active() && !ParseFailTest("all:4x0").Active() &&
                  !ParseFailTest("all:x2").Active() && !ParseFailTest("all:4y2").Active());

    using Fallback::DriverTagOf;
    static_assert(DriverTagOf(0x1002, 0x7550, 1, 100) != 0 && DriverTagOf(0, 0, 0, 0) != 0);
    static_assert(DriverTagOf(0x1002, 0x7550, 1, 100) == DriverTagOf(0x1002, 0x7550, 1, 100));
    static_assert(DriverTagOf(0x1002, 0x7550, 1, 100) != DriverTagOf(0x1002, 0x7550, 1, 101),
                  "a driver update gives another tag");
    static_assert(DriverTagOf(0x1002, 0x7550, 1, 100) != DriverTagOf(0x1002, 0x7550, 2, 100) &&
                  DriverTagOf(0x1002, 0x7550, 1, 100) != DriverTagOf(0x1002, 0x7551, 1, 100) &&
                  DriverTagOf(0x1002, 0x7550, 1, 100) != DriverTagOf(0x10de, 0x7550, 1, 100));

    assert(Fallback::DriverCacheFileName(0x1002, 0x7550, "aabb", 0x00800161) ==
           "vk_pipeline_cache_1002_7550_aabb_00800161.vkc");
    assert(Fallback::DriverCacheFileName(0x1002, 0x7550, "aabb", 0x00800161, false) ==
           "vk_pipeline_cache_1002_7550_aabb.vkc");
    assert(Fallback::DriverCacheFileName(0x10de, 0x2684, "cc", 1) !=
           Fallback::DriverCacheFileName(0x10de, 0x2684, "cc", 2));

    Fallback::Breaker breaker{3};
    assert(!breaker.Fail() && !breaker.Fail() && !breaker.Off());
    breaker.Ok(); // a success in between: the streak starts again
    assert(!breaker.Fail() && !breaker.Fail() && breaker.Fail() && breaker.Off());
    assert(!breaker.Fail() && breaker.Off()); // told once
}

// The report: the saved pipeline is rejected with ErrorInitializationFailed. It is retried once,
// its file is dropped, and the pipeline is made from its shaders, which writes the file again.
void TestRejectedBinary(const std::filesystem::path& root) {
    Session session{root / "rejected-binary"};
    assert(session.Create() == vk::Result::eSuccess);
    assert(Calls(Variant::Capture) == 1 && Calls(Variant::Restore) == 0 && session.HasFile());
    Answer(Variant::Restore, Rejects);
    assert(session.Create() == vk::Result::eSuccess);
    assert(Calls(Variant::Restore) == 2 && Calls(Variant::Capture) == 2 &&
           Calls(Variant::Plain) == 0 && Calls(Variant::Cached) == 0);
    auto& state = Fallback::g_state;
    assert(state.rebuilt == 1 && state.dropped == 1 && state.rejected == 0 && state.skipped == 0);
    // The new file is good: the next start restores it with one call.
    Answer(Variant::Restore, VK_SUCCESS);
    assert(session.HasFile() && session.Create() == vk::Result::eSuccess);
    assert(Calls(Variant::Restore) == 3 && Calls(Variant::Capture) == 2);
    // Binaries the driver does not even take back (vkCreatePipelineBinariesKHR fails): the same.
    binaries_answer = Rejects;
    assert(session.Create() == vk::Result::eSuccess);
    assert(Calls(Variant::Restore) == 3 && Calls(Variant::Capture) == 3 && state.rebuilt == 2 &&
           state.dropped == 2 && session.HasFile());
}

// No way works: restore (2), compile with capture (5), compile plain (2), then the pipeline is
// skipped where it was asked for. The file is dropped, the rest of the folder is not touched.
void TestSkip(const std::filesystem::path& root) {
    Session session{root / "skip"};
    assert(session.Create() == vk::Result::eSuccess && session.HasFile());
    const auto other = session.directory / "0a0b.bin";
    assert(Vulkan::PipelineBinaryCache::Save(other, std::vector<u8>{1, 2, 3}));
    std::memset(calls, 0, sizeof(calls));
    AnswerAll(Rejects);
    const auto result = session.Create();
    assert(result == vk::Result::eErrorInitializationFailed);
    assert(Calls(Variant::Restore) == 2 && Calls(Variant::Capture) == 5 &&
           Calls(Variant::Plain) == 2 && Calls(Variant::Cached) == 0);
    assert(!session.HasFile() && std::filesystem::exists(other));
    auto& state = Fallback::g_state;
    assert(state.rejected == 0 && state.skipped == 0);
    bool thrown = false;
    try {
        Probe probe{result};
    } catch (const Fallback::Rejected& rejected) {
        thrown = true;
        const std::string text = rejected.what();
        // The line names the pipeline: who asked, its shaders, what it draws to; then the
        // driver's answer and the driver.
        assert(text.starts_with("driver refused graphics pipeline 0x1 (for a draw; shaders "
                                "vs_0x11,fs_0x22; colour R8G8B8A8Unorm; depth D32Sfloat) in "
                                "every way (last answer ErrorInitializationFailed); ") &&
               text.find("Radeon test driver 26.11.2") != std::string::npos);
    }
    assert(thrown && state.rejected == 1);
    // The game's own build: no pipeline, no exception; the caller leaves the slot empty.
    assert(!Fallback::MakeOrSkip<Probe>("graphics", 0x1, result));
    assert(state.rejected == 2 && state.skipped == 1);
    assert(Fallback::MakeOrSkip<Probe>("graphics", 0x1, vk::Result::eSuccess));
    assert(state.skipped == 1);
}

// From three pipelines no way could make, the driver's "no" is taken as final sooner.
void TestManyRejected(const std::filesystem::path& root) {
    Session session{root / "many"};
    AnswerAll(Rejects);
    for (int i = 0; i < 3; ++i) {
        assert(!Fallback::MakeOrSkip<Probe>("graphics", 0x1, session.Create()));
    }
    assert(Fallback::g_state.ManyRejected());
    assert(Calls(Variant::Capture) == 15 && Calls(Variant::Plain) == 6);
    std::memset(calls, 0, sizeof(calls));
    {
        const Fallback::ScopedPreload preload{true};
        assert(session.Create() == vk::Result::eErrorInitializationFailed);
        assert(Calls(Variant::Capture) == 1 && Calls(Variant::Plain) == 1);
    }
    assert(!Fallback::t_preload);
    assert(session.Create() == vk::Result::eErrorInitializationFailed);
    assert(Calls(Variant::Capture) == 3 && Calls(Variant::Plain) == 2); // the game: one retry
    // A pipeline that works is not touched by any of this.
    AnswerAll(VK_SUCCESS);
    assert(session.Create() == vk::Result::eSuccess && Calls(Variant::Capture) == 4);
}

// A driver that has made nothing and rejects 32 of the game's pipelines: the game stops with a
// line that names the driver and the pipeline. The preload's pipelines never stop it, and a
// driver that made one pipeline never stops it.
void TestHopeless(const std::filesystem::path& root) {
    static_assert(Fallback::HopelessRun == 32);
    const auto rejected = vk::Result::eErrorInitializationFailed;
    {
        Session session{root / "hopeless"};
        stops = 0;
        for (int i = 0; i < 100; ++i) {
            assert(!Fallback::MakeOrSkip<Probe>("preloaded", 0, rejected, true));
        }
        assert(stops == 0);
        for (int i = 0; i < 31; ++i) {
            assert(!Fallback::MakeOrSkip<Probe>("graphics", 0x1, rejected));
        }
        assert(stops == 0);
        assert(!Fallback::MakeOrSkip<Probe>("graphics", 0x1, rejected));
        assert(stops == 1);
        // The launcher's hint looks for these words (kzsf_launcher.py, crash_hint).
        assert(stop_line.starts_with("STOP: the GPU driver could not create any of the 32 "
                                     "pipelines the game asked for"));
        assert(stop_line.find("graphics pipeline 0x1 (for a draw; shaders vs_0x11,fs_0x22") !=
                   std::string::npos &&
               stop_line.find("ErrorInitializationFailed") != std::string::npos &&
               stop_line.find("Radeon test driver 26.11.2") != std::string::npos);
        assert(!Fallback::MakeOrSkip<Probe>("graphics", 0x1, rejected) && stops == 1); // once
    }
    {
        Session session{root / "not-hopeless"};
        stops = 0;
        assert(Fallback::MakeOrSkip<Probe>("graphics", 0x1, vk::Result::eSuccess));
        for (int i = 0; i < 200; ++i) {
            assert(!Fallback::MakeOrSkip<Probe>("graphics", 0x1, rejected));
        }
        assert(stops == 0 && Fallback::g_state.skipped == 200);
    }
    {
        // Made after some were rejected: the rule is over for the session as well.
        Session session{root / "late"};
        for (int i = 0; i < 31; ++i) {
            assert(!Fallback::MakeOrSkip<Probe>("graphics", 0x1, rejected));
        }
        assert(Fallback::MakeOrSkip<Probe>("graphics", 0x1, vk::Result::eSuccess, true));
        for (int i = 0; i < 40; ++i) {
            assert(!Fallback::MakeOrSkip<Probe>("graphics", 0x1, rejected));
        }
        assert(stops == 0);
    }
}

// A pipeline the game needed and did not get is tried again 10 s after its first failure, 60 s
// after its second, and not after its third. The preload's (no hash) are not listed.
void TestRetryLater(const std::filesystem::path& root) {
    using namespace std::chrono_literals;
    using Fallback::Retry;
    static_assert(Fallback::MaxTries == 3 && Fallback::RetryAfterS(1) == 10 &&
                  Fallback::RetryAfterS(2) == 60);
    Session session{root / "retry"};
    const auto t0 = std::chrono::steady_clock::time_point{} + 1000s;
    assert(Fallback::RetryState(0x77, t0) == Retry::Never); // never skipped: nothing to do
    Fallback::NoteSkipped("preloaded", 0, "x", t0);
    assert(Fallback::TimesSkipped(0) == 0 && Fallback::RetryState(0, t0 + 100s) == Retry::Never);
    Fallback::NoteSkipped("graphics", 0x77, "x", t0);
    assert(Fallback::TimesSkipped(0x77) == 1 && Fallback::TimesSkipped(0x78) == 0);
    assert(Fallback::RetryState(0x77, t0 + 9s) == Retry::Wait);
    assert(Fallback::RetryState(0x77, t0 + 10s) == Retry::Now);
    assert(Fallback::RetryState(0x77, t0 + 500s) == Retry::Wait); // once: its build is under way
    Fallback::NoteSkipped("graphics", 0x77, "x", t0 + 11s);       // failed again
    assert(Fallback::RetryState(0x77, t0 + 70s) == Retry::Wait);
    assert(Fallback::RetryState(0x77, t0 + 71s) == Retry::Now);
    Fallback::NoteSkipped("graphics", 0x77, "x", t0 + 72s); // the third failure is final
    assert(Fallback::TimesSkipped(0x77) == 3);
    assert(Fallback::RetryState(0x77, t0 + 100000s) == Retry::Never);
    // Another pipeline has its own count.
    Fallback::NoteSkipped("compute", 0x99, "x", t0 + 72s);
    assert(Fallback::RetryState(0x99, t0 + 82s) == Retry::Now);

    // "all:1x1": a failure that passes. The first build fails in every way and is skipped; the
    // build after that is not failed by the switch any more.
    Fallback::ResetForTests();
    Fallback::g_test_override = 0x10f;
    Fallback::g_test_every = 1;
    Fallback::g_test_times = 1;
    std::memset(calls, 0, sizeof(calls));
    const u64 hash = std::hash<Vulkan::GraphicsPipelineKey>{}(Session::Key(5));
    assert(!Fallback::MakeOrSkip<Probe>("graphics", hash, session.Create(true, 5)));
    assert(calls[0] + calls[1] + calls[2] + calls[3] == 0 && Fallback::TimesSkipped(hash) == 1);
    assert(Fallback::MakeOrSkip<Probe>("graphics", hash, session.Create(true, 5)));
    assert(Calls(Variant::Capture) == 1);
    Fallback::g_test_override = 0;
    Fallback::g_test_times = 0;

    // The later try of a skipped pipeline asks each way once (it is the retry), and waits for
    // nothing: with its file on disk that is restore, capture and no cache, one call each.
    assert(session.HasFile());
    AnswerAll(Rejects);
    std::memset(calls, 0, sizeof(calls));
    assert(session.Create(true, 5) == vk::Result::eErrorInitializationFailed);
    assert(Calls(Variant::Restore) == 1 && Calls(Variant::Capture) == 1 &&
           Calls(Variant::Plain) == 1);
    // A pipeline that was never skipped keeps its retries.
    assert(Fallback::TimesSkipped(std::hash<Vulkan::GraphicsPipelineKey>{}(Session::Key(6))) == 0);
    std::memset(calls, 0, sizeof(calls));
    assert(session.Create(true, 6) == vk::Result::eErrorInitializationFailed);
    assert(Calls(Variant::Capture) == 5 && Calls(Variant::Plain) == 2);
}

// What the lines say about a refused pipeline, and what a refusal in the preload means for the
// draw that needs the pipeline later.
void TestSubjectAndPreload(const std::filesystem::path& root) {
    Session session{root / "subject"};
    auto& state = Fallback::g_state;
    // No constructor at work: the hash and the note name the pipeline.
    assert(Fallback::SubjectText().empty());
    const std::string bare =
        Fallback::Reject("compute", 0xabc, "ErrorUnknown", true, "its squaring pass").what();
    assert(bare.starts_with("driver refused compute pipeline 0xabc (its squaring pass) in every "
                            "way (last answer ErrorUnknown); "));
    // The subject is this thread's and ends with its scope; an inner one gives way again.
    {
        const std::function<std::string()> outer = [] { return std::string{"outer"}; };
        const Fallback::ScopedSubject outer_scope{outer};
        {
            const std::function<std::string()> inner = [] { return std::string{"inner"}; };
            const Fallback::ScopedSubject inner_scope{inner};
            assert(Fallback::SubjectText() == "inner");
        }
        assert(Fallback::SubjectText() == "outer");
    }
    assert(Fallback::SubjectText().empty());
    // The preload's pipeline says so in its line.
    try {
        Probe probe{vk::Result::eErrorInitializationFailed, true, 0x51};
        assert(false);
    } catch (const Fallback::Rejected& rejected) {
        assert(std::string{rejected.what()}.find("0x1 (for the preload; shaders") !=
               std::string::npos);
    }
    // Refused for the preload (0xabc, 0x51) or skipped by the game: known from then on.
    assert(Fallback::RefusedBefore(0xabc) && Fallback::RefusedBefore(0x51) &&
           !Fallback::RefusedBefore(0xdef));
    Fallback::NoteSkipped("graphics", 0xdef, "x");
    assert(Fallback::RefusedBefore(0xdef) && Fallback::TimesSkipped(0xabc) == 0);
    assert(state.rejected == 2 && state.game_rejected == 0);
    // The numbers line, with skipped draws alone as well (the 5 s statistics).
    state.draws_skipped = 7;
    Fallback::Report();
    assert(state.reported_draws == 7);

    // A pipeline the preload was refused, asked for by a draw: each way once, no waits.
    Fallback::ResetForTests();
    assert(!Fallback::RefusedBefore(0xabc) && state.draws_skipped == 0);
    AnswerAll(Rejects);
    const u64 hash = std::hash<Vulkan::GraphicsPipelineKey>{}(Session::Key(9));
    std::memset(calls, 0, sizeof(calls));
    {
        const Fallback::ScopedPreload preload{true};
        assert(session.Create(true, 9) == vk::Result::eErrorInitializationFailed);
    }
    assert(Calls(Variant::Capture) == 5 && Calls(Variant::Plain) == 2);
    assert(!Fallback::MakeOrSkip<Probe>("preloaded", 0, vk::Result::eErrorInitializationFailed,
                                        true, hash));
    assert(Fallback::RefusedBefore(hash) && Fallback::TimesSkipped(hash) == 0);
    std::memset(calls, 0, sizeof(calls));
    assert(session.Create(true, 9) == vk::Result::eErrorInitializationFailed);
    assert(Calls(Variant::Capture) == 1 && Calls(Variant::Plain) == 1);
    // The driver makes it for the draw after all: used, nothing is skipped.
    AnswerAll(VK_SUCCESS);
    std::memset(calls, 0, sizeof(calls));
    assert(Fallback::MakeOrSkip<Probe>("graphics", hash, session.Create(true, 9)));
    assert(Calls(Variant::Capture) == 1 && Fallback::TimesSkipped(hash) == 0);
}

// Eight saved pipelines rejected in a row: the session restores none any more.
void TestRestoreBreaker(const std::filesystem::path& root) {
    Session session{root / "restore-breaker"};
    assert(session.Create() == vk::Result::eSuccess);
    Answer(Variant::Restore, Rejects);
    for (int i = 0; i < 8; ++i) {
        assert(!Fallback::g_state.restore.Off());
        assert(session.Create() == vk::Result::eSuccess && session.HasFile());
    }
    assert(Fallback::g_state.restore.Off() && Calls(Variant::Restore) == 16);
    assert(session.Create() == vk::Result::eSuccess);
    assert(Calls(Variant::Restore) == 16 && Calls(Variant::Capture) == 10 && session.HasFile());

    // Pipelines with a saved file that no way can make say nothing about the saved binaries:
    // nine of them in a row, and the session still restores.
    Session none{root / "restore-breaker-none"};
    for (int i = 0; i < 9; ++i) {
        AnswerAll(VK_SUCCESS);
        assert(none.Create() == vk::Result::eSuccess && none.HasFile());
        AnswerAll(Rejects);
        assert(none.Create() == vk::Result::eErrorInitializationFailed && !none.HasFile());
        assert(!Fallback::g_state.restore.Off());
    }
}

// Three pipelines in a row that fail with their binaries captured and work without: the session
// makes no pipeline binaries any more (the driver's VkPipelineCache instead).
void TestCaptureBreaker(const std::filesystem::path& root) {
    Session session{root / "capture-breaker"};
    Answer(Variant::Capture, Rejects);
    for (int i = 0; i < 3; ++i) {
        assert(!Fallback::g_state.capture.Off());
        assert(session.Create() == vk::Result::eSuccess);
    }
    assert(Fallback::g_state.capture.Off());
    assert(Calls(Variant::Capture) == 15 && Calls(Variant::Plain) == 3 &&
           Calls(Variant::Cached) == 0 && Fallback::g_state.rebuilt == 3);
    assert(session.Create() == vk::Result::eSuccess);
    assert(Calls(Variant::Capture) == 15 && Calls(Variant::Cached) == 1 && !session.HasFile());
}

// A driver without pipeline binaries: with the driver's saved VkPipelineCache, then without it.
void TestWithoutBinaries(const std::filesystem::path& root) {
    Session session{root / "no-binaries"};
    assert(session.Create(false) == vk::Result::eSuccess);
    assert(Calls(Variant::Cached) == 1 && Calls(Variant::Plain) == 0);
    Answer(Variant::Cached, Rejects);
    assert(session.Create(false) == vk::Result::eSuccess);
    assert(Calls(Variant::Cached) == 6 && Calls(Variant::Plain) == 1 &&
           Fallback::g_state.rebuilt == 1);
    AnswerAll(Rejects);
    assert(session.Create(false) == vk::Result::eErrorInitializationFailed);
    assert(Calls(Variant::Cached) == 11 && Calls(Variant::Plain) == 3 &&
           Calls(Variant::Restore) == 0 && Calls(Variant::Capture) == 0);
}

// A saved file carries the GPU and driver version: after a driver update it is not given to the
// driver, and is written again. A file from before the tags still loads.
void TestDriverTag(const std::filesystem::path& root) {
    using namespace Vulkan::PipelineBinaryCache;
    Session session{root / "driver-tag"};
    const u64 before = Fallback::DriverTag();
    assert(before != 0);
    assert(session.Create() == vk::Result::eSuccess);
    assert(Load(session.File(), Global, Pipeline, before));
    assert(!Load(session.File(), Global, Pipeline, 0));
    assert(!Load(session.File(), Global, Pipeline, before + 1, true));
    Fallback::SetDriver(0x1002, 0x7550, 1, 0x00800162, "driver Radeon test driver 26.12.1");
    const u64 after = Fallback::DriverTag();
    assert(after != before);
    assert(session.Create() == vk::Result::eSuccess);
    assert(Calls(Variant::Restore) == 0 && Calls(Variant::Capture) == 2);
    assert(Load(session.File(), Global, Pipeline, after) &&
           !Load(session.File(), Global, Pipeline, before));
    assert(session.Create() == vk::Result::eSuccess && Calls(Variant::Restore) == 1);
    // A file from before the tags (0 in that field).
    assert(Save(session.File(), Encode(Global, Pipeline, 0, {{{5}, {6, 7}}})));
    assert(Load(session.File(), Global, Pipeline, after, true) &&
           !Load(session.File(), Global, Pipeline, after));
    assert(session.Create() == vk::Result::eSuccess && Calls(Variant::Restore) == 2 &&
           Calls(Variant::Capture) == 2);
    Fallback::SetDriver(0x1002, 0x7550, 1, 0x00800161, "driver Radeon test driver 26.11.2");
}

// RAM5: a pipeline the preload keeps, with its file on disk, is made from its shaders with no
// cache first. When the driver refuses that, its saved binaries follow, then a compile with the
// binaries captured; the way with no cache is not asked a second time at the end.
void TestKeptFromShaders(const std::filesystem::path& root) {
    using namespace Vulkan::PipelineBinaryCache;
    Session session{root / "kept"};
    ForgetShared();
    assert(session.Create() == vk::Result::eSuccess && session.HasFile());
    const ScopedPurpose keep{Purpose::Keep};
    std::memset(calls, 0, sizeof(calls));
    assert(session.Create() == vk::Result::eSuccess);
    assert(Calls(Variant::Plain) == 1 && Calls(Variant::Restore) == 0 &&
           Calls(Variant::Capture) == 0);
    // Refused from its shaders: its binaries make it.
    Answer(Variant::Plain, Rejects);
    std::memset(calls, 0, sizeof(calls));
    assert(session.Create() == vk::Result::eSuccess && session.HasFile());
    assert(Calls(Variant::Plain) == 5 && Calls(Variant::Restore) == 1 &&
           Calls(Variant::Capture) == 0 && Fallback::g_state.rejected == 0);
    // Refused in every way: skipped, and the way with no cache was asked in one round only.
    AnswerAll(Rejects);
    std::memset(calls, 0, sizeof(calls));
    assert(session.Create() == vk::Result::eErrorInitializationFailed);
    assert(Calls(Variant::Plain) == 5 && Calls(Variant::Restore) == 2 &&
           Calls(Variant::Capture) == 2 && Calls(Variant::Cached) == 0);
    assert(!session.HasFile());
    ForgetShared();
}

// GOW3_PIPELINE_FAIL_TEST: the named ways fail without the driver being asked.
void TestSwitch(const std::filesystem::path& root) {
    Session session{root / "switch"};
    assert(session.Create() == vk::Result::eSuccess && session.HasFile());
    Fallback::g_test_override = 0x100 | (1u << unsigned(Variant::Restore));
    assert(session.Create() == vk::Result::eSuccess);
    assert(Calls(Variant::Restore) == 0 && Calls(Variant::Capture) == 2 &&
           Fallback::g_state.rebuilt == 1);
    // "all:2": one pipeline in two cannot be made at all, and it is the same ones each time.
    Fallback::g_test_override = 0x10f;
    Fallback::g_test_every = 2;
    std::memset(calls, 0, sizeof(calls));
    unsigned made = 0;
    for (u64 stage = 1; stage <= 64; ++stage) {
        const u64 hash = std::hash<Vulkan::GraphicsPipelineKey>{}(Session::Key(stage));
        const bool fails = Fallback::FailTest{0xf, 2}.Hits(Variant::Plain, hash);
        for (int again = 0; again < 2; ++again) {
            assert((session.Create(true, stage) == vk::Result::eSuccess) == !fails);
        }
        made += !fails;
    }
    assert(made > 16 && made < 48); // 32 expected
    assert(calls[0] + calls[1] + calls[2] + calls[3] == 2 * made); // the others never reach the driver
    Fallback::g_test_override = 0;
    Fallback::g_test_every = 1;
}
} // namespace

int main() {
#ifdef _WIN32
    _set_error_mode(_OUT_TO_STDERR);
#endif
    TestRules();
    auto& dispatch = VULKAN_HPP_DEFAULT_DISPATCHER;
    const auto original = dispatch;
    dispatch.vkGetPipelineKeyKHR = GetKey;
    dispatch.vkCreatePipelineBinariesKHR = CreateBinaries;
    dispatch.vkDestroyPipelineBinaryKHR = DestroyBinary;
    dispatch.vkGetPipelineBinaryDataKHR = GetData;
    dispatch.vkReleaseCapturedPipelineDataKHR = ReleaseData;
    dispatch.vkCreateGraphicsPipelines = CreatePipeline;
    dispatch.vkDestroyPipeline = DestroyPipeline;
    // No wait between the attempts: the counts are what is tested.
    Fallback::g_retry_delay_ms = 0;
    Fallback::g_on_hopeless = OnHopeless;
    Fallback::SetDriver(0x1002, 0x7550, 1, 0x00800161, "driver Radeon test driver 26.11.2");
    const auto root = std::filesystem::temp_directory_path() /
                      ("gow3-fallback-test-" +
                       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestRejectedBinary(root);
    TestSkip(root);
    TestManyRejected(root);
    TestHopeless(root);
    TestRetryLater(root);
    TestSubjectAndPreload(root);
    TestRestoreBreaker(root);
    TestCaptureBreaker(root);
    TestWithoutBinaries(root);
    TestDriverTag(root);
    TestSwitch(root);
    TestKeptFromShaders(root);
    assert(stops == 0); // only TestHopeless may reach the stop
    dispatch = original;
    std::filesystem::remove_all(root);
    std::puts("pipeline-fallback-test: passed");
}
