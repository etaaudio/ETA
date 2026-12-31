/* Wire format choice and sample conversion (design: Sample formats and bit-perfect).
 * SPDX-License-Identifier: MIT
 *
 * The receiver never converts; etad turns the plug-in's physical format into
 * a format the DAC listed in CAPS. Integer paths preserve values exactly,
 * padding with zero bits when the DAC's container is wider. */
#ifndef ETA_FORMAT_H
#define ETA_FORMAT_H

#include <stdint.h>
#include "eta_proto.h"

/* Plug-in physical formats, stereo interleaved, little-endian (Apple Silicon). */
typedef enum {
    ETA_PHYS_S16,      /* 16-bit */
    ETA_PHYS_S24_3,    /* 24-bit packed in 3 bytes */
    ETA_PHYS_S24_4,    /* 24-bit low-aligned in 4 bytes */
    ETA_PHYS_S32,      /* 32-bit */
    ETA_PHYS_F32,      /* float, mixable: not bit-perfect */
    ETA_PHYS_DSD32,    /* native DSD: per channel a 32-bit word, oldest bit in the MSB, stored big-endian (= DSD_U32_BE) */
} eta_phys;

#define ETA_CAPS_MAX 64
typedef struct { uint8_t format; uint32_t rate; } eta_cap_entry;
typedef struct { uint32_t n; eta_cap_entry e[ETA_CAPS_MAX]; } eta_caps;

/* First format in the preference table that the DAC lists at `rate`, or 0 if none. */
eta_format eta_choose_wire(eta_phys p, uint32_t rate, const eta_caps *caps);

/* Convert `frames` stereo frames. Returns 0, or -ETA_EFORMAT for a pair the
 * preference table never chooses (which would lose bits). */
int eta_convert(eta_phys p, eta_format w, const uint8_t *in, uint8_t *out, uint32_t frames);

/* The dither: two dice, so that what rounding does is noise that doesn't follow the music. *s 0: it starts by itself. */
static inline double eta_dice(uint64_t *s)
{
    if (!*s) *s = 0x9E3779B97F4A7C15u;
    *s ^= *s << 13; *s ^= *s >> 7; *s ^= *s << 17;
    return (double)(*s >> 32) / 4294967296.0;
}
/* v, in steps of the depth it gets, as a whole number from -top to top - 1. dice NULL: rounded, without dither. */
static inline int32_t eta_round(uint64_t *dice, double v, double top)
{
    if (dice) v += eta_dice(dice) - eta_dice(dice);
    v = v > top - 1 ? top - 1 : v < -top ? -top : v;
    int32_t y = (int32_t)(v + 0.5);
    return y - (y > v + 0.5);   /* floor(v + 0.5), without libm */
}

/* eta_convert, with dither for float (all zeros to begin with; NULL: eta_convert itself). Sound that fits the wire's bits as it is stays exact, DoP too:
 * dither starts at the first sample that doesn't, and ends ETA_DITHER_REST frames after the last one, so silence is silent. */
enum { ETA_DITHER_REST = 1000 };
typedef struct { uint64_t dice; uint32_t left; } eta_dither;
int eta_convert_dithered(eta_dither *d, eta_phys p, eta_format w, const uint8_t *in, uint8_t *out, uint32_t frames);

/* How DSD goes to a DAC: as it is, as DoP, or made into PCM (eta_decode.h). */
enum { ETA_DSD_AUTO, ETA_DSD_NATIVE, ETA_DSD_DOP, ETA_DSD_PCM };
/* DSD at this word rate (the DSD rate / 32), to a DAC with these caps: as asked if it takes that, else PCM. Auto: as it is, else PCM; never DoP, as no DAC says whether it knows it.
 * *p and *rate: what is sent. 0: the DAC takes none of them. */
int eta_dsd_way(int asked, uint32_t word_rate, const eta_caps *caps, eta_phys *p, uint32_t *rate);

#endif
