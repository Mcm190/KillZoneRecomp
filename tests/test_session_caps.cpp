// The 60 FPS caps of a session above 60 FPS (gpu/shim/gow3_pacing.h, OWL 1.4): menus over a 3D scene
// (cap_menu_fps) and screens without a 3D scene, such as prerendered movies (cap_movie_fps).
#include <cassert>
#include <chrono>
#include <cstdio>

#include "gow3_pacing.h"

using Gow3Pacing::SessionCap;
using Gow3Pacing::UncappedSessionCap;

int main() {
    // uncapped, loading, cap_menu, menu_open, scene_recent, cap_flat, flat
    // Gameplay: a 3D scene, no menu: the player's limit.
    assert(UncappedSessionCap(true, false, true, false, true, true, false) == SessionCap::None);
    // A game menu over a 3D scene (main menu backdrop, paused level): menu cap.
    assert(UncappedSessionCap(true, false, true, true, true, true, false) == SessionCap::Menu);
    // A movie (no 3D scene for a second), flagged as a menu view or not: movie cap.
    assert(UncappedSessionCap(true, false, true, true, false, true, true) == SessionCap::Flat);
    assert(UncappedSessionCap(true, false, true, false, false, true, true) == SessionCap::Flat);
    // cap_movie_fps off: the movie keeps the player's limit, as before OWL 1.4 (a menu-flagged movie too).
    assert(UncappedSessionCap(true, false, true, true, false, false, true) == SessionCap::None);
    assert(UncappedSessionCap(true, false, true, false, false, false, true) == SessionCap::None);
    // cap_menu_fps off: menus keep the player's limit; movies are still capped.
    assert(UncappedSessionCap(true, false, false, true, true, true, false) == SessionCap::None);
    assert(UncappedSessionCap(true, false, false, true, false, true, true) == SessionCap::Flat);
    // Loading screens keep fast_loading's lift; a session at or below 60 is never touched.
    assert(UncappedSessionCap(true, true, true, true, true, true, true) == SessionCap::None);
    assert(UncappedSessionCap(false, false, true, true, true, true, true) == SessionCap::None);

    // FlatFrames: flat from the start, busy at a frame with more than flat_max_draws draws, flat again a
    // second after the last such frame; a stray busy frame restarts the second.
    using Clock = Gow3Pacing::Clock;
    using std::chrono::milliseconds;
    const auto t0 = Clock::now();
    Gow3Pacing::FlatFrames flat;
    assert(flat.Flat(t0));                                  // before the first 3D scene
    flat.Flip(t0, 3);                                       // a movie frame
    assert(flat.Flat(t0));
    flat.Flip(t0, Gow3Pacing::flat_max_draws + 1);          // gameplay-like frame
    assert(!flat.Flat(t0));
    assert(!flat.Flat(t0 + milliseconds(999)));
    assert(flat.Flat(t0 + milliseconds(1000)));
    flat.Flip(t0 + milliseconds(500), Gow3Pacing::flat_max_draws); // at the line: still flat
    assert(flat.Flat(t0 + milliseconds(1000)));
    flat.Flip(t0 + milliseconds(1200), 700);                // the level is back
    assert(!flat.Flat(t0 + milliseconds(1500)));
    assert(flat.Flat(t0 + milliseconds(2200)));
    std::printf("session caps test: all passed\n");
    return 0;
}
