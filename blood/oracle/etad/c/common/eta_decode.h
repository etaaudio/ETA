/* Lossless audio files for the players, decoded without platform libraries.
 * SPDX-License-Identifier: MIT
 *
 * FLAC, WAV and AIFF/AIFC come out as integer PCM at their own depth (a depth between
 * container sizes, such as 20-bit, is left-justified: the same values, zero low bits). DSF
 * and uncompressed DFF come out as native DSD words (ETA_PHYS_DSD32: the file's bits, exactly,
 * at the DSD rate / 32), as DoP after eta_dec_set_dop, or as PCM after eta_dec_set_pcm. Float and lossy files are refused:
 * nothing about them can be bit-perfect to an integer DAC. Stereo only, like the rest of ETA. */
#ifndef ETA_DECODE_H
#define ETA_DECODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "eta_format.h"

typedef struct eta_dec eta_dec;

typedef enum { ETA_DEC_NONE, ETA_DEC_FLAC, ETA_DEC_WAV, ETA_DEC_AIFF, ETA_DEC_DSF, ETA_DEC_DFF } eta_dec_kind;

/* What kind of file this is, from its first bytes (ETA_DEC_NONE: not one of ours). */
eta_dec_kind eta_dec_sniff(const uint8_t *buf, size_t size);

/* Open a whole file held in RAM; takes `ram` (freed by eta_dec_close, or here on failure).
 * NULL with *err saying why. */
eta_dec *eta_dec_open(uint8_t *ram, size_t size, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err);

/* The Album Queue setting: eta_dec_open_part does its work. On unless changed. */
extern volatile bool eta_dec_queue;

/* A DSD file that doesn't fit in the memory that is free now, piece by piece: a side of a record is 1 to 4 GB. About 128 MB around the
 * place that plays are in memory, and it is there once 2 s are (or quit(), which may be NULL, says stop). Reads fd by position, through its own copy. NULL with *err NULL:
 * not such a file, it fits, or it can't be done; load it whole. */
eta_dec *eta_dec_open_part(int fd, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err, bool (*quit)(void));

/* Frames that can be read now without silence for what isn't loaded yet; UINT32_MAX if that never happens (any more). */
uint32_t eta_dec_ready(eta_dec *d);

/* DSD only: from now on, DoP 1.1 (24-bit PCM, ETA_PHYS_S24_3, at twice the word rate). */
void eta_dec_set_dop(eta_dec *d);

/* DSD only: from now on PCM, for a DAC that can't take the file's DSD: ETA_PHYS_S24_3 or S16, at 44.1 or 48 kHz or twice that (eta_dsd_way chooses).
 * Flat to 20 kHz; as loud as the DSD, so it never clips. false: not that rate from this one, or no memory; nothing changed. */
bool eta_dec_set_pcm(eta_dec *d, eta_phys p, uint32_t rate, bool dither);

/* Up to `frames` stereo frames in the format eta_dec_open gave (or DoP, or PCM). Fewer only at the end. Never waits: silence for what
 * isn't loaded yet (eta_dec_open_part), and the music goes on after it. */
uint32_t eta_dec_read(eta_dec *d, uint8_t *out, uint32_t frames);

/* Go to `frame`. 0, or -1 past the end. */
int eta_dec_seek(eta_dec *d, uint64_t frame);

/* Frames skipped because the file is damaged (FLAC only). */
uint32_t eta_dec_damaged(const eta_dec *d);

void eta_dec_close(eta_dec *d);

#endif
