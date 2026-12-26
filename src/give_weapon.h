/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL 1.4 prototype: give the player a campaign weapon by its resource name, the way the game's
 * own WeaponLocker does (owl-tools/research/WEAPON-CLASSES-14.md, sections 3 and 5). Off unless
 * GOW3_GIVE_WEAPON names a weapon; nothing here runs while it is off.
 *
 * Killzone Shadow Fall CUSA00190 v01.81 (image offsets):
 * - 0x2a2ff0 String(out, const char *) and 0x2a3490 ~String(s): the game's own String, so the
 *   name is made and freed by the game's allocator.
 * - 0x644030 find(resource manager [0x3b490c0], type 0x3cb5150, String *, 1): a resource of that
 *   type ALREADY LOADED under that name, else null. It never loads anything (0x6d8160 only walks
 *   the loaded objects), and an unknown name only logs "Did not find object of type '%s' named
 *   '%s'". The script AddWeapon (0xb35e60 -> 0xb4db20) skips the null check, which is why it
 *   would crash on an unknown name; this file checks.
 * - resource vtable+0xc8: the inventory item resource; the locker refuses a null one.
 * - 0xbe7420 owned(inventory, item): the player's item of that name (compared by name), else null.
 *   The inventory is [entity+0xa48] - 0x10.
 * - 0xb4dc50 add(entity, resource, give ammo 1, 0, 0, ammo -1.0f): exactly the locker's call
 *   (0x959d26), which builds the weapon and puts it in the inventory.
 * - The local player: the player list [0x3c38c48] (count [+0x50], entries [+0x58]), entity at
 *   [entry+0x90] as GiveSelection (0x958d60) reads it; the one gow3_player_entity accepts.
 *
 * Every step is a check that can fail and stop the give; the game is only called once the name
 * is on the list below. The calls themselves go through OwlGiveApi so the tests can use fakes. */
#ifndef OWL_GIVE_WEAPON_H
#define OWL_GIVE_WEAPON_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "cheat_hook.h"
#include "signature.h"

enum {
    OWL_GIVE_STRING_MAKE = 0x2a2ff0, OWL_GIVE_STRING_FREE = 0x2a3490, OWL_GIVE_FIND = 0x644030,
    OWL_GIVE_OWNED = 0xbe7420, OWL_GIVE_ADD = 0xb4dc50, OWL_GIVE_PLAYER_LIST = 0x3c38c48,
    OWL_GIVE_RESOURCES = 0x3b490c0, OWL_GIVE_TYPE = 0x3cb5150, OWL_GIVE_ITEM_SLOT = 0xc8,
    OWL_GIVE_MAX_PLAYERS = 8,
};

/* The 01.81 bytes at the start of each function called. All must match, or no give is offered. */
typedef struct { uint64_t at; const char *bytes; } OwlGiveCode;
static const OwlGiveCode owl_give_code[] = {
    {OWL_GIVE_STRING_MAKE, "55 48 89 e5 41 56 53 49 89 f6 48 89 fb 48 c7 03 00 00 00 00"},
    {OWL_GIVE_STRING_FREE, "48 8b 3f b8 ff ff ff ff f0 0f c1 07 83 f8 01 75 05"},
    {OWL_GIVE_FIND, "55 48 89 e5 41 57 41 56 41 55 41 54 53 48 83 ec 28 89 4d b4 49 89 d4 49 89 f5 49 89 ff"},
    {OWL_GIVE_OWNED, "55 48 89 e5 41 57 41 56 41 55 41 54 53 50 49 89 f6 49 89 ff 41 8b 4f 48"},
    {OWL_GIVE_ADD, "55 48 89 e5 41 57 41 56 41 55 41 54 53 48 83 ec 78 45 89 c4 41 89 cd 41 89 d7"},
};
enum { OWL_GIVE_CODE_COUNT = sizeof(owl_give_code) / sizeof(owl_give_code[0]) };
static inline int owl_give_code_matches(const unsigned char *image, uint64_t size) {
    if (!image) return 0;
    for (unsigned i = 0; i < OWL_GIVE_CODE_COUNT; ++i) {
        int pattern[GOW3_SIGNATURE_MAX];
        const unsigned n = gow3_signature_parse(owl_give_code[i].bytes, pattern);
        if (!n || owl_give_code[i].at > size || n > size - owl_give_code[i].at) return 0;
        for (unsigned k = 0; k < n; ++k)
            if (pattern[k] >= 0 && image[owl_give_code[i].at + k] != (unsigned char)pattern[k]) return 0;
    }
    return 1;
}

/* Campaign weapon resources, spelled as the game names them: the level scripts' "Player Add" names
 * (the_cassandra, epilogue) and the single-player weapon files' own names (assets/description/weapons).
 * Not listed: mounted guns, knives, placed items (C4, mines: the locker gives those another way),
 * multiplayer, co-op and DLC files. Only these are ever looked up. */
static const char *const owl_give_names[] = {
    /* Vektan */
    "VSA_LSR44_AR", "VSA_LS12_Pistol", "VSA_LS12_Pistol_Silencer_SP", "VSA_M6_Revolver", "VSA_M55_AR",
    "VSA_LS21_SMG_Silencer_Holo_SP", "VSA_LS36_SG", "VSA_LS70_SR", "ISA_AssaultRifle_Light_Silenced",
    "ALL_SniperRifle_Silenced_Proto",
    /* Helghast */
    "HGH_StA14", "HGH_StA19_Pistol", "HGH_StA19_Pistol_Silencer_SP", "HGH_Pistol_SemiAuto", "HGH_StA25_SMG",
    "HGH_StA25_SMG_Flashlight_SP", "HGH_StA47_AR", "HGH_StA47_AR_Grenade_HE_ACOG_SP",
    "HGH_StA47_AR_Grenade_HE_Holo_SP", "HGH_StA47_AR_HomingRocket_ACOG_SP", "HGH_StA47_AR_HomingRocket_Holo_SP",
    "HGH_StA47_AR_Shotgun_ACOG_SP", "HGH_StA47_AR_Shotgun_Holo_SP", "HGH_StA47_AR_Shotgun_SP", "HGH_StA4_LMG",
    "HGH_StA59B_AR", "HGH_StA61_SR", "HGH_StA61_SR_None_ZeyssX10_SP", "HGH_StA61_SR_None_ZeyssX4_SP",
    "HGH_StA61_SR_Silencer_ZeyssX10_SP", "HGH_VC15_SG", "HGH_VC30_SG", "HGH_VC30_SG_Flashlight_SP",
    "HGH_VC30_SG_Incendiary_SP", "HGH_BLR08_RL", "HGH_MiniGun_MK2", "HGH_Pnv06_SC",
    /* Grenades (the epilogue script gives ALL_Grenade_EPulse this way) */
    "ALL_Frag_Grenade", "ALL_Grenade_EPulse", "ALL_Grenade_HighExplosive",
};
enum { OWL_GIVE_NAME_COUNT = sizeof(owl_give_names) / sizeof(owl_give_names[0]) };
/* The list's own spelling of name (case ignored), or NULL. */
static inline const char *owl_give_known(const char *name) {
    if (!name) return NULL;
    for (unsigned i = 0; i < OWL_GIVE_NAME_COUNT; ++i) {
        const char *a = owl_give_names[i], *b = name;
        while (*a && *b && (*a | 0x20) == (*b | 0x20) && (*a != '_' || *b == '_')) ++a, ++b;
        if (!*a && !*b) return owl_give_names[i];
    }
    return NULL;
}

/* GOW3_GIVE_WEAPON as a list (shader coverage runs give many guns in one start): names separated
 * by commas, each spelled as owl_give_known accepts, or "all" for the whole list in its order.
 * Fills out[] with the list's own spellings (at most max, no name twice) and returns how many;
 * 0 when any part is empty or not a known name (then nothing is given at all). */
static inline unsigned owl_give_parse_list(const char *text, const char **out, unsigned max) {
    if (!text || !*text || !out || !max) return 0;
    unsigned n = 0;
    char part[64];
    for (const char *p = text;;) {
        size_t len = 0;
        while (p[len] && p[len] != ',') ++len;
        if (!len || len >= sizeof(part)) return 0;
        memcpy(part, p, len);
        part[len] = 0;
        if ((part[0] | 0x20) == 'a' && (part[1] | 0x20) == 'l' && (part[2] | 0x20) == 'l' && !part[3]) {
            for (unsigned i = 0; i < OWL_GIVE_NAME_COUNT; ++i) {
                unsigned k = 0;
                while (k < n && out[k] != owl_give_names[i]) ++k;
                if (k == n && n < max) out[n++] = owl_give_names[i];
            }
        } else {
            const char *name = owl_give_known(part);
            if (!name) return 0;
            unsigned k = 0;
            while (k < n && out[k] != name) ++k;
            if (k == n && n < max) out[n++] = name;
        }
        if (!p[len]) break;
        p += len + 1;
        if (!*p) return 0; /* a trailing comma */
    }
    return n;
}

/* The local player's humanoid entity, read only: 0 when there is none (menus, loading). */
static inline uintptr_t owl_give_player(uintptr_t base, Gow3CheatRead read) {
    uintptr_t list = 0, entries = 0;
    int32_t count = 0;
    if (!read(base + OWL_GIVE_PLAYER_LIST, &list, 8) || !list || !read(list + 0x50, &count, 4) ||
        count < 1 || count > OWL_GIVE_MAX_PLAYERS || !read(list + 0x58, &entries, 8) || !entries)
        return 0;
    for (int32_t i = 0; i < count; ++i) {
        uintptr_t player = 0, entity = 0;
        if (read(entries + 8 * (uintptr_t)i, &player, 8) && player && read(player + 0x90, &entity, 8) &&
            entity && gow3_player_entity(entity, base, read, 0))
            return entity;
    }
    return 0;
}

/* The game's functions, called on the game's own thread (runtime_give_weapon.c). */
typedef struct {
    Gow3CheatRead read;
    uintptr_t base;
    void *context;
    /* Makes *name (one pointer) from text; frees it. */
    void (*string_make)(void *context, uintptr_t *name, const char *text);
    void (*string_free)(void *context, uintptr_t *name);
    uintptr_t (*find)(void *context, uintptr_t resources, uintptr_t type, uintptr_t *name);
    /* resource->vtable[slot](resource) */
    uintptr_t (*method)(void *context, uintptr_t object, uintptr_t function);
    uintptr_t (*owned)(void *context, uintptr_t inventory, uintptr_t item);
    int (*add)(void *context, uintptr_t entity, uintptr_t resource);
} OwlGiveApi;

typedef enum {
    OWL_GIVE_GIVEN, OWL_GIVE_UNKNOWN_NAME, OWL_GIVE_NO_PLAYER, OWL_GIVE_NO_INVENTORY,
    OWL_GIVE_NOT_LOADED, OWL_GIVE_NOT_AN_ITEM, OWL_GIVE_ALREADY_OWNED, OWL_GIVE_REFUSED,
} OwlGiveResult;
static inline const char *owl_give_result_text(OwlGiveResult r) {
    static const char *const text[] = {"given", "not a campaign weapon name", "no player (menu or loading)",
        "the player has no inventory", "not loaded in this level", "not an inventory item",
        "already owned", "refused by the game"};
    return (unsigned)r < sizeof(text) / sizeof(text[0]) ? text[r] : "?";
}

/* One give, with the locker's checks in the locker's order. */
static inline OwlGiveResult owl_give_weapon(const OwlGiveApi *api, const char *wanted) {
    const char *name = owl_give_known(wanted);
    uintptr_t inventory = 0, resources = 0, text = 0, resource, vtable = 0, function = 0, item;
    if (!name) return OWL_GIVE_UNKNOWN_NAME;
    const uintptr_t player = owl_give_player(api->base, api->read);
    if (!player) return OWL_GIVE_NO_PLAYER;
    if (!api->read(player + 0xa48, &inventory, 8) || inventory < 0x10) return OWL_GIVE_NO_INVENTORY;
    if (!api->read(api->base + OWL_GIVE_RESOURCES, &resources, 8) || !resources) return OWL_GIVE_NOT_LOADED;
    api->string_make(api->context, &text, name);
    if (!text) return OWL_GIVE_NOT_LOADED;
    resource = api->find(api->context, resources, api->base + OWL_GIVE_TYPE, &text);
    api->string_free(api->context, &text);
    if (!resource) return OWL_GIVE_NOT_LOADED;
    if (!api->read(resource, &vtable, 8) || !vtable || !api->read(vtable + OWL_GIVE_ITEM_SLOT, &function, 8) ||
        !function)
        return OWL_GIVE_NOT_AN_ITEM;
    item = api->method(api->context, resource, function);
    if (!item) return OWL_GIVE_NOT_AN_ITEM;
    if (api->owned(api->context, inventory - 0x10, item)) return OWL_GIVE_ALREADY_OWNED;
    return api->add(api->context, player, resource) ? OWL_GIVE_GIVEN : OWL_GIVE_REFUSED;
}

/* When to give: once, on the thread that runs the player's shots (the game thread), after the
 * player has fired at least once since the request (in play, not a menu or film), and never
 * inside the shot itself: the poll runs from the game's pad read, outside the weapon update. */
typedef struct { uint32_t shot_thread; uint64_t shot_us; int done; } OwlGiveSchedule;
static inline void owl_give_note_shot(OwlGiveSchedule *s, uint32_t thread, uint64_t now_us) {
    s->shot_thread = thread;
    s->shot_us = now_us ? now_us : 1;
}
/* 1: give now; 0: not yet; -1: never (already done). */
static inline int owl_give_due(const OwlGiveSchedule *s, uint32_t thread, uint64_t now_us) {
    if (s->done) return -1;
    if (!s->shot_us || thread != s->shot_thread) return 0;
    /* Two seconds after the last shot, so a reload or weapon switch has settled. */
    return now_us >= s->shot_us && now_us - s->shot_us >= 2000000 ? 1 : 0;
}
/* GOW3_GIVE_COUNT=1 (diagnostic): each resolved import goes through a 80-byte thunk that counts
 * the calls made on one thread (the player's shots) and keeps the last return address, then
 * jumps on. It touches only r11 and the flags (free at a call in System V and Windows x64), not
 * the stack, so arguments, varargs (al) and the return address stay as the game left them.
 *   mov r11,gs:[0x48]  ; this thread's id (TEB ClientId.UniqueThread, = GetCurrentThreadId)
 *   cmp r11,[rip+tid]  ; jne go ; inc qword [rip+count] ; mov r11,[rsp] ; mov [rip+ret],r11
 *   go: jmp [rip+target] */
enum { OWL_COUNT_THUNK = 80, OWL_COUNT_TARGET = 48, OWL_COUNT_CALLS = 56, OWL_COUNT_RET = 64 };
static inline int owl_count_thunk(unsigned char *t, uintptr_t at, uintptr_t tid_slot, uintptr_t target) {
    const int64_t tid = (int64_t)tid_slot - (int64_t)(at + 16);
    if (tid < INT32_MIN || tid > INT32_MAX) return 0;
    static const unsigned char code[42] = {
        0x65, 0x4c, 0x8b, 0x1c, 0x25, 0x48, 0x00, 0x00, 0x00, /* mov r11,gs:[0x48] */
        0x4c, 0x3b, 0x1d, 0, 0, 0, 0,                         /* cmp r11,[rip+tid] */
        0x75, 0x12,                                           /* jne +18 (to the jmp) */
        0x48, 0xff, 0x05, 31, 0, 0, 0,                        /* inc qword [rip+count] */
        0x4c, 0x8b, 0x1c, 0x24,                               /* mov r11,[rsp] */
        0x4c, 0x89, 0x1d, 28, 0, 0, 0,                        /* mov [rip+ret],r11 */
        0xff, 0x25, 6, 0, 0, 0};                              /* jmp [rip+target] */
    memset(t, 0xcc, OWL_COUNT_THUNK);
    memcpy(t, code, sizeof(code));
    const int32_t rel = (int32_t)tid;
    memcpy(t + 12, &rel, 4);
    memset(t + OWL_COUNT_TARGET, 0, OWL_COUNT_THUNK - OWL_COUNT_TARGET);
    memcpy(t + OWL_COUNT_TARGET, &target, 8);
    return 1;
}
/* The give's call point: one import, wrapped by a 256-byte thunk. On the thread in the tid slot
 * (any thread when tid_slot is 0: the thread test becomes nops) and while the armed byte is set, it saves the argument registers (rdi rsi rdx rcx r8 r9 rax,
 * xmm0-7), calls hook(return address of this call) with the stack 16-byte aligned, restores
 * them and jumps on; otherwise it only jumps on. The hook may clear the armed byte.
 *   mov r11,gs:[0x48] ; cmp r11,[rip+tid] ; jne go ; cmp byte [rip+armed],0 ; je go
 *   push rdi..rax ; sub rsp,128 ; movdqu [rsp+16n],xmmN ; mov rdi,[rsp+184] ; call hook
 *   movdqu xmmN,[rsp+16n] ; add rsp,128 ; pop rax..rdi ; go: jmp [rip+target] */
enum { OWL_HOOK_THUNK = 256, OWL_HOOK_TARGET = 192, OWL_HOOK_ARMED = 200 };
static inline int owl_hook_thunk(unsigned char *t, uintptr_t at, uintptr_t tid_slot, uintptr_t target,
                                 uintptr_t hook) {
    const int64_t tid = (int64_t)tid_slot - (int64_t)(at + 16);
    if (tid_slot && (tid < INT32_MIN || tid > INT32_MAX)) return 0;
    unsigned char *p = t;
    memset(t, 0xcc, OWL_HOOK_THUNK);
#define OWL_EMIT(...) do { const unsigned char b_[] = {__VA_ARGS__}; memcpy(p, b_, sizeof(b_)); p += sizeof(b_); } while (0)
    OWL_EMIT(0x65, 0x4c, 0x8b, 0x1c, 0x25, 0x48, 0x00, 0x00, 0x00);  /* 0: mov r11,gs:[0x48] */
    OWL_EMIT(0x4c, 0x3b, 0x1d, 0, 0, 0, 0);                         /* 9: cmp r11,[rip+tid] */
    OWL_EMIT(0x0f, 0x85, 160, 0, 0, 0);                             /* 16: jne go (182) */
    OWL_EMIT(0x80, 0x3d, OWL_HOOK_ARMED - 29, 0, 0, 0, 0x00);       /* 22: cmp byte [rip+armed],0 */
    OWL_EMIT(0x0f, 0x84, 147, 0, 0, 0);                             /* 29: je go */
    OWL_EMIT(0x57, 0x56, 0x52, 0x51, 0x41, 0x50, 0x41, 0x51, 0x50); /* 35: push rdi rsi rdx rcx r8 r9 rax */
    OWL_EMIT(0x48, 0x81, 0xec, 0x80, 0, 0, 0);                      /* 44: sub rsp,128 */
    OWL_EMIT(0xf3, 0x0f, 0x7f, 0x04, 0x24);                         /* 51: movdqu [rsp],xmm0 */
    for (int n = 1; n < 8; ++n) OWL_EMIT(0xf3, 0x0f, 0x7f, (unsigned char)(0x44 | n << 3), 0x24, (unsigned char)(16 * n));
    OWL_EMIT(0x48, 0x8b, 0xbc, 0x24, 0xb8, 0, 0, 0);                /* 98: mov rdi,[rsp+184] (return address) */
    OWL_EMIT(0x49, 0xbb);                                           /* 106: mov r11,hook */
    memcpy(p, &hook, 8); p += 8;
    OWL_EMIT(0x41, 0xff, 0xd3);                                     /* 116: call r11 */
    OWL_EMIT(0xf3, 0x0f, 0x6f, 0x04, 0x24);                         /* 119: movdqu xmm0,[rsp] */
    for (int n = 1; n < 8; ++n) OWL_EMIT(0xf3, 0x0f, 0x6f, (unsigned char)(0x44 | n << 3), 0x24, (unsigned char)(16 * n));
    OWL_EMIT(0x48, 0x81, 0xc4, 0x80, 0, 0, 0);                      /* 166: add rsp,128 */
    OWL_EMIT(0x58, 0x41, 0x59, 0x41, 0x58, 0x59, 0x5a, 0x5e, 0x5f); /* 173: pop rax r9 r8 rcx rdx rsi rdi */
    OWL_EMIT(0xff, 0x25, OWL_HOOK_TARGET - 188, 0, 0, 0);           /* 182: go: jmp [rip+target] */
#undef OWL_EMIT
    if (p - t != 188) return 0;
    const int32_t rel = (int32_t)tid;
    memcpy(t + 12, &rel, 4);
    if (!tid_slot) memset(t, 0x90, 22); /* any thread */
    memset(t + OWL_HOOK_TARGET, 0, OWL_HOOK_THUNK - OWL_HOOK_TARGET);
    memcpy(t + OWL_HOOK_TARGET, &target, 8);
    return 1;
}
#endif
