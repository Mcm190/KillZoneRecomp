/* OWL experiment (off by default): Killzone waits in loops that call scePthreadYield, which on a PS4 gives
 * a core the game owns to another of its threads; on a PC it is sched_yield in a loop and keeps a whole core
 * busy (the main thread: 0.96 core, about 85% of it yielding, PERF-COMPARE.md part 3). GOW3_YIELD_SPIN=N
 * makes a thread that yielded N times in a row (each yield at most window_us after the one before) sleep
 * sleep_us once instead, then start counting again. GOW3_YIELD_SPIN=N[,sleep_us[,window_us]]; defaults
 * 50 us and 200 us. Pure logic here, for tests/test_yield_spin.c; runtime_thread.c calls it. */
#ifndef OWL_YIELD_SPIN_H
#define OWL_YIELD_SPIN_H
#include <stdint.h>
#include <stdio.h>

typedef struct { uint32_t after, sleep_us, window_us; } YieldSpinConfig;
typedef struct { uint64_t last_ns; uint32_t run; } YieldSpinState;

/* 0 (and after = 0: off) unless e is "N", "N,sleep_us" or "N,sleep_us,window_us" with N >= 1. */
static inline int yield_spin_parse(const char *e, YieldSpinConfig *c) {
    unsigned n = 0, sleep_us = 50, window_us = 200;
    c->after = 0; c->sleep_us = sleep_us; c->window_us = window_us;
    if (!e || !*e) return 0;
    const int got = sscanf(e, "%u,%u,%u", &n, &sleep_us, &window_us);
    if (got < 1 || n < 1 || n > 1000000 || sleep_us < 1 || sleep_us > 100000 || window_us < 1 || window_us > 1000000)
        return 0;
    c->after = n; c->sleep_us = sleep_us; c->window_us = window_us;
    return 1;
}

/* One yield of a thread at now_ns: how long to sleep instead of yielding (0: a plain yield). */
static inline uint64_t yield_spin_step(const YieldSpinConfig *c, YieldSpinState *s, uint64_t now_ns) {
    if (!c->after) return 0;
    if (s->last_ns && now_ns >= s->last_ns && now_ns - s->last_ns <= (uint64_t)c->window_us * 1000) ++s->run;
    else s->run = 1;
    s->last_ns = now_ns;
    if (s->run < c->after) return 0;
    s->run = 0;
    s->last_ns = now_ns + (uint64_t)c->sleep_us * 1000; /* the sleep counts as the gap to the next yield */
    return (uint64_t)c->sleep_us * 1000;
}
#endif
