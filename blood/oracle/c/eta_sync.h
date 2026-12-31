/* Group sync, receiver side (SPEC 10.3, revision 1.9). SPDX-License-Identifier: MIT
 *
 * Lag = how long after a frame arrives the DAC plays it. Every group member sees
 * the same arrival front, so members with equal lag play each frame together.
 * Feed eta_sync_sample at each cycle-start AUDIO packet; a follower (one with a
 * TARGET_LAG) asks eta_sync_slip once per output cycle what to do. Pure: no
 * clocks, no I/O, real-time safe. */
#ifndef ETA_SYNC_H
#define ETA_SYNC_H

#include <stdbool.h>
#include <stdint.h>

#define ETA_SYNC_TAU_NS      500000000ull   /* lag filter time constant */
#define ETA_SYNC_DEADBAND    0.75           /* frames: slip beyond this */
#define ETA_SYNC_REALIGN_NS  2000000        /* further off than this (a stream start, an underrun): restart output aligned */

typedef struct {
    uint32_t rate;
    double   lag;          /* estimated lag, frames, DAC latency not included */
    double   drift;        /* its rate of change, frames per ns: the DAC against the arrival front */
    uint64_t last_ns, first_ns;
    bool     have;
    uint32_t slips;
    uint32_t step;         /* frames per slip: 1, or 2 for DoP so the 0x05/0xFA markers keep alternating */
    uint64_t tau_ns;       /* 0: ETA_SYNC_TAU_NS. Longer for noisy samples (two USB DACs' timestamps) */
    uint32_t band_ns;
    uint32_t n;            /* samples since have (eta_sync.c) */      /* 0: none. The deadband is at least this long, so noise at high rates can't hunt */
} eta_sync;

enum { ETA_SLIP_NONE = 0, ETA_SLIP_DROP = 1, ETA_SLIP_REPEAT = -1, ETA_SLIP_REALIGN = 2 };

void eta_sync_reset(eta_sync *s, uint32_t rate);
/* arrived_pos: first position of a cycle-start packet; played: the DAC's play position at that
 * packet's arrival (fractional: committed - delay, moved to the arrival time at the nominal rate). */
void eta_sync_sample(eta_sync *s, uint64_t arrived_pos, double played, uint64_t now_ns);
/* Lag in ns for STATUS SYNC_LAG, including this DAC's own latency. Beyond +-2.1 s (an output that hangs): the nearest that fits. */
int32_t eta_sync_lag_ns(const eta_sync *s, int32_t dac_latency_ns);
/* Follower: what to do this cycle to hold target_ns (the leader's lag). On DROP or REPEAT the
 * estimate moves by the frame, so one error is corrected once. REALIGN: restart output by the start rule. */
/* DROP and REPEAT then mean step frames; the deadband grows with it so a slip never overshoots. */
int eta_sync_slip(eta_sync *s, int32_t target_ns, int32_t dac_latency_ns);   /* nothing until ETA_SYNC_TAU_NS of samples */
/* Follower start rule: frames that must be ahead (ring + queued to the DAC) to start on target. */
int64_t eta_sync_start_frames(uint32_t rate, int32_t target_ns, int32_t dac_latency_ns);

#endif
