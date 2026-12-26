/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef GOW3_SWIPE_TRACE_H
#define GOW3_SWIPE_TRACE_H
#include <stdint.h>
#include "signature.h"

/* Diagnostic for the touchpad swipes (GOW3_SWIPE_TRACE=1 only; nothing is installed without it).
 *
 * The game's swipe detector, 0x8ece50(this = the joystick input object, xmm0 = dt), CUSA00190
 * 01.81 (SWIPES-NOTES.md, "Static analysis"):
 *   this+0x138/+0x13c  the frame's finger position (pad units), this+0x140 touching (byte)
 *   this+0x338 time since touch-down, this+0x340 history count, this+0x348 history (16-byte
 *   entries, newest first), this+0x360 current position, this+0x370/+0x374 velocity (the
 *   detector's output), this+0x380 touching in the previous frame
 *   this+0x238 the resource: +0x88 MaxHistoryCount, +0x8c RequiredHistoryCount,
 *   +0x90 HorizontalDistanceThreshold, +0x94 VerticalDistanceThreshold (floats, pad units)
 * The trace puts an int3 on the entry ("push rbp", replayed) and logs the resource values once,
 * then every frame with a finger down or a velocity left by the previous frame. It also sets a
 * hardware data breakpoint (DR0, read/write, 8 bytes) on this+0x370 for the detector's thread, so
 * the code that READS the velocity (the consumer that turns a swipe into an OWL command, not found
 * by reading the code) logs its address. Reads only: each int3 replays the instruction it
 * replaced, and nothing else is written. */
static const Gow3Signature gow3_swipe_detector_site = {
    "55 48 89 e5 41 57 41 56 41 55 41 54 53 48 83 ec 18 c5 fa 11 45 d4 48 89 fb 80 bb 40 01 00 00 00", 0};
enum { GOW3_SWIPE_DETECTOR = 0x8ece50, GOW3_SWIPE_DETECTOR_END = 0x8ed0b5 };

/* The consumer, found from the trace's missing reads and the code (2026-12-26): the player's OWL
 * command selection in the function around 0xb8a5a8 (r14 = the player's OWL control):
 *   0xb8a5a8 "mov rbx,[rax+0x130]"  rbx = the joystick input object (the detector's `this`); only
 *            reached when the OWL command UI is active ([rax+0x70] set, no blocking state)
 *   0x8eeb80(rbx) "finger down" ([rbx+0x380] and not [rbx+0x381]); count = [[r14+0x778]+0x188]+0x2a0
 *            (entries in the OWL's command list); r12b = finger down && count > 1
 *   down: if vx*vx+vy*vy > 0.25 the angle of (vx, -vy) picks sector (angle-pi/2)/(2pi)*count of the
 *            count commands -> [r14+0x794] (highlighted); else [r14+0x798] = 1
 *   up after down: [r14+0x790] = [r14+0x794] (the command is chosen when the finger lifts)
 *   0xb8a6b3 "mov [r14+0x799],r12b" (down flag for the next frame), reached on every path.
 * Two int3s there (trace only) log entry, the command count, the highlight and the choice. */
static const Gow3Signature gow3_owl_select_entry_site = {
    "48 85 c0 74 0a 83 78 34 00 0f 85 ?? ?? ?? ?? 48 8b 07 ff 90 38 01 00 00 48 8b 98 30 01 00 00 48 89 df e8", 24};
static const Gow3Signature gow3_owl_select_exit_site = {
    "f7 fd 41 89 96 94 07 00 00 45 88 a6 99 07 00 00 48 8b 05 ?? ?? ?? ??", 9};
enum { GOW3_OWL_SELECT_ENTRY = 0xb8a5a8, GOW3_OWL_SELECT_EXIT = 0xb8a6b3 };

/* One frame of the detector, as read at its entry (the velocity is the previous frame's). */
typedef struct {
    float x, y, vx, vy, time;
    int touching, was_touching, count;
} Gow3SwipeFrame;

/* Whether a frame is worth a log line: a finger down now or before, or a velocity not zero. */
static inline int gow3_swipe_frame_interesting(const Gow3SwipeFrame *f) {
    return f->touching || f->was_touching || f->vx != 0.0f || f->vy != 0.0f;
}

/* Up to `max` distinct consumer addresses: 1 when `rip` is new and was stored. */
static inline int gow3_swipe_note_reader(uint64_t *seen, unsigned *count, unsigned max, uint64_t rip) {
    for (unsigned i = 0; i < *count; ++i)
        if (seen[i] == rip) return 0;
    if (*count >= max) return 0;
    seen[(*count)++] = rip;
    return 1;
}
#endif
