// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string_view>

// gow3 (12-28): the loading screen's line "The first start after an update takes longer (once)."
// was shown on every start, also on the fifth start of the same version, where the shader screen
// only reads the cache (~1 s) and preloads (~6.5 s). It is now shown only while the start is the
// long one: while the shader seed reads the game files, builds shaders or writes pipelines, and in
// the pipeline preload after a seed (vk_presenter.cpp).
namespace Gow3LoadingHint {

/// During the shader seed: `stage` is what it reports now. Reading the cache is what every start
/// does first, so that stage alone does not show the line.
inline bool DuringSeed(const char* stage) {
    return stage != nullptr && std::string_view(stage) != "Reading the shader cache";
}

} // namespace Gow3LoadingHint
