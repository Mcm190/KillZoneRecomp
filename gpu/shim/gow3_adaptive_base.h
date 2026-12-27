// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4): adaptive base frame rate (issue #11, fg_adaptive). With frame generation the game's
// frame rate is the base of everything the player sees: every game frame that arrives late leaves a
// gap that the generated frames cannot fill. A heavy stretch (3,400+ draws a frame) takes the game
// 17-20 ms a frame, so a 60 FPS base keeps missing its slot and the shown frames bunch up. This
// controller lowers the base limit to what the game really manages (97 % of it, from the median
// of the last three seconds, hitches ignored) and raises it again two FPS a second, waiting longer after
// every raise that failed. It only ever moves the limit below the player's own, never above, and is
// off unless fg_adaptive is on. Pure arithmetic over flip times: no clocks, no globals (tested by
// tests/test_adaptive_base.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>
#include <vector>

namespace Gow3Adaptive {

struct Config {
    double window_s = 3.0;        // flips of this many seconds back are judged
    double eval_every_s = 1.0;    // one decision a second: at most one FPS up, any amount down
    std::size_t min_samples = 30; // fewer flips in the window: no decision
    double miss_ratio = 1.04;     // median above period x this: the game cannot keep the limit
    double healthy_ratio = 1.02;  // median at or under period x this: room to try more
    double safety = 0.97;         // new limit = this / median
    double hitch_ratio = 2.0;     // intervals over period x this are hitches (streaming, a stall): ignored
    unsigned raise_step = 2;      // FPS gained per raise (v2: 2 a second; v1 was 1 every 3 s)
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
        Break();
    }

    /// Median of the window without hitches (v2: v1 used the 90th percentile of everything, so one
    /// stall of a streaming scene dragged the limit down, issue #11 clean 4K rerun: 40 vs 59 FPS).
    double Median(double period) const {
        std::vector<double> v;
        v.reserve(intervals_.size());
        for (const auto& s : intervals_) {
            if (s.dt <= period * cfg.hitch_ratio) {
                v.push_back(s.dt);
            }
        }
        if (v.size() * 2 < intervals_.size()) {
            // Most frames are over twice the period: that is the game's rate, not hitches.
            v.clear();
            for (const auto& s : intervals_) {
                v.push_back(s.dt);
            }
        }
        const std::size_t k = v.size() / 2;
        std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
        return v[k];
    }

    void Evaluate(double now_s) {
        if (intervals_.size() < cfg.min_samples) {
            return;
        }
        const double period = 1.0 / double(current_);
        const double med = Median(period);
        if (med <= 0.0) {
            return;
        }
        const unsigned floor_fps = std::min(cfg.min_fps, target_);
        if (med > period * cfg.miss_ratio) {
            // The game cannot keep this limit: go to what it manages. A raise that failed makes the
            // next one wait twice as long.
            const unsigned better = unsigned(std::floor(cfg.safety / med));
            const unsigned lowered = std::clamp(better, floor_fps, current_);
            if (lowered < current_) {
                if (raised_) {
                    hold_ = std::min(hold_ * 2.0, cfg.hold_max_s);
                }
                current_ = lowered;
                raised_ = false;
                raise_not_before_ = now_s + hold_;
                healthy_since_ = -1.0;
                intervals_.clear(); // judge the new limit by its own frames
                last_flip_ = now_s;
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
        if (med <= period * cfg.healthy_ratio && now_s >= raise_not_before_) {
            current_ = std::min(target_, current_ + cfg.raise_step);
            raised_ = true;
            raise_not_before_ = now_s + cfg.eval_every_s;
            intervals_.clear();
            last_flip_ = now_s;
        }
    }

    Config cfg;
    unsigned target_ = 0;
    unsigned current_ = 0;
    double hold_ = 10.0;
    double raise_not_before_ = 0.0;
    double healthy_since_ = -1.0;
    bool raised_ = false;
    double last_flip_ = -1.0;
    double eval_at_ = -1.0;
    std::deque<Sample> intervals_;
};

} // namespace Gow3Adaptive
