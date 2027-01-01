/* Which format a Mac's output is asked for, so that no bit of a song changes; Output.c talks to the devices. Plain C: tests/test_device.c.
 * SPDX-License-Identifier: MIT */
#ifndef PICK_H
#define PICK_H
#include "../../windows/device.h"

/* One of the formats a stream lists. bytes: of one sample. high: the bits that count are at the top of them. */
typedef struct { double min, max; int channels, bits, bytes; bool is_float, mixable, big, high; } phys_form;

/* The best one for the song, or -1. Never another rate or fewer bits. One that macOS can't mix first: the song goes through as it is. The others go through
 * macOS's 32-bit float, which holds 24 bits exactly, and there a wide one is better: nothing has to be made shorter at its end.
 * Last, float itself: a Mac's own speakers have nothing else. */
static inline int pick_phys(const phys_form *f, int n, eta_phys p, uint32_t rate)
{
    int best = -1, least = 0;
    if (p == ETA_PHYS_DSD32 || p == ETA_PHYS_F32) return -1;
    for (int i = 0; i < n; i++) {
        if ((f[i].is_float && f[i].bytes != 4) || f[i].channels < 2 || f[i].bits < song_bits(p) || f[i].min > rate + 0.5 || f[i].max < rate - 0.5) continue;
        if (f[i].mixable || f[i].is_float ? song_bits(p) > 24 : f[i].big) continue;
        int cost = 1000 * (f[i].channels - 2) + f[i].bits + (f[i].is_float ? 700 : f[i].mixable ? f[i].bits < 24 ? 600 : 500 : 0);
        if (best < 0 || cost < least) { best = i; least = cost; }
    }
    return best;
}

/* What the device's callback writes, as one of asio_put's sample types; 0: none of them. */
static inline long wire_type(phys_form f)
{
    if (f.big) return 0;
    if (f.is_float) return f.bytes == 4 ? A_FLOAT : 0;
    if (f.bytes == 2 && f.bits == 16) return A_16;
    if (f.bytes == 3 && f.bits == 24) return A_24;
    if (f.bytes == 4 && (f.bits == 32 || (f.high && f.bits == 24))) return A_32;
    if (f.bytes == 4 && f.bits == 24) return A_32_24;
    return 0;
}
/* n frames into the first two of the device's channels. stride: the bytes of its frame; size: of its sample. */
static inline void put_frames(long type, eta_phys p, const uint8_t *in, uint8_t *out, uint32_t stride, uint32_t size, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++, in += frame_bytes(p), out += stride) for (int c = 0; c < 2; c++) asio_put(type, p, in, c, out + (uint32_t)c * size, 1);
}
#endif
