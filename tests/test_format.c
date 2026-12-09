/* Design item 57 (format part). SPDX-License-Identifier: MIT
 * Build: cc -std=c11 -Wall -Wextra -Werror -I common common/eta_proto.c common/eta_format.c tests/test_format.c -o /tmp/test_format */
#include "eta_format.h"
#include <assert.h>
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

int main(void)
{
    vectors();
    if (fails) return 1;
    printf("ok   byte vectors for every allowed pair\n");
    exhaustive();
    printf("ok   every 16-bit value, 24-bit sweep\n");
    preference();
    printf("ok   preference table, lossy pairs refused\nall passed\n");
    return 0;
}
