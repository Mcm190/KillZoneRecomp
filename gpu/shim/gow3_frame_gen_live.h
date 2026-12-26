// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// gow3: whether frame generation really makes frames, and how many frames are shown per game frame.
// The FPS limit counts shown frames (driver.cpp PresentThread): the game runs at limit / shown. A
// frame generation that is on but makes nothing (no memory for the generated images, the game's own
// HDR picture) used to keep dividing the limit: half the FPS and nothing generated (audit D).
// No Vulkan here (tests/test_frame_gen_live.cpp).

#include <algorithm>
#include <array>

namespace Gow3FrameGen {

/// Presented frames in a row without a generated frame before frame generation counts as idle
/// (about 1 s at 60 FPS: one failed frame, a camera cut or a menu blip does not move the limit).
inline constexpr unsigned EmptyFramesIdle = 60;

/// Frames in a row with a generated frame before idle frame generation counts as live again.
inline constexpr unsigned GeneratedFramesLive = 30;

/// GOW3_FG_REARM=K (1..30, default 0 = off): a gentler way back from idle for a generator that makes
/// only some frames (issue #11: 1.29 shown per game frame at a 28% generation rate never got 30 in a
/// row): live again as soon as K frames were generated within the last 4 * K presented frames.
inline constexpr unsigned MaxRearm = 30;

/// Fed once per presented frame while frame generation is on (the presenter thread). Live at the
/// start; steady frame generation never leaves it.
class Liveness {
public:
    Liveness() = default;
    /// gentle: 0 = the 1.3 rule (GeneratedFramesLive in a row); K = K within the last 4 * K frames.
    explicit Liveness(unsigned gentle) : gentle(std::min(gentle, MaxRearm)) {}

    /// generated: frames made for this one; paused: a planned pause (the game above ~165 FPS),
    /// which is not a failure. Returns whether frame generation counts as making frames.
    bool Update(unsigned generated, bool paused) {
        if (live) {
            if (gentle) {
                window = {};
                pos = filled = 0;
            }
            if (generated || paused) {
                empty = 0;
            } else if (++empty >= EmptyFramesIdle) {
                live = false;
                made = 0;
                window = {};
                pos = filled = 0;
            }
        } else if (gentle) {
            if (!paused) {
                window[pos] = generated ? 1 : 0;
                pos = (pos + 1) % window.size();
                if (filled < window.size()) {
                    ++filled;
                }
                unsigned count = 0;
                const unsigned span = std::min(4 * gentle, filled);
                for (unsigned i = 0; i < span; ++i) {
                    count += window[(pos + window.size() - 1 - i) % window.size()];
                }
                if (count >= gentle) {
                    live = true;
                    empty = 0;
                }
            }
        } else if (generated) {
            if (++made >= GeneratedFramesLive) {
                live = true;
                empty = 0;
            }
        } else if (!paused) {
            made = 0;
        }
        // Idle, a pause is no sign of frames: going idle lifts the FPS limit, Unlimited lets the
        // game run above 165 FPS, that pauses frame generation; counted as live, the limit came
        // back, the game slowed and made nothing again (idle / live every 60 frames in menus).
        return live;
    }
    unsigned Gentle() const {
        return gentle;
    }
    bool Live() const {
        return live;
    }

private:
    bool live = true;
    unsigned empty = 0; // frames in a row without a generated frame (while live)
    unsigned made = 0;  // frames in a row with one (while idle)
    unsigned gentle = 0;
    std::array<unsigned char, 4 * MaxRearm> window{}; // generated or not, the last presented frames (idle, gentle)
    unsigned pos = 0;
    unsigned filled = 0;
};

/// Frames shown per game frame. on: frame generation chosen; live: Liveness::Live(); dlss: DLSS
/// Frame Generation (multiplier 2..dlss_max), else FSR 3.1 (2).
inline unsigned ShownPerGameFrame(bool on, bool live, bool dlss, int multiplier, int dlss_max) {
    if (!on || !live) {
        return 1;
    }
    return dlss ? unsigned(std::clamp(multiplier, 2, std::max(2, dlss_max))) : 2;
}

} // namespace Gow3FrameGen
