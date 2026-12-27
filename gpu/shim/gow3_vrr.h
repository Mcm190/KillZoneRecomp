// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4, B12): does the primary display run with variable refresh (G-Sync, FreeSync, VRR: one
// thing to the game, whatever the brand)? Asked of the installed graphics driver where OWL can ask:
// NVIDIA (nvapi64.dll in System32, NvAPI_Disp_GetVRRInfo; read-only, nothing is shipped or changed).
// Other vendors and other systems: Unknown, and the player's own answer (vrr_screen, the launcher's
// "My screen has variable refresh") decides. The answer only picks the pacing HINT
// (gow3_refresh_advice.h); it never changes pacing or a saved setting.
// AMD and Intel are NOT asked from the game (owl-tools research PACING-14.md has the reasons): AMD's
// ADLX is a chain of interface calls into the driver that nobody could run on a Radeon under Windows
// here, with an open report of heap corruption on exactly that call pattern; Intel's library header
// is licensed for Intel platforms only and has no "active for the game" answer.
// AMD's answer can arrive from OUTSIDE: the launcher may ask the Radeon driver in a helper process of
// its own (launcher/kzsf_amdvrr.py, off by default) and pass GOW3_VRR_AMD=enabled|capable|off. That
// answer is the driver's switch for the display, not "active for the game": State::Enabled, worded
// "AMD: enabled (not proven active)".
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

#include "gow3_refresh_advice.h"

namespace Gow3Vrr {

/// Active: the driver says variable refresh is on for the game's display right now (NVIDIA). Enabled:
/// the driver setting is on for the display, and the driver does not say whether it is active for the
/// game (how other vendors answer). Capable: possible, not on. NotCapable: the screen cannot.
enum class State { Unknown, NotCapable, Capable, Active, Enabled };

inline const char* Name(State s) {
    switch (s) {
    case State::NotCapable:
        return "VRR not available";
    case State::Capable:
        return "VRR available, not active";
    case State::Active:
        return "VRR active";
    case State::Enabled:
        return "AMD: enabled (not proven active)";
    default:
        return "VRR unknown";
    }
}

/// What the answer means for the choice of pacing hint.
inline Gow3Refresh::Detected ToDetected(State s) {
    switch (s) {
    case State::Active:
    case State::Enabled:
        return Gow3Refresh::Detected::Variable;
    case State::Capable:
    case State::NotCapable:
        return Gow3Refresh::Detected::Fixed;
    default:
        return Gow3Refresh::Detected::Unknown;
    }
}

/// NV_GET_VRR_INFO flags: bit 0 VRR enabled for the display now, bit 1 VRR possible.
inline State FromNvFlags(std::uint32_t flags) {
    return (flags & 1u) ? State::Active : (flags & 2u) ? State::Capable : State::NotCapable;
}

/// The primary display's state now. Takes 7-18 ms (measured, RTX 4090): not for the present thread, see
/// Refresh / Cached. Never throws.
inline State Query() {
#ifdef _WIN32
    struct VrrInfo {
        std::uint32_t version, flags, reserved[4];
    };
    using QueryFn = void* (*)(std::uint32_t);
    static const QueryFn query = []() -> QueryFn {
        const HMODULE lib = LoadLibraryExA("nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!lib) {
            return nullptr;
        }
        const auto q = reinterpret_cast<QueryFn>(
            reinterpret_cast<void*>(GetProcAddress(lib, "nvapi_QueryInterface")));
        if (!q) {
            return nullptr;
        }
        const auto init = reinterpret_cast<int (*)()>(q(0x0150E828u)); // NvAPI_Initialize
        return init && init() == 0 ? q : nullptr;
    }();
    if (!query) {
        return State::Unknown;
    }
    static const auto id_by_name = reinterpret_cast<int (*)(const char*, std::uint32_t*)>(
        query(0xAE457190u)); // NvAPI_DISP_GetDisplayIdByDisplayName
    static const auto vrr_info =
        reinterpret_cast<int (*)(std::uint32_t, VrrInfo*)>(query(0xDF8FDA57u)); // NvAPI_Disp_GetVRRInfo
    if (!id_by_name || !vrr_info) {
        return State::Unknown;
    }
    DISPLAY_DEVICEA device{};
    device.cb = sizeof(device);
    for (DWORD i = 0; EnumDisplayDevicesA(nullptr, i, &device, 0); ++i) {
        if (!(device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)) {
            continue;
        }
        std::uint32_t id = 0;
        if (id_by_name(device.DeviceName, &id) != 0) {
            return State::Unknown;
        }
        VrrInfo info{};
        info.version = std::uint32_t(sizeof(VrrInfo)) | (1u << 16);
        return vrr_info(id, &info) == 0 ? FromNvFlags(info.flags) : State::Unknown;
    }
#endif
    return State::Unknown;
}

inline std::atomic<int> cached_state{int(State::Unknown)};
inline std::atomic<bool> refreshing{false};

/// Asks again on a short-lived thread; Cached() has the answer a moment later.
inline void Refresh() {
    if (refreshing.exchange(true)) {
        return;
    }
    std::thread([] {
        cached_state.store(int(Query()), std::memory_order_relaxed);
        refreshing.store(false);
    }).detach();
}

/// What the launcher's AMD helper process said (GOW3_VRR_AMD): enabled, capable or off; anything else
/// is no answer.
inline State FromAmdText(std::string_view text) {
    return text == "enabled" ? State::Enabled : text == "capable" ? State::Capable
           : text == "off" ? State::NotCapable : State::Unknown;
}

inline State AmdAnswer() {
    static const State value = [] {
        const char* env = std::getenv("GOW3_VRR_AMD");
        return FromAmdText(env ? env : "");
    }();
    return value;
}

/// The answer to use: the NVIDIA driver's own when it gave one, otherwise the AMD helper's.
inline State Choose(State driver, State amd) {
    return driver != State::Unknown ? driver : amd;
}

/// GOW3_VRR=off|capable|active|enabled|unknown stands in for the driver's answer (tests of the advice).
inline int Override() {
    static const int value = [] {
        const char* env = std::getenv("GOW3_VRR");
        const std::string_view v{env ? env : ""};
        return v == "off" ? int(State::NotCapable) : v == "capable" ? int(State::Capable)
               : v == "active" ? int(State::Active) : v == "enabled" ? int(State::Enabled)
               : v == "unknown" ? int(State::Unknown) : -1;
    }();
    return value;
}

/// The last answer (Unknown until the first Refresh has finished).
inline State Cached() {
    const int forced = Override();
    return forced >= 0 ? State(forced)
                       : Choose(State(cached_state.load(std::memory_order_relaxed)), AmdAnswer());
}

} // namespace Gow3Vrr
