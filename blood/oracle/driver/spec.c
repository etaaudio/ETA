/* 2.8.1's driver as it is. Its state is static: spec_new() puts that back to its beginning. SPDX-License-Identifier: MIT */
#define ETA_Create spec_ETA_Create
#include "c/ETADriver.c"
#undef ETA_Create

AudioServerPlugInDriverRef spec_new(void)
{
    static bool saved;
    static char first[sizeof g];
    if (!saved) memcpy(first, &g, sizeof g);
    saved = true;
    /* the one static of tick(): it saw eta play. ponytail: a tick over quiet memory clears it */
    static eta_shm quiet;
    memcpy(&g, first, sizeof g);
    g.tb = (eta_timebase){ 1, 1 };
    g.next_attach = UINT64_MAX;
    atomic_store(&g.shm, &quiet);
    tick();
    memcpy(&g, first, sizeof g);
    return spec_ETA_Create(NULL, kAudioServerPlugInTypeUUID);
}
