/* Design item 57 (format part). SPDX-License-Identifier: MIT
 * Build: cc -std=c11 -Wall -Wextra -Werror -I common common/eta_proto.c common/eta_format.c tests/test_format.c -lm -o /tmp/test_format */
#include "eta_feed.h"
#include "eta_format.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int fails;

/* One stereo frame in, one expected frame out, written as hex bytes. */
static void vec(const char *name, eta_phys p, eta_format w, const uint8_t *in, const uint8_t *want, size_t wlen)
{
    uint8_t out[32] = { 0 };
    assert(eta_convert(p, w, in, out, 1) == 0);
    if (memcmp(out, want, wlen)) {
        printf("FAIL %s:", name);
        for (size_t i = 0; i < wlen; i++) printf(" %02x", out[i]);
        printf("\n");
        fails++;
    }
}
#define V(name, p, w, IN, OUT) do { static const uint8_t i_[] = IN, o_[] = OUT; \
    assert(sizeof o_ == eta_bytes_per_frame(w)); vec(name, p, w, i_, o_, sizeof o_); } while (0)
#define B(...) { __VA_ARGS__ }

static void vectors(void)
{
    /* 16-bit: L = +1, R = -32768 */
    V("16>S16",   ETA_PHYS_S16, ETA_FMT_S16_LE,  B(0x01,0x00, 0x00,0x80), B(0x01,0x00, 0x00,0x80));
    V("16>S32",   ETA_PHYS_S16, ETA_FMT_S32_LE,  B(0x01,0x00, 0x00,0x80), B(0,0,0x01,0x00, 0,0,0x00,0x80));
    V("16>S24_3", ETA_PHYS_S16, ETA_FMT_S24_3LE, B(0x01,0x00, 0x00,0x80), B(0,0x01,0x00, 0,0x00,0x80));
    /* 16-bit: L = 32767, R = -1 */
    V("16>S32 b", ETA_PHYS_S16, ETA_FMT_S32_LE,  B(0xff,0x7f, 0xff,0xff), B(0,0,0xff,0x7f, 0,0,0xff,0xff));

    /* 24-bit packed: L = 0x123456, R = -1 (0xFFFFFF) */
    V("24p>S32",   ETA_PHYS_S24_3, ETA_FMT_S32_LE,  B(0x56,0x34,0x12, 0xff,0xff,0xff), B(0,0x56,0x34,0x12, 0,0xff,0xff,0xff));
    V("24p>S24_3", ETA_PHYS_S24_3, ETA_FMT_S24_3LE, B(0x56,0x34,0x12, 0xff,0xff,0xff), B(0x56,0x34,0x12, 0xff,0xff,0xff));
    V("24p>S24",   ETA_PHYS_S24_3, ETA_FMT_S24_LE,  B(0x56,0x34,0x12, 0x00,0x00,0x80), B(0x56,0x34,0x12,0x00, 0x00,0x00,0x80,0xff));

    /* 24-in-32 low-aligned; the top byte is ignored even if it is not a clean sign extension */
    V("24l>S32",   ETA_PHYS_S24_4, ETA_FMT_S32_LE,  B(0x56,0x34,0x12,0xAA, 0x00,0x00,0x80,0xff), B(0,0x56,0x34,0x12, 0,0x00,0x00,0x80));
    V("24l>S24_3", ETA_PHYS_S24_4, ETA_FMT_S24_3LE, B(0x56,0x34,0x12,0x00, 0x00,0x00,0x80,0xff), B(0x56,0x34,0x12, 0x00,0x00,0x80));
    V("24l>S24",   ETA_PHYS_S24_4, ETA_FMT_S24_LE,  B(0x56,0x34,0x12,0xAA, 0x00,0x00,0x80,0x00), B(0x56,0x34,0x12,0x00, 0x00,0x00,0x80,0xff));

    /* 32-bit passes through */
    V("32>S32", ETA_PHYS_S32, ETA_FMT_S32_LE, B(0x01,0x02,0x03,0x04, 0xff,0xff,0xff,0x80), B(0x01,0x02,0x03,0x04, 0xff,0xff,0xff,0x80));

    /* float: 0.5 -> 0x400000, -1.0 -> -0x800000; 2.0 clips to 0x7FFFFF */
    V("f>S32",   ETA_PHYS_F32, ETA_FMT_S32_LE,  B(0x00,0x00,0x00,0x3f, 0x00,0x00,0x80,0xbf), B(0,0x00,0x00,0x40, 0,0x00,0x00,0x80));
    V("f>S24_3", ETA_PHYS_F32, ETA_FMT_S24_3LE, B(0x00,0x00,0x00,0x40, 0x00,0x00,0x80,0xbf), B(0xff,0xff,0x7f, 0x00,0x00,0x80));
    V("f>S24",   ETA_PHYS_F32, ETA_FMT_S24_LE,  B(0x00,0x00,0x00,0x3f, 0x00,0x00,0x00,0xc0), B(0x00,0x00,0x40,0x00, 0x00,0x00,0x80,0xff));
    V("f>S16",   ETA_PHYS_F32, ETA_FMT_S16_LE,  B(0x00,0x00,0x00,0x3f, 0x00,0x00,0x80,0xbf), B(0x00,0x40, 0x00,0x80));
    /* NaN -> 0; one LSB of 24-bit (2^-23) -> 1 */
    V("f NaN",   ETA_PHYS_F32, ETA_FMT_S24_LE,  B(0x00,0x00,0xc0,0x7f, 0x00,0x00,0x00,0x34), B(0,0,0,0, 0x01,0x00,0x00,0x00));
}

/* Every 16-bit value, and a sweep of 24-bit values, round-trip exactly. */
static void exhaustive(void)
{
    static uint8_t in[65536 * 4], out[65536 * 8];
    for (uint32_t v = 0; v < 65536; v++) { eta_put16(in + 4 * v, (uint16_t)v); eta_put16(in + 4 * v + 2, (uint16_t)~v); }
    assert(eta_convert(ETA_PHYS_S16, ETA_FMT_S32_LE, in, out, 65536) == 0);
    for (uint32_t i = 0; i < 131072; i++)
        assert(eta_get32(out + 4 * i) == (uint32_t)eta_get16(in + 2 * i) << 16);
    assert(eta_convert(ETA_PHYS_S16, ETA_FMT_S24_3LE, in, out, 65536) == 0);
    for (uint32_t i = 0; i < 131072; i++)
        assert(out[3 * i] == 0 && eta_get16(out + 3 * i + 1) == eta_get16(in + 2 * i));

    for (int32_t v = -8388608; v < 8388608; v += 997) {
        uint8_t p[6] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), 0, 0, 0 }, o[8];
        assert(eta_convert(ETA_PHYS_S24_3, ETA_FMT_S24_LE, p, o, 1) == 0);
        assert((int32_t)eta_get32(o) == v);
        assert(eta_convert(ETA_PHYS_S24_3, ETA_FMT_S32_LE, p, o, 1) == 0);
        assert((int32_t)eta_get32(o) == v * 256);
    }
}

static void preference(void)
{
    eta_caps c = { 0 };
    #define ADD(f, r) (c.e[c.n++] = (eta_cap_entry){ f, r })
    ADD(ETA_FMT_S32_LE, 44100); ADD(ETA_FMT_S32_LE, 96000);
    ADD(ETA_FMT_S24_3LE, 44100); ADD(ETA_FMT_S16_LE, 48000);
    /* most USB DACs: only S32_LE, so Redbook goes as S32_LE */
    assert(eta_choose_wire(ETA_PHYS_S16, 44100, &c) == ETA_FMT_S32_LE);
    assert(eta_choose_wire(ETA_PHYS_S16, 48000, &c) == ETA_FMT_S16_LE);
    assert(eta_choose_wire(ETA_PHYS_S24_3, 44100, &c) == ETA_FMT_S32_LE);
    assert(eta_choose_wire(ETA_PHYS_S24_4, 48000, &c) == 0);        /* 16-bit would lose bits */
    assert(eta_choose_wire(ETA_PHYS_S32, 96000, &c) == ETA_FMT_S32_LE);
    assert(eta_choose_wire(ETA_PHYS_S32, 48000, &c) == 0);
    assert(eta_choose_wire(ETA_PHYS_F32, 48000, &c) == ETA_FMT_S16_LE);
    assert(eta_choose_wire(ETA_PHYS_S16, 192000, &c) == 0);
    /* lossy pairs are refused */
    uint8_t b[8] = { 0 }, o[8];
    assert(eta_convert(ETA_PHYS_S32, ETA_FMT_S24_LE, b, o, 1) == -ETA_EFORMAT);
    assert(eta_convert(ETA_PHYS_S24_3, ETA_FMT_S16_LE, b, o, 1) == -ETA_EFORMAT);
    assert(eta_convert(ETA_PHYS_S16, ETA_FMT_DSD_U32_BE, b, o, 1) == -ETA_EFORMAT);
}

/* How much of a tone (k periods in n) is in x: its amplitude */
static double tone(const double *x, int n, int k)
{
    double a = 0, b = 0;
    for (int i = 0; i < n; i++) { double t = 2 * 3.14159265358979323846 * k * (i % n) / n; a += x[i] * cos(t); b += x[i] * sin(t); }
    return 2 * sqrt(a * a + b * b) / n;
}

static void dithered(void)
{
    enum { N = 65536 };
    static const eta_format wires[] = { ETA_FMT_S16_LE, ETA_FMT_S24_3LE, ETA_FMT_S24_LE, ETA_FMT_S32_LE };
    static float f[2 * N];
    static uint8_t a[8 * N], b[8 * N];
    static double x[N];
    const uint8_t *in = (const uint8_t *)f;
    uint32_t r = 1;
    for (int w = 0; w < 4; w++) {
        eta_format to = wires[w];
        double step = to == ETA_FMT_S16_LE ? 32768 : 8388608;
        size_t size = N * (size_t)eta_bytes_per_frame(to);
        #define SAME(d) (assert(!eta_convert(ETA_PHYS_F32, to, in, a, N) && !eta_convert_dithered(d, ETA_PHYS_F32, to, in, b, N)), !memcmp(a, b, size))
        /* bypassed: byte for byte what it was, whatever comes, also NaN and infinity */
        for (int i = 0; i < 2 * N; i++) { r = r * 1664525 + 1013904223; memcpy(&f[i], &r, 4); }
        assert(SAME(NULL));
        /* sound that fits as it is stays exact, and silence */
        eta_dither d = { 0 };
        for (int i = 0; i < 2 * N; i++) { r = r * 1664525 + 1013904223; f[i] = (float)((int32_t)r >> (to == ETA_FMT_S16_LE ? 16 : 8)) / (float)step; }
        assert(SAME(&d));
        memset(f, 0, sizeof f);
        assert(SAME(&d) && !d.left);
        /* DoP as float, right after sound that is dithered */
        if (to != ETA_FMT_S16_LE) {
            for (int i = 0; i < 2 * N; i++) { r = r * 1664525 + 1013904223; f[i] = (float)((int32_t)((i / 2 % 2 ? 0xFA000000u : 0x05000000u) | (r >> 8 & 0xFFFF00u)) >> 8) / (float)step; }
            d.left = ETA_DITHER_REST;
            assert(SAME(&d));
        }
        /* a tone of 0.4 steps: gone without dither; with it there at its level, no harmonics, and the noise is 1/4 step^2, as two dice and rounding give */
        for (int i = 0; i < 2 * N; i++) f[i] = (float)(0.4 * sin(2 * 3.14159265358979323846 * 100 * (i / 2) / N) / step);
        d = (eta_dither){ 0 };
        assert(!eta_convert_dithered(&d, ETA_PHYS_F32, to, in, b, N));
        double noise = 0;
        for (int i = 0; i < N; i++) {
            uint32_t bytes = eta_bytes_per_frame(to) / 2, u = 0;
            for (uint32_t k = 0; k < bytes; k++) u |= (uint32_t)b[2 * bytes * (uint32_t)i + k] << 8 * k;
            x[i] = to == ETA_FMT_S16_LE ? (int16_t)u : to == ETA_FMT_S32_LE ? (int32_t)u / 256 : (int32_t)(u << 8) / 256;
            noise += (x[i] - f[2 * i] * step) * (x[i] - f[2 * i] * step) / N;
        }
        assert(fabs(tone(x, N, 100) - 0.4) < 0.015 && fabs(noise - 0.25) < 0.01);
        for (int k = 2; k < 10; k++) assert(tone(x, N, 100 * k) < 0.012);
        /* full scale and over it: no step past the end */
        for (int i = 0; i < 2 * N; i++) f[i] = (i & 1 ? -1.0f : 1.0f) * (i % 7 ? 0.99999994f : 1.7f);
        assert(!eta_convert_dithered(&d, ETA_PHYS_F32, to, in, b, N));
        for (int i = 0; i < 2 * N; i++) {
            uint32_t bytes = eta_bytes_per_frame(to) / 2;
            uint8_t high = b[bytes * (uint32_t)i + (to == ETA_FMT_S24_LE ? 2 : bytes - 1)];
            assert(high == (i & 1 ? 0x80 : 0x7F));
        }
        /* then silence is silent again */
        memset(f, 0, sizeof f);
        assert(!eta_convert_dithered(&d, ETA_PHYS_F32, to, in, b, N) && !d.left);
        for (size_t i = ETA_DITHER_REST * (size_t)eta_bytes_per_frame(to); i < size; i++) assert(!b[i]);
    }
}

static void dsd_ways(void)
{
    eta_phys p;
    uint32_t r;
    #define WAY(asked, dsd, want, phys, rate) assert(eta_dsd_way(asked, (dsd) / 32, &c, &p, &r) == want && p == phys && r == rate)
    eta_caps c = { 3, { { ETA_FMT_S32_LE, 44100 }, { ETA_FMT_S32_LE, 88200 }, { ETA_FMT_S32_LE, 192000 } } };
    WAY(ETA_DSD_AUTO, 2822400, ETA_DSD_PCM, ETA_PHYS_S24_3, 88200);   /* DSD64 to a DAC up to 88.2 kHz */
    WAY(ETA_DSD_NATIVE, 11289600, ETA_DSD_PCM, ETA_PHYS_S24_3, 88200);
    WAY(ETA_DSD_DOP, 11289600, ETA_DSD_PCM, ETA_PHYS_S24_3, 88200);
    WAY(ETA_DSD_DOP, 3072000, ETA_DSD_DOP, ETA_PHYS_S24_3, 192000);
    assert(!eta_dsd_way(ETA_DSD_AUTO, 3072000 / 32, &c, &p, &r));     /* DoP would fit, but nobody chose it */
    assert(!eta_dsd_way(ETA_DSD_AUTO, 6144000 / 32, &c, &p, &r));     /* 48 kHz's kind, and no 48 or 96 */
    ADD(ETA_FMT_S32_LE, 176400); ADD(ETA_FMT_DSD_U32_BE, 88200);
    WAY(ETA_DSD_AUTO, 2822400, ETA_DSD_NATIVE, ETA_PHYS_DSD32, 88200);
    WAY(ETA_DSD_DOP, 2822400, ETA_DSD_DOP, ETA_PHYS_S24_3, 176400);
    WAY(ETA_DSD_PCM, 2822400, ETA_DSD_PCM, ETA_PHYS_S24_3, 88200);
    WAY(ETA_DSD_AUTO, 5644800, ETA_DSD_PCM, ETA_PHYS_S24_3, 88200);   /* one step above what it takes */
    WAY(ETA_DSD_AUTO, 22579200, ETA_DSD_PCM, ETA_PHYS_S24_3, 88200);   /* DSD512 to a DAC that doesn't list it: it would refuse it as it is */
    ADD(ETA_FMT_S32_LE, 1411200);
    WAY(ETA_DSD_AUTO, 22579200, ETA_DSD_PCM, ETA_PHYS_S24_3, 88200);   /* also where DoP would fit */
    ADD(ETA_FMT_DSD_U32_LE, 705600);
    WAY(ETA_DSD_AUTO, 22579200, ETA_DSD_NATIVE, ETA_PHYS_DSD32, 705600);   /* listed: always as it is */
    c = (eta_caps){ 1, { { ETA_FMT_S16_LE, 44100 } } };
    WAY(ETA_DSD_AUTO, 2822400, ETA_DSD_PCM, ETA_PHYS_S16, 44100);
    c = (eta_caps){ 1, { { ETA_FMT_DSD_U32_BE, 88200 } } };
    WAY(ETA_DSD_PCM, 2822400, ETA_DSD_NATIVE, ETA_PHYS_DSD32, 88200);
}

/* What a sender does on the way: nothing, crossfeed, and never to DSD or DoP. */
static void shaped(void)
{
    enum { N = 4000 };
    static const struct { eta_phys p; eta_format w; int bi, bo; } K[] = { { ETA_PHYS_S16, ETA_FMT_S16_LE, 4, 4 }, { ETA_PHYS_S24_3, ETA_FMT_S24_3LE, 6, 6 }, { ETA_PHYS_S24_4, ETA_FMT_S24_3LE, 8, 6 },
        { ETA_PHYS_S32, ETA_FMT_S32_LE, 8, 8 }, { ETA_PHYS_F32, ETA_FMT_S24_3LE, 8, 6 }, { ETA_PHYS_DSD32, ETA_FMT_DSD_U32_BE, 8, 8 } };
    static uint8_t in[N * 8], a[N * 8], b[N * 8];
    static eta_shape s;
    uint32_t r = 1;
    for (size_t k = 0; k < sizeof K / sizeof *K; k++) {
        for (uint32_t i = 0; i < N * 2; i++) {
            r = r * 1664525 + 1013904223;
            float f = (float)(int32_t)r / 2147483648.0f;
            if (K[k].p == ETA_PHYS_F32) memcpy(in + 4 * i, &f, 4); else for (int e = 0; e < K[k].bi / 2; e++) in[(int)i * (K[k].bi / 2) + e] = (uint8_t)(r >> (8 + 6 * e));
        }
        memset(&s, 0, sizeof s);
        assert(!eta_convert(K[k].p, K[k].w, in, a, N));
        assert(!eta_shape_run(&s, K[k].p, K[k].w, 48000, in, b, N) && !memcmp(a, b, (size_t)(N * K[k].bo)));   /* off */
        s.cross.on = true; s.cross.feed = (eta_feed){ 6, 700, 280 };
        assert(!eta_shape_run(&s, K[k].p, K[k].w, 48000, in, b, N));
        assert(!memcmp(a, b, (size_t)(N * K[k].bo)) == (K[k].p == ETA_PHYS_DSD32));
        s.cross.on = false;
        assert(!eta_shape_run(&s, K[k].p, K[k].w, 48000, in, b, N) && !memcmp(a + 2000 * K[k].bo, b + 2000 * K[k].bo, (size_t)(1900 * K[k].bo)));   /* off again: gone after 20 ms, and every sample whole */
    }
    for (int f32 = 0; f32 < 2; f32++) {   /* DoP, in blocks as small as a cycle's */
        for (int i = 0; i < N; i++) for (int e = 0; e < 2; e++) {
            r = r * 1664525 + 1013904223;
            uint8_t x[3] = { (uint8_t)(r >> 9), (uint8_t)(r >> 17), i & 1 ? 0xFA : 0x05 };
            float f = (float)(int32_t)((uint32_t)x[0] << 8 | (uint32_t)x[1] << 16 | (uint32_t)x[2] << 24) / 2147483648.0f;
            memcpy(a + 6 * i + 3 * e, x, 3);
            if (f32) memcpy(in + 8 * i + 4 * e, &f, 4); else memcpy(in + 6 * i + 3 * e, x, 3);
        }
        memset(&s, 0, sizeof s);
        s.cross.on = true; s.cross.feed = (eta_feed){ 6, 700, 280 };
        for (int i = 0; i < N; i += 22) assert(!eta_shape_run(&s, f32 ? ETA_PHYS_F32 : ETA_PHYS_S24_3, ETA_FMT_S24_3LE, 176400, in + i * (f32 ? 8 : 6), b + 6 * i, i + 22 > N ? (uint32_t)(N - i) : 22));
        assert(!memcmp(a, b, N * 6));
    }
    memset(&s, 0, sizeof s);   /* dither on: a stream that fits is exact from its first frame, whatever the one before was */
    s.dither = ETA_DITHER_ON;
    for (int run = 0; run < 2; run++) {
        for (uint32_t i = 0; i < N * 2; i++) {
            r = r * 1664525 + 1013904223;
            float f = run ? (float)((int32_t)r >> 16) / 32768.0f : (float)(int32_t)r / 2147483648.0f;
            memcpy(in + 4 * i, &f, 4);
        }
        s.begun = false;
        assert(!eta_convert(ETA_PHYS_F32, ETA_FMT_S16_LE, in, a, N) && !eta_shape_run(&s, ETA_PHYS_F32, ETA_FMT_S16_LE, 48000, in, b, N));
        assert((memcmp(a, b, N * 4) == 0) == run);
    }
    memset(in, 0, sizeof in); memset(a, 0, sizeof a);   /* silence, and the dither off */
    s.dither = ETA_DITHER_OFF;
    assert(!eta_shape_run(&s, ETA_PHYS_S24_3, ETA_FMT_S24_3LE, 48000, in, b, N) && !memcmp(a, b, N * 6));
    bool on; eta_feed f;
    assert(eta_feed_parse("off", &on, &f) && !on && eta_feed_parse("0 0 0", &on, &f) && on && !eta_feed_parse("6 700", &on, &f) && !eta_feed_parse("6 700 9000", &on, &f) && !eta_feed_parse("nan 1 1", &on, &f));
}

int main(void)
{
    vectors();
    if (fails) return 1;
    printf("ok   byte vectors for every allowed pair\n");
    exhaustive();
    printf("ok   every 16-bit value, 24-bit sweep\n");
    preference();
    printf("ok   preference table, lossy pairs refused\n");
    dithered();
    printf("ok   dither: bypassed as before, exact sound and DoP untouched, level and noise as they should be, no harmonics, no clipping\n");
    dsd_ways();
    printf("ok   DSD: as it is, as DoP or as PCM, by what the DAC takes\n");
    shaped();
    printf("ok   crossfeed: off, on, and off again; DSD and DoP untouched\nall passed\n");
    return 0;
}
