// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <string>
#include <string_view>

// gow3 (1.4.1): what the player reads in the game when the upscaler they chose cannot start this
// session and the game uses another one. Before, it only went to game.log: a Linux game started
// from a Steam tile had none of FSR 4's model files and showed FSR 3.1 without a word (BuserMachine,
// 2026-12-29). The packages carry the files now; the notice stays for the cases that remain (files
// deleted, a card without INT8 dot products, a driver refusing the context). Pure code, so a test
// can run it without a GPU.
namespace Vulkan::UpscalerNotice {

/// How long the notice stays in the lower right corner.
inline constexpr int Milliseconds = 10000;

/// `chosen` and `used`: the upscalers' names as the menu shows them ("FSR 4", "FSR 3.1").
/// `reason`: the reason the upscaler gave (game.log carries it whole).
inline std::string Text(bool spanish, std::string_view chosen, std::string_view reason,
                        std::string_view used) {
    const std::string a{chosen}, b{used};
    const bool missing = reason.find("missing") != std::string_view::npos;
    const bool card = reason.find("GPU lacks") != std::string_view::npos ||
                      reason.find("needs INT8") != std::string_view::npos;
    if (spanish) {
        if (missing) {
            return a + " no pudo arrancar: faltan sus archivos, así que el juego usa " + b +
                   ". En el launcher de OWL, \"Archivos de FSR 4\" > Descargar los recupera.";
        }
        if (card) {
            return "Esta tarjeta gráfica no puede usar " + a + ": el juego usa " + b + ".";
        }
        return a + " no pudo arrancar (detalles en game.log): el juego usa " + b + ".";
    }
    if (missing) {
        return a + " could not start: its files are missing, so the game uses " + b +
               ". In the OWL launcher, \"FSR 4 files\" > Download puts them back.";
    }
    if (card) {
        return "This graphics card cannot run " + a + ": the game uses " + b + ".";
    }
    return a + " could not start (details in game.log): the game uses " + b + ".";
}

} // namespace Vulkan::UpscalerNotice
