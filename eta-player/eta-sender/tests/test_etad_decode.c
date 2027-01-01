/* decode.c: lossless files decode to exactly the samples that went in. SPDX-License-Identifier: MIT
 * A test-signal WAV (16- and 24-bit) is converted with macOS's afconvert to FLAC, ALAC, AIFF and
 * CAF; each decodes back byte for byte. MP3/AAC-style lossy input is refused. DSF and DFF test
 * signals from eta-mkfile ($ETA_MKFILE) decode to exactly the DSD words that went in. */
#define _DARWIN_C_SOURCE
#include "etad.h"
#include "eta_testsignal.h"
#include <assert.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FRAMES 48000
static char dir[256];

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

/* A stereo integer WAV of the test signal; returns its samples. */
static uint8_t *make_wav(const char *path, eta_format f, uint32_t bits, uint32_t rate)
{
    uint32_t bpf = 2 * bits / 8, n = FRAMES * bpf;
    uint8_t *pcm = malloc(n), h[44] = { 0 };
    eta_ts ts = { 3, 0, (uint8_t)bits };
    assert(pcm && eta_ts_fill(&ts, f, 0, FRAMES, pcm) == 0);
    memcpy(h, "RIFF", 4); put32(h + 4, 36 + n); memcpy(h + 8, "WAVEfmt ", 8); put32(h + 16, 16);
    put16(h + 20, 1); put16(h + 22, 2); put32(h + 24, rate); put32(h + 28, rate * bpf); put16(h + 32, bpf); put16(h + 34, bits);
    memcpy(h + 36, "data", 4); put32(h + 40, n);
    FILE *o = fopen(path, "wb");
    assert(o && fwrite(h, 1, 44, o) == 44 && fwrite(pcm, 1, n, o) == n && !fclose(o));
    return pcm;
}

static void check(const char *path, const uint8_t *want, uint32_t bits, uint32_t rate, const char *what)
{
    uint32_t phys, r;
    uint64_t frames;
    const char *err;
    dec *d = dec_open(open(path, O_RDONLY), &phys, &r, &frames, &err, NULL);
    if (!d) { printf("FAIL %s: %s\n", what, err); exit(1); }
    assert(r == rate && frames == FRAMES);
    assert(phys == (bits == 16 ? ETA_SHM_PHYS_S16 : ETA_SHM_PHYS_S24_3));
    uint32_t bpf = 2 * bits / 8;
    uint8_t *got = malloc((size_t)FRAMES * bpf);
    assert(dec_read(d, got, FRAMES) == FRAMES);
    assert(!memcmp(got, want, (size_t)FRAMES * bpf));   /* every sample exactly */
    assert(dec_seek(d, 1000) == 0 && dec_read(d, got, 10) == 10 && !memcmp(got, want + 1000 * bpf, 10 * bpf));
    free(got);
    dec_close(d);
}

static void run(const char *cmd) { if (system(cmd)) { printf("FAIL: %s\n", cmd); exit(1); } }

/* Live sound through a pipe: every sample in turn, silence where nothing comes, and an end. */
static void live(void)
{
    enum { N = 60000 };   /* frames of 4 bytes: more than the 4-second ring at this rate */
    static uint8_t pcm[N * 4], got[N * 4];
    uint8_t head[16] = "ETALIVE1\x40\x1f\0\0\x10\1";   /* 8000 Hz, 16 bits, exact */
    int p[2];
    uint32_t ph, rate;
    uint64_t frames;
    const char *e;
    uint32_t x = 1;
    for (int i = 0; i < N * 4; i++) { x = x * 1664525 + 1013904223; pcm[i] = (uint8_t)(x >> 24) | 1; }
    assert(!pipe(p) && write(p[1], head, 16) == 16);
    dec *d = dec_open(p[0], &ph, &rate, &frames, &e, NULL);
    assert(d && ph == ETA_SHM_PHYS_S16 && rate == 8000 && !frames && dec_exact(d) && dec_live(d) && dec_seek(d, 10) == -1);
    size_t at = 0;
    for (size_t in = 0; in < sizeof pcm;) {   /* odd pieces, and read in others */
        size_t k = sizeof pcm - in < 30001 ? sizeof pcm - in : 30001;
        assert(write(p[1], pcm + in, k) == (ssize_t)k);
        in += k;
        while (at + 1001 * 4 <= in) { assert(dec_read(d, got + at, 1001) == 1001); at += 1001 * 4; }
    }
    assert(!memcmp(got, pcm, at));
    uint32_t rest = (uint32_t)(sizeof pcm - at) / 4;
    static uint8_t b[5000 * 4], none[5000 * 4];
    assert(dec_read(d, b, 5000) == 5000 && !memcmp(b, pcm + at, rest * 4) && !memcmp(b + rest * 4, none, (5000 - rest) * 4));
    assert(write(p[1], pcm, 3999 * 4) == 3999 * 4 && dec_read(d, b, 100) == 100 && !memcmp(b, none, 400));   /* not in crumbs: half a second first */
    assert(write(p[1], pcm + 3999 * 4, 4) == 4 && dec_read(d, b, 4000) == 4000 && !memcmp(b, pcm, 4000 * 4));
    assert(write(p[1], pcm, 40) == 40);
    close(p[1]);
    assert(dec_read(d, b, 100) == 10 && !memcmp(b, pcm, 40) && dec_read(d, b, 100) == 0);
    dec_close(d);
    assert(!pipe(p) && write(p[1], pcm, 16) == 16 && !dec_open(p[0], &ph, &rate, &frames, &e, NULL) && e);
    close(p[1]);
    printf("ok   live sound through a pipe: every sample, silence in a gap, and its end\n");
}

/* A WMA file, which macOS itself doesn't know. The decoder's sound: test_wma.c */
static void wma(void)
{
    static uint8_t all[90000 * 6], some[1000 * 6];
    uint32_t ph, r;
    uint64_t n;
    const char *e;
    dec *d = dec_open(open("../tests/wma/v2-stereo.wma", O_RDONLY), &ph, &r, &n, &e, NULL);
    assert(d && ph == ETA_SHM_PHYS_S24_3 && r >= 8000 && n > 5000 && n < 90000 && !dec_exact(d) && dec_lossy(d) && !dec_live(d));
    assert(dec_read(d, all, 90000) == n && !dec_read(d, all, 1));
    assert(!dec_seek(d, 3333) && dec_read(d, some, 1000) == 1000 && !memcmp(some, all + 3333 * 6, sizeof some));
    dec_close(d);
    puts("ok   WMA");
}

int main(void)
{
    wma();
    const char *t = getenv("TMPDIR");
    snprintf(dir, sizeof dir, "%s/eta-decode-XXXXXX", t ? t : "/tmp");
    assert(mkdtemp(dir));
    char cmd[1024], wav[300], out[300];
    struct { eta_format f; uint32_t bits, rate; const char *dfmt; } depth[] = {
        { ETA_FMT_S16_LE, 16, 44100, "LEI16" }, { ETA_FMT_S24_3LE, 24, 96000, "LEI24" } };
    struct { const char *ext, *file, *data; } conv[] = {
        { "flac", "flac", "flac" }, { "m4a", "m4af", "alac" }, { "aiff", "AIFF", NULL }, { "caf", "caff", "alac" } };
    for (int i = 0; i < 2; i++) {
        snprintf(wav, sizeof wav, "%s/t%u.wav", dir, depth[i].bits);
        uint8_t *pcm = make_wav(wav, depth[i].f, depth[i].bits, depth[i].rate);
        check(wav, pcm, depth[i].bits, depth[i].rate, "WAV");
        for (int k = 0; k < 4; k++) {
            snprintf(out, sizeof out, "%s/t%u.%s", dir, depth[i].bits, conv[k].ext);
            if (conv[k].data) snprintf(cmd, sizeof cmd, "afconvert -f %s -d %s '%s' '%s'", conv[k].file, conv[k].data, wav, out);   /* the source depth carries over */
            else snprintf(cmd, sizeof cmd, "afconvert -f %s -d BEI%u '%s' '%s'", conv[k].file, depth[i].bits, wav, out);
            run(cmd);
            check(out, pcm, depth[i].bits, depth[i].rate, conv[k].ext);
        }
        free(pcm);
        printf("ok   %u-bit %u Hz: WAV, FLAC, ALAC (m4a, caf) and AIFF decode bit-exact\n", depth[i].bits, depth[i].rate);
    }
    /* DSD: eta-mkfile's DSF and DFF (DSD64 and DSD128) come back as the same DSD_U32_BE words */
    const char *mk = getenv("ETA_MKFILE");
    if (mk) {
        static const char *const kinds[] = { "DSF", "DFF" };
        static const uint32_t fs[] = { 2822400, 5644800 };
        for (int k = 0; k < 2; k++)
            for (int j = 0; j < 2; j++) {
                snprintf(out, sizeof out, "%s/t%u.%s", dir, fs[j], k ? "dff" : "dsf");
                snprintf(cmd, sizeof cmd, "'%s' --format %s --rate %u --seconds 0.5 --seed 3 --out '%s' >/dev/null", mk, kinds[k], fs[j], out);
                run(cmd);
                uint32_t ph, rr;
                uint64_t n;
                const char *e;
                dec *d = dec_open(open(out, O_RDONLY), &ph, &rr, &n, &e, NULL);
                if (!d) { printf("FAIL %s: %s\n", kinds[k], e); exit(1); }
                uint64_t want_n = (uint64_t)(0.5 * fs[j] / 32);
                assert(ph == ETA_SHM_PHYS_DSD32 && rr == fs[j] / 32 && n == want_n);
                uint8_t *w = malloc(n * 8), *g = malloc(n * 8);
                eta_ts ts = { 3, 0, 32 };
                assert(w && g && eta_ts_fill(&ts, ETA_FMT_DSD_U32_BE, 0, (uint32_t)n, w) == 0);
                assert(dec_read(d, g, (uint32_t)n + 100) == n && !memcmp(w, g, n * 8));   /* every bit, and no padding read */
                assert(dec_seek(d, 5000) == 0 && dec_read(d, g, 10) == 10 && !memcmp(g, w + 5000 * 8, 80));
                if (k == 0 && j == 0) {   /* DoP: frame f carries word f/2's older or newer 16 bits under 0x05/0xFA */
                    dec_set_dop(d);
                    assert(dec_seek(d, 0) == 0);
                    uint8_t *o = malloc(n * 12);
                    assert(o && dec_read(d, o, (uint32_t)n * 2 + 7) == n * 2);
                    for (uint64_t f = 0; f < n * 2; f++)
                        for (int c = 0; c < 2; c++) {
                            const uint8_t *s = o + f * 6 + c * 3, *wd = w + (f / 2) * 8 + c * 4 + (f & 1) * 2;
                            assert(s[2] == (f & 1 ? 0xFA : 0x05) && s[1] == wd[0] && s[0] == wd[1]);
                        }
                    free(o);
                }
                free(w); free(g);
                dec_close(d);
            }
        printf("ok   DSF and DFF (DSD64, DSD128) decode to the exact DSD words; DoP carries them with alternating markers\n");
    } else printf("skip DSF/DFF: set ETA_MKFILE to an eta-mkfile binary\n");
    /* AAC and float play as 24-bit PCM and say that it isn't exact; one channel plays on both sides, exactly */
    static const struct { const char *what, *how, *ext; uint32_t phys; bool exact; } more[] = {
        { "AAC", "-f m4af -d aac -b 256000", "m4a", ETA_SHM_PHYS_S24_3, false }, { "float WAV", "-f WAVE -d LEF32", "wav", ETA_SHM_PHYS_S24_3, false },
        { "mono WAV", "-f WAVE -d LEI16 -c 1", "wav", ETA_SHM_PHYS_S16, true }, { "mono FLAC", "-f flac -d flac -c 1", "flac", ETA_SHM_PHYS_S16, true },
        { "mono AAC", "-f m4af -d aac -c 1", "m4a", ETA_SHM_PHYS_S24_3, false } };
    snprintf(out, sizeof out, "%s/tone.wav", dir);
    int16_t *tone = malloc(FRAMES * 4);
    uint8_t h[44];
    FILE *o = fopen(wav, "rb");
    snprintf(cmd, sizeof cmd, "%s/t16.wav", dir);
    assert(tone && o && !fclose(o) && (o = fopen(cmd, "rb")) && fread(h, 1, 44, o) == 44 && !fclose(o));
    for (int i = 0; i < FRAMES; i++) { tone[2 * i] = (int16_t)((i % 400 - 200) * 60); tone[2 * i + 1] = (int16_t)(-tone[2 * i] / 2); }   /* 110 Hz saws: left, and right upside down at half */
    assert((o = fopen(out, "wb")) && fwrite(h, 1, 44, o) == 44 && fwrite(tone, 4, FRAMES, o) == FRAMES && !fclose(o));
    for (int k = 0; k < 5; k++) {
        char f[300];
        snprintf(f, sizeof f, "%s/more%d.%s", dir, k, more[k].ext);
        snprintf(cmd, sizeof cmd, "afconvert %s '%s' '%s'", more[k].how, out, f);
        run(cmd);
        uint32_t ph, rr, b = more[k].phys == ETA_SHM_PHYS_S16 ? 2 : 3;
        uint64_t n;
        const char *e;
        dec *d = dec_open(open(f, O_RDONLY), &ph, &rr, &n, &e, NULL);
        if (!d) { printf("FAIL %s: %s\n", more[k].what, e); exit(1); }
        assert(ph == more[k].phys && rr == 44100 && dec_exact(d) == more[k].exact && n >= FRAMES && n < FRAMES + 3000);
        uint8_t *g = calloc(FRAMES, 2 * b);
        assert(g && dec_read(d, g, FRAMES) == FRAMES);
        double same = 0, l2 = 0, w2 = 0;
        for (int i = 0; i < FRAMES; i++) {
            const uint8_t *s = g + (size_t)i * 2 * b;
            if (k >= 2) assert(!memcmp(s, s + b, b));   /* mono: both sides alike */
            double v = (int16_t)(s[b - 2] | s[b - 1] << 8), w = tone[2 * i];
            same += v * w; l2 += v * v; w2 += w * w;
        }
        double r = l2 > 0 ? same / sqrt(l2 * w2) : 0;
        if (r < 0.95) { printf("FAIL %s: it doesn't sound like the file (%.3f)\n", more[k].what, r); exit(1); }
        assert(dec_seek(d, 1000) == 0 && dec_read(d, g, 10) == 10);
        free(g);
        dec_close(d);
        printf("ok   %s plays, %s\n", more[k].what, more[k].exact ? "exactly" : "and says that it isn't bit-perfect");
    }
    free(tone);
    live();
    printf("all passed\n");
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    run(cmd);
    return 0;
}
