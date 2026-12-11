/* Shared memory between the ETA plug-in and etad (design item 36;
 * Technical Plan -> Plug-in <-> etad contract). SPDX-License-Identifier: MIT
 *
 * etad creates the region (mmap MAP_ANON|MAP_SHARED, sent with xpc_shmem_create
 * in the reply to "attach"); the plug-in maps it. Each block below has exactly
 * one writer and sits on its own 128-byte line (Apple Silicon's cache line).
 * Positions and counters are 64-bit atomics; nothing here takes a lock.
 *
 * Positions are Mac sample times: the plug-in's IO cycle writes frames for
 * mOutputTime.mSampleTime into ring[sample % ring_frames]. etad reads frames
 * [read_pos, target_pos) where target_pos comes from the anchor timeline
 * (eta_target_pos). Wire position = Mac position - stream_base. */
#ifndef ETA_SHM_H
#define ETA_SHM_H

#include <stdatomic.h>
#include <stdint.h>
#include "eta_timeline.h"

#define ETA_SHM_MAGIC          0x57465348u   /* "WFSH" */
#define ETA_SHM_LAYOUT_VERSION 3
#define ETA_SHM_FORMATS        64   /* 12 PCM rates x 5 physical formats */
#define ETA_SHM_RING_BYTES     (2822400u * 8u / 4u)   /* 0.25 s at the largest format (DoP 2,822.4 kHz x 8 bytes) */
#define ETA_SHM_LINE           128

/* Physical formats the device offers, stereo interleaved, little-endian.
 * Values match eta_phys in common/eta_format.h. */
enum { ETA_SHM_PHYS_S16 = 0, ETA_SHM_PHYS_S24_3 = 1, ETA_SHM_PHYS_S24_4 = 2, ETA_SHM_PHYS_S32 = 3, ETA_SHM_PHYS_F32 = 4,
       ETA_SHM_PHYS_DSD32 = 5 /* eta play only (DSF/DFF): native DSD words; rate = DSD rate / 32 */ };

/* link_state mirrors the sender state, coarsely. */
enum { ETA_LINK_DISCOVERING = 0, ETA_LINK_READY = 1, ETA_LINK_STREAMING = 2, ETA_LINK_FAULT = 3 };

typedef struct { uint8_t phys; uint8_t pad[3]; uint32_t rate; } eta_shm_format;

typedef struct {
    /* ---- written once by etad at creation ---- */
    _Alignas(ETA_SHM_LINE) uint32_t magic;
    uint32_t layout_version;
    uint32_t ring_bytes;                  /* size of ring[] */

    /* ---- etad: what the device offers, under a sequence counter ----
     * Writer: caps_seq odd, write fields, caps_seq even (+2 per update), then
     * caps_generation++. Reader: retry while caps_seq is odd or changed.
     * n_formats == 0 means no receiver/DAC yet (and no cached CAPS). */
    _Alignas(ETA_SHM_LINE) _Atomic uint32_t caps_seq;
    _Atomic uint32_t caps_generation;
    uint32_t n_formats;
    char device_name[64];                 /* UTF-8, NUL-terminated: "ETA: <DAC name>" */
    eta_shm_format formats[ETA_SHM_FORMATS];   /* physical format x rate the plug-in advertises */

    /* ---- etad: link and clock ---- */
    _Alignas(ETA_SHM_LINE) _Atomic uint32_t link_state;
    _Atomic uint64_t daemon_heartbeat;    /* +1 every sender cycle (500 us); stale after 200 ms */
    _Atomic int64_t rate_offset_ppb;      /* target clock offset; the plug-in slews toward it at <= 20 ppm/s */
    _Atomic uint32_t buffer_ms;           /* the receiver's buffer level (CAPS BUFFER_MS); 0 = not known yet (50) */
    _Atomic uint64_t read_pos;            /* Mac position: frames etad has consumed */
    _Atomic uint64_t stream_base;         /* Mac position of wire position 0 */
    _Atomic uint32_t source_override;     /* 1 while `eta play` feeds the ring. etad then owns the format fields,
                                           * the anchor, the ring and write_pos; the plug-in discards IO and writes
                                           * none of them. After it clears, the plug-in bumps format_epoch and its
                                           * next lap republishes the anchor. anchor.host == 0: no timeline yet. */

    /* ---- plug-in: IO state and format ----
     * Writer: set format fields, then format_epoch++ (release). etad reads
     * format_epoch (acquire) first and re-reads if it changed meanwhile. */
    _Alignas(ETA_SHM_LINE) _Atomic uint32_t io_running;
    _Atomic uint32_t format_epoch;
    uint32_t phys;                        /* ETA_SHM_PHYS_* */
    uint32_t rate;                        /* nominal sample rate, Hz */
    uint32_t bytes_per_frame;
    uint32_t ring_frames;                 /* frames of ring[] in use = one timeline lap = ZeroTimeStampPeriod:
                                           * rate x 250 ms (ETA_MAC_RING_MS). eta play may use more of ring[]. */
    _Atomic uint32_t bit_perfect;         /* 1: integer, non-mixable format (hog mode) */

    /* ---- plug-in: timeline anchor (eta_anchor_publish / eta_anchor_read) ---- */
    _Alignas(ETA_SHM_LINE) eta_anchor anchor;
    eta_timebase timebase;                /* mach_timebase_info, set before the first anchor */

    /* ---- plug-in: per-IO-cycle ---- */
    _Alignas(ETA_SHM_LINE) _Atomic uint64_t write_pos;   /* Mac position just past the last frame written */
    _Atomic uint64_t plugin_heartbeat;    /* +1 per IO cycle */
    _Atomic uint64_t late_io;             /* IO cycles that missed the HAL deadline */
    _Atomic uint64_t overwrites;          /* frames overwritten before etad read them */

    /* ---- plug-in: samples ---- */
    _Alignas(ETA_SHM_LINE) uint8_t ring[ETA_SHM_RING_BYTES];
} eta_shm;

#endif
