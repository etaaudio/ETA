/* common/eta_flac.c and eta_decode.c against the reference encoder (tests/decode_test.sh).
 * SPDX-License-Identifier: MIT
 *
 *   test_decode make <bits> <frames> <seed> <out.wav> <out.raw>   test audio: a WAV for `flac` to encode, and its
 *                                                                samples (int32 LE, interleaved) to compare with
 *   test_decode check <file.flac> <ref.raw>                        decode: every sample exact, also after seeks
 *   test_decode damage <file.flac> <seed>                          flip bytes: no crash, decoding carries on
 *   test_decode pcm <file> <ref.raw> <bits>                        eta_dec (FLAC, WAV, AIFF): ETA's format, exact
 *   test_decode topcm                                              eta_dec: DSD as PCM: levels, nothing folded back, seeks
 *   test_decode dsd <eta-mkfile>                                   eta_dec (DSF, DFF): the exact DSD words, and DoP
 *   test_decode pieces <eta-mkfile>                                eta_dec_open_part: as the whole file
 *   test_decode refuse <file>                                      eta_dec refuses it (float, mono, ...)
 *
 * The audio goes through every kind of subframe: silence (constant), the same on both channels (side
 * = 0), full-scale noise (verbatim), quiet tones (fixed and LPC predictors) and samples whose low bits
 * are zero (wasted bits). */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* ftruncate, nanosleep */
#endif
#include "eta_decode.h"
#include "eta_flac.h"
#include "eta_testsignal.h"
#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/uio.h>
#include <unistd.h>
#include <fcntl.h>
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
    int32_t *ref = malloc(sizeof *ref * 2 * total), one[2];
    if (!ref || eta_flac_read(&f, ref, (uint32_t)total) != total) die("reference");
    eta_flac_close(&f);
    /* one frame damaged: a jump into it goes on right after it, as playing does; every other one is exact */
    buf[n / 2] ^= 0x10;
    if ((err = eta_flac_open(&f, buf, n))) die(err);
    int into = 0;
    for (uint64_t at = 0; at < total; at += 97) {
        int no = eta_flac_seek(&f, at);
        uint64_t goes_on = f.blk_start + f.blk_i;
        if (no || eta_flac_read(&f, one, 1) != 1 || goes_on < at || goes_on - at > f.max_block || memcmp(one, ref + 2 * goes_on, 8)) {
            fprintf(stderr, "FAIL %s: seek to %" PRIu64 " with a damaged frame in the file: %s, goes on at %" PRIu64 "\n", flac, at, no ? "refused" : "accepted", goes_on);
            return 1;
        }
        into += goes_on != at;
    }
    if (!into) { fprintf(stderr, "FAIL %s: no seek met the damaged frame\n", flac); return 1; }
    eta_flac_close(&f);
    free(ref);
    buf[n / 2] ^= 0x10;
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

/* A long DSD file loaded while it is read, against the whole file: what is ready is the same, also after seeks;
 * read too fast it has silence in it and goes on where it was; and it ends early when the file can't be read any more. */
static bool at_once(void) { return true; }
static void rest(void) { nanosleep(&(struct timespec){ 0, 2000000 }, NULL); }

/* The loader's reads, in place of the system's: while the disk is away, each one fails after that many ms. */
static _Atomic int away, failed;
#ifdef __APPLE__
ssize_t pread(int fd, void *to, size_t n, off_t at)
#else
ssize_t pread64(int fd, void *to, size_t n, off64_t at)
#endif
{
    int ms = away;
    if (!ms) return preadv(fd, &(struct iovec){ to, n }, 1, at);
    nanosleep(&(struct timespec){ 0, ms * 1000000L }, NULL);
    failed++;
    errno = EIO;
    return -1;
}
/* The rest of d from frame `at` on, as fast as it is loaded: 0, or why it isn't the whole file's. */
static const char *to_the_end(eta_dec *d, const uint8_t *a, uint64_t at, uint64_t nf, uint32_t bpf, uint8_t *b)
{
    for (uint32_t k; at < nf; at += k) {
        uint32_t can = eta_dec_ready(d), ask = can < 8192 ? can : 8192;
        if (!ask) { rest(); k = 0; continue; }
        k = eta_dec_read(d, b, ask);
        if (memcmp(b, a + at * bpf, (size_t)k * bpf)) return "not as the whole file";
        if (k < ask && at + k != nf) return "ends early";
    }
    return NULL;
}
static int pieces(const char *mk)
{
    char path[512], cmd[1200];
    snprintf(path, sizeof path, "%s/eta-pieces-test", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    for (int form = 0; form < 6; form++) {   /* DSF, DFF; native, DoP, PCM */
        snprintf(cmd, sizeof cmd, "'%s' --format %s --rate 2822400 --seconds 12 --seed 5 --out '%s' >/dev/null", mk, form & 1 ? "DFF" : "DSF", path);
        if (system(cmd)) die("eta-mkfile failed");
        #define BAD(why) do { fprintf(stderr, "FAIL pieces, form %d: %s\n", form, why); return 1; } while (0)
        size_t n;
        uint8_t *all = slurp(path, &n);
        eta_phys ph;
        uint32_t rate, r2;
        uint64_t nf, n2;
        const char *err;
        int fd = open(path, O_RDWR), how = form / 2;
        eta_dec *w = eta_dec_open(all, n, &ph, &rate, &nf, &err), *d = eta_dec_open_part(fd, &ph, &r2, &n2, &err, NULL);
        if (!w || !d || ph != ETA_PHYS_DSD32 || r2 != rate || n2 != nf) BAD("open");
        uint32_t bpf = how ? 6 : 8;
        if (how == 1) { eta_dec_set_dop(w); eta_dec_set_dop(d); nf *= 2; }
        if (how == 2) { if (!eta_dec_set_pcm(w, ETA_PHYS_S24_3, 88200, false) || !eta_dec_set_pcm(d, ETA_PHYS_S24_3, 88200, false)) BAD("PCM"); }
        uint8_t *a = malloc((nf + 64) * bpf), *b = malloc(8192 * 8);
        if (!a || !b) die("memory");
        nf = eta_dec_read(w, a, (uint32_t)nf + 50);
        uint64_t to[] = { 0, nf / 2, 100, nf - 5000, nf / 3, nf / 3 + 9000 };
        for (int s = 0; s < 6; s++) {   /* only what is ready */
            if (eta_dec_seek(d, to[s])) BAD("seek");
            uint64_t at = to[s], end = s ? at + 90000 : nf;
            for (uint32_t k; at < end; at += k) {
                uint32_t can = eta_dec_ready(d), ask = can < 8192 ? can : 8192;
                if (!ask) { rest(); k = 0; continue; }
                k = eta_dec_read(d, b, ask);
                if (memcmp(b, a + at * bpf, (size_t)k * bpf)) BAD("not as the whole file");
                if (k < ask) { if (at + k != nf) BAD("ends early"); break; }
            }
        }
        uint64_t quiet = 0;
        for (int tries = 0; tries < 50 && !quiet; tries++) {   /* faster than it loads, unless this thread had to wait */
            eta_dec_seek(d, 0);
            while (!eta_dec_ready(d)) rest();   /* what was loaded is gone */
            if (eta_dec_seek(d, nf / 2)) BAD("seek");
            uint64_t at = nf / 2;
            uint8_t mark = 0;
            for (uint32_t k = 8192; k == 8192;) {
                k = eta_dec_read(d, b, 8192);
                for (uint32_t i = 0; i < k; i++) {
                    const uint8_t *f = b + i * bpf;
                    if (at < nf && !memcmp(f, a + at * bpf, how == 1 ? 2 : bpf)) at++;
                    else {
                        for (uint32_t j = 0; j < bpf; j++) if (how == 1 ? j % 3 < 2 && f[j] != 0x69 : f[j] != (how ? 0 : 0x69)) BAD("neither music nor silence");
                        quiet++;
                    }
                    if (how == 1) { if (f[2] != f[5] || f[2] == mark || (f[2] != 0x05 && f[2] != 0xFA)) BAD("DoP markers"); mark = f[2]; }
                }
            }
            if (at != nf) BAD("music is missing");
        }
        if (!quiet) BAD("no silence");
        eta_dec_close(d);
        if (!(d = eta_dec_open_part(fd, &ph, &r2, &n2, &err, at_once))) BAD("open again");
        eta_dec_close(d);   /* before it is loaded */
        if (!form) {   /* a network disk */
            if (!(d = eta_dec_open_part(fd, &ph, &r2, &n2, &err, NULL))) BAD("open again");
            away = 1;
            if (eta_dec_read(d, b, 8192) != 8192) BAD("what is loaded");
            for (int t = 0; t < 400; t++) rest();   /* longer than the loader waits */
            if (!failed) BAD("the disk wasn't asked");
            away = 0;   /* it is back before what is loaded has been played */
            for (int t = 0; t < 150; t++) rest();
            const char *why = to_the_end(d, a, 8192, nf, bpf, b);
            if (why) { fprintf(stderr, "FAIL pieces: the disk was away, and is back: %s\n", why); return 1; }
            away = 400;   /* longer than the loader waits */
            if (eta_dec_seek(d, 100)) BAD("seek");
            for (failed = 0; !eta_dec_ready(d);) rest();
            if (failed > 2) { fprintf(stderr, "FAIL pieces: reads that fail after 400 ms: it gave up after %d of them, not after 300 ms\n", failed); return 1; }
            if (eta_dec_read(d, b, 100)) BAD("a disk that is away");
            away = 0;
            eta_dec_close(d);
        }
        if (!(d = eta_dec_open_part(fd, &ph, &r2, &n2, &err, NULL)) || ftruncate(fd, (off_t)n / 2)) BAD("open again");
        uint64_t got = 0;
        for (uint32_t k, tries = 0; tries < 5000; got += k) {
            uint32_t can = eta_dec_ready(d), ask = can < 1000 ? can : 1000;
            if (!ask) { rest(); tries++; k = 0; continue; }
            if ((k = eta_dec_read(d, b, ask)) < ask) { got += k; break; }
        }
        if (got * 8 < n / 3 || got * 8 > n / 2) BAD("a file that is gone");
        eta_dec_close(d);
        eta_dec_close(w);
        close(fd);
        free(a); free(b);
    }
    eta_dec_queue = false;
    int fd = open(path, O_RDONLY);
    eta_phys ph; uint32_t rate; uint64_t nf; const char *err;
    if (eta_dec_open_part(fd, &ph, &rate, &nf, &err, NULL) || err) die("the setting is off");
    close(fd);
    remove(path);
    return 0;
}

/* A tone as DSD (a plain modulator of the second order), as PCM again */
static double part(const uint8_t *g, uint32_t w, uint32_t n, double hz, uint32_t rate)
{
    double a = 0, b = 0, sum = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t u = 0;
        for (uint32_t k = 0; k < w; k++) u |= (uint32_t)g[2 * w * i + k] << (32 - 8 * w + 8 * k);
        double x = (int32_t)u / 2147483648.0, t = 2 * 3.14159265358979323846 * hz * i / rate, h = 0.5 - 0.5 * cos(2 * 3.14159265358979323846 * (i + 0.5) / n);
        a += h * x * cos(t); b += h * x * sin(t); sum += h;
    }
    return 20 * log10(2 * sqrt(a * a + b * b) / sum + 1e-12);
}
static int to_pcm(void)
{
    enum { SKIP = 4096 };
    for (int kind = 0; kind < 3; kind++)          /* DSF with either bit first, DFF */
        for (uint32_t fs = 2822400; fs <= 12288000; fs = fs == 2822400 ? 11289600 : fs == 11289600 ? 12288000 : 99999999)
            for (int form = 0; form < 4; form++) {
                uint32_t bytes = fs / 8 / 4 / 4096 * 4096, base = fs % 48000 ? 44100 : 48000, rate = form & 1 ? base : 2 * base, w = form & 2 ? 2 : 3;
                eta_phys p = w == 2 ? ETA_PHYS_S16 : ETA_PHYS_S24_3, ph;
                size_t head = kind == 2 ? 16 + 12 + 4 + 16 + 16 + 24 + 12 : 92;
                uint8_t *f = calloc(1, head + 2 * bytes);
                if (!f) die("memory");
                #define LE(at, v, n) for (int q_ = 0; q_ < (n); q_++) f[(at) + q_] = (uint8_t)((uint64_t)(v) >> 8 * q_)
                #define BE(at, v, n) for (int q_ = 0; q_ < (n); q_++) f[(at) + q_] = (uint8_t)((uint64_t)(v) >> 8 * ((n) - 1 - q_))
                if (kind < 2) {
                    memcpy(f, "DSD ", 4); LE(4, 28, 8); memcpy(f + 28, "fmt ", 4); LE(32, 52, 8); LE(40, 1, 4); LE(48, 2, 4); LE(52, 2, 4); LE(56, fs, 4);
                    LE(60, kind ? 8 : 1, 4); LE(64, (uint64_t)bytes * 8, 8); LE(72, 4096, 4); memcpy(f + 80, "data", 4); LE(84, 12 + 2 * (uint64_t)bytes, 8);
                } else {
                    memcpy(f, "FRM8", 4); memcpy(f + 12, "DSD ", 4); memcpy(f + 16, "PROP", 4); BE(20, 60, 8); memcpy(f + 28, "SND ", 4);
                    memcpy(f + 32, "FS  ", 4); BE(36, 4, 8); BE(44, fs, 4); memcpy(f + 48, "CHNL", 4); BE(52, 4, 8); BE(60, 2, 2);
                    memcpy(f + 64, "CMPR", 4); BE(68, 12, 8); memcpy(f + 76, "DSD ", 4); memcpy(f + 88, "DSD ", 4); BE(92, 2 * (uint64_t)bytes, 8);
                }
                /* left: 1 kHz at -12 dB and 30 kHz at -20, which 44.1 kHz can't hold; right: 19 kHz at -12 dB */
                for (int c = 0; c < 2; c++) {
                    double i1 = 0, i2 = 0;
                    for (uint32_t i = 0; i < bytes * 8; i++) {
                        double t = 2 * 3.14159265358979323846 * i / fs, x = c ? 0.25 * sin(19000 * t) : 0.25 * sin(1000 * t) + 0.1 * sin(30000 * t), y = i2 >= 0 ? 1 : -1;
                        i1 += x - y; i2 += i1 - y;
                        uint32_t k = i / 8, bit = kind ? 7 - i % 8 : i % 8;
                        if (y > 0) f[kind == 2 ? head + 2 * k + (uint32_t)c : head + k / 4096 * 8192 + (uint32_t)c * 4096 + k % 4096] |= (uint8_t)(1 << bit);
                    }
                }
                uint32_t r;
                uint64_t nf;
                const char *err;
                eta_dec *d = eta_dec_open(f, head + 2 * bytes, &ph, &r, &nf, &err);
                if (!d) { fprintf(stderr, "FAIL DSD to PCM: %s\n", err); return 1; }
                if (eta_dec_set_pcm(d, p, 32000, false) || !eta_dec_set_pcm(d, p, rate, form == 2)) die("DSD to PCM");
                uint32_t n = (uint32_t)(nf * rate / r), got;
                uint8_t *g = malloc((n + 9) * 2 * w), *g1 = malloc(2 * w * 100);
                if (!g || !g1) die("memory");
                if ((got = eta_dec_read(d, g, n + 9)) != n) { fprintf(stderr, "FAIL DSD to PCM: %u frames, not %u\n", got, n); return 1; }
                const uint8_t *m = g + 2 * w * SKIP / 8;
                uint32_t len = n - SKIP / 4;
                double one = part(m, w, len, 1000, rate), high = part(m + w, w, len, 19000, rate), up = rate == base ? -200 : part(m, w, len, 30000, rate), most = -200;
                for (double hz = 2500; hz < 20000; hz += 100) { double v = part(m, w, len, hz, rate); if (v > most) most = v; }   /* 30 kHz would come back at 14.1 (18) */
                if (fabs(one + 12.04) > 0.02 || fabs(high + 12.04) > 0.02 || (rate != base && fabs(up + 20) > 3) || most > -98) {
                    fprintf(stderr, "FAIL DSD to PCM, kind %d, %u to %u Hz, %u bits: 1 kHz %.2f, 19 kHz %.2f, 30 kHz %.2f, others %.1f dB\n", kind, fs, rate, 8 * w, one, high, up, most);
                    return 1;
                }
                if (form != 2) for (uint32_t at = n - 100, j = 0; j < 40; j++, at = (at * 7919u + 13) % (n - 100))   /* from anywhere the same */
                    if (eta_dec_seek(d, at) || eta_dec_read(d, g1, 100) != 100 || memcmp(g1, g + 2 * w * (size_t)at, 200 * w)) { fprintf(stderr, "FAIL DSD to PCM: from frame %u\n", at); return 1; }
                free(g); free(g1);
                eta_dec_close(d);
            }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "topcm")) return to_pcm();
    if (argc == 5 && !strcmp(argv[1], "pcm")) return pcm(argv[2], argv[3], atoi(argv[4]));
    if (argc == 3 && !strcmp(argv[1], "dsd")) return dsd(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "pieces")) return pieces(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "refuse")) return refuse(argv[2]);
    if (argc == 7 && !strcmp(argv[1], "make")) return make(atoi(argv[2]), (uint32_t)strtoul(argv[3], 0, 10), strtoull(argv[4], 0, 10), argv[5], argv[6]);
    if (argc == 4 && !strcmp(argv[1], "check")) return check(argv[2], argv[3]);
    if (argc == 4 && !strcmp(argv[1], "damage")) return damage(argv[2], strtoull(argv[3], 0, 10));
    fprintf(stderr, "usage: see tests/test_decode.c\n");
    return 2;
}
