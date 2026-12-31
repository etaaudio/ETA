/* 2.8.1's receiver behind plain functions, for rx_tests.blood: the ring, the pairing table, and the whole polling thread on a clock that
 * the test sets. SPDX-License-Identifier: MIT */
#include "rx_rx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

struct rx rx;
static uint64_t now_mono, now_raw, now_real;
uint64_t rx_mono(void) { return now_mono; }
static int fake_clock(clockid_t id, struct timespec *t)
{
    uint64_t v = id == CLOCK_REALTIME ? now_real : now_raw;
    t->tv_sec = (time_t)(v / 1000000000ull);
    t->tv_nsec = (long)(v % 1000000000ull);
    return 0;
}
#define clock_gettime fake_clock
#include "rx_sim_sink.c"
#include "rx_poll.c"

void net_drop_admin(void) {}
int net_next(net_t *n, net_pkt *k) { (void)n; (void)k; return 0; }
void net_release(net_t *n, net_pkt *k) { (void)n; (void)k; }
void net_wait(net_t *n, uint64_t until) { (void)n; (void)until; }

/* ---- the ring ---- */

static ring_t r;
void c_ring_reset(uint8_t f, uint32_t rate)
{
    if (!r.buf) ring_alloc(&r);
    ring_reset(&r, (eta_format)f, rate);
}
int c_ring_put(uint64_t pos, const uint8_t *s, size_t n, uint32_t frames) { (void)n; return ring_put(&r, pos, s, frames); }
void c_ring_take(uint32_t d, uint8_t *o, size_t n) { ring_take_dac(&r, (int)d, o, (uint32_t)(n / r.bpf)); }
void c_ring_skip(uint32_t d, uint32_t frames) { ring_take_dac(&r, (int)d, NULL, frames); }
void c_ring_repeat(uint32_t n) { ring_repeat(&r, n); }
void c_ring_seek(uint32_t d, uint64_t pos) { ring_seek(&r, (int)d, pos); }
void c_ring_release(uint32_t d) { ring_release(&r, (int)d); }
void c_ring_mute(uint32_t d, uint32_t n) { r.mute[d] = n; }
void c_ring_state(uint64_t *o, size_t n)
{
    if (n < 12) return;
    uint64_t v[12] = { r.base, r.hi, r.gaps, (uint64_t)ring_ahead(&r), ring_dop(&r), r.cur[1], r.cur[2], r.cur[3], r.mute[1], r.mute[2], r.mute[3] };
    memcpy(o, v, sizeof v);
}

/* ---- the pairing table ---- */

static rx_peers t;
/* s: with its NUL. The address as it is written, or nothing */
int c_addr(const uint8_t *s, size_t n, uint8_t *o, size_t cap)
{
    (void)n;
    rx_addr a;
    if (rx_addr_parse((const char *)s, &a)) return -1;
    rx_addr_id(&a, (char *)o, cap);
    return (int)strlen((char *)o);
}
void c_peers_parse(const uint8_t *b, size_t n) { rx_peers_parse(&t, (const char *)b, n); }
int c_peers_format(uint8_t *o, size_t cap) { return (int)rx_peers_format(&t, (char *)o, cap); }
/* id: 16 bytes or none */
int c_peers_do(uint8_t what, const uint8_t *s, size_t n, uint16_t port, const uint8_t *id, size_t idn, uint32_t i)
{
    (void)n;
    rx_addr a;
    memset(&a, 0, sizeof a);
    if (what < 4 && rx_addr_parse((const char *)s, &a)) return -100;
    if (a.udp) a.in6.sin6_port = port;
    if (!idn) id = NULL;
    switch (what) {
    case 0: return rx_peers_match_hello(&t, &a, id);
    case 1: return (int)i < t.n ? (int)rx_peers_heard(&t, (int)i, &a, id) : -100;
    case 2: return rx_peers_add(&t, &a, id);
    case 3: return rx_peers_by_addr(&t, &a);
    case 4: return rx_peers_by_text(&t, (const char *)s);
    case 5: return rx_peers_by_host(&t, id);
    case 6: if ((int)i < t.n) rx_peers_del(&t, (int)i); return 0;
    case 7: if ((int)i < t.n && id) { t.p[i].has_host = true; memcpy(t.p[i].host, id, 16); } return 0;
    }
    return -100;
}

/* ---- songs sent ahead ---- */

static void song_memory(void)
{
    static bool mem;
    if (!mem) ahead_alloc();
    mem = true;
}
void c_song_memory(const uint8_t *path, size_t n)
{
    static char kept[256];
    snprintf(kept, sizeof kept, "%.*s", (int)n, (const char *)path);
    ahead_meminfo = kept;
    song_memory();
}
void c_song_open(uint8_t f, uint32_t rate, uint32_t cap, uint64_t now)
{
    c_ring_reset(f, rate);
    ahead_open(&r, (eta_format)f, rate, cap, NULL, now);
}
int c_song_put(uint64_t pos, const uint8_t *s, size_t n, uint32_t frames, uint64_t now) { (void)n; return ahead_put(pos, s, frames, now); }
uint32_t c_song_want(uint32_t want, uint8_t running, uint8_t low, uint64_t now) { return ahead_want(want, running, low, now); }
void c_song_do(uint8_t what)
{
    if (what == 0) ahead_dry();
    if (what == 1) ahead_end(true);
    if (what == 2) ahead_end(false);
    if (what == 3) ahead_mind(true);
    if (what == 4) ahead_mind(false);
}
/* committed, ring level, arrived to, base, alive, holes, the first hole; frames still to fade, gaps, room and free memory */
void c_song_state(int64_t delay, uint64_t *o, size_t n)
{
    static rx_snap s;
    if (n < 12) return;
    ahead_snap(&s, delay);
    uint64_t v[12] = { s.committed, (uint64_t)s.ring_level, s.arrived_to, s.song_base, s.last_audio_ns, (uint64_t)s.holes, s.holes ? s.hole[0].from : 0,
                       s.holes ? s.hole[0].to : 0, ahead_fading(), r.gaps, ahead_room(), ahead_free() };
    memcpy(o, v, sizeof v);
}

/* ---- the polling thread ---- */

void c_poll_new(uint32_t dacs, uint8_t verify, uint8_t quiet)
{
    song_memory();
    uint8_t *b = rx.ring.buf, *h = rx.ring.have;
    memset(&rx, 0, sizeof rx);
    memset(&p, 0, sizeof p);
    memset(sim, 0, sizeof sim);
    memset(scratch, 0, sizeof scratch);
    rx.ring.buf = b;
    rx.ring.have = h;
    if (!b) ring_alloc(&rx.ring);
    pthread_mutex_init(&rx.cfg_mu, NULL);
    pthread_mutex_init(&rx.snap_mu, NULL);
    rx.sink = &sim_sink;
    rx.ndev = (int)dacs;
    rx.verify = verify;
    rx.dac_quiet_start = quiet;
}
void c_clock(uint64_t mono, uint64_t raw, uint64_t real) { now_mono = mono; now_raw = raw; now_real = real; }
uint64_t c_time(uint8_t which) { return which == 0 ? now_mono : which == 1 ? now_raw : now_real; }
void c_levels(uint32_t buffer_us, uint32_t cycle_us, const int32_t *lat, size_t n)
{
    rx.buffer_us = buffer_us;
    rx.cycle_us = cycle_us;
    for (size_t i = 0; i < n && i < RX_MAX_DACS; i++) rx.lat_ns[i] = lat[i];
}
/* flags: 1 open, 2 accepting, 4 paired, 8 has a target */
void c_cfg(uint32_t seq, uint8_t flags, uint16_t gen, uint8_t f, uint32_t rate, const uint8_t *mac, size_t n, int32_t target, uint32_t ahead, uint8_t dacs)
{
    rx_cfg c = { .seq = seq, .open = flags & 1, .accepting = flags & 2, .gen = gen, .fmt = (eta_format)f, .rate = rate, .paired = flags & 4,
                 .has_target = flags & 8, .target_ns = target, .ahead = ahead, .dacs = dacs };
    memcpy(c.peer.mac, mac, n < 6 ? n : 6);
    rx.cfg = c;
}
void c_rate(uint32_t d, uint32_t rate) { sim_sink.open((int)d, 0, rate); }
void c_ppm(uint32_t d, double ppm) { rx.sim_ppm[d] = ppm; }
void c_packet(const uint8_t *b, size_t n, const uint8_t *mac, size_t mn, uint64_t ts, uint8_t hw, uint64_t now)
{
    net_pkt k = { .data = b, .len = (uint32_t)n, .ts_ns = ts, .hw = hw };
    memcpy(k.src.mac, mac, mn < 6 ? mn : 6);
    on_packet(&k, now);
}
uint32_t c_queued(void) { return rx.q.head; }
void c_cycle(uint64_t now)   /* poll_main's, at a boundary */
{
    p.rt_off = (int64_t)now_real - (int64_t)rx_mono();
    apply_cfg();
    int64_t delay = output_cycle(now);
    publish(delay);
}
static uint64_t bits(double d) { uint64_t v; memcpy(&v, &d, 8); return v; }
void c_snap(uint64_t *o, size_t n)
{
    const rx_snap *s = &rx.snap;
    size_t k = 0;
    if (n < 100) return;
    memset(o, 0, n * 8);
    o[k++] = s->cfg_seq; o[k++] = s->committed; o[k++] = (uint64_t)s->delay; o[k++] = (uint64_t)s->ring_level; o[k++] = s->running;
    for (int i = 0; i < 6; i++) o[k++] = s->counters[i];
    o[k++] = s->missing_cycles; o[k++] = s->drop_stranger; o[k++] = s->drop_closed; o[k++] = s->drop_header; o[k++] = s->drop_short;
    o[k++] = s->packets; o[k++] = s->bytes; o[k++] = s->last_audio_ns; o[k++] = s->arrived_ns;
    o[k++] = s->have_lag; o[k++] = s->have_lag ? (uint64_t)(int64_t)s->lag_ns : 0; o[k++] = s->slips; o[k++] = s->cant_follow; o[k++] = s->ended;
    if (rx.ring.song) {
        o[k++] = s->arrived_to; o[k++] = s->song_base; o[k++] = (uint64_t)s->holes;
        for (int i = 0; i < s->holes; i++) o[k] = o[k] * 31 + s->hole[i].from * 7 + s->hole[i].to;
        k++;
    } else k += 4;
    for (int d = 0; d < RX_MAX_DACS; d++) {
        o[k++] = s->dac[d].running; o[k++] = s->dac[d].have_err; o[k++] = s->dac[d].have_err ? (uint64_t)(int64_t)s->dac[d].err_ns : 0;
        o[k++] = s->dac[d].slips; o[k++] = s->dac[d].underruns; o[k++] = s->dac[d].restarts; o[k++] = s->dac[d].drops; o[k++] = s->dac[d].repeats;
        o[k++] = bits(s->dac[d].drift_ppm); o[k++] = s->dac[d].sim_raw_ns; o[k++] = bits(s->dac[d].sim_pos);
    }
    const verify_t *v = &s->verify;
    o[k++] = v->synced; o[k++] = v->checked; o[k++] = v->mismatches; o[k++] = v->missing; o[k++] = v->have_first; o[k++] = v->have_first ? v->first.index : 0;
}
/* p50, p99, p99.9 and max of the arrivals, then of the writes */
void c_spacing(uint64_t *o, size_t n)
{
    static eta_histo_snap s;
    uint16_t v[8];
    if (n < 8) return;
    eta_histo_snapshot(&rx.arrival, &s);
    eta_histo_summary(&s, &v[0], &v[1], &v[2], &v[3]);
    eta_histo_snapshot(&rx.write, &s);
    eta_histo_summary(&s, &v[4], &v[5], &v[6], &v[7]);
    for (int i = 0; i < 8; i++) o[i] = v[i];
}

/* ---- updates ---- */

#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>
static bool deaf;   /* a command stuck in a card that doesn't answer: SIGKILL does nothing yet */
int kill(pid_t p, int sig) { return deaf && sig ? 0 : (int)syscall(SYS_kill, p, sig); }
void c_deaf(uint8_t on) { deaf = on; }
static const char *kept(int i, const uint8_t *s, size_t n)
{
    static char b[4][512];
    snprintf(b[i], sizeof b[i], "%.*s", (int)n, (const char *)s);
    return b[i];
}
uint8_t c_update_init(const uint8_t *system, size_t a, const uint8_t *key, size_t b, const uint8_t *path, size_t c, const uint8_t *command, size_t d)
{
    return update_init(kept(0, system, a), kept(1, key, b), kept(2, path, c), kept(3, command, d));
}
size_t c_update_says(uint8_t *o, size_t cap) { return (size_t)snprintf((char *)o, cap, "%s", update_says()); }
uint8_t c_update_busy(uint64_t now) { return update_busy(now); }
/* result, why, place; false: no answer */
uint8_t c_update_message(const uint8_t *who, size_t w, uint8_t playing, const uint8_t *b, size_t n, uint64_t now, uint32_t *o, size_t on)
{
    uint8_t is[2] = { 0 };
    uint32_t place = 0;
    if (w != ETA_DEVID_LEN || on < 3 || !update_message(who, playing, b, n, now, is, &place)) return 0;
    o[0] = is[0], o[1] = is[1], o[2] = place;
    return 1;
}
uint64_t c_free(void) { return ahead_free(); }
