/* OWL DualSense: per-weapon-model trigger table (src/pad_trigger_table.h) with a fake pad.
 *   clang -std=c11 -O2 -Wall -Wextra -Werror -Isrc tests/test_pad_trigger_table.c -o out/pad-trigger-table-test */
#include "pad_trigger_table.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL: %s (line %d)\n", #x, __LINE__); exit(1); } } while (0)

static const char *const names_0181[] = {
    "AmmoResource_ALL_Deployable_C4", "AmmoResource_ALL_Deployable_LaserTripMine_MP", "AmmoResource_ALL_Grenade_EPulse",
    "AmmoResource_ALL_Grenade_HighExplosive", "AmmoResource_Buckshot_HGH_VC30_SG", "AmmoResource_DLC_LS12_SMG_MP_Normal",
    "AmmoResource_HGH_BLR08_RL", "AmmoResource_HGH_MiniGun_MK2_AI", "AmmoResource_HGH_MiniGun_MK2_Mounted_SP",
    "AmmoResource_HGH_MiniGun_MK2_SP", "AmmoResource_HGH_Minigun_MK2_MP", "AmmoResource_HGH_Pnv06_SC",
    "AmmoResource_HGH_StA19_Pistol", "AmmoResource_HGH_StA25_SMG", "AmmoResource_HGH_StA47_AR", "AmmoResource_HGH_StA4_LMG",
    "AmmoResource_HGH_StA59B_AR", "AmmoResource_HGH_StA61_SR", "AmmoResource_HGH_Sta14_MP", "AmmoResource_HGH_VC101_SR_MP",
    "AmmoResource_HGH_VC15_SG", "AmmoResource_ISA_M82G_AR", "AmmoResource_ISA_M82_AR_MP_Low",
    "AmmoResource_SecFire_Flamethrower", "AmmoResource_SecFire_Grenade_Cluster", "AmmoResource_SecFire_Grenade_HE",
    "AmmoResource_SecFire_Grenade_Mobilemine_MP_Low", "AmmoResource_SecFire_HomingRocket", "AmmoResource_SecFire_Shotgun",
    "AmmoResource_SecFire_Shotgun_Buckshot", "AmmoResource_SecFire_Shotgun_Incendiary_MP", "AmmoResource_VSA_LS12_Pistol",
    "AmmoResource_VSA_LS21_SMG", "AmmoResource_VSA_LS36_SG_MP", "AmmoResource_VSA_LS70_SR", "AmmoResource_VSA_LSR44_AR",
    "AmmoResource_VSA_LSR44_AR_MP_High", "AmmoResource_VSA_M55_AR", "AmmoResource_VSA_M6_Revolver"};
static const char *const keys_0181[] = {
    "all_deployable_c4", "all_deployable_lasertripmine", "all_grenade_epulse", "all_grenade_highexplosive",
    "buckshot_vc30_sg", "ls12_smg", "blr08_rl", "minigun_mk2", "minigun_mk2", "minigun_mk2", "minigun_mk2", "pnv06_sc",
    "sta19_pistol", "sta25_smg", "sta47_ar", "sta4_lmg", "sta59b_ar", "sta61_sr", "sta14", "vc101_sr", "vc15_sg",
    "m82g_ar", "m82_ar", "secfire_flamethrower", "secfire_grenade_cluster", "secfire_grenade_he",
    "secfire_grenade_mobilemine", "secfire_homingrocket", "secfire_shotgun", "secfire_shotgun_buckshot",
    "secfire_shotgun_incendiary", "ls12_pistol", "ls21_smg", "ls36_sg", "ls70_sr", "lsr44_ar", "lsr44_ar", "m55_ar",
    "m6_revolver"};

/* "all_*" (thrown or placed) are ignored by pad_weapon.h before the table is asked; the "all" word
 * is kept in their key on purpose, so a file row can never catch them by accident as a gun. */
static void test_model_keys(void) {
    CHECK(sizeof(names_0181) / sizeof(names_0181[0]) == sizeof(keys_0181) / sizeof(keys_0181[0]));
    char key[OWL_TRIGGER_KEY_SIZE];
    for (size_t i = 0; i < sizeof(names_0181) / sizeof(names_0181[0]); ++i) {
        CHECK(owl_weapon_model_key(names_0181[i], key, sizeof(key)));
        if (strcmp(key, keys_0181[i])) fprintf(stderr, "%s -> %s (want %s)\n", names_0181[i], key, keys_0181[i]);
        CHECK(!strcmp(key, keys_0181[i]));
    }
    CHECK(!owl_weapon_model_key("", key, sizeof(key)) && key[0] == 0);
    CHECK(!owl_weapon_model_key(NULL, key, sizeof(key)) && key[0] == 0);
    CHECK(!owl_weapon_model_key("AmmoResource_", key, sizeof(key)) && key[0] == 0);
    CHECK(!owl_weapon_model_key("AmmoResource_HGH_MP", key, sizeof(key)) && key[0] == 0); /* only skipped words */
    CHECK(!owl_weapon_model_key("Weapon_StA25", key, sizeof(key)));
    char small[8];
    CHECK(!owl_weapon_model_key("AmmoResource_HGH_StA59B_AR", small, sizeof(small)) && small[0] == 0); /* too long */
    CHECK(owl_weapon_model_key("AmmoResource_HGH_StA25_SMG", small, sizeof(small)) == 0);
    char nine[10];
    CHECK(owl_weapon_model_key("AmmoResource_HGH_StA25_SMG", nine, sizeof(nine)) && !strcmp(nine, "sta25_smg"));
}

/* Without a row of its own a gun feels exactly as owl-1.4's "Per weapon" (owl_trigger_blocks). */
static void test_class_rows_match_14(void) {
    OwlTriggerTable t;
    owl_trigger_table_defaults(&t);
    static const char *const unlisted[OWL_WEAPON_COUNT] = {
        "", "AmmoResource_HGH_StA47_AR", "AmmoResource_HGH_StA25_SMG", "AmmoResource_HGH_StA4_LMG",
        "AmmoResource_HGH_StA19_Pistol", "AmmoResource_HGH_VC15_SG", "AmmoResource_VSA_LS70_SR",
        "AmmoResource_HGH_BLR08_RL", "AmmoResource_SecFire_Flamethrower", ""};
    static const int rates[] = {0, 1, 3, 4, 11, 30, 45};
    for (int w = 0; w < OWL_WEAPON_COUNT; ++w)
        for (int level = -1; level <= 4; ++level)
            for (size_t r = 0; r < sizeof(rates) / sizeof(rates[0]); ++r)
                for (int named = 0; named < 2; ++named) {
                    uint8_t want_r[DS_TRIGGER_SIZE], want_l[DS_TRIGGER_SIZE], got_r[DS_TRIGGER_SIZE], got_l[DS_TRIGGER_SIZE];
                    owl_trigger_blocks(w, level, rates[r], want_r, want_l);
                    const char *row = owl_table_trigger_blocks(&t, named ? unlisted[w] : "", w, level, rates[r], got_r, got_l);
                    CHECK(row == NULL);
                    if (memcmp(want_r, got_r, DS_TRIGGER_SIZE) || memcmp(want_l, got_l, DS_TRIGGER_SIZE))
                        fprintf(stderr, "class %s level %d rate %d named %d differs\n", owl_weapon_class_names[w], level,
                                rates[r], named);
                    CHECK(!memcmp(want_r, got_r, DS_TRIGGER_SIZE));
                    CHECK(!memcmp(want_l, got_l, DS_TRIGGER_SIZE));
                }
    /* Out-of-range classes are taken as unknown. */
    uint8_t a[DS_TRIGGER_SIZE], b[DS_TRIGGER_SIZE], c[DS_TRIGGER_SIZE], d[DS_TRIGGER_SIZE];
    owl_trigger_blocks(OWL_WEAPON_UNKNOWN, 2, 0, a, b);
    owl_table_trigger_blocks(&t, "", 99, 2, 0, c, d);
    CHECK(!memcmp(a, c, DS_TRIGGER_SIZE) && !memcmp(b, d, DS_TRIGGER_SIZE));
    owl_table_trigger_blocks(&t, "", -3, 2, 0, c, d);
    CHECK(!memcmp(a, c, DS_TRIGGER_SIZE) && !memcmp(b, d, DS_TRIGGER_SIZE));
}

/* Every built-in part gives a real effect (not the "off" a bad value turns into) at each level,
 * with strengths that never fall from Light to Strong. */
static void test_builtin_rows_valid(void) {
    OwlTriggerTable t;
    owl_trigger_table_defaults(&t);
    CHECK(t.count == OWL_TRIGGER_CLASS_ROWS + OWL_TRIGGER_MODEL_ROWS && t.count <= OWL_TRIGGER_ROWS);
    CHECK(OWL_TRIGGER_CLASS_ROWS == OWL_WEAPON_COUNT);
    for (int i = 0; i < t.count; ++i) {
        CHECK(owl_ts_valid_key(t.rows[i].key));
        for (int j = 0; j < i; ++j) CHECK(strcmp(t.rows[i].key, t.rows[j].key));
        const OwlTriggerSpec *parts[3] = {&t.rows[i].r2, &t.rows[i].l2, &t.rows[i].fire};
        for (int p = 0; p < 3; ++p) {
            const OwlTriggerSpec *s = parts[p];
            if (s->mode == OWL_TS_KEEP) { CHECK(strncmp(t.rows[i].key, "class:", 6)); continue; }
            if (s->mode == OWL_TS_OFF) { CHECK(p == 2); continue; } /* only "no fire buzz" may be off */
            for (int level = 1; level <= 3; ++level) {
                uint8_t block[DS_TRIGGER_SIZE];
                owl_trigger_spec_block(s, level, 11, block);
                const uint8_t want = s->mode == OWL_TS_FEEDBACK ? DS_MODE_FEEDBACK
                                     : s->mode == OWL_TS_WEAPON  ? DS_MODE_WEAPON
                                                                 : DS_MODE_VIBRATION;
                if (block[0] != want) fprintf(stderr, "row %s part %d level %d is off\n", t.rows[i].key, p, level);
                CHECK(block[0] == want);
                if (level > 1) CHECK(s->strength[level - 1] >= s->strength[level - 2]);
            }
        }
        /* Every model row names a 01.81 gun (or one mode of it). */
        if (strncmp(t.rows[i].key, "class:", 6)) {
            char model[OWL_TRIGGER_KEY_SIZE];
            snprintf(model, sizeof(model), "%s", t.rows[i].key);
            char *colon = strchr(model, ':');
            if (colon) *colon = 0;
            int found = 0;
            for (size_t k = 0; k < sizeof(keys_0181) / sizeof(keys_0181[0]); ++k) found |= !strcmp(keys_0181[k], model);
            CHECK(found);
        }
    }
}

static void test_model_rows(void) {
    OwlTriggerTable t;
    owl_trigger_table_defaults(&t);
    uint8_t r[DS_TRIGGER_SIZE], l[DS_TRIGGER_SIZE], want[DS_TRIGGER_SIZE], cr[DS_TRIGGER_SIZE], cl[DS_TRIGGER_SIZE];
    /* M6 revolver (class pistol): its own long pull on R2, the class's L2. */
    const char *row = owl_table_trigger_blocks(&t, "AmmoResource_VSA_M6_Revolver", OWL_WEAPON_PISTOL, 2, 0, r, l);
    CHECK(row && !strcmp(row, "m6_revolver"));
    ds_effect_weapon(want, 3, 7, 5);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    owl_trigger_blocks(OWL_WEAPON_PISTOL, 2, 0, cr, cl);
    CHECK(!memcmp(l, cl, DS_TRIGGER_SIZE));
    /* LSR44: the rifle class normally, its own break in the charged mode (class sniper). */
    row = owl_table_trigger_blocks(&t, "AmmoResource_VSA_LSR44_AR", OWL_WEAPON_RIFLE, 3, 0, r, l);
    CHECK(row == NULL);
    owl_trigger_blocks(OWL_WEAPON_RIFLE, 3, 0, cr, cl);
    CHECK(!memcmp(r, cr, DS_TRIGGER_SIZE) && !memcmp(l, cl, DS_TRIGGER_SIZE));
    row = owl_table_trigger_blocks(&t, "AmmoResource_VSA_LSR44_AR_MP_High", OWL_WEAPON_SNIPER, 3, 0, r, l);
    CHECK(row && !strcmp(row, "lsr44_ar:sniper"));
    ds_effect_weapon(want, 5, 8, 8);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    owl_trigger_blocks(OWL_WEAPON_SNIPER, 3, 0, cr, cl);
    CHECK(!memcmp(l, cl, DS_TRIGGER_SIZE)); /* the sniper's aim pull */
    /* Minigun (class lmg): heavy wall at rest, its own buzz while firing at the fire rate. */
    owl_table_trigger_blocks(&t, "AmmoResource_HGH_MiniGun_MK2_SP", OWL_WEAPON_LMG, 1, 0, r, l);
    ds_effect_feedback(want, 1, 4);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    owl_table_trigger_blocks(&t, "AmmoResource_HGH_MiniGun_MK2_SP", OWL_WEAPON_LMG, 1, 18, r, l);
    ds_effect_vibration(want, 2, 4, 18);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    owl_table_trigger_blocks(&t, "AmmoResource_HGH_MiniGun_MK2_SP", OWL_WEAPON_LMG, 1, 90, r, l);
    ds_effect_vibration(want, 2, 4, 30); /* clamped like owl-1.4 */
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    /* StA-14: its crisp break whatever the class (rifle or, once learned, pistol); no buzz. */
    owl_table_trigger_blocks(&t, "AmmoResource_HGH_Sta14_MP", OWL_WEAPON_RIFLE, 2, 9, r, l);
    ds_effect_weapon(want, 4, 5, 4);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    /* VC30 buckshot keeps the shotgun's fire part (none) and L2. */
    owl_table_trigger_blocks(&t, "AmmoResource_Buckshot_HGH_VC30_SG", OWL_WEAPON_SHOTGUN, 3, 7, r, l);
    ds_effect_weapon(want, 3, 6, 8);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    /* Level 0 and out of range: both off, whatever the row. */
    owl_table_trigger_blocks(&t, "AmmoResource_VSA_M6_Revolver", OWL_WEAPON_PISTOL, 0, 0, r, l);
    ds_effect_off(want);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE) && !memcmp(l, want, DS_TRIGGER_SIZE));
    owl_table_trigger_blocks(&t, "AmmoResource_VSA_M6_Revolver", OWL_WEAPON_PISTOL, 4, 0, r, l);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE) && !memcmp(l, want, DS_TRIGGER_SIZE));
}

static int parse(OwlTriggerTable *t, const char *text, int *bad, int *bad_count) {
    owl_trigger_table_defaults(t);
    return owl_trigger_table_parse(t, text, strlen(text), bad, 32, bad_count);
}

static void test_file(void) {
    OwlTriggerTable t;
    int bad[32], bad_count;
    uint8_t r[DS_TRIGGER_SIZE], l[DS_TRIGGER_SIZE], want[DS_TRIGGER_SIZE], cr[DS_TRIGGER_SIZE], cl[DS_TRIGGER_SIZE];

    /* Empty file and comments: the built-in table. */
    CHECK(parse(&t, "", bad, &bad_count) == 0 && bad_count == 0);
    CHECK(parse(&t, "# nothing\r\n\r\n   # still nothing\n", bad, &bad_count) == 0 && bad_count == 0);
    CHECK(t.count == OWL_TRIGGER_CLASS_ROWS + OWL_TRIGGER_MODEL_ROWS);

    /* A model row over a built-in one: only the parts given change; CRLF, case and comments. */
    const char *text =
        "# tuning\r\n"
        "M6_Revolver = Weapon 4 8 2 3 4 ; ; # lighter\r\n"
        "sta25_smg = feedback 1 1 1 2 ; feedback 0 1 1 1 ; vibration 4 1 2 3 0\n"
        "class:shotgun = weapon 2 5 3 4 5\n"
        "lsr44_ar:sniper = ; feedback 3 3 4 5\n"
        "pnv06_sc = off ; ; \n";
    CHECK(parse(&t, text, bad, &bad_count) == 5 && bad_count == 0);
    owl_table_trigger_blocks(&t, "AmmoResource_VSA_M6_Revolver", OWL_WEAPON_PISTOL, 3, 0, r, l);
    ds_effect_weapon(want, 4, 8, 4);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    owl_trigger_blocks(OWL_WEAPON_PISTOL, 3, 0, cr, cl);
    CHECK(!memcmp(l, cl, DS_TRIGGER_SIZE));
    /* A new model row (StA25 had none). */
    const char *row = owl_table_trigger_blocks(&t, "AmmoResource_HGH_StA25_SMG", OWL_WEAPON_SMG, 2, 0, r, l);
    CHECK(row && !strcmp(row, "sta25_smg"));
    ds_effect_feedback(want, 1, 1);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    ds_effect_feedback(want, 0, 1);
    CHECK(!memcmp(l, want, DS_TRIGGER_SIZE));
    owl_table_trigger_blocks(&t, "AmmoResource_HGH_StA25_SMG", OWL_WEAPON_SMG, 3, 12, r, l);
    ds_effect_vibration(want, 4, 3, 12);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    /* A class row: every shotgun without its own row; the VC30's own R2 stays. */
    owl_table_trigger_blocks(&t, "AmmoResource_HGH_VC15_SG", OWL_WEAPON_SHOTGUN, 1, 0, r, l);
    ds_effect_weapon(want, 2, 5, 3);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    owl_table_trigger_blocks(&t, "AmmoResource_Buckshot_HGH_VC30_SG", OWL_WEAPON_SHOTGUN, 1, 0, r, l);
    ds_effect_weapon(want, 3, 6, 5);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    /* Only L2 of the LSR44's charged mode. */
    owl_table_trigger_blocks(&t, "AmmoResource_VSA_LSR44_AR", OWL_WEAPON_SNIPER, 2, 0, r, l);
    ds_effect_weapon(want, 5, 8, 6);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    ds_effect_feedback(want, 3, 4);
    CHECK(!memcmp(l, want, DS_TRIGGER_SIZE));
    /* "off" on R2 frees it. */
    owl_table_trigger_blocks(&t, "AmmoResource_HGH_Pnv06_SC", OWL_WEAPON_SNIPER, 2, 0, r, l);
    ds_effect_off(want);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));

    /* Bad lines are skipped, by number; the good ones around them still count. */
    const char *bad_text =
        "sta47_ar = feedback 3 2 3 5\n"            /* 1 ok */
        "no equals sign\n"                          /* 2 */
        "sta47_ar = pull 3 2 3 5\n"                 /* 3 unknown word */
        "sta47_ar = feedback 3 2 3 9\n"             /* 4 strength 9 */
        "sta47_ar = feedback 10 2 3 5\n"            /* 5 position 10 */
        "sta47_ar = weapon 5 5 2 3 4\n"             /* 6 end not after start */
        "sta47_ar = weapon 1 5 2 3 4\n"             /* 7 start below 2 */
        "sta47_ar = vibration 3 1 2 3 0\n"          /* 8 hz 0 outside the fire part */
        "sta47_ar = ; ; vibration 3 1 2 3 256\n"    /* 9 hz 256 */
        "sta47_ar = feedback 3 2 3\n"               /* 10 a number missing */
        "sta47_ar = feedback 3 2 3 5 6\n"           /* 11 a number too many */
        "sta47_ar = feedback 3 2 3 5 ; ; ; off\n"   /* 12 four parts */
        "StA 47 = feedback 3 2 3 5\n"               /* 13 space in the key */
        "sta47_ar:boss = feedback 3 2 3 5\n"        /* 14 not a class */
        "class:revolver = feedback 3 2 3 5\n"       /* 15 not a class */
        "class:rifle = ; ;\n"                       /* 16 a class row that gives nothing */
        "sta47_ar = feedback -1 2 3 5\n"            /* 17 negative */
        "sta47_ar = feedback 3x 2 3 5\n"            /* 18 not a number */
        " = feedback 3 2 3 5\n"                     /* 19 no key */
        "sta47_ar = ; ; vibration 3 1 2 3 0   # fire at the gun's rate\n"; /* 20 ok */
    CHECK(parse(&t, bad_text, bad, &bad_count) == 2);
    CHECK(bad_count == 18);
    for (int i = 0; i < 18; ++i) CHECK(bad[i] == i + 2);
    /* A long key (39 characters fits, 40 does not). */
    CHECK(parse(&t, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa = feedback 3 2 3 5\n", bad, &bad_count) == 1);
    CHECK(parse(&t, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa = feedback 3 2 3 5\n", bad, &bad_count) == 0 && bad_count == 1);
    /* A full table refuses new keys but still changes existing ones. */
    char many[8192] = "";
    for (int i = 0; i < OWL_TRIGGER_ROWS; ++i) {
        char line[64];
        snprintf(line, sizeof(line), "extra%d = feedback 3 2 3 5\n", i);
        strcat(many, line);
    }
    strcat(many, "m6_revolver = feedback 0 8 8 8\n");
    const int room = OWL_TRIGGER_ROWS - OWL_TRIGGER_CLASS_ROWS - OWL_TRIGGER_MODEL_ROWS;
    CHECK(parse(&t, many, bad, &bad_count) == room + 1);
    CHECK(bad_count == OWL_TRIGGER_ROWS - room && t.count == OWL_TRIGGER_ROWS);
    owl_table_trigger_blocks(&t, "AmmoResource_VSA_M6_Revolver", OWL_WEAPON_PISTOL, 1, 0, r, l);
    ds_effect_feedback(want, 0, 8);
    CHECK(!memcmp(r, want, DS_TRIGGER_SIZE));
    /* No newline at the end; a NUL in the text ends nothing (length counts). */
    CHECK(parse(&t, "sta47_ar = feedback 3 2 3 5", bad, &bad_count) == 1 && bad_count == 0);
}

/* A fake pad: what owl_trigger_should_send lets through, as runtime_pad_ds5.c sends it. */
typedef struct {
    int packets;
    uint8_t last[DS_EFFECTS_SIZE];
} FakePad;

static void tick(OwlTriggerSender *s, FakePad *pad, int pad_id, const OwlTriggerTable *t, const char *name, int weapon,
                 int level, int firing_hz) {
    uint8_t packet[DS_EFFECTS_SIZE];
    if (level > 0) {
        uint8_t r[DS_TRIGGER_SIZE], l[DS_TRIGGER_SIZE];
        owl_table_trigger_blocks(t, name, weapon, level, firing_hz, r, l);
        ds_triggers_packet(packet, r, l);
    } else {
        ds_trigger_packet(packet, level);
    }
    if (owl_trigger_should_send(s, pad_id, packet, level)) {
        ++pad->packets;
        memcpy(pad->last, packet, DS_EFFECTS_SIZE);
    }
}

static void test_fake_pad(void) {
    OwlTriggerTable t;
    owl_trigger_table_defaults(&t);
    OwlTriggerSender s;
    memset(&s, 0, sizeof(s));
    FakePad pad;
    memset(&pad, 0, sizeof(pad));
    const char *rifle = "AmmoResource_VSA_LSR44_AR", *revolver = "AmmoResource_VSA_M6_Revolver";
    /* Setting off at start: nothing is sent (a pad starts free). */
    for (int i = 0; i < 5; ++i) tick(&s, &pad, 1, &t, rifle, OWL_WEAPON_RIFLE, 0, 0);
    CHECK(pad.packets == 0);
    /* Medium: one packet, then nothing while it stays the same. */
    for (int i = 0; i < 100; ++i) tick(&s, &pad, 1, &t, rifle, OWL_WEAPON_RIFLE, 2, 0);
    CHECK(pad.packets == 1);
    CHECK(pad.last[0] == (DS_ENABLE_RIGHT_TRIGGER | DS_ENABLE_LEFT_TRIGGER));
    CHECK(pad.last[DS_RIGHT_TRIGGER] == DS_MODE_FEEDBACK && pad.last[DS_LEFT_TRIGGER] == DS_MODE_FEEDBACK);
    for (int i = 1; i < DS_EFFECTS_SIZE; ++i)
        if (i < DS_RIGHT_TRIGGER || i >= DS_LEFT_TRIGGER + DS_TRIGGER_SIZE) CHECK(pad.last[i] == 0); /* nothing else */
    /* Firing: the buzz, and a change of rate is a new packet; stopping goes back. */
    tick(&s, &pad, 1, &t, rifle, OWL_WEAPON_RIFLE, 2, 11);
    tick(&s, &pad, 1, &t, rifle, OWL_WEAPON_RIFLE, 2, 11);
    CHECK(pad.packets == 2 && pad.last[DS_RIGHT_TRIGGER] == DS_MODE_VIBRATION && pad.last[DS_RIGHT_TRIGGER + 9] == 11);
    tick(&s, &pad, 1, &t, rifle, OWL_WEAPON_RIFLE, 2, 12);
    CHECK(pad.packets == 3 && pad.last[DS_RIGHT_TRIGGER + 9] == 12);
    tick(&s, &pad, 1, &t, rifle, OWL_WEAPON_RIFLE, 2, 0);
    CHECK(pad.packets == 4 && pad.last[DS_RIGHT_TRIGGER] == DS_MODE_FEEDBACK);
    /* Another gun: its own feel, once. */
    tick(&s, &pad, 1, &t, revolver, OWL_WEAPON_PISTOL, 2, 0);
    tick(&s, &pad, 1, &t, revolver, OWL_WEAPON_PISTOL, 2, 0);
    CHECK(pad.packets == 5 && pad.last[DS_RIGHT_TRIGGER] == DS_MODE_WEAPON);
    /* The pad reconnects (new id): sent again. */
    tick(&s, &pad, 2, &t, revolver, OWL_WEAPON_PISTOL, 2, 0);
    CHECK(pad.packets == 6);
    /* Setting off (or the OWL menu opened): both triggers freed, once. */
    tick(&s, &pad, 2, &t, revolver, OWL_WEAPON_PISTOL, 0, 0);
    tick(&s, &pad, 2, &t, revolver, OWL_WEAPON_PISTOL, 0, 0);
    CHECK(pad.packets == 7 && pad.last[DS_RIGHT_TRIGGER] == DS_MODE_OFF && pad.last[DS_LEFT_TRIGGER] == DS_MODE_OFF);
    /* A new pad while off: nothing. */
    tick(&s, &pad, 3, &t, revolver, OWL_WEAPON_PISTOL, 0, 0);
    CHECK(pad.packets == 7);
}

int main(void) {
    test_model_keys();
    test_class_rows_match_14();
    test_builtin_rows_valid();
    test_model_rows();
    test_file();
    test_fake_pad();
    puts("pad-trigger-table-test: ok");
    return 0;
}
