// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

// gow3 (issue #18, 4K on an 8 GB card): what to do when the upscaler cannot be created because the
// card is full. FSR 4 -> FSR 3.1 is the chain that already existed; when FSR 3.1 fails too the game
// kept drawing a 3840x2160 scene with no upscaler, at full cost, until an image allocation was
// refused and the game closed (the reporter's 1.3.0 log, 2026-12-25). With GOW3_UPSCALER_FALLBACK=1
// (the launcher sets it; off when unset, so a bare run.py behaves as before) the failure is written
// to <user>/scene_fallback.json with the next smaller scene size and the video memory budget of
// this start, and the next start with the same scene size and budget (run.py, scripts/scene_fallback.py)
// draws the smaller size instead. Any other choice ignores the note; the launcher shows it in
// Check my setup with a button that deletes it. The scene size of a running game cannot be lowered
// above 1080p (the loader sizes its targets at start), so this session continues as before.
// Pure code, so a test can run it without a GPU.
namespace Vulkan::UpscalerFallback {

inline bool Enabled() {
    const char* env = std::getenv("GOW3_UPSCALER_FALLBACK");
    return env && env[0] == '1';
}

/// Test hook: GOW3_TEST_UPSCALER_FAIL=1 makes the FSR 3 context creation fail (with FSR 4 off or failed too).
inline bool ForcedFailure() {
    const char* env = std::getenv("GOW3_TEST_UPSCALER_FAIL");
    return env && env[0] == '1';
}

/// The next size down from a scene of w x h: above 1440p -> 2560x1440, above 1080p -> 1920x1080,
/// nothing below that.
inline bool SmallerScene(uint32_t w, uint32_t h, uint32_t& out_w, uint32_t& out_h) {
    const uint64_t pixels = uint64_t(w) * h;
    if (pixels > uint64_t(2560) * 1440) {
        out_w = 2560;
        out_h = 1440;
        return true;
    }
    if (pixels > uint64_t(1920) * 1080) {
        out_w = 1920;
        out_h = 1080;
        return true;
    }
    return false;
}

enum class Action : uint8_t {
    Continue,       ///< do what the code did before (switch off, or no smaller size exists)
    MarkSmallerScene, ///< write the marker for the next start
};

/// An upscaler context could not be created (the last one in the chain) for a scene of w x h.
inline Action OnContextFailure(bool enabled, uint32_t w, uint32_t h, bool marker_written) {
    uint32_t sw, sh;
    if (!enabled || marker_written || !SmallerScene(w, h, sw, sh)) {
        return Action::Continue;
    }
    return Action::MarkSmallerScene;
}

/// The video memory budget of this start as the note records it: GOW3_VRAM_BUDGET_MB (digits only), else "auto".
inline std::string BudgetText(const char* env) {
    if (!env || !env[0]) {
        return "auto";
    }
    for (const char* c = env; *c; ++c) {
        if (*c < '0' || *c > '9') {
            return "auto";
        }
    }
    return env;
}

inline std::string MarkerJson(uint32_t from_w, uint32_t from_h, uint32_t to_w, uint32_t to_h, const char* why,
                              const std::string& budget = "auto") {
    char buf[320];
    std::snprintf(buf, sizeof(buf), "{\"from\": \"%ux%u\", \"scene\": \"%ux%u\", \"budget\": \"%s\", \"why\": \"%s\"}\n",
                  from_w, from_h, to_w, to_h, budget.c_str(), why);
    return buf;
}

/// <user_dir>/scene_fallback.json; false when the folder is unknown or the write failed.
inline bool WriteMarker(const char* user_dir, uint32_t w, uint32_t h, const char* why) {
    uint32_t sw, sh;
    if (!user_dir || !user_dir[0] || !SmallerScene(w, h, sw, sh)) {
        return false;
    }
    const std::string path = std::string(user_dir) + "/scene_fallback.json";
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        return false;
    }
    const std::string text = MarkerJson(w, h, sw, sh, why, BudgetText(std::getenv("GOW3_VRAM_BUDGET_MB")));
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    std::fclose(f);
    return ok;
}

} // namespace Vulkan::UpscalerFallback
