/* ETA Direct <-> eta-send. SPDX-License-Identifier: MIT
 *
 * eta-direct.dll (in the DAW's process) and eta-send (the same user, maybe
 * another logon session, so no named mapping) share the file
 * %LOCALAPPDATA%\ETA\direct.ring mapped into memory. The DLL writes what the
 * DAW played, the way the speaker driver fills its ring (eta_drv.h); eta-send
 * writes the DAC's rate offset, and the DLL's clock follows it. */
#ifndef ETA_DIRECT_H
#define ETA_DIRECT_H

#include "driver/Source/Inc/eta_drv.h"

#define ETA_DIRECT_FILE "\\ETA\\direct.ring"   /* after %LOCALAPPDATA% */

typedef struct {
    eta_drv_read hdr;          /* written by the DLL; start and bytes unused, write_pos updated last */
    volatile long long ppb;    /* written by eta-send, clamped to +-ETA_DRV_PPB_CAP */
    unsigned char ring[ETA_DRV_RING_BYTES];   /* byte p of the stream is at ring[p % ETA_DRV_RING_BYTES] */
} eta_direct_shm;

#endif
