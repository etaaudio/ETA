/* Design item 56. SPDX-License-Identifier: MIT
 * Build: cc -std=c11 -O2 -Wall -Wextra -Werror -I common common/eta_clock.c tests/test_clock.c -o /tmp/test_clock */
#include "eta_clock.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static uint64_t rng = 88172645463325252ull;
static double urand(void)   /* uniform [-1, 1) */
{
    rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
    return (double)(rng >> 11) / 4503599627370496.0 - 1.0;
}

typedef struct { double peak_ms, settle_s, jitter_ppm; } result;

/* One session. 1 ms steps: the Mac sends at its corrected rate, the DAC
 * consumes in 1 ms bursts at its own rate, STATUS every 100 ms reports the
 * played position with up to ±1 ms of noise. */
static result session(double dac_ppm, int saved, double hours)
{
    const uint32_t rate = 44100;
    eta_clock c;
    if (saved) eta_clock_init(&c, rate, (int64_t)(dac_ppm * 1000), -dac_ppm / ETA_KI_PPM_PER_MS_S);
    else       eta_clock_init(&c, rate, 0, 0);

    double sent = rate * 0.050, played = 0;        /* playback starts at 50 ms */
    int64_t ppb = c.ppb, last_ppb = c.ppb;
    result r = { 0, -1, 0 };
    double settled_since = -1;
    const long steps = (long)(hours * 3600 * 1000);

    for (long ms = 1; ms <= steps; ms++) {
        sent   += rate * (1 + ppb * 1e-9) * 0.001;
        played += rate * (1 + dac_ppm * 1e-6) * 0.001;
        double level_ms = (sent - played) * 1000 / rate;
        double e = fabs(level_ms - ETA_TARGET_MS);
        if (e > r.peak_ms) r.peak_ms = e;
        if (e > 10) { printf("FAIL dac %+.0f ppm saved %d: level %.2f ms at %.1f s\n", dac_ppm, saved, level_ms, ms / 1e3); exit(1); }

        if (ms % 100 == 0) {
            double noisy = played + urand() * rate * 0.001;
            ppb = eta_clock_on_status(&c, (uint64_t)sent, (uint64_t)noisy, true, (uint64_t)ms * 1000000);
            /* slew: at most 20 ppm/s, i.e. 2 ppm per 100 ms STATUS */
            assert(llabs(ppb - last_ppb) <= ETA_SLEW_PPB_PER_S / 10 + 1);
            assert(llabs(ppb) <= ETA_PPB_CAP);
            last_ppb = ppb;

            double est_ppm = -ETA_KI_PPM_PER_MS_S * c.integral;   /* the loop's estimate of the DAC */
            double t = ms / 1e3;
            if (fabs(est_ppm - dac_ppm) <= 2) { if (settled_since < 0) settled_since = t; }
            else settled_since = -1;
            if (settled_since >= 0 && t > 1200) {   /* after 20 min, measure applied-offset jitter */
                double j = fabs(ppb * 1e-3 - dac_ppm);
                if (j > r.jitter_ppm) r.jitter_ppm = j;
            }
        }
    }
    r.settle_s = settled_since;
    return r;
}

static void freeze_and_pause(void)
{
    eta_clock c;
    eta_clock_init(&c, 48000, 0, 0);
    uint64_t t = 1000000000;
    int64_t p;
    /* not running yet: holds the saved offset, no integration */
    for (int i = 0; i < 20; i++) p = eta_clock_on_status(&c, 4800, 0, false, t += 100000000);
    assert(p == 0 && c.integral == 0 && !c.running);
    /* running, level 40 ms (10 below target): speeds up and integrates */
    for (int i = 0; i < 20; i++) p = eta_clock_on_status(&c, 1920, 0, true, t += 100000000);
    assert(p > 0 && c.integral < 0);
    /* freeze after 500 ms without STATUS; offset holds */
    assert(eta_clock_tick(&c, t + 400000000) == p && !c.frozen);
    assert(eta_clock_tick(&c, t + 600000000) == p && c.frozen);
    /* the next STATUS unfreezes and integrates at most 0.5 s of the gap */
    double before = c.integral;
    eta_clock_on_status(&c, 1920, 0, true, t += 5000000000ull);
    assert(!c.frozen && c.integral - before >= -10 * 0.5 - 1e-9);
    /* underrun: integral held while the level is outside ±20 ms */
    eta_clock_underrun(&c);
    before = c.integral;
    for (int i = 0; i < 30; i++) eta_clock_on_status(&c, 0, 0, true, t += 100000000);     /* level 0 */
    assert(c.paused && c.integral == before);
    /* back inside the band: resumes once the 1 s average gets there */
    for (int i = 0; i < 30; i++) eta_clock_on_status(&c, 2160, 0, true, t += 100000000);  /* 45 ms */
    assert(!c.paused && c.integral != before);
    /* saved offset beyond the cap is clamped */
    eta_clock_init(&c, 48000, 900000, 0);
    assert(c.ppb == ETA_PPB_CAP);
    printf("ok   startup hold, freeze, underrun pause, cap\n");
}

/* The receiver's BUFFER_MS: the loop holds that level instead of 50 ms; out of range is clamped. */
static void buffer_target(void)
{
    eta_clock c;
    const double rate = 44100, dac_ppm = 80;
    eta_clock_init(&c, (uint32_t)rate, 0, 0);
    eta_clock_set_target(&c, 200);
    assert(c.target_ms == 200);
    double sent = rate * 0.200, played = 0;   /* playback starts at the 200 ms level */
    int64_t ppb = 0;
    for (long ms = 1; ms <= 3600 * 1000; ms++) {
        sent += rate * (1 + ppb * 1e-9) * 0.001;
        played += rate * (1 + dac_ppm * 1e-6) * 0.001;
        if (ms % 100 == 0) ppb = eta_clock_on_status(&c, (uint64_t)sent, (uint64_t)played, true, (uint64_t)ms * 1000000);
        if (ms > 600 * 1000) assert(fabs((sent - played) * 1000 / rate - 200) < 5);   /* settled: within 5 ms of 200 */
    }
    eta_clock_set_target(&c, 5);
    assert(c.target_ms == ETA_BUFFER_MIN_MS);
    eta_clock_set_target(&c, 9000);
    assert(c.target_ms == ETA_BUFFER_MAX_MS);
    printf("ok   buffer target: holds 200 ms against an 80 ppm DAC; clamped to 10..500\n");
}

/* STATUS comes about every 100 ms by the receiver's clock, so against a cycle that fits 100 ms evenly it slides slowly.
 * The buffer may not wander with it, whatever the cycle. */
static void cycle_and_status(void)
{
    static const uint32_t cycles[] = { 250, 1000, 2000, 3000, 4000 };
    for (int i = 0; i < 5; i++) {
        eta_clock c;
        const double rate = 44100, dac = 1 + 12e-6, C = cycles[i] * 1e-6;
        eta_clock_init(&c, (uint32_t)rate, 0, 0);
        eta_clock_set_target(&c, 24);
        double sent = rate * .024, at = .0503, lo = 1e9, hi = -1e9;
        int64_t ppb = 0;
        for (long k = 1; k * C < 3600; k++) {
            double t = k * C;   /* the next cycle leaves at t; the last one left at t - C */
            for (; at <= t; at += .1 * (1 - 9e-6))
                ppb = eta_clock_on_status(&c, eta_clock_sent(&c, (uint64_t)sent, (uint64_t)((t - C) * 1e9), (uint64_t)(at * 1e9), cycles[i]),
                                          (uint64_t)(at * rate * dac), true, (uint64_t)(at * 1e9));
            double level = (sent - t * rate * dac) * 1000 / rate;
            if (t > 900) { lo = fmin(lo, level); hi = fmax(hi, level); }
            sent += rate * C * (1 + ppb * 1e-9);
        }
        assert(hi - lo < .2);
        assert(fabs((hi + lo) / 2 - (24 - cycles[i] / 2000.)) < .3);   /* the average is the target: half a cycle less just before a send */
    }
    printf("ok   the buffer holds within 0.2 ms at cycles of 0.25 to 4 ms\n");
}

/* Revision 1.12: under 10 ms, from the start of a stream, at 1.5 ms with a DAC whose offset isn't known yet. */
static void small_buffer(void)
{
    static const double dacs[] = { 0, 40, -80 };
    for (int i = 0; i < 3; i++) {
        eta_clock c;
        const double rate = 44100, dac = 1 + dacs[i] * 1e-6, C = 250e-6;
        eta_clock_init(&c, (uint32_t)rate, 0, 0);
        eta_clock_set_target_us(&c, 1500);
        double sent = rate * .0015, at = .0503, lo = 1e9, hi = -1e9;
        int64_t ppb = 0;
        for (long k = 1; k * C < 600; k++) {
            double t = k * C;
            for (; at <= t; at += .1)
                ppb = eta_clock_on_status(&c, eta_clock_sent(&c, (uint64_t)sent, (uint64_t)((t - C) * 1e9), (uint64_t)(at * 1e9), 250),
                                          (uint64_t)(at * rate * dac), true, (uint64_t)(at * 1e9));
            double level = (sent - t * rate * dac) * 1000 / rate;   /* its lowest, just before a send */
            lo = fmin(lo, level);
            hi = fmax(hi, level);
            sent += rate * C * (1 + ppb * 1e-9);
        }
        assert(lo > 1.0 && hi < 2.0);
    }
    eta_clock c;
    eta_clock_init(&c, 44100, 50000, 0);
    c.integral = -50 / ETA_KI_PPM_PER_MS_S;
    eta_clock_set_target_us(&c, 1500);
    assert(fabs(c.integral * ETA_KI_TIGHT + 50) < 1e-9);   /* the learned offset survives the change */
    int64_t ppb;
    double saved;
    eta_clock_save(&c, &ppb, &saved);
    assert(fabs(saved * ETA_KI_PPM_PER_MS_S + 50) < 1e-9);   /* and a restart */
    eta_clock_set_target_us(&c, 20000);
    assert(fabs(c.integral * ETA_KI_PPM_PER_MS_S + 50) < 1e-9 && c.target_ms == 20);
    printf("ok   small buffer: 1.5 ms held within 0.5 ms from the start, DACs 80 ppm off included\n");
}

int main(void)
{
    freeze_and_pause();
    buffer_target();
    cycle_and_status();
    small_buffer();
    static const double dacs[] = { -300, -80, 0, 80, 300 };
    printf("     DAC ppm  start   peak level error   offset settles (±2 ppm)   applied jitter\n");
    for (int s = 0; s < 2; s++)
        for (int i = 0; i < 5; i++) {
            result r = session(dacs[i], s, 8);
            printf("     %+5.0f    %-6s  %6.2f ms          %7.0f s                  ±%.1f ppm\n",
                   dacs[i], s ? "saved" : "zero", r.peak_ms, r.settle_s, r.jitter_ppm);
            assert(r.settle_s >= 0 && r.settle_s < 600);
        }
    printf("all passed\n");
    return 0;
}
