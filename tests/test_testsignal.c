/* Design item 58 (test-signal part). SPDX-License-Identifier: MIT
 * Build: see tests/run.sh */
#include "eta_testsignal.h"
#include "eta_format.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define SIG   5000
#define TOTAL (ETA_TS_PREAMBLE + SIG)
#define LEAD  300   /* leading silence */

static uint8_t stream[(LEAD + TOTAL) * 8], phys[(LEAD + TOTAL) * 8];

/* Feed `buf` to sync in 37-frame chunks from frame `from`; return the absolute
 * frame where the signal starts. */
static int64_t lock(eta_format f, const uint8_t *buf, uint32_t from, uint32_t frames, eta_ts *got)
{
    eta_ts_sync_state s = { { 0 }, 0 };
    uint16_t bpf = eta_bytes_per_frame(f);
    for (uint32_t at = from; at < frames; at += 37) {
        uint32_t n = frames - at < 37 ? frames - at : 37;
        int64_t off = eta_ts_sync(&s, f, buf + (size_t)at * bpf, n, got);
        if (off >= 0) return at + off;
    }
    return -1;
}

/* Fill, lock, check for every container and every source depth it can hold. */
static void round_trip(void)
{
    static const eta_format fs[] = { ETA_FMT_S16_LE, ETA_FMT_S24_3LE, ETA_FMT_S24_LE, ETA_FMT_S32_LE };
    static const uint8_t bits[] = { 16, 24, 32 };
    for (size_t i = 0; i < 4; i++)
        for (size_t b = 0; b < 3; b++) {
            eta_format f = fs[i];
            uint16_t bpf = eta_bytes_per_frame(f);
            eta_ts t = { 0x0123456789ABCDEFull + b, 12345 + i, bits[b] }, got;
            memset(stream, 0, sizeof stream);
            int r = eta_ts_fill(&t, f, 0, TOTAL, stream + LEAD * bpf);
            if (bits[b] > (f == ETA_FMT_S16_LE ? 16 : f == ETA_FMT_S32_LE ? 32 : 24)) { assert(r == -ETA_EFORMAT); continue; }
            assert(r == 0);
            int64_t at = lock(f, stream, 0, LEAD + TOTAL, &got);
            assert(at == LEAD + ETA_TS_PREAMBLE);
            assert(got.seed == t.seed && got.start == t.start && got.bits == t.bits);
            assert(eta_ts_check(&got, f, got.start, stream + at * bpf, SIG, NULL) == 0);
            /* lock mid-preamble, as if the first 500 frames were lost */
            assert(lock(f, stream, LEAD + 500, LEAD + TOTAL, &got) == LEAD + ETA_TS_PREAMBLE);
            /* fill in pieces equals fill in one go */
            static uint8_t piece[TOTAL * 8];
            for (uint32_t p = 0; p < TOTAL; p += 333)
                eta_ts_fill(&t, f, p, TOTAL - p < 333 ? TOTAL - p : 333, piece + (size_t)p * bpf);
            assert(!memcmp(piece, stream + LEAD * bpf, (size_t)TOTAL * bpf));
        }
}

/* A 16- or 24-bit source through the real converter into wider containers. */
static void padded(void)
{
    static const struct { eta_phys p; uint8_t bits; eta_format src, wire; } c[] = {
        { ETA_PHYS_S16,   16, ETA_FMT_S16_LE,  ETA_FMT_S32_LE },
        { ETA_PHYS_S16,   16, ETA_FMT_S16_LE,  ETA_FMT_S24_3LE },
        { ETA_PHYS_S24_3, 24, ETA_FMT_S24_3LE, ETA_FMT_S32_LE },
        { ETA_PHYS_S24_3, 24, ETA_FMT_S24_3LE, ETA_FMT_S24_LE },
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        eta_ts t = { 42, 0, c[i].bits }, got;
        assert(eta_ts_fill(&t, c[i].src, 0, TOTAL, phys) == 0);
        assert(eta_convert(c[i].p, c[i].wire, phys, stream, TOTAL) == 0);
        uint16_t bpf = eta_bytes_per_frame(c[i].wire);
        int64_t at = lock(c[i].wire, stream, 0, TOTAL, &got);
        assert(at == ETA_TS_PREAMBLE && got.bits == c[i].bits);
        assert(eta_ts_check(&got, c[i].wire, 0, stream + at * bpf, SIG, NULL) == 0);
    }
}

/* One flipped bit is caught, even in the zero padding. */
static void mismatch(void)
{
    eta_ts t = { 7, 100, 16 }, got;
    eta_mismatch m;
    assert(eta_ts_fill(&t, ETA_FMT_S32_LE, 0, TOTAL, stream) == 0);
    uint8_t *sig = stream + ETA_TS_PREAMBLE * 8;
    sig[1000 * 8 + 4] ^= 0x01;                /* frame 1000, right channel, padding byte */
    assert(eta_ts_check(&t, ETA_FMT_S32_LE, 100, sig, SIG, &m) == 1);
    assert(m.index == 1100 && m.channel == 1 && m.got[0] == (m.expected[0] ^ 1));
    sig[2000 * 8 + 3] ^= 0x80;                /* frame 2000, left, sign bit */
    assert(eta_ts_check(&t, ETA_FMT_S32_LE, 100, sig, SIG, &m) == 2 && m.index == 1100);
    /* wrong index: almost everything mismatches */
    assert(eta_ts_check(&t, ETA_FMT_S32_LE, 101, sig, SIG, NULL) > SIG);
    /* a corrupted preamble word never locks, all 64 copies broken */
    for (uint32_t k = 3; k < ETA_TS_PREAMBLE; k += 16) stream[k * 8 + 4 + 2] ^= 0x10;
    assert(lock(ETA_FMT_S32_LE, stream, 0, TOTAL, &got) == -1);
    /* native DSD: the 32-bit signal in DSD words, both byte orders, locks and checks clean; the converter's
     * DSD32 -> DSD_U32_LE byte swap gives exactly the LE signal */
    eta_ts d = { 9, 0, 32 };
    assert(eta_ts_fill(&d, ETA_FMT_DSD_U32_BE, 0, TOTAL, phys) == 0);
    for (int k = 0; k < 2; k++) {
        eta_format f = k ? ETA_FMT_DSD_U32_LE : ETA_FMT_DSD_U32_BE;
        assert(eta_convert(ETA_PHYS_DSD32, f, phys, stream, TOTAL) == 0);
        assert(lock(f, stream, 0, TOTAL, &got) == ETA_TS_PREAMBLE && got.seed == 9 && got.bits == 32);
        assert(eta_ts_check(&d, f, 0, stream + ETA_TS_PREAMBLE * 8, SIG, NULL) == 0);
    }
    assert(eta_convert(ETA_PHYS_DSD32, ETA_FMT_S32_LE, phys, stream, 1) == -ETA_EFORMAT);   /* never DSD as PCM */
}

int main(void)
{
    round_trip();
    printf("ok   fill, sync and check in every container and depth\n");
    padded();
    printf("ok   zero-padded wire formats against 16- and 24-bit sources\n");
    mismatch();
    printf("ok   single-bit errors found, bad preamble refused\nall passed\n");
    return 0;
}
