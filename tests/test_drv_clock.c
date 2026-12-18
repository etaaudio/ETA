/* Speakers (ETA)'s play clock across rate changes (eta_clock_rt.h). SPDX-License-Identifier: MIT */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "../windows/driver/Source/Inc/eta_clock_rt.h"

/* One minute of 1 ms updates with a new offset every 100 ms, as eta-send sets it; returns the frames
 * played less the exact count. exact_anchor 0 re-anchors at whole frames, as the driver did. */
static double run(unsigned long rate, int exact_anchor)
{
    long long t = 0, anchor_t = 0;
    unsigned long long clock = 0, anchor = 0;
    long ppb = 0;
    double ideal = 0;
    srand(1);
    for (int i = 1; i <= 60000; i++) {
        long long dt = 10000 + rand() % 3000 - 1500;   /* 1 ms tick, DPC jitter */
        if (i % 100 == 0) {
            anchor_t = t;
            anchor = exact_anchor ? clock : clock / ETA_CLK_UNIT * ETA_CLK_UNIT;
            ppb = rand() % 300001 - 100000;
        }
        t += dt;
        ideal += (double)dt * rate / 1e7 * (1 + ppb / 1e9);
        clock = anchor + eta_clk_advance(t - anchor_t, rate, ppb);
    }
    return (double)(clock / ETA_CLK_UNIT) - ideal;
}

int main(void)
{
    unsigned long rates[] = { 44100, 48000, 96000, 192000, 768000 };
    for (unsigned i = 0; i < sizeof rates / sizeof *rates; i++) {
        double exact = run(rates[i], 1), whole = run(rates[i], 0);
        printf("%6lu Hz: %+.2f frames after a minute (whole-frame anchors: %+.1f)\n", rates[i], exact, whole);
        assert(fabs(exact) < 1.01);   /* only the last frame's truncation */
        assert(whole < -100);         /* the old way falls behind: the check can see it */
    }
    /* far from the anchor: 600 hours at 768 kHz, at the cap both ways */
    long long hns = 600LL * 3600 * 10000000;
    for (long ppb = -500000; ppb <= 500000; ppb += 500000) {
        double want = (double)hns / 1e7 * 768000 * (1 + ppb / 1e9);
        double got = (double)(eta_clk_advance(hns, 768000, ppb) / ETA_CLK_UNIT);
        assert(fabs(got - want) < 2);
    }
    puts("drv clock: ok");
    return 0;
}
