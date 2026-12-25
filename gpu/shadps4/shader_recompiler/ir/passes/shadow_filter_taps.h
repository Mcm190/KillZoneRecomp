// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// The PCF kernels of shadow_filter_pass.cpp as plain numbers, so a test can check them against a
// brute-force box filter without a GPU: n x n gathers (each a 2x2 texel footprint) at the listed
// offsets cover 2n texels per axis; the first texel is weighted (1 - f), the last f, the others 1
// (f = the fraction of the sample position), and the sum is scaled by 1 / (2n - 1)^2.
#pragma once

#include <array>

namespace Shader::Optimization::ShadowFilter {

/// The sun shadow resolve pixel shaders the pass applies to (the game's shader hashes).
constexpr bool IsSoftShadowShader(unsigned long long pgm_hash) {
    return pgm_hash == 0x566b9758ull || pgm_hash == 0x14caf2b6ull;
}

struct Kernel {
    std::array<int, 4> offsets{};
    int n = 0;
    float scale = 0.0f;

    constexpr unsigned Width() const {
        return static_cast<unsigned>(2 * n - 1);
    }
    constexpr unsigned Count() const {
        return static_cast<unsigned>(n * n);
    }
    constexpr bool Has(int x, int y) const {
        bool hx = false;
        bool hy = false;
        for (int i = 0; i < n; ++i) {
            hx = hx || offsets[i] == x;
            hy = hy || offsets[i] == y;
        }
        return hx && hy;
    }
    constexpr unsigned Index(int x, int y) const {
        unsigned ix = 0;
        unsigned iy = 0;
        for (int i = 0; i < n; ++i) {
            ix = offsets[i] == x ? static_cast<unsigned>(i) : ix;
            iy = offsets[i] == y ? static_cast<unsigned>(i) : iy;
        }
        return iy * static_cast<unsigned>(n) + ix;
    }
    /// A texel column (relative to the gather's integer coordinate) -> -1 first texel of the
    /// kernel (weight 1 - f), +1 last texel (weight f), 0 any other (weight 1).
    constexpr int EdgeKind(int column) const {
        return column == offsets[0] - 1 ? -1 : column == offsets[n - 1] ? 1 : 0;
    }
};

/// What the game's shader does: 3 x 3 gathers, 5 x 5 texels, 1/25 (0x3d23d70a).
constexpr Kernel Original() {
    return Kernel{{-2, 0, 2, 0}, 3, 0.04f};
}

/// Cascades 1 and 4 of the same shader: 2 x 2 gathers, 3 x 3 texels, 1/9 (0x3de38e39).
constexpr Kernel OriginalNear() {
    return Kernel{{-1, 1, 0, 0}, 2, 1.0f / 9.0f};
}

/// Softer shadow edges for cascades 1 and 4: the 5 x 5 kernel cascade 0 has in the game.
constexpr Kernel WideNear() {
    return Original();
}

/// Cascades 2 and 3: one gather (2 x 2 texels, no scale constant: the weights sum to 1).
constexpr Kernel OriginalFar() {
    return Kernel{{0, 0, 0, 0}, 1, 1.0f};
}

/// Softer shadow edges for cascades 2 and 3: the 3 x 3 kernel cascades 1 and 4 have in the game.
constexpr Kernel WideFar() {
    return OriginalNear();
}

/// Softer shadow edges: 4 x 4 gathers, 7 x 7 texels, 1/49, centred on the same sample position.
constexpr Kernel Wide() {
    return Kernel{{-3, -1, 1, 3}, 4, 1.0f / 49.0f};
}

} // namespace Shader::Optimization::ShadowFilter
