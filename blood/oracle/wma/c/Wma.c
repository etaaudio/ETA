/* Standard Windows Media Audio (versions 1 and 2). SPDX-License-Identifier: MIT
 *
 * A packet holds frames of up to 2048 samples, a frame blocks of 128 and more. A block is a spectrum: its loudness band by band, then its coefficients as runs of
 * zeros and a level; at low bitrates what was left out above some frequency is noise as loud as it was. Every size in a file is checked: files come from anywhere.
 * Written from what is known of the format; its tables were measured (WmaTables.c). Pro, Lossless, Voice, protected files and loudness sent as a curve are refused. */
#include "Wma.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t bits; int16_t run, level; } code;   /* level 0: one of these two, by run's place */
enum { END = -1, ESCAPE = -2 };
#include "WmaTables.c"
#define MANY(a) (int)(sizeof(a) / sizeof *(a))

enum { MOST = 2048, NOISE = 8192, BANDS = 25, SMALLEST = 7, CARRY = 1 << 16 };
static const double PI = 3.14159265358979323846;

/* Our own, so that every computer makes the same numbers to the last bit: the systems' own differ there, and so does a multiply joined with an add. */
#ifdef __clang__
#pragma STDC FP_CONTRACT OFF
#elif defined __GNUC__
#pragma GCC optimize("fp-contract=off")
#endif
static double sine(double x)   /* 0 to pi */
{
    if (x > PI / 2) x = PI - x;
    double s = x, t = x;
    for (int k = 2; k < 24; k += 2) { t = -t * x * x / (k * (k + 1)); s += t; }
    return s;
}
static double cosine(double x) { return x > PI / 2 ? -sine(x - PI / 2) : sine(PI / 2 - x); }
static double ten_to(double x)
{
    double v = x * 3.32192809488736234787, n = floor(v), y = (v - n) * 0.69314718055994530942, s = 1, t = 1;
    for (int k = 1; k < 22; k++) { t = t * y / k; s += t; }
    return ldexp(s, (int)n);
}

/* ---- bits ---- */

typedef struct { const uint8_t *p; size_t at, end; } bits;   /* in bits. Past the end come zeros, and `at` says so */
static uint32_t peek(const bits *b)   /* the next 32 */
{
    uint64_t v = 0;
    size_t i = b->at >> 3, n = (b->end + 7) >> 3;
    for (int k = 0; k < 5; k++) v = v << 8 | (i + (size_t)k < n ? b->p[i + (size_t)k] : 0);
    return (uint32_t)(v >> (8 - (b->at & 7)));
}
static uint32_t get(bits *b, int n) { uint32_t v = n ? peek(b) >> (32 - n) : 0; b->at += (size_t)n; return v; }

typedef struct { const code *c; int n; uint32_t *first; uint16_t from[1025]; } book;   /* first: each code's bits at the top of 32. from: where the search starts, by the first ten */
static bool book_make(book *b, const code *c, int n)
{
    uint64_t at = 0;
    b->c = c; b->n = n;
    if (!(b->first = malloc((size_t)n * sizeof *b->first))) return false;
    for (int i = 0; i < n; i++) { b->first[i] = (uint32_t)at; at += (uint64_t)1 << (32 - c[i].bits); }
    for (int k = 0, i = 0; k <= 1024; k++) { while (i + 1 < n && b->first[i + 1] <= (uint64_t)k << 22) i++; b->from[k] = (uint16_t)i; }
    return true;
}
static const code *next(bits *b, const book *k)
{
    uint32_t v = peek(b);
    int lo = k->from[v >> 22], hi = k->from[(v >> 22) + 1];
    while (lo < hi) { int m = (lo + hi + 1) / 2; if (k->first[m] <= v) lo = m; else hi = m - 1; }
    b->at += k->c[lo].bits;
    return &k->c[lo];
}

/* ---- the decoder ---- */

typedef struct { int len, end, high, nbands, nhigh; uint16_t band[BANDS], highs[BANDS]; float *window, *turn, *spin; } size_;   /* end: coefficients are below it. high: noise bands begin there */
struct wma_core {
    int version, ch, align, long_bits, nsizes, offset_bits, start;
    bool loud_codes, reservoir, variable, noisy;
    size_ size[5];
    book coef[2], loud, gain;
    float noise_gain, noise[NOISE];
    int noise_at;
    bool fresh;                         /* the three sizes come again */
    int before, now, after;             /* sizes of blocks, 0: a whole frame */
    float shape[2][MOST], peak[2];      /* the loudness, as it was last sent, and its largest */
    int shape_size[2];
    float coefs[2][MOST], over[2][2 * MOST], block[2 * MOST], re[MOST], im[MOST];
    int level[2][MOST];
    uint8_t carry[CARRY];               /* the start of a frame that goes on in the next packet */
    size_t ncarry, carry_at;            /* bits; ncarry 0: none */
    float *out;
};

static const uint16_t CRITICAL[BANDS] = { 100, 200, 300, 400, 510, 630, 770, 920, 1080, 1270, 1480, 1720, 2000, 2320, 2700, 3150, 3700, 4400, 5300, 6400, 7700, 9500, 12000, 15500, 24500 };   /* Hz, Zwicker's */
/* Blocks of 128, 256 and 512 have bands of their own, measured as the codes were. */
static const uint8_t SHORT_44[3][18] = { { 4, 4, 4, 4, 4, 8, 8, 8, 12, 16, 20, 36 }, { 4, 8, 4, 8, 8, 4, 8, 8, 12, 12, 12, 24, 28, 40, 76 }, { 4, 8, 8, 4, 12, 12, 8, 8, 24, 16, 20, 24, 32, 40, 60, 80, 152 } };
static const uint8_t SHORT_32[3][18] = { { 4, 4, 8, 4, 4, 12, 16, 24, 20, 28, 4 }, { 4, 8, 4, 4, 8, 8, 16, 20, 12, 20, 20, 28, 40, 56, 8 }, { 8, 4, 8, 8, 12, 16, 20, 24, 40, 32, 32, 44, 56, 80, 112, 16 } };
static const uint8_t SHORT_22[3][25] = { { 4, 8, 4, 8, 8, 12, 20, 24, 24, 16 }, { 4, 8, 8, 4, 12, 12, 16, 24, 16, 20, 24, 32, 40, 36 }, { 4, 4, 4, 8, 4, 4, 8, 8, 8, 8, 8, 12, 12, 16, 16, 24, 24, 32, 44, 48, 60, 84, 72 } };

static void bands_of(size_ *s, int version, int rate, int long_len, int k, double high_hz)
{
    int len = s->len, at = 0, small = len == 128 ? 0 : len == 256 ? 1 : len == 512 ? 2 : -1;
    const uint8_t *own = version == 1 || small < 0 ? NULL : rate >= 44100 ? SHORT_44[small] : rate >= 32000 ? SHORT_32[small] : rate >= 22050 ? SHORT_22[small] : NULL;
    if (own) while (at < len) { s->band[s->nbands] = own[s->nbands]; at += own[s->nbands++]; }
    else for (int i = 0; i < BANDS && at < len; i++) {
        int to = version == 1 ? (len * 2 * CRITICAL[i] + (rate >> 1)) / rate : (len * 2 * CRITICAL[i] + (rate << 1)) / (4 * rate) * 4;
        if (to > len) to = len;
        if (version == 1 || to > at) s->band[s->nbands++] = (uint16_t)(to - at);
        at = to;
    }
    s->end = (long_len - long_len * 9 / 100) >> k;
    s->high = (int)(len * 2 * high_hz / rate + 0.5);
    at = 0;
    for (int i = 0; i < s->nbands; i++) {
        int from = at > s->high ? at : s->high, to = at += s->band[i];
        if (to > s->end) to = s->end;
        if (to > from) s->highs[s->nhigh++] = (uint16_t)(to - from);
    }
}

/* From which frequency on there is noise in place of coefficients; 0: nowhere. By sample rate and bits per sample. */
static double noise_from(int version, int rate, double b, double b1)
{
    int r = rate;
    if (version == 2) r = r >= 44100 ? 44100 : r >= 22050 ? 22050 : r >= 16000 ? 16000 : r >= 11025 ? 11025 : r >= 8000 ? 8000 : r;
    double h = rate * 0.5;
    if (r == 44100) return b1 >= 0.61 ? 0 : h * 0.4;
    if (r == 22050) return b1 >= 1.16 ? 0 : b1 >= 0.72 ? h * 0.7 : h * 0.6;
    if (r == 16000) return b > 0.5 ? h * 0.5 : h * 0.3;
    if (r == 11025) return h * 0.7;
    if (r == 8000) return b <= 0.625 ? h * 0.5 : b > 0.75 ? 0 : h * 0.65;
    return b >= 0.8 ? h * 0.75 : b >= 0.6 ? h * 0.6 : h * 0.5;
}

void wma_core_close(wma_core *c)
{
    if (!c) return;
    for (int i = 0; i < c->nsizes; i++) { free(c->size[i].window); free(c->size[i].turn); free(c->size[i].spin); }
    free(c->coef[0].first); free(c->coef[1].first); free(c->loud.first); free(c->gain.first); free(c->out); free(c);
}
void wma_core_reset(wma_core *c) { c->fresh = true; c->ncarry = 0; memset(c->over, 0, sizeof c->over); }

wma_core *wma_core_open(int version, int rate, int ch, int bitrate, int align, int flags)
{
    static const struct { const code *c; int n; } COEF[] = { { COEF0, MANY(COEF0) }, { COEF1, MANY(COEF1) }, { COEF2, MANY(COEF2) }, { COEF3, MANY(COEF3) }, { COEF4, MANY(COEF4) }, { COEF5, MANY(COEF5) } };
    if ((version != 1 && version != 2) || rate < 8000 || rate > 48000 || (ch != 1 && ch != 2) || bitrate <= 0 || align <= 0 || align > CARRY / 2) return NULL;
    wma_core *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->version = version; c->ch = ch; c->align = align;
    c->long_bits = rate <= 16000 ? 9 : rate <= 22050 || (rate <= 32000 && version == 1) ? 10 : 11;
    c->loud_codes = flags & 1; c->reservoir = flags & 2; c->variable = flags & 4;
    if (version == 2 && flags == 13) c->variable = false;   /* files that say so have whole frames all the same */
    int len = 1 << c->long_bits, n = 0;
    if (c->variable) { n = (flags >> 3 & 3) + 1 + (bitrate / ch >= 32000 ? 2 : 0); if (n > c->long_bits - SMALLEST) n = c->long_bits - SMALLEST; }
    double b = (double)((float)bitrate / (float)(ch * rate)), b1 = ch == 2 ? b * 1.6 : b, h = noise_from(version, rate, b, b1);
    c->noisy = h > 0;
    if (!c->noisy) h = rate * 0.5;
    for (int v = (int)(b * len / 8 + 0.5); v > 1; v >>= 1) c->offset_bits++;
    c->offset_bits += 2;
    c->start = version == 1 ? 3 : 0;
    bool ok = true;
    for (int k = 0; k <= n; k++) {
        size_ *s = &c->size[c->nsizes++];
        s->len = len >> k;
        bands_of(s, version, rate, len, k, h);
        s->window = malloc((size_t)s->len * sizeof(float)); s->turn = malloc((size_t)s->len * sizeof(float));
        s->spin = malloc((size_t)s->len * sizeof(float));
        if (!s->window || !s->turn || !s->spin) { ok = false; break; }
        for (int i = 0; i < s->len; i++) s->window[i] = (float)sine(PI * (i + 0.5) / (2 * s->len));
        for (int i = 0; i < s->len / 2; i++) { double a = PI * (8 * i + 1) / (8 * s->len); s->turn[2 * i] = (float)cosine(a); s->turn[2 * i + 1] = (float)sine(a); a = PI * i / (s->len / 2); s->spin[2 * i] = (float)cosine(a); s->spin[2 * i + 1] = (float)-sine(a); }
    }
    int t = rate < 32000 ? 2 : b1 < 0.72 ? 0 : b1 < 1.16 ? 1 : 2;
    for (int i = 0; i < 2; i++) ok = ok && book_make(&c->coef[i], COEF[2 * t + i].c, COEF[2 * t + i].n);
    ok = ok && book_make(&c->loud, LOUD, MANY(LOUD)) && book_make(&c->gain, GAIN, MANY(GAIN)) && (c->out = malloc((size_t)17 * MOST * 2 * sizeof(float)));
    if (!ok) { wma_core_close(c); return NULL; }
    c->noise_gain = c->loud_codes ? 0.02f : 0.04f;
    uint32_t seed = 1;
    for (int i = 0; i < NOISE; i++) { seed = seed * 314159u + 1; c->noise[i] = (float)((double)(int32_t)seed / 2147483648.0 * sqrt(3) * c->noise_gain); }
    wma_core_reset(c);
    return c;
}

/* n numbers in x to 2n samples in c->block: the sum of x[k] cosine(pi/n (i + 1/2 + n/2)(k + 1/2)), by an FFT of n/2 */
static void turn_back(wma_core *c, const size_ *s, const float *x)
{
    int n = s->len, h = n / 2;
    float *re = c->re, *im = c->im, *o = c->block;
    for (int i = 0, j = 0; i < h; i++) {   /* in the FFT's own order */
        float a = x[2 * i], b = x[n - 1 - 2 * i], cs = s->turn[2 * i], sn = s->turn[2 * i + 1];
        re[j] = a * cs + b * sn; im[j] = b * cs - a * sn;
        int bit = h >> 1;
        for (; bit && j & bit; bit >>= 1) j ^= bit;
        j |= bit;
    }
    for (int m = 1; m < h; m *= 2)
        for (int k = 0; k < m; k++) {
            float cs = s->spin[2 * (k * (h / m))], sn = s->spin[2 * (k * (h / m)) + 1];
            for (int i = k; i < h; i += 2 * m) {
                float tr = re[i + m] * cs - im[i + m] * sn, ti = re[i + m] * sn + im[i + m] * cs;
                re[i + m] = re[i] - tr; im[i + m] = im[i] - ti; re[i] += tr; im[i] += ti;
            }
        }
    /* a DCT-IV now; unfolded: its second half, that backwards and below 0, its first half backwards and below 0 */
    float *d = c->block + n / 2;   /* room for n in the middle */
    for (int i = 0; i < h; i++) {
        float cs = s->turn[2 * i], sn = s->turn[2 * i + 1], a = re[i] * cs + im[i] * sn, b = im[i] * cs - re[i] * sn;
        d[2 * i] = a; d[n - 1 - 2 * i] = -b;
    }
    float *t = c->re;
    memcpy(t, d, (size_t)n * sizeof *t);
    for (int i = 0; i < h; i++) { o[i] = t[h + i]; o[n - 1 - i] = -t[h + i]; o[n + i] = -t[h - 1 - i]; o[2 * n - 1 - i] = -t[h - 1 - i]; }
}

static bool shape_read(wma_core *c, bits *b, const size_ *s, int ch)
{
    float *o = c->shape[ch], peak = 0;
    int last = 36, i = 0;
    if (!c->loud_codes) return false;
    if (c->version == 1) last = (int)get(b, 5) + 10;
    for (int at = 0; i < s->nbands; i++) {
        if (i || c->version == 2) last += next(b, &c->loud)->level;
        if (last < -60 || last > 95) return false;
        float v = (float)ten_to(last / 16.0);
        if (v > peak) peak = v;
        for (int k = 0; k < s->band[i]; k++) o[at++] = v;
    }
    c->peak[ch] = peak;
    c->shape_size[ch] = c->now;
    return true;
}

static float noise(wma_core *c) { float v = c->noise[c->noise_at]; c->noise_at = (c->noise_at + 1) & (NOISE - 1); return v; }

/* One block, `at` samples into the frame. */
static bool block(wma_core *c, bits *b, int at)
{
    const size_ *s = &c->size[c->now];
    int long_len = 1 << c->long_bits, n = s->len, total = 1, high_gain[2][BANDS], left[2], more;
    bool coded[2] = { false, false }, both = c->ch == 2 && get(b, 1), high_coded[2][BANDS] = { { false } };
    for (int ch = 0; ch < c->ch; ch++) coded[ch] = get(b, 1);
    if (coded[0] || coded[1]) {
        do { if (b->at > b->end) return false; total += more = (int)get(b, 7); } while (more == 127);
        for (int ch = 0; ch < c->ch; ch++) left[ch] = s->end - 2 * c->start;   /* version 1: FFmpeg's encoder sends up to three more, which Windows doesn't play */
        if (c->noisy) {
            for (int ch = 0; ch < c->ch; ch++) if (coded[ch]) for (int i = 0; i < s->nhigh; i++) if ((high_coded[ch][i] = get(b, 1))) left[ch] -= s->highs[i];
            for (int ch = 0; ch < c->ch; ch++) if (coded[ch]) {
                bool any = false;
                for (int i = 0, v = 0; i < s->nhigh; i++) if (high_coded[ch][i]) { v = any ? v + next(b, &c->gain)->level : (int)get(b, 7) - 19; high_gain[ch][i] = v; any = true; }
            }
        }
        if (n == long_len || get(b, 1)) for (int ch = 0; ch < c->ch; ch++) if (coded[ch] && !shape_read(c, b, s, ch)) return false;
        for (int ch = 0; ch < c->ch; ch++) {
            if (coded[ch]) {
                const book *k = &c->coef[ch == 1 && both];
                int *o = c->level[ch], i = 0, wide = total < 15 ? 13 : total < 32 ? 12 : total < 40 ? 11 : total < 45 ? 10 : 9;
                memset(o, 0, (size_t)n * sizeof *o);
                while (i < left[ch]) {
                    const code *x = next(b, k);
                    int v = x->level;
                    if (v == END) break;
                    if (v == ESCAPE) { v = (int)get(b, wide); i += (int)get(b, c->long_bits); } else i += x->run;
                    bool up = get(b, 1);
                    if (b->at > b->end + 64) return false;
                    if (i >= left[ch]) { if (c->version == 1) break; return false; }
                    o[i++] = up ? v : -v;
                }
            }
            if (c->version == 1 && c->ch == 2) b->at = (b->at + 7) & ~(size_t)7;
        }
    }
    if (b->at > b->end) return false;
    double norm = 2.0 / n * (c->version == 1 ? sqrt(n / 2.0) : 1);
    for (int ch = 0; ch < c->ch; ch++) if (coded[ch]) {
        const float *e = c->shape[ch];
        const int *q = c->level[ch];
        float *o = c->coefs[ch];
        int from = c->now, was = c->shape_size[ch], i = 0;
        float mult = (float)(ten_to(total * 0.05) / c->peak[ch] * norm);
        if (!(c->peak[ch] > 0)) return false;
#define LOUDNESS(k) e[((k) << from) >> was]
        if (!c->noisy) {
            for (; i < c->start; i++) o[i] = 0;
            for (int k = 0; k < left[ch]; k++) o[i++] = (float)q[k] * LOUDNESS(k) * mult;
            for (; i < n; i++) o[i] = 0;
            continue;
        }
        for (int k = 0; k < c->start; k++) o[i++] = noise(c) * LOUDNESS(k) * mult;
        float power[BANDS] = { 0 }, last = 1;
        int k = (s->high << from) >> was, read = 0;   /* k: the place in e */
        for (int j = 0; j < s->nhigh; j++) {
            if (high_coded[ch][j]) { float sum = 0; for (int m = 0; m < s->highs[j]; m++) { float v = e[k + ((m << from) >> was)]; sum += v * v; } last = power[j] = sum / s->highs[j]; }
            k += (s->highs[j] << from) >> was;
        }
        /* The place in the loudness is rounded down after every band, which shows when it came from a shorter block. */
        const float *p = e;
#define LOUD_AT(k) p[((k) << from) >> was]
        for (int j = -1; j < s->nhigh; j++) {
            int m = j < 0 ? s->high - c->start : s->highs[j], d = j < 0 ? c->start : 0;
            if (j >= 0 && high_coded[ch][j]) {
                float g = (float)(sqrt(power[j] / last) * ten_to(high_gain[ch][j] * 0.05) / (c->peak[ch] * c->noise_gain) * norm);
                for (int x = 0; x < m && i < n; x++) o[i++] = noise(c) * LOUD_AT(x) * g;
            } else for (int x = d; x < m + d && i < n; x++) o[i++] = ((float)q[read++] + noise(c)) * LOUD_AT(x) * mult;
            p += ((m + d) << from) >> was;
        }
        for (float g = mult * (p > e ? p[-(((1 << from) + (1 << was) - 1) >> was)] : 1); i < n;) o[i++] = noise(c) * g;
#undef LOUD_AT
#undef LOUDNESS
    }
    if (both && coded[1]) {   /* the middle and the side */
        if (!coded[0]) { memset(c->coefs[0], 0, (size_t)n * sizeof(float)); coded[0] = true; }
        for (int i = 0; i < n; i++) { float m = c->coefs[0][i], d = c->coefs[1][i]; c->coefs[0][i] = m + d; c->coefs[1][i] = m - d; }
    }
    for (int ch = 0; ch < c->ch; ch++) {
        if (coded[ch]) turn_back(c, s, c->coefs[ch]);
        else if (!(both && ch == 1)) memset(c->block, 0, 2 * (size_t)n * sizeof(float));   /* only a middle: the same on both sides */
        float *o = c->over[ch] + long_len / 2 + at - n / 2, *in = c->block;
        const size_ *l = &c->size[c->before], *r = &c->size[c->after];   /* it overlaps as far as the shorter one goes */
        if (l->len > n) l = s;
        if (r->len > n) r = s;
        int skip = (n - l->len) / 2;
        for (int i = 0; i < l->len; i++) o[skip + i] += in[skip + i] * l->window[i];
        memcpy(o + skip + l->len, in + skip + l->len, (size_t)skip * sizeof *o);
        o += n; in += n; skip = (n - r->len) / 2;
        memcpy(o, in, (size_t)skip * sizeof *o);
        for (int i = 0; i < r->len; i++) o[skip + i] = in[skip + i] * r->window[r->len - 1 - i];
        memset(o + skip + r->len, 0, (size_t)skip * sizeof *o);
    }
    return true;
}

static bool frame(wma_core *c, bits *b, float *out)
{
    int len = 1 << c->long_bits, wide = 0;
    for (int v = c->nsizes - 1; v; v >>= 1) wide++;
    for (int at = 0; at < len;) {
        if (c->variable) {
            int v[3] = { c->now, c->after, 0 };
            if (c->fresh) { c->fresh = false; v[0] = (int)get(b, wide); v[1] = (int)get(b, wide); }
            v[2] = (int)get(b, wide);
            for (int i = 0; i < 3; i++) if (v[i] >= c->nsizes) return false;
            c->before = v[0]; c->now = v[1]; c->after = v[2];
        } else c->before = c->now = c->after = 0;
        if (at + c->size[c->now].len > len || !block(c, b, at)) return false;
        at += c->size[c->now].len;
    }
    for (int ch = 0; ch < c->ch; ch++) {
        for (int i = 0; i < len; i++) out[i * c->ch + ch] = -c->over[ch][i] / 32768;
        memmove(c->over[ch], c->over[ch] + len, (size_t)len * sizeof(float));
    }
    return true;
}

int wma_core_put(wma_core *c, const uint8_t *p, const float **out)
{
    int len = 1 << c->long_bits, done = 0;
    bits b = { p, 0, (size_t)c->align * 8 };
    *out = c->out;
    if (!c->reservoir) { if (!frame(c, &b, c->out)) goto bad; return len; }
    get(&b, 4);   /* the packet's number */
    int n = (int)get(&b, 4), before;
    if (n) before = (int)get(&b, c->offset_bits + 3);
    else { if (!c->ncarry) goto bad; before = (int)(b.end - b.at); }   /* a frame longer than a packet goes on: no more of a head */
    if ((size_t)before > b.end - b.at) goto bad;
    if (c->ncarry) {   /* the rest of the frame that began before */
        if (c->ncarry + (size_t)before > (size_t)CARRY * 8 - 8) goto bad;
        for (int k = before; k > 0;) {
            int m = k < 8 ? k : 8, at = (int)(c->ncarry & 7), v = (int)get(&b, m) << (8 - m);
            uint8_t *o = c->carry + (c->ncarry >> 3);
            o[0] = (uint8_t)((o[0] & (0xFF00 >> at)) | v >> at); o[1] = (uint8_t)(v << (8 - at));
            c->ncarry += (size_t)m; k -= m;
        }
        if (!n) return 0;
        bits r = { c->carry, c->carry_at, c->ncarry };
        if (!frame(c, &r, c->out)) goto bad;
        done++;
    } else b.at += (size_t)before;
    c->fresh = true;
    for (int i = 1; i < n; i++, done++) if (!frame(c, &b, c->out + (size_t)done * (size_t)len * (size_t)c->ch)) goto bad;
    c->carry_at = b.at & 7; c->ncarry = b.end - (b.at & ~(size_t)7);
    memcpy(c->carry, p + (b.at >> 3), c->ncarry >> 3);
    if (c->ncarry <= c->carry_at) c->ncarry = 0;
    return done * len;
bad:
    c->fresh = true; c->ncarry = 0;
    return -1;
}
/* ---- the file: ASF, objects of 16 bytes of name and 8 of length, then packets of pieces of the sound ---- */

typedef struct { const uint8_t *p, *end; bool bad; } reader;
static uint64_t take(reader *r, int n)
{
    uint64_t v = 0;
    if (r->end - r->p < n) { r->bad = true; r->p = r->end; return 0; }
    for (int i = 0; i < n; i++) v |= (uint64_t)r->p[i] << (8 * i);
    r->p += n;
    return v;
}
static uint32_t field(reader *r, int kind) { static const int WIDE[4] = { 0, 1, 2, 4 }; return (uint32_t)take(r, WIDE[kind & 3]); }
static void skip(reader *r, uint64_t n) { if ((uint64_t)(r->end - r->p) < n) { r->bad = true; r->p = r->end; } else r->p += n; }

static const uint8_t HEAD[16] = { 0x30, 0x26, 0xB2, 0x75, 0x8E, 0x66, 0xCF, 0x11, 0xA6, 0xD9, 0x00, 0xAA, 0x00, 0x62, 0xCE, 0x6C },
    DATA[16] = { 0x36, 0x26, 0xB2, 0x75, 0x8E, 0x66, 0xCF, 0x11, 0xA6, 0xD9, 0x00, 0xAA, 0x00, 0x62, 0xCE, 0x6C },
    FILE_[16] = { 0xA1, 0xDC, 0xAB, 0x8C, 0x47, 0xA9, 0xCF, 0x11, 0x8E, 0xE4, 0x00, 0xC0, 0x0C, 0x20, 0x53, 0x65 },
    STREAM[16] = { 0x91, 0x07, 0xDC, 0xB7, 0xB7, 0xA9, 0xCF, 0x11, 0x8E, 0xE6, 0x00, 0xC0, 0x0C, 0x20, 0x53, 0x65 },
    AUDIO[16] = { 0x40, 0x9E, 0x69, 0xF8, 0x4D, 0x5B, 0xCF, 0x11, 0xA8, 0xFD, 0x00, 0x80, 0x5F, 0x5C, 0x44, 0x2B },
    SPREAD[16] = { 0x50, 0xCD, 0xC3, 0xBF, 0x8F, 0x61, 0xCF, 0x11, 0x8B, 0xB2, 0x00, 0xAA, 0x00, 0xB4, 0xE2, 0x20 },
    LOCKED[16] = { 0xFB, 0xB3, 0x11, 0x22, 0x23, 0xBD, 0xD2, 0x11, 0xB4, 0xB7, 0x00, 0xA0, 0xC9, 0x55, 0xFC, 0x6E },
    LOCKED2[16] = { 0x14, 0xE6, 0x8A, 0x29, 0x22, 0x26, 0x17, 0x4C, 0xB9, 0x35, 0xDA, 0xE0, 0x7E, 0xE9, 0x28, 0x9C };

struct eta_wma {
    wma_core *core;
    uint8_t *data;              /* the sound's packets, one after the other */
    size_t packets, at;         /* at: the next one */
    int align, len, ch;
    bool reservoir;
    const float *have;          /* decoded and not read yet */
    float *quiet;               /* silence, for packets that are damaged */
    int nhave, nquiet;          /* frames; silence comes first */
    uint64_t drop;              /* frames still to leave out */
};

/* Frames the packet finishes, by its head: time holds even where it is damaged. */
static int frames_in(const eta_wma *w, size_t i)
{
    int n = w->reservoir ? w->data[i * (size_t)w->align] & 15 : 1;
    return w->reservoir && !i && n ? n - 1 : n;
}
static uint64_t frames_all(const eta_wma *w) { uint64_t n = 0; for (size_t i = 0; i < w->packets; i++) n += (uint64_t)frames_in(w, i); return n; }

/* All of stream `id` in the packets into w->data. Pieces make objects; an object with a piece missing is left out. */
static size_t gather(eta_wma *w, reader r, size_t size, uint64_t count, int id, int span, int row, int chunk)
{
    size_t n = 0, from = 0, want = 0;   /* the object being put together: from there, so long */
    uint8_t *tmp = span > 1 ? malloc((size_t)span * (size_t)row) : NULL;
    if (span > 1 && !tmp) return 0;
    for (uint64_t i = 0; i < count && (size_t)(r.end - r.p) >= size; i++, r.p += size) {
        reader p = { r.p, r.p + size, false };
        uint8_t f = (uint8_t)take(&p, 1);
        if (f & 0x80) { skip(&p, f & 15); f = (uint8_t)take(&p, 1); }
        uint8_t kinds = (uint8_t)take(&p, 1);
        uint32_t whole = field(&p, f >> 5);
        field(&p, f >> 1);
        uint32_t pad = field(&p, f >> 3);
        skip(&p, 6);
        if (whole && whole < size) { if (whole < (size_t)(p.p - r.p)) continue; p.end = r.p + whole; }
        if (p.bad || pad > (size_t)(p.end - p.p)) continue;
        p.end -= pad;
        int m = 1, wide = 0;
        if (f & 1) { m = (int)take(&p, 1); wide = m >> 6; m &= 63; }
        for (int k = 0; k < m && !p.bad; k++) {
            int s = (int)take(&p, 1) & 127;
            field(&p, kinds >> 4);
            uint32_t offset = field(&p, kinds >> 2), extra = field(&p, kinds), object = 0;
            if (extra >= 4) { object = (uint32_t)take(&p, 4); skip(&p, extra - 4); } else skip(&p, extra);
            size_t left = (size_t)(p.end - p.p), len = f & 1 ? field(&p, wide) : left;
            if (p.bad || len > (size_t)(p.end - p.p)) break;
            const uint8_t *b = p.p;
            p.p += len;
            if (s != id) continue;
            if (extra == 1) {   /* several small objects, each with its length in a byte */
                n = from; want = 0;
                for (size_t q = 0; q < len; ) { size_t l = b[q++]; if (l > len - q) break; memcpy(w->data + n, b + q, l); n += l; q += l; }
                from = n;
                continue;
            }
            if (!offset) { n = from; want = object ? object : len; }
            if (offset != n - from || !want || len > want - (n - from)) { n = from; want = 0; continue; }
            memcpy(w->data + n, b, len); n += len;
            if (n - from < want) continue;
            if (tmp) for (size_t q = from, block = (size_t)span * (size_t)row; n - q >= block; q += block) {   /* spread out, so that a lost packet hurts less */
                for (int c = 0; c < span * row / chunk; c++) memcpy(tmp + c * chunk, w->data + q + (size_t)(c / span + c % span * (row / chunk)) * (size_t)chunk, (size_t)chunk);
                memcpy(w->data + q, tmp, block);
            }
            from = n; want = 0;
        }
    }
    free(tmp);
    return from;
}

eta_wma *eta_wma_open(const uint8_t *file, size_t size, eta_wma_info *info, const char **err)
{
    const char *none; if (!err) err = &none;
    reader f = { file, file + size, false };
    *err = "not a WMA file";
    if (size < 30 || memcmp(file, HEAD, 16)) return NULL;
    skip(&f, 16);
    uint64_t n = take(&f, 8);
    if (n < 30 || n > size) return NULL;
    skip(&f, 6);
    reader h = { f.p, file + n, false };
    uint32_t packet = 0;
    int id = -1, version = 0, rate = 0, ch = 0, bitrate = 0, align = 0, flags = 0, span = 0, row = 0, chunk = 0;
    while (h.end - h.p >= 24) {
        const uint8_t *name = h.p;
        skip(&h, 16);
        n = take(&h, 8);
        if (n < 24 || n - 24 > (uint64_t)(h.end - h.p)) break;
        reader o = { h.p, h.p + (n - 24), false };
        h.p = o.end;
        if (!memcmp(name, LOCKED, 16) || !memcmp(name, LOCKED2, 16)) { *err = "protected"; return NULL; }
        if (!memcmp(name, FILE_, 16)) { skip(&o, 68); packet = (uint32_t)take(&o, 4); if (o.bad) packet = 0; }
        if (memcmp(name, STREAM, 16) || id >= 0 || o.end - o.p < 54 || memcmp(o.p, AUDIO, 16)) continue;
        bool spread = !memcmp(o.p + 16, SPREAD, 16);
        skip(&o, 40);
        uint32_t len = (uint32_t)take(&o, 4), more = (uint32_t)take(&o, 4), bits_ = (uint32_t)take(&o, 2);
        skip(&o, 4);
        if (len < 18 || len > (size_t)(o.end - o.p)) continue;
        reader a = { o.p, o.p + len, false };
        int tag = (int)take(&a, 2), c = (int)take(&a, 2);
        uint32_t hz = (uint32_t)take(&a, 4), bytes = (uint32_t)take(&a, 4);
        int al = (int)take(&a, 2);
        skip(&a, 4);
        if (tag != 0x160 && tag != 0x161) { *err = tag == 0x162 ? "WMA Pro" : tag == 0x163 ? "WMA Lossless" : tag == 0xA ? "WMA Voice" : "not WMA"; continue; }
        if (bits_ & 0x8000) { *err = "protected"; return NULL; }
        version = tag - 0x15F; id = bits_ & 127; ch = c; align = al;
        if (hz > 48000 || bytes > 1 << 24) { *err = "a damaged file"; return NULL; }
        rate = (int)hz; bitrate = (int)bytes * 8;
        skip(&a, version == 1 ? 2 : 4); flags = (int)take(&a, 2);
        if (a.bad) flags = 0;
        o.p += len;
        if (spread && more >= 5) { span = (int)take(&o, 1); row = (int)take(&o, 2); chunk = (int)take(&o, 2); if (o.bad || span < 2 || !row || !chunk || row % chunk) span = 0; }
    }
    if (id < 0) return NULL;
    if (!(flags & 1)) { *err = "WMA of the oldest kind, with its loudness as a curve"; return NULL; }
    *err = "a damaged file";
    f.p = file + (h.end - file);
    if (packet < 16 || packet > size || f.end - f.p < 50 || memcmp(f.p, DATA, 16)) return NULL;
    skip(&f, 16);
    n = take(&f, 8);
    if (n > 50 && n - 24 < (uint64_t)(f.end - f.p)) f.end = f.p + (n - 24);
    skip(&f, 16);
    uint64_t count = take(&f, 8);
    skip(&f, 2);
    if (!count) count = UINT64_MAX;   /* written as it was recorded */
    eta_wma *w = calloc(1, sizeof *w);
    if (!w) { *err = "no memory"; return NULL; }
    w->core = wma_core_open(version, rate, ch, bitrate, align, flags);
    w->align = align; w->ch = ch; w->reservoir = flags & 2;
    if (!w->core || !(w->data = malloc(size))) { eta_wma_close(w); return NULL; }
    w->len = 1 << w->core->long_bits;
    w->packets = gather(w, f, packet, count, id, span, row, chunk) / (size_t)align;
    if (!w->packets || !(w->quiet = calloc((size_t)w->len * (size_t)ch, sizeof(float)))) { eta_wma_close(w); return NULL; }
    n = frames_all(w);
    w->drop = (uint64_t)w->len;   /* the first frame has nothing before it to join: Windows leaves it out as well */
    if (info) *info = (eta_wma_info){ rate, ch, version, bitrate, n ? (n - 1) * (uint64_t)w->len : 0 };
    *err = NULL;
    return w;
}

/* The next packet's sound. false: there is no more */
static bool more(eta_wma *w)
{
    if (w->at < w->packets) {
        int want = frames_in(w, w->at) * w->len, n = wma_core_put(w->core, w->data + w->at * (size_t)w->align, &w->have);
        if (n < 0) n = 0;
        if (n > want) { w->have += (n - want) * w->ch; n = want; }
        w->nhave = n; w->nquiet = want - n; w->at++;
        return true;
    }
    return false;
}

size_t eta_wma_read(eta_wma *w, float *out, size_t frames)
{
    size_t done = 0;
    while (done < frames) {
        if (!w->nhave && !w->nquiet) { if (!more(w)) break; continue; }
        int *left = w->nquiet ? &w->nquiet : &w->nhave;
        size_t n = (size_t)*left;
        bool drop = w->drop > 0;
        if (drop) { if (n > w->drop) n = (size_t)w->drop; w->drop -= n; }
        else {
            if (n > frames - done) n = frames - done;
            if (w->nquiet) { if (n > (size_t)w->len) n = (size_t)w->len; memcpy(out + done * (size_t)w->ch, w->quiet, n * (size_t)w->ch * sizeof *out); }
            else memcpy(out + done * (size_t)w->ch, w->have, n * (size_t)w->ch * sizeof *out);
            done += n;
        }
        if (left == &w->nhave) w->have += n * (size_t)w->ch;
        *left -= (int)n;
    }
    return done;
}

bool eta_wma_seek(eta_wma *w, uint64_t frame)
{
    uint64_t to = frame + (uint64_t)w->len, at = 0, back[4] = { 0 };   /* where the last packets begin */
    size_t i = 0;
    if (frame > UINT64_MAX / 2) return false;
    for (; i < w->packets; i++) {
        uint64_t n = (uint64_t)frames_in(w, i) * (uint64_t)w->len;
        back[i & 3] = at;
        if (at + n > to) break;
        at += n;
    }
    size_t from = i < 3 ? 0 : i - 3;   /* some before: a frame needs the one before it, and that perhaps the packet before */
    if (i == w->packets) return false;
    wma_core_reset(w->core);
    w->at = from; w->nhave = w->nquiet = 0;
    w->drop = to - back[from & 3];
    return true;
}

void eta_wma_close(eta_wma *w) { if (w) { wma_core_close(w->core); free(w->data); free(w->quiet); free(w); } }
