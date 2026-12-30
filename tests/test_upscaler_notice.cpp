// SPDX-License-Identifier: GPL-2.0-or-later
// The in-game notice when a chosen upscaler cannot start (video_core/renderer_vulkan/
// upscaler_notice.h): one sentence per kind of reason, in English and Spanish, that names the
// upscaler the game uses instead. No GPU.
#include <cassert>
#include <cstdio>
#include <string>

#include "video_core/renderer_vulkan/upscaler_notice.h"

using Vulkan::UpscalerNotice::Text;

namespace {
bool Has(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}
} // namespace

int main() {
    // The reasons vk_fsr4.cpp gives (Fail).
    const std::string missing = Text(false, "FSR 4",
        "missing fsr4_shaders/fsr4_model_v07_i8_native_2160_pre.spv (run tools/fetch_fsr4_assets.sh)",
        "FSR 3.1");
    assert(Has(missing, "FSR 4 could not start: its files are missing, so the game uses FSR 3.1."));
    assert(Has(missing, "\"FSR 4 files\" > Download")); // the launcher's control (kzsf_launcher.py)
    assert(!Has(missing, "fetch_fsr4_assets")); // no developer tool in front of a player

    const std::string card = Text(false, "FSR 4",
        "the GPU lacks INT8 dot product / compute derivative support", "FSR 3.1");
    assert(card == "This graphics card cannot run FSR 4: the game uses FSR 3.1.");
    assert(Has(Text(false, "FSR 4.1.2", "FSR 4.1.1 needs INT8 dot products and "
                    "VK_VALVE_shader_mixed_float_dot_product", "FSR 3.1"),
               "cannot run FSR 4.1.2"));

    const std::string other = Text(false, "FSR 4", "provider context creation failed (-5)", "FSR 3.1");
    assert(other == "FSR 4 could not start (details in game.log): the game uses FSR 3.1.");

    // Spanish (GOW3_LANGUAGE 3 or 20), the same three kinds.
    assert(Has(Text(true, "FSR 4", "missing x.spv", "FSR 3.1"),
               "FSR 4 no pudo arrancar: faltan sus archivos, así que el juego usa FSR 3.1."));
    assert(Has(Text(true, "FSR 4", "missing x.spv", "FSR 3.1"), "\"Archivos de FSR 4\" > Descargar"));
    assert(Text(true, "FSR 4", "the GPU lacks INT8 dot product", "FSR 3.1") ==
           "Esta tarjeta gráfica no puede usar FSR 4: el juego usa FSR 3.1.");
    assert(Text(true, "FSR 4.1.2", "context refused", "FSR 4") ==
           "FSR 4.1.2 no pudo arrancar (detalles en game.log): el juego usa FSR 4.");
    std::printf("upscaler-notice-test: passed\n");
    return 0;
}
