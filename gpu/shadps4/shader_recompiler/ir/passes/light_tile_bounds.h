// SPDX-FileCopyrightText: Copyright 2026 OWL fork
// SPDX-License-Identifier: GPL-2.0-or-later
// Killzone Shadow Fall's tiled light culling above 1080p (the "4K blocks": a hard horizontal cut
// and a dark band on lit walls with a 3840x2160 scene, row 1046/1047 at every camera distance).
//
// Before the deferred lights, the game classifies its lights per 64-pixel screen tile: pixel
// shader ddeea567 rasterizes each light volume into a light-tile mask (R16Uint, one bit per light,
// floor(width / 64) x floor(height / 64) texels: 30x16 at 1080p, 50x28 at 1800p, 60x33 at 2160p)
// and keeps a light in a tile only if the light is in front of the farthest depth of that tile.
// It reads that far depth from a depth-bounds grid (R16G16Float, min in x, max in y) at the
// mask texel's own coordinate. The grid is reduced from the quarter-resolution depth in steps
// whose heights are fixed at 128, 64, 32 and 16 rows, so it always has 16 rows, each one sixteenth
// of the screen. At 1080p mask and grid match row for row. Above 1080p mask row y reads grid row
// y, which lies elsewhere on screen, and from mask row 16 down it reads past the grid's last row
// (zero): every light that needs the depth test is dropped there. At 2160p mask row 16 starts at
// pixel 16 * 2160 / 33 = 1047, the cut. (The deferred light pass reads the mask with tiles of
// 64 x height / rows pixels, constants 24 and 25 of ps f72bb4cb.)
//
// The fix reads the grid rows that cover the mask row's band of the screen: rows r0..r1 of
// FirstBoundsRow / LastBoundsRow, and keeps the larger far depth of the two (a farther bound only
// keeps more lights, never fewer than the game would with an exact grid). When the mask has no
// more rows than the grid (1080p and below) both are y: the result is the game's own.
// See owl-tools/research/LIGHT-TILE-4K-141.md.
#pragma once

#include <cstdint>

namespace Shader::Optimization::LightTile {

/// The light classification pixel shader (the game's shader hash).
inline constexpr std::uint64_t ClassifyShaderHash = 0xddeea567ull;

constexpr bool IsClassifyShader(std::uint64_t pgm_hash) {
    return pgm_hash == ClassifyShaderHash;
}

/// The first depth-bounds row under mask row `y` (mask_rows rows and bounds_rows rows, each
/// partitioning the screen height evenly). y when the mask has no more rows than the grid.
constexpr std::uint32_t FirstBoundsRow(std::uint32_t y, std::uint32_t mask_rows,
                                       std::uint32_t bounds_rows) {
    return mask_rows > bounds_rows ? y * bounds_rows / mask_rows : y;
}

/// The last depth-bounds row under mask row `y`; FirstBoundsRow + 1 at most when the mask has
/// more rows than the grid.
constexpr std::uint32_t LastBoundsRow(std::uint32_t y, std::uint32_t mask_rows,
                                      std::uint32_t bounds_rows) {
    return mask_rows > bounds_rows ? ((y + 1) * bounds_rows - 1) / mask_rows : y;
}

} // namespace Shader::Optimization::LightTile
