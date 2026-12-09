/* WASAPI loopback capture for eta-send on Windows. SPDX-License-Identifier: MIT
 *
 * Captures what Windows plays on one output device (shared-mode loopback, so
 * Windows has already mixed and resampled it: not bit-perfect). A capture
 * thread fills a FIFO; the sender drains it at the DAC's pace. The two clocks
 * differ, and SPEC 10.2 forbids resampling, so the FIFO is held near its
 * target by dropping or repeating one frame at a time; both are counted. */
#ifndef SOURCE_WASAPI_H
#define SOURCE_WASAPI_H

#include <stdint.h>
#include "eta_proto.h"

typedef struct {
    uint64_t dropped, repeated, silent;   /* frames: clock catch-up both ways, and FIFO empty */
    uint32_t fifo_ms;                      /* current FIFO depth */
} loop_stats;

/* List the active output devices on stdout. */
void loop_list_outputs(void);

/* Start capturing from the output whose name contains `name` (case-insensitive),
 * or the default output for "default". Sets *rate to the device's mix rate.
 * Returns 0, or -1 with a message printed. */
int loop_open(const char *name, uint32_t *rate);

/* `frames` stereo frames in wire format `w` (converted from the float mix by
 * eta_convert). Never blocks; missing audio becomes silence. */
void loop_read(eta_format w, uint8_t *out, uint32_t frames);

loop_stats loop_get_stats(void);

#endif
