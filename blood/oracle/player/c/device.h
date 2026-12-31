/* What an output of this PC is asked for, so that no bit of a song changes; output.c talks to the devices. Plain C: tests/test_device.c.
 * SPDX-License-Identifier: MIT */
#ifndef DEVICE_H
#define DEVICE_H
#include "eta_format.h"
#include <stdbool.h>
#include <string.h>

static inline uint32_t frame_bytes(eta_phys p) { return p == ETA_PHYS_S16 ? 4 : p == ETA_PHYS_S24_3 ? 6 : 8; }
static inline int song_bits(eta_phys p) { return p == ETA_PHYS_S16 ? 16 : p == ETA_PHYS_S24_3 || p == ETA_PHYS_S24_4 ? 24 : 32; }

/* WASAPI: a sample's bytes, and how many of its bits count. */
typedef struct { int bytes, bits; } form;
static inline eta_format form_wire(form f) { return f.bytes == 2 ? ETA_FMT_S16_LE : f.bytes == 3 ? ETA_FMT_S24_3LE : ETA_FMT_S32_LE; }
/* The song's own depth first; then wider, where zeros fill the rest and the sound stays the same. false: the device takes none that holds the song. */
static inline bool pick_form(eta_phys p, bool (*takes)(form, void *), void *with, form *out)
{
    static const form F[] = { { 2, 16 }, { 4, 24 }, { 3, 24 }, { 4, 32 } };
    if (p == ETA_PHYS_DSD32 || p == ETA_PHYS_F32) return false;
    for (size_t i = 0; i < sizeof F / sizeof *F; i++) if (F[i].bits >= song_bits(p) && takes(F[i], with)) { *out = F[i]; return true; }
    return false;
}

/* ASIO's sample types: a channel is a buffer by itself. Those that begin with the high byte are for other systems. */
enum { A_16 = 16, A_24, A_32, A_FLOAT, A_DOUBLE, A_32_16 = 24, A_32_18, A_32_20, A_32_24, A_DSD_LSB = 32, A_DSD_MSB };
static inline int asio_bits(long type)   /* 0: not one for PCM */
{
    switch (type) {
    case A_16: case A_32_16: return 16;
    case A_32_18: return 18;
    case A_32_20: return 20;
    case A_24: case A_32_24: case A_FLOAT: return 24;
    case A_32: case A_DOUBLE: return 32;
    }
    return 0;
}
static inline bool asio_takes(long type, eta_phys p) { return p == ETA_PHYS_DSD32 ? type == A_DSD_LSB || type == A_DSD_MSB : asio_bits(type) >= song_bits(p); }
/* Channel c (0, 1) of these frames, as asio_takes allows. A frame of DSD: 32 bits a channel, the oldest first. */
static inline void asio_put(long type, eta_phys p, const uint8_t *in, int c, uint8_t *out, uint32_t frames)
{
    uint32_t b = frame_bytes(p) / 2;
    in += (uint32_t)c * b;
    for (uint32_t i = 0; i < frames; i++, in += 2 * b) {
        if (p == ETA_PHYS_DSD32) {
            for (int k = 0; k < 4; k++) {
                uint8_t x = in[k];
                if (type == A_DSD_LSB) { x = (uint8_t)(x >> 4 | x << 4); x = (uint8_t)((x & 0xCC) >> 2 | (x & 0x33) << 2); x = (uint8_t)((x & 0xAA) >> 1 | (x & 0x55) << 1); }
                *out++ = x;
            }
            continue;
        }
        uint32_t u = 0;   /* the sample at the top of 32 bits */
        for (uint32_t k = 0; k < b; k++) u |= (uint32_t)in[k] << (32 - 8 * b + 8 * k);
        if (p == ETA_PHYS_S24_4) u <<= 8;
        int32_t v = (int32_t)u;
        float f = (float)(v / 256) / 8388608.0f;   /* 24 bits fit a float exactly */
        double d = v / 2147483648.0;
        int n = 4;
        switch (type) {
        case A_16: v /= 65536; n = 2; break;
        case A_24: v /= 256; n = 3; break;
        case A_32_16: v /= 65536; break;
        case A_32_18: v /= 16384; break;
        case A_32_20: v /= 4096; break;
        case A_32_24: v /= 256; break;
        case A_FLOAT: memcpy(&v, &f, 4); break;
        case A_DOUBLE: memcpy(out, &d, 8); out += 8; continue;
        }
        u = (uint32_t)v;
        for (int k = 0; k < n; k++) *out++ = (uint8_t)(u >> 8 * k);
    }
}

/* Silence behind the first `have` of n frames. DSD has its own; and DoP must go on as DoP, or the DAC changes to PCM with a click. *mark: its last
 * marker byte, 0 for other music. ponytail: music that goes on may repeat a marker once; hold back a frame if a DAC clicks after a pause. */
static inline void quiet(eta_phys p, uint8_t *b, uint32_t have, uint32_t n, uint8_t *mark)
{
    uint32_t f = frame_bytes(p);
    if (p != ETA_PHYS_S24_3) { memset(b + (size_t)have * f, p == ETA_PHYS_DSD32 ? 0x69 : 0, (size_t)(n - have) * f); return; }
    if (have > 1) {   /* two frames, because music can have such a byte by chance */
        const uint8_t *z = b + (size_t)(have - 1) * 6, *y = z - 6;
        *mark = z[2] == z[5] && y[2] == y[5] && (z[2] == 0x05 || z[2] == 0xFA) && y[2] == (uint8_t)~z[2] ? z[2] : 0;
    } else if (have) *mark = (uint8_t)(*mark ? ~*mark : 0);
    for (uint32_t i = have; i < n; i++) {
        if (*mark) *mark = (uint8_t)~*mark;
        for (int c = 0; c < 2; c++) { uint8_t *s = b + (size_t)i * 6 + c * 3; s[0] = s[1] = *mark ? 0x69 : 0; s[2] = *mark; }
    }
}
#endif
