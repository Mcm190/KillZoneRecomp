/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL 1.4 prototype (src/give_weapon.h): GOW3_GIVE_WEAPON=<campaign weapon name> gives that weapon
 * once, in play. Off (and nothing is read or called) when the variable is not set. */
#ifndef OWL_RUNTIME_GIVE_WEAPON_H
#define OWL_RUNTIME_GIVE_WEAPON_H
#include <stdint.h>

/* The loader (probe.c): the game's image; 0 when the give is off or the 01.81 code differs. */
int runtime_give_set_image(uintptr_t base, uint64_t size);
/* Whether the shot hook must report the player's shots for the give. */
int runtime_give_wanted(void);
/* The shot hook, for each shot of the local player (inside the shot: only notes the thread). */
void runtime_give_player_shot(void);
/* The game's pad read (runtime_pad.c), outside the pad lock: the moment the give may run. */
void runtime_give_poll(void);
/* The loader, for each resolved function import: with GOW3_GIVE_COUNT=1 a counting thunk
 * (give_weapon.h owl_count_thunk) in its place; otherwise `function` unchanged. */
uintptr_t runtime_give_count_wrap(uint64_t index, const char *name, uintptr_t function);
#endif
