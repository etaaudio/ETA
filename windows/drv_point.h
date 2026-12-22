/* Where eta-send reads in the driver's ring. SPDX-License-Identifier: MIT
 * On its own so tests/test_drv_point.c can run it anywhere.
 * `level` is how far the read point is behind what was played, `owed` how much of that the
 * sender still has to send after this read. A sender that woke late reads the backlog over its
 * next cycles: that audio is due, so the ring being that much fuller is no reason to jump. */
#ifndef DRV_POINT_H
#define DRV_POINT_H

#include <stdbool.h>

#define DRV_TARGET_MS 8.0   /* how far behind the driver's write point we read: its position moves in 1 ms ticks */
#define DRV_LOW_MS    2.0
#define DRV_HIGH_MS   40.0
#define DRV_OWED_MS   500.0 /* more than this (the PC slept): the receiver has played on, start from the present */

/* true: move the read point to *back ms behind the write point. level < 0: no read point yet. */
static inline bool drv_jump(double level, double owed, double *back)
{
    if (owed > DRV_OWED_MS) owed = 0;
    *back = DRV_TARGET_MS + owed;
    return level < 0 || level - owed < DRV_LOW_MS || level - owed > DRV_HIGH_MS;
}

#endif
