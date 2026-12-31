/* Lossy songs (MP3, AAC, WMA) at a multiple of their sample rate, four times if the DAC takes it: a low-pass (windowed sinc, 120 dB) that is the same forwards and backwards,
 * so its phase is linear, and dither to 24 bits. Lossless songs never come here. eta-send's player.c and etad's source_test.c use it. ETA Player has the same filter for a
 * computer's own outputs (windows/convert.h). Header only; tests/test_up.c. SPDX-License-Identifier: MIT */
#ifndef ETA_UP_H
#define ETA_UP_H
#include "eta_format.h"
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

enum { ETA_UP_PIECE = 512, ETA_UP_BPF = 6 };   /* frames made at a time; both sides: 24 bits in 3 bytes, two channels */

/* ETA Player on Windows gives eta-send a lossy song as a WAV with this empty chunk behind the sound. */
static inline bool eta_up_marked(const uint8_t *wav, size_t size) { return size > 52 && !memcmp(wav, "RIFF", 4) && !memcmp(wav + size - 8, "lssy\0\0\0", 8); }

/* The rate for a lossy song of this one: the highest multiple up to four times that the DAC takes, else its own. */
static inline uint32_t eta_up_rate(uint32_t rate, const eta_caps *caps)
{
    for (uint32_t t = 4; t > 1 && caps->n; t--) if (eta_choose_wire(ETA_PHYS_S24_3, rate * t, caps)) return rate * t;
    return rate;
}

typedef struct {
    uint32_t times, taps, phase, have;
    uint32_t none;    /* frames of silence put behind the end */
    uint32_t still;   /* frames of silence made in a row */
    bool dither;
    uint64_t dice;
    double *h, *x;    /* h: `taps` for each place between two frames; x: the song's last frames, in pairs. The one due is in the middle */
} eta_up;
typedef uint32_t eta_up_source(void *with, uint8_t *out, uint32_t frames);   /* the song's next frames; fewer: its end */

static inline double eta_up_i0(double x) { double s = 1, t = 1; for (int k = 1; t > s * 1e-17; k++) { t *= x / (2 * k) * (x / (2 * k)); s += t; } return s; }
static inline void eta_up_close(eta_up *u) { free(u->h); free(u->x); memset(u, 0, sizeof *u); }
static inline void eta_up_start(eta_up *u)   /* a song from its beginning, with silence before it */
{
    u->have = u->taps / 2;
    u->phase = u->none = 0;
    memset(u->x, 0, 2 * (size_t)u->have * sizeof *u->x);
}
static inline bool eta_up_open(eta_up *u, uint32_t times, bool dither)   /* false: not enough memory */
{
    const double PI = 3.14159265358979323846, BETA = 0.1102 * (120 - 8.7), half = 0.5, wide = 0.093 * half;   /* in parts of the song's rate: flat to 20 kHz at 44.1 */
    if (u->times == times) { u->dither = dither; eta_up_start(u); return true; }
    eta_up_close(u);
    u->taps = 2 * (uint32_t)ceil((120 - 8) / (2.285 * 2 * PI * wide) / 2);
    u->h = malloc((size_t)times * u->taps * sizeof *u->h);
    u->x = malloc(2 * ((size_t)u->taps + ETA_UP_PIECE + 4) * sizeof *u->x);
    if (!u->h || !u->x) { eta_up_close(u); return false; }
    u->times = times; u->dither = dither; u->dice = 0x9E3779B97F4A7C15u;
    for (uint32_t j = 0; j < times; j++) {
        double *h = u->h + (size_t)j * u->taps, sum = 0;
        for (uint32_t k = 0; k < u->taps; k++) {
            double t = (double)k - u->taps / 2.0 - (double)j / times, w = 2 * t / u->taps, s = 2 * (half - wide / 2) * t;
            h[k] = w * w >= 1 ? 0 : (fabs(s) < 1e-12 ? 1 : sin(PI * s) / (PI * s)) * eta_up_i0(BETA * sqrt(1 - w * w));
            sum += h[k];
        }
        for (uint32_t k = 0; k < u->taps; k++) h[k] /= sum;
    }
    eta_up_start(u);
    return true;
}
static inline uint32_t eta_up_take(eta_up *u, eta_up_source *more, void *with, uint32_t want)   /* the song's next frames into x */
{
    uint8_t b[ETA_UP_PIECE * ETA_UP_BPF];
    uint32_t got = 0, k, n;
    do {
        k = want - got < ETA_UP_PIECE ? want - got : ETA_UP_PIECE;
        n = k ? more(with, b, k) : 0;
        for (uint32_t i = 0; i < 2 * n; i++) u->x[2 * (size_t)u->have + i] = (int32_t)((uint32_t)b[3 * i] << 8 | (uint32_t)b[3 * i + 1] << 16 | (uint32_t)b[3 * i + 2] << 24) / 2147483648.0;
        u->have += n;
        got += n;
    } while (n == k && got < want);
    return got;
}
/* A place in the middle, `frame` in the new rate. eta_up_from: the song's frame to go to first; then eta_up_at reads on from there. */
static inline uint64_t eta_up_from(const eta_up *u, uint64_t frame) { uint64_t f = frame / u->times; return f > u->taps / 2 ? f - u->taps / 2 : 0; }
static inline void eta_up_at(eta_up *u, uint64_t frame, eta_up_source *more, void *with)
{
    uint32_t before = (uint32_t)(frame / u->times - eta_up_from(u, frame));
    eta_up_start(u);
    u->have -= before;
    eta_up_take(u, more, with, before);
    u->phase = (uint32_t)(frame % u->times);
}
/* So many frames of the songs read are still in here. */
static inline uint32_t eta_up_rest(const eta_up *u)   /* 0 also after a seek behind the end: a file that was cut off has less than it says */
{
    int64_t n = ((int64_t)u->have - u->none - u->taps / 2) * u->times - u->phase;
    return n > 0 ? (uint32_t)n : 0;
}
/* Up to n frames. Fewer: the song has ended, and its last 2 ms are still here, for what comes next has to be known for them. Then either the next song goes on with
 * `more` (without a gap, as if it were one), or `last` brings them out, with silence behind. */
static inline uint32_t eta_up_read(eta_up *u, eta_up_source *more, void *with, uint8_t *out, uint32_t n, bool last)
{
    uint32_t done = 0;
    while (done < n) {
        uint32_t m = n - done < ETA_UP_PIECE ? n - done : ETA_UP_PIECE, end = (u->phase + m - 1) / u->times + u->taps, at = 0;
        if (end > u->have && !u->none) eta_up_take(u, more, with, end - u->have);
        if (end > u->have && last) {
            uint32_t k = end - u->have;
            memset(u->x + 2 * (size_t)u->have, 0, 2 * (size_t)k * sizeof *u->x);
            u->have = end;
            u->none += k;
        }
        uint32_t can = u->have < u->taps ? 0 : (u->have - u->taps + 1) * u->times - u->phase;
        if (u->none) can = eta_up_rest(u);   /* no more than the song has */
        if (m > can) m = can;
        if (!m) break;
        for (uint32_t i = 0; i < m; i++) {
            const double *h = u->h + (size_t)u->phase * u->taps, *x = u->x + 2 * (size_t)at;
            double s[2] = { 0, 0 };
            for (uint32_t k = 0; k < u->taps; k++) { s[0] += h[k] * x[2 * k]; s[1] += h[k] * x[2 * k + 1]; }
            u->still = s[0] == 0 && s[1] == 0 ? u->still + (u->still < 1u << 30) : 0;
            for (int e = 0; e < 2; e++) {
                int32_t y = (int32_t)eta_round(u->dither && u->still < ETA_DITHER_REST ? &u->dice : NULL, s[e] * 8388608, 8388608);
                *out++ = (uint8_t)y; *out++ = (uint8_t)((uint32_t)y >> 8); *out++ = (uint8_t)((uint32_t)y >> 16);
            }
            if (++u->phase == u->times) { u->phase = 0; at++; }
        }
        u->have -= at;
        memmove(u->x, u->x + 2 * (size_t)at, 2 * (size_t)u->have * sizeof *u->x);
        done += m;
    }
    return done;
}
#endif
