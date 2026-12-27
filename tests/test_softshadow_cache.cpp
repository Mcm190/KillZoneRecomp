// SPDX-License-Identifier: GPL-2.0-or-later
// "Softer shadow edges" and the shader cache (SOFTSHADOW-CACHE-14.md): the setting stays out of
// the cache version, its two shaders' metas carry it, and plain and soft binaries never share a
// permutation index. Header only, no game or Vulkan device.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <set>

#include "shader_recompiler/device_fallbacks.h"
#include "shader_recompiler/recompiler_toggles.h"
#include "video_core/renderer_vulkan/vk_shader_binary_name.h"

namespace {

using Vulkan::ShaderBinaryNames::MetaBinaryVersion;
using Vulkan::ShaderBinaryNames::Parse;
using Vulkan::ShaderBinaryNames::Parsed;

void TestParse() {
    Parsed p{};
    assert(Parse("0x00000000566b9758_2", p) && p.hash == 0x566b9758u && p.index == 2 && !p.soft);
    assert(Parse("0x00000000566b9758_3s", p) && p.hash == 0x566b9758u && p.index == 3 && p.soft);
    assert(Parse("0x0000000014caf2b6_12s", p) && p.hash == 0x14caf2b6u && p.index == 12 && p.soft);
    assert(Parse("0x0000000014caf2b6_0", p) && p.index == 0 && !p.soft);
    for (const char* bad : {"", "_", "0x1", "0x1_", "0x1_s", "_3", "zz_3", "0x1_3x", "0x1_-3",
                            "0x1_ 3", "0x1_3ss", "0x1_s3"}) {
        Parsed q{};
        assert(!Parse(bad, q));
    }
}

// The next free index over a cache that holds both variants (CheckCacheProfile): before the fix
// "_3s" was skipped, so a plain variant compiled with the setting off took index 3 and its meta
// overwrote the soft one's (seen in the Windows repro, SOFTSHADOW-CACHE-14.md).
void TestNextIndex() {
    std::size_t next = 0;
    for (const char* name : {"0x00000000566b9758_2", "0x00000000566b9758_3s"}) {
        Parsed p{};
        assert(Parse(name, p));
        next = next > p.index + 1 ? next : p.index + 1;
    }
    assert(next == 4);
}

void TestVersions() {
    using Shader::ComposeShaderBinaryVersion;
    using Shader::Toggles::ComposeShaderBinarySalt;
    const std::uint32_t soft =
        ComposeShaderBinarySalt(false, false, false, true, false, false, true);
    assert(soft == Shader::Toggles::SoftShadowSalt);
    // The setting off: a meta keeps the cache version (byte-identical to a build without it).
    for (const std::uint32_t base : {8u, 9u, 24u}) {
        for (std::uint32_t t = 0; t < (1u << Shader::Toggles::ShaderBinarySaltBits); ++t) {
            if (t & soft) {
                continue; // the cache version never has the bit now
            }
            for (std::uint32_t f = 0; f < 4; ++f) {
                const std::uint32_t cache = ComposeShaderBinaryVersion(base, t, f);
                assert(MetaBinaryVersion(cache, false) == cache);
                // A soft meta has the version the whole cache had with the setting on before the
                // fix (so a soft meta from those builds stays good), and no cache version is it.
                assert(MetaBinaryVersion(cache, true) == ComposeShaderBinaryVersion(base, t | soft, f));
                assert(MetaBinaryVersion(cache, true) != cache);
            }
        }
    }
    // Every (cache version, variant) pair is distinct, so no meta is taken for the other variant
    // or for another set of switches.
    std::set<std::uint32_t> seen;
    std::size_t count = 0;
    for (const std::uint32_t base : {8u, 24u, 40u, 56u}) {
        for (std::uint32_t t = 0; t < (1u << Shader::Toggles::ShaderBinarySaltBits); ++t) {
            if (t & soft) {
                continue;
            }
            for (std::uint32_t f = 0; f < (1u << Shader::DeviceFallbackSaltBits); ++f) {
                const std::uint32_t cache = ComposeShaderBinaryVersion(base, t, f);
                seen.insert(MetaBinaryVersion(cache, false));
                seen.insert(MetaBinaryVersion(cache, true));
                count += 2;
            }
        }
    }
    assert(seen.size() == count);
    assert(MetaBinaryVersion(8, true) == 4104u);
}

} // namespace

int main() {
    TestParse();
    TestNextIndex();
    TestVersions();
    std::puts("softshadow cache test: all passed");
    return 0;
}
