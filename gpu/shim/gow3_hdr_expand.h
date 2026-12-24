// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: CPU reference of the SDR -> HDR10 expansion in host_shaders/post_process.frag (hdr modes 2
// and 3): an encoded SDR value goes through a 2.2 power curve, to nits (paper white, highlight
// boost on the top quarter), BT.709 -> BT.2020 and the PQ curve. tests/test_hdr_expand.cpp checks
// the shader's output (frame dumps of frame generation with HDR output) against it. Not used by the game.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace Gow3HdrExpand {

using Rgb = std::array<double, 3>;

/// The boosted peak the shader gets (Presenter::SetHDR): paper white plus the boost's share of the way to peak.
inline double EffectivePeak(double paper_white, double peak, double boost_percent) {
    return paper_white + std::max(peak - paper_white, 0.0) * std::clamp(boost_percent, 0.0, 100.0) / 100.0;
}

/// Smoothstep of the HUD mask: how much a pixel differs from the picture before the UI.
inline double HudWeight(const Rgb& frame, const Rgb& hudless) {
    const double diff = std::max({std::fabs(frame[0] - hudless[0]), std::fabs(frame[1] - hudless[1]),
                                  std::fabs(frame[2] - hudless[2])});
    const double t = std::clamp((diff - 6.0 / 255.0) / (16.0 / 255.0 - 6.0 / 255.0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

inline double PqEncode(double nits) {
    constexpr double m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625,
                     c3 = 18.6875;
    const double y = std::pow(std::clamp(nits / 10000.0, 0.0, 1.0), m1);
    return std::pow((c1 + c2 * y) / (1.0 + c3 * y), m2);
}

/// PQ code values (0..1) of an encoded SDR pixel (0..1 per channel) shown at `paper_white` nits with
/// the highlight boost reaching `peak` nits (`peak` = EffectivePeak, lowered to paper white on the HUD).
inline Rgb Expand(const Rgb& encoded, double paper_white, double peak) {
    Rgb lin{};
    for (int i = 0; i < 3; ++i) {
        lin[i] = std::pow(std::clamp(encoded[i], 0.0, 1.0), 2.2);
    }
    const double m = std::max({lin[0], lin[1], lin[2]});
    if (m <= 0.0) {
        return {PqEncode(0.0), PqEncode(0.0), PqEncode(0.0)};
    }
    double nits = paper_white * m;
    constexpr double knee = 0.75;
    if (m > knee) {
        const double t = (std::min(m, 1.0) - knee) / (1.0 - knee);
        nits += std::max(peak - paper_white, 0.0) * t * t;
    }
    const double scale = nits / m;
    const double r = lin[0] * scale, g = lin[1] * scale, b = lin[2] * scale;
    return {PqEncode(std::max(0.6274 * r + 0.3293 * g + 0.0433 * b, 0.0)),
            PqEncode(std::max(0.0691 * r + 0.9195 * g + 0.0114 * b, 0.0)),
            PqEncode(std::max(0.0164 * r + 0.0880 * g + 0.8956 * b, 0.0))};
}

/// The whole mode 3 pixel: the HUD weight lowers the peak to paper white.
inline Rgb ExpandPixel(const Rgb& encoded, const Rgb& real, const Rgb& hudless, bool hud_split,
                       double paper_white, double peak) {
    double p = peak;
    if (hud_split) {
        const double hud = HudWeight(real, hudless);
        p = peak + (paper_white - peak) * hud;
    }
    return Expand(encoded, paper_white, p);
}

} // namespace Gow3HdrExpand
