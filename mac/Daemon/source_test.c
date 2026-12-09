/* Design item 41: `eta play` - the test signal or a WAV feeds the ring in the
 * plug-in's place. SPDX-License-Identifier: MIT
 *
 * It plays the plug-in's part exactly: format fields + format_epoch, a lap
 * timeline published in the anchor, ring writes ahead of that timeline. So the
 * sender path is the same as for real playback. The timeline starts only once
 * the stream is open, so the stream begins at the source's first frame (the
 * test-signal preamble). */
#include "etad.h"
#include "eta_testsignal.h"
#include "eta_timeline.h"
#include "eta_tuning.h"
#include <errno.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static struct {
    _Atomic bool active, stop;
    play_req r;
    eta_ts ts;
    eta_format fill_fmt;
    uint64_t end_pos;         /* 0 = no end yet */
    char name[128];
} P;

bool play_active(void) { return atomic_load(&P.active); }
const char *play_name(void) { return P.name; }
void play_stop(void) { atomic_store(&P.stop, true); }

static bool rd(int fd, void *b, size_t n)
{
    uint8_t *p = b;
    while (n) {
        ssize_t r = read(fd, p, n);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; return false; }
        p += r;
        n -= (size_t)r;
    }
    return true;
}

/* Leaves fd at the samples; returns frames, or 0 with *err set. */
static uint64_t wav_open(int fd, uint32_t *phys, uint32_t *rate, const char **err)
{
    uint8_t h[12], c[8], f[40];
    bool have_fmt = false;
    uint16_t bpf = 0;
    static char why[96];
    /* The descriptor shares its file offset with whoever opened it: start from the top. */
    errno = 0;
    if (lseek(fd, 0, SEEK_SET) < 0 || !rd(fd, h, 12)) {
        snprintf(why, sizeof why, "can't read the file in etad: %s", errno ? strerror(errno) : "too short");
        *err = why;
        fprintf(stderr, "etad: %s (fd %d)\n", why, fd);
        return 0;
    }
    *err = "not a WAV";
    if (memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return 0;
    while (rd(fd, c, 8)) {
        uint32_t n = eta_get32(c + 4);
        if (!memcmp(c, "fmt ", 4) && n >= 16 && n <= sizeof f) {
            if (!rd(fd, f, n)) break;
            uint16_t tag = eta_get16(f), ch = eta_get16(f + 2), bits = eta_get16(f + 14);
            if (tag == 0xFFFE && n >= 26) tag = eta_get16(f + 24);
            *rate = eta_get32(f + 4);
            *phys = bits == 16 ? ETA_SHM_PHYS_S16 : bits == 24 ? ETA_SHM_PHYS_S24_3 : bits == 32 ? ETA_SHM_PHYS_S32 : 99;
            bpf = eta_get16(f + 12);
            if (tag != 1 || ch != 2 || *phys == 99 || bpf != ch * bits / 8) { *err = "WAV must be stereo 16/24/32-bit integer PCM"; return 0; }
            have_fmt = true;
            if (n & 1) lseek(fd, 1, SEEK_CUR);
        } else if (!memcmp(c, "data", 4) && have_fmt) {
            *err = NULL;   /* success: callers treat any *err as a failure */
            return n / bpf;
        } else if (lseek(fd, n + (n & 1), SEEK_CUR) < 0) {
            break;
        }
    }
    *err = "WAV has no fmt or data chunk";
    return 0;
}

static uint32_t bpf_of(uint32_t phys)
{
    static const uint32_t b[] = { 4, 6, 8, 8, 8 };
    return phys < 5 ? b[phys] : 0;
}

/* Write frames [pos, pos + n) of the source into the ring. Returns frames written. */
static uint32_t fill(uint64_t pos, uint32_t n)
{
    eta_shm *s = W.shm;
    uint32_t rf = s->ring_frames, bpf = s->bytes_per_frame, done = 0;
    while (done < n) {
        uint32_t at = (uint32_t)((pos + done) % rf), k = rf - at < n - done ? rf - at : n - done;
        uint8_t *dst = s->ring + (size_t)at * bpf;
        if (P.r.file) {   /* read whole frames: a short read must not split one */
            size_t want = (size_t)k * bpf, got = 0;
            while (got < want) {
                ssize_t r = read(P.r.fd, dst + got, want - got);
                if (r < 0 && errno == EINTR) continue;
                if (r <= 0) break;
                got += (size_t)r;
            }
            if (got < want) { done += (uint32_t)(got / bpf); break; }   /* end of file */
        } else {
            eta_ts_fill(&P.ts, P.fill_fmt, pos + done, k, dst);
        }
        done += k;
    }
    return done;
}

static void *thread_main(void *arg)
{
    (void)arg;
    eta_shm *s = W.shm;
    mach_timebase_info_data_t mtb;
    mach_timebase_info(&mtb);
    /* Wait until control has the stream open, then start the timeline at sample 0. */
    while (!atomic_load(&P.stop) && atomic_load_explicit(&s->link_state, memory_order_acquire) != ETA_LINK_STREAMING) {
        struct timespec t = { 0, 2000000 };
        nanosleep(&t, NULL);
    }
    uint32_t rf = s->ring_frames, rate = s->rate;
    uint64_t wp = fill(0, rate * ETA_TARGET_MS / 1000);   /* write ahead before the first anchor */
    bool eof = wp < rate * ETA_TARGET_MS / 1000 && P.r.file;
    atomic_store_explicit(&s->write_pos, wp, memory_order_release);
    eta_lap cur, next;
    int64_t ppb = atomic_load(&s->rate_offset_ppb);
    /* Laps of 250 ms (design: Timeline), not the ring length: the offset takes effect once per lap. */
    eta_lap_init(&cur, mach_absolute_time(), rate * ETA_MAC_RING_MS / 1000, rate, s->timebase);
    next = cur;
    eta_lap_next(&next, ppb);
    eta_anchor_publish(&s->anchor, &cur, ppb);
    while (!atomic_load(&P.stop)) {
        uint64_t now = mach_absolute_time();
        while (now >= next.host) {   /* a new lap takes etad's current offset */
            cur = next;
            ppb = atomic_load(&s->rate_offset_ppb);
            eta_lap_next(&next, ppb);
            eta_anchor_publish(&s->anchor, &cur, ppb);
        }
        eta_anchor_val a = eta_anchor_read(&s->anchor);
        int64_t target = eta_target_pos(&a, now, rate, &s->timebase);
        uint64_t rp = atomic_load_explicit(&s->read_pos, memory_order_acquire);
        if (!eof) {   /* stay 50 ms ahead of the timeline, never over unread frames */
            uint64_t want = (uint64_t)(target < 0 ? 0 : target) + rate * ETA_TARGET_MS / 1000;
            if (P.end_pos && want > P.end_pos) want = P.end_pos;
            if (want > rp + rf) want = rp + rf;
            if (want > wp) {
                uint32_t got = fill(wp, (uint32_t)(want - wp));
                if (got < want - wp && P.r.file) { eof = true; P.end_pos = wp + got; }
                wp += got;
                atomic_store_explicit(&s->write_pos, wp, memory_order_release);
                atomic_fetch_add_explicit(&s->plugin_heartbeat, 1, memory_order_relaxed);
            }
            if (P.end_pos && wp >= P.end_pos) eof = true;
        }
        if (eof && rp >= wp) break;   /* everything sent */
        struct timespec t = { 0, 1000000 };
        nanosleep(&t, NULL);
    }
    fprintf(stderr, "etad: play finished (%s)\n", P.name);
    eta_lap none = { 0 };
    eta_anchor_publish(&s->anchor, &none, 0);   /* no timeline until the plug-in publishes its own */
    atomic_store_explicit(&s->source_override, 0, memory_order_release);
    if (P.r.file) close(P.r.fd);
    atomic_store(&P.active, false);
    control_wake();
    return NULL;
}

int play_start(const play_req *r, const char **err)
{
    if (atomic_load(&P.active)) {
        play_stop();
        for (int i = 0; i < 200 && atomic_load(&P.active); i++) usleep(10000);
        if (atomic_load(&P.active)) { *err = "previous play did not stop"; return -1; }
    }
    memset(&P.r, 0, sizeof P.r);
    P.r = *r;
    P.end_pos = 0;
    uint32_t phys = r->phys, rate = r->rate;
    if (r->file) {
        uint64_t frames = wav_open(r->fd, &phys, &rate, err);
        if (!frames) { close(r->fd); return -1; }
        P.end_pos = frames;
        snprintf(P.name, sizeof P.name, "%s", r->name);
    } else {
        static const eta_format ff[] = { ETA_FMT_S16_LE, ETA_FMT_S24_3LE, ETA_FMT_S24_LE, ETA_FMT_S32_LE };
        if (phys > ETA_SHM_PHYS_S32 || !rate) { *err = "testsignal needs format S16|S24|S32 and a rate"; return -1; }
        P.fill_fmt = ff[phys];
        P.ts = (eta_ts){ r->seed, 0, (uint8_t)(phys == ETA_SHM_PHYS_S16 ? 16 : phys == ETA_SHM_PHYS_S32 ? 32 : 24) };
        snprintf(P.name, sizeof P.name, "test signal, seed %llu", (unsigned long long)r->seed);
    }
    if (r->seconds > 0) {
        uint64_t lim = (uint64_t)(r->seconds * rate);
        if (!P.end_pos || lim < P.end_pos) P.end_pos = lim;
    }
    eta_shm *s = W.shm;
    mach_timebase_info_data_t mtb;
    mach_timebase_info(&mtb);
    atomic_store_explicit(&s->source_override, 1, memory_order_release);   /* the plug-in's IO is ignored */
    eta_lap none = { 0 };
    eta_anchor_publish(&s->anchor, &none, 0);   /* no timeline until the stream opens */
    s->phys = phys;
    s->rate = rate;
    s->bytes_per_frame = bpf_of(phys);
    s->ring_frames = s->ring_bytes / s->bytes_per_frame;
    s->timebase = (eta_timebase){ mtb.numer, mtb.denom };
    atomic_store_explicit(&s->bit_perfect, 1, memory_order_relaxed);
    atomic_store_explicit(&s->write_pos, 0, memory_order_relaxed);
    atomic_fetch_add_explicit(&s->format_epoch, 1, memory_order_release);
    atomic_store(&P.stop, false);
    atomic_store(&P.active, true);
    fprintf(stderr, "etad: play %s: format %u at %u Hz\n", P.name, phys, rate);
    pthread_t t;
    pthread_create(&t, NULL, thread_main, NULL);
    pthread_detach(t);
    control_wake();
    return 0;
}
