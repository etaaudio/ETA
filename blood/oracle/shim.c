/* 2.8.1's own C behind plain functions, for the tests to call with the same inputs as the Blood code. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE   /* mkstemp */
#include "eta_ahead.h"
#include "eta_clock.h"
#include "eta_conf.h"
#include "eta_feed.h"
#include "eta_format.h"
#include "eta_histo.h"
#include "eta_proto.h"
#include "eta_sync.h"
#include "eta_testsignal.h"
#include "eta_timeline.h"
#include "eta_update.h"
#include "monocypher-ed25519.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* The packet's fields into out[5]; what eta_audio_hdr_read says. */
int c_audio_read(const uint8_t *b, size_t n, uint64_t *out, size_t outn)
{
    eta_audio_hdr h = { 0 };
    int r = eta_audio_hdr_read(b, n, &h);
    if (outn < 5) return -100;
    out[0] = h.generation; out[1] = h.frames; out[2] = h.seq; out[3] = h.flags; out[4] = h.pos;
    return r;
}

/* Where each tag's last value begins, 0 for none, and its length. */
int c_tlvs(const uint8_t *b, size_t n, uint32_t *at, size_t atn, uint8_t *len, size_t lenn)
{
    static eta_tlv_index t;
    if (atn < 256 || lenn < 256) return -100;
    int r = eta_tlv_index_build(b, n, &t);
    for (int i = 0; i < 256; i++) { at[i] = t.v[i] ? (uint32_t)(t.v[i] - b) : 0; len[i] = t.n[i]; }
    return r;
}

int c_join(const uint8_t *b, size_t n, uint8_t tag, uint8_t *out, size_t cap) { return eta_tlv_join(b, n, tag, out, cap); }
int c_add(uint8_t *b, size_t cap, uint8_t tag, const uint8_t *v, size_t n) { return eta_ctrl_add_tlv(b, cap, tag, v, (uint8_t)n); }
int c_begin(uint8_t *b, size_t cap, uint8_t type, uint16_t epoch) { return eta_ctrl_begin(b, cap, type, epoch); }

int c_utf8_len(const uint8_t *b, size_t n)
{
    unsigned char s[8] = { 0 };
    memcpy(s, b, n < 7 ? n : 7);
    return s[0] || n ? eta_utf8_len(s) : 0;
}

/* s: with its NUL */
uint32_t c_buffer_parse(const uint8_t *s, size_t n) { (void)n; return eta_buffer_parse((const char *)s); }
int c_block_parse(const uint8_t *s, size_t n) { (void)n; return eta_block_parse((const char *)s); }
uint32_t c_fill_ms(uint32_t v) { return eta_alsa_fill_ms(v); }
uint32_t c_fill_us(uint32_t v) { return eta_alsa_fill_us(v); }
int c_utf8_at(const uint8_t *b, size_t n, uint32_t at) { (void)n; return eta_utf8_len(b + at); }
uint64_t c_buffer_caps(const uint8_t *ms, size_t mn, const uint8_t *us, size_t un)
{
    uint32_t least, v = eta_buffer_caps(ms, (uint8_t)mn, us, (uint8_t)un, &least);
    return (uint64_t)v << 32 | least;
}

/* A timeline of n laps, the last at a rate that changes: host, sample, rem of each. */
void c_laps(uint64_t host, uint32_t ring, uint32_t rate, uint32_t numer, uint32_t denom, const int64_t *ppb, size_t n, uint64_t *out, size_t outn)
{
    eta_lap l;
    eta_lap_init(&l, host, ring, rate, (eta_timebase){ numer, denom });
    for (size_t i = 0; i < n && 3 * i + 2 < outn; i++) {
        eta_lap_next(&l, ppb[i]);
        out[3 * i] = l.host; out[3 * i + 1] = l.sample; out[3 * i + 2] = l.rem;
    }
}
int64_t c_target(uint64_t sample, uint64_t host, int64_t ppb, uint64_t now, uint32_t rate, uint32_t numer, uint32_t denom)
{
    eta_anchor_val v = { sample, host, ppb };
    eta_timebase tb = { numer, denom };
    return eta_target_pos(&v, now, rate, &tb);
}
uint32_t c_split(uint32_t due, uint32_t cap, uint32_t *out, size_t n) { return eta_split(due, (uint32_t)n, cap, out); }

static eta_sync s;
void c_sync_reset(uint32_t rate, uint32_t step, uint64_t tau_ns, uint32_t band_ns) { eta_sync_reset(&s, rate); s.step = step; s.tau_ns = tau_ns; s.band_ns = band_ns; }
void c_sync_sample(uint64_t pos, double played, uint64_t now) { eta_sync_sample(&s, pos, played, now); }
int c_sync_slip(int32_t target, int32_t latency) { return eta_sync_slip(&s, target, latency); }
int32_t c_sync_lag(int32_t latency) { return eta_sync_lag_ns(&s, latency); }
double c_sync_drift(void) { return s.drift; }
void c_sync_lost(void) { s.have = false; }
void c_sync_step(uint32_t step) { s.step = step; }

static eta_clock c;
void c_clock_init(uint32_t rate, int64_t ppb, double integral) { eta_clock_init(&c, rate, ppb, integral); }
int64_t c_clock_status(uint64_t sent, uint64_t played, uint8_t runs, uint64_t now) { return eta_clock_on_status(&c, sent, played, runs, now); }
uint64_t c_clock_sent(uint64_t sent, uint64_t last, uint64_t now, uint32_t cycle) { return eta_clock_sent(&c, sent, last, now, cycle); }
int64_t c_clock_tick(uint64_t now) { return eta_clock_tick(&c, now); }
void c_clock_underrun(void) { eta_clock_underrun(&c); }
void c_clock_target(uint32_t us) { eta_clock_set_target_us(&c, us); }
double c_clock_saved(void) { int64_t p; double i; eta_clock_save(&c, &p, &i); return i; }
int c_clock_flags(void) { return c.running | c.paused << 1 | c.frozen << 2; }

/* caps: format, rate, format, rate... */
static eta_caps caps_of(const uint32_t *v, size_t n)
{
    eta_caps c = { 0 };
    for (; c.n < n / 2 && c.n < ETA_CAPS_MAX; c.n++) c.e[c.n] = (eta_cap_entry){ (uint8_t)v[2 * c.n], v[2 * c.n + 1] };
    return c;
}
int c_choose(int p, uint32_t rate, const uint32_t *v, size_t n) { eta_caps c = caps_of(v, n); return eta_choose_wire((eta_phys)p, rate, &c); }
/* way << 40 | phys << 32 | rate, or 0 */
uint64_t c_dsd_way(int asked, uint32_t word_rate, const uint32_t *v, size_t n)
{
    eta_caps c = caps_of(v, n);
    eta_phys p = 0;
    uint32_t rate = 0;
    int w = eta_dsd_way(asked, word_rate, &c, &p, &rate);
    return w ? (uint64_t)w << 40 | (uint64_t)p << 32 | rate : 0;
}
int c_convert(int p, int w, const uint8_t *in, size_t n, uint8_t *out, size_t outn, uint32_t frames) { (void)n; (void)outn; return eta_convert((eta_phys)p, (eta_format)w, in, out, frames); }

static eta_dither dither;
void c_dither_reset(void) { memset(&dither, 0, sizeof dither); }
int c_dithered(int p, int w, const uint8_t *in, size_t n, uint8_t *out, size_t outn, uint32_t frames) { (void)n; (void)outn; return eta_convert_dithered(&dither, (eta_phys)p, (eta_format)w, in, out, frames); }

static eta_shape shape;
void c_shape_reset(void) { memset(&shape, 0, sizeof shape); }
void c_shape_restart(void) { shape.begun = false; }
void c_shape_set(uint8_t on, double db, double hz, double us, int d)
{
    shape.cross.on = on;
    if (on) shape.cross.feed = (eta_feed){ db, hz, us };
    shape.dither = d;
}
int c_shape_run(int p, int w, uint32_t rate, const uint8_t *in, size_t n, uint8_t *out, size_t outn, uint32_t frames) { (void)n; (void)outn; return eta_shape_run(&shape, (eta_phys)p, (eta_format)w, rate, in, out, frames); }
double c_shape_fade(void) { return shape.cross.fade; }
/* 0: neither, 1: off, 2: on */
int c_feed_parse(const uint8_t *s, size_t n, double *v, size_t vn)
{
    bool on;
    eta_feed f = { 0 };
    (void)n;
    int ok = eta_feed_parse((const char *)s, &on, &f);
    if (vn >= 3) { v[0] = f.db; v[1] = f.hz; v[2] = f.us; }
    return ok + (ok && on);
}

int c_ts_fill(uint64_t seed, uint64_t start, uint8_t bits, int f, uint64_t pos, uint8_t *b, size_t n, uint32_t frames) { (void)n; return eta_ts_fill(&(eta_ts){ seed, start, bits }, (eta_format)f, pos, frames, b); }
static eta_ts_sync_state ts;
void c_ts_reset(void) { memset(&ts, 0, sizeof ts); }
int64_t c_ts_sync(int f, const uint8_t *b, size_t n, uint32_t frames, uint64_t *out, size_t outn)
{
    eta_ts t = { 0 };
    (void)n;
    int64_t r = eta_ts_sync(&ts, (eta_format)f, b, frames, &t);
    if (outn >= 3) { out[0] = t.seed; out[1] = t.start; out[2] = t.bits; }
    return r;
}
/* first: index, channel, expected | got << 32 */
uint32_t c_ts_check(uint64_t seed, uint64_t start, uint8_t bits, int f, uint64_t index, const uint8_t *b, size_t n, uint32_t frames, uint64_t *first, size_t fn)
{
    eta_mismatch m = { 0 };
    (void)n;
    uint32_t bad = eta_ts_check(&(eta_ts){ seed, start, bits }, (eta_format)f, index, b, frames, &m);
    if (fn >= 3) { first[0] = m.index; first[1] = m.channel; first[2] = eta_get32(m.expected) | (uint64_t)eta_get32(m.got) << 32; }
    return bad;
}

static eta_ahead a;
void c_ahead_reset(void) { eta_ahead_reset(&a); }
int c_ahead_add(uint64_t from, uint64_t to) { return eta_ahead_add(&a, from, to); }
void c_ahead_pass(uint64_t to) { eta_ahead_pass(&a, to); }
int c_ahead_nack(uint8_t *b, size_t cap) { return eta_ahead_nack(&a, b, cap); }
/* base, hi, arrived_to, how many holes, then each one's ends */
void c_ahead_state(uint64_t *out, size_t n)
{
    if (n < 4 + 2 * (size_t)a.n) return;
    out[0] = a.base; out[1] = a.hi; out[2] = eta_ahead_arrived_to(&a); out[3] = (uint64_t)a.n;
    for (int i = 0; i < a.n; i++) { out[4 + 2 * i] = a.hole[i].from; out[5 + 2 * i] = a.hole[i].to; }
}
static eta_ahead_tx tx;
void c_tx_reset(uint64_t grant, uint64_t window, uint64_t now) { eta_ahead_tx_reset(&tx, grant, window, now); }
void c_tx_end(uint64_t end) { tx.end = end; }
void c_tx_status(uint64_t played, uint64_t arrived, uint64_t now) { eta_ahead_tx_status(&tx, played, arrived, now); }
void c_tx_nack(const uint8_t *v, size_t n, uint64_t now) { eta_ahead_tx_nack(&tx, v, (int)n, now); }
uint32_t c_tx_next(uint32_t most, uint64_t now, uint64_t *out, size_t n) { return n ? eta_ahead_tx_next(&tx, most, now, out) : 0; }

static eta_histo h;
void c_histo_add(uint32_t us) { eta_histo_add(&h, us); }
void c_histo_reset(void) { eta_histo_reset(&h); }
/* p50 | p99 << 16 | p999 << 32 | max << 48 */
uint64_t c_histo_summary(void)
{
    static eta_histo_snap s;
    uint16_t v[4];
    eta_histo_snapshot(&h, &s);
    eta_histo_summary(&s, &v[0], &v[1], &v[2], &v[3]);
    return v[0] | (uint64_t)v[1] << 16 | (uint64_t)v[2] << 32 | (uint64_t)v[3] << 48;
}

/* Loads `text` as a file with the keys a, b, c and name; their values into out, 128 bytes each. */
int c_conf(const uint8_t *text, size_t n, uint8_t *out, size_t outn)
{
    char path[] = "/tmp/eta-oracle-XXXXXX";
    eta_conf_kv kv[] = { { "a", "", "one" }, { "b", "", NULL }, { "c", "", "three" }, { "name", "", "box" } };
    int fd = mkstemp(path);
    if (fd < 0 || outn < 4 * 128) return -100;
    if (write(fd, text, n) != (ssize_t)n) return -100;
    close(fd);
    int r = eta_conf_load(path, kv, 4);
    unlink(path);
    for (int i = 0; i < 4; i++) memcpy(out + 128 * i, kv[i].value, 128);
    return r;
}

/* a, b: with their NUL. 2: one of them isn't a version */
int c_version(const uint8_t *a_, size_t an, const uint8_t *b, size_t bn)
{
    int o;
    (void)an; (void)bn;
    return eta_version_compare((const char *)a_, (const char *)b, &o) ? 2 : o;
}
int c_system(const uint8_t *v, size_t n) { char s_[ETA_UPD_NAME], ver[ETA_UPD_VER]; return eta_system_parse(v, n, s_, ver); }
/* keys: 32 bytes each. u: what was read, as eta_update_write would write it */
int c_update(const uint8_t *b, size_t n, const uint8_t *keys, size_t kn, uint8_t *u, size_t un)
{
    eta_update x;
    int r = eta_update_verify(b, n, (const uint8_t (*)[ETA_UPD_KEY])keys, kn / 32, &x);
    if (!r && un == ETA_UPD_HDR) eta_update_write(u, &x);
    return r;
}
int c_ed25519(const uint8_t *key, size_t kn, const uint8_t *m, size_t mn, const uint8_t *sig, size_t sn) { return kn == 32 && sn == 64 ? crypto_ed25519_check(sig, key, m, mn) : -100; }
void c_ed25519_sign(const uint8_t *seed, size_t sn, const uint8_t *m, size_t mn, uint8_t *key, size_t kn, uint8_t *sig, size_t gn)
{
    uint8_t sec[64], pub[32], copy[32];
    if (sn != 32 || kn != 32 || gn != 64) return;
    memcpy(copy, seed, 32);
    crypto_ed25519_key_pair(sec, pub, copy);
    crypto_ed25519_sign(sig, sec, m, mn);
    memcpy(key, pub, 32);
}

/* The names with their NUL. board "": the system has none. -100: not a header. */
int c_allowed(const uint8_t *b, size_t n, const uint8_t *sys, size_t sn, const uint8_t *board, size_t bn, const uint8_t *running, size_t rn, uint32_t max)
{
    eta_update u;
    (void)sn; (void)rn;
    if (eta_update_parse(b, n, &u)) return -100;
    return eta_update_allowed(&u, (const char *)sys, bn > 1 ? (const char *)board : NULL, (const char *)running, max);
}
int c_data(const uint8_t *b, size_t n, const uint8_t *data, size_t dn)
{
    eta_update u;
    if (eta_update_parse(b, n, &u)) return -100;
    return eta_update_data(&u, data, dn);
}
