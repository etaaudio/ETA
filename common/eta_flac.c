/* FLAC decoding from memory (eta_flac.h). SPDX-License-Identifier: MIT
 *
 * Follows RFC 9639 (FLAC): STREAMINFO, frames with fixed or variable block sizes, constant,
 * verbatim, fixed and LPC subframes, Rice-coded residuals (with escapes), wasted bits, and
 * left/side, side/right and mid/side stereo. Up to 32 bits per sample; a 32-bit side
 * channel has 33, so subframes decode to 64 bits.
 * ponytail: a plain bit reader that loads 8 bytes per read: 430x real time for 44.1 kHz/16-bit
 * on an Apple M-series Mac (measured). A cached-word reader is the upgrade if a Pi 3 at
 * 192 kHz/24-bit ever falls behind. */
#include "eta_flac.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

/* ---- bits ---- */

typedef struct { const uint8_t *p; size_t n, i; } br;   /* n bytes; i = next bit */

static bool br_over(const br *b) { return b->i > b->n * 8; }

static uint32_t br_bits(br *b, unsigned k)   /* k <= 32 */
{
    if (!k) return 0;
    size_t at = b->i >> 3;
    uint64_t v = 0;
    for (int j = 0; j < 8; j++) v = v << 8 | (at + (size_t)j < b->n ? b->p[at + (size_t)j] : 0);
    v <<= b->i & 7;
    b->i += k;
    return (uint32_t)(v >> (64 - k));
}

static int64_t br_sbits(br *b, unsigned k)   /* k <= 33 */
{
    if (!k) return 0;
    uint64_t v = k > 32 ? (uint64_t)br_bits(b, k - 32) << 32 | br_bits(b, 32) : br_bits(b, k);
    uint64_t sign = 1ull << (k - 1);
    return (int64_t)(v ^ sign) - (int64_t)sign;
}

static uint32_t br_unary(br *b)   /* zeros before the next 1 */
{
    uint32_t q = 0;
    for (;;) {
        size_t at = b->i >> 3;
        if (at >= b->n) { b->i = b->n * 8 + 1; return 0; }
        unsigned off = b->i & 7;
        uint8_t x = (uint8_t)(b->p[at] << off);
        if (x) {
            unsigned z = (unsigned)__builtin_clz(x) - 24;
            b->i += z + 1;
            return q + z;
        }
        q += 8 - off;
        b->i += 8 - off;
    }
}

/* ---- checksums ---- */

static uint8_t crc8(const uint8_t *p, size_t n)   /* x^8 + x^2 + x + 1 */
{
    uint8_t c = 0;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (uint8_t)(c & 0x80 ? c << 1 ^ 0x07 : c << 1); }
    return c;
}

static uint16_t crc16(const uint8_t *p, size_t n)   /* x^16 + x^15 + x^2 + 1 */
{
    static uint16_t t[256];
    if (!t[1])
        for (int i = 0; i < 256; i++) {
            uint16_t c = (uint16_t)(i << 8);
            for (int k = 0; k < 8; k++) c = (uint16_t)(c & 0x8000 ? c << 1 ^ 0x8005 : c << 1);
            t[i] = c;
        }
    uint16_t c = 0;
    while (n--) c = (uint16_t)(c << 8 ^ t[(c >> 8) ^ *p++]);
    return c;
}

/* ---- frame headers ---- */

typedef struct { uint32_t block, chan; uint64_t num; bool variable; size_t len; } fhead;

/* A frame header at p (n bytes left) that fits this stream: its length, or 0. */
static size_t head(const eta_flac *f, const uint8_t *p, size_t n, fhead *h)
{
    if (n < 6 || p[0] != 0xFF || (p[1] & 0xFE) != 0xF8) return 0;
    unsigned bs = p[2] >> 4, rc = p[2] & 15, ch = p[3] >> 4, ss = p[3] >> 1 & 7;
    if (!bs || rc == 15 || ch > 10 || ss == 3 || p[3] & 1) return 0;
    h->variable = p[1] & 1;
    size_t i = 4;
    /* the frame (fixed) or sample (variable) number, UTF-8 style, up to 36 bits */
    uint8_t c = p[i++];
    int more = c < 0x80 ? 0 : c >= 0xC0 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF8 ? 3
             : c >= 0xF8 && c < 0xFC ? 4 : c >= 0xFC && c < 0xFE ? 5 : c == 0xFE ? 6 : -1;
    if (more < 0 || i + (size_t)more + 3 > n) return 0;
    uint64_t v = more ? c & (0x7F >> (more + 1)) : c;
    for (int k = 0; k < more; k++) {
        if ((p[i] & 0xC0) != 0x80) return 0;
        v = v << 6 | (p[i++] & 0x3F);
    }
    h->num = v;
    if (i + 5 > n) return 0;   /* room for the longest block size, rate and CRC fields */
    if (bs == 1) h->block = 192;
    else if (bs <= 5) h->block = 576u << (bs - 2);
    else if (bs == 6) h->block = p[i++] + 1u;
    else if (bs == 7) { h->block = ((uint32_t)p[i] << 8 | p[i + 1]) + 1u; i += 2; }
    else h->block = 256u << (bs - 8);
    static const uint32_t rates[12] = { 0, 88200, 176400, 192000, 8000, 16000, 22050, 24000, 32000, 44100, 48000, 96000 };
    uint32_t rate = rc < 12 ? rates[rc] : 0;
    if (rc == 12) rate = p[i++] * 1000u;
    else if (rc == 13) { rate = (uint32_t)p[i] << 8 | p[i + 1]; i += 2; }
    else if (rc == 14) { rate = ((uint32_t)p[i] << 8 | p[i + 1]) * 10u; i += 2; }
    if (i >= n || crc8(p, i) != p[i]) return 0;
    static const uint32_t sizes[8] = { 0, 8, 12, 0, 16, 20, 24, 32 };
    if ((rc && rate != f->rate) || (ss && sizes[ss] != f->bits)) return 0;   /* the stream doesn't change format */
    if ((ch < 8 ? ch + 1 : 2) != f->channels || h->block > f->max_block) return 0;
    h->chan = ch;
    h->len = i + 1;
    return h->len;
}

/* The first sample of a frame. */
static uint64_t head_sample(const eta_flac *f, const fhead *h)
{
    return h->variable ? h->num : h->num * f->fixed_block;
}

/* ---- subframes ---- */

static bool residual(br *b, int64_t *out, uint32_t block, uint32_t order)
{
    unsigned method = br_bits(b, 2);
    if (method > 1) return false;
    unsigned pbits = method ? 5 : 4, escape = method ? 31 : 15, porder = br_bits(b, 4);
    uint32_t parts = 1u << porder, per = block >> porder;
    if (per << porder != block || per < order) return false;
    uint32_t i = order;
    for (uint32_t pt = 0; pt < parts; pt++) {
        uint32_t end = (pt + 1) * per;
        unsigned k = br_bits(b, pbits);
        if (k == escape) {
            unsigned raw = br_bits(b, 5);
            for (; i < end; i++) out[i] = br_sbits(b, raw);
        } else {
            for (; i < end; i++) {
                uint64_t u = (uint64_t)br_unary(b) << k | br_bits(b, k);
                out[i] = (int64_t)(u >> 1) ^ -(int64_t)(u & 1);
            }
        }
        if (br_over(b)) return false;
    }
    return true;
}

static bool subframe(br *b, int64_t *s, uint32_t block, unsigned bps)
{
    if (br_bits(b, 1)) return false;   /* padding bit */
    unsigned type = br_bits(b, 6), wasted = 0;
    if (br_bits(b, 1)) wasted = br_unary(b) + 1;
    if (wasted >= bps) return false;
    bps -= wasted;
    if (type == 0) {   /* constant */
        int64_t v = br_sbits(b, bps);
        for (uint32_t i = 0; i < block; i++) s[i] = v;
    } else if (type == 1) {   /* verbatim */
        for (uint32_t i = 0; i < block; i++) s[i] = br_sbits(b, bps);
    } else if (type >= 8 && type <= 12) {   /* fixed predictor, order 0-4 */
        uint32_t order = type - 8;
        if (order > block) return false;
        for (uint32_t i = 0; i < order; i++) s[i] = br_sbits(b, bps);
        if (!residual(b, s, block, order)) return false;
        static const int64_t fix[5][4] = { { 0 }, { 1 }, { 2, -1 }, { 3, -3, 1 }, { 4, -6, 4, -1 } };
        for (uint32_t i = order; i < block; i++) {
            uint64_t p = 0;   /* unsigned: a damaged frame wraps instead of overflowing; its CRC rejects it */
            for (uint32_t j = 0; j < order; j++) p += (uint64_t)fix[order][j] * (uint64_t)s[i - 1 - j];
            s[i] = (int64_t)((uint64_t)s[i] + p);
        }
    } else if (type >= 32) {   /* LPC, order 1-32 */
        uint32_t order = type - 31;
        if (order > block) return false;
        for (uint32_t i = 0; i < order; i++) s[i] = br_sbits(b, bps);
        unsigned prec = br_bits(b, 4) + 1;
        int64_t shift = br_sbits(b, 5);
        if (prec == 16 || shift < 0) return false;
        int32_t coef[32];
        for (uint32_t j = 0; j < order; j++) coef[j] = (int32_t)br_sbits(b, prec);
        if (!residual(b, s, block, order)) return false;
        for (uint32_t i = order; i < block; i++) {
            uint64_t sum = 0;
            for (uint32_t j = 0; j < order; j++) sum += (uint64_t)(int64_t)coef[j] * (uint64_t)s[i - 1 - j];
            s[i] = (int64_t)((uint64_t)s[i] + (uint64_t)((int64_t)sum >> shift));
        }
    } else {
        return false;   /* reserved */
    }
    if (wasted)
        for (uint32_t i = 0; i < block; i++) s[i] = (int64_t)((uint64_t)s[i] << wasted);
    return !br_over(b);
}

/* Decode the frame at f->pos into blk. true, or false when it's damaged (pos unchanged). */
static bool frame(eta_flac *f, fhead *h)
{
    const uint8_t *p = f->buf + f->pos;
    size_t n = f->size - f->pos;
    if (!head(f, p, n, h)) return false;
    br b = { p, n, h->len * 8 };
    int64_t *a = f->wide, *c = f->wide + f->max_block;
    unsigned bps = f->bits;
    bool ok;
    switch (h->chan) {
    case 8:  ok = subframe(&b, a, h->block, bps) && subframe(&b, c, h->block, bps + 1); break;      /* left, side */
    case 9:  ok = subframe(&b, a, h->block, bps + 1) && subframe(&b, c, h->block, bps); break;      /* side, right */
    case 10: ok = subframe(&b, a, h->block, bps) && subframe(&b, c, h->block, bps + 1); break;      /* mid, side */
    default: ok = subframe(&b, a, h->block, bps) && subframe(&b, c, h->block, bps); break;          /* left, right */
    }
    if (!ok) return false;
    size_t end = (b.i + 7) / 8;   /* zero padding to a byte, then CRC-16 of everything before it */
    if (end + 2 > n || crc16(p, end) != ((uint16_t)p[end] << 8 | p[end + 1])) return false;
    int32_t *l = f->blk, *r = f->blk + f->max_block;
    for (uint32_t i = 0; i < h->block; i++) {
        int64_t x = a[i], y = c[i], L, R;
        switch (h->chan) {
        case 8:  L = x; R = (int64_t)((uint64_t)x - (uint64_t)y); break;
        case 9:  L = (int64_t)((uint64_t)x + (uint64_t)y); R = y; break;
        case 10: {
            int64_t m = (int64_t)((uint64_t)x << 1) | (y & 1);
            L = (int64_t)((uint64_t)m + (uint64_t)y) >> 1;
            R = (int64_t)((uint64_t)m - (uint64_t)y) >> 1;
            break;
        }
        default: L = x; R = y; break;
        }
        l[i] = (int32_t)L;
        r[i] = (int32_t)R;
    }
    f->pos += end + 2;
    return true;
}

/* The next good frame at or after `from` (header checked), or SIZE_MAX. */
static size_t find(const eta_flac *f, size_t from, fhead *h)
{
    for (size_t i = from; i + 6 <= f->size; i++) {
        const uint8_t *q = memchr(f->buf + i, 0xFF, f->size - i);
        if (!q) break;
        i = (size_t)(q - f->buf);
        if (head(f, q, f->size - i, h)) return i;
    }
    return SIZE_MAX;
}

/* Decode the next frame into blk, skipping damaged ones. false at the end. */
static bool next_block(eta_flac *f)
{
    fhead h;
    while (f->pos < f->size) {
        size_t at = f->pos;
        if (frame(f, &h)) {
            f->blk_start = head_sample(f, &h);
            f->blk_n = h.block;
            f->blk_i = 0;
            return true;
        }
        size_t nx = find(f, at + 1, &h);
        if (nx == SIZE_MAX) break;
        f->damaged++;
        f->pos = nx;
    }
    f->pos = f->size;
    f->blk_n = f->blk_i = 0;   /* nothing left to read */
    return false;
}

/* ---- the file ---- */

static uint32_t be24(const uint8_t *p) { return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2]; }

const char *eta_flac_open(eta_flac *f, const uint8_t *buf, size_t size)
{
    memset(f, 0, sizeof *f);
    size_t i = 0;
    if (size >= 10 && !memcmp(buf, "ID3", 3)) {   /* an ID3v2 tag some taggers put first */
        i = 10 + ((size_t)(buf[6] & 0x7F) << 21 | (size_t)(buf[7] & 0x7F) << 14 | (size_t)(buf[8] & 0x7F) << 7 | (buf[9] & 0x7F));
        if (buf[5] & 0x10) i += 10;
    }
    if (i + 4 + 4 + 34 > size || memcmp(buf + i, "fLaC", 4)) return "not a FLAC file";
    i += 4;
    bool last = false, info = false;
    while (!last) {
        if (i + 4 > size) return "damaged FLAC header";
        last = buf[i] & 0x80;
        unsigned type = buf[i] & 0x7F;
        size_t len = be24(buf + i + 1);
        i += 4;
        if (len > size - i) return "damaged FLAC header";
        if (type == 0) {   /* STREAMINFO */
            const uint8_t *s = buf + i;
            if (len < 34) return "damaged FLAC header";
            f->max_block = (uint32_t)s[2] << 8 | s[3];
            f->rate = (uint32_t)s[10] << 12 | (uint32_t)s[11] << 4 | s[12] >> 4;
            f->channels = (s[12] >> 1 & 7) + 1u;
            f->bits = ((uint32_t)(s[12] & 1) << 4 | s[13] >> 4) + 1u;
            f->total = (uint64_t)(s[13] & 15) << 32 | (uint64_t)s[14] << 24 | (uint64_t)s[15] << 16 | (uint64_t)s[16] << 8 | s[17];
            info = true;
        } else if (!info) {
            return "damaged FLAC header";
        }
        i += len;
    }
    if (!f->rate) return "FLAC without a sample rate";
    if (f->channels != 2) return "not stereo";
    if (f->bits < 4 || f->max_block < 16) return "unusual FLAC";
    f->buf = buf;
    f->size = size;
    f->first = f->pos = i;
    f->blk = malloc(sizeof *f->blk * 2 * f->max_block);
    f->wide = malloc(sizeof *f->wide * 2 * f->max_block);
    if (!f->blk || !f->wide) { eta_flac_close(f); return "out of memory"; }
    fhead h;
    size_t at = find(f, f->first, &h);
    if (at == SIZE_MAX) { eta_flac_close(f); return "FLAC without sound data"; }
    f->fixed_block = h.block;   /* a fixed-size stream: every frame but the last has this size */
    f->pos = at;
    return NULL;
}

uint32_t eta_flac_read(eta_flac *f, int32_t *out, uint32_t frames)
{
    uint32_t done = 0;
    while (done < frames) {
        if (f->blk_i >= f->blk_n && !next_block(f)) break;
        uint32_t k = f->blk_n - f->blk_i;
        if (k > frames - done) k = frames - done;
        const int32_t *l = f->blk + f->blk_i, *r = f->blk + f->max_block + f->blk_i;
        for (uint32_t j = 0; j < k; j++) { out[2 * (done + j)] = l[j]; out[2 * (done + j) + 1] = r[j]; }
        f->blk_i += k;
        done += k;
    }
    return done;
}

int eta_flac_seek(eta_flac *f, uint64_t frame)
{
    if (f->total && frame > f->total) return -1;
    /* Binary search the bytes for the last frame that starts at or before `frame`, then decode
     * forward to it. A false sync is caught by its CRCs and skipped. */
    size_t lo = f->first, hi = f->size, best = f->first;
    fhead h;
    while (hi - lo > 64) {
        size_t mid = lo + (hi - lo) / 2, at = find(f, mid, &h);
        if (at >= hi || head_sample(f, &h) > frame) hi = mid;
        else { best = at; lo = at + 1; }
    }
    f->pos = best;
    f->blk_n = f->blk_i = 0;
    while (next_block(f)) {
        if (frame < f->blk_start + f->blk_n) {
            if (frame < f->blk_start) return -1;   /* only a damaged stream gets here */
            f->blk_i = (uint32_t)(frame - f->blk_start);
            return 0;
        }
    }
    return frame == f->total ? 0 : -1;   /* the very end */
}

void eta_flac_close(eta_flac *f)
{
    free(f->blk);
    free(f->wide);
    f->blk = NULL;
    f->wide = NULL;
}
