// OWL texconv for Linux: the resize and mip filter that texconv.exe gets from Windows (WIC's
// IWICBitmapScaler, WICBitmapInterpolationModeCubic, which DirectXTex uses for -if CUBIC on 8-bit RGBA),
// so a Linux texture pack has the same pixels as the Windows one. WIC is not open source: the
// arithmetic was measured from texconv.exe (may2026, Windows 11) output on 2026-12-26 and matches it
// pixel for pixel on game textures and random images, every mip level, with and without -sepalpha:
//   - Catmull-Rom (a = -0.5), 4 taps, centre-aligned (source x = (x' + 0.5) * in / out - 0.5), edges
//     clamped, weights in 1/16384, horizontal pass then vertical, each truncated and clamped to 0..255;
//   - colour premultiplied by alpha in 8 bits first ((c * a + 127) / 255), unpremultiplied after with
//     (c * floor((255 << 15) / a)) >> 15 (0 where alpha is 0); -sepalpha: colour and alpha on their own;
//   - every mip level is scaled from the top level, not from the level above.
#pragma once

#include "DirectXTex.h"

namespace OwlWicCubic {

// DirectXTex's own filters are used for anything else.
bool Handles(const DirectX::Image& image, DirectX::TEX_FILTER_FLAGS filter);

HRESULT Resize(const DirectX::Image& src, size_t width, size_t height, bool separate_alpha, DirectX::ScratchImage& out);

// levels 0 = the full chain, as GenerateMipMaps.
HRESULT GenerateMipMaps(const DirectX::Image& base, size_t levels, bool separate_alpha, DirectX::ScratchImage& out);

} // namespace OwlWicCubic
