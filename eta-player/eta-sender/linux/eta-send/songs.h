/* Songs sent ahead (SPEC 10.4): the sending side of one such stream, for eta-send's main loop. SPDX-License-Identifier: MIT
 * As mac/Daemon/ahead.c, without its locks: here one thread decodes, sends and hears the answers. No I/O and no clock.
 * The last SONGS_KEEP bytes sent are kept in wire format, for sending again. */
#ifndef ETA_SONGS_H
#define ETA_SONGS_H

#include "eta_ahead.h"
#include "eta_feed.h"
#include "eta_format.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define SONGS_KEEP (64u << 20)      /* bytes kept, and most in flight; also how much must have played before it fills up again */
#define SONGS_SPEED 4               /* times playing speed... */
#define SONGS_MOST 6250000u         /* ...up to 50 Mbit/s, but never below 1.5 times playing speed */
#define SONGS_LAST UINT64_MAX       /* songs_over: the receiver can't say where */

typedef struct {
    eta_ahead_tx t;
    bool on, over, running;         /* on: the last stream opened was one, over or not */
    uint64_t heard_at;              /* over: where the DAC stopped */
    uint16_t gen;
    uint32_t rate, cap;             /* cap: frames in a packet */
    eta_phys phys;
    eta_format wire;
    uint32_t bpf, bpf_phys;
    uint8_t *ring;
    uint64_t end, rest;             /* frames put in; rest: where it stopped, the receiver being full (0: it goes on) */
    uint64_t at;                    /* the last round */
    double due;                     /* frames */
    uint32_t seq;
} songs_tx;

/* The memory for it: before the receiver is asked. */
static inline bool songs_memory(songs_tx *a) { return a->ring || (a->ring = malloc(SONGS_KEEP)); }
static inline void songs_free(songs_tx *a) { free(a->ring); a->ring = NULL; }

static inline void songs_open(songs_tx *a, uint16_t gen, eta_phys phys, eta_format wire, uint32_t rate, uint32_t cap, uint32_t grant, uint64_t now)
{
    uint8_t *ring = a->ring;
    memset(a, 0, sizeof *a);
    a->ring = ring;
    a->on = true;
    a->gen = gen;
    a->phys = phys;
    a->wire = wire;
    a->rate = rate;
    a->cap = cap;
    a->bpf = eta_bytes_per_frame(wire);
    a->bpf_phys = phys == ETA_PHYS_S16 ? 4 : phys == ETA_PHYS_S24_3 ? 6 : 8;
    a->at = now;
    eta_ahead_tx_reset(&a->t, grant, SONGS_KEEP / a->bpf, now);
}

static inline void songs_over(songs_tx *a, uint64_t played)
{
    if (!a->on || a->over) return;
    a->over = true;
    a->heard_at = played == SONGS_LAST ? a->t.played : played < a->t.next ? played : a->t.next;
}

/* The receiver may be silent until then: its music and 2 s. After that the stream is over there too. */
static inline uint64_t songs_until(const songs_tx *a) { return a->t.heard + (a->t.arrived - a->t.played) * 1000000000ull / a->rate + 2000000000ull; }

/* What the DAC plays now: it goes on between two reports, and without them. */
static inline uint64_t songs_heard(const songs_tx *a, uint64_t now)
{
    if (a->over) return a->heard_at;
    uint64_t p = a->t.played;
    if (a->running && now > a->t.heard) p += (now - a->t.heard) * a->rate / 1000000000ull;
    if (p > a->t.arrived) p = a->t.arrived > a->t.played ? a->t.arrived : a->t.played;
    return p;
}

static inline double songs_stored_s(const songs_tx *a, uint64_t now)
{
    uint64_t p = songs_heard(a, now);
    return a->on && !a->over && a->t.arrived > p ? (double)(a->t.arrived - p) / a->rate : 0;
}

/* Frames to put in now: 0.1 s at the most ahead of what is sent. */
static inline uint32_t songs_room(const songs_tx *a)
{
    uint64_t to = a->t.next + a->rate / 10;
    if (to > a->t.arrived + a->t.window) to = a->t.arrived + a->t.window;
    return to > a->end ? (uint32_t)(to - a->end) : 0;
}

/* n frames as decoded; shape: crossfeed */
static inline void songs_put(songs_tx *a, eta_shape *shape, const uint8_t *in, uint32_t n)
{
    uint32_t size = SONGS_KEEP / a->bpf;
    if (!a->end) shape->begun = false;
    while (n) {
        uint32_t at = (uint32_t)(a->end % size), k = size - at < n ? size - at : n;
        eta_shape_run(shape, a->phys, a->wire, a->rate, in, a->ring + (size_t)at * a->bpf, k);
        in += (size_t)k * a->bpf_phys;
        a->end += k;
        n -= k;
    }
}

/* Once a round: what is due since the last... */
static inline void songs_round(songs_tx *a, uint64_t now)
{
    double speed = SONGS_SPEED * (double)a->rate, most = (double)SONGS_MOST / a->bpf;
    if (speed > most) speed = most;
    if (speed < 1.5 * a->rate) speed = 1.5 * a->rate;
    a->due += speed * (double)(now - a->at) / 1e9;
    a->at = now;
    double burst = speed * 0.012 > 2.0 * a->cap ? speed * 0.012 : 2.0 * a->cap;   /* a loop that woke late doesn't catch up in one rush */
    if (a->due > burst) a->due = burst;
}

/* ...and its packets, one by one: the length written to pkt, or 0. */
static inline size_t songs_packet(songs_tx *a, uint8_t *pkt, uint64_t now)
{
    uint32_t size = SONGS_KEEP / a->bpf;
    if (a->due < a->cap) return 0;
    uint64_t full = a->t.played + a->t.grant, gap = a->t.grant / 4 < size ? a->t.grant / 4 : size, pos = 0;
    if (!a->rest && a->t.next >= full) a->rest = a->t.next;
    else if (a->rest && full >= a->rest + gap) a->rest = 0;   /* so the network rests in between */
    a->t.end = a->rest ? a->rest : a->end;
    uint32_t n = eta_ahead_tx_next(&a->t, a->cap, now, &pos);
    if (!n) return 0;
    uint32_t at = (uint32_t)(pos % size), k = size - at < n ? size - at : n;
    memcpy(pkt + ETA_AUDIO_HDR, a->ring + (size_t)at * a->bpf, (size_t)k * a->bpf);
    memcpy(pkt + ETA_AUDIO_HDR + (size_t)k * a->bpf, a->ring, (size_t)(n - k) * a->bpf);
    eta_audio_hdr h = { a->gen, (uint16_t)n, a->seq++, 0, pos };
    eta_audio_hdr_write(pkt, &h);
    a->due -= n;
    return ETA_AUDIO_HDR + (size_t)n * a->bpf;
}

/* Everything put in has been played. */
static inline bool songs_played_out(const songs_tx *a) { return (a->over ? a->heard_at : a->t.played) >= a->end; }

#endif
