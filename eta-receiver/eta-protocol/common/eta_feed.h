/* Crossfeed for headphones, BAE's: some of each side reaches the other ear, later and without its highs, as from loudspeakers. For the players' own outputs
 * (eta-player's windows/convert.h), and for senders (eta_shape). Plain C; needs libm. SPDX-License-Identifier: MIT */
#ifndef ETA_FEED_H
#define ETA_FEED_H
#include "eta_format.h"
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* db: how far below the direct sound; hz: where the highs end, us: how late; hz 0: neither, as a resistor between the two sides does it. Both parts together are
 * never louder than the song. */
typedef struct { double db, hz, us; } eta_feed;
enum { ETA_FEED_RING = 1024 };   /* 700 us at 768 kHz */
typedef struct {
    bool on;
    eta_feed feed;
    double fade, way[4], low[2], ring[2][ETA_FEED_RING];   /* 0 to 1: how much of it is heard. direct, across, the low-pass, the delay in frames: they glide */
    uint32_t place;
} eta_cross;

/* "off", or its db, hz and us. false: neither. */
static inline bool eta_feed_parse(const char *s, bool *on, eta_feed *f)
{
    *on = sscanf(s, "%lf %lf %lf", &f->db, &f->hz, &f->us) == 3 && f->db >= 0 && f->db <= 200 && f->hz >= 0 && f->hz <= 20000 && f->us >= 0 && f->us <= 700;
    return *on || !strcmp(s, "off");
}

/* Where its four numbers are heading. */
static inline void eta_cross_ways(const eta_cross *c, uint32_t rate, double to[4])
{
    double much = pow(10, -c->feed.db / 20);
    to[0] = 1 / (1 + much); to[1] = much / (1 + much);
    to[2] = c->feed.hz > 0 ? exp(-2 * 3.14159265358979323846 * c->feed.hz / rate) : 0;
    to[3] = c->feed.hz > 0 ? fmin(c->feed.us * 1e-6 * rate, ETA_FEED_RING - 2) : 0;
}
/* One frame, while it is on or fades out. */
static inline void eta_cross_frame(eta_cross *c, uint32_t rate, const double to[4], double s[2])
{
    double glide = 200.0 / rate, step = 50.0 / rate;   /* 5 ms, and 20 ms to fade in or out */
    if (c->fade == 0) { memcpy(c->way, to, sizeof c->way); memset(c->low, 0, sizeof c->low); memset(c->ring, 0, sizeof c->ring); }
    c->fade = c->on ? fmin(c->fade + step, 1) : fmax(c->fade - step, 0);
    if (c->on) for (int k = 0; k < 4; k++) c->way[k] += (to[k] - c->way[k]) * glide;
    c->place = (c->place + 1) % ETA_FEED_RING;
    for (int e = 0; e < 2; e++) {
        c->low[e] = (1 - c->way[2]) * s[e] + c->way[2] * c->low[e];
        if (fabs(c->low[e]) < 1e-15) c->low[e] = 0;   /* so that silence is silence again */
        c->ring[e][c->place] = c->low[e];
    }
    double at = c->place + ETA_FEED_RING - c->way[3], part = at - floor(at), other[2];
    uint32_t i = (uint32_t)at;
    for (int e = 0; e < 2; e++) other[e] = c->ring[e][i % ETA_FEED_RING] * (1 - part) + (part > 0 ? c->ring[e][(i + 1) % ETA_FEED_RING] * part : 0);
    double l = c->way[0] * s[0] + c->way[1] * other[1], r = c->way[0] * s[1] + c->way[1] * other[0];
    s[0] += c->fade * (l - s[0]); s[1] += c->fade * (r - s[1]);
}

/* What a sender does to the sound on its way to the wire's format: crossfeed, and dither. All zeros: nothing but eta_convert. */
enum { ETA_DITHER_AUTO, ETA_DITHER_ON, ETA_DITHER_OFF };
typedef struct {
    eta_cross cross;         /* on and feed: the user's */
    int dither;              /* AUTO: what crossfeed makes; ON: float sound too */
    eta_dither d;
    bool begun;              /* false: a stream begins, with crossfeed as it is set */
    uint32_t rate, still;
    uint8_t mark;            /* DoP: the last frame's marker, 0 for none, */
    uint32_t run;            /* and how many took turns */
} eta_shape;

/* The DoP marker of a frame of 24-bit sound, or 0. */
static inline uint8_t eta_shape_mark(const double v[2])
{
    int l = (int)floor(v[0] * 128) & 0xFF, r = (int)floor(v[1] * 128) & 0xFF;
    return l == r && (l == 0x05 || l == 0xFA) ? (uint8_t)l : 0;
}
static inline void eta_shape_frame(eta_phys p, const uint8_t *in, double v[2])
{
    for (int e = 0; e < 2; e++) {
        if (p == ETA_PHYS_F32) {
            float f;
            memcpy(&f, in + 4 * e, 4);
            v[e] = f == f ? f > 1 ? 1 : f < -1 ? -1 : f : 0;
            continue;
        }
        uint32_t b = p == ETA_PHYS_S16 ? 2 : p == ETA_PHYS_S24_3 ? 3 : 4, u = 0;
        for (uint32_t k = 0; k < b; k++) u |= (uint32_t)in[b * (uint32_t)e + k] << 8 * k;
        v[e] = (int32_t)(u << (p == ETA_PHYS_S24_4 ? 8 : 32 - 8 * b)) / 2147483648.0;
    }
}
/* As eta_convert. DSD and DoP pass as they are. */
static inline int eta_shape_run(eta_shape *s, eta_phys p, eta_format w, uint32_t rate, const uint8_t *in, uint8_t *out, uint32_t frames)
{
    if (!s) return eta_convert(p, w, in, out, frames);
    eta_cross *c = &s->cross;
    if (!s->begun || s->rate != rate) {
        s->begun = true; s->rate = rate; s->mark = 0; s->run = 0; s->still = 0; s->d.left = 0;
        c->fade = 0;
        if (c->on) { eta_cross_ways(c, rate, c->way); memset(c->low, 0, sizeof c->low); memset(c->ring, 0, sizeof c->ring); c->fade = 1; }
    }
    if (p == ETA_PHYS_DSD32 || (!c->on && c->fade == 0)) return eta_convert_dithered(s->dither == ETA_DITHER_ON ? &s->d : NULL, p, w, in, out, frames);
    uint32_t bi = p == ETA_PHYS_S16 ? 4 : p == ETA_PHYS_S24_3 ? 6 : 8, bo = eta_bytes_per_frame(w);
    double top = w == ETA_FMT_S16_LE ? 32768 : 8388608, to[4], v[2];
    eta_cross_ways(c, rate, to);
    for (uint32_t i = 0; i < frames;) {
        if (!c->on && c->fade == 0) return eta_convert_dithered(s->dither == ETA_DITHER_ON ? &s->d : NULL, p, w, in + (size_t)i * bi, out + (size_t)i * bo, frames - i);   /* it has faded out */
        float made[2 * 256];   /* whole 24-bit numbers, which a float holds exactly */
        uint32_t n = 0;
        for (; n < 256 && i < frames && (c->on || c->fade > 0); n++, i++) {
            eta_shape_frame(p, in + (size_t)i * bi, v);
            uint8_t m = p == ETA_PHYS_S16 ? 0 : eta_shape_mark(v);
            s->run = !m ? 0 : m == (uint8_t)~s->mark ? s->run + (s->run < 1000) : 1;
            s->mark = m;
            uint32_t run = s->run;
            for (uint32_t k = i + 1; m && run < 8 && k < frames; k++, run++) {   /* music has two such frames now and then, not eight */
                double x[2];
                eta_shape_frame(p, in + (size_t)k * bi, x);
                if (eta_shape_mark(x) != (uint8_t)~m) break;
                m = (uint8_t)~m;
            }
            bool dop = run >= 8;
            if (dop) c->fade = 0;
            else eta_cross_frame(c, rate, to, v);
            s->still = v[0] == 0 && v[1] == 0 ? s->still + (s->still < 1u << 30) : 0;
            for (int e = 0; e < 2; e++) made[2 * n + (uint32_t)e] = (float)(eta_round(!dop && s->dither != ETA_DITHER_OFF && s->still < ETA_DITHER_REST ? &s->d.dice : NULL, v[e] * top, top) / top);
        }
        int r = eta_convert(ETA_PHYS_F32, w, (const uint8_t *)made, out + (size_t)(i - n) * bo, n);
        if (r) return r;
    }
    return 0;
}
#endif
