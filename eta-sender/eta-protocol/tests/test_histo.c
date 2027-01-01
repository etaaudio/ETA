/* Histogram summaries and the lock-free snapshot. SPDX-License-Identifier: MIT
 * Build: see tests/run.sh (runs under ThreadSanitizer) */
#include "eta_histo.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

static eta_histo h;

static void sum(uint16_t want50, uint16_t want99, uint16_t want999, uint16_t wantmax)
{
    eta_histo_snap s;
    uint16_t a, b, c, d;
    eta_histo_snapshot(&h, &s);
    eta_histo_summary(&s, &a, &b, &c, &d);
    if (a != want50 || b != want99 || c != want999 || d != wantmax) {
        printf("FAIL got %u %u %u %u, want %u %u %u %u\n", a, b, c, d, want50, want99, want999, wantmax);
        assert(0);
    }
}

static void summaries(void)
{
    sum(0, 0, 0, 0);                                     /* empty */
    for (int i = 0; i < 1000; i++) eta_histo_add(&h, 500);
    sum(500, 500, 500, 500);                             /* steady 500 µs reads exactly */
    eta_histo_reset(&h);
    for (uint32_t i = 0; i < 1000; i++) eta_histo_add(&h, i);
    sum(490, 980, 990, 999);                             /* bucket lower edges */
    eta_histo_reset(&h);
    for (int i = 0; i < 999; i++) eta_histo_add(&h, 500);
    eta_histo_add(&h, 70000);                            /* one stall: overflow bucket, saturated */
    sum(500, 500, 500, 65535);
    eta_histo_reset(&h);
    for (int i = 0; i < 997; i++) eta_histo_add(&h, 500);
    for (int i = 0; i < 3; i++) eta_histo_add(&h, 2500); /* 0.3% past 2 ms: p99.9 reports the max */
    sum(500, 500, 2500, 2500);
}

/* A writer adds as fast as it can; every snapshot must be self-consistent. */
#define ADDS 2000000
static void *writer(void *arg)
{
    (void)arg;
    for (uint32_t i = 0; i < ADDS; i++) eta_histo_add(&h, i % 2500);
    return NULL;
}

static void concurrent(void)
{
    pthread_t t;
    eta_histo_reset(&h);
    assert(!pthread_create(&t, NULL, writer, NULL));
    eta_histo_snap s;
    uint64_t last = 0;
    for (int k = 0; k < 20000; k++) {
        eta_histo_snapshot(&h, &s);
        uint64_t total = 0;
        for (int i = 0; i <= ETA_HISTO_BUCKETS; i++) total += s.count[i];
        assert(total == s.n && s.n >= last);
        last = s.n;
    }
    pthread_join(t, NULL);
    eta_histo_snapshot(&h, &s);
    assert(s.n == ADDS && s.max == 2499);
}

int main(void)
{
    summaries();
    printf("ok   summaries: empty, steady, spread, overflow, saturation\n");
    concurrent();
    printf("ok   snapshots consistent under a concurrent writer\nall passed\n");
    return 0;
}
