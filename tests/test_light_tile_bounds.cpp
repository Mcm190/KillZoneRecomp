// SPDX-License-Identifier: GPL-2.0-or-later
// The light classification fix above 1080p (gpu/shadps4/shader_recompiler/ir/passes/
// light_tile_bounds.h): the depth-bounds rows read for each light-tile mask row cover the mask
// row's band of the screen, the game's own row is kept at 1080p and below, and the fixed shader's
// meta never matches a cache version. Header only, no game or Vulkan device.
#include <cassert>
#include <cstdint>
#include <cstdio>

#include "shader_recompiler/device_fallbacks.h"
#include "shader_recompiler/ir/passes/light_tile_bounds.h"
#include "shader_recompiler/recompiler_toggles.h"
#include "video_core/renderer_vulkan/vk_shader_binary_name.h"

namespace {

using Shader::Optimization::LightTile::FirstBoundsRow;
using Shader::Optimization::LightTile::IsClassifyShader;
using Shader::Optimization::LightTile::LastBoundsRow;

constexpr std::uint32_t BoundsRows = 16; // the game's fixed depth-bounds grid

/// Mask row y covers [y, y + 1) * H / mask; bounds row r covers [r, r + 1) * H / 16. In units of
/// H / (mask * 16): mask row y = [16y, 16y + 16), bounds row r = [r * mask, r * mask + mask).
void TestCoverage(std::uint32_t mask_rows) {
    for (std::uint32_t y = 0; y < mask_rows; ++y) {
        const std::uint32_t first = FirstBoundsRow(y, mask_rows, BoundsRows);
        const std::uint32_t last = LastBoundsRow(y, mask_rows, BoundsRows);
        assert(first <= last && last < BoundsRows);
        if (mask_rows > BoundsRows) {
            assert(last - first <= 1); // two loads are enough
            // The rows read cover the mask row: first starts at or above it, last ends at or below.
            assert(first * mask_rows <= 16 * y);
            assert((last + 1) * mask_rows >= 16 * y + 16);
            // And no row more than needed.
            assert((first + 1) * mask_rows > 16 * y);
            assert(last * mask_rows < 16 * y + 16);
        } else {
            assert(first == y && last == y); // the game's own row
        }
    }
}

} // namespace

int main() {
    assert(IsClassifyShader(0xddeea567ull) && !IsClassifyShader(0xf72bb4cbull));
    // floor(height / 64) rows: 720p 11, 1080p 16, 1440p 22, 1800p 28, 2160p 33, 2880p 45.
    for (const std::uint32_t height : {720u, 1080u, 1440u, 1600u, 1800u, 2048u, 2160u, 2880u}) {
        TestCoverage(height / 64);
    }
    // 2160p: mask row 16 (pixel 1047, the cut) reads grid rows 7 and 8 instead of row 16 (none).
    assert(FirstBoundsRow(16, 33, 16) == 7 && LastBoundsRow(16, 33, 16) == 8);
    assert(FirstBoundsRow(32, 33, 16) == 15 && LastBoundsRow(32, 33, 16) == 15);

    // The fixed shader's meta: a version no cache version has, and not the soft shadows' one.
    using Vulkan::ShaderBinaryNames::LightTileMetaSalt;
    using Vulkan::ShaderBinaryNames::MetaBinaryVersion;
    for (std::uint32_t base = 0; base < 64; ++base) {
        for (std::uint32_t t = 0; t < (1u << Shader::Toggles::ShaderBinarySaltBits); ++t) {
            for (std::uint32_t f = 0; f < (1u << Shader::DeviceFallbackSaltBits); f += 97) {
                const std::uint32_t cache = Shader::ComposeShaderBinaryVersion(base, t, f);
                assert((cache & LightTileMetaSalt) == 0);
                assert(MetaBinaryVersion(cache, false) == cache);
                assert(MetaBinaryVersion(cache, false, true) != cache);
                assert(MetaBinaryVersion(cache, false, true) != MetaBinaryVersion(cache, true));
            }
        }
    }
    std::printf("light-tile-bounds-test: OK\n");
    return 0;
}
