/* Design item 41: `eta play`, the bit-perfect player: files (decode.c) or the test
 * signal feed the ring in the plug-in's place. SPDX-License-Identifier: MIT
 *
 * It plays the plug-in's part exactly: format fields + format_epoch, a lap
 * timeline published in the anchor, ring writes ahead of that timeline. So the
 * sender path is the same as for real playback. The timeline starts only once
 * the stream is open, so the stream begins at the source's first frame (the
 * test-signal preamble). */
#include "etad.h"
#include "../../linux/eta-send/eta_up.h"
#include "eta_testsignal.h"
#include "eta_timeline.h"
#include "eta_tuning.h"
#include <errno.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static struct {
    _Atomic bool active, stop;
    _Atomic bool paused;           /* reached: the stream may close. Only the play thread sets it */
    _Atomic int hold;              /* 1: the user wants it paused; pause, resume, toggle, skip and seek set it, the play thread follows */
    _Atomic bool published;        /* the current segment's format is in the shm: control may open a stream for it */
    _Atomic int skip;              /* tracks to go on (+) or back (-), summed up; taken by the play thread */
    _Atomic int64_t seek_ms;       /* -1, or where to go in the current track */
    play_req r;                    /* tracks (file) or the test signal */
    int idx;                       /* current track */
    dec *d;                        /* its decoder, or NULL */
    uint32_t tphys, trate;         /* its format */
    uint32_t tdsd;                 /* a DSD track: its DSD rate; 0 for PCM */
    bool tdop;                     /* that DSD track goes as DoP */
    bool texact;                   /* bit-perfect: not lossy or float */
    _Atomic bool live;             /* it comes through a pipe as it plays */
    uint64_t tframes, tpos;        /* its length; frames read from it so far */
    eta_up up;                     /* a lossy song goes through it (eta_up.h), from one into the next without a gap */
    uint32_t times;                /* so many times its own rate; 1: as it is */
    bool up_on, up_last;           /* the next song goes on where this one ended; or it has nothing to go on with, and the filter's rest is due */
    uint32_t lag;                  /* so many frames of the song before come first */
    int last;                      /* the track read before it, to its end: last_pos frames */
    uint64_t last_pos;
    uint32_t phys, rate;           /* the stream's format (a segment: tracks in one format, gapless) */
    eta_ts ts;
    eta_format fill_fmt;
    uint64_t total, limit;         /* frames written in all; --seconds (0 = none) */
    uint64_t seg_pos0;             /* stream position where the current track began (for its position); UINT64_MAX until its stream starts */
    uint64_t pos_base;             /* the track frame at seg_pos0 (non-zero after a seek or a pause) */
    pthread_mutex_t mu;            /* name, index, lengths for status */
    char name[128];
    _Atomic bool fresh;            /* published, and the stream for it hasn't begun */
    _Atomic bool again;            /* play_again() */
    uint64_t asked;                /* since when a pause waits for the receiver's answer; 0: none does */
    int songs;                     /* sent ahead (SPEC 10.4): the songs in this stream; 0: not sent ahead */
    struct { uint64_t pos, from, frames; int idx; uint32_t dsd; bool dop, exact; } song[PLAY_MAX_TRACKS];   /* where each begins: in the stream, in the file */
} P = { .mu = PTHREAD_MUTEX_INITIALIZER, .seek_ms = -1 };

/* A song and its format. */
typedef struct { dec *d; uint32_t phys, rate; uint64_t frames; const char *err; } song;

/* The next track, opened in the background while this one plays, so a gapless
 * change never waits on the disk. */
static struct { pthread_t t; bool running, there; _Atomic bool quit; int i; song s; } pre;

static bool stopping(void) { return atomic_load(&P.stop); }
static bool pre_quit(void) { return atomic_load(&pre.quit) || stopping(); }

static void *pre_main(void *arg)
{
    (void)arg;
    struct stat st;
    if (!fstat(P.r.fd[pre.i], &st) && !S_ISFIFO(st.st_mode))   /* live sound is opened when it is its turn */
        pre.s.d = dec_open(dup(P.r.fd[pre.i]), &pre.s.phys, &pre.s.rate, &pre.s.frames, &pre.s.err, pre_quit);
    return NULL;
}

/* Track i as preloaded (yours to close), or none; any other preload is thrown away. */
static song pre_take(int i)
{
    if (!pre.running) return (song){ 0 };
    if (pre.i != i) atomic_store(&pre.quit, true);
    if (!pre.there) pthread_join(pre.t, NULL);
    pre.running = false;
    if (pre.i == i) return pre.s;
    if (pre.s.d) dec_close(pre.s.d);
    return (song){ 0 };
}

static void pre_start(int i)
{
    if (i < 0 || i >= P.r.n) return;
    pre.i = i;
    pre.there = false;
    pre.s = (song){ 0 };
    atomic_store(&pre.quit, false);
    pre.running = !pthread_create(&pre.t, NULL, pre_main, NULL);
}

bool play_active(void) { return atomic_load(&P.active); }
bool play_ready(void) { return atomic_load(&P.published); }
bool play_paused(void) { return atomic_load(&P.paused); }
void play_stop(void) { atomic_store(&P.stop, true); }
void play_pause(void) { if (atomic_load(&P.active)) atomic_store(&P.hold, 1); }
void play_resume(void) { atomic_store(&P.hold, 0); control_play(); }
void play_toggle(void) { if (atomic_load(&P.active) && atomic_fetch_xor(&P.hold, 1)) control_play(); }
/* A skip or a jump plays: it ends the pause before it, here and not when it is taken, so that a pause pressed after it counts */
void play_skip(int dir) { if (atomic_load(&P.active)) { atomic_store(&P.hold, 0); atomic_fetch_add(&P.skip, dir); control_play(); } }
void play_seek(double s) { if (atomic_load(&P.active) && s >= 0) { atomic_store(&P.hold, 0); atomic_store(&P.seek_ms, (int64_t)(s * 1000)); control_play(); } }

bool play_whole(void) { return P.r.file && !atomic_load(&P.live) && atomic_load(&P.fresh); }
void play_again(void) { if (atomic_load(&P.active)) atomic_store(&P.again, true); }

/* The song at this place of the stream (P.mu held, or the play thread) */
static int song_of(uint64_t pos)
{
    int i = P.songs - 1;
    while (i > 0 && P.song[i].pos > pos) i--;
    return i;
}

const char *play_name(void) { return P.name; }

void play_info(play_status *o)
{
    memset(o, 0, sizeof *o);
    o->active = atomic_load(&P.active) && !stopping();   /* stopped: whatever is still being put away doesn't play */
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
    o->exact = !P.r.file || P.texact;
    o->duration_s = P.rate && P.tframes ? (double)P.tframes / P.rate : 0;
    uint64_t rp = atomic_load_explicit(&s->read_pos, memory_order_acquire);   /* frames sent: what the DAC is about to play */
    o->position_s = P.rate ? (double)((rp > P.seg_pos0 ? rp - P.seg_pos0 : 0) + P.pos_base) / P.rate : 0;
    o->paused = atomic_load(&P.hold);
    if (P.songs) {   /* sent ahead: what the DAC plays, not what is decoded */
        uint64_t now = etad_now_ns(), at = ahead_heard(now);
        int i = song_of(at);
        o->index = P.song[i].idx;
        snprintf(o->name, sizeof o->name, "%s", P.r.name[o->index]);
        o->dsd_rate = P.song[i].dsd;
        o->dop = P.song[i].dop;
        o->exact = P.song[i].exact;
        o->duration_s = (double)P.song[i].frames / P.rate;
        o->position_s = (double)(at - P.song[i].pos + P.song[i].from) / P.rate;
        o->pausing = o->paused && P.asked && now - P.asked > 1000000000ull;
    }
    if (o->duration_s && o->position_s > o->duration_s) o->position_s = o->duration_s;
    pthread_mutex_unlock(&P.mu);
}

static uint32_t up_more(void *d, uint8_t *out, uint32_t frames) { return dec_read(d, out, frames); }

/* The song's next frames as they are sent; fewer at its end. */
static uint32_t song_read(uint8_t *out, uint32_t n)
{
    uint32_t k = P.times > 1 ? eta_up_read(&P.up, up_more, P.d, out, n, P.up_last) : dec_read(P.d, out, n), lag = k < P.lag ? k : P.lag;
    P.lag -= lag;
    P.tpos += k - lag;
    return k;
}
static int song_seek(uint64_t f)
{
    if (dec_seek(P.d, P.times > 1 ? eta_up_from(&P.up, f) : f)) return -1;
    if (P.times > 1) eta_up_at(&P.up, f, up_more, P.d);
    P.up_last = false;
    P.lag = 0;
    return 0;
}
/* song_read gave fewer frames. true: on to the next song. false: the filter has the last ones, read on: the next song doesn't go on through it. */
static bool song_over(void)
{
    if (P.times < 2 || P.up_last) return true;
    if (pre.running && pre.i == P.idx + 1) {
        if (!pre.there) pthread_join(pre.t, NULL);   /* open_track waits for it just the same */
        pre.there = true;
        P.up_on = pre.s.d && dec_lossy(pre.s.d) && pre.s.phys == ETA_SHM_PHYS_S24_3 && pre.s.rate * P.times == P.trate;
    }
    P.up_last = !P.up_on;
    return P.up_on;
}

/* Open track i (closing the current one), to go on at `from`, in frames of the stream so far. Status shows the song and its
 * place in one step: looking up a place can take a while. False: unplayable, logged and skipped by the caller. */
static bool open_track(int i, uint64_t from)
{
    if (P.d) dec_close(P.d);
    P.d = NULL;
    song s = pre_take(i);
    if (!s.d && !stopping()) s.d = dec_open(dup(P.r.fd[i]), &s.phys, &s.rate, &s.frames, &s.err, stopping);   /* dup: keep the original, so `previous` can reopen it */
    dec *d = s.d;
    if (stopping()) { if (d) dec_close(d); return false; }
    uint32_t phys = s.phys, rate = s.rate;
    uint64_t frames = s.frames;
    if (!d) {
        fprintf(stderr, "etad: play: skipping %s: %s\n", P.r.name[i], s.err);
        return false;
    }
    uint32_t dsd = phys == ETA_SHM_PHYS_DSD32 ? rate * 32 : 0;
    uint32_t word = rate;
    bool dither = false;
    int way = dsd ? control_dsd_way(word, &phys, &rate, &dither) : DSD_NATIVE;
    bool on = P.up_on && i == P.idx + 1 && !from;   /* it goes on through the filter */
    P.up_on = false;
    uint32_t times = dec_lossy(d) && phys == ETA_SHM_PHYS_S24_3 ? control_up_rate(rate, &dither) / rate : 1;
    if (times > 1 && !(on && times == P.up.times) && !eta_up_open(&P.up, times, dither)) times = 1;
    rate *= times;
    frames *= times;
    if (!control_takes(phys, rate) || (way == DSD_PCM && !dec_set_pcm(d, phys, rate, dither))) {
        control_skips(rate, dsd);
        dec_close(d);
        return false;
    }
    if (way == DSD_PCM) {
        frames = frames * rate / word;
        fprintf(stderr, "etad: play: DSD made into PCM%s\n", dither ? ", with dither" : "");
    }
    bool dop = way == DSD_DOP;
    if (dop) {   /* setting dsd, or a receiver without native DSD here */
        dec_set_dop(d);
        frames *= 2;
    }
    if (from && P.rate != rate) from = from * rate / P.rate;
    if (frames && from > frames) from = frames;
    if (from && dec_seek(d, times > 1 ? eta_up_from(&P.up, from) : from)) from = 0;
    else if (from && times > 1) eta_up_at(&P.up, from, up_more, d);
    pre_start(i + 1);
    pthread_mutex_lock(&P.mu);
    P.d = d;
    P.idx = i;
    P.tphys = phys;
    P.trate = rate;
    P.times = times;
    P.up_last = false;
    P.lag = on && times > 1 ? eta_up_rest(&P.up) : 0;
    P.tdsd = dsd;
    P.tdop = dop;
    P.texact = dec_exact(d) && way != DSD_PCM;
    atomic_store(&P.live, dec_live(d));
    P.tframes = frames;
    P.tpos = P.pos_base = from;
    P.seg_pos0 = UINT64_MAX;       /* the stream before counts for nothing here */
    snprintf(P.name, sizeof P.name, "%s", P.r.name[i]);
    pthread_mutex_unlock(&P.mu);
    fprintf(stderr, "etad: play %d/%d: %s (format %u, %u Hz, %.1f s)\n", i + 1, P.r.n, P.r.name[i], phys, rate,
            rate ? (double)frames / rate : 0);
    return true;
}

/* The next playable track from i on (in direction dir), or false at the end. */
static bool open_from(int i, int dir)
{
    for (; i >= 0 && i < P.r.n && !stopping(); i += dir)
        if (open_track(i, 0)) return true;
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
            uint32_t got = song_read(dst, k);
            done += got;
            if (got < k && song_over()) {   /* end of this track: on to the next, in this stream if the format matches */
                int next = P.idx + 1;
                P.last = P.idx;
                P.last_pos = P.tpos + (P.up_on ? eta_up_rest(&P.up) : 0);
                if (!open_from(next, 1)) { dec_close(P.d); P.d = NULL; P.idx = P.r.n; break; }
                if (P.tphys != P.phys || P.trate != P.rate) break;   /* a new stream for it */
                pthread_mutex_lock(&P.mu);
                P.seg_pos0 = pos + done + P.lag;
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
    atomic_store(&P.again, false);
    atomic_store(&P.fresh, true);
    atomic_store(&P.published, true);
    control_wake();
}

/* A pause, a stop or a skip cuts the music: fade what the sender hasn't taken yet and wait until that is sent.
 * Returns the position after the fade (or as far as it was sent), or wp unchanged where nothing is faded (DSD, the test signal, the last moments). */
static uint64_t fade_out(uint64_t wp, uint32_t rate)
{
    eta_shm *s = W.shm;
    uint32_t rf = s->ring_frames, bpf = s->bytes_per_frame, n = rate * FADE_MS / 1000;
    uint32_t cycle = eta_cycle_ok(W.sp.cycle_us) ? W.sp.cycle_us : ETA_CYCLE_US;
    /* what the sender may take while we fade: one cycle, and 2 ms for a late one. No more: the next song waits for this */
    uint64_t at = atomic_load_explicit(&s->read_pos, memory_order_acquire) + (uint64_t)rate * (cycle + 2000) / 1000000;
    if (!P.r.file || P.phys > ETA_SHM_PHYS_F32 || P.tdop || at + n > wp) return wp;
    for (uint64_t i = 0; at + i < wp; i++) {
        uint8_t *f = s->ring + (size_t)((at + i) % rf) * bpf;
        fade_frame(P.phys, f, f, i < n ? n - 1 - (uint32_t)i : 0, n);
    }
    for (int i = 0; i < 200 && link_streaming() && atomic_load_explicit(&s->read_pos, memory_order_acquire) < at + n; i++) nanosleep(&(struct timespec){ 0, 500000 }, NULL);
    uint64_t sent = atomic_load_explicit(&s->read_pos, memory_order_acquire);
    return sent < at + n ? sent : at + n;   /* the stream ended before the fade: what wasn't sent wasn't heard */
}

enum { SEG_END, SEG_STOP, SEG_PAUSE, SEG_SKIP, SEG_SEEK, SEG_AGAIN, SEG_CANT };

/* What the user wants, or SEG_END: play on. */
static int asked_for(void)
{
    if (atomic_load(&P.stop)) return SEG_STOP;
    if (atomic_load(&P.hold)) return SEG_PAUSE;
    if (atomic_load(&P.skip)) return SEG_SKIP;
    if (atomic_load(&P.seek_ms) >= 0) return SEG_SEEK;
    return SEG_END;
}

static void add_song(uint64_t pos)
{
    pthread_mutex_lock(&P.mu);
    P.song[P.songs].pos = pos;
    P.song[P.songs].from = P.tpos;
    P.song[P.songs].frames = P.tframes;
    P.song[P.songs].idx = P.idx;
    P.song[P.songs].dsd = P.tdsd;
    P.song[P.songs].exact = P.texact;
    P.song[P.songs++].dop = P.tdop;
    pthread_mutex_unlock(&P.mu);
}

/* A stream the receiver stores (SPEC 10.4): whole songs, one after the other, as far as it takes them; then until they have been played.
 * Lost for any reason: SEG_AGAIN, at the place where the DAC stopped. */
static int segment_ahead(void)
{
    static uint8_t buf[4096 * 8];
    uint32_t bpf = bpf_of(P.phys);
    uint64_t put = 0, pos;
    bool more = true;
    int why = SEG_END;
    add_song(0);
    while (!(why = asked_for())) {
        if (atomic_load(&P.again)) { why = SEG_AGAIN; break; }
        if (!more && ahead_played_out()) break;
        if (!link_streaming()) { why = SEG_AGAIN; break; }
        uint64_t now = etad_now_ns();
        for (uint32_t room = more ? ahead_room() : 0; more && room;) {
            uint32_t k = room < sizeof buf / bpf ? room : (uint32_t)(sizeof buf / bpf);
            if (P.limit && P.total + k > P.limit) k = P.total < P.limit ? (uint32_t)(P.limit - P.total) : 0;
            uint32_t there = k ? dec_ready(P.d) : UINT32_MAX;
            if (!there) break;   /* not loaded yet: the receiver has minutes of it, or waits */
            if (k > there) k = there;
            uint32_t got = k ? song_read(buf, k) : 0;
            if (got && !ahead_put(buf, got)) return SEG_STOP;
            P.total += got;
            put += got;
            room -= got;
            if (k && (got == k || !song_over())) continue;
            more = k && open_from(P.idx + 1, 1);
            if (!more) { dec_close(P.d); P.d = NULL; P.idx = P.r.n; }
            else if (P.tphys != P.phys || P.trate != P.rate) more = false;   /* a new stream for it, once this one has been played */
            else add_song(put + P.lag);
        }
        struct timespec t = { 0, ahead_send(now) ? 4000000 : 20000000 };
        nanosleep(&t, NULL);
    }
    if (why == SEG_END || why == SEG_STOP) return why;
    /* Where to go on. A pause or a lost stream: exactly where the DAC stops, which the receiver says once it has faded out. */
    if (why == SEG_PAUSE || why == SEG_AGAIN) {
        if (why == SEG_PAUSE || atomic_load(&P.again)) atomic_store(&P.paused, true);   /* control closes the stream */
        control_wake();
        pthread_mutex_lock(&P.mu); P.asked = etad_now_ns(); pthread_mutex_unlock(&P.mu);
        while (!ahead_is_over(&pos)) {
            if (atomic_load(&P.stop)) return SEG_STOP;
            if (atomic_load(&P.skip) || atomic_load(&P.seek_ms) >= 0) { pos = ahead_heard(etad_now_ns()); break; }
            nap();
        }
        if (!more && pos >= put && why == SEG_AGAIN) return SEG_END;   /* the songs ended meanwhile */
    } else pos = ahead_heard(etad_now_ns());
    int i = song_of(pos), idx = P.song[i].idx;
    uint64_t in = pos - P.song[i].pos + P.song[i].from;
    if (why == SEG_SKIP) {   /* the next one is opened anyway; until then this one is shown, where it was heard */
        pthread_mutex_lock(&P.mu);
        P.idx = idx;
        snprintf(P.name, sizeof P.name, "%s", P.r.name[idx]);
        P.tframes = P.song[i].frames;
        P.tdsd = P.song[i].dsd;
        P.tdop = P.song[i].dop;
        P.texact = P.song[i].exact;
        P.tpos = P.pos_base = in;
        P.seg_pos0 = UINT64_MAX;
        pthread_mutex_unlock(&P.mu);
        return why;
    }
    if (!P.d || P.idx != idx) open_track(idx, in);
    else {
        if (P.tframes && in > P.tframes) in = P.tframes;
        if (!song_seek(in)) { pthread_mutex_lock(&P.mu); P.tpos = P.pos_base = in; P.seg_pos0 = UINT64_MAX; pthread_mutex_unlock(&P.mu); }
    }
    return why == SEG_AGAIN && atomic_load(&P.paused) ? SEG_PAUSE : why;
}

/* The stream may be over before its play thread is: no song is left behind for the next one. */
static int songs_ahead(void)
{
    int why = segment_ahead();
    atomic_store(&P.again, false);
    pthread_mutex_lock(&P.mu); P.songs = 0; P.asked = 0; pthread_mutex_unlock(&P.mu);
    return why;
}

/* One stream: wait for it to open, then keep the ring 50 ms ahead of its timeline. */
static int segment(void)
{
    eta_shm *s = W.shm;
    publish_format();
    /* a stream already open (another format, or before a skip) closes first: wait for the one that was opened for this */
    unsigned waits = 0;
    while (!link_streaming() || atomic_load(&W.open_fmt) != atomic_load(&s->format_epoch)) {
        if (atomic_load(&P.stop)) return SEG_STOP;
        if (atomic_load(&P.skip)) return SEG_SKIP;
        if (atomic_load(&P.hold)) return SEG_PAUSE;   /* paused again before it started: nothing was read */
        if (P.r.file && waits++ % 50 == 0 && !control_takes(P.phys, P.rate)) return SEG_CANT;
        nap();
    }
    atomic_store(&P.fresh, false);
    if (ahead_on()) return songs_ahead();
    uint32_t rf = s->ring_frames, rate = s->rate, ahead = rate * ETA_TARGET_MS / 1000;
    pthread_mutex_lock(&P.mu);
    atomic_store_explicit(&s->read_pos, 0, memory_order_release);   /* the last stream's, or the position shown would jump */
    P.seg_pos0 = 0;
    pthread_mutex_unlock(&P.mu);
    uint64_t wp = fill(0, ahead), end = wp < ahead ? wp : 0;   /* write ahead before the first anchor */
    atomic_store_explicit(&s->write_pos, wp, memory_order_release);
    atomic_store_explicit(&s->read_pos, 0, memory_order_release);   /* the last stream's: a short rest would look sent. The sender waits for the anchor */
    /* The sending thread naps up to 20 ms between streams. The timeline starts once it is awake (its next cycle), or the
     * start of every song and resume would be over before the first packet. */
    uint64_t beat = atomic_load(&s->daemon_heartbeat);
    for (int i = 0; i < 200 && atomic_load(&s->daemon_heartbeat) == beat; i++) nanosleep(&(struct timespec){ 0, 200000 }, NULL);
    eta_lap cur, next;
    int64_t ppb = atomic_load(&s->rate_offset_ppb);
    /* Laps of 250 ms (design: Timeline), not the ring length: the offset takes effect once per lap. */
    eta_lap_init(&cur, mach_absolute_time(), rate * ETA_MAC_RING_MS / 1000, rate, s->timebase);
    next = cur;
    eta_lap_next(&next, ppb);
    eta_anchor_publish(&s->anchor, &cur, ppb);
    int why = SEG_END;
    while (1) {
        if ((why = asked_for())) break;
        if (P.r.file && atomic_exchange(&P.again, false)) { why = SEG_PAUSE; break; }   /* one that ends by itself */
        if (P.r.file && !link_streaming() && waits++ % 100 == 0 && !control_takes(P.phys, P.rate)) { why = SEG_PAUSE; break; }   /* another DAC now: anew, in what it takes */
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
    uint64_t heard = why == SEG_END ? wp : fade_out(wp, rate);
    eta_lap none = { 0 };
    eta_anchor_publish(&s->anchor, &none, 0);   /* before the file is looked up below: that can take a while on a busy Mac */
    if (why == SEG_PAUSE && P.r.file) {   /* resume where the DAC stopped, not where decoding had got to */
        uint64_t rp = heard < wp ? heard : atomic_load_explicit(&s->read_pos, memory_order_acquire), unsent = (wp > rp ? wp - rp : 0) + P.lag;
        uint64_t in = P.d ? P.tpos : 0;
        if (unsent > in && P.last_pos) {   /* that is in the track before, or decoding is past the last one */
            unsent -= in;
            if (open_track(P.last, unsent < P.last_pos ? P.last_pos - unsent : 0)) return why;
        }
        uint64_t back = unsent <= P.tpos ? P.tpos - unsent : 0;
        if (P.d && !song_seek(back)) { P.tpos = back; pthread_mutex_lock(&P.mu); P.pos_base = back; P.seg_pos0 = UINT64_MAX; pthread_mutex_unlock(&P.mu); }
    }
    return why;
}

static void *thread_main(void *arg)
{
    (void)arg;
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);   /* it writes 50 ms ahead; on a busy Mac a normal thread waited its turn longer than that */
    eta_shm *s = W.shm;
    if (P.r.file && !open_from(P.r.start, 1)) goto done;
    while (!atomic_load(&P.stop)) {
        if (P.r.file && !P.d) break;   /* past the last track */
        int64_t ms = atomic_exchange(&P.seek_ms, -1);
        if (ms >= 0 && P.d) {   /* go there in this track: a new stream starts at that frame */
            uint64_t f = (uint64_t)ms * P.trate / 1000;
            if (P.tframes && f >= P.tframes) f = P.tframes - 1;
            if (!song_seek(f)) { P.tpos = f; pthread_mutex_lock(&P.mu); P.pos_base = f; P.seg_pos0 = UINT64_MAX; pthread_mutex_unlock(&P.mu); }
        }
        P.phys = P.r.file ? P.tphys : P.r.phys;
        P.rate = P.r.file ? P.trate : P.r.rate;
        int why = segment();
        if (why == SEG_STOP) break;
        if (why == SEG_PAUSE) {
            atomic_store(&P.paused, true);   /* control closes the stream (wants_stream is false) */
            control_wake();
            while (!atomic_load(&P.stop) && !atomic_load(&P.skip) && atomic_load(&P.seek_ms) < 0 && atomic_load(&P.hold)) nap();
            atomic_store(&P.published, false);   /* no stream before segment() has said what plays */
            atomic_store(&P.paused, false);
            control_wake();
            for (int i = 0; i < 1000 && link_streaming() && !atomic_load(&P.stop); i++) nap();   /* a quick resume: it is still closing */
            continue;
        }
        if (why == SEG_CANT) {   /* the DAC takes something else than when the song was opened: go on in that, or with the next song */
            if (!open_track(P.idx, P.tpos) && !open_from(P.idx + 1, 1)) break;
            continue;
        }
        if (why == SEG_SKIP && P.r.file) {
            int dir = atomic_exchange(&P.skip, 0);
            /* previous: restart this track if more than 3 s of it has played */
            int to = P.idx + dir + (dir < 0 && P.tpos > 3ull * P.trate);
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
    ahead_free();
    if (P.d) dec_close(P.d);
    P.d = NULL;
    eta_up_close(&P.up);
    P.times = 1;
    P.up_on = P.up_last = false;
    P.lag = 0;
    pre_take(-1);
    for (int i = 0; P.r.file && i < P.r.n; i++) close(P.r.fd[i]);
    atomic_store(&P.paused, false);
    atomic_store(&P.active, false);
    control_wake();
    return NULL;
}

static int begin(const play_req *r, const char **err)
{
    if (r->file && r->start >= 0 && r->start < r->n && r->fd[r->start] < 0) { *err = "can't open this song"; return -1; }
    if (atomic_load(&P.active)) {
        play_stop();
        for (int i = 0; i < 200 && atomic_load(&P.active); i++) usleep(10000);
        if (atomic_load(&P.active)) { *err = "previous play did not stop"; return -1; }
    }
    pthread_mutex_lock(&P.mu);
    P.r = *r;
    P.idx = r->file && r->start > 0 && r->start < r->n ? r->start : 0;   /* what status shows while it loads */
    if (r->file && r->n > 0) snprintf(P.name, sizeof P.name, "%s", r->name[P.idx]);
    P.phys = P.rate = P.tdsd = 0;
    P.tframes = 0;
    P.d = NULL;
    P.times = 1;
    P.total = 0;
    P.last_pos = 0;
    P.pos_base = 0;
    P.seg_pos0 = UINT64_MAX;
    pthread_mutex_unlock(&P.mu);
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
    atomic_store(&P.fresh, false);
    atomic_store(&P.again, false);
    atomic_store(&P.skip, 0);
    atomic_store(&P.seek_ms, -1);
    atomic_store(&P.hold, 0);
    atomic_store(&P.paused, false);
    atomic_store(&P.published, false);   /* until the first file is loaded and its format published */
    atomic_store(&P.active, true);
    pthread_t t;
    pthread_create(&t, NULL, thread_main, NULL);
    pthread_detach(t);
    control_play();
    control_wake();
    return 0;
}

int play_start(const play_req *r, const char **err)
{
    int e = begin(r, err);
    for (int i = 0; e && r->file && i < r->n; i++) if (r->fd[i] >= 0) close(r->fd[i]);   /* else they stay open for good, until none can be opened any more */
    return e;
}
