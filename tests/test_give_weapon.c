/* OWL 1.4 give-weapon prototype (src/give_weapon.h) on fake guest memory and fake game calls.
 *   clang -std=c11 -O2 -Wall -Wextra -Werror -Isrc tests/test_give_weapon.c -o out/give-weapon-test */
#include "give_weapon.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL: %s (line %d)\n", #x, __LINE__); exit(1); } } while (0)

/* Fake guest: the image's first 0x3d00000 bytes (the globals sit near 0x3cb5150), then a heap. */
enum { IMAGE = 0x3d00000, HEAP = 0x10000 };
static unsigned char *mem;
#define BASE ((uintptr_t)mem)
static int fake_read(uintptr_t address, void *out, size_t size) {
    if (address < BASE || address + size > BASE + IMAGE + HEAP) return 0;
    memcpy(out, (const void *)address, size);
    return 1;
}
static void put64(uintptr_t at, uint64_t v) { memcpy((void *)at, &v, 8); }
static void put32(uintptr_t at, uint32_t v) { memcpy((void *)at, &v, 4); }
static uintptr_t heap(unsigned at) { return BASE + IMAGE + at; }

/* A humanoid entity that gow3_player_entity accepts (local) or rejects (an AI with a controller). */
static uintptr_t entity(unsigned at, int local) {
    const uintptr_t e = heap(at), vt = heap(at + 0x1000), controller = heap(at + 0x1800);
    put64(e, vt);
    put64(vt + 0x140, BASE + 0xa7ab20);
    put64(vt + 0x138, BASE + 0xb67220);
    put64(e + 0x948, controller);
    mem[controller - BASE + 0xa0] = 1;
    mem[controller - BASE + 0xa1] = local ? 0 : 1;
    return e;
}
/* The player list with an AI first, then the player; the player's inventory and the resource. */
static uintptr_t player, resource, item;
static void world(void) {
    memset(mem, 0, IMAGE + HEAP);
    const uintptr_t list = heap(0x100), entries = heap(0x200), ai_entry = heap(0x300), me_entry = heap(0x400);
    put64(BASE + OWL_GIVE_PLAYER_LIST, list);
    put32(list + 0x50, 2);
    put64(list + 0x58, entries);
    put64(entries, ai_entry);
    put64(entries + 8, me_entry);
    put64(ai_entry + 0x90, entity(0x2000, 0));
    player = entity(0x4000, 1);
    put64(me_entry + 0x90, player);
    put64(player + 0xa48, heap(0x7010));
    put64(BASE + OWL_GIVE_RESOURCES, heap(0x7800));
    resource = heap(0x8000);
    const uintptr_t vt = heap(0x8800);
    put64(resource, vt);
    put64(vt + OWL_GIVE_ITEM_SLOT, BASE + 0x123450);
    item = heap(0x9000);
}

/* Fake game calls: what they were given, and what they answer. */
static struct {
    int made, freed, found, methods, owned_calls, added;
    char text[64];
    uintptr_t resources, type, inventory, owned_item, add_entity, add_resource, function;
    uintptr_t find_answer, item_answer, owned_answer;
    int add_answer;
} f;
static void fake_make(void *c, uintptr_t *name, const char *text) {
    (void)c; ++f.made; snprintf(f.text, sizeof(f.text), "%s", text); *name = heap(0xa000);
}
static void fake_free(void *c, uintptr_t *name) { (void)c; ++f.freed; *name = 0; }
static uintptr_t fake_find(void *c, uintptr_t resources, uintptr_t type, uintptr_t *name) {
    (void)c; ++f.found; f.resources = resources; f.type = type;
    CHECK(*name == heap(0xa000));
    return f.find_answer;
}
static uintptr_t fake_method(void *c, uintptr_t object, uintptr_t function) {
    (void)c; ++f.methods; CHECK(object == resource); f.function = function; return f.item_answer;
}
static uintptr_t fake_owned(void *c, uintptr_t inventory, uintptr_t it) {
    (void)c; ++f.owned_calls; f.inventory = inventory; f.owned_item = it; return f.owned_answer;
}
static int fake_add(void *c, uintptr_t e, uintptr_t r) {
    (void)c; ++f.added; f.add_entity = e; f.add_resource = r; return f.add_answer;
}
static OwlGiveResult give(const char *name) {
    const OwlGiveApi api = {fake_read, BASE, NULL, fake_make, fake_free, fake_find, fake_method, fake_owned, fake_add};
    return owl_give_weapon(&api, name);
}
static void answers(void) {
    memset(&f, 0, sizeof(f));
    f.find_answer = resource; f.item_answer = item; f.owned_answer = 0; f.add_answer = 1;
}

static void names(void) {
    CHECK(owl_give_known("VSA_LSR44_AR") == owl_give_names[0]);
    CHECK(owl_give_known("vsa_lsr44_ar") == owl_give_names[0]);
    CHECK(owl_give_known("VSA_LS12_Pistol") && !strcmp(owl_give_known("vsa_ls12_pistol"), "VSA_LS12_Pistol"));
    CHECK(!owl_give_known("VSA_LSR44"));
    CHECK(!owl_give_known("VSA_LSR44_AR_"));
    CHECK(!owl_give_known("VSA_LSR44\x7f""AR"));
    CHECK(!owl_give_known(""));
    CHECK(!owl_give_known(NULL));
    CHECK(!owl_give_known("AmmoResource_VSA_LSR44_AR"));
    CHECK(!strcmp(owl_give_known("hgh_sta61_sr"), "HGH_StA61_SR"));
    CHECK(!strcmp(owl_give_known("HGH_STA61_SR_NONE_ZEYSSX4_SP"), "HGH_StA61_SR_None_ZeyssX4_SP"));
    CHECK(!owl_give_known("HGH_MiniGun_MK2_Mounted"));   /* mounted guns are not on the list */
    CHECK(!owl_give_known("ALL_Deployable_C4"));         /* nor placed items */
    CHECK(!owl_give_known("HGH_StA14_MP"));              /* nor multiplayer files */
    CHECK(OWL_GIVE_NAME_COUNT == 40);
    {   /* GOW3_GIVE_WEAPON as a list */
        const char *l[OWL_GIVE_NAME_COUNT];
        CHECK(owl_give_parse_list("VSA_LSR44_AR", l, OWL_GIVE_NAME_COUNT) == 1 && l[0] == owl_give_names[0]);
        CHECK(owl_give_parse_list("hgh_sta25_smg,VSA_LS36_SG,HGH_StA25_SMG", l, OWL_GIVE_NAME_COUNT) == 2);
        CHECK(!strcmp(l[0], "HGH_StA25_SMG") && !strcmp(l[1], "VSA_LS36_SG")); /* no name twice */
        CHECK(owl_give_parse_list("all", l, OWL_GIVE_NAME_COUNT) == OWL_GIVE_NAME_COUNT && l[39] == owl_give_names[39]);
        CHECK(owl_give_parse_list("HGH_BLR08_RL,ALL", l, OWL_GIVE_NAME_COUNT) == OWL_GIVE_NAME_COUNT &&
              !strcmp(l[0], "HGH_BLR08_RL"));                                   /* the named one first */
        CHECK(owl_give_parse_list("all", l, 3) == 3);                            /* capped */
        CHECK(!owl_give_parse_list("VSA_LSR44_AR,nothing", l, OWL_GIVE_NAME_COUNT)); /* one unknown: none */
        CHECK(!owl_give_parse_list("VSA_LSR44_AR,", l, OWL_GIVE_NAME_COUNT));
        CHECK(!owl_give_parse_list(",VSA_LSR44_AR", l, OWL_GIVE_NAME_COUNT));
        CHECK(!owl_give_parse_list("VSA_LSR44_AR,,VSA_LS36_SG", l, OWL_GIVE_NAME_COUNT));
        CHECK(!owl_give_parse_list("", l, OWL_GIVE_NAME_COUNT) && !owl_give_parse_list(NULL, l, 4));
        CHECK(!owl_give_parse_list("alll", l, OWL_GIVE_NAME_COUNT));
    }
    for (unsigned i = 0; i < OWL_GIVE_NAME_COUNT; ++i) {
        CHECK(owl_give_known(owl_give_names[i]) == owl_give_names[i]); /* and no name twice */
        CHECK(strlen(owl_give_names[i]) < 64);
    }
}

static void code(void) {
    memset(mem, 0, IMAGE);
    CHECK(!owl_give_code_matches(mem, IMAGE));
    for (unsigned i = 0; i < OWL_GIVE_CODE_COUNT; ++i) {
        int pattern[GOW3_SIGNATURE_MAX];
        const unsigned n = gow3_signature_parse(owl_give_code[i].bytes, pattern);
        CHECK(n >= 16);
        for (unsigned k = 0; k < n; ++k) mem[owl_give_code[i].at + k] = (unsigned char)pattern[k];
    }
    CHECK(owl_give_code_matches(mem, IMAGE));
    CHECK(!owl_give_code_matches(mem, OWL_GIVE_ADD + 8)); /* the image ends inside a function */
    CHECK(!owl_give_code_matches(NULL, IMAGE));
    mem[OWL_GIVE_FIND + 20] ^= 1;
    CHECK(!owl_give_code_matches(mem, IMAGE));
}

static void players(void) {
    world();
    CHECK(owl_give_player(BASE, fake_read) == player);
    /* No list (menu), a count out of range, or only AI: no player. */
    const uintptr_t list = heap(0x100);
    put32(list + 0x50, 9);
    CHECK(!owl_give_player(BASE, fake_read));
    put32(list + 0x50, 0);
    CHECK(!owl_give_player(BASE, fake_read));
    put32(list + 0x50, 1);
    CHECK(!owl_give_player(BASE, fake_read));
    put32(list + 0x50, 2);
    put64(heap(0x400) + 0x90, 0);
    CHECK(!owl_give_player(BASE, fake_read));
    put64(BASE + OWL_GIVE_PLAYER_LIST, 0);
    CHECK(!owl_give_player(BASE, fake_read));
    put64(BASE + OWL_GIVE_PLAYER_LIST, BASE + IMAGE + HEAP - 0x10); /* entries past readable memory */
    CHECK(!owl_give_player(BASE, fake_read));
}

static void gives(void) {
    /* The locker's call: found by the game's lookup under the list's spelling, checked, added. */
    world(); answers();
    CHECK(give("vsa_lsr44_ar") == OWL_GIVE_GIVEN);
    CHECK(!strcmp(f.text, "VSA_LSR44_AR"));
    CHECK(f.made == 1 && f.freed == 1 && f.found == 1);
    CHECK(f.resources == heap(0x7800) && f.type == BASE + OWL_GIVE_TYPE);
    CHECK(f.methods == 1 && f.function == BASE + 0x123450);
    CHECK(f.owned_calls == 1 && f.inventory == heap(0x7000) && f.owned_item == item);
    CHECK(f.added == 1 && f.add_entity == player && f.add_resource == resource);

    /* Not a campaign weapon name: the game is never called. */
    world(); answers();
    CHECK(give("AmmoResource_VSA_LSR44_AR") == OWL_GIVE_UNKNOWN_NAME);
    CHECK(give(NULL) == OWL_GIVE_UNKNOWN_NAME);
    CHECK(!f.made && !f.found && !f.added);

    /* No player (menu, loading) or no inventory: nothing called. */
    world(); answers();
    put64(BASE + OWL_GIVE_PLAYER_LIST, 0);
    CHECK(give("VSA_LSR44_AR") == OWL_GIVE_NO_PLAYER);
    CHECK(!f.made && !f.found);
    world(); answers();
    put64(player + 0xa48, 0);
    CHECK(give("VSA_LSR44_AR") == OWL_GIVE_NO_INVENTORY);
    CHECK(!f.made && !f.found);
    world(); answers();
    put64(BASE + OWL_GIVE_RESOURCES, 0);
    CHECK(give("VSA_LSR44_AR") == OWL_GIVE_NOT_LOADED);
    CHECK(!f.made && !f.found);

    /* Not loaded in this level: the game's lookup says null; the name is still freed. */
    world(); answers();
    f.find_answer = 0;
    CHECK(give("VSA_LSR44_AR") == OWL_GIVE_NOT_LOADED);
    CHECK(f.made == 1 && f.freed == 1 && !f.methods && !f.added);

    /* Not an inventory item: no vtable slot, or the slot answers null. */
    world(); answers();
    put64(heap(0x8800) + OWL_GIVE_ITEM_SLOT, 0);
    CHECK(give("VSA_LSR44_AR") == OWL_GIVE_NOT_AN_ITEM);
    CHECK(!f.methods && !f.added);
    world(); answers();
    put64(resource, 0);
    CHECK(give("VSA_LSR44_AR") == OWL_GIVE_NOT_AN_ITEM);
    world(); answers();
    f.item_answer = 0;
    CHECK(give("VSA_LSR44_AR") == OWL_GIVE_NOT_AN_ITEM);
    CHECK(f.methods == 1 && !f.owned_calls && !f.added);

    /* Already owned: not added again. Refused by the game: reported. */
    world(); answers();
    f.owned_answer = heap(0x9500);
    CHECK(give("VSA_LSR44_AR") == OWL_GIVE_ALREADY_OWNED);
    CHECK(!f.added);
    world(); answers();
    f.add_answer = 0;
    CHECK(give("VSA_LSR44_AR") == OWL_GIVE_REFUSED);
    CHECK(f.added == 1);
    for (int r = OWL_GIVE_GIVEN; r <= OWL_GIVE_REFUSED; ++r) CHECK(strcmp(owl_give_result_text((OwlGiveResult)r), "?"));
    CHECK(!strcmp(owl_give_result_text((OwlGiveResult)99), "?"));
}

static void schedule(void) {
    OwlGiveSchedule s = {0};
    CHECK(owl_give_due(&s, 7, 5000000) == 0); /* no shot of the player yet */
    owl_give_note_shot(&s, 7, 10000000);
    CHECK(owl_give_due(&s, 8, 20000000) == 0); /* another thread: never there */
    CHECK(owl_give_due(&s, 7, 11000000) == 0); /* one second after the shot */
    CHECK(owl_give_due(&s, 7, 9000000) == 0);  /* a clock behind the shot */
    CHECK(owl_give_due(&s, 7, 12000000) == 1);
    owl_give_note_shot(&s, 7, 12500000);       /* still firing: wait again */
    CHECK(owl_give_due(&s, 7, 13000000) == 0);
    CHECK(owl_give_due(&s, 7, 14600000) == 1);
    s.done = 1;
    CHECK(owl_give_due(&s, 7, 99000000) == -1);
    OwlGiveSchedule z = {0};
    owl_give_note_shot(&z, 3, 0);              /* a zero clock still counts as a shot */
    CHECK(z.shot_us == 1);
}

/* GOW3_GIVE_COUNT's thunk, run for real on Windows: counts only the chosen thread's calls, keeps
 * the return address, and passes arguments and the result through. */
#ifdef _WIN32
#include <windows.h>
typedef __attribute__((sysv_abi)) long (*Six)(long, long, long, long, long, long);
static __attribute__((sysv_abi)) long six(long a, long b, long c, long d, long e, long f) {
    return a + 10 * b + 100 * c + 1000 * d + 10000 * e + 100000 * f;
}
static __attribute__((noinline)) long call_six(Six f) { volatile long r = f(1, 2, 3, 4, 5, 6); return r; }
#endif
static void count_thunk(void) {
    unsigned char t[OWL_COUNT_THUNK];
    CHECK(!owl_count_thunk(t, 0x100000000ull, 0x10, 0x1234)); /* tid slot out of rel32 range */
    CHECK(owl_count_thunk(t, 0x1000, 0x800, 0x1234));
    CHECK(t[0] == 0x65 && t[16] == 0x75 && t[36] == 0xff && t[37] == 0x25);
    int32_t rel;
    memcpy(&rel, t + 12, 4);
    CHECK(rel == 0x800 - 0x1010);
    uint64_t target;
    memcpy(&target, t + OWL_COUNT_TARGET, 8);
    CHECK(target == 0x1234);
#ifdef _WIN32
    unsigned char *area = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    CHECK(area);
    unsigned char *thunk = area + 64;
    CHECK(owl_count_thunk(thunk, (uintptr_t)thunk, (uintptr_t)area, (uintptr_t)six));
    const uint64_t me = GetCurrentThreadId(), other = me + 4;
    memcpy(area, &other, 8);
    Six f = (Six)(void *)thunk;
    CHECK(call_six(f) == 654321);
    uint64_t calls, ret;
    memcpy(&calls, thunk + OWL_COUNT_CALLS, 8);
    CHECK(calls == 0);
    memcpy(area, &me, 8);
    CHECK(call_six(f) == 654321);
    CHECK(call_six(f) == 654321);
    memcpy(&calls, thunk + OWL_COUNT_CALLS, 8);
    memcpy(&ret, thunk + OWL_COUNT_RET, 8);
    CHECK(calls == 2);
    CHECK(ret > (uintptr_t)call_six && ret < (uintptr_t)call_six + 256);
    VirtualFree(area, 0, MEM_RELEASE);
#endif
}

#ifdef _WIN32
typedef __attribute__((sysv_abi)) double (*Mixed)(long, long, long, long, long, long, double, double);
static __attribute__((sysv_abi)) double mixed(long a, long b, long c, long d, long e, long f, double x, double y) {
    return (double)(a + 10 * b + 100 * c + 1000 * d + 10000 * e + 100000 * f) + x * 2 + y * 4;
}
static __attribute__((noinline)) double call_mixed(Mixed f) { volatile double r = f(1, 2, 3, 4, 5, 6, 0.5, 0.25); return r; }
static unsigned char *hook_armed;
static uintptr_t hook_ret;
static int hook_calls;
static volatile double sink;
static __attribute__((sysv_abi, noinline)) void hook(uintptr_t ret) {
    ++hook_calls;
    hook_ret = ret;
    char text[64]; /* clobbers argument registers and xmm through a real call */
    snprintf(text, sizeof(text), "%f %d %s", sink * 3.0 + 7.0, hook_calls, "x");
    sink = (double)strlen(text);
    *hook_armed = 0;
}
#endif
static void hook_thunk(void) {
    unsigned char t[OWL_HOOK_THUNK];
    CHECK(!owl_hook_thunk(t, 0x100000000ull, 0x10, 0x1234, 0x5678));
    CHECK(owl_hook_thunk(t, 0x1000, 0x800, 0x1234, 0x5678));
    CHECK(owl_hook_thunk(t, 0x100000000ull, 0, 0x1234, 0x5678) && t[0] == 0x90 && t[21] == 0x90 && t[22] == 0x80);
    CHECK(owl_hook_thunk(t, 0x1000, 0x800, 0x1234, 0x5678));
    CHECK(t[182] == 0xff && t[183] == 0x25 && t[116] == 0x41 && t[118] == 0xd3);
#ifdef _WIN32
    unsigned char *area = VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    CHECK(area);
    unsigned char *thunk = area + 64;
    CHECK(owl_hook_thunk(thunk, (uintptr_t)thunk, (uintptr_t)area, (uintptr_t)mixed, (uintptr_t)hook));
    hook_armed = thunk + OWL_HOOK_ARMED;
    Mixed f = (Mixed)(void *)thunk;
    const double want = 654321.0 + 1.0 + 1.0;
    const uint64_t me = GetCurrentThreadId(), other = me + 4;
    memcpy(area, &other, 8);
    *hook_armed = 1;
    CHECK(call_mixed(f) == want && hook_calls == 0); /* other thread */
    memcpy(area, &me, 8);
    *hook_armed = 0;
    CHECK(call_mixed(f) == want && hook_calls == 0); /* not armed */
    *hook_armed = 1;
    CHECK(call_mixed(f) == want && hook_calls == 1); /* armed: the hook runs, the call is unchanged */
    CHECK(hook_ret > (uintptr_t)call_mixed && hook_ret < (uintptr_t)call_mixed + 256);
    CHECK(*hook_armed == 0);
    CHECK(call_mixed(f) == want && hook_calls == 1); /* the hook disarmed itself */
    CHECK(owl_hook_thunk(thunk, (uintptr_t)thunk, 0, (uintptr_t)mixed, (uintptr_t)hook)); /* any thread */
    memcpy(area, &other, 8);
    *hook_armed = 1;
    CHECK(call_mixed(f) == want && hook_calls == 2 && *hook_armed == 0);
    VirtualFree(area, 0, MEM_RELEASE);
#endif
}

int main(void) {
    mem = calloc(1, IMAGE + HEAP);
    CHECK(mem);
    names();
    code();
    players();
    gives();
    schedule();
    count_thunk();
    hook_thunk();
    free(mem);
    puts("PASS: give weapon prototype");
    return 0;
}
