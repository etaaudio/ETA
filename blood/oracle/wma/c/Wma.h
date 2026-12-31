/* Standard Windows Media Audio (versions 1 and 2, what most .wma files are) to sound. SPDX-License-Identifier: MIT */
#ifndef ETA_WMA_H
#define ETA_WMA_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct eta_wma eta_wma;
typedef struct { int rate, channels, version, bitrate; uint64_t frames; } eta_wma_info;   /* frames: about, from the file's own length */
/* The whole file in memory; it has to stay there. NULL, and why in *err: also WMA Pro, Lossless and Voice, and protected files. */
eta_wma *eta_wma_open(const uint8_t *file, size_t size, eta_wma_info *info, const char **err);
size_t eta_wma_read(eta_wma *w, float *out, size_t frames);   /* interleaved, -1 to 1 and a little over. Fewer than asked for: the end */
bool eta_wma_seek(eta_wma *w, uint64_t frame);
void eta_wma_close(eta_wma *w);

/* The decoder without a file around it: packets of `align` bytes, 1 or 2 channels. */
typedef struct wma_core wma_core;
wma_core *wma_core_open(int version, int rate, int channels, int bitrate, int align, int flags);
int wma_core_put(wma_core *c, const uint8_t *packet, const float **out);   /* frames of sound, interleaved; below 0: a damaged packet */
void wma_core_reset(wma_core *c);
void wma_core_close(wma_core *c);
#endif
