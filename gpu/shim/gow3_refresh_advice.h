// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4, backlog B12): refresh-aware pacing advice and the 30 s "Pacing summary" of game.log.
//
// On a fixed-refresh display with VSync (Fifo), a frame rate that sits between the cap and the next
// lower divisor of the refresh rate (87 shown at 120 Hz) is shown unevenly: some frames stay on the
// screen for two refreshes, some for one. A rate that divides the refresh rate (60 at 120 Hz, 72 or
// 48 at 144 Hz) is steady. With G-Sync / VRR active there is no such wait, but with frame generation
// a limit the game does not reach still leaves its frame times free to vary: a limit at the game's
// typical frame is steadier (SteadyLimit). The advisor only SUGGESTS: it never changes the saved
// limit. Pure arithmetic over the summaries, tested by tests/test_refresh_advice.cpp.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace Gow3Refresh {

struct Advice {
    unsigned suggest = 0;  // shown frames per second to ask for
    unsigned divisor = 0;  // refresh / divisor; 0: the steady limit of a VRR screen (SteadyLimit)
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

/// G-Sync / VRR active, frame generation on, and the game well under its limit: the limit its typical
/// (median) frame fits, in steps of 5 game frames a second. Measured on an RTX 4090 at 4K in chapter
/// 2:2 (PACING-14.md): limit out of reach, 1.35 ms shown-spacing stdev; locked at the typical 60,
/// 0.70-0.86 ms for 2-4 % fewer game frames. Nothing without frame generation (not measured), within
/// 5 % of the limit, when the typical rate is under the frame generation floor, when the average is
/// more than 10 % under the suggestion (too many late frames for a lock to help), or when the
/// player's limit is not above the suggestion.
inline std::optional<Advice> SteadyLimit(double avg_shown_fps, unsigned limit_shown, double game_p50_ms,
                                         double per_game) {
    const unsigned k = per_game >= 1.5 ? unsigned(per_game + 0.5) : 1;
    if (k < 2 || !(avg_shown_fps > 0.0) || !(game_p50_ms > 0.0)) {
        return std::nullopt;
    }
    if (limit_shown && avg_shown_fps >= double(limit_shown) * 0.95) {
        return std::nullopt;
    }
    // A typical frame up to 3 % over the slot still counts as fitting it (17.0 ms fits 60).
    const unsigned game = unsigned(1000.0 / game_p50_ms * 1.03 / 5.0) * 5;
    const unsigned suggest = game * k;
    if (game < FrameGenFloor || (limit_shown && suggest >= limit_shown) ||
        avg_shown_fps < double(suggest) * 0.9) {
        return std::nullopt;
    }
    return Advice{suggest, 0, game};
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

/// How the frames reach the screen: a fixed refresh with VSync, G-Sync / VRR, or neither known.
enum class Screen { Other, FixedRefresh, Vrr };

/// Decides when the advice is worth a line: two summaries in a row under the cap, then again every
/// ten summaries (5 minutes) while it holds.
class Advisor {
public:
    std::optional<Advice> Feed(const Summary30::Report& report, unsigned limit_shown, unsigned refresh,
                               Screen screen) {
        if (report.windows < 3) {
            return std::nullopt;
        }
        std::optional<Advice> advice;
        if (screen == Screen::Vrr) {
            advice = SteadyLimit(report.shown_fps, limit_shown, report.game_p50, report.shown_per_game);
        } else {
            advice = NextDivisor(report.shown_fps, limit_shown, refresh, screen == Screen::FixedRefresh);
            if (advice) {
                advice->game = GameRate(advice->suggest, report.shown_per_game);
            }
        }
        if (!advice) {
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
