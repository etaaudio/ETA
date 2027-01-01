/* eta_sync: lag estimate and follower slips (SPEC 10.3). SPDX-License-Identifier: MIT */
#include "eta_sync.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

#define RATE 48000u
#define CYCLE_NS 500000ull

static uint32_t step = 1;   /* frames per slip: 2 for DoP */
static uint64_t tau_ns;     /* 0: the group default; local follower DACs (eta-rx poll.c) set these */
static uint32_t band_ns;
static uint64_t from_ns;    /* measure the worst error from here; 0: 3 s + tau */

/* Two simulated DACs: the leader sets the pace (the sender follows it, so arrivals run at its
 * rate); the follower's crystal is ppm off. Returns the follower's worst error after settling, frames. */
static double run(double ppm, double secs, double noise, uint32_t *slips)
{
    eta_sync lead, fol;
    eta_sync_reset(&lead, RATE);
    eta_sync_reset(&fol, RATE);
    fol.step = step;
    fol.tau_ns = tau_ns;
    fol.band_ns = band_ns;
    double lead_played = 0, fol_played = -50;    /* the follower starts 50 frames (~1 ms) early */
    double worst = 0, per_cycle = RATE * CYCLE_NS / 1e9;
    uint64_t pos = 2400;                          /* 50 ms ahead of the leader */
    for (uint64_t t = 0; t < (uint64_t)(secs * 1e9); t += CYCLE_NS) {
        lead_played += per_cycle;
        fol_played += per_cycle * (1 + ppm / 1e6);
        pos += (uint64_t)per_cycle;
        double jitter = ((t / CYCLE_NS) % 7) * 0.3;   /* arrival noise, frames */
        static uint32_t rnd = 1;
        rnd = rnd * 1664525u + 1013904223u;
        double q = noise * ((rnd >> 8) / 16777216.0 - 0.5);   /* DAC delay read in steps: ALSA reports per period */
        eta_sync_sample(&lead, pos, lead_played - jitter, t);
        eta_sync_sample(&fol, pos, fol_played - jitter + q, t);
        int r = eta_sync_slip(&fol, eta_sync_lag_ns(&lead, 0), 0);
        assert(r != ETA_SLIP_REALIGN);
        if (r == ETA_SLIP_DROP) fol_played += step;     /* skipping a frame plays the next one sooner */
        if (r == ETA_SLIP_REPEAT) fol_played -= step;
        if (t > (from_ns ? from_ns : 3000000000ull + tau_ns)) {
            double e = fabs(fol_played - lead_played);
            if (e > worst) worst = e;
        }
    }
    *slips = fol.slips;
    return worst;
}

int main(void)
{
    uint32_t slips;
    for (double ppm = -150; ppm <= 150; ppm += 75) {
        double w = run(ppm, 30, 0, &slips);
        printf("ppm %+5.0f: worst %.2f frames (%.1f us), %u slips\n", ppm, w, w * 1e6 / RATE, slips);
        assert(w <= 2.0);   /* 42 us at 48 kHz: well inside the 100 us bound */
        double want = 50 + fabs(ppm) * 1e-6 * RATE * 30;   /* the initial offset, then the drift */
        assert(slips >= want * 0.9 - 5 && slips <= want * 1.1 + 5);
    }
    /* coarse delay reports (a 1 ms USB period: +-24 frames) average out */
    double w = run(100, 30, 48, &slips);
    printf("ppm +100, 1 ms delay steps: worst %.2f frames (%.1f us), %u slips\n", w, w * 1e6 / RATE, slips);
    assert(w <= 4.0);
    /* local follower DACs: 4 s filter, 20 us deadband. 1 ms delay steps and 4 ppm of drift must
     * slip only for the drift, not hunt back and forth (seen on real USB DACs with the 0.5 s filter) */
    tau_ns = 4000000000ull, band_ns = 20000;
    w = run(4, 60, 48, &slips);
    printf("ppm +4, 1 ms delay steps, local DAC filter: worst %.2f frames (%.1f us), %u slips\n", w, w * 1e6 / RATE, slips);
    assert(w <= 4.0 && slips <= 50 + 4e-6 * RATE * 60 + 10);
    /* and 100 ppm apart (ci_loopback.sh's dac pass) is caught up by 5 s, within its 100 us */
    from_ns = 5000000000ull;
    w = run(100, 30, 0, &slips);
    printf("ppm +100, local DAC filter, from 5 s: worst %.2f frames (%.1f us), %u slips\n", w, w * 1e6 / RATE, slips);
    assert(w <= 4.8);
    tau_ns = 0, band_ns = 0, from_ns = 0;
    /* DoP: two frames per slip, half as many slips, no hunting back and forth */
    step = 2;
    w = run(100, 30, 0, &slips);
    printf("ppm +100, DoP (2-frame slips): worst %.2f frames (%.1f us), %u slips\n", w, w * 1e6 / RATE, slips);
    assert(w <= 3.0 && slips >= (50 + 144) / 2 * 0.9 - 5 && slips <= (50 + 144) / 2 * 1.1 + 5);
    step = 1;
    /* far off: realign, not thousands of slips */
    eta_sync s;
    eta_sync_reset(&s, RATE);
    eta_sync_sample(&s, 48000, 0, 0);   /* 1 s of lag */
    assert(eta_sync_slip(&s, 50000000, 0) == ETA_SLIP_NONE);   /* one sample: not settled */
    eta_sync_sample(&s, 48000 + 24000, 24000, ETA_SYNC_TAU_NS);
    assert(eta_sync_slip(&s, 50000000, 0) == ETA_SLIP_REALIGN && !s.have);
    /* no estimate yet: never slip */
    assert(eta_sync_slip(&s, 0, 0) == ETA_SLIP_NONE);
    /* DAC latency: lag_ns includes it; the start rule takes it off */
    eta_sync_reset(&s, RATE);
    eta_sync_sample(&s, 2400, 0, 0);
    assert(eta_sync_lag_ns(&s, 1000) == 50001000);
    assert(eta_sync_start_frames(RATE, 50001000, 1000) == 2400);
    /* an output that hangs, or a clock that was set: more than 32 bits of ns hold, either way */
    eta_sync_reset(&s, RATE);
    eta_sync_sample(&s, 0, 120000, 0);   /* -2.5 s */
    assert(eta_sync_lag_ns(&s, 0) == INT32_MIN && eta_sync_lag_ns(&s, -1000) == INT32_MIN);
    eta_sync_reset(&s, RATE);
    eta_sync_sample(&s, 120000, 0, 0);
    assert(eta_sync_lag_ns(&s, 0) == INT32_MAX && eta_sync_lag_ns(&s, 60000000) == INT32_MAX);
    puts("sync ok");
    return 0;
}
