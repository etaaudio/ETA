/* SPDX-License-Identifier: MIT */
#include "eta_histo.h"

#define RLX memory_order_relaxed

/* Writer: seq goes odd, fields change, seq goes even. Relaxed loads of our own
 * fields are fine because only this thread writes them. */
static uint32_t begin(eta_histo *h)
{
    uint32_t s = atomic_load_explicit(&h->seq, RLX);
    atomic_store_explicit(&h->seq, s + 1, RLX);
    atomic_thread_fence(memory_order_release);
    return s;
}

static void end(eta_histo *h, uint32_t s) { atomic_store_explicit(&h->seq, s + 2, memory_order_release); }

void eta_histo_add(eta_histo *h, uint32_t us)
{
    uint32_t b = us / ETA_HISTO_US;
    if (b > ETA_HISTO_BUCKETS) b = ETA_HISTO_BUCKETS;
    uint32_t s = begin(h);
    atomic_store_explicit(&h->count[b], atomic_load_explicit(&h->count[b], RLX) + 1, RLX);
    if (us > atomic_load_explicit(&h->max, RLX)) atomic_store_explicit(&h->max, us, RLX);
    atomic_store_explicit(&h->n, atomic_load_explicit(&h->n, RLX) + 1, RLX);
    end(h, s);
}

void eta_histo_reset(eta_histo *h)
{
    uint32_t s = begin(h);
    for (int i = 0; i <= ETA_HISTO_BUCKETS; i++) atomic_store_explicit(&h->count[i], 0, RLX);
    atomic_store_explicit(&h->max, 0, RLX);
    atomic_store_explicit(&h->n, 0, RLX);
    end(h, s);
}

void eta_histo_snapshot(const eta_histo *h, eta_histo_snap *out)
{
    eta_histo *w = (eta_histo *)h;   /* C11 atomic loads take non-const pointers on some compilers */
    for (;;) {
        uint32_t s1 = atomic_load_explicit(&w->seq, memory_order_acquire);
        if (s1 & 1) continue;
        for (int i = 0; i <= ETA_HISTO_BUCKETS; i++) out->count[i] = atomic_load_explicit(&w->count[i], RLX);
        out->max = atomic_load_explicit(&w->max, RLX);
        out->n = atomic_load_explicit(&w->n, RLX);
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&w->seq, RLX) == s1) return;
    }
}

static uint16_t sat(uint64_t v) { return v > 65535 ? 65535 : (uint16_t)v; }

/* Value at rank ceil(n * permille / 1000). */
static uint16_t pct(const eta_histo_snap *s, uint32_t permille)
{
    uint64_t rank = (s->n * permille + 999) / 1000, cum = 0;
    if (!rank) rank = 1;
    for (uint32_t b = 0; b < ETA_HISTO_BUCKETS; b++) {
        uint32_t c = s->count[b];
        if (cum + c >= rank) return sat((uint64_t)b * ETA_HISTO_US);
        cum += c;
    }
    return sat(s->max);
}

void eta_histo_summary(const eta_histo_snap *s, uint16_t *p50, uint16_t *p99, uint16_t *p999, uint16_t *max)
{
    if (!s->n) { *p50 = *p99 = *p999 = *max = 0; return; }
    *p50 = pct(s, 500);
    *p99 = pct(s, 990);
    *p999 = pct(s, 999);
    *max = sat(s->max);
}
