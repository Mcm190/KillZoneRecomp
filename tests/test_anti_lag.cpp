// SPDX-License-Identifier: GPL-2.0-or-later
// gow3_anti_lag.h: AMD Anti-Lag 2 call order with a mock of vkAntiLagUpdateAMD. No GPU or driver:
// what a Radeon driver does with the calls is not tested here.
#include <cstdio>
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

#include "gow3_anti_lag.h"

/* No assert() here: on Windows a failed one can raise a modal dialog. */
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

namespace {

struct Call {
    VkAntiLagModeAMD mode;
    uint32_t max_fps;
    bool has_info;
    VkAntiLagStageAMD stage;
    uint64_t frame;
};

std::mutex calls_mutex;
std::vector<Call> calls;
VkDevice seen_device = VK_NULL_HANDLE;
bool bad_struct = false;

void VKAPI_PTR MockUpdate(VkDevice device, const VkAntiLagDataAMD* data) {
    std::scoped_lock lock{calls_mutex};
    seen_device = device;
    if (!data || data->sType != VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD || data->pNext ||
        (data->pPresentationInfo &&
         (data->pPresentationInfo->sType != VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD ||
          data->pPresentationInfo->pNext))) {
        bad_struct = true;
        return;
    }
    Call c{data->mode, data->maxFPS, data->pPresentationInfo != nullptr, VK_ANTI_LAG_STAGE_INPUT_AMD, 0};
    if (c.has_info) {
        c.stage = data->pPresentationInfo->stage;
        c.frame = data->pPresentationInfo->frameIndex;
    }
    calls.push_back(c);
}

std::vector<Call> Take() {
    std::scoped_lock lock{calls_mutex};
    auto out = calls;
    calls.clear();
    return out;
}

VkDevice FakeDevice() {
    return reinterpret_cast<VkDevice>(uintptr_t(0x1234));
}

/// One game frame as the port runs it: the guest flips (end of frame N, INPUT of N+1), the GPU
/// thread submits frame N, the swap thread presents `generated` generated images then N's own.
void Frame(Gow3AntiLag::Controller& c, bool on, bool loading = false, uint32_t fps = 60,
           unsigned generated = 0) {
    c.FrameEnd();
    c.FrameStart(true, on, loading, fps);
    const uint64_t id = c.FlipSubmitted();
    c.SetNextPresent(id);
    for (unsigned g = 0; g < generated; ++g) {
        // Generated images: the presenter does not call BeforeGamePresent for them.
    }
    c.BeforeGamePresent();
}

/// Every PRESENT names a frame whose INPUT went out earlier, with Anti-Lag on; INPUT frame
/// indices only grow; each frame gets at most one PRESENT. Fed every call of one controller.
struct Pairs {
    std::set<uint64_t> inputs, presents;
    uint64_t last_input = 0;
    void Feed(const std::vector<Call>& seq) {
        for (const auto& c : seq) {
            if (!c.has_info) {
                CHECK(c.mode == VK_ANTI_LAG_MODE_OFF_AMD);
                continue;
            }
            CHECK(c.mode == VK_ANTI_LAG_MODE_ON_AMD);
            if (c.stage == VK_ANTI_LAG_STAGE_INPUT_AMD) {
                CHECK(c.frame > last_input);
                last_input = c.frame;
                inputs.insert(c.frame);
            } else {
                CHECK(c.stage == VK_ANTI_LAG_STAGE_PRESENT_AMD);
                CHECK(inputs.count(c.frame) == 1);
                CHECK(presents.insert(c.frame).second);
            }
        }
    }
};

} // namespace

int main() {
    // 1. No extension (NVIDIA, Intel, old drivers): never attached, nothing is called.
    {
        Gow3AntiLag::Controller c;
        CHECK(!c.Available());
        for (int i = 0; i < 10; ++i) Frame(c, true);
        CHECK(c.FlipSubmitted() == 0);
        CHECK(Take().empty());
        CHECK(c.State() == Gow3AntiLag::Applied::None);
    }
    // 2. Extension there, setting off (the default): the driver is never called.
    Gow3AntiLag::Controller c;
    Pairs pairs;
    c.SetReportSeconds(3600);
    c.Attach(FakeDevice(), MockUpdate);
    CHECK(c.Available());
    for (int i = 0; i < 10; ++i) Frame(c, false);
    CHECK(Take().empty());
    CHECK(c.State() == Gow3AntiLag::Applied::None);

    // 3. On: INPUT for the next frame at the flip, PRESENT with the same index before its present.
    c.FrameEnd();                      // frame 11 flipped
    c.FrameStart(true, true, false, 58);
    auto seq = Take();
    CHECK(seq.size() == 1);
    CHECK(seq[0].mode == VK_ANTI_LAG_MODE_ON_AMD && seq[0].has_info);
    CHECK(seq[0].stage == VK_ANTI_LAG_STAGE_INPUT_AMD && seq[0].frame == 12 && seq[0].max_fps == 58);
    CHECK(seen_device == FakeDevice());
    pairs.Feed(seq);
    // Frame 11 was simulated before Anti-Lag went on: no PRESENT for it.
    c.SetNextPresent(c.FlipSubmitted());
    c.BeforeGamePresent();
    CHECK(Take().empty());
    // Frame 12: its PRESENT matches its INPUT.
    c.FrameEnd();
    c.FrameStart(true, true, false, 58);
    const uint64_t id12 = c.FlipSubmitted();
    CHECK(id12 == 12);
    c.SetNextPresent(id12);
    c.BeforeGamePresent();
    c.BeforeGamePresent(); // a second present without a new id (a reused frame): nothing
    seq = Take();
    CHECK(seq.size() == 2);
    CHECK(seq[0].stage == VK_ANTI_LAG_STAGE_INPUT_AMD && seq[0].frame == 13);
    CHECK(seq[1].stage == VK_ANTI_LAG_STAGE_PRESENT_AMD && seq[1].frame == 12 && seq[1].max_fps == 58);
    pairs.Feed(seq);

    // 4. Frame generation: one PRESENT per game frame however many images are shown.
    for (int i = 0; i < 20; ++i) Frame(c, true, false, 30, 1);
    seq = Take();
    CHECK(seq.size() == 40);
    pairs.Feed(seq);

    // 5. A flip the queue refused: the frame goes on, no INPUT, no new id.
    const uint64_t before = c.InputCalls();
    c.FrameEnd();
    c.FrameStart(false, true, false, 30);
    CHECK(c.InputCalls() == before);
    CHECK(Take().empty());
    Frame(c, true, false, 30);
    seq = Take();
    CHECK(seq.size() == 2);
    pairs.Feed(seq);

    // 6. A loading screen with the limit lifted: one OFF call, then quiet; on again after it.
    Frame(c, true, true);
    seq = Take();
    CHECK(seq.size() == 1 && !seq[0].has_info && seq[0].mode == VK_ANTI_LAG_MODE_OFF_AMD);
    pairs.Feed(seq);
    CHECK(c.State() == Gow3AntiLag::Applied::Off);
    for (int i = 0; i < 50; ++i) Frame(c, true, true);
    CHECK(Take().empty());
    for (int i = 0; i < 5; ++i) Frame(c, true);
    seq = Take();
    pairs.Feed(seq);
    CHECK(seq.front().stage == VK_ANTI_LAG_STAGE_INPUT_AMD);

    // 7. Turned off in the menu: one OFF call, then nothing, and no PRESENT for frames in flight.
    c.FrameEnd();
    c.FrameStart(true, false, false, 60);
    c.SetNextPresent(c.FlipSubmitted());
    c.BeforeGamePresent();
    seq = Take();
    CHECK(seq.size() == 1 && seq[0].mode == VK_ANTI_LAG_MODE_OFF_AMD);
    for (int i = 0; i < 20; ++i) Frame(c, false);
    CHECK(Take().empty());
    CHECK(c.OffCalls() == 2);

    // 8. Three threads as in the game (guest, GPU, swap), a frame limit change, on/off toggles.
    {
        Gow3AntiLag::Controller t;
        t.SetReportSeconds(3600);
        t.Attach(FakeDevice(), MockUpdate);
        std::mutex q_mutex;
        std::vector<uint64_t> submitted;
        std::atomic<bool> done{false}, gpu_done{false};
        std::atomic<int> flipped{0}, shown{0}; // the flip queue: the guest stays at most 2 ahead
        // As in the port, the GPU thread submits only flips the queue accepted (one each).
        std::thread gpu([&] {
            int popped = 0;
            for (;;) {
                const bool finished = done.load();
                if (popped < flipped.load()) {
                    const uint64_t id = t.FlipSubmitted();
                    CHECK(id != 0);
                    ++popped;
                    std::scoped_lock lock{q_mutex};
                    submitted.push_back(id);
                } else if (finished) {
                    break;
                } else {
                    std::this_thread::yield();
                }
            }
            gpu_done = true;
        });
        std::thread swap([&] {
            size_t next = 0;
            for (;;) {
                uint64_t id = 0;
                const bool finished = done.load();
                {
                    std::scoped_lock lock{q_mutex};
                    if (next < submitted.size()) id = submitted[next++];
                }
                if (!id && finished && gpu_done.load()) {
                    break;
                }
                if (id) {
                    t.SetNextPresent(id);
                    t.BeforeGamePresent();
                    ++shown;
                } else {
                    std::this_thread::yield();
                }
            }
        });
        for (int i = 0; i < 3000; ++i) {
            while (flipped.load() - shown.load() > 2) {
                std::this_thread::yield();
            }
            t.FrameEnd();
            const bool ok = i % 7 != 0 || i < 10; // now and then the queue refuses a flip
            t.FrameStart(ok, (i / 500) % 2 == 0, false, i < 1500 ? 60u : 120u);
            if (ok) {
                ++flipped;
            }
        }
        done = true;
        gpu.join();
        swap.join();
        seq = Take();
        Pairs threaded;
        threaded.Feed(seq);
        CHECK(t.InputCalls() > 1000);
        CHECK(t.PresentCalls() > 1000);
        CHECK(t.PresentCalls() <= t.InputCalls());
    }
    // 9. Cost of one frame's five calls when nothing is sent (no extension; extension with the
    // setting off): the frame-generation and pacer paths must not notice. Generous bound.
    {
        const auto per_frame_ns = [](Gow3AntiLag::Controller& k) {
            constexpr int n = 200000;
            const auto start = Gow3AntiLag::Clock::now();
            for (int i = 0; i < n; ++i) Frame(k, false);
            return std::chrono::duration<double, std::nano>(Gow3AntiLag::Clock::now() - start).count() / n;
        };
        Gow3AntiLag::Controller none;
        Gow3AntiLag::Controller off;
        off.Attach(FakeDevice(), MockUpdate);
        const double a = per_frame_ns(none), b = per_frame_ns(off);
        std::printf("anti-lag-test: %.1f ns per frame without the extension, %.1f ns with it off\n", a, b);
        CHECK(Take().empty());
        CHECK(a < 1000.0 && b < 5000.0);
    }
    CHECK(!bad_struct);
    std::printf("anti-lag-test: PASS\n");
    return 0;
}
