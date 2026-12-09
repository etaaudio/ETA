/* decode.c: lossless files decode to exactly the samples that went in. SPDX-License-Identifier: MIT
 * A test-signal WAV (16- and 24-bit) is converted with macOS's afconvert to FLAC, ALAC, AIFF and
 * CAF; each decodes back byte for byte. MP3/AAC-style lossy input is refused. */
#define _DARWIN_C_SOURCE
#include "etad.h"
#include "eta_testsignal.h"
#include <assert.h>
#include <fcntl.h>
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
    dec *d = dec_open(open(path, O_RDONLY), &phys, &r, &frames, &err);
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

int main(void)
{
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
    /* lossy: refused */
    snprintf(out, sizeof out, "%s/t.m4a", dir);
    snprintf(cmd, sizeof cmd, "afconvert -f m4af -d aac '%s/t16.wav' '%s'", dir, out);
    run(cmd);
    uint32_t phys, r;
    uint64_t frames;
    const char *err;
    assert(!dec_open(open(out, O_RDONLY), &phys, &r, &frames, &err) && strstr(err, "lossless"));
    printf("ok   AAC refused: %s\nall passed\n", err);
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    run(cmd);
    return 0;
}
