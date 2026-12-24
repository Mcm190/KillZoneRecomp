/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef GOW3_SHADOW_QUALITY_HOOK_H
#define GOW3_SHADOW_QUALITY_HOOK_H
#include <stdint.h>
#include <string.h>
#include "signature.h"

/* Killzone Shadow Fall CUSA00190 v01.81: sun shadow map size (launcher "Shadow quality",
 * settings.ini shadow_quality, env GOW3_SHADOW_QUALITY; owl-tools/research/SHADOWS-1.4.md).
 *
 * The scene renderer's target table (built in 0x50a950, the function the scene size reaches through
 * 0x50a670) holds every render target as a 0x3c-byte descriptor: width, height, ..., format, ...,
 * alias index. Four of them are the 1536x1536 depth maps (format 0x31) the sun cascades draw into
 * (three of them share one alias, so the host makes two images: the 2026-12-24 GOW3_SHADOW_LOG run
 * at 2:2 shows exactly two D32Sfloat 1536x1536 images at Standard and two 3072x3072 at Ultra, plus
 * 512x512 ones for spot lights); each is followed by 1024 / 512 / 256 ones (spot lights). Their widths are four "mov dword [rbp-X],0x600" stores and their heights one
 * "movabs rax,0xffffffff00000600" (height 1536 | next field -1) that all four store.
 *
 * Each sun cascade's settings record (0x24 bytes at SunLight resource + 0xcc + 0x24 * i, i < 5) has
 * a size field at +0x4 that the 2026-12-10 notes took for the map size. It is not: in game it reads
 * 2048/2048/2048/1024/1024 at every level while the maps are 1536, and the 2026-12-24 A/B shows the
 * shadows in place at 3072 and 4096 with the records untouched. The optional stub at 0x504b93 (it
 * would set records still at 1536 to the new size) therefore never writes anything; it is off unless
 * GOW3_SHADOW_DATA=1.
 *
 * The resolve shader (ps 566b9758) reads the map size at run time (image_get_resinfo, then
 * uv * size, floor, / size for the 2x2 compare gathers), so its PCF follows the map. Nothing in the
 * code holds 1536.0f or 1/1536, and none of the 20090 cached shaders holds 1536 (int or float).
 *
 * The top level is 4096 (Max): Vulkan guarantees 4096 as maxImageDimension2D on every device, and
 * the two images then take 128 MiB (+110 over Standard), which the smallest "Scene memory" patch
 * covers. 8192 would be 512 MiB for the two and a 16x shadow pass. */

enum { GOW3_SHADOW_STANDARD = 0, GOW3_SHADOW_HIGH = 1, GOW3_SHADOW_ULTRA = 2, GOW3_SHADOW_MAX = 3 };
enum { GOW3_SHADOW_NATIVE_SIZE = 1536, GOW3_SHADOW_CASCADES = 5, GOW3_SHADOW_WIDTH_SITES = 4,
       GOW3_SHADOW_IMAGES = 2 /* host images: three of the four targets share one alias */ };

/* The map side of a quality level; anything unknown is the game's own 1536. */
static inline uint32_t gow3_shadow_map_size(int quality) {
    return quality == GOW3_SHADOW_MAX ? 4096u : quality == GOW3_SHADOW_ULTRA ? 3072u
         : quality == GOW3_SHADOW_HIGH ? 2048u : 1536u;
}

/* The settings.ini word of a level. */
static inline const char *gow3_shadow_quality_name(int quality) {
    return quality == GOW3_SHADOW_MAX ? "max" : quality == GOW3_SHADOW_ULTRA ? "ultra"
         : quality == GOW3_SHADOW_HIGH ? "high" : "standard";
}

/* The highest level a video memory budget allows (launcher/data/vram_tiers.json and
 * scripts/shadow_options.py use the same limits): Low VRAM mode (forced on, or a budget of 3 GB or
 * less) and budgets up to 4 GB keep standard, up to 6 GB at most ultra. low_vram: GOW3_LOW_VRAM_MODE
 * (1 on, 0 off, -1 Auto); budget_mb: GOW3_VRAM_BUDGET_MB, 0 = Auto (no limit known here). */
static inline int gow3_shadow_quality_cap(int quality, int low_vram, uint32_t budget_mb) {
    if (low_vram == 1 || (budget_mb && budget_mb <= 4096)) return GOW3_SHADOW_STANDARD;
    if (budget_mb && budget_mb <= 6144 && quality > GOW3_SHADOW_ULTRA) return GOW3_SHADOW_ULTRA;
    return quality;
}

/* The level from a setting's text: standard / high / ultra / max, 0 / 1 / 2 / 3 or the side itself
 * (1536 / 2048 / 3072 / 4096); -1 when the text is none of those. */
static inline int gow3_shadow_quality_parse(const char *text) {
    if (!text) return -1;
    while (*text == ' ') ++text;
    char word[16];
    unsigned n = 0;
    for (; text[n] && text[n] != ' ' && n + 1 < sizeof word; ++n)
        word[n] = (char)(text[n] >= 'A' && text[n] <= 'Z' ? text[n] + 32 : text[n]);
    word[n] = 0;
    if (!strcmp(word, "standard") || !strcmp(word, "0") || !strcmp(word, "1536")) return GOW3_SHADOW_STANDARD;
    if (!strcmp(word, "high") || !strcmp(word, "1") || !strcmp(word, "2048")) return GOW3_SHADOW_HIGH;
    if (!strcmp(word, "ultra") || !strcmp(word, "2") || !strcmp(word, "3072")) return GOW3_SHADOW_ULTRA;
    if (!strcmp(word, "max") || !strcmp(word, "3") || !strcmp(word, "4096")) return GOW3_SHADOW_MAX;
    return -1;
}

/* Video memory of the sun shadow maps (two D32 images, 4 bytes a texel), in MiB. */
static inline uint32_t gow3_shadow_maps_mib(uint32_t side) {
    return (uint32_t)(((uint64_t)side * side * 4u * GOW3_SHADOW_IMAGES) >> 20);
}

/* movabs rax,0xffffffff00000600 (the height of all four) and the four width stores. at: the
 * immediate's offset in the pattern, so the site is the 4 bytes written. */
static const Gow3Signature gow3_shadow_height_site = {
    "48 b8 00 06 00 00 ff ff ff ff 8b 8d 24 dd ff ff 89", 2};
static const Gow3Signature gow3_shadow_width_sites[GOW3_SHADOW_WIDTH_SITES] = {
    {"c7 85 d4 e0 ff ff 00 06 00 00 48 89 85 d8 e0 ff ff", 6},
    {"c7 85 c4 e1 ff ff 00 06 00 00 48 89 85 c8 e1 ff ff", 6},
    {"c7 85 b4 e2 ff ff 00 06 00 00 48 89 85 b8 e2 ff ff", 6},
    {"c7 85 a4 e3 ff ff 00 06 00 00 48 b9 00 04 00 00 ff", 6},
};

/* Writes `side` into the 4-byte immediate at `site` when it still holds 1536; 1 when written (or
 * already `side`), 0 when the bytes are something else (then nothing is written). */
static inline int gow3_shadow_write_size(unsigned char *site, uint32_t side) {
    uint32_t old;
    memcpy(&old, site, 4);
    if (old == side) return 1;
    if (old != GOW3_SHADOW_NATIVE_SIZE) return 0;
    memcpy(site, &side, 4);
    return 1;
}

/* The cascade setup (in the sun shadow pass, 0x504b93):
 *   mov r13,[rax+0x140]   (7)  SunLight resource
 *   mov [rsp+8],rbx       (5)  <- hook (13 bytes: these three moves)
 *   mov rax,[rsp+0x48]    (5)
 *   mov [rsp],eax         (3)
 *   lea r12,[r13+0x180]   (7)  resume
 * rax and rdx are written again before they are read, and nothing reads the flags before the
 * next call, so the stub may use both. */
static const Gow3Signature gow3_shadow_cascade_site = {
    "4c 8b a8 40 01 00 00 48 89 5c 24 08 48 8b 44 24 48 89 04 24 4d 8d a5 80 01 00 00", 7};
enum { GOW3_SHADOW_CASCADE_LENGTH = 13, GOW3_SHADOW_RECORD_SIZE = 0xd0, GOW3_SHADOW_RECORD_STRIDE = 0x24 };

/* Live counters for the log (GOW3_SHADOW_LOG): passes seen, the last record sizes found before
 * the stub changed them (the game data's own values), and the side written. */
typedef struct {
    volatile uint32_t passes;
    volatile uint32_t seen[GOW3_SHADOW_CASCADES];
    uint32_t side;
} Gow3ShadowCell;

/* The stub: the three moves, then for each cascade record: remember its size, and when it is 1536
 * write `side`. Returns its length, 0 when the cell or the resume point is out of rel32 range. */
static inline unsigned gow3_shadow_cascade_build_stub(unsigned char *out, uintptr_t out_address, uintptr_t site,
                                                      const Gow3ShadowCell *cell, uint32_t side) {
    unsigned n = 0;
    const unsigned char moves[] = {0x48, 0x89, 0x5c, 0x24, 0x08,  /* mov [rsp+8],rbx */
                                   0x48, 0x8b, 0x44, 0x24, 0x48,  /* mov rax,[rsp+0x48] */
                                   0x89, 0x04, 0x24,              /* mov [rsp],eax */
                                   0x4d, 0x85, 0xed};             /* test r13,r13 */
    memcpy(out + n, moves, sizeof moves); n += sizeof moves;
    out[n++] = 0x0f; out[n++] = 0x84; const unsigned skip = n; n += 4; /* jz done (rel32) */
    const uint64_t address = (uint64_t)(uintptr_t)cell;
    out[n++] = 0x48; out[n++] = 0xb8; memcpy(out + n, &address, 8); n += 8; /* movabs rax,cell */
    out[n++] = 0xf0; out[n++] = 0xff; out[n++] = 0x00;            /* lock inc dword [rax] */
    for (unsigned i = 0; i < GOW3_SHADOW_CASCADES; ++i) {
        const int32_t record = GOW3_SHADOW_RECORD_SIZE + GOW3_SHADOW_RECORD_STRIDE * (int32_t)i;
        out[n++] = 0x41; out[n++] = 0x8b; out[n++] = 0x95; memcpy(out + n, &record, 4); n += 4; /* mov edx,[r13+rec] */
        out[n++] = 0x89; out[n++] = 0x50; out[n++] = (unsigned char)(4 + 4 * i);              /* mov [rax+4+4i],edx */
        out[n++] = 0x81; out[n++] = 0xfa;                                                       /* cmp edx,1536 */
        const uint32_t native = GOW3_SHADOW_NATIVE_SIZE; memcpy(out + n, &native, 4); n += 4;
        out[n++] = 0x75; out[n++] = 11;                                                         /* jne next */
        out[n++] = 0x41; out[n++] = 0xc7; out[n++] = 0x85; memcpy(out + n, &record, 4); n += 4; /* mov dword [r13+rec],side */
        memcpy(out + n, &side, 4); n += 4;
    }
    const int32_t to_done = (int32_t)(n - (skip + 4));
    memcpy(out + skip, &to_done, 4);
    const int64_t to_resume = (int64_t)(site + GOW3_SHADOW_CASCADE_LENGTH) - (int64_t)(out_address + n + 5);
    if (to_resume < INT32_MIN || to_resume > INT32_MAX) return 0;
    const int32_t r = (int32_t)to_resume;
    out[n++] = 0xe9; memcpy(out + n, &r, 4); n += 4;              /* jmp site+13 */
    return n;
}

#endif
