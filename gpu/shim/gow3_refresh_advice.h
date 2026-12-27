// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4, backlog B12): refresh-aware pacing advice and the 30 s "Pacing summary" of game.log.
//
// On a fixed-refresh display with VSync (Fifo), a frame rate that sits between the cap and the next
// lower divisor of the refresh rate (87 shown at 120 Hz) is shown unevenly: some frames stay on the
// screen for two refreshes, some for one. A rate that divides the refresh rate (60 at 120 Hz, 72 or
// 48 at 144 Hz) is steady. With G-Sync / VRR active there is no such wait, but with frame generation
// a limit the game does not reach still leaves its frame times free to vary: a limit at the game's
// typical frame is steadier (SteadyLimit). Which of the two hints applies depends on the screen:
// what the graphics driver says where OWL can ask it, or the player's own answer (the launcher's
// "My screen has variable refresh" setting, vrr_screen), which wins for every vendor (ScreenFor).
// When neither is known, both hints are given, each with its condition. The advisor only SUGGESTS:
// it never changes the saved limit or the pacing. Pure arithmetic over the summaries, tested by
// tests/test_refresh_advice.cpp.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

namespace Gow3Refresh {

struct Advice {
    unsigned suggest = 0;  // shown frames per second to ask for
    unsigned divisor = 0;  // refresh / divisor; 0 for the steady limit of a VRR screen (SteadyLimit)
    unsigned game = 0;     // the game's own rate at that limit with frame generation (0: no frame generation)
};

/// Frame generation needs a game rate of at least this to answer well (kzsf_fps.FG_FLOOR).
inline constexpr unsigned FrameGenFloor = 40;

/// The game's own frame rate when `shown` frames are asked for and `per_game` are shown per game frame.
inline unsigned GameRate(unsigned shown, double per_game) {
    const unsigned k = per_game >= 1.5 ? unsigned(per_game + 0.5) : 1;
    return k > 1 ? shown / k : 0;
}

/// The largest refresh/k (k = 1..8) the measured rate reaches, at least 30; nothing when the rate
/// is within 5 % of the cap (target) already, or the player's limit is not above the suggestion.
inline std::optional<Advice> NextDivisor(double avg_shown_fps, unsigned limit_shown, unsigned refresh,
                                         bool fifo) {
    if (!fifo || refresh < 48 || !(avg_shown_fps > 0.0)) {
        return std::nullopt;
    }
    const double target = limit_shown ? std::min<double>(limit_shown, refresh) : double(refresh);
    if (avg_shown_fps >= target * 0.95) {
        return std::nullopt;
    }
    for (unsigned k = 1; k <= 8; ++k) {
        const unsigned f = refresh / k;
        if (f < 30) {
            break;
        }
        if (double(f) <= avg_shown_fps * 0.98) {
            if (limit_shown && limit_shown <= f) {
                return std::nullopt; // the player's limit is already that low or lower
            }
            return Advice{f, k};
        }
    }
    return std::nullopt;
}

/// A variable-refresh screen (G-Sync, FreeSync, VRR), frame generation on, and the game well under
/// its limit: the limit the game holds, in steps of 5 game frames a second: what its typical (median)
/// frame fits, and not above what it averages. Measured on an RTX 4090 at 4K in chapter 2:2
/// (PACING-14.md, back to back): limit out of reach 1.19-1.35 ms shown-spacing stdev at 59.7-63.0 game
/// FPS; locked at 60, 0.66-0.68 ms at 58.6-59.0. Nothing without frame generation (not measured),
/// within 5 % of the limit, when the result is under the frame generation floor, or when the average
/// is more than 10 % under the typical rate (many late frames: not measured).
inline std::optional<Advice> SteadyLimit(double avg_shown_fps, unsigned limit_shown, double game_p50_ms,
                                         double per_game) {
    const unsigned k = per_game >= 1.5 ? unsigned(per_game + 0.5) : 1;
    if (k < 2 || !(avg_shown_fps > 0.0) || !(game_p50_ms > 0.0)) {
        return std::nullopt;
    }
    if (limit_shown && avg_shown_fps >= double(limit_shown) * 0.95) {
        return std::nullopt;
    }
    const double typical = 1000.0 / game_p50_ms;
    const double average = avg_shown_fps / double(k);
    if (average < typical * 0.9) {
        return std::nullopt;
    }
    // A typical frame up to 3 % over the slot still fits it (17.0 ms fits 60); the average may sit
    // 1 % under the limit it holds (119.3 shown holds 120).
    const unsigned game = unsigned(std::min(typical * 1.03, average * 1.01) / 5.0) * 5;
    if (game < FrameGenFloor) {
        return std::nullopt;
    }
    return Advice{game * k, 0, game};
}

/// Aggregates the 5 s windows of the "Pacing:" lines into a 30 s summary.
class Summary30 {
public:
    struct Report {
        double game_p50 = 0, game_p99 = 0;   // ms between game frames (p99: the worst 5 s window)
        double shown_p50 = 0, shown_p99 = 0; // ms between shown frames
        double shown_per_game = 0, game_fps = 0, shown_fps = 0;
        std::size_t windows = 0;
    };

    /// One 5 s window: counts and ms statistics of the flips (game frames) and presents (shown frames).
    void Add(std::size_t game_count, double game_mean, double game_p50, double game_p99,
             std::size_t shown_count, double shown_mean, double shown_p50, double shown_p99,
             bool counts) {
        if (!counts || game_count < 10 || shown_count < 10) {
            return;
        }
        ++r.windows;
        gc += double(game_count);
        sc += double(shown_count);
        gsum += game_mean * double(game_count);
        ssum += shown_mean * double(shown_count);
        g50 += game_p50 * double(game_count);
        s50 += shown_p50 * double(shown_count);
        r.game_p99 = std::max(r.game_p99, game_p99);
        r.shown_p99 = std::max(r.shown_p99, shown_p99);
    }

    /// The summary of the windows added so far, and a fresh start; windows == 0 when none counted.
    Report Take() {
        Report out = r;
        if (r.windows) {
            out.game_p50 = g50 / gc;
            out.shown_p50 = s50 / sc;
            out.game_fps = 1000.0 / (gsum / gc);
            out.shown_fps = 1000.0 / (ssum / sc);
            out.shown_per_game = sc / gc;
        }
        *this = Summary30{};
        return out;
    }

private:
    Report r;
    double gc = 0, sc = 0, gsum = 0, ssum = 0, g50 = 0, s50 = 0;
};

/// How the frames reach the screen, for the choice of hint: a fixed refresh with VSync; a variable
/// refresh (G-Sync, FreeSync, VRR: one thing to the game, whatever the brand); Unknown: VSync, and
/// nobody could say which of the two; Other: no refresh to wait for and no VRR known (no hint).
enum class Screen { Other, FixedRefresh, Vrr, Unknown };

/// What the graphics driver said about the screen, where OWL can ask it (gow3_vrr.h).
enum class Detected { Unknown, Fixed, Variable };

/// The player's own answer: the launcher's "My screen has variable refresh" (vrr_screen).
enum class Choice : int { Auto = 0, Yes = 1, No = 2 };

/// The player's Yes / No wins over the driver's answer, for every vendor; Auto follows the driver.
/// `fifo`: the frames wait for the refresh (VSync).
inline Screen ScreenFor(Detected detected, Choice choice, bool fifo) {
    const Screen fixed = fifo ? Screen::FixedRefresh : Screen::Other;
    if (choice == Choice::Yes) {
        return Screen::Vrr;
    }
    if (choice == Choice::No) {
        return fixed;
    }
    return detected == Detected::Variable ? Screen::Vrr
           : detected == Detected::Fixed  ? fixed
           : fifo                         ? Screen::Unknown
                                          : Screen::Other;
}

/// The hints of one summary: `fixed` (the refresh divisor) for a fixed-refresh screen, `steady` for a
/// variable-refresh one; a screen of unknown kind gets both, each with its condition in the wording.
/// suggest == 0: that hint does not apply.
struct Hint {
    Advice fixed, steady;
    bool Any() const {
        return fixed.suggest != 0 || steady.suggest != 0;
    }
};

inline Hint HintFor(const Summary30::Report& report, unsigned limit_shown, unsigned refresh, Screen screen) {
    Hint hint;
    if (screen == Screen::Vrr || screen == Screen::Unknown) {
        if (const auto steady =
                SteadyLimit(report.shown_fps, limit_shown, report.game_p50, report.shown_per_game)) {
            hint.steady = *steady;
        }
    }
    if (screen == Screen::FixedRefresh || screen == Screen::Unknown) {
        if (const auto divisor = NextDivisor(report.shown_fps, limit_shown, refresh, true)) {
            hint.fixed = *divisor;
            hint.fixed.game = GameRate(divisor->suggest, report.shown_per_game);
        }
    }
    return hint;
}

/// The end of the "Pacing summary" line: which kind of screen the hints are for, and who said so.
inline const char* ScreenText(Screen screen, Choice choice, Detected detected) {
    if (choice == Choice::Yes) {
        return "hints for a variable-refresh screen (overridden: vrr_screen=yes)";
    }
    if (choice == Choice::No) {
        return screen == Screen::Other ? "no pacing hint without VSync (overridden: vrr_screen=no)"
                                       : "hints for a fixed-refresh screen (overridden: vrr_screen=no)";
    }
    switch (screen) {
    case Screen::Vrr:
        return "hints for a variable-refresh screen (detected)";
    case Screen::FixedRefresh:
        return "hints for a fixed-refresh screen (detected)";
    case Screen::Unknown:
        return "hints for either kind of screen (not detected: vrr_screen=yes or no settles it)";
    default:
        return detected == Detected::Unknown ? "no pacing hint without VSync (screen not detected)"
                                             : "no pacing hint without VSync (detected)";
    }
}

/// The "Pacing advice:" line of game.log, one plain sentence and the numbers in brackets for the
/// launcher (kzsf_fps.ADVICE_LINE): suggest / game are the fixed-refresh hint, steady / steady_game the
/// variable-refresh one, vrr 0 fixed refresh, 1 fixed refresh on a screen that can do VRR (not active
/// for the game), 2 variable refresh, 3 unknown (both hints, each with its condition).
/// `capable`: the driver said the screen can do VRR that is not active for the game.
inline std::string AdviceLine(const Hint& hint, Screen screen, double avg_shown_fps, unsigned limit_shown,
                              unsigned refresh, bool capable) {
    char under[64], fixed[320] = "", out[1100];
    if (limit_shown) {
        std::snprintf(under, sizeof(under), "the limit of %u", limit_shown);
    } else {
        std::snprintf(under, sizeof(under), "the screen's %u Hz", refresh);
    }
    if (hint.fixed.suggest) {
        char game[160] = "";
        if (hint.fixed.game) {
            std::snprintf(game, sizeof(game), ", the game itself at %u%s", hint.fixed.game,
                          hint.fixed.game < FrameGenFloor
                              ? ": low for frame generation, so frame generation off at that limit "
                                "answers faster"
                              : "");
        }
        std::snprintf(fixed, sizeof(fixed), "a limit of %u shown frames (refresh / %u%s) would be steadier",
                      hint.fixed.suggest, hint.fixed.divisor, game);
    }
    const unsigned steady = screen == Screen::Vrr || screen == Screen::Unknown ? hint.steady.suggest : 0;
    const int vrr = screen == Screen::Vrr ? 2 : screen == Screen::Unknown ? 3 : capable ? 1 : 0;
    char tail[200];
    std::snprintf(tail, sizeof(tail), "The saved limit is unchanged. [avg=%.0f limit=%u hz=%u suggest=%u "
                                      "game=%u vrr=%d steady=%u steady_game=%u]",
                  avg_shown_fps, limit_shown, refresh, hint.fixed.suggest, hint.fixed.game, vrr, steady,
                  steady ? hint.steady.game : 0);
    static const char* const ask = "OWL cannot ask this graphics driver which screen it is: the launcher's "
                                   "\"My screen has variable refresh\" setting says it.";
    if (screen == Screen::Vrr) {
        std::snprintf(out, sizeof(out),
                      "Pacing advice: the game reaches about %.0f of the shown frames a second that %s "
                      "allows, so its frame times vary; a steady limit around %u shown frames (the game "
                      "itself at %u) is what it holds, and would be steadier. %s",
                      avg_shown_fps, under, steady, hint.steady.game, tail);
    } else if (screen == Screen::Unknown && steady && hint.fixed.suggest) {
        std::snprintf(out, sizeof(out),
                      "Pacing advice: the game shows about %.0f frames a second, under %s. If your screen "
                      "uses FreeSync or G-Sync, a steady limit around %u shown frames (the game itself at "
                      "%u) works best; on a fixed-refresh screen with VSync, %s. %s %s",
                      avg_shown_fps, under, steady, hint.steady.game, fixed, ask, tail);
    } else if (screen == Screen::Unknown && steady) {
        std::snprintf(out, sizeof(out),
                      "Pacing advice: the game shows about %.0f frames a second, under %s. If your screen "
                      "uses FreeSync or G-Sync, a steady limit around %u shown frames (the game itself at "
                      "%u) works best. %s %s",
                      avg_shown_fps, under, steady, hint.steady.game, ask, tail);
    } else if (screen == Screen::Unknown) {
        std::snprintf(out, sizeof(out),
                      "Pacing advice: the game shows about %.0f frames a second, under %s. On a "
                      "fixed-refresh screen with VSync, %s; if your screen uses FreeSync or G-Sync, this "
                      "does not apply. %s %s",
                      avg_shown_fps, under, fixed, ask, tail);
    } else {
        std::snprintf(out, sizeof(out),
                      "Pacing advice: the game shows about %.0f frames a second under %s on this %u Hz "
                      "screen with VSync, so frames wait for the next refresh unevenly; %s%s. %s",
                      avg_shown_fps, under, refresh, fixed,
                      capable ? "; this screen can do G-Sync / VRR, which is not active for the game" : "",
                      tail);
    }
    return out;
}

/// Decides when the advice is worth a line: two summaries in a row under the cap, then again every
/// ten summaries (5 minutes) while it holds.
class Advisor {
public:
    std::optional<Hint> Feed(const Summary30::Report& report, unsigned limit_shown, unsigned refresh,
                             Screen screen) {
        if (report.windows < 3) {
            return std::nullopt;
        }
        const Hint advice = HintFor(report, limit_shown, refresh, screen);
        if (!advice.Any()) {
            low = since = 0;
            return std::nullopt;
        }
        ++low;
        if (low >= 2 && since == 0) {
            since = 1;
            return advice;
        }
        if (since && ++since > 10) {
            since = 1;
            return advice;
        }
        return std::nullopt;
    }

private:
    unsigned low = 0, since = 0;
};

} // namespace Gow3Refresh
