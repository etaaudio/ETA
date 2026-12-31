/* A pretend Mac for two drivers that must behave the same: 2.8.1's own C and the Blood one. Each has a Mac of its own, with a clock, etad and its
 * memory, and a host. SPDX-License-Identifier: MIT */
#ifndef PRETEND_MAC_H
#define PRETEND_MAC_H
#include <CoreAudio/AudioServerPlugIn.h>
#include <dispatch/dispatch.h>
#include <mach/mach_time.h>
#include <xpc/xpc.h>
#include "eta_shm.h"

enum { ETAD_GONE, ETAD_THERE, ETAD_SILENT /* no answer */, ETAD_NO_MEMORY, ETAD_OTHER_TYPE, ETAD_SMALL, ETAD_OLD_LAYOUT, ETAD_NOT_OURS };

typedef struct { void (^run)(xpc_object_t); xpc_object_t with; xpc_connection_t on; } mac_job;
typedef struct {
    uint64_t now;                      /* ticks */
    int etad;
    eta_shm *shm;                      /* etad's side of the memory */
    int file, maps;                    /* maps: how often a driver mapped some */
    size_t bytes;
    eta_shm *lent;                     /* memory of a test's own, handed out as it is */
    dispatch_source_t timer;
    xpc_connection_t live;
    mac_job jobs[64];
    int njobs;
    bool replies_first;                /* before what happened to a connection: XPC promises no order between two */
    int strings, objects, connections, blocks;   /* alive */
    const AudioServerPlugInHostInterface *host;
    AudioServerPlugInDriverRef driver;
    int host_does;                     /* with a request for a change: 0 does it at once, 1 keeps it, 2 gives it up */
    bool kept;
    uint64_t change;
    size_t nlog;
    char log[1 << 16];                 /* what the driver asked of this Mac */
} mac;
extern mac macs[2], *M;                /* M: whose turn it is */
extern mach_timebase_info_data_t mac_timebase;
extern void (*mac_after)(void);        /* called when the driver has done one job */

void mac_begin(mac *m, AudioServerPlugInDriverRef d, int number);
void mac_etad_starts(mac *m);          /* with new memory */
void mac_etad_ends(mac *m);
void mac_tick(mac *m);                 /* the queue's 100 ms */
void mac_jobs(mac *m);                 /* what waits on the queue */
int mac_mapped(int number);            /* pieces of etad's memory that this Mac's driver has mapped */
#endif
