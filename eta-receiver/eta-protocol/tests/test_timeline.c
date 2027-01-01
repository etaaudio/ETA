/* Design item 55. SPDX-License-Identifier: MIT
 * Build: cc -std=c11 -O2 -Wall -Wextra -Werror -I common common/eta_timeline.c tests/test_timeline.c -o /tmp/test_timeline */
#include "eta_timeline.h"
#include "eta_proto.h"
#include "eta_tuning.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

typedef __int128 i128;

static const uint32_t rates[] = { 44100, 48000, 88200, 96000, 176400, 192000, 352800,
                                  384000, 705600, 768000, 1411200 /* DSD1024 word rate */ };
static const eta_timebase tbs[] = { { 125, 3 } /* Apple Silicon, 24 MHz */, { 1, 1 } };

static uint64_t ns_to_ticks(uint64_t ns, const eta_timebase *tb) { return (uint64_t)((i128)ns * tb->denom / tb->numer); }

/* Plays the plug-in (laps, anchors) and etad (cycles) against each other.
 * ppb_slew != 0 ramps the offset at that many ppb/s, bouncing between ±500 ppm. */
static void run(uint32_t rate, const eta_timebase *tb, int64_t ppb0, int64_t ppb_slew, double hours)
{
    const uint32_t ring = rate / 4;                       /* 250 ms */
    const uint64_t t0 = 123456789012ull;                  /* arbitrary non-zero host start */
    eta_lap lap;
    eta_anchor anc = { 0 };
    eta_lap_init(&lap, t0, ring, rate, *tb);

    int64_t ppb = ppb0, dir = 1;
    eta_anchor_publish(&anc, &lap, ppb);
    eta_lap cur = lap;              /* lap whose anchor is live */
    eta_lap_next(&lap, ppb);        /* lap = next lap start */

    /* Exact integral of the rate: sum over laps is ring_frames each, so the
     * timeline is right if target_pos at every lap boundary lands on sample(k). */
    const uint64_t cycle = ns_to_ticks(ETA_CYCLE_NS, tb);
    const uint64_t end = t0 + ns_to_ticks((uint64_t)(hours * 3600e9), tb);
    const uint64_t dense_until = t0 + ns_to_ticks(120000000000ull, tb);   /* every cycle for 2 minutes */
    int64_t read_pos = 0, last_due = -1, max_jump = 0, max_boundary_err = 0;

    for (uint64_t now = t0 + cycle; now < end; ) {   /* first cycle is one cycle in */
        while (now >= lap.host) {   /* plug-in publishes the next lap */
            eta_anchor_val v = eta_anchor_read(&anc);
            int64_t at = eta_target_pos(&v, lap.host, rate, tb);
            int64_t err = llabs(at - (int64_t)lap.sample);
            if (err > max_boundary_err) max_boundary_err = err;
            if (ppb_slew) {         /* change the offset once per lap, within the slew limit */
                ppb += dir * ppb_slew / 4;
                if (ppb >= ETA_PPB_CAP || ppb <= -ETA_PPB_CAP) dir = -dir;
            }
            eta_anchor_publish(&anc, &lap, ppb);
            cur = lap;
            eta_lap_next(&lap, ppb);
        }
        eta_anchor_val v = eta_anchor_read(&anc);
        int64_t target = eta_target_pos(&v, now, rate, tb);
        int64_t due = target - read_pos;
        assert(due >= 0);
        read_pos = target;
        if (last_due >= 0 && llabs(due - last_due) > max_jump) max_jump = llabs(due - last_due);
        last_due = due;
        if (now >= dense_until && now + 2 * cycle < lap.host) {
            /* after 2 minutes, jump to just before each lap boundary and check
             * the cycles that cross it: that is where a jump would show */
            now = lap.host - 2 * cycle;
            v = eta_anchor_read(&anc);
            read_pos = eta_target_pos(&v, now, rate, tb);
            last_due = -1;
        }
        now += cycle;
    }
    (void)cur;
    if (max_jump > 2 || max_boundary_err > 1) {
        printf("FAIL rate %u tb %u/%u ppb %lld slew %lld: due jump %lld, boundary err %lld\n",
               rate, tb->numer, tb->denom, (long long)ppb0, (long long)ppb_slew,
               (long long)max_jump, (long long)max_boundary_err);
        exit(1);
    }

    /* Total frames vs the exact rate integral, at a constant offset. */
    if (!ppb_slew) {
        eta_anchor_val v0 = { 0, t0, ppb0 };
        uint64_t dt = end - t0;
        i128 exact_num = (i128)dt * tb->numer * rate * (1000000000ll + ppb0);
        i128 exact_den = (i128)tb->denom * 1000000000ll * 1000000000ll;
        int64_t exact = (int64_t)(exact_num / exact_den);
        eta_anchor_val v = eta_anchor_read(&anc);
        int64_t got = eta_target_pos(&v, end, rate, tb);
        assert(llabs(got - exact) <= 1);
        assert(eta_target_pos(&v0, end, rate, tb) == exact);
    }
}

static void edge_cases(void)
{
    const eta_timebase tb = { 125, 3 };
    /* now before the anchor: one tick early is at most one frame behind. */
    eta_anchor_val a = { 1000000, 5000000000ull, 0 };
    int64_t p = eta_target_pos(&a, a.host - 1, 44100, &tb);
    assert(p == 999999);
    assert(eta_target_pos(&a, a.host, 44100, &tb) == 1000000);
    /* a whole second early, at +500 ppm */
    a.ppb = 500000;
    assert(eta_target_pos(&a, a.host - 24000000, 48000, &tb) == 1000000 - 48024);
    /* a day after the anchor: no overflow at the fastest rate and extreme offset */
    a.ppb = -500000;
    int64_t day = eta_target_pos(&a, a.host + 24000000ull * 86400, 1411200, &tb);
    assert(day == 1000000 + (int64_t)(1411200.0 * 86400 * 0.9995));
}

static void pacing_table(void)
{
    /* design Pacing table: {rate, bytes/frame, packets@1500, packets@8960} */
    static const uint32_t t[][4] = {
        { 44100, 4, 1, 1 }, { 44100, 8, 1, 1 }, { 96000, 8, 1, 1 }, { 192000, 6, 1, 1 },
        { 192000, 8, 1, 1 }, { 352800, 8, 1, 1 }, { 384000, 8, 2, 1 }, { 768000, 8, 3, 1 },
        { 352800, 8, 1, 1 } /* DSD256 */, { 705600, 8, 2, 1 } /* DSD512 */, { 1411200, 8, 4, 1 } /* DSD1024 */ };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        assert(eta_packets_per_cycle(t[i][0], (uint16_t)t[i][1], 1476, ETA_CYCLE_US) == t[i][2]);
        assert(eta_packets_per_cycle(t[i][0], (uint16_t)t[i][1], 8936, ETA_CYCLE_US) == t[i][3]);
    }
    /* SPEC A.13 */
    assert(eta_packets_per_cycle(44100, 8, 1476, ETA_CYCLE_US) == 1);
    /* revision 1.6 cycles: 4 ms at 768 kHz S32 needs 3073 frames x 8 bytes = 17 packets of 1476; 250 us at 44.1 kHz, 1 */
    assert(eta_packets_per_cycle(768000, 8, 1476, 4000) == 17 && eta_packets_per_cycle(44100, 8, 1476, 250) == 1);
    assert(eta_packets_per_cycle(44100, 8, 1476, 2000) == 1 && eta_packets_per_cycle(44100, 8, 1476, 4000) == 1);   /* 178 frames x 8 = 1424 bytes */
    assert(eta_cycle_ok(125) && !eta_cycle_ok(375) && eta_packets_per_cycle(44100, 8, 1476, 125) == 1 && eta_packets_per_cycle(768000, 8, 1476, 125) == 1);
    assert(eta_cycle_ok(250) && eta_cycle_ok(4000) && !eta_cycle_ok(300) && !eta_cycle_ok(4250) && !eta_cycle_ok(0));
}

static void split(void)
{
    uint32_t o[4];
    assert(eta_split(23, 1, 184, o) == 23 && o[0] == 23);
    assert(eta_split(10, 3, 100, o) == 10 && o[0] == 4 && o[1] == 3 && o[2] == 3);
    assert(eta_split(2, 4, 100, o) == 2 && o[0] == 1 && o[1] == 1 && o[2] == 0 && o[3] == 0);
    assert(eta_split(0, 2, 100, o) == 0 && o[0] == 0 && o[1] == 0);
    /* over capacity: send the capacity, leave the rest */
    assert(eta_split(500, 2, 184, o) == 368 && o[0] == 184 && o[1] == 184);
    /* random: sums, capacity, earlier-gets-extra */
    srand(1);
    for (int i = 0; i < 100000; i++) {
        uint32_t pk = 1 + rand() % 4, cap = 1 + rand() % 1117, due = rand() % 5000, sum = 0;
        uint32_t n = eta_split(due, pk, cap, o);
        for (uint32_t j = 0; j < pk; j++) {
            assert(o[j] <= cap);
            if (j) assert(o[j] <= o[j - 1] && o[j - 1] - o[j] <= 1);
            sum += o[j];
        }
        assert(sum == n && n == (due < pk * cap ? due : pk * cap));
    }
}

/* The plug-in's process can end in the middle of a write: whoever reads must not wait for it for ever, and what is published after that counts. */
static void half_written(void)
{
    eta_anchor a = { 0 };
    eta_lap l;
    eta_lap_init(&l, 1000, 12000, 48000, tbs[1]);
    eta_anchor_publish(&a, &l, 7);
    eta_anchor_val v = eta_anchor_read(&a);
    assert(v.host == 1000 && v.sample == 0 && v.ppb == 7);
    atomic_fetch_add(&a.seq, 1);   /* it begins the next one, and is gone */
    v = eta_anchor_read(&a);
    assert(!v.host);
    for (int i = 0; i < 3; i++) {
        eta_lap_next(&l, 7);
        eta_anchor_publish(&a, &l, 7);
        v = eta_anchor_read(&a);
        assert(v.host == l.host && v.sample == l.sample && v.ppb == 7);
    }
}

int main(void)
{
    half_written();
    printf("ok   an anchor written halfway\n");
    edge_cases();
    pacing_table();
    split();
    printf("ok   edge cases, pacing table, split\n");
    for (size_t t = 0; t < 2; t++)
        for (size_t r = 0; r < sizeof rates / sizeof rates[0]; r++) {
            run(rates[r], &tbs[t], -500000, 0, 8);
            run(rates[r], &tbs[t], 0, 0, 8);
            run(rates[r], &tbs[t], 500000, 0, 8);
            run(rates[r], &tbs[t], 0, ETA_SLEW_PPB_PER_S, 8);
        }
    printf("ok   %zu rates x 2 timebases x {-500, 0, +500 ppm, 20 ppm/s ramp}, 8 h each\n",
           sizeof rates / sizeof rates[0]);
    printf("all passed\n");
    return 0;
}
