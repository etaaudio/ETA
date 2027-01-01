/* The outputs of the PC itself, windows/device.h: which format a device is asked for, and that every bit of the song arrives. SPDX-License-Identifier: MIT */
#include "../mac/App/Pick.h"
#include <assert.h>
#include <stdio.h>

static bool takes(form f, void *with) { for (const form *t = with; t->bytes; t++) if (t->bytes == f.bytes && t->bits == f.bits) return true; return false; }
static form ask(eta_phys p, const form *list) { form f = { 0, 0 }; return pick_form(p, takes, (void *)list, &f) ? f : (form){ 0, 0 }; }
static uint8_t back(uint8_t x) { uint8_t r = 0; for (int i = 0; i < 8; i++) if (x & 1 << i) r |= (uint8_t)(0x80 >> i); return r; }

int main(void)
{
    const form all[] = { { 2, 16 }, { 3, 24 }, { 4, 24 }, { 4, 32 }, { 0, 0 } }, cd[] = { { 2, 16 }, { 0, 0 } }, packed[] = { { 3, 24 }, { 0, 0 } }, wide[] = { { 4, 32 }, { 0, 0 } };
    assert(ask(ETA_PHYS_S16, all).bits == 16 && ask(ETA_PHYS_S24_3, all).bits == 24 && ask(ETA_PHYS_S32, all).bits == 32);   /* its own depth */
    assert(ask(ETA_PHYS_S16, packed).bytes == 3 && ask(ETA_PHYS_S16, wide).bits == 32 && ask(ETA_PHYS_S24_3, wide).bits == 32);   /* or a wider one */
    assert(!ask(ETA_PHYS_S24_3, cd).bytes && !ask(ETA_PHYS_S32, packed).bytes && !ask(ETA_PHYS_DSD32, all).bytes);   /* never a narrower one */

    /* every form pick_form can choose is one eta_convert keeps the song in */
    const eta_phys P[] = { ETA_PHYS_S16, ETA_PHYS_S24_3, ETA_PHYS_S32 };
    const uint8_t in[16] = { 0x01, 0x80, 0xFF, 0x7F, 0x56, 0x34, 0x12, 0x80, 0xFE, 0xFF, 0xFF, 0xFF, 0x03, 0x02, 0x01, 0x40 };
    uint8_t out[64], again[16];
    for (int p = 0; p < 3; p++) for (int i = 0; all[i].bytes; i++) if (all[i].bits >= song_bits(P[p])) assert(!eta_convert(P[p], form_wire(all[i]), in, out, 2));

    /* ASIO: the song's bits come back out of every type that takes it */
    const long T[] = { A_16, A_24, A_32, A_FLOAT, A_DOUBLE, A_32_16, A_32_18, A_32_20, A_32_24 };
    for (int p = 0; p < 3; p++) for (size_t t = 0; t < sizeof T / sizeof *T; t++) {
        if (!asio_takes(T[t], P[p])) continue;
        uint32_t b = frame_bytes(P[p]) / 2;
        for (int c = 0; c < 2; c++) {
            asio_put(T[t], P[p], in, c, out, 2);
            for (int i = 0; i < 2; i++) {
                int32_t v = 0; float f; double d;
                if (T[t] == A_16) v = (int32_t)((uint32_t)out[2 * i] << 16 | (uint32_t)out[2 * i + 1] << 24);
                else if (T[t] == A_24) v = (int32_t)((uint32_t)out[3 * i] << 8 | (uint32_t)out[3 * i + 1] << 16 | (uint32_t)out[3 * i + 2] << 24);
                else if (T[t] == A_FLOAT) { memcpy(&f, out + 4 * i, 4); v = (int32_t)(f * 8388608.0f) * 256; }
                else if (T[t] == A_DOUBLE) { memcpy(&d, out + 8 * i, 8); v = (int32_t)(d * 2147483648.0); }
                else { memcpy(&v, out + 4 * i, 4); v = (int32_t)((uint32_t)v << (32 - asio_bits(T[t]))); }
                for (uint32_t k = 0; k < b; k++) again[k] = (uint8_t)((uint32_t)v >> (32 - 8 * b + 8 * k));
                assert(!memcmp(again, in + (size_t)i * 2 * b + (size_t)c * b, b));
            }
        }
    }
    assert(!asio_takes(A_16, ETA_PHYS_S24_3) && !asio_takes(A_FLOAT, ETA_PHYS_S32) && !asio_takes(2, ETA_PHYS_S16) && !asio_takes(A_32, ETA_PHYS_DSD32) && !asio_takes(A_DSD_MSB, ETA_PHYS_S16));
    asio_put(A_DSD_MSB, ETA_PHYS_DSD32, in, 1, out, 2);
    assert(!memcmp(out, in + 4, 4) && !memcmp(out + 4, in + 12, 4));
    asio_put(A_DSD_LSB, ETA_PHYS_DSD32, in, 0, out, 2);
    for (int i = 0; i < 4; i++) assert(out[i] == back(in[i]) && out[4 + i] == back(in[8 + i]));

    /* lossy songs come as 24 bits in the lower part of 4 bytes (lossy.h): the same out of a device as from 3 */
    const uint8_t three[12] = { 0x01, 0x80, 0xFF, 0x7F, 0x56, 0x34, 0x12, 0x80, 0xFE, 0xFF, 0xFF, 0x7F }, four[16] = { 0x01, 0x80, 0xFF, 0xFF, 0x7F, 0x56, 0x34, 0, 0x12, 0x80, 0xFE, 0xFF, 0xFF, 0xFF, 0x7F, 0 };
    for (size_t t = 0; t < sizeof T / sizeof *T; t++) for (int c = 0; c < 2; c++) {
        uint8_t x[16] = { 0 }, y[16] = { 0 };
        assert(asio_takes(T[t], ETA_PHYS_S24_4) == asio_takes(T[t], ETA_PHYS_S24_3));
        if (!asio_takes(T[t], ETA_PHYS_S24_4)) continue;
        asio_put(T[t], ETA_PHYS_S24_3, three, c, x, 2); asio_put(T[t], ETA_PHYS_S24_4, four, c, y, 2);
        assert(!memcmp(x, y, sizeof x));
    }
    for (int i = 1; all[i].bytes; i++) {
        uint8_t x[16] = { 0 }, y[16] = { 0 };
        assert(!eta_convert(ETA_PHYS_S24_3, form_wire(all[i]), three, x, 2) && !eta_convert(ETA_PHYS_S24_4, form_wire(all[i]), four, y, 2) && !memcmp(x, y, sizeof x));
    }

    /* silence: DoP's markers go on in turn, in the next piece too; other music gets zeros, DSD its own */
    uint8_t d[36] = { 1, 2, 0x05, 3, 4, 0x05, 5, 6, 0xFA, 7, 8, 0xFA }, mark = 0;
    quiet(ETA_PHYS_S24_3, d, 2, 5, &mark);
    assert(d[14] == 0x05 && d[17] == 0x05 && d[12] == 0x69 && d[20] == 0xFA && d[26] == 0x05 && mark == 0x05 && d[6] == 5);
    quiet(ETA_PHYS_S24_3, d, 0, 1, &mark);
    assert(d[2] == 0xFA && mark == 0xFA);
    uint8_t m[24] = { 1, 2, 0x05, 3, 4, 0x05, 5, 6, 0x05, 7, 8, 0x05, 9, 9, 9, 9, 9, 9 };
    quiet(ETA_PHYS_S24_3, m, 2, 4, &mark);
    for (int i = 12; i < 24; i++) assert(!m[i]);
    memset(out, 9, 16);
    quiet(ETA_PHYS_DSD32, out, 1, 2, &mark);
    assert(out[7] == 9 && out[8] == 0x69 && out[15] == 0x69);
    /* a Mac's output: the song's rate, never fewer bits; one that can't be mixed first, else a wide one through float, which holds 24 bits */
    #define PHYS(rate, ch, bits, bytes, mix) { rate, rate, ch, bits, bytes, false, mix, false, false }
    const phys_form M[] = { PHYS(44100, 2, 16, 2, true), PHYS(44100, 2, 24, 3, true), PHYS(44100, 2, 32, 4, true), PHYS(44100, 2, 24, 3, false), PHYS(44100, 2, 16, 2, false), PHYS(96000, 8, 24, 3, true), PHYS(96000, 2, 24, 4, true), PHYS(48000, 1, 24, 3, true) };
    assert(pick_phys(M, 8, ETA_PHYS_S16, 44100) == 4 && pick_phys(M, 8, ETA_PHYS_S24_3, 44100) == 3 && pick_phys(M, 3, ETA_PHYS_S16, 44100) == 1 && pick_phys(M, 1, ETA_PHYS_S16, 44100) == 0);
    assert(pick_phys(M, 8, ETA_PHYS_S24_3, 96000) == 6 && pick_phys(M, 6, ETA_PHYS_S24_3, 96000) == 5);
    assert(pick_phys(M, 8, ETA_PHYS_S32, 44100) == -1 && pick_phys(M, 1, ETA_PHYS_S24_3, 44100) == -1 && pick_phys(M, 8, ETA_PHYS_S16, 88200) == -1 && pick_phys(M, 8, ETA_PHYS_S16, 48000) == -1 && pick_phys(M, 8, ETA_PHYS_DSD32, 44100) == -1);
    #define FLOATS(rate) { rate, rate, 2, 32, 4, true, true, false, false }
    const phys_form own[] = { FLOATS(96000), FLOATS(88200), FLOATS(48000), FLOATS(44100), PHYS(44100, 2, 16, 2, true) };   /* a MacBook's speakers, and one more */
    assert(pick_phys(own, 4, ETA_PHYS_S16, 44100) == 3 && pick_phys(own, 4, ETA_PHYS_S24_3, 96000) == 0 && pick_phys(own, 4, ETA_PHYS_S24_3, 192000) == -1 && pick_phys(own, 4, ETA_PHYS_S32, 44100) == -1);
    assert(pick_phys(own, 5, ETA_PHYS_S16, 44100) == 4 && pick_phys(own, 5, ETA_PHYS_S24_3, 44100) == 3);
    assert(wire_type((phys_form){ .bytes = 4, .bits = 32, .is_float = true }) == A_FLOAT && wire_type((phys_form){ .bytes = 4, .bits = 24, .high = true }) == A_32 && wire_type((phys_form){ .bytes = 4, .bits = 24 }) == A_32_24 && !wire_type((phys_form){ .bytes = 2, .bits = 16, .big = true }));
    memset(out, 9, 16);
    put_frames(A_16, ETA_PHYS_S16, in, out, 8, 2, 2);
    assert(!memcmp(out, in, 4) && out[4] == 9 && !memcmp(out + 8, in + 4, 4) && out[12] == 9);   /* the first two of four channels */
    puts("ok   device: the song's own format or none, every bit arrives, and DoP's silence");
}
