/* src/yield_spin.h: the opt-in sleep after N yields in a row (GOW3_YIELD_SPIN, off by default). */
#include <assert.h>
#include <stdio.h>
#include "yield_spin.h"

int main(void) {
    YieldSpinConfig c;
    /* Off unless set: unset, empty, 0 or junk keep every yield a plain yield. */
    assert(!yield_spin_parse(NULL, &c) && c.after == 0);
    assert(!yield_spin_parse("", &c) && c.after == 0);
    assert(!yield_spin_parse("0", &c) && c.after == 0);
    assert(!yield_spin_parse("x", &c) && c.after == 0);
    assert(!yield_spin_parse("8,0", &c) && c.after == 0);
    YieldSpinState s = {0, 0};
    for (int i = 0; i < 100; ++i) assert(yield_spin_step(&c, &s, 1000u * (uint64_t)i) == 0);
    /* Defaults with N alone; all three values. */
    assert(yield_spin_parse("16", &c) && c.after == 16 && c.sleep_us == 50 && c.window_us == 200);
    assert(yield_spin_parse("4,100,500", &c) && c.after == 4 && c.sleep_us == 100 && c.window_us == 500);

    /* N = 4: yields 10 us apart; the 4th in a row sleeps 100 us, then counting starts again. */
    s = (YieldSpinState){0, 0};
    uint64_t t = 1000000, slept = 0;
    int sleeps = 0;
    for (int i = 1; i <= 12; ++i) {
        const uint64_t ns = yield_spin_step(&c, &s, t);
        if (ns) { ++sleeps; slept += ns; assert(i % 4 == 0); t += ns; }
        t += 10000;
    }
    assert(sleeps == 3 && slept == 300000);
    /* A gap longer than the window starts a new run: no sleep for yields 600 us apart. */
    s = (YieldSpinState){0, 0};
    for (int i = 0; i < 20; ++i) assert(yield_spin_step(&c, &s, 1000000 + 600000u * (uint64_t)i) == 0);
    /* Per thread: two states counted apart. */
    YieldSpinState a = {0, 0}, b = {0, 0};
    for (int i = 0; i < 3; ++i) { assert(!yield_spin_step(&c, &a, 2000000 + 10000u * i)); assert(!yield_spin_step(&c, &b, 2000000 + 10000u * i)); }
    assert(yield_spin_step(&c, &a, 2030000) == 100000);
    assert(yield_spin_step(&c, &b, 2030000) == 100000);
    puts("yield spin test: all passed");
    return 0;
}
