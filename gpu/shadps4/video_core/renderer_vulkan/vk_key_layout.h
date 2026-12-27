// SPDX-License-Identifier: GPL-2.0-or-later
// gow3: which layout the keys of a shader cache were written in.
//
// The cache holds StageSpecialization and GraphicsPipelineKey as raw bytes. Until 2026-12-27 the
// Linux build wrote them in its compilers' own layout (Shader::PsColorBuffer, runtime_info.h); it
// now writes the Windows build's, the one the shipped shader list has. A cache from before holds
// keys no draw matches any more and would still count as seeded, so the list would never be built
// for it: it is rebuilt once. A Linux cache written by a fixed build carries a small marker file;
// one with shaders and no marker is from before. Windows caches only ever had the one layout: no
// marker there and no check (Checked()).
#pragma once

#include <cstdio>
#include <filesystem>
#include <string>

namespace Vulkan::KeyLayout {

/// The layout this build writes: raise it when a build writes another one on purpose.
inline constexpr char Current[] = "2";
inline constexpr char MarkerName[] = "keys.layout";

/// Whether this build tells the layouts of caches apart.
constexpr bool Checked() {
#ifdef _WIN32
    return false;
#else
    return true;
#endif
}

/// True when the cache in `folder` says it was written in this build's layout.
inline bool IsCurrent(const std::filesystem::path& folder) {
    std::string text;
    if (std::FILE* file = std::fopen((folder / MarkerName).string().c_str(), "rb")) {
        char buffer[16];
        text.assign(buffer, std::fread(buffer, 1, sizeof(buffer), file));
        std::fclose(file);
    }
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
        text.pop_back();
    }
    return text == Current;
}

/// Writes the marker of this build's layout into `folder`.
inline bool Mark(const std::filesystem::path& folder) {
    std::FILE* file = std::fopen((folder / MarkerName).string().c_str(), "wb");
    if (!file) {
        return false;
    }
    const bool written = std::fputs(Current, file) >= 0 && std::fputc('\n', file) != EOF;
    return std::fclose(file) == 0 && written;
}

} // namespace Vulkan::KeyLayout
