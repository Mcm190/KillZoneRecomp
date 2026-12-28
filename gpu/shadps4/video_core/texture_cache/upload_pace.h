// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

// gow3 (level-start hitches): paced texture uploads. A level start binds about 800 textures for
// the first time in one frame and copies 1.7-1.9 GB of texels for them; at 20 GB/s (what this
// kind of PC copies on four threads) that alone is 95 ms, and about half of those bytes are top
// mip levels (owl-tools/research/LEVELSTART-14.md 4.6, 4.7).
//
// With GOW3_UPLOAD_PACE_MB set, a frame that has already copied more texture bytes than that
// budget creates further big block-compressed textures without their top one or two mip levels:
// the Low VRAM mode image (Image::host_mip_base), which every path of the texture cache already
// handles. Only the levels it keeps are copied. The frames after it make those textures whole
// again (Runtime::PromoteImage, the call any operation that needs the whole image already
// makes), each within GOW3_UPLOAD_PACE_PROMOTE_MB of texture bytes (default: 16 MB).
// Until then such a texture is one or two levels less sharp.
//
// No Vulkan here (tests/test_upload_pace.cpp).

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>

namespace VideoCore::UploadPace {

/// Smallest level worth putting off: below it the second device image and the second upload of
/// the small levels cost more than the copy that is moved.
inline constexpr std::uint64_t MinLevelBytes = 512 * 1024;
/// Levels a reduced image keeps at least (the Low VRAM rule: base + 4 < levels).
inline constexpr unsigned MinKeptLevels = 4;

/// GOW3_UPLOAD_PACE_MB: texture megabytes a frame copies before new textures are reduced, and
/// what a later frame copies to make them whole. Not set, 0 or not a number: off (0).
inline std::uint64_t BudgetBytes(const char* value) {
    if (!value || !*value) {
        return 0;
    }
    char* end = nullptr;
    const unsigned long long megabytes = std::strtoull(value, &end, 10);
    if (end == value || *end != '\0' || megabytes == 0) {
        return 0;
    }
    return std::clamp<unsigned long long>(megabytes, 16, 4096) << 20;
}

/// GOW3_UPLOAD_PACE_PROMOTE_MB: texture megabytes a later frame may copy in all, its own new
/// textures included, before the tick stops making reduced textures whole in it. A smaller
/// value than the budget spreads them over more, shorter frames. Not set, 0 or not a number:
/// DefaultPromote. Measured at a level start (chapter 5, budget 48 MB): 16 MB adds about 1 ms
/// to each later frame for 2.5 s, 32 MB about 3 ms for 1.2 s, the whole budget of 96 MB made
/// frames of 41-58 ms.
inline constexpr std::uint64_t DefaultPromote = 16ull << 20;
inline std::uint64_t PromoteBytes(const char* value, std::uint64_t budget) {
    if (budget == 0) {
        return 0;
    }
    const std::uint64_t own = BudgetBytes(value);
    return own == 0 ? DefaultPromote : own;
}

/// Ticks in a row without a texture made whole after which the tick makes one whole whatever
/// the frame has copied: frames that keep copying more than the promote budget by themselves
/// must not keep textures reduced for good.
inline constexpr unsigned StarvedTicks = 4;

/// Whether the tick starts making another texture whole. `used`: texture bytes of this frame so
/// far (its own and the tick's); `done`: textures this tick has made whole; `starved`: ticks in
/// a row before this one that made none.
inline bool MayPromote(std::uint64_t promote, std::uint64_t used, unsigned done,
                       unsigned starved) {
    return used < promote || (done == 0 && starved >= StarvedTicks);
}

/// GOW3_UPLOAD_PACE_LEVELS: how many top levels a texture may leave for later, 1 or 2 (2).
inline unsigned MaxLevels(const char* value) {
    return value && value[0] == '1' && value[1] == '\0' ? 1 : 2;
}

/// How many top levels a new texture leaves for later frames (0: none, it is uploaded whole).
/// `frame_bytes`: texture bytes this frame has copied so far; `level_bytes(m)`: guest bytes of
/// level m. The caller has checked that the image is of the kind Low VRAM mode reduces.
template <typename LevelBytes>
unsigned PutOffLevels(std::uint64_t budget, std::uint64_t frame_bytes, std::uint64_t guest_bytes,
                      unsigned levels, unsigned max_levels, LevelBytes&& level_bytes) {
    if (budget == 0 || frame_bytes + guest_bytes <= budget) {
        return 0;
    }
    unsigned base = 0;
    while (base < max_levels && base + MinKeptLevels < levels &&
           std::uint64_t(level_bytes(base)) >= MinLevelBytes) {
        ++base;
    }
    return base;
}

/// Shared between the image constructor (decides), the upload (counts) and the frame tick.
struct State {
    /// Texture bytes copied from guest memory since the last tick.
    std::atomic<std::uint64_t> frame_bytes{0};
    /// Bytes the last tick copied to make textures whole: they are copied during this frame.
    std::atomic<std::uint64_t> tick_bytes{0};
    /// False until the first tick, and while a texture pack or dump reads guest memory at the
    /// first sample (it needs whole images).
    std::atomic<bool> allowed{false};
    /// For the log line of an episode: textures reduced, bytes they left for later, textures
    /// made whole again (by the tick or by an operation that needed the whole image).
    std::atomic<std::uint64_t> reduced{0}, put_off_bytes{0}, promoted{0};
};

inline State& Shared() {
    static State state;
    return state;
}

inline std::uint64_t Budget() {
    static const std::uint64_t budget = BudgetBytes(std::getenv("GOW3_UPLOAD_PACE_MB"));
    return budget;
}

inline std::uint64_t Promote() {
    static const std::uint64_t promote =
        PromoteBytes(std::getenv("GOW3_UPLOAD_PACE_PROMOTE_MB"), Budget());
    return promote;
}

inline unsigned Levels() {
    static const unsigned levels = MaxLevels(std::getenv("GOW3_UPLOAD_PACE_LEVELS"));
    return levels;
}

/// GOW3_UPLOAD_PACE_HOLD: test switch, in frames. For that many frames after the first texture
/// of an episode was reduced the tick makes none whole, so that a picture can show the state
/// with the top levels missing (owl-tools/research/LEVELSTART-14.md 4.9). Not set, 0 or not a
/// number: 0, no hold. At most 3600 (a minute at 60 FPS): a typo must not keep textures
/// reduced for good. An operation that needs the whole image still makes it whole at once.
inline constexpr unsigned MaxHoldFrames = 3600;
inline unsigned HoldFrames(const char* value) {
    if (!value || !*value) {
        return 0;
    }
    char* end = nullptr;
    const unsigned long long frames = std::strtoull(value, &end, 10);
    if (end == value || *end != '\0') {
        return 0;
    }
    return static_cast<unsigned>(std::min<unsigned long long>(frames, MaxHoldFrames));
}

/// Whether the tick of an episode's frame `frame` (1 for its first) still holds everything.
inline bool Held(unsigned hold, unsigned frame) {
    return frame <= hold;
}

inline unsigned Hold() {
    static const unsigned hold = HoldFrames(std::getenv("GOW3_UPLOAD_PACE_HOLD"));
    return hold;
}

/// GOW3_UPLOAD_TAIL=0: a reduced image copies its whole guest range again (as before).
inline bool TailOnly() {
    static const bool enabled = [] {
        const char* value = std::getenv("GOW3_UPLOAD_TAIL");
        return !(value && value[0] == '0');
    }();
    return enabled;
}

} // namespace VideoCore::UploadPace
