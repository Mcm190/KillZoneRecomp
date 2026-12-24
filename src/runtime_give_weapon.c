/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL 1.4 prototype: GOW3_GIVE_WEAPON=<name> (src/give_weapon.h). The give calls game code, so it
 * runs only where the game itself would: on the thread that runs the player's shots, from the
 * game's own pad read (outside any entity or inventory loop), two seconds after a shot of the
 * player, once. Every check and the result go to the log ("Give weapon: ..."). */
#include "runtime_give_weapon.h"
#include "runtime.h"
#include "give_weapon.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif

static uintptr_t image_base;
static char wanted[64];
static int state; /* 0 unknown, 1 on, -1 off */
static OwlGiveSchedule schedule;
static volatile uint32_t shot_thread; /* atomic */
static volatile uint64_t shot_us;     /* atomic */
static uint32_t told_thread;

static uint64_t now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
static uint32_t thread_id(void) {
#ifdef _WIN32
    return (uint32_t)GetCurrentThreadId();
#else
    return 0;
#endif
}
static int guest_read(uintptr_t address, void *out, size_t size) {
#ifdef _WIN32
    SIZE_T got = 0;
    return address && ReadProcessMemory(GetCurrentProcess(), (const void *)address, out, size, &got) && got == size;
#else
    (void)address; (void)out; (void)size;
    return 0;
#endif
}

int runtime_give_wanted(void) { return state > 0; }
int runtime_give_set_image(uintptr_t base, uint64_t size) {
    const char *e = getenv("GOW3_GIVE_WEAPON");
    state = -1;
    if (!e || !e[0]) return 0;
    const char *name = owl_give_known(e);
    if (!name) {
        printf("Give weapon: '%s' is not a campaign weapon name; off\n", e);
        return 0;
    }
    if (!owl_give_code_matches((const unsigned char *)base, size)) {
        printf("Give weapon: unavailable (the game code differs from 01.81); off\n");
        return 0;
    }
    snprintf(wanted, sizeof(wanted), "%s", name);
    image_base = base;
    state = 1;
    printf("Give weapon: %s, once, two seconds after a shot of the player\n", wanted);
    return 1;
}
void runtime_give_player_shot(void) {
    if (state <= 0) return;
    __atomic_store_n(&shot_thread, thread_id(), __ATOMIC_RELAXED);
    __atomic_store_n(&shot_us, now_us(), __ATOMIC_RELEASE);
}

/* The game's functions (System V calls into the game's own code). */
typedef ABI void (*StringMake)(uintptr_t *out, const char *text);
typedef ABI void (*StringFree)(uintptr_t *name);
typedef ABI uintptr_t (*Find)(uintptr_t resources, uintptr_t type, uintptr_t *name, int warn);
typedef ABI uintptr_t (*Method)(uintptr_t object);
typedef ABI uintptr_t (*Owned)(uintptr_t inventory, uintptr_t item);
typedef ABI uint8_t (*Add)(uintptr_t entity, uintptr_t resource, int give_ammo, int a, int b, float ammo);
static void game_string_make(void *c, uintptr_t *name, const char *text) {
    (void)c; ((StringMake)(image_base + OWL_GIVE_STRING_MAKE))(name, text);
}
static void game_string_free(void *c, uintptr_t *name) {
    (void)c; ((StringFree)(image_base + OWL_GIVE_STRING_FREE))(name);
}
static uintptr_t game_find(void *c, uintptr_t resources, uintptr_t type, uintptr_t *name) {
    (void)c; return ((Find)(image_base + OWL_GIVE_FIND))(resources, type, name, 1);
}
static uintptr_t game_method(void *c, uintptr_t object, uintptr_t function) {
    (void)c; return ((Method)function)(object);
}
static uintptr_t game_owned(void *c, uintptr_t inventory, uintptr_t item) {
    (void)c; return ((Owned)(image_base + OWL_GIVE_OWNED))(inventory, item);
}
static int game_add(void *c, uintptr_t entity, uintptr_t resource) {
    (void)c; return ((Add)(image_base + OWL_GIVE_ADD))(entity, resource, 1, 0, 0, -1.0f) != 0;
}

void runtime_give_poll(void) {
    if (state <= 0 || schedule.done) return;
    const uint64_t when = __atomic_load_n(&shot_us, __ATOMIC_ACQUIRE);
    if (!when) return;
    owl_give_note_shot(&schedule, __atomic_load_n(&shot_thread, __ATOMIC_RELAXED), when);
    const uint32_t me = thread_id();
    if (me != schedule.shot_thread) {
        if (told_thread != me) {
            told_thread = me;
            printf("Give weapon: waiting, pad read on thread %u, the player's shots on thread %u\n",
                   (unsigned)me, (unsigned)schedule.shot_thread);
        }
        return;
    }
    if (owl_give_due(&schedule, me, now_us()) != 1) return;
    schedule.done = 1;
    const OwlGiveApi api = {guest_read, image_base, NULL, game_string_make, game_string_free, game_find,
                            game_method, game_owned, game_add};
    printf("Give weapon: %s on thread %u\n", wanted, (unsigned)me);
    fflush(stdout);
    const OwlGiveResult r = owl_give_weapon(&api, wanted);
    printf("Give weapon: %s: %s\n", wanted, owl_give_result_text(r));
    fflush(stdout);
}
