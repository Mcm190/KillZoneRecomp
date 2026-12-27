// SPDX-License-Identifier: GPL-2.0-or-later
// OWL, DualSense: the one row of the in-game OWL tab (Controller and DualSense page, under
// "DUALSENSE") that says what OWL drives on a DualSense and the one thing to know: these features
// need Steam Input off for the game. With Steam Input on, Steam hands the game a normal Xbox pad,
// so the game cannot tell a DualSense is there; that is why the row is always shown and not only
// when a DualSense is seen. The launcher's Controls page says the same in its DualSense section
// (launcher/kzsf_launcher.py 'dualsense_callout'); tests/test_ds5_callout.py keeps the two in step.
//
// English only for now (shown as it is with the game in Spanish). Only what is built: no haptics.
// The help has to fit the two lines of the tab's help panel: not longer than the longest help the
// page already has (the test checks it).
#pragma once

namespace Gow3Ds5Callout {

inline constexpr const char* Label = "DualSense features";
inline constexpr const char* Value = "need Steam Input off";
inline constexpr const char* Help =
    "Adaptive triggers, light bar by health, player lights, touchpad swipes. Steam: game or non-Steam "
    "shortcut > Properties > Controller > Disable Steam Input. Else the game only sees an Xbox pad.";

} // namespace Gow3Ds5Callout
