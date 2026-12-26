// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// gow3: GOW3_FG_STATS=1: where frame generation loses frames, one line every 5 s ("Frame generation
// stats:"). Off by default: nothing is counted or printed. No Vulkan here.

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace Gow3FgStats {

enum Counter : unsigned {
    GameFrames,     // game frames presented (not shown again)
    DisplayPasses,  // the game's display passes (CameraMotion::OnDisplayPass)
    DisplayNoCamera,// ... in a frame without a camera: the motion history is cleared
    CameraAccepted, // Killzone camera constants accepted (several per frame)
    UiTemporal,     // the frame's first UI draw: the scene is upscaled (FSR) and captured
    UiCopy,         // ... copied instead (no FSR, no capture), because of:
    CopyNoCurrent,  //     no camera found for this frame
    CopyNoPrevious, //     no camera for the frame before
    CopyNoDepth,    //     no scene depth
    CopyOtherColor, //     the UI draws into another target than the scene's colour
    CopyInactive,   //     the upscaler is off or failed
    ScaledRuns,     // RunScaled calls (UI draw or display pass)
    ScaledSkipped,  // ... that stopped early: depth and colour sizes differ, or no resources
    Captures,       // BeginCapture: a scene's depth and motion copied for generation
    Tags,           // TagDisplay calls (the display copy of a frame)
    TagsEmpty,      // ... with no new capture to tag
    Prepared,       // frames that went into the generation block (generation wanted, not paused)
    NoImages,       // ... without generated images (EnsureGenerated failed)
    NoSlot,         // Generate: no captured scene tagged with this display buffer
    MissNoAddress,  // Select: the presenter passed no display buffer (not upscaled)
    MissOtherBuffer,// Select: captures are tagged, but with other display buffers
    MissNoneTagged, // Select: no capture is tagged at all (still filling, or reused)
    TaggedAhead,    // Select found one, and a newer capture was already tagged or filling
    SequenceReset,  // Generate: the slot is not the frame after the last one (FSR 3.1 reset)
    Generated,      // generated frames made
    Offered,        // generated frames handed to Present
    DroppedBefore,  // ... dropped before the first present: the presenter's frame pool was empty
    DroppedMid,     // ... dropped between presents for the same reason
    PresentFailed,  // ... whose present failed
    Shown,          // generated frames presented
    Count
};

inline bool Enabled() {
    static const bool on = [] {
        const char* e = std::getenv("GOW3_FG_STATS");
        return e && *e && *e != '0';
    }();
    return on;
}

inline std::atomic<unsigned long long> counters[Count];

inline void Add(Counter c, unsigned long long n = 1) {
    if (Enabled() && n) {
        counters[c].fetch_add(n, std::memory_order_relaxed);
    }
}

/// Called by the presenter thread once per game frame: prints and clears every 5 s.
inline void MaybePrint() {
    if (!Enabled()) {
        return;
    }
    static std::chrono::steady_clock::time_point window{};
    const auto now = std::chrono::steady_clock::now();
    if (window == std::chrono::steady_clock::time_point{}) {
        window = now;
        return;
    }
    if (now - window < std::chrono::seconds(5)) {
        return;
    }
    window = now;
    unsigned long long v[Count];
    for (unsigned i = 0; i < Count; ++i) {
        v[i] = counters[i].exchange(0, std::memory_order_relaxed);
    }
    std::printf("Frame generation stats: display passes %llu (%llu without a camera), camera "
                "constants %llu; UI over an upscaled scene %llu, over a copy %llu (no "
                "camera %llu, no previous camera %llu, no depth %llu, other colour %llu, upscaler "
                "off %llu); upscale runs %llu (%llu stopped early); %llu captures, %llu display tags (%llu with no new capture), "
                "%llu game frames, %llu prepared (%llu without images), "
                "no capture %llu (no buffer %llu, other buffer %llu, none tagged %llu; found with a "
                "newer one waiting %llu), sequence resets %llu, generated %llu, offered %llu, dropped "
                "(pool empty) %llu before + %llu between, present failed %llu, shown %llu "
                "(%.2f shown per game frame)\n",
                v[DisplayPasses], v[DisplayNoCamera], v[CameraAccepted], v[UiTemporal], v[UiCopy], v[CopyNoCurrent], v[CopyNoPrevious], v[CopyNoDepth],
                v[CopyOtherColor], v[CopyInactive], v[ScaledRuns], v[ScaledSkipped], v[Captures],
                v[Tags], v[TagsEmpty], v[GameFrames], v[Prepared], v[NoImages],
                v[NoSlot], v[MissNoAddress],
                v[MissOtherBuffer], v[MissNoneTagged], v[TaggedAhead], v[SequenceReset], v[Generated],
                v[Offered], v[DroppedBefore], v[DroppedMid], v[PresentFailed], v[Shown],
                v[GameFrames] ? 1.0 + double(v[Shown]) / double(v[GameFrames]) : 0.0);
    std::fflush(stdout);
}

} // namespace Gow3FgStats
