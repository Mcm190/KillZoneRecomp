// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: the shader cache names and meta versions that keep "Softer shadow edges"
// (GOW3_SOFT_SHADOWS) to its two shaders (SOFTSHADOW-CACHE-14.md). Header only, so
// tests/test_softshadow_cache.cpp checks it without Vulkan.
//
// A binary is "<hash>_<index>", or "<hash>_<index>s" for a soft shadow shader recompiled with the
// setting on (ShaderBinaryName). Its meta, named after HashCombine(hash, index), carries the cache
// version, plus the switch's bit for those soft binaries. So:
//   - the setting off: nothing differs from a build without the setting (same version, names);
//   - the setting on: the two shaders' plain metas no longer match, so they are compiled again at
//     a new index (a few ms, once) and everything else in the cache is used as it is;
//   - both variants' binaries count when the next free index is worked out, so neither takes the
//     other's index (nor overwrites its meta).

#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

#include "shader_recompiler/device_fallbacks.h"
#include "shader_recompiler/recompiler_toggles.h"

namespace Vulkan::ShaderBinaryNames {

/// The binary version the meta of one shader carries: the cache version, plus the soft shadow bit
/// for a soft shadow shader recompiled with the setting on. Never equal to another cache version:
/// the cache version leaves that bit clear.
inline constexpr std::uint32_t MetaBinaryVersion(std::uint32_t cache_version, bool soft_variant) {
    return cache_version +
           (soft_variant ? Shader::ToggleSaltUnit * Shader::Toggles::SoftShadowSalt : 0u);
}

struct Parsed {
    std::uint64_t hash = 0;
    std::uint64_t index = 0;
    bool soft = false;
};

/// The program hash and permutation index of a binary blob name ("{:#018x}_{}" or with an "s").
inline bool Parse(std::string_view name, Parsed& out) {
    const auto split = name.find('_');
    if (split == std::string_view::npos) {
        return false;
    }
    const std::string hash_text{name.substr(0, split)};
    std::string index_text{name.substr(split + 1)};
    out.soft = !index_text.empty() && index_text.back() == 's';
    if (out.soft) {
        index_text.pop_back();
    }
    if (hash_text.empty() || index_text.empty()) {
        return false;
    }
    for (const char c : index_text) {
        if (c < '0' || c > '9') {
            return false;
        }
    }
    char* end = nullptr;
    out.hash = std::strtoull(hash_text.c_str(), &end, 16);
    if (end == hash_text.c_str() || *end) {
        return false;
    }
    out.index = std::strtoull(index_text.c_str(), &end, 10);
    return true;
}

} // namespace Vulkan::ShaderBinaryNames
