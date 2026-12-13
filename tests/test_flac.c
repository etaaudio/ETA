/* common/eta_flac.c against the reference encoder (tests/flac_test.sh). SPDX-License-Identifier: MIT
 *
 *   test_flac make <bits> <frames> <seed> <out.wav> <out.raw>   test audio: a WAV for `flac` to encode, and its
 *                                                                samples (int32 LE, interleaved) to compare with
 *   test_flac check <file.flac> <ref.raw>                        decode: every sample exact, also after seeks
 *   test_flac damage <file.flac> <seed>                          flip bytes: no crash, decoding carries on
 *
 * The audio goes through every kind of subframe: silence (constant), the same on both channels (side
 * = 0), full-scale noise (verbatim), quiet tones (fixed and LPC predictors) and samples whose low bits
 * are zero (wasted bits). */
#include "eta_flac.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t rng;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)(rng >> 16); }

static void die(const char *why) { fprintf(stderr, "test_flac: %s\n", why); exit(1); }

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

int main(int argc, char **argv)
{
    if (argc == 7 && !strcmp(argv[1], "make")) return make(atoi(argv[2]), (uint32_t)strtoul(argv[3], 0, 10), strtoull(argv[4], 0, 10), argv[5], argv[6]);
    if (argc == 4 && !strcmp(argv[1], "check")) return check(argv[2], argv[3]);
    if (argc == 4 && !strcmp(argv[1], "damage")) return damage(argv[2], strtoull(argv[3], 0, 10));
    fprintf(stderr, "usage: see tests/test_flac.c\n");
    return 2;
}
