// SPDX-License-Identifier: GPL-2.0-or-later
// The loading screen's "first start after an update" line (gow3_loading_hint.h): not on a start that
// only reads the shader cache, yes while the seed builds; after the seed vk_presenter.cpp passes
// `seeded` (the seed built something this start).

#include <cassert>
#include <cstdio>

#include "gow3_loading_hint.h"

int main() {
    using Gow3LoadingHint::DuringSeed;
    assert(!DuringSeed(nullptr));                     // before the first count
    assert(!DuringSeed("Reading the shader cache")); // every start does this first (K3: ~1 s)
    // The stages vk_warmup.cpp reports when it seeds:
    assert(DuringSeed("Reading the game files"));
    assert(DuringSeed("Building shaders"));
    assert(DuringSeed("Writing pipelines"));
    std::puts("loading-hint-test: ok");
    return 0;
}
