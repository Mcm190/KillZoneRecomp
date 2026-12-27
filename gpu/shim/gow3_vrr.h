// SPDX-License-Identifier: GPL-2.0-or-later
// gow3 (OWL 1.4, B12): is variable refresh (G-Sync / G-Sync Compatible) active on the primary display?
// Asked of the installed NVIDIA driver (nvapi64.dll in System32, NvAPI_Disp_GetVRRInfo; read-only,
// nothing is shipped or changed). Other vendors and other systems: Unknown. The pacing advice
// (gow3_refresh_advice.h) is only for fixed-refresh presentation, so it stays quiet while VRR is active.
#pragma once

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

namespace Gow3Vrr {

enum class State { Unknown, NotCapable, Capable, Active };

inline const char* Name(State s) {
    switch (s) {
    case State::NotCapable:
        return "VRR not available";
    case State::Capable:
        return "VRR available, not active";
    case State::Active:
        return "VRR active";
    default:
        return "VRR unknown";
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

/// GOW3_VRR=off|capable|active overrides the driver's answer (tests of the advice on a VRR screen).
inline int Override() {
    static const int value = [] {
        const char* env = std::getenv("GOW3_VRR");
        const std::string_view v{env ? env : ""};
        return v == "off" ? int(State::NotCapable) : v == "capable" ? int(State::Capable)
               : v == "active" ? int(State::Active) : -1;
    }();
    return value;
}

/// The last answer (Unknown until the first Refresh has finished).
inline State Cached() {
    const int forced = Override();
    return State(forced >= 0 ? forced : cached_state.load(std::memory_order_relaxed));
}

} // namespace Gow3Vrr
