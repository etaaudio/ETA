/* ETA Direct <-> eta-send. SPDX-License-Identifier: MIT
 *
 * eta-direct.dll (in the DAW's process) and eta-send (the same user, maybe
 * another logon session, so no named mapping) share the file
 * %LOCALAPPDATA%\ETA\direct.ring mapped into memory. The DLL writes what the
 * DAW played, the way the speaker driver fills its ring (eta_drv.h); eta-send
 * writes the DAC's rate offset, and the DLL's clock follows it; and the rates
 * the DAC takes, so that a program can be told no. */
#ifndef ETA_DIRECT_H
#define ETA_DIRECT_H

#include "driver/Source/Inc/eta_drv.h"

#define ETA_DIRECT_FILE "\\ETA\\direct.ring"   /* after %LOCALAPPDATA% */

static const unsigned ETA_DIRECT_RATES[] = { 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000, 705600, 768000, 1411200 };   /* as eta-rx offers; add only at the end */
#define ETA_DIRECT_NRATES (sizeof ETA_DIRECT_RATES / sizeof ETA_DIRECT_RATES[0])

typedef struct {
    eta_drv_read hdr;          /* written by the DLL; gen says whose stream it is (eta_direct.c, heard()), start and bytes unused, write_pos updated last */
    volatile long long ppb;    /* written by eta-send, clamped to +-ETA_DRV_PPB_CAP */
    unsigned char ring[ETA_DRV_RING_BYTES];   /* byte p of the stream is at ring[p % ETA_DRV_RING_BYTES] */
    volatile unsigned takes;   /* written by eta-send: bit i for ETA_DIRECT_RATES[i]; 0: not known (no receiver, or an older eta-send). Last, so an older version still finds the rest */
} eta_direct_shm;

#endif
