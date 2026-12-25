/* SPDX-License-Identifier: GPL-2.0-or-later */
/* OWL: DualSense adaptive triggers per weapon MODEL, table-driven (setting adaptive_trigger_style
 * = model). Pure code, unit tested (tests/test_pad_trigger_table.c).
 *
 * The game is a DualShock 4 game: it has no trigger API (it imports scePadSetVibration and
 * scePadSetLightBar only), so every trigger feel here is an OWL addition with no original to match.
 * src/pad_weapon.h knows the player's gun from its shot (the AmmoResource's Name, e.g.
 * "AmmoResource_VSA_LSR44_AR") and gives it one of nine classes; owl-1.4's "Per weapon" style has
 * one feel per class. This table adds:
 *
 * 1. A model key from the AmmoResource Name: lower case, without "AmmoResource_", the faction
 *    (HGH, VSA, ISA, DLC) and the variant words (MP, High, Low, Normal, AI, SP, Mounted):
 *    "AmmoResource_VSA_LSR44_AR_MP_High" -> "lsr44_ar", "AmmoResource_Buckshot_HGH_VC30_SG" ->
 *    "buckshot_vc30_sg", "AmmoResource_SecFire_Grenade_HE" -> "secfire_grenade_he".
 * 2. Rows looked up in this order: "<key>:<class>" (one mode of a gun: the LSR44's charged shot is
 *    class sniper, "lsr44_ar:sniper"), then "<key>", then "class:<class>". The class rows give
 *    exactly owl-1.4's bytes (tested against owl_trigger_blocks), so a gun without a row of its own
 *    feels as before.
 * 3. An optional text file (user/dualsense-triggers.ini) whose rows replace the built-in ones,
 *    read again when it changes, so the feel can be tuned while playing:
 *        # key = R2 ; L2 ; R2 while an automatic fires     (a part left empty keeps the built-in one)
 *        m6_revolver = weapon 4 7 3 5 7 ; ;
 *        class:shotgun = weapon 3 6 4 6 8 ; feedback 2 1 2 3 ; off
 *    A part is "off", "feedback POS S1 S2 S3", "weapon START END S1 S2 S3" or
 *    "vibration POS S1 S2 S3 HZ" (S1..S3 = strength at Light / Medium / Strong, 1..8; POS 0..9;
 *    START 2..7 < END <= 8; HZ 1..255, or 0 in the fire part = follow the gun's fire rate).
 *    Bad lines are skipped and reported by number; nothing else changes.
 *
 * The built-in model rows are first guesses from the kind of gun (a revolver's long double-action
 * pull, a minigun's heavy wall, a pump shotgun's hard break); how they feel needs a real pad. */
#ifndef OWL_PAD_TRIGGER_TABLE_H
#define OWL_PAD_TRIGGER_TABLE_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pad_dualsense.h"
#include "pad_weapon.h"

enum { OWL_TS_KEEP, OWL_TS_OFF, OWL_TS_FEEDBACK, OWL_TS_WEAPON, OWL_TS_VIBRATION };
enum { OWL_TRIGGER_KEY_SIZE = 40, OWL_TRIGGER_ROWS = 64 };

/* One trigger's feel at the three levels. KEEP: not given (take the next row's). */
typedef struct {
    uint8_t mode;        /* OWL_TS_* */
    uint8_t start, end;  /* feedback / vibration: the position; weapon: the wall and where it gives way */
    uint8_t strength[3]; /* Light, Medium, Strong (1..8) */
    uint8_t hz;          /* vibration; in the fire part 0 = the gun's fire rate (4..30 Hz) */
} OwlTriggerSpec;

typedef struct {
    char key[OWL_TRIGGER_KEY_SIZE]; /* "lsr44_ar", "lsr44_ar:sniper", "class:rifle" */
    OwlTriggerSpec r2, l2;
    OwlTriggerSpec fire;            /* R2 while the player's automatic gun fires; OFF: keep r2 */
} OwlTriggerProfile;

typedef struct {
    OwlTriggerProfile rows[OWL_TRIGGER_ROWS];
    int count;
} OwlTriggerTable;

#define OWL_TS(m, a, b, s1, s2, s3, f) {(uint8_t)(m), (a), (b), {(s1), (s2), (s3)}, (f)}
#define OWL_FB(p, s1, s2, s3) OWL_TS(OWL_TS_FEEDBACK, p, 0, s1, s2, s3, 0)
#define OWL_WP(a, b, s1, s2, s3) OWL_TS(OWL_TS_WEAPON, a, b, s1, s2, s3, 0)
#define OWL_VB(p, s1, s2, s3, f) OWL_TS(OWL_TS_VIBRATION, p, 0, s1, s2, s3, f)
#define OWL_NO OWL_TS(OWL_TS_OFF, 0, 0, 0, 0, 0, 0)
#define OWL_KP OWL_TS(OWL_TS_KEEP, 0, 0, 0, 0, 0, 0)

/* owl-1.4's class feel (owl_trigger_blocks), as rows. */
static const OwlTriggerProfile owl_trigger_class_rows[] = {
    {"class:unknown", OWL_FB(3, 2, 3, 5), OWL_FB(2, 1, 2, 3), OWL_NO},
    {"class:rifle", OWL_FB(3, 2, 3, 5), OWL_FB(2, 1, 2, 3), OWL_VB(3, 2, 3, 5, 0)},
    {"class:smg", OWL_FB(2, 1, 2, 4), OWL_FB(2, 1, 2, 3), OWL_VB(3, 2, 3, 5, 0)},
    {"class:lmg", OWL_FB(2, 3, 4, 6), OWL_FB(2, 1, 2, 3), OWL_VB(3, 3, 4, 6, 0)},
    {"class:pistol", OWL_WP(4, 6, 2, 4, 6), OWL_FB(2, 1, 2, 3), OWL_NO},
    {"class:shotgun", OWL_WP(3, 6, 4, 6, 8), OWL_FB(2, 1, 2, 3), OWL_NO},
    {"class:sniper", OWL_WP(5, 7, 3, 5, 7), OWL_FB(2, 2, 3, 4), OWL_NO},
    {"class:launcher", OWL_WP(2, 6, 5, 7, 8), OWL_FB(2, 1, 2, 3), OWL_NO},
    {"class:beam", OWL_VB(3, 1, 2, 3, 40), OWL_FB(2, 1, 2, 3), OWL_NO},
    {"class:ignored", OWL_FB(3, 2, 3, 5), OWL_FB(2, 1, 2, 3), OWL_NO},
};
enum { OWL_TRIGGER_CLASS_ROWS = sizeof(owl_trigger_class_rows) / sizeof(owl_trigger_class_rows[0]) };

/* Per model (keys of the 01.81 AmmoResource names, tests/test_pad_weapon.c). First guesses, kept
 * inside the ranges the real pad accepted (DUALSENSE-DEEP.md section 8); a part left KEEP is the
 * class's. Guns not listed feel like their class. */
static const OwlTriggerProfile owl_trigger_model_rows[] = {
    /* LSR44 (VSA rifle): the class pull; its charged shot (ChargingBulletEjector, class sniper):
     * a later, harder break than the sniper rifles'. */
    {"lsr44_ar:sniper", OWL_WP(5, 8, 4, 6, 8), OWL_KP, OWL_KP},
    /* StA-14 (single shot per pull): a short, crisp break. */
    {"sta14", OWL_WP(4, 5, 2, 4, 6), OWL_KP, OWL_NO},
    /* M6 revolver: a long double-action pull before the break. */
    {"m6_revolver", OWL_WP(3, 7, 3, 5, 7), OWL_KP, OWL_NO},
    /* Minigun: a heavy wall from the start, a stronger buzz while it spins. */
    {"minigun_mk2", OWL_FB(1, 4, 5, 7), OWL_KP, OWL_VB(2, 4, 5, 7, 0)},
    /* VC30 buckshot (pump): the hardest break of the shotguns. */
    {"buckshot_vc30_sg", OWL_WP(3, 6, 5, 7, 8), OWL_KP, OWL_KP},
    /* PNV06 (charged): resistance that builds over the whole pull. */
    {"pnv06_sc", OWL_FB(1, 2, 4, 6), OWL_FB(2, 2, 3, 4), OWL_NO},
    /* Under-barrel grenade: lighter than the BLR08 launcher. */
    {"secfire_grenade_he", OWL_WP(3, 6, 3, 5, 7), OWL_KP, OWL_KP},
    {"secfire_grenade_cluster", OWL_WP(3, 6, 3, 5, 7), OWL_KP, OWL_KP},
};
enum { OWL_TRIGGER_MODEL_ROWS = sizeof(owl_trigger_model_rows) / sizeof(owl_trigger_model_rows[0]) };

/* The model key of an AmmoResource Name ("" when it is not one): see the top of the file. */
static inline int owl_weapon_model_key(const char *ammo_name, char *out, size_t size) {
    static const char *const skip[] = {"hgh", "vsa", "isa", "dlc", "mp", "high", "low", "normal", "ai", "sp", "mounted"};
    if (size) out[0] = 0;
    if (!ammo_name || strncmp(ammo_name, "AmmoResource_", 13) || size < 2) return 0;
    size_t used = 0;
    for (const char *p = ammo_name + 13; *p;) {
        size_t n = 0;
        char token[24];
        while (p[n] && p[n] != '_') ++n;
        if (n > 0 && n < sizeof(token)) {
            for (size_t i = 0; i < n; ++i) token[i] = (char)((p[i] >= 'A' && p[i] <= 'Z') ? p[i] | 0x20 : p[i]);
            token[n] = 0;
            int skipped = 0;
            for (size_t k = 0; k < sizeof(skip) / sizeof(skip[0]); ++k) skipped |= !strcmp(token, skip[k]);
            if (!skipped) {
                if (used + (used ? 1 : 0) + n >= size) { out[0] = 0; return 0; }
                if (used) out[used++] = '_';
                memcpy(out + used, token, n);
                used += n;
                out[used] = 0;
            }
        }
        p += n;
        if (*p == '_') ++p;
    }
    return used > 0;
}

/* The built-in rows: the class rows, then the model rows. */
static inline void owl_trigger_table_defaults(OwlTriggerTable *t) {
    memset(t, 0, sizeof(*t));
    for (int i = 0; i < OWL_TRIGGER_CLASS_ROWS; ++i) t->rows[t->count++] = owl_trigger_class_rows[i];
    for (int i = 0; i < OWL_TRIGGER_MODEL_ROWS; ++i) t->rows[t->count++] = owl_trigger_model_rows[i];
}

static inline OwlTriggerProfile *owl_trigger_find(OwlTriggerTable *t, const char *key) {
    for (int i = 0; i < t->count; ++i)
        if (!strcmp(t->rows[i].key, key)) return &t->rows[i];
    return NULL;
}
static inline const OwlTriggerProfile *owl_trigger_find_const(const OwlTriggerTable *t, const char *key) {
    return owl_trigger_find((OwlTriggerTable *)t, key);
}

/* A row's part, else the next row's: model:class, model, class. Returns the spec (never KEEP:
 * the class rows give every part). */
static inline OwlTriggerSpec owl_trigger_pick(const OwlTriggerProfile *const rows[3], int part) {
    for (int i = 0; i < 3; ++i) {
        if (!rows[i]) continue;
        const OwlTriggerSpec *s = part == 0 ? &rows[i]->r2 : part == 1 ? &rows[i]->l2 : &rows[i]->fire;
        if (s->mode != OWL_TS_KEEP) return *s;
    }
    const OwlTriggerSpec off = OWL_NO;
    return off;
}

static inline void owl_trigger_spec_block(const OwlTriggerSpec *s, int level, int firing_hz, uint8_t *block) {
    const int strength = level >= 1 && level <= 3 ? s->strength[level - 1] : 0;
    switch (s->mode) {
    case OWL_TS_FEEDBACK: ds_effect_feedback(block, s->start, strength); break;
    case OWL_TS_WEAPON: ds_effect_weapon(block, s->start, s->end, strength); break;
    case OWL_TS_VIBRATION: {
        int hz = s->hz;
        if (!hz) hz = firing_hz < 4 ? 4 : firing_hz > 30 ? 30 : firing_hz;
        ds_effect_vibration(block, s->start, strength, hz);
        break;
    }
    default: ds_effect_off(block); break;
    }
}

/* The trigger blocks of the player's gun: ammo_name its AmmoResource Name ("" unknown), weapon its
 * class (owl_weapon_class), level 1..3 (else both off), firing_hz the automatic's rate while it
 * fires (0: not firing). Returns the row that decided R2 (for the log), or NULL for a class row. */
static inline const char *owl_table_trigger_blocks(const OwlTriggerTable *t, const char *ammo_name, int weapon,
                                                   int level, int firing_hz, uint8_t right[DS_TRIGGER_SIZE],
                                                   uint8_t left[DS_TRIGGER_SIZE]) {
    if (level < 1 || level > 3) { ds_effect_off(right); ds_effect_off(left); return NULL; }
    if (weapon < 0 || weapon >= OWL_WEAPON_COUNT) weapon = OWL_WEAPON_UNKNOWN;
    char model[OWL_TRIGGER_KEY_SIZE], key[OWL_TRIGGER_KEY_SIZE + 16];
    const OwlTriggerProfile *rows[3] = {NULL, NULL, NULL};
    if (owl_weapon_model_key(ammo_name, model, sizeof(model))) {
        snprintf(key, sizeof(key), "%s:%s", model, owl_weapon_class_names[weapon]);
        rows[0] = owl_trigger_find_const(t, key);
        rows[1] = owl_trigger_find_const(t, model);
    }
    snprintf(key, sizeof(key), "class:%s", owl_weapon_class_names[weapon]);
    rows[2] = owl_trigger_find_const(t, key);
    const OwlTriggerSpec r2 = owl_trigger_pick(rows, 0), l2 = owl_trigger_pick(rows, 1),
                         fire = owl_trigger_pick(rows, 2);
    if (firing_hz > 0 && fire.mode != OWL_TS_OFF && fire.mode != OWL_TS_KEEP)
        owl_trigger_spec_block(&fire, level, firing_hz, right);
    else
        owl_trigger_spec_block(&r2, level, firing_hz, right);
    owl_trigger_spec_block(&l2, level, firing_hz, left);
    return rows[0] ? rows[0]->key : rows[1] ? rows[1]->key : NULL;
}

/* ---- The text file. ---- */

static inline const char *owl_ts_skip_space(const char *p, const char *end) {
    while (p < end && (*p == ' ' || *p == '\t')) ++p;
    return p;
}

/* One part ("off", "feedback 3 2 3 5", ...) between p and end; empty -> KEEP. fire: HZ may be 0.
 * Returns 0 when it is not valid. */
static inline int owl_ts_parse_spec(const char *p, const char *end, int fire, OwlTriggerSpec *out) {
    const OwlTriggerSpec keep = OWL_KP;
    *out = keep;
    p = owl_ts_skip_space(p, end);
    while (end > p && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) --end;
    if (p == end) return 1;
    char word[16];
    size_t n = 0;
    while (p + n < end && p[n] != ' ' && p[n] != '\t' && n + 1 < sizeof(word)) {
        word[n] = (char)((p[n] >= 'A' && p[n] <= 'Z') ? p[n] | 0x20 : p[n]);
        ++n;
    }
    word[n] = 0;
    p += n;
    int mode, count;
    if (!strcmp(word, "off")) mode = OWL_TS_OFF, count = 0;
    else if (!strcmp(word, "feedback")) mode = OWL_TS_FEEDBACK, count = 4;
    else if (!strcmp(word, "weapon")) mode = OWL_TS_WEAPON, count = 5;
    else if (!strcmp(word, "vibration")) mode = OWL_TS_VIBRATION, count = 5;
    else return 0;
    long v[5] = {0, 0, 0, 0, 0};
    for (int i = 0; i < count; ++i) {
        p = owl_ts_skip_space(p, end);
        if (p >= end || *p < '0' || *p > '9') return 0;
        long x = 0;
        while (p < end && *p >= '0' && *p <= '9') {
            x = x * 10 + (*p - '0');
            if (x > 1000) return 0;
            ++p;
        }
        if (p < end && *p != ' ' && *p != '\t') return 0;
        v[i] = x;
    }
    if (owl_ts_skip_space(p, end) != end) return 0;
    OwlTriggerSpec s = OWL_NO;
    s.mode = (uint8_t)mode;
    const long *strengths = mode == OWL_TS_WEAPON ? v + 2 : v + 1;
    if (mode != OWL_TS_OFF)
        for (int i = 0; i < 3; ++i) {
            if (strengths[i] < 1 || strengths[i] > 8) return 0;
            s.strength[i] = (uint8_t)strengths[i];
        }
    if (mode == OWL_TS_FEEDBACK || mode == OWL_TS_VIBRATION) {
        if (v[0] > 9) return 0;
        s.start = (uint8_t)v[0];
    }
    if (mode == OWL_TS_WEAPON) {
        if (v[0] < 2 || v[0] > 7 || v[1] <= v[0] || v[1] > 8) return 0;
        s.start = (uint8_t)v[0];
        s.end = (uint8_t)v[1];
    }
    if (mode == OWL_TS_VIBRATION) {
        if (v[4] > 255 || (v[4] == 0 && !fire)) return 0;
        s.hz = (uint8_t)v[4];
    }
    *out = s;
    return 1;
}

/* Whether a key is one the table can use: a class row of a known class, or a model key
 * (a..z 0..9 _) with an optional ":<class>". */
static inline int owl_ts_valid_key(const char *key) {
    if (!strncmp(key, "class:", 6)) {
        for (int c = 0; c < OWL_WEAPON_COUNT; ++c)
            if (!strcmp(key + 6, owl_weapon_class_names[c])) return 1;
        return 0;
    }
    const char *colon = strchr(key, ':');
    const size_t n = colon ? (size_t)(colon - key) : strlen(key);
    if (n == 0) return 0;
    for (size_t i = 0; i < n; ++i)
        if (!((key[i] >= 'a' && key[i] <= 'z') || (key[i] >= '0' && key[i] <= '9') || key[i] == '_')) return 0;
    if (!colon) return 1;
    for (int c = 0; c < OWL_WEAPON_COUNT; ++c)
        if (!strcmp(colon + 1, owl_weapon_class_names[c])) return 1;
    return 0;
}

/* Reads the file's text over the built-in table: each valid line replaces the parts it gives of
 * its key's row (a new key adds a row while there is room). bad_lines gets up to bad_size line
 * numbers of skipped lines; returns the number of lines used. */
static inline int owl_trigger_table_parse(OwlTriggerTable *t, const char *text, size_t length, int *bad_lines,
                                          int bad_size, int *bad_count) {
    int used = 0, line = 0;
    *bad_count = 0;
    const char *p = text, *const stop = text + length;
    while (p < stop) {
        const char *eol = memchr(p, '\n', (size_t)(stop - p));
        if (!eol) eol = stop;
        ++line;
        const char *s = owl_ts_skip_space(p, eol), *e = eol;
        const char *hash = memchr(s, '#', (size_t)(e - s));
        if (hash) e = hash;
        while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) --e;
        if (s < e) {
            int ok = 0;
            const char *eq = memchr(s, '=', (size_t)(e - s));
            if (eq) {
                char key[OWL_TRIGGER_KEY_SIZE];
                const char *ke = eq;
                while (ke > s && (ke[-1] == ' ' || ke[-1] == '\t')) --ke;
                const size_t kn = (size_t)(ke - s);
                if (kn > 0 && kn < sizeof(key)) {
                    for (size_t i = 0; i < kn; ++i) key[i] = (char)((s[i] >= 'A' && s[i] <= 'Z') ? s[i] | 0x20 : s[i]);
                    key[kn] = 0;
                    const char *part[3] = {eq + 1, NULL, NULL}, *part_end[3] = {e, e, e};
                    int parts = 1;
                    for (const char *q = eq + 1; q < e; ++q)
                        if (*q == ';') {
                            if (parts == 3) { parts = 4; break; }
                            part_end[parts - 1] = q;
                            part[parts++] = q + 1;
                        }
                    OwlTriggerSpec spec[3];
                    ok = parts <= 3 && owl_ts_valid_key(key);
                    for (int i = 0; ok && i < 3; ++i) {
                        if (part[i]) ok = owl_ts_parse_spec(part[i], part_end[i], i == 2, &spec[i]);
                        else spec[i].mode = OWL_TS_KEEP;
                    }
                    /* A class row must keep every part defined. */
                    if (ok && !strncmp(key, "class:", 6) && spec[0].mode == OWL_TS_KEEP && spec[1].mode == OWL_TS_KEEP &&
                        spec[2].mode == OWL_TS_KEEP)
                        ok = 0;
                    if (ok) {
                        OwlTriggerProfile *row = owl_trigger_find(t, key);
                        if (!row && t->count < OWL_TRIGGER_ROWS) {
                            row = &t->rows[t->count++];
                            memset(row, 0, sizeof(*row));
                            memcpy(row->key, key, kn + 1);
                        }
                        if (!row) ok = 0;
                        else {
                            if (spec[0].mode != OWL_TS_KEEP) row->r2 = spec[0];
                            if (spec[1].mode != OWL_TS_KEEP) row->l2 = spec[1];
                            if (spec[2].mode != OWL_TS_KEEP) row->fire = spec[2];
                            ++used;
                        }
                    }
                }
            }
            if (!ok) {
                if (*bad_count < bad_size) bad_lines[*bad_count] = line;
                ++*bad_count;
            }
        }
        p = eol < stop ? eol + 1 : stop;
    }
    return used;
}

/* ---- Sending: only what changed, a new pad starts free, nothing before a level is set. ---- */

typedef struct {
    int pad_id;
    int sent_any;
    uint8_t sent[DS_EFFECTS_SIZE];
} OwlTriggerSender;

/* Whether `packet` must go to pad `pad_id` (level: the trigger setting, 0 off). Updates the state
 * as sent when it returns 1. The rule of runtime_pad_ds5.c: a new pad starts with free triggers, so
 * an "off" first packet is not sent; then only changes. */
static inline int owl_trigger_should_send(OwlTriggerSender *s, int pad_id, const uint8_t packet[DS_EFFECTS_SIZE],
                                          int level) {
    if (pad_id != s->pad_id) { s->pad_id = pad_id; s->sent_any = 0; }
    if (!s->sent_any && level <= 0) { memcpy(s->sent, packet, DS_EFFECTS_SIZE); s->sent_any = 1; return 0; }
    if (s->sent_any && !memcmp(s->sent, packet, DS_EFFECTS_SIZE)) return 0;
    memcpy(s->sent, packet, DS_EFFECTS_SIZE);
    s->sent_any = 1;
    return 1;
}

#undef OWL_TS
#undef OWL_FB
#undef OWL_WP
#undef OWL_VB
#undef OWL_NO
#undef OWL_KP
#endif
