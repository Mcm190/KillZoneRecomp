// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: graphics options of the in-game menu (Insert / Start+Select), kept in gow3.ini. The live ones
// apply on the next frame; the startup ones (patches, GPU readback modes) are read by run.py and
// apply through "Apply and restart". The launcher reads and writes the same keys.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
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

// OWL 1.4 (B25, B62): picture adjustments of the post-process pass (pp_pass, post_process.frag).
// Brightness -50..50 (an offset of value/200 to the display-encoded picture), contrast 50..150 % and
// saturation 0..200 % around mid-grey and the Rec. 709 luma, gamma 50..200 (x0.01: above 100
// brightens the midtones), CAS sharpening 0..1 (the sharpening choice "cas"), and a colour-vision
// filter: 0 off, 1 protanopia, 2 deuteranopia, 3 tritanopia, at strength 0..100 %. Every default
// is "off": the pass then runs its old code and the picture is the same, pixel for pixel.
inline constexpr std::array<std::string_view, 2> SharpenFilters = {"rcas", "cas"};
inline constexpr std::array<std::string_view, 4> ColourBlindModes = {"off", "protanopia", "deuteranopia", "tritanopia"};
inline int ParseSharpenFilter(std::string_view text) { return text == "cas" || text == "1" ? 1 : 0; }
inline int ParseColourBlind(std::string_view text) {
    for (int i = 0; i < int(ColourBlindModes.size()); ++i) {
        if (text == ColourBlindModes[size_t(i)] || (text.size() == 1 && text[0] == char('0' + i))) return i;
    }
    return 0;
}
inline int ParsePictureBrightness(int value) { return std::clamp(value, -50, 50); }
inline int ParsePictureContrast(int value) { return std::clamp(value, 50, 150); }
inline int ParsePictureSaturation(int value) { return std::clamp(value, 0, 200); }
inline int ParsePictureGamma(int value) { return std::clamp(value, 50, 200); }
inline int ParsePercent(int value) { return std::clamp(value, 0, 100); }
/// The screen edge margin the game is told (sceSystemServiceGetDisplaySafeAreaInfo, B37), in %:
/// 90..100; 100 = the whole screen (the PS4 default and OWL's until 1.4).
inline int ParseSafeArea(int value) { return std::clamp(value, 90, 100); }

/// What the post-process pass gets (PostProcessingPass::Settings, the same order and layout).
struct Picture {
    unsigned adjust = 0;  ///< bit 0 colour (brightness ... gamma), bit 1 CAS, bit 2 colour vision
    float brightness = 0.0f, contrast = 1.0f, saturation = 1.0f, gamma = 1.0f, cas = 0.0f;
    float vision[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  ///< GLSL mat3: 3 columns of vec4
};
inline constexpr unsigned PictureColour = 1, PictureCas = 2, PictureVision = 4;

/// Colour-vision deficiency of full severity in linear RGB (Machado, Oliveira and Fernandes 2009),
/// rows of the 3x3 matrix, for modes 1..3.
inline constexpr float VisionSimulation[3][9] = {
    {0.152286f, 1.052583f, -0.204868f, 0.114503f, 0.786281f, 0.099216f, -0.003882f, -0.048116f, 1.051998f},
    {0.367322f, 0.860646f, -0.227968f, 0.280085f, 0.672501f, 0.047413f, -0.011820f, 0.042940f, 0.968881f},
    {1.255528f, -0.076749f, -0.178779f, -0.078411f, 0.930809f, 0.147602f, 0.004733f, 0.691367f, 0.303900f},
};
/// Where the colour a viewer cannot tell apart goes (daltonizing, Fidaner et al.): the red-green
/// difference into green and blue; for tritanopia the blue-yellow difference into red and green.
inline constexpr float VisionShift[2][9] = {
    {0.0f, 0.0f, 0.0f, 0.7f, 1.0f, 0.0f, 0.7f, 0.0f, 1.0f},
    {1.0f, 0.0f, 0.7f, 0.0f, 1.0f, 0.7f, 0.0f, 0.0f, 0.0f},
};

/// The matrix (rows) that daltonizes linear RGB: I + strength * shift * (I - simulation).
inline std::array<float, 9> VisionMatrix(int mode, int strength) {
    std::array<float, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1};
    if (mode < 1 || mode > 3 || strength <= 0) return m;
    const float* sim = VisionSimulation[mode - 1];
    const float* shift = VisionShift[mode == 3 ? 1 : 0];
    const float k = float(ParsePercent(strength)) / 100.0f;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            float sum = 0.0f;
            for (int j = 0; j < 3; ++j) sum += shift[r * 3 + j] * ((j == c ? 1.0f : 0.0f) - sim[j * 3 + c]);
            m[size_t(r * 3 + c)] += k * sum;
        }
    }
    return m;
}

/// The pass's values for the settings (defaults: adjust 0, nothing changes).
inline Picture MakePicture(int brightness, int contrast, int saturation, int gamma, float cas, int vision,
                           int vision_strength) {
    Picture p;
    brightness = ParsePictureBrightness(brightness);
    contrast = ParsePictureContrast(contrast);
    saturation = ParsePictureSaturation(saturation);
    gamma = ParsePictureGamma(gamma);
    if (brightness != 0 || contrast != 100 || saturation != 100 || gamma != 100) p.adjust |= PictureColour;
    p.brightness = float(brightness) / 200.0f;
    p.contrast = float(contrast) / 100.0f;
    p.saturation = float(saturation) / 100.0f;
    p.gamma = float(gamma) / 100.0f;
    if (cas > 0.0f) {
        p.adjust |= PictureCas;
        p.cas = std::min(cas, 1.0f);
    }
    if (vision >= 1 && vision <= 3 && vision_strength > 0) {
        p.adjust |= PictureVision;
        const auto m = VisionMatrix(vision, vision_strength);
        for (int c = 0; c < 3; ++c) {
            for (int r = 0; r < 3; ++r) p.vision[c * 4 + r] = m[size_t(r * 3 + c)];
            p.vision[c * 4 + 3] = 0.0f;
        }
    }
    return p;
}

/// The same steps as post_process.frag picture() on one display-encoded pixel (sRGB 0..1), without
/// CAS (which needs the neighbours: CasPixel). For the tests; keep the two in step.
inline float SrgbDecode(float e) {
    return e < 0.04045f ? e / 12.92f : float(std::pow((std::max(e, 0.0f) + 0.055f) / 1.055f, 2.4f));
}
inline float SrgbEncode(float l) {
    l = std::clamp(l, 0.0f, 1.0f);
    return l < 0.0031308f ? l * 12.92f : 1.055f * float(std::pow(l, 1.0f / 2.4f)) - 0.055f;
}
inline std::array<float, 3> PicturePixel(const Picture& p, std::array<float, 3> e) {
    if (p.adjust & PictureColour) {
        for (auto& v : e) v = (v - 0.5f) * p.contrast + 0.5f + p.brightness;
        const float y = 0.2126f * e[0] + 0.7152f * e[1] + 0.0722f * e[2];
        for (auto& v : e) v = std::clamp(y + (v - y) * p.saturation, 0.0f, 1.0f);
        for (auto& v : e) v = float(std::pow(v, 1.0f / p.gamma));
    }
    if (p.adjust & PictureVision) {
        const std::array<float, 3> l{SrgbDecode(e[0]), SrgbDecode(e[1]), SrgbDecode(e[2])};
        for (int r = 0; r < 3; ++r) {
            float sum = 0.0f;
            for (int c = 0; c < 3; ++c) sum += p.vision[c * 4 + r] * l[size_t(c)];
            e[size_t(r)] = SrgbEncode(sum);
        }
    }
    return e;
}
/// CAS (contrast adaptive sharpening, after AMD FidelityFX CAS) of one channel: the centre e and its
/// 8 neighbours n (a b c / d . f / g h i, left to right, top to bottom).
inline float CasPixel(float sharpness, float e, const std::array<float, 8>& n) {
    const float a = n[0], b = n[1], c = n[2], d = n[3], f = n[4], g = n[5], h = n[6], i = n[7];
    float mn = std::min({d, e, f, b, h}), mx = std::max({d, e, f, b, h});
    mn += std::min({mn, a, c, g, i});
    mx += std::max({mx, a, c, g, i});
    const float amp = std::sqrt(std::clamp(std::min(mn, 2.0f - mx) / std::max(mx, 1e-5f), 0.0f, 1.0f));
    const float w = amp * (-1.0f / (8.0f + (5.0f - 8.0f) * std::clamp(sharpness, 0.0f, 1.0f)));
    return std::clamp((b * w + d * w + f * w + h * w + e) / (1.0f + 4.0f * w), 0.0f, 1.0f);
}

} // namespace Gow3Graphics
