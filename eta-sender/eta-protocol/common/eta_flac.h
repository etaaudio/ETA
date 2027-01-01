/* FLAC decoding from memory, for the players without macOS's AudioToolbox (Linux, Windows).
 * SPDX-License-Identifier: MIT
 *
 * Decodes a whole .flac file held in RAM to its own integer samples, exactly. Only what a
 * player needs: stereo, sequential reading and seeking. Every frame's CRC-16 is checked; a
 * damaged frame is skipped (counted in `damaged`) and decoding carries on at the next one. */
#ifndef ETA_FLAC_H
#define ETA_FLAC_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    /* the stream, from STREAMINFO */
    uint32_t rate, channels, bits;
    uint64_t total;          /* samples per channel; 0 = not given */
    uint32_t damaged;        /* frames skipped because their CRC or contents were wrong */
    /* private */
    const uint8_t *buf;
    size_t size, first, pos; /* first frame; next frame to decode */
    uint32_t max_block, fixed_block;
    int32_t *blk;            /* the current block, channels planar, max_block each */
    int64_t *wide;           /* decoding scratch: a side channel can need 33 bits */
    uint32_t blk_n, blk_i;   /* samples in the current block; how many are read */
    uint64_t blk_start;      /* the block's first sample */
} eta_flac;

/* Open a file held in buf (not copied: keep it until eta_flac_close). NULL, or why not. */
const char *eta_flac_open(eta_flac *f, const uint8_t *buf, size_t size);

/* Up to `frames` frames, interleaved, each sample its signed value at the file's bit depth.
 * Fewer only at the end of the file. */
uint32_t eta_flac_read(eta_flac *f, int32_t *out, uint32_t frames);

/* Go to `frame` (0 = start); in a damaged part, to what comes right after it. 0, or -1 when it's past the end. */
int eta_flac_seek(eta_flac *f, uint64_t frame);

void eta_flac_close(eta_flac *f);

#endif
