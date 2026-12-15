/* common/eta_flac.c and eta_decode.c against the reference encoder (tests/decode_test.sh).
 * SPDX-License-Identifier: MIT
 *
 *   test_decode make <bits> <frames> <seed> <out.wav> <out.raw>   test audio: a WAV for `flac` to encode, and its
 *                                                                samples (int32 LE, interleaved) to compare with
 *   test_decode check <file.flac> <ref.raw>                        decode: every sample exact, also after seeks
 *   test_decode damage <file.flac> <seed>                          flip bytes: no crash, decoding carries on
 *   test_decode pcm <file> <ref.raw> <bits>                        eta_dec (FLAC, WAV, AIFF): ETA's format, exact
 *   test_decode dsd <eta-mkfile>                                   eta_dec (DSF, DFF): the exact DSD words, and DoP
 *   test_decode refuse <file>                                      eta_dec refuses it (float, mono, ...)
 *
 * The audio goes through every kind of subframe: silence (constant), the same on both channels (side
 * = 0), full-scale noise (verbatim), quiet tones (fixed and LPC predictors) and samples whose low bits
 * are zero (wasted bits). */
#include "eta_decode.h"
#include "eta_flac.h"
#include "eta_testsignal.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846   /* glibc hides it under -std=c11 */
#endif

static uint64_t rng;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 16); }

static void die(const char *why) { fprintf(stderr, "test_decode: %s\n", why); exit(1); }

static uint8_t *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) die(path);
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    rewind(f);
    uint8_t *b = malloc((size_t)len + 1);
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len) die("read");
    fclose(f);
    *n = (size_t)len;
    return b;
}

static void put(FILE *f, uint64_t v, int bytes) { for (int i = 0; i < bytes; i++) fputc((int)(v >> (8 * i) & 0xFF), f); }

static int make(int bits, uint32_t frames, uint64_t seed, const char *wav, const char *raw)
{
    rng = seed * 0x9E3779B97F4A7C15ull + 1;
    int cont = (bits + 7) / 8 * 8, bytes = cont / 8;
    int64_t max = ((int64_t)1 << (bits - 1)) - 1, min = -max - 1;
    FILE *w = fopen(wav, "wb"), *r = fopen(raw, "wb");
    if (!w || !r) die("can't write");
    /* WAVE_FORMAT_EXTENSIBLE, so 12- and 20-bit say how many of their container's bits are valid */
    uint32_t data = frames * 2 * (uint32_t)bytes;
    fwrite("RIFF", 1, 4, w); put(w, 4 + 8 + 40 + 8 + data, 4); fwrite("WAVEfmt ", 1, 8, w); put(w, 40, 4);
    put(w, 0xFFFE, 2); put(w, 2, 2); put(w, 44100, 4); put(w, 44100u * 2 * (uint32_t)bytes, 4); put(w, 2 * (uint32_t)bytes, 2);
    put(w, (uint64_t)cont, 2); put(w, 22, 2); put(w, (uint64_t)bits, 2); put(w, 3, 4);
    static const uint8_t pcm_guid[16] = { 1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 };
    fwrite(pcm_guid, 1, 16, w); fwrite("data", 1, 4, w); put(w, data, 4);
    for (uint32_t i = 0; i < frames; i++) {
        int64_t v[2];
        uint32_t part = i / 3000 % 6;
        double t = i / 44100.0;
        for (int c = 0; c < 2; c++) {
            switch (part) {
            case 0: v[c] = 0; break;                                                                    /* silence */
            case 1: v[c] = (int64_t)(sin(t * 2 * M_PI * 440) * (double)max * 0.5); break;               /* both channels the same */
            case 2: v[c] = (int64_t)((uint64_t)rnd() << 32 | rnd()) >> (64 - bits); break;              /* full-scale noise */
            case 3: v[c] = (int64_t)(sin(t * 2 * M_PI * (c ? 1000 : 300)) * (double)max * 0.01) + (int64_t)(rnd() % 7) - 3; break;
            case 4: v[c] = ((int64_t)(sin(t * 2 * M_PI * 60 * (c + 1)) * (double)max * 0.9) >> 3) * 8; break;   /* low bits zero */
            default: v[c] = i % 2 ? max : min; break;                                                  /* extremes */
            }
            if (v[c] > max) v[c] = max;
            if (v[c] < min) v[c] = min;
        }
        for (int c = 0; c < 2; c++) {
            /* left-justified in its container; 8-bit WAV is unsigned */
            put(w, cont == 8 ? (uint64_t)(v[c] + 128) : (uint64_t)(v[c] * ((int64_t)1 << (cont - bits))), bytes);
            put(r, (uint64_t)(int32_t)v[c], 4);
        }
    }
    fclose(w);
    fclose(r);
    return 0;
}

static int check(const char *flac, const char *rawp)
{
    size_t n, rn;
    uint8_t *buf = slurp(flac, &n), *raw = slurp(rawp, &rn);
    uint64_t frames = rn / 8;
    int32_t *ref = (int32_t *)(void *)raw;   /* the test machine is little-endian */
    eta_flac f;
    const char *err = eta_flac_open(&f, buf, n);
    if (err) die(err);
    if (f.total != frames) { fprintf(stderr, "FAIL %s: STREAMINFO says %" PRIu64 " frames, %" PRIu64 " expected\n", flac, f.total, frames); return 1; }
    int32_t *out = malloc(sizeof *out * 2 * (frames + 1));
    uint64_t got = 0;
    for (uint32_t step = 1; ; step = step * 7 % 4093 + 1) {   /* odd-sized reads */
        uint32_t k = eta_flac_read(&f, out + 2 * got, step);
        got += k;
        if (!k) break;
    }
    if (got != frames) { fprintf(stderr, "FAIL %s: decoded %" PRIu64 " of %" PRIu64 " frames\n", flac, got, frames); return 1; }
    for (uint64_t i = 0; i < 2 * frames; i++)
        if (out[i] != ref[i]) {
            fprintf(stderr, "FAIL %s: sample %" PRIu64 " (frame %" PRIu64 ") is %d, should be %d\n", flac, i, i / 2, out[i], ref[i]);
            return 1;
        }
    if (f.damaged) { fprintf(stderr, "FAIL %s: %u frames called damaged\n", flac, f.damaged); return 1; }
    /* seeks: the start, the end, and points all over, then read a little and compare */
    rng = 42;
    for (int s = 0; s < 40; s++) {
        uint64_t at = s == 0 ? 0 : s == 1 ? frames : s == 2 ? frames - 1 : (uint64_t)rnd() % frames;
        if (eta_flac_seek(&f, at)) { fprintf(stderr, "FAIL %s: seek to %" PRIu64 " refused\n", flac, at); return 1; }
        uint32_t want = (uint32_t)(frames - at < 1000 ? frames - at : 1000), k = eta_flac_read(&f, out, 1000);
        if (k != want || memcmp(out, ref + 2 * at, (size_t)k * 8)) { fprintf(stderr, "FAIL %s: after seeking to %" PRIu64 "\n", flac, at); return 1; }
    }
    if (eta_flac_seek(&f, frames + 1) == 0) { fprintf(stderr, "FAIL %s: seek past the end accepted\n", flac); return 1; }
    eta_flac_close(&f);
    free(out);
    free(buf);
    free(raw);
    return 0;
}

static int damage(const char *flac, uint64_t seed)
{
    size_t n;
    uint8_t *buf = slurp(flac, &n);
    eta_flac f;
    const char *err = eta_flac_open(&f, buf, n);
    if (err) die(err);
    uint64_t total = f.total;
    eta_flac_close(&f);
    rng = seed * 0x9E3779B97F4A7C15ull + 7;
    size_t audio = n / 10;   /* leave the header alone: bytes from 10% on */
    for (int k = 0; k < 20; k++) buf[audio + rnd() % (n - audio)] ^= (uint8_t)(1 + rnd() % 255);
    if ((err = eta_flac_open(&f, buf, n))) die(err);
    int32_t out[2 * 4096];
    uint64_t got = 0, k;
    while ((k = eta_flac_read(&f, out, 4096))) got += k;
    if (!f.damaged || got >= total) { fprintf(stderr, "FAIL %s: damage not noticed (%u frames skipped)\n", flac, f.damaged); return 1; }
    for (int s = 0; s < 20; s++) eta_flac_seek(&f, rnd() % total), eta_flac_read(&f, out, 4096);   /* must not crash */
    eta_flac_close(&f);
    /* a file cut short, and every header byte damaged in turn: refused or decoded, never a crash */
    for (size_t cut = 0; cut < n; cut += n / 37 + 1) {
        if (!eta_flac_open(&f, buf, cut)) { while (eta_flac_read(&f, out, 4096)) {} eta_flac_seek(&f, 1000); eta_flac_close(&f); }
    }
    for (size_t i = 0; i < 64 && i < n; i++) {
        buf[i] ^= 0x5A;
        if (!eta_flac_open(&f, buf, n)) { eta_flac_read(&f, out, 4096); eta_flac_close(&f); }
        buf[i] ^= 0x5A;
    }
    free(buf);
    return 0;
}

/* eta_dec: the samples as ETA's stereo format: the container that fits, the value left-justified */
static int pcm(const char *path, const char *rawp, int bits)
{
    size_t n, rn;
    uint8_t *buf = slurp(path, &n), *raw = slurp(rawp, &rn);
    const int32_t *ref = (const int32_t *)(const void *)raw;
    uint64_t frames = rn / 8, nf;
    eta_phys ph;
    uint32_t rate;
    const char *err;
    eta_dec *d = eta_dec_open(buf, n, &ph, &rate, &nf, &err);
    if (!d) { fprintf(stderr, "FAIL %s: %s\n", path, err); return 1; }
    int cb = bits <= 16 ? 2 : bits <= 24 ? 3 : 4;
    eta_phys want = cb == 2 ? ETA_PHYS_S16 : cb == 3 ? ETA_PHYS_S24_3 : ETA_PHYS_S32;
    if (ph != want || rate != 44100 || nf != frames) { fprintf(stderr, "FAIL %s: format %d rate %u frames %llu\n", path, ph, rate, (unsigned long long)nf); return 1; }
    uint8_t *out = malloc((size_t)frames * 2 * (size_t)cb + 16);
    if (eta_dec_read(d, out, (uint32_t)frames + 5) != frames) { fprintf(stderr, "FAIL %s: short read\n", path); return 1; }
    for (uint64_t i = 0; i < 2 * frames; i++) {
        uint32_t v = (uint32_t)ref[i] << (8 * cb - bits), g = 0;
        for (int b = 0; b < cb; b++) g |= (uint32_t)out[i * (uint64_t)cb + (uint64_t)b] << (8 * b);
        if (cb < 4) v &= (1u << (8 * cb)) - 1;
        if (g != v) { fprintf(stderr, "FAIL %s: sample %llu is %08x, should be %08x\n", path, (unsigned long long)i, g, v); return 1; }
    }
    if (eta_dec_seek(d, frames / 3) || eta_dec_read(d, out, 10) != 10) { fprintf(stderr, "FAIL %s: seek\n", path); return 1; }
    eta_dec_close(d);
    free(out);
    free(raw);
    return 0;
}

static int refuse(const char *path)
{
    size_t n;
    uint8_t *buf = slurp(path, &n);
    eta_phys ph;
    uint32_t rate;
    uint64_t nf;
    const char *err;
    eta_dec *d = eta_dec_open(buf, n, &ph, &rate, &nf, &err);
    if (d) { fprintf(stderr, "FAIL %s: accepted\n", path); return 1; }
    printf("refused %s: %s\n", strrchr(path, '/') ? strrchr(path, '/') + 1 : path, err);
    return 0;
}

/* eta-mkfile's DSF and DFF (DSD64 and DSD128) come back as the same DSD_U32_BE words; DoP frame f
 * carries word f/2's older or newer 16 bits under the markers 0x05 and 0xFA. */
static int dsd(const char *mk)
{
    static const char *const kinds[] = { "DSF", "DFF" };
    static const uint32_t fs[] = { 2822400, 5644800 };
    char path[512], cmd[1200];
    snprintf(path, sizeof path, "%s/eta-dsd-test", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    for (int k = 0; k < 2; k++)
        for (int j = 0; j < 2; j++) {
            snprintf(cmd, sizeof cmd, "'%s' --format %s --rate %u --seconds 0.5 --seed 3 --out '%s' >/dev/null", mk, kinds[k], fs[j], path);
            if (system(cmd)) die("eta-mkfile failed");
            size_t n;
            uint8_t *buf = slurp(path, &n);
            eta_phys ph;
            uint32_t rate;
            uint64_t nf;
            const char *err;
            if (k == 0 && j == 0) {   /* bad DSF headers: a sample count that wraps, a huge fmt length */
                static const uint64_t bad[][2] = { { 64, 0xFFFFFFFFFFFFFFF9ull }, { 64, 0x8000000000000000ull }, { 32, 0xFFFFFFFFFFFFFFF0ull } };
                for (int b = 0; b < 3; b++) {
                    uint8_t *h = malloc(n);
                    if (!h) die("memory");
                    memcpy(h, buf, n);
                    for (int i = 0; i < 8; i++) h[bad[b][0] + i] = (uint8_t)(bad[b][1] >> (8 * i));
                    eta_dec *x = eta_dec_open(h, n, &ph, &rate, &nf, &err);
                    if (x) { fprintf(stderr, "FAIL DSF: bad header %d accepted\n", b); return 1; }   /* refused: it freed h */
                }
            }
            eta_dec *d = eta_dec_open(buf, n, &ph, &rate, &nf, &err);
            if (!d) { fprintf(stderr, "FAIL %s: %s\n", kinds[k], err); return 1; }
            uint64_t want = (uint64_t)(0.5 * fs[j] / 32);
            if (ph != ETA_PHYS_DSD32 || rate != fs[j] / 32 || nf != want) { fprintf(stderr, "FAIL %s: format\n", kinds[k]); return 1; }
            uint8_t *w = malloc(nf * 8), *g = malloc(nf * 12 + 64);
            eta_ts ts = { 3, 0, 32 };
            if (!w || !g || eta_ts_fill(&ts, ETA_FMT_DSD_U32_BE, 0, (uint32_t)nf, w)) die("test signal");
            if (eta_dec_read(d, g, (uint32_t)nf + 100) != nf || memcmp(w, g, nf * 8)) { fprintf(stderr, "FAIL %s: DSD words\n", kinds[k]); return 1; }
            if (eta_dec_seek(d, 5000) || eta_dec_read(d, g, 10) != 10 || memcmp(g, w + 5000 * 8, 80)) { fprintf(stderr, "FAIL %s: seek\n", kinds[k]); return 1; }
            eta_dec_set_dop(d);
            if (eta_dec_seek(d, 0) || eta_dec_read(d, g, (uint32_t)nf * 2 + 7) != nf * 2) { fprintf(stderr, "FAIL %s: DoP length\n", kinds[k]); return 1; }
            for (uint64_t f = 0; f < nf * 2; f++)
                for (int c = 0; c < 2; c++) {
                    const uint8_t *s = g + f * 6 + c * 3, *wd = w + (f / 2) * 8 + c * 4 + (f & 1) * 2;
                    if (s[2] != (f & 1 ? 0xFA : 0x05) || s[1] != wd[0] || s[0] != wd[1]) { fprintf(stderr, "FAIL %s: DoP frame %llu\n", kinds[k], (unsigned long long)f); return 1; }
                }
            free(w);
            free(g);
            eta_dec_close(d);
        }
    remove(path);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "pcm")) return pcm(argv[2], argv[3], atoi(argv[4]));
    if (argc == 3 && !strcmp(argv[1], "dsd")) return dsd(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "refuse")) return refuse(argv[2]);
    if (argc == 7 && !strcmp(argv[1], "make")) return make(atoi(argv[2]), (uint32_t)strtoul(argv[3], 0, 10), strtoull(argv[4], 0, 10), argv[5], argv[6]);
    if (argc == 4 && !strcmp(argv[1], "check")) return check(argv[2], argv[3]);
    if (argc == 4 && !strcmp(argv[1], "damage")) return damage(argv[2], strtoull(argv[3], 0, 10));
    fprintf(stderr, "usage: see tests/test_decode.c\n");
    return 2;
}
