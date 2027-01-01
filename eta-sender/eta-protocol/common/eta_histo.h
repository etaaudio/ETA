/* Spacing histograms for status and STATUS summaries (design item 14, SPEC 6.3).
 * SPDX-License-Identifier: MIT
 *
 * One writer (the real-time thread) calls add and reset; any other thread
 * takes a snapshot. A sequence counter makes the snapshot consistent without
 * locks: the writer never waits, the reader retries. */
#ifndef ETA_HISTO_H
#define ETA_HISTO_H

#include <stdatomic.h>
#include <stdint.h>

#define ETA_HISTO_BUCKETS 800   /* 10 µs each: 0-7999 µs (two 4 ms cycles, SPEC 1.6), then one overflow bucket */
#define ETA_HISTO_US      10

typedef struct {
    _Atomic uint32_t seq;
    _Atomic uint32_t count[ETA_HISTO_BUCKETS + 1];
    _Atomic uint32_t max;
    _Atomic uint64_t n;
} eta_histo;

typedef struct {
    uint32_t count[ETA_HISTO_BUCKETS + 1];
    uint32_t max;
    uint64_t n;
} eta_histo_snap;

/* Writer side. A zeroed eta_histo is ready to use. */
void eta_histo_add(eta_histo *h, uint32_t us);
void eta_histo_reset(eta_histo *h);   /* at OPEN: summaries cover "since OPEN" */

/* Reader side. */
void eta_histo_snapshot(const eta_histo *h, eta_histo_snap *out);

/* p50, p99, p99.9 and maximum in µs, saturating at 65,535 as ARRIVAL_SUMMARY
 * needs. Percentiles report their bucket's lower edge, so they read up to 9 µs
 * low; anything in the overflow bucket reports the maximum. All zero when empty.
 * ponytail: 10 µs resolution; keep a per-bucket sum if finer is ever needed. */
void eta_histo_summary(const eta_histo_snap *s, uint16_t *p50, uint16_t *p99, uint16_t *p999, uint16_t *max);

#endif
