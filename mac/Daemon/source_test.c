/* Design item 41: `eta play`, the bit-perfect player: lossless files (decode.c) or the test
 * signal feed the ring in the plug-in's place. SPDX-License-Identifier: MIT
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
    _Atomic bool active, stop, paused, want_pause, want_resume;
    _Atomic bool published;        /* the current segment's format is in the shm: control may open a stream for it */
    _Atomic int skip;              /* +1 next, -1 previous; taken by the play thread */
    _Atomic int64_t seek_ms;       /* -1, or where to go in the current track */
    play_req r;                    /* tracks (file) or the test signal */
    int idx;                       /* current track */
    dec *d;                        /* its decoder, or NULL */
    uint32_t tphys, trate;         /* its format */
    uint32_t tdsd;                 /* a DSD track: its DSD rate; 0 for PCM */
    bool tdop;                     /* that DSD track goes as DoP */
    uint64_t tframes, tpos;        /* its length; frames read from it so far */
    uint32_t phys, rate;           /* the stream's format (a segment: tracks in one format, gapless) */
    eta_ts ts;
    eta_format fill_fmt;
    uint64_t total, limit;         /* frames written in all; --seconds (0 = none) */
    uint64_t seg_pos0;             /* stream position where the current track began (for its position) */
    uint64_t pos_base;             /* the track frame at seg_pos0 (non-zero after a seek or a pause) */
    pthread_mutex_t mu;            /* name, index, lengths for status */
    char name[128];
} P = { .mu = PTHREAD_MUTEX_INITIALIZER, .seek_ms = -1 };

/* The next track's file, read into RAM in the background while this one plays, so a gapless
 * change never waits on the disk. */
static struct { pthread_t t; bool running; int i; uint8_t *ram; size_t size; } pre;

static void *pre_main(void *arg)
{
    (void)arg;
    int fd = dup(P.r.fd[pre.i]);
    pre.ram = ram_load(fd, &pre.size);
    if (fd >= 0) close(fd);
    return NULL;
}

/* Track i's preloaded bytes (yours to free), or NULL; any other preload is thrown away. */
static uint8_t *pre_take(int i, size_t *size)
{
    if (!pre.running) return NULL;
    pthread_join(pre.t, NULL);
    pre.running = false;
    if (pre.i == i && pre.ram) { *size = pre.size; return pre.ram; }
    free(pre.ram);
    return NULL;
}

static void pre_start(int i)
{
    if (i < 0 || i >= P.r.n) return;
    pre.i = i;
    pre.ram = NULL;
    pre.running = !pthread_create(&pre.t, NULL, pre_main, NULL);
}

bool play_active(void) { return atomic_load(&P.active); }
bool play_ready(void) { return atomic_load(&P.published); }
bool play_paused(void) { return atomic_load(&P.paused); }
void play_stop(void) { atomic_store(&P.stop, true); }
void play_pause(void) { if (atomic_load(&P.active)) atomic_store(&P.want_pause, true); }
void play_resume(void) { atomic_store(&P.want_resume, true); }
void play_skip(int dir) { if (atomic_load(&P.active)) atomic_store(&P.skip, dir); }
void play_seek(double s) { if (atomic_load(&P.active) && s >= 0) atomic_store(&P.seek_ms, (int64_t)(s * 1000)); }

const char *play_name(void) { return P.name; }

void play_info(play_status *o)
{
    memset(o, 0, sizeof *o);
    o->active = atomic_load(&P.active);
    if (!o->active) return;
    eta_shm *s = W.shm;
    pthread_mutex_lock(&P.mu);
    snprintf(o->name, sizeof o->name, "%s", P.name);
    o->index = P.idx;
    o->count = P.r.file ? P.r.n : 1;
    o->phys = P.phys;
    o->rate = P.rate;
    o->dsd_rate = P.r.file ? P.tdsd : 0;
    o->dop = o->dsd_rate && P.tdop;
    o->duration_s = P.rate && P.tframes ? (double)P.tframes / P.rate : 0;
    uint64_t rp = atomic_load_explicit(&s->read_pos, memory_order_acquire);   /* frames sent: what the DAC is about to play */
    o->position_s = P.rate ? (double)((rp > P.seg_pos0 ? rp - P.seg_pos0 : 0) + P.pos_base) / P.rate : 0;
    if (o->duration_s && o->position_s > o->duration_s) o->position_s = o->duration_s;
    pthread_mutex_unlock(&P.mu);
    o->paused = atomic_load(&P.paused);
}

/* Open track i (closing the current one). False: unplayable, logged and skipped by the caller. */
static bool open_track(int i)
{
    if (P.d) dec_close(P.d);
    P.d = NULL;
    const char *err;
    size_t size = 0;
    uint8_t *ram = pre_take(i, &size);
    uint32_t phys, rate;
    uint64_t frames;
    /* dup: keep the original, so `previous` can reopen it */
    dec *d = ram ? dec_open_mem(ram, size, &phys, &rate, &frames, &err) : dec_open(dup(P.r.fd[i]), &phys, &rate, &frames, &err);
    if (!d) {
        fprintf(stderr, "etad: play: skipping %s: %s\n", P.r.name[i], err);
        return false;
    }
    uint32_t dsd = phys == ETA_SHM_PHYS_DSD32 ? rate * 32 : 0;
    bool dop = dsd && control_dsd_use_dop(rate);
    if (dop) {   /* setting dsd, or a receiver without native DSD here */
        dec_set_dop(d);
        phys = ETA_SHM_PHYS_S24_3;
        rate *= 2;
        frames *= 2;
    }
    pre_start(i + 1);
    pthread_mutex_lock(&P.mu);
    P.d = d;
    P.idx = i;
    P.tphys = phys;
    P.trate = rate;
    P.tdsd = dsd;
    P.tdop = dop;
    P.tframes = frames;
    P.tpos = 0;
    P.pos_base = 0;
    snprintf(P.name, sizeof P.name, "%s", P.r.name[i]);
    pthread_mutex_unlock(&P.mu);
    fprintf(stderr, "etad: play %d/%d: %s (format %u, %u Hz, %.1f s)\n", i + 1, P.r.n, P.r.name[i], phys, rate,
            rate ? (double)frames / rate : 0);
    return true;
}

/* The next playable track from i on (in direction dir), or false at the end. */
static bool open_from(int i, int dir)
{
    for (; i >= 0 && i < P.r.n; i += dir)
        if (open_track(i)) return true;
    return false;
}

static uint32_t bpf_of(uint32_t phys)
{
    static const uint32_t b[] = { 4, 6, 8, 8, 8, 8 };
    return phys < 6 ? b[phys] : 0;
}

/* Write stream frames [pos, pos + n) into the ring. Crosses into the next track when it has the same
 * format (gapless); returns fewer than n where the segment ends (last track, or a format change). */
static uint32_t fill(uint64_t pos, uint32_t n)
{
    eta_shm *s = W.shm;
    uint32_t rf = s->ring_frames, bpf = s->bytes_per_frame, done = 0;
    if (P.limit && P.total + n > P.limit) n = P.total < P.limit ? (uint32_t)(P.limit - P.total) : 0;
    while (done < n) {
        uint32_t at = (uint32_t)((pos + done) % rf), k = rf - at < n - done ? rf - at : n - done;
        uint8_t *dst = s->ring + (size_t)at * bpf;
        if (P.r.file) {
            if (!P.d) break;
            uint32_t got = dec_read(P.d, dst, k);
            P.tpos += got;
            done += got;
            if (got < k) {   /* end of this track: on to the next, in this stream if the format matches */
                int next = P.idx + 1;
                if (!open_from(next, 1)) { dec_close(P.d); P.d = NULL; P.idx = P.r.n; break; }
                if (P.tphys != P.phys || P.trate != P.rate) break;   /* a new stream for it */
                pthread_mutex_lock(&P.mu);
                P.seg_pos0 = pos + done;
                pthread_mutex_unlock(&P.mu);
            }
        } else {
            eta_ts_fill(&P.ts, P.fill_fmt, pos + done, k, dst);
            done += k;
        }
    }
    P.total += done;
    return done;
}

static bool link_streaming(void) { return atomic_load_explicit(&W.shm->link_state, memory_order_acquire) == ETA_LINK_STREAMING; }

static void nap(void) { struct timespec t = { 0, 2000000 }; nanosleep(&t, NULL); }

/* Announce the segment's format the way the plug-in would; control (re)opens the stream for it. */
static void publish_format(void)
{
    eta_shm *s = W.shm;
    mach_timebase_info_data_t mtb;
    mach_timebase_info(&mtb);
    eta_lap none = { 0 };
    eta_anchor_publish(&s->anchor, &none, 0);   /* no timeline until the stream opens */
    s->phys = P.phys;
    s->rate = P.rate;
    s->bytes_per_frame = bpf_of(P.phys);
    s->ring_frames = s->ring_bytes / s->bytes_per_frame;
    s->timebase = (eta_timebase){ mtb.numer, mtb.denom };
    atomic_store_explicit(&s->bit_perfect, 1, memory_order_relaxed);
    atomic_store_explicit(&s->write_pos, 0, memory_order_relaxed);
    atomic_fetch_add_explicit(&s->format_epoch, 1, memory_order_release);
    atomic_store(&P.published, true);
    control_wake();
}

enum { SEG_END, SEG_STOP, SEG_PAUSE, SEG_SKIP, SEG_SEEK };

/* One stream: wait for it to open, then keep the ring 50 ms ahead of its timeline. */
static int segment(bool reopen)
{
    eta_shm *s = W.shm;
    publish_format();
    /* a stream already open (another format, or before a skip) closes first; then wait for the new one */
    for (int i = 0; reopen && i < 1000 && link_streaming() && !atomic_load(&P.stop); i++) nap();
    while (!link_streaming()) {
        if (atomic_load(&P.stop)) return SEG_STOP;
        if (atomic_load(&P.skip)) return SEG_SKIP;
        nap();
    }
    uint32_t rf = s->ring_frames, rate = s->rate, ahead = rate * ETA_TARGET_MS / 1000;
    pthread_mutex_lock(&P.mu);
    P.seg_pos0 = 0;
    pthread_mutex_unlock(&P.mu);
    uint64_t wp = fill(0, ahead), end = wp < ahead ? wp : 0;   /* write ahead before the first anchor */
    atomic_store_explicit(&s->write_pos, wp, memory_order_release);
    eta_lap cur, next;
    int64_t ppb = atomic_load(&s->rate_offset_ppb);
    /* Laps of 250 ms (design: Timeline), not the ring length: the offset takes effect once per lap. */
    eta_lap_init(&cur, mach_absolute_time(), rate * ETA_MAC_RING_MS / 1000, rate, s->timebase);
    next = cur;
    eta_lap_next(&next, ppb);
    eta_anchor_publish(&s->anchor, &cur, ppb);
    int why = SEG_END;
    while (1) {
        if (atomic_load(&P.stop)) { why = SEG_STOP; break; }
        if (atomic_exchange(&P.want_pause, false)) { why = SEG_PAUSE; break; }
        if (atomic_load(&P.skip)) { why = SEG_SKIP; break; }
        if (atomic_load(&P.seek_ms) >= 0) { why = SEG_SEEK; break; }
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
        if (!end) {   /* stay 50 ms ahead of the timeline, never over unread frames */
            uint64_t want = (uint64_t)(target < 0 ? 0 : target) + ahead;
            if (want > rp + rf) want = rp + rf;
            if (want > wp) {
                uint32_t got = fill(wp, (uint32_t)(want - wp));
                if (got < want - wp) end = wp + got;
                wp += got;
                atomic_store_explicit(&s->write_pos, wp, memory_order_release);
                atomic_fetch_add_explicit(&s->plugin_heartbeat, 1, memory_order_relaxed);
                if (end && end == wp && wp == 0) end = 1;   /* an empty segment still ends */
            }
        }
        if (end && rp >= wp) break;   /* everything sent */
        struct timespec t = { 0, 1000000 };
        nanosleep(&t, NULL);
    }
    if (why == SEG_PAUSE && P.d) {   /* resume where the DAC stopped, not where decoding had got to */
        uint64_t rp = atomic_load_explicit(&s->read_pos, memory_order_acquire), unsent = wp > rp ? wp - rp : 0;
        uint64_t back = unsent <= P.tpos ? P.tpos - unsent : 0;
        if (!dec_seek(P.d, back)) { P.tpos = back; pthread_mutex_lock(&P.mu); P.pos_base = back; pthread_mutex_unlock(&P.mu); }
    }
    eta_lap none = { 0 };
    eta_anchor_publish(&s->anchor, &none, 0);
    return why;
}

static void *thread_main(void *arg)
{
    (void)arg;
    eta_shm *s = W.shm;
    bool reopen = false;
    if (P.r.file && !open_from(P.r.start, 1)) goto done;
    while (!atomic_load(&P.stop)) {
        if (P.r.file && !P.d) break;   /* past the last track */
        int64_t ms = atomic_exchange(&P.seek_ms, -1);
        if (ms >= 0 && P.d) {   /* go there in this track: a new stream starts at that frame */
            uint64_t f = (uint64_t)ms * P.trate / 1000;
            if (P.tframes && f >= P.tframes) f = P.tframes - 1;
            if (!dec_seek(P.d, f)) { P.tpos = f; pthread_mutex_lock(&P.mu); P.pos_base = f; pthread_mutex_unlock(&P.mu); }
        }
        P.phys = P.r.file ? P.tphys : P.r.phys;
        P.rate = P.r.file ? P.trate : P.r.rate;
        int why = segment(reopen);
        reopen = true;
        if (why == SEG_STOP) break;
        if (why == SEG_PAUSE) {
            atomic_store(&P.paused, true);   /* control closes the stream (wants_stream is false) */
            control_wake();
            atomic_store(&P.want_resume, false);
            while (!atomic_load(&P.stop) && !atomic_load(&P.skip) && atomic_load(&P.seek_ms) < 0 &&
                   !atomic_exchange(&P.want_resume, false)) nap();
            atomic_store(&P.paused, false);
            control_wake();
            reopen = false;   /* the stream is already closed */
            continue;
        }
        if (why == SEG_SKIP && P.r.file) {
            int dir = atomic_exchange(&P.skip, 0);
            /* previous: restart this track if more than 3 s of it has played */
            int to = dir > 0 ? P.idx + 1 : (P.tpos > 3ull * P.trate ? P.idx : P.idx - 1);
            if (to < 0) to = 0;
            if (!open_from(to, dir > 0 ? 1 : -1) && !(dir < 0 && open_from(to, 1))) break;
            continue;
        }
        if (!P.r.file) break;   /* the test signal ends at its limit */
    }
done:
    fprintf(stderr, "etad: play finished\n");
    eta_lap none = { 0 };
    eta_anchor_publish(&s->anchor, &none, 0);   /* no timeline until the plug-in publishes its own */
    atomic_store_explicit(&s->source_override, 0, memory_order_release);
    if (P.d) dec_close(P.d);
    P.d = NULL;
    size_t unused;
    free(pre_take(-1, &unused));
    for (int i = 0; P.r.file && i < P.r.n; i++) close(P.r.fd[i]);
    atomic_store(&P.paused, false);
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
    P.r = *r;
    P.idx = 0;
    P.d = NULL;
    P.total = 0;
    P.limit = 0;
    *err = NULL;
    if (!r->file) {
        static const eta_format ff[] = { ETA_FMT_S16_LE, ETA_FMT_S24_3LE, ETA_FMT_S24_LE, ETA_FMT_S32_LE };
        if (r->phys > ETA_SHM_PHYS_S32 || !r->rate) { *err = "testsignal needs format S16|S24|S32 and a rate"; return -1; }
        P.fill_fmt = ff[r->phys];
        P.ts = (eta_ts){ r->seed, 0, (uint8_t)(r->phys == ETA_SHM_PHYS_S16 ? 16 : r->phys == ETA_SHM_PHYS_S32 ? 32 : 24) };
        snprintf(P.name, sizeof P.name, "test signal, seed %llu", (unsigned long long)r->seed);
        if (r->seconds > 0) P.limit = (uint64_t)(r->seconds * r->rate);
        P.tframes = P.limit;
    } else if (r->n <= 0) {
        *err = "no files";
        return -1;
    } else if (r->start < 0 || r->start >= r->n) {
        P.r.start = 0;
    } else if (r->seconds > 0) {
        P.limit = (uint64_t)(r->seconds * 44100);   /* approximate across formats; for tests */
    }
    atomic_store_explicit(&W.shm->source_override, 1, memory_order_release);   /* the plug-in's IO is ignored */
    atomic_store(&P.stop, false);
    atomic_store(&P.skip, 0);
    atomic_store(&P.seek_ms, -1);
    atomic_store(&P.want_pause, false);
    atomic_store(&P.want_resume, false);
    atomic_store(&P.paused, false);
    atomic_store(&P.published, false);   /* until the first file is loaded and its format published */
    atomic_store(&P.active, true);
    pthread_t t;
    pthread_create(&t, NULL, thread_main, NULL);
    pthread_detach(t);
    control_wake();
    return 0;
}
