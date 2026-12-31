/* Songs sent ahead (SPEC 10.4): the sending side of one such stream. SPDX-License-Identifier: MIT
 * The play thread (source_test.c) puts decoded frames in and sends; the control queue says what the receiver reports.
 * The live path (sender.c) stays idle meanwhile. The last 64 MB sent are kept in wire format, for sending again. */
#include "etad.h"
#include "eta_ahead.h"
#include <pthread.h>
#include <string.h>
#include <sys/mman.h>

#define KEEP (64u << 20)          /* bytes kept, and most in flight; also how much must have played before it fills up again */
#define SPEED 4                   /* times playing speed... */
#define MOST_BYTES 6250000u       /* ...up to 50 Mbit/s, but never below 1.5 times playing speed */
#define MS 1000000ull

static struct {
    pthread_mutex_t mu;           /* t, over, running: both sides */
    eta_ahead_tx t;
    bool on, over, running;       /* on: such a stream was opened, and the play thread hasn't started another kind since */
    uint64_t heard_at;            /* over: where the DAC stopped */
    uint16_t gen;
    uint8_t peer[6];
    uint32_t rate, phys, cap;     /* cap: frames in a packet */
    eta_format wire;
    uint16_t bpf, bpf_phys;
    /* the play thread's */
    uint8_t *ring;
    uint64_t end, rest;           /* frames put in; rest: where it stopped, the receiver being full (0: it goes on) */
    uint64_t at;                  /* the last round */
    double due;                   /* frames */
    uint32_t seq;
} A = { .mu = PTHREAD_MUTEX_INITIALIZER };

#define LOCKED(...) do { pthread_mutex_lock(&A.mu); __VA_ARGS__; pthread_mutex_unlock(&A.mu); } while (0)

/* ---- the control queue ---- */

void ahead_open(const stream_params *p, uint32_t grant, uint64_t now)
{
    LOCKED(
        A.on = true;
        A.over = A.running = false;
        A.gen = p->gen;
        memcpy(A.peer, p->peer, 6);
        A.rate = p->rate; A.phys = p->phys; A.wire = p->wire; A.cap = p->cap_frames; A.bpf = p->bpf_wire; A.bpf_phys = p->bpf_phys;
        A.end = A.rest = 0; A.seq = 0; A.due = 0; A.at = now;
        eta_ahead_tx_reset(&A.t, grant, KEEP / A.bpf, now));
}
void ahead_none(void) { LOCKED(A.on = false); }
void ahead_status(uint64_t played, uint64_t arrived, bool running, uint64_t now) { LOCKED(eta_ahead_tx_status(&A.t, played, arrived, now); A.running = running); }
void ahead_nack(const uint8_t *v, int len, uint64_t now) { LOCKED(eta_ahead_tx_nack(&A.t, v, len, now)); }
void ahead_over(uint64_t played) { LOCKED(if (A.on && !A.over) { A.over = true; A.heard_at = played < A.t.next ? played : played == AHEAD_LAST ? A.t.played : A.t.next; }); }

/* The receiver may be silent this long: its music and 2 s. After that the stream is over there too. */
uint64_t ahead_until(void) { uint64_t u; LOCKED(u = A.t.heard + (A.t.arrived - A.t.played) * 1000000000ull / A.rate + 2000 * MS); return u; }

/* ---- both ---- */

bool ahead_on(void) { bool b; LOCKED(b = A.on); return b; }
bool ahead_is_over(uint64_t *played) { bool b; LOCKED(b = A.on && A.over; if (b && played) *played = A.heard_at); return b; }
uint16_t ahead_gen(void) { return A.gen; }

/* What the DAC plays now: it goes on between two reports, and without them. */
uint64_t ahead_heard(uint64_t now)
{
    uint64_t p;
    LOCKED(
        p = A.over ? A.heard_at : A.t.played;
        if (!A.over && A.running && now > A.t.heard) p += (now - A.t.heard) * A.rate / 1000000000ull;
        if (!A.over && p > A.t.arrived) p = A.t.arrived > A.t.played ? A.t.arrived : A.t.played);
    return p;
}
double ahead_stored_s(uint64_t now)
{
    uint64_t p = ahead_heard(now), a;
    LOCKED(a = A.on && !A.over && A.t.arrived > p ? A.t.arrived - p : 0);
    return a ? (double)a / A.rate : 0;
}

/* ---- the play thread ---- */

/* Frames to put in now: 0.1 s at the most ahead of what is sent. */
uint32_t ahead_room(void)
{
    uint64_t to;
    LOCKED(
        to = A.t.next + A.rate / 10;
        if (to > A.t.arrived + A.t.window) to = A.t.arrived + A.t.window);
    return to > A.end ? (uint32_t)(to - A.end) : 0;
}

/* n frames as decoded. False: no memory. */
bool ahead_put(const uint8_t *in, uint32_t n)
{
    if (!A.ring) {
        void *m = mmap(NULL, KEEP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        if (m == MAP_FAILED) return false;
        A.ring = m;
    }
    uint32_t size = KEEP / A.bpf;
    static eta_shape shape;   /* crossfeed; songs need no dither without it */
    if (!A.end) shape.begun = false;
    shape_now(&shape);
    while (n) {
        uint32_t at = (uint32_t)(A.end % size), k = size - at < n ? size - at : n;
        eta_shape_run(&shape, phys_of(A.phys), A.wire, A.rate, in, A.ring + (size_t)at * A.bpf, k);
        in += (size_t)k * A.bpf_phys;
        A.end += k;
        n -= k;
    }
    return true;
}

/* One round: what is due since the last. False: there was nothing to send. */
bool ahead_send(uint64_t now)
{
    static uint8_t pkt[ETA_MAX_PACKET];
    double speed = SPEED * (double)A.rate, most = (double)MOST_BYTES / A.bpf;
    if (speed > most) speed = most;
    if (speed < 1.5 * A.rate) speed = 1.5 * A.rate;
    A.due += speed * (double)(now - A.at) / 1e9;
    A.at = now;
    double burst = speed * 0.012 > 2.0 * A.cap ? speed * 0.012 : 2.0 * A.cap;   /* a thread that woke late doesn't catch up in one rush */
    if (A.due > burst) A.due = burst;
    uint32_t size = KEEP / A.bpf;
    bool any = false;
    while (A.due >= A.cap) {
        uint64_t pos = 0;
        uint32_t n;
        LOCKED(
            uint64_t full = A.t.played + A.t.grant; uint64_t gap = A.t.grant / 4 < size ? A.t.grant / 4 : size;
            if (!A.rest && A.t.next >= full) A.rest = A.t.next;
            else if (A.rest && full >= A.rest + gap) A.rest = 0;   /* so the network rests in between */
            A.t.end = A.rest ? A.rest : A.end;
            n = eta_ahead_tx_next(&A.t, A.cap, now, &pos));
        if (!n) break;
        uint32_t at = (uint32_t)(pos % size), k = size - at < n ? size - at : n;
        memcpy(pkt + ETA_AUDIO_HDR, A.ring + (size_t)at * A.bpf, (size_t)k * A.bpf);
        memcpy(pkt + ETA_AUDIO_HDR + (size_t)k * A.bpf, A.ring, (size_t)(n - k) * A.bpf);
        eta_audio_hdr h = { A.gen, (uint16_t)n, A.seq++, 0, pos };
        eta_audio_hdr_write(pkt, &h);
        W.send(A.peer, pkt, ETA_AUDIO_HDR + (size_t)n * A.bpf);   /* one that fails is asked for again */
        atomic_fetch_add_explicit(&W.packets, 1, memory_order_relaxed);
        A.due -= n;
        any = true;
    }
    return any;
}

/* Everything put in has been played. */
bool ahead_played_out(void) { bool b; LOCKED(b = (A.over ? A.heard_at : A.t.played) >= A.end); return b; }

/* Nothing plays any more: the memory back. */
void ahead_free(void)
{
    ahead_none();
    if (A.ring) munmap(A.ring, KEEP);
    A.ring = NULL;
}
