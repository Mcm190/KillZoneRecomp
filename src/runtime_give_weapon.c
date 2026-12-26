/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef _WIN32
#define _GNU_SOURCE /* process_vm_readv (owl_platform.h), syscall */
#endif
/* OWL 1.4 prototype: GOW3_GIVE_WEAPON=<name> (src/give_weapon.h). The give calls game code, so it
 * runs where the game's own code runs: inside one import the game's job threads call from a known
 * site (the call point, GOW3_GIVE_AT=<symbol>@<caller offset>, default the pad light-bar update),
 * two seconds after a shot of the player, once. The GOW3_GIVE_COUNT diagnostic (2026-12-24 07:36)
 * showed the player's shots run on the job threads (JobSched_000 and others) and the pad read on
 * a thread of its own, so the call point takes any thread and checks the caller instead. Every
 * check and the result go to the log ("Give weapon: ..."). */
#include "runtime_give_weapon.h"
#include "runtime.h"
#include "give_weapon.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#else
#include "owl_platform.h"
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

static uintptr_t image_base;
static char wanted[64];
/* GOW3_GIVE_WEAPON may name several guns (owl_give_parse_list): one at a time, the next at least
 * GOW3_GIVE_EVERY seconds (default 12, 3-600) after the last and two seconds after a shot. */
static const char *wanted_list[OWL_GIVE_NAME_COUNT];
static unsigned wanted_count;
static unsigned wanted_next;        /* only the thread holding hook_claimed changes it */
static uint64_t give_every_us = 12000000;
static volatile uint64_t last_give_us; /* atomic */
static int state; /* 0 unknown, 1 on, -1 off */
static OwlGiveSchedule schedule;
static volatile uint32_t shot_thread; /* atomic */
static volatile uint64_t shot_us;     /* atomic */
/* The call point (GOW3_GIVE_AT=<import symbol>[@<caller image offset, hex>]). */
#ifndef OWL_GIVE_AT_DEFAULT
#define OWL_GIVE_AT_DEFAULT "scePadSetLightBar@0x30aa33" /* 01.81: the game's pad device wrapper */
#endif
enum { HOOK_MAX = 4 };
static unsigned char *hook_area; /* [0] the shots' thread id, then up to HOOK_MAX thunks */
static unsigned hook_count;
static char hook_symbol[96];
static uint64_t hook_site; /* the caller's image offset; 0: any caller */
static int hook_told;
static int hook_claimed; /* atomic: the job threads may reach the call point together */

static uint64_t now_us(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}
static uint32_t thread_id(void) {
#ifdef _WIN32
    return (uint32_t)GetCurrentThreadId();
#else
    return (uint32_t)syscall(SYS_gettid);
#endif
}
static int guest_read(uintptr_t address, void *out, size_t size) {
#ifdef _WIN32
    SIZE_T got = 0;
    return address && ReadProcessMemory(GetCurrentProcess(), (const void *)address, out, size, &got) && got == size;
#else
    return address && owl_guest_read(address, out, size);
#endif
}

/* GOW3_GIVE_COUNT=1: which imports the shots' thread calls, for 10 s after the first shot. */
enum { COUNT_SLOTS = 4096, COUNT_SECONDS = 10 };
static int counting = -1; /* -1 unknown, 0 off, 1 on */
static unsigned char *count_area; /* [0] the thread id to count, then one thunk per import */
static uint32_t count_thunk_of[COUNT_SLOTS]; /* 1-based thunk number per import index */
static const char *count_name[COUNT_SLOTS];
static uint32_t count_used;
static volatile uint64_t count_start_us; /* atomic */
static volatile uint32_t count_other_shots; /* atomic */
static uint64_t count_polls;
static int count_dumped;

static int count_on(void) {
    if (counting < 0) {
        const char *e = getenv("GOW3_GIVE_COUNT");
        counting = e && e[0] == '1';
    }
    return counting;
}
static uintptr_t give_hook_wrap(const char *name, uintptr_t function);
uintptr_t runtime_give_count_wrap(uint64_t index, const char *name, uintptr_t function) {
#ifdef _WIN32
    function = give_hook_wrap(name, function);
    if (!count_on() || !function || index >= COUNT_SLOTS) return function;
    if (!count_area) {
        count_area = VirtualAlloc(NULL, 64 + (size_t)COUNT_SLOTS * OWL_COUNT_THUNK, MEM_COMMIT | MEM_RESERVE,
                                  PAGE_EXECUTE_READWRITE);
        if (!count_area) { counting = 0; return function; }
        memset(count_area, 0xff, 8); /* nobody yet */
        printf("Give count: imports counted per thread, from the first shot of the player, for %d s\n", COUNT_SECONDS);
    }
    if (!count_thunk_of[index]) {
        unsigned char *t = count_area + 64 + (size_t)count_used * OWL_COUNT_THUNK;
        if (!owl_count_thunk(t, (uintptr_t)t, (uintptr_t)count_area, function)) return function;
        count_thunk_of[index] = ++count_used;
        count_name[index] = name;
    }
    unsigned char *t = count_area + 64 + (size_t)(count_thunk_of[index] - 1) * OWL_COUNT_THUNK;
    uintptr_t target;
    memcpy(&target, t + OWL_COUNT_TARGET, 8);
    return target == function ? (uintptr_t)t : function;
#else
    /* Linux: the give's call point; the GOW3_GIVE_COUNT thunk (it reads the Windows thread id at
     * gs:[0x48], the guest TCB here) stays Windows only. */
    (void)index;
    return give_hook_wrap(name, function);
#endif
}
static void count_shot(uint32_t me) {
    if (!count_area) return;
    uint64_t none = UINT64_MAX;
    if (__atomic_compare_exchange_n((uint64_t *)count_area, &none, (uint64_t)me, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED))
        __atomic_store_n(&count_start_us, now_us(), __ATOMIC_RELEASE);
    else if (__atomic_load_n((uint64_t *)count_area, __ATOMIC_RELAXED) != me)
        __atomic_add_fetch(&count_other_shots, 1, __ATOMIC_RELAXED);
}
static void thread_label(uint32_t id, char *out, size_t size) {
    snprintf(out, size, "?");
#ifdef _WIN32
    HANDLE h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, id);
    if (!h) return;
    typedef HRESULT(WINAPI * Describe)(HANDLE, PWSTR *);
    Describe describe = (Describe)(void *)GetProcAddress(GetModuleHandleA("kernel32.dll"), "GetThreadDescription");
    PWSTR w = NULL;
    if (describe && SUCCEEDED(describe(h, &w)) && w) {
        WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)size, NULL, NULL);
        LocalFree(w);
    }
    CloseHandle(h);
#else
    (void)id;
#endif
}
static int count_order(const void *a, const void *b) {
    uint64_t x, y;
    memcpy(&x, count_area + 64 + (size_t)*(const uint32_t *)a * OWL_COUNT_THUNK + OWL_COUNT_CALLS, 8);
    memcpy(&y, count_area + 64 + (size_t)*(const uint32_t *)b * OWL_COUNT_THUNK + OWL_COUNT_CALLS, 8);
    return x < y ? 1 : x > y ? -1 : 0;
}
/* From the pad read: after 10 s, stops the count and logs every import the thread called. */
static void count_poll(void) {
    if (!count_area || count_dumped) return;
    const uint64_t start = __atomic_load_n(&count_start_us, __ATOMIC_ACQUIRE);
    if (!start) return;
    ++count_polls;
    const uint64_t now = now_us();
    if (now < start || now - start < (uint64_t)COUNT_SECONDS * 1000000u) return;
    const uint64_t tid = __atomic_load_n((uint64_t *)count_area, __ATOMIC_RELAXED);
    __atomic_store_n((uint64_t *)count_area, UINT64_MAX - 1, __ATOMIC_RELEASE); /* stop */
    count_dumped = 1;
    char shot_name[128], pad_name[128];
    thread_label((uint32_t)tid, shot_name, sizeof(shot_name));
    thread_label(thread_id(), pad_name, sizeof(pad_name));
    printf("Give count: %.1f s on the shots' thread %u '%s'; %llu pad reads on thread %u '%s'; "
           "%u shots on other threads\n",
           (double)(now - start) / 1e6, (unsigned)tid, shot_name, (unsigned long long)count_polls,
           (unsigned)thread_id(), pad_name, (unsigned)__atomic_load_n(&count_other_shots, __ATOMIC_RELAXED));
    static uint32_t order[COUNT_SLOTS];
    static uint64_t index_of[COUNT_SLOTS];
    uint32_t n = 0;
    for (uint64_t i = 0; i < COUNT_SLOTS; ++i)
        if (count_thunk_of[i]) { index_of[count_thunk_of[i] - 1] = i; order[n++] = count_thunk_of[i] - 1; }
    qsort(order, n, sizeof(*order), count_order);
    unsigned shown = 0;
    for (uint32_t k = 0; k < n && shown < 80; ++k) {
        const unsigned char *t = count_area + 64 + (size_t)order[k] * OWL_COUNT_THUNK;
        uint64_t calls, ret;
        memcpy(&calls, t + OWL_COUNT_CALLS, 8);
        memcpy(&ret, t + OWL_COUNT_RET, 8);
        if (!calls) break;
        const char *nid = count_name[index_of[order[k]]];
        printf("Give count: %8llu %s (%s), last from image+0x%llx\n", (unsigned long long)calls,
               runtime_import_name(nid), nid, (unsigned long long)(ret >= image_base ? ret - image_base : ret));
        ++shown;
    }
    printf("Give count: done (%u imports called, %u wrapped)\n", shown, (unsigned)count_used);
    fflush(stdout);
}

int runtime_give_wanted(void) { return state > 0 || (count_on() && count_area); }
int runtime_give_set_image(uintptr_t base, uint64_t size) {
    const char *e = getenv("GOW3_GIVE_WEAPON");
    image_base = base; /* also for GOW3_GIVE_COUNT's return addresses */
    state = -1;
    if (!e || !e[0]) return 0;
    wanted_count = owl_give_parse_list(e, wanted_list, OWL_GIVE_NAME_COUNT);
    if (!wanted_count) {
        printf("Give weapon: '%s' is not a campaign weapon name (or a comma list of them, or all); off\n", e);
        return 0;
    }
    const char *name = wanted_list[0];
    const char *every = getenv("GOW3_GIVE_EVERY");
    if (every && every[0]) {
        const long v = strtol(every, NULL, 10);
        give_every_us = (uint64_t)(v < 3 ? 3 : v > 600 ? 600 : v) * 1000000u;
    }
    if (!owl_give_code_matches((const unsigned char *)base, size)) {
        printf("Give weapon: unavailable (the game code differs from 01.81); off\n");
        return 0;
    }
    if (!hook_area) {
        printf("Give weapon: no call point (import '%s' not found); off\n", hook_symbol);
        return 0;
    }
    snprintf(wanted, sizeof(wanted), "%s", name);
    state = 1;
    if (wanted_count == 1)
        printf("Give weapon: %s, once, two seconds after a shot of the player, inside %s", wanted, hook_symbol);
    else
        printf("Give weapon: %u guns (%s first), one every %llu s, each two seconds after a shot of the player, inside %s",
               wanted_count, wanted, (unsigned long long)(give_every_us / 1000000u), hook_symbol);
    if (hook_site) printf(" from image+0x%llx", (unsigned long long)hook_site);
    printf(" (%u thunk%s)\n", hook_count, hook_count == 1 ? "" : "s");
    return 1;
}
static void hook_arm(int on);
void runtime_give_player_shot(void) {
    if (counting > 0) count_shot(thread_id());
    if (state <= 0 || !hook_area) return;
    const uint32_t me = thread_id();
    __atomic_store_n(&shot_thread, me, __ATOMIC_RELAXED);
    __atomic_store_n(&shot_us, now_us(), __ATOMIC_RELEASE);
    if (!__atomic_load_n(&hook_claimed, __ATOMIC_ACQUIRE)) hook_arm(1);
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

/* The call point (GOW3_GIVE_AT=<import symbol>[@<caller image offset>]): owl_hook_thunk runs
 * give_hook inside that import when it is called on the shots' thread after a shot. */

static void hook_arm(int on) {
    for (unsigned i = 0; i < hook_count; ++i)
        __atomic_store_n(hook_area + 64 + (size_t)i * OWL_HOOK_THUNK + OWL_HOOK_ARMED, (unsigned char)on, __ATOMIC_RELEASE);
}
static ABI void give_hook(uintptr_t ret) {
    if (state <= 0 || __atomic_load_n(&hook_claimed, __ATOMIC_ACQUIRE)) { hook_arm(0); return; }
    const uint64_t at = ret >= image_base ? ret - image_base : ret;
    if (hook_site && at != hook_site) {
        if (!hook_told) {
            hook_told = 1;
            printf("Give weapon: %s called from image+0x%llx, waiting for image+0x%llx\n", hook_symbol,
                   (unsigned long long)at, (unsigned long long)hook_site);
        }
        return;
    }
    const uint64_t when = __atomic_load_n(&shot_us, __ATOMIC_ACQUIRE);
    const uint32_t me = thread_id();
    if (!when || now_us() < when || now_us() - when < 2000000) return; /* two seconds after the last shot */
    const uint64_t last = __atomic_load_n(&last_give_us, __ATOMIC_ACQUIRE);
    if (last && now_us() - last < give_every_us) return; /* the list: one gun at a time */
    if (__atomic_exchange_n(&hook_claimed, 1, __ATOMIC_ACQ_REL)) return;
    hook_arm(0);
    if (wanted_next >= wanted_count) return; /* all given: stays claimed */
    snprintf(wanted, sizeof(wanted), "%s", wanted_list[wanted_next]);
    const OwlGiveApi api = {guest_read, image_base, NULL, game_string_make, game_string_free, game_find,
                            game_method, game_owned, game_add};
    printf("Give weapon: %s on thread %u, inside %s from image+0x%llx\n", wanted, (unsigned)me, hook_symbol,
           (unsigned long long)at);
    fflush(stdout);
    const OwlGiveResult r = owl_give_weapon(&api, wanted);
    printf("Give weapon: %s: %s\n", wanted, owl_give_result_text(r));
    fflush(stdout);
    if (++wanted_next >= wanted_count) {
        schedule.done = 1;
        if (wanted_count > 1) { printf("Give weapon: the list is done (%u guns)\n", wanted_count); fflush(stdout); }
        return; /* hook_claimed stays 1: nothing more is given */
    }
    __atomic_store_n(&last_give_us, now_us(), __ATOMIC_RELEASE);
    __atomic_store_n(&hook_claimed, 0, __ATOMIC_RELEASE); /* the next shot arms the call point again */
}
static uintptr_t give_hook_wrap(const char *name, uintptr_t function) {
    const char *e = getenv("GOW3_GIVE_WEAPON");
    if (!e || !e[0] || !function || hook_count >= HOOK_MAX) return function;
    if (!hook_symbol[0]) {
        const char *at = getenv("GOW3_GIVE_AT");
        snprintf(hook_symbol, sizeof(hook_symbol), "%s", at && at[0] ? at : OWL_GIVE_AT_DEFAULT);
        char *site = strchr(hook_symbol, '@');
        if (site) { *site = 0; hook_site = strtoull(site + 1, NULL, 16); }
        if (!hook_symbol[0]) return function;
    }
    if (strcmp(runtime_import_name(name), hook_symbol)) return function;
    if (!hook_area) {
#ifdef _WIN32
        hook_area = VirtualAlloc(NULL, 64 + HOOK_MAX * OWL_HOOK_THUNK, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
#else
        void *area = mmap(NULL, 64 + HOOK_MAX * OWL_HOOK_THUNK, PROT_READ | PROT_WRITE | PROT_EXEC,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        hook_area = area == MAP_FAILED ? NULL : area;
#endif
        if (!hook_area) return function;
        memset(hook_area, 0xff, 8); /* nobody yet */
    }
    unsigned char *t = hook_area + 64 + (size_t)hook_count * OWL_HOOK_THUNK;
    for (unsigned i = 0; i < hook_count; ++i) { /* the same import again (another relocation) */
        uintptr_t target;
        memcpy(&target, hook_area + 64 + (size_t)i * OWL_HOOK_THUNK + OWL_HOOK_TARGET, 8);
        if (target == function) return (uintptr_t)(hook_area + 64 + (size_t)i * OWL_HOOK_THUNK);
    }
    if (!owl_hook_thunk(t, (uintptr_t)t, 0, function, (uintptr_t)give_hook)) return function; /* any thread */
    ++hook_count;
    return (uintptr_t)t;
}

/* The pad read: only the GOW3_GIVE_COUNT log (it runs on another thread than the shots). */
void runtime_give_poll(void) {
    if (counting > 0) count_poll();
}
