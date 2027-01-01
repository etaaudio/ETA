/* Lossy songs (MP3, AAC, WMA) on this computer's own outputs: they play at four times their rate (conv_try), and lossless ones must not. So the decoder gives them in a format
 * that no file has by itself, 24 bits in 4 bytes: the player keeps the two apart, and a lossless song after a lossy one gets a stream of its own.
 * Both players' decoders use it (lossy.c, mac/App/OutputFiles.c). Plain C: tests/test_convert.c. SPDX-License-Identifier: MIT */
#ifndef LOSSY_H
#define LOSSY_H
#include "eta_format.h"
#include <stdatomic.h>
#include <stdbool.h>
#include <string.h>

/* What decode.c writes behind the sound of a lossy song: an empty chunk, which WAV readers pass over. */
#define LOSSY_MARK "lssy\0\0\0"   /* and the 0 at the end of the text: 8 bytes */
static inline bool lossy_marked(const uint8_t *wav, size_t size) { return size > 52 && !memcmp(wav, "RIFF", 4) && !memcmp(wav + size - 8, LOSSY_MARK, 8); }

/* The open decoders whose songs are lossy. One thread opens and closes them, another reads: the queue has two or three at a time. */
static void *_Atomic lossy_open[32];
static inline bool lossy_is(void *d) { for (int i = 0; i < 32; i++) if (atomic_load(&lossy_open[i]) == d) return d != NULL; return false; }
static inline bool lossy_add(void *d) { for (int i = 0; i < 32; i++) { void *none = NULL; if (atomic_compare_exchange_strong(&lossy_open[i], &none, d)) return true; } return false; }
static inline void lossy_gone(void *d) { for (int i = 0; d && i < 32; i++) { void *it = d; if (atomic_compare_exchange_strong(&lossy_open[i], &it, NULL)) return; } }

/* n frames of 24 bits in 3 bytes, in place into 4. */
static inline void lossy_widen(uint8_t *b, uint32_t n)
{
    for (size_t i = 2 * (size_t)n; i--;) { uint8_t x = b[3 * i], y = b[3 * i + 1], z = b[3 * i + 2]; b[4 * i] = x; b[4 * i + 1] = y; b[4 * i + 2] = z; b[4 * i + 3] = z & 0x80 ? 0xFF : 0; }
}
#endif
