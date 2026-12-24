// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: graphics options of the in-game menu (Insert / R3+L2), kept in gow3.ini. The live ones
// apply on the next frame; the startup ones (patches, GPU readback modes) are read by run.py and
// apply through "Apply and restart". The launcher reads and writes the same keys.
#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace Gow3Graphics {

enum DisplayMode : int { Windowed = 0, Borderless = 1, Fullscreen = 2, DisplayModeCount };
inline constexpr std::array<std::string_view, DisplayModeCount> DisplayModeKeys = {
    "windowed", "borderless", "fullscreen"};
inline constexpr std::array<const char*, DisplayModeCount> DisplayModeNames = {
    "Windowed", "Borderless", "Fullscreen"};

/// Present rate limits; 0 = unlimited. The negative ones follow the monitor (LimitFromName,
/// ResolveLimit): its refresh rate, half of it, and just under it (for G-Sync / FreeSync monitors,
/// so the picture stays inside the variable refresh range and never waits on a vblank).
inline constexpr int LimitRefresh = -1;
inline constexpr int LimitHalfRefresh = -2;
inline constexpr int LimitUnderRefresh = -3;
inline constexpr std::array<int, 12> FpsLimits = {30,  45,  60,  75,           90,
                                                  120, 144, 240, LimitRefresh, LimitHalfRefresh,
                                                  LimitUnderRefresh, 0};

/// Startup render resolution names of gow3.ini; "native" is the game's own.
inline constexpr std::array<std::string_view, 6> Resolutions = {"native", "480p", "720p",
                                                                "1440p", "1800p", "4K"};

template <typename T, std::size_t N>
constexpr int IndexOf(const std::array<T, N>& values, const T& value, int fallback) {
    for (std::size_t i = 0; i < N; ++i) {
        if (values[i] == value) return int(i);
    }
    return fallback;
}

inline int ParseDisplayMode(std::string_view text) {
    return IndexOf(DisplayModeKeys, text, Windowed);
}
/// A listed limit, else unlimited.
inline int ParseFpsLimit(int value) {
    return IndexOf(FpsLimits, value, -1) >= 0 ? value : 0;
}
/// A limit by name (the launcher's GOW3_FPS_LIMIT text): refresh, half, under; 0 when it is not one.
inline int LimitFromName(std::string_view name) {
    return name == "refresh" ? LimitRefresh
         : name == "half"    ? LimitHalfRefresh
         : name == "under"   ? LimitUnderRefresh
                             : 0;
}
/// The frames per second a limit means on a monitor of `hz`: a plain number stays, the monitor
/// limits follow it, 0 stays unlimited. "Under" is the refresh rate minus hz^2/3600 (138 at 144 Hz,
/// 116 at 120 Hz, 59 at 60 Hz), the margin Reflex and NVIDIA's own limiter keep for variable refresh.
inline int ResolveLimit(int limit, double hz) {
    if (limit >= 0) {
        return limit;
    }
    if (!(hz >= 24.0)) {
        hz = 60.0;
    }
    switch (limit) {
    case LimitRefresh:
        return int(hz + 0.5);
    case LimitHalfRefresh:
        return std::max(int(hz / 2.0 + 0.5), 15);
    case LimitUnderRefresh:
        return std::max(int(hz - hz * hz / 3600.0), 24);
    default:
        return 0;
    }
}
/// Index into Resolutions; unknown text is native.
inline int ParseResolution(std::string_view text) {
    return IndexOf(Resolutions, text, 0);
}

/// Anisotropic filtering forced on the game's mipmapped textures; 0 = the game's own. Samplers
/// are cached, so it applies on restart.
inline constexpr std::array<int, 5> Anisotropies = {0, 2, 4, 8, 16};
inline int ParseAnisotropy(int value) {
    return IndexOf(Anisotropies, value, -1) >= 0 ? value : 0;
}

/// Frames the GPU command thread may queue ahead of the GPU; 0 = unbounded.
inline constexpr std::array<int, 3> FramesQueued = {1, 2, 0};
inline int ParseFramesQueued(int value) {
    return IndexOf(FramesQueued, value, -1) >= 0 ? value : 1;
}
/// RCAS strength in percent; invalid values fall back to 75.
inline int ParseRcasStrength(int value) {
    return value >= 0 && value <= 100 ? value : 75;
}
/// FSR RCAS attenuation for a strength: 0 is the sharpest, 2 the softest.
inline float RcasAttenuation(int strength) {
    return 2.0f * (1.0f - float(ParseRcasStrength(strength)) / 100.0f);
}
/// Whether the FSR pass runs: FSR 1 when the window is larger than the game's image, RCAS
/// alone when they are the same size. A smaller window is left to the regular scaling.
inline bool FsrPassRuns(bool fsr1, bool rcas, int in_w, int in_h, int out_w, int out_h) {
    const bool upscale = in_w < out_w && in_h < out_h;
    const bool same = in_w == out_w && in_h == out_h;
    return (fsr1 && upscale) || (rcas && same);
}

/// The engine steps a fixed 1/60 s per frame (Killzone has no frame rate patch): the present thread
/// never flips faster than that, or the game speeds up. 0 stays vblank paced.
inline constexpr int EngineFps = 60;
inline int PresentLimit(int limit) {
    return limit == 0 ? 0 : (limit < EngineFps ? limit : EngineFps);
}

} // namespace Gow3Graphics
