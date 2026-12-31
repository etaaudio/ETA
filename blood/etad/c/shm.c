/* The memory shared with the sound driver (eta_shm.h, a copy of the driver's): Blood has no atomics in memory it didn't lay out. Only reads and
 * writes with the order that header asks for; what they mean is Blood's. Nothing here waits, except the reader of an anchor for a moment.
 * SPDX-License-Identifier: MIT */
#include "eta_shm.h"
#include <stdbool.h>
#include <string.h>
#include <sys/mman.h>

/* As etad.Field in shm.blood */
enum { LINK_STATE, DAEMON_HEARTBEAT, RATE_OFFSET, BUFFER_MS, READ_POS, STREAM_BASE, SOURCE_OVERRIDE, IO_RUNNING, FORMAT_EPOCH, PHYS, RATE, BYTES_PER_FRAME,
       RING_FRAMES, BIT_PERFECT, WRITE_POS, PLUGIN_HEARTBEAT, LATE_IO, OVERWRITES, CAPS_GENERATION, NUMER, DENOM };

uint64_t etad_shm_new(void)
{
    void *m = mmap(NULL, sizeof(eta_shm), PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED, -1, 0);
    if (m == MAP_FAILED) return 0;
    eta_shm *s = m;
    s->magic = ETA_SHM_MAGIC;
    s->layout_version = ETA_SHM_LAYOUT_VERSION;
    s->ring_bytes = ETA_SHM_RING_BYTES;
    return (uint64_t)(uintptr_t)m;
}
void etad_shm_free(uint64_t h) { munmap((void *)(uintptr_t)h, sizeof(eta_shm)); }
uint64_t etad_shm_size(void) { return sizeof(eta_shm); }

#define S ((eta_shm *)(uintptr_t)h)
#define FIELD(f) atomic_load_explicit(&S->f, memory_order_acquire)
uint64_t etad_shm_get(uint64_t h, uint32_t field)
{
    switch (field) {
    case LINK_STATE: return FIELD(link_state);
    case DAEMON_HEARTBEAT: return FIELD(daemon_heartbeat);
    case RATE_OFFSET: return (uint64_t)FIELD(rate_offset_ppb);
    case BUFFER_MS: return FIELD(buffer_ms);
    case READ_POS: return FIELD(read_pos);
    case STREAM_BASE: return FIELD(stream_base);
    case SOURCE_OVERRIDE: return FIELD(source_override);
    case IO_RUNNING: return FIELD(io_running);
    case FORMAT_EPOCH: return FIELD(format_epoch);
    case PHYS: return S->phys;
    case RATE: return S->rate;
    case BYTES_PER_FRAME: return S->bytes_per_frame;
    case RING_FRAMES: return S->ring_frames;
    case BIT_PERFECT: return FIELD(bit_perfect);
    case WRITE_POS: return FIELD(write_pos);
    case PLUGIN_HEARTBEAT: return FIELD(plugin_heartbeat);
    case LATE_IO: return FIELD(late_io);
    case OVERWRITES: return FIELD(overwrites);
    case CAPS_GENERATION: return FIELD(caps_generation);
    case NUMER: return S->timebase.numer;
    case DENOM: return S->timebase.denom;
    }
    return 0;
}

#undef FIELD
#define FIELD(f) atomic_store_explicit(&S->f, v, memory_order_release)
void etad_shm_set(uint64_t h, uint32_t field, uint64_t v)   /* cut to the field's width */
{
    switch (field) {
    case LINK_STATE: FIELD(link_state); break;
    case RATE_OFFSET: FIELD(rate_offset_ppb); break;
    case BUFFER_MS: FIELD(buffer_ms); break;
    case READ_POS: FIELD(read_pos); break;
    case STREAM_BASE: FIELD(stream_base); break;
    case SOURCE_OVERRIDE: FIELD(source_override); break;
    case IO_RUNNING: FIELD(io_running); break;
    case BIT_PERFECT: FIELD(bit_perfect); break;
    case WRITE_POS: FIELD(write_pos); break;
    case PHYS: S->phys = (uint32_t)v; break;
    case RATE: S->rate = (uint32_t)v; break;
    case BYTES_PER_FRAME: S->bytes_per_frame = (uint32_t)v; break;
    case RING_FRAMES: S->ring_frames = (uint32_t)v; break;
    case NUMER: S->timebase.numer = (uint32_t)v; break;
    case DENOM: S->timebase.denom = (uint32_t)v; break;
    }
}

/* One more; only these are counted here */
void etad_shm_count(uint64_t h, uint32_t field)
{
    if (field == DAEMON_HEARTBEAT) atomic_fetch_add_explicit(&S->daemon_heartbeat, 1, memory_order_relaxed);
    if (field == PLUGIN_HEARTBEAT) atomic_fetch_add_explicit(&S->plugin_heartbeat, 1, memory_order_relaxed);
    if (field == FORMAT_EPOCH) atomic_fetch_add_explicit(&S->format_epoch, 1, memory_order_release);
}

/* 2.8.1's eta_anchor_publish and eta_anchor_read. host 0: no timeline. */
void etad_shm_mark(uint64_t h, uint64_t sample, uint64_t host, int64_t ppb)
{
    eta_anchor *a = &S->anchor;
    uint32_t s = atomic_load_explicit(&a->seq, memory_order_relaxed) | 1;
    atomic_store_explicit(&a->seq, s, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    atomic_store_explicit(&a->sample, sample, memory_order_relaxed);
    atomic_store_explicit(&a->host, host, memory_order_relaxed);
    atomic_store_explicit(&a->ppb, ppb, memory_order_relaxed);
    atomic_store_explicit(&a->seq, s + 1, memory_order_release);
}
void etad_shm_marked(uint64_t h, uint64_t *sample, uint64_t *host, int64_t *ppb)
{
    const eta_anchor *a = &S->anchor;
    for (int i = 0; i < 1000; i++) {   /* a write takes nanoseconds */
        uint32_t s = atomic_load_explicit(&a->seq, memory_order_acquire);
        *sample = atomic_load_explicit(&a->sample, memory_order_relaxed);
        *host = atomic_load_explicit(&a->host, memory_order_relaxed);
        *ppb = atomic_load_explicit(&a->ppb, memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        if (!(s & 1) && atomic_load_explicit(&a->seq, memory_order_relaxed) == s) return;
    }
    *sample = *host = 0;
    *ppb = 0;
}

/* n bytes from `at` on; what lies outside the ring stays as it is */
static uint8_t *within(uint64_t h, uint64_t at, uint64_t n) { return at <= ETA_SHM_RING_BYTES && n <= ETA_SHM_RING_BYTES - at ? S->ring + at : 0; }
void etad_shm_read(uint64_t h, uint64_t at, uint8_t *b, size_t n)
{
    const uint8_t *r = within(h, at, n);
    if (r) memcpy(b, r, n);
}
void etad_shm_write(uint64_t h, uint64_t at, const uint8_t *b, size_t n)
{
    uint8_t *r = within(h, at, n);
    if (r) memcpy(r, b, n);
}

/* What the device offers, each phys << 24 | rate, and its name */
void etad_shm_caps(uint64_t h, const uint32_t *offer, size_t n, const uint8_t *name, size_t len)
{
    uint32_t s = atomic_load_explicit(&S->caps_seq, memory_order_relaxed);
    if (n > ETA_SHM_FORMATS) n = ETA_SHM_FORMATS;
    if (len > sizeof S->device_name - 1) len = sizeof S->device_name - 1;
    atomic_store_explicit(&S->caps_seq, s + 1, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    S->n_formats = (uint32_t)n;
    for (size_t i = 0; i < n; i++) S->formats[i] = (eta_shm_format){ .phys = (uint8_t)(offer[i] >> 24), .rate = offer[i] & 0xFFFFFF };
    memcpy(S->device_name, name, len);
    S->device_name[len] = 0;
    atomic_store_explicit(&S->caps_seq, s + 2, memory_order_release);
    atomic_fetch_add_explicit(&S->caps_generation, 1, memory_order_release);
}
