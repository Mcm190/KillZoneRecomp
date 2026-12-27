// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4): adaptive base frame rate (issue #11, fg_adaptive). With frame generation the game's
// frame rate is the base of everything the player sees: every game frame that arrives late leaves a
// gap that the generated frames cannot fill. A heavy stretch (3,400+ draws a frame) takes the game
// 17-20 ms a frame, so a 60 FPS base keeps missing its slot and the shown frames follow the game's
// wobble. The game waits for its flips, so nothing downstream can even that out without a slower,
// steady slot: this controller lowers the base limit until most frames reach their slot, and raises
// it again when nearly all do.
//
// v3 (claude/14-pacing): the signal is the share of LATE frames (interval over period x late_ratio) in
// the last three seconds, hitches (over period x hitch_ratio: streaming, a stall) left out. Over
// late_hi: lower to safety / median. Under late_lo: raise raise_step FPS, waiting longer after every
// raise that failed. Between: hold. v1 judged the 90th percentile of everything (one stall dragged
// the limit down: 40 vs 59 FPS on the clean 4K rerun); v2's median had a dead band just above what
// the game manages, where the limit did nothing.
//
// It only ever moves the limit below the player's own, never above, and is off unless fg_adaptive is
// on. Pure arithmetic over flip times: no clocks, no globals (tests/test_adaptive_base.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>
#include <vector>

namespace Gow3Adaptive {

struct Config {
    double window_s = 3.0;        // flips of this many seconds back are judged
    double eval_every_s = 1.0;    // one decision a second
    std::size_t min_samples = 30; // fewer flips in the window: no decision
    double late_ratio = 1.03;     // an interval over period x this missed its slot
    double late_hi = 0.30;        // more late frames than this share: the game cannot keep the limit
    double late_lo = 0.10;        // fewer than this: room to try more
    double safety = 0.97;         // new limit = this / median interval
    double hitch_ratio = 2.0;     // intervals over period x this are hitches: left out
    unsigned raise_step = 2;      // FPS gained per raise
    double hold_start_s = 10.0;   // wait after a drop before the first raise
    double hold_max_s = 60.0;     // ... doubled after each failed raise, up to this
    double reset_after_s = 30.0;  // healthy this long at the target: hold back to the start value
    unsigned min_fps = 30;        // never below this (or the target when that is lower)
};

class Controller {
public:
    explicit Controller(Config config = {}) : cfg(config) {}

    /// The limit to use now for the player's `target` game FPS (0: unlimited, left alone).
    /// A new target restarts from it.
    unsigned Apply(unsigned target) {
        if (target != target_) {
            Reset(target);
        }
        return target_ ? std::min(current_, target_) : 0;
    }

    /// A game frame was shown at `now_s` (steady seconds).
    void Flip(double now_s) {
        if (!target_) {
            return;
        }
        if (last_flip_ >= 0.0) {
            intervals_.push_back({now_s, now_s - last_flip_});
        }
        last_flip_ = now_s;
        while (!intervals_.empty() && now_s - intervals_.front().at > cfg.window_s) {
            intervals_.pop_front();
        }
        if (eval_at_ < 0.0) {
            eval_at_ = now_s + cfg.eval_every_s;
        }
        if (now_s >= eval_at_) {
            eval_at_ = now_s + cfg.eval_every_s;
            Evaluate(now_s);
        }
    }

    /// A pause in the game's frames (a loading screen, a menu, a movie): forget the window.
    void Break() {
        intervals_.clear();
        last_flip_ = -1.0;
        eval_at_ = -1.0;
    }

    unsigned Current() const { return current_; }
    unsigned Target() const { return target_; }
    double Hold() const { return hold_; }
    double LateShare() const { return late_share_; } ///< of the last decision (for the log)

private:
    struct Sample {
        double at;
        double dt;
    };

    void Reset(unsigned target) {
        target_ = target;
        current_ = target;
        hold_ = cfg.hold_start_s;
        raise_not_before_ = 0.0;
        healthy_since_ = -1.0;
        raised_ = false;
        late_share_ = 0.0;
        Break();
    }

    void Restart(double now_s) { // judge a new limit by its own frames
        intervals_.clear();
        last_flip_ = now_s;
    }

    void Evaluate(double now_s) {
        if (intervals_.size() < cfg.min_samples) {
            return;
        }
        const double period = 1.0 / double(current_);
        // The frames that count: all but the hitches; when most are over the hitch line, that is the
        // game's rate and they all count.
        std::vector<double> v;
        v.reserve(intervals_.size());
        for (const auto& s : intervals_) {
            if (s.dt <= period * cfg.hitch_ratio) {
                v.push_back(s.dt);
            }
        }
        if (v.size() * 2 < intervals_.size()) {
            v.clear();
            for (const auto& s : intervals_) {
                v.push_back(s.dt);
            }
        }
        std::size_t late = 0;
        for (const double dt : v) {
            late += dt > period * cfg.late_ratio ? 1 : 0;
        }
        late_share_ = double(late) / double(v.size());
        const unsigned floor_fps = std::min(cfg.min_fps, target_);
        if (late_share_ > cfg.late_hi) {
            // The game cannot keep this limit: go to what it manages (at least one FPS down). A raise
            // that failed makes the next one wait twice as long.
            const std::size_t k = v.size() / 2;
            std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
            const unsigned better = unsigned(std::floor(cfg.safety / v[k]));
            const unsigned lowered =
                std::clamp(std::min(better, current_ > 1 ? current_ - 1 : 1u), floor_fps, current_);
            if (lowered < current_) {
                if (raised_) {
                    hold_ = std::min(hold_ * 2.0, cfg.hold_max_s);
                }
                current_ = lowered;
                raised_ = false;
                raise_not_before_ = now_s + hold_;
                healthy_since_ = -1.0;
                Restart(now_s);
            }
            return;
        }
        if (current_ >= target_) {
            if (healthy_since_ < 0.0) {
                healthy_since_ = now_s;
            }
            if (now_s - healthy_since_ >= cfg.reset_after_s) {
                hold_ = cfg.hold_start_s;
            }
            return;
        }
        if (late_share_ < cfg.late_lo && now_s >= raise_not_before_) {
            current_ = std::min(target_, current_ + cfg.raise_step);
            raised_ = true;
            raise_not_before_ = now_s + cfg.eval_every_s;
            Restart(now_s);
        }
    }

    Config cfg;
    unsigned target_ = 0;
    unsigned current_ = 0;
    double hold_ = 10.0;
    double raise_not_before_ = 0.0;
    double healthy_since_ = -1.0;
    double late_share_ = 0.0;
    bool raised_ = false;
    double last_flip_ = -1.0;
    double eval_at_ = -1.0;
    std::deque<Sample> intervals_;
};

} // namespace Gow3Adaptive
