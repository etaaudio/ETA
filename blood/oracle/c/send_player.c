/* eta-send's file player (player.h). SPDX-License-Identifier: MIT
 *
 * Three threads touch it, all under one mutex: the status socket (commands), the loader
 * (reads files into RAM and opens decoders, never holding the lock while it does), and the
 * main loop (decodes from RAM, a cycle's worth at a time). Decoders the main loop is done
 * with go to the loader to free, so a cycle never waits on freeing a large buffer.
 * The whole file is in RAM, as on the Mac: a 24-bit/192 kHz album track is ~150 MB. A DSD file
 * that doesn't fit there is loaded while it plays (eta_dec_open_part). */
#include "send_player.h"
#include "eta_decode.h"
#include "send_thread.h"
#include "send_up.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#define MAXQ 200
#define MAXTRASH 512
enum { T_NONE, T_LOADING, T_READY, T_FAILED, T_TAKEN };

typedef struct {
    char *path;
    const char *name;        /* the file name, within path */
    int state;
    eta_dec *dec;            /* T_READY */
    eta_phys ph;
    uint32_t rate;
    uint64_t frames;
    bool lossy;
    const char *err;         /* T_FAILED */
} track;

typedef struct {             /* a track in a stream sent ahead: where it begins there, and in itself */
    uint64_t at, from, frames;
    int idx;
    eta_phys ph;
    uint32_t rate;
    bool dop;
    uint32_t dsd;            /* a DSD file: its DSD rate, else 0 */
    bool up;                 /* a lossy song at a multiple of its rate */
} mark;

static struct {
    eta_mutex mu;
    track q[MAXQ];
    int n, cur;              /* the queue; the track that is due */
    bool on, paused, started, pressed;
    player_who who;
    unsigned gen;            /* a new queue: loads for the old one are dropped */
    int seek_idx;            /* a seek waits for this track, -1: none */
    double seek_s;
    eta_dec *trash[MAXTRASH];
    int ntrash;
    /* the track the main loop is reading */
    eta_dec *d;
    int d_idx;
    eta_phys d_ph;           /* as decoded: DSD32, or S24_3 once it goes as DoP */
    uint32_t d_rate;         /* likewise: DoP runs at twice the DSD word rate */
    uint64_t d_frames, d_pos;
    bool d_dop;
    uint32_t d_dsd;          /* a DSD file: its DSD rate, else 0 */
    bool d_lossy;
    uint32_t d_times;        /* d_rate is this many times the file's (eta_up.h); 1: its own */
    struct { uint32_t from, to; bool dither; } up_as;   /* lossy songs of this rate (0: not asked yet) go at that one */
    eta_up up;               /* what does it: from one such song into the next without a gap */
    bool up_on, up_last;     /* the song due goes on where the one before ended; or it has nothing to go on with, and the filter's rest is due */
    uint32_t d_lag;          /* so many frames of the one before come first */
    struct { unsigned gen; eta_phys ph; uint32_t rate; } said;   /* player_want's last answer: player_read goes on with that alone */
    struct { uint32_t word_rate, rate; eta_phys ph; bool dither; } as;   /* DSD at this word rate (0: none) goes as PCM in this format, or as DoP (ph DSD32) */
    char err[192];           /* the last track skipped, and why */
    /* songs sent ahead (SPEC 10.4): cur and d are what is decoded, minutes before the DAC plays it */
    bool songs, jump, unsure;   /* jump: the user went elsewhere, so where the DAC stops doesn't matter */
    uint64_t put, heard;     /* frames of this stream: decoded, and played by the DAC */
    mark m[MAXQ];            /* the tracks in it */
    int nm;
    bool held;               /* where the DAC stopped: shown until its track is loaded again */
    mark h;
} P = { .d_idx = -1, .seek_idx = -1 };

static void toss(eta_dec *d)   /* locked: the loader frees it */
{
    if (!d) return;
    if (P.ntrash < MAXTRASH) P.trash[P.ntrash++] = d;
    else eta_dec_close(d);   /* never in practice: the loader empties it every 10 ms */
}

static void skipped(const char *name, const char *why)
{
    snprintf(P.err, sizeof P.err, "skipped %s: %s", name, why);
    fprintf(stderr, "eta-send: player: %s\n", P.err);
}

static uint32_t phys_bpf(eta_phys p) { return p == ETA_PHYS_S16 ? 4 : p == ETA_PHYS_S24_3 ? 6 : 8; }

/* Locked. The DSD track being read goes as P.as says from here on. */
static bool dsd_as(void)
{
    uint32_t to = P.as.ph == ETA_PHYS_DSD32 ? P.d_rate * 2 : P.as.rate;
    if (P.as.ph != ETA_PHYS_DSD32) {
        if (!eta_dec_set_pcm(P.d, P.as.ph, to, P.as.dither)) return false;
    } else eta_dec_set_dop(P.d);
    P.d_dop = P.as.ph == ETA_PHYS_DSD32;
    P.d_ph = P.d_dop ? ETA_PHYS_S24_3 : P.as.ph;
    P.d_frames = P.d_frames * to / P.d_rate;
    P.d_pos = P.d_pos * to / P.d_rate;
    P.d_rate = to;
    return true;
}

static uint32_t up_more(void *with, uint8_t *out, uint32_t frames) { (void)with; return eta_dec_read(P.d, out, frames); }

/* Locked. The lossy track being read goes as P.up_as says from here on. */
static void up_as(void)
{
    uint32_t times = P.up_as.to / P.d_rate;
    bool on = P.up_on && P.up.times == times;
    P.up_on = P.up_last = false;
    P.d_lag = on ? eta_up_rest(&P.up) : 0;
    if (times < 2 || (!on && !eta_up_open(&P.up, times, P.up_as.dither))) return;
    P.d_times = times;
    P.d_rate *= times;
    P.d_frames *= times;
    P.d_pos *= times;
}

/* Locked. The track being read has ended: does the next one go on through the same filter? */
static bool up_goes_on(void)
{
    const track *t = &P.q[P.cur + 1];
    return P.cur + 1 < P.n && t->state == T_READY && t->lossy && t->rate * P.d_times == P.d_rate && P.up_as.from == t->rate && P.up_as.to == P.d_rate;
}

/* Locked. Make the main loop's track the one due, applying a seek. false: nothing to send. */
static bool settle(void)
{
    for (;;) {
        if (!P.on || P.paused) return false;
        if (P.cur >= P.n && P.songs) return false;   /* all decoded, not all played */
        if (P.cur >= P.n) {
            P.on = false;
            toss(P.d);   /* `play stop` has nothing to stop any more */
            P.d = NULL;
            P.d_idx = -1;
            fprintf(stderr, "eta-send: player: end of the queue\n");
            return false;
        }
        if (P.d_idx != P.cur) {
            toss(P.d);
            P.d = NULL;
            P.d_idx = -1;
            track *t = &P.q[P.cur];
            if (t->state == T_FAILED) { skipped(t->name, t->err); t->state = T_NONE; P.cur++; continue; }
            if (t->state == T_TAKEN) t->state = T_NONE;   /* played before (prev): load it again */
            if (t->state != T_READY) return false;        /* the loader is on it */
            P.d = t->dec;
            t->dec = NULL;
            t->state = T_TAKEN;
            P.d_idx = P.cur;
            P.d_ph = t->ph;
            P.d_rate = t->rate;
            P.d_frames = t->frames;
            P.d_pos = 0;
            P.d_dop = false;
            P.d_dsd = P.d_ph == ETA_PHYS_DSD32 ? P.d_rate * 32 : 0;
            P.d_lossy = t->lossy;
            P.d_times = 1;
            P.d_lag = 0;
            if (P.d_dsd && P.as.word_rate == P.d_rate) dsd_as();
            if (P.d_lossy && P.up_as.from == P.d_rate) up_as();
            P.up_on = false;
        }
        bool seek = P.seek_idx == P.cur;
        P.seek_idx = -1;   /* one for a track that isn't due any more goes with it */
        if (seek) {
            uint64_t f = P.seek_s <= 0 ? 0 : (uint64_t)(P.seek_s * P.d_rate);
            if (P.d_dop) f &= ~(uint64_t)1;   /* DoP: start on a 0x05 marker frame */
            if (P.d_frames && f > P.d_frames) f = P.d_frames;
            if (P.d_times > 1) {
                if (!eta_dec_seek(P.d, eta_up_from(&P.up, f))) { eta_up_at(&P.up, f, up_more, NULL); P.d_pos = f; P.up_last = false; P.d_lag = 0; }
            } else if (!eta_dec_seek(P.d, f)) P.d_pos = f;
        }
        P.held = false;
        return true;
    }
}

bool player_want(eta_phys *phys, uint32_t *rate)
{
    eta_lock(&P.mu);
    bool ok = settle();
    if (ok) { *phys = P.said.ph = P.d_ph; *rate = P.said.rate = P.d_rate; P.said.gen = P.gen; }
    eta_unlock(&P.mu);
    return ok;
}

void player_dsd_changed(void)
{
    eta_lock(&P.mu);
    P.as.word_rate = 0;   /* the next DSD track asks again */
    P.up_as.from = 0;     /* and the next lossy one */
    eta_unlock(&P.mu);
}

void player_dop(void)
{
    eta_lock(&P.mu);
    if (P.d && P.d_ph == ETA_PHYS_DSD32) {
        P.as.word_rate = P.d_rate;
        P.as.ph = ETA_PHYS_DSD32;
        dsd_as();
        fprintf(stderr, "eta-send: player: the DAC lists no native DSD at %u Hz: sending DoP\n", P.d_dsd);
    }
    eta_unlock(&P.mu);
}

bool player_pcm(eta_phys phys, uint32_t rate, bool dither)
{
    eta_lock(&P.mu);
    bool ok = true;   /* another track meanwhile: it is asked for again */
    if (P.d && P.d_ph == ETA_PHYS_DSD32) {
        P.as.word_rate = P.d_rate;
        P.as.rate = rate;
        P.as.ph = phys;
        P.as.dither = dither;
        ok = dsd_as();
        if (ok) fprintf(stderr, "eta-send: player: DSD at %u Hz made into PCM%s\n", P.d_dsd, dither ? ", with dither" : "");
    }
    eta_unlock(&P.mu);
    return ok;
}

uint32_t player_lossy(void)
{
    eta_lock(&P.mu);
    uint32_t r = P.d && P.d_lossy && P.d_times < 2 && P.up_as.from != P.d_rate ? P.d_rate : 0;
    eta_unlock(&P.mu);
    return r;
}

void player_up(uint32_t rate, uint32_t to, bool dither)
{
    eta_lock(&P.mu);
    P.up_as.from = rate; P.up_as.to = to; P.up_as.dither = dither;
    if (P.d && P.d_lossy && P.d_times < 2 && P.d_rate == rate) {   /* another track meanwhile: it is asked for again */
        up_as();
        if (P.d_times > 1) {
            fprintf(stderr, "eta-send: player: a lossy song at %u Hz made into %u Hz%s\n", rate, to, dither ? ", with dither" : "");
            if (P.d_pos && P.seek_idx != P.cur) { P.seek_idx = P.cur; P.seek_s = ((double)P.d_pos + 0.25) / P.d_rate; }
        }
    }
    eta_unlock(&P.mu);
}

bool player_dsd_anew(void)
{
    eta_lock(&P.mu);
    bool r = P.d && ((P.d_dsd && P.d_ph != ETA_PHYS_DSD32) || P.d_times > 1);
    if (r) {
        P.as.word_rate = P.up_as.from = 0;
        if (P.d_idx == P.cur && P.seek_idx != P.cur) { P.seek_idx = P.cur; P.seek_s = ((double)P.d_pos + 0.25) / P.d_rate; }
        toss(P.d);
        P.d = NULL;
        P.d_idx = -1;
    }
    eta_unlock(&P.mu);
    return r;
}

void player_unplayable(const char *why)
{
    eta_lock(&P.mu);
    if (P.d) {
        skipped(P.q[P.d_idx].name, why);
        toss(P.d);
        P.d = NULL;
        P.d_idx = -1;
        P.cur++;
    }
    eta_unlock(&P.mu);
}

uint32_t player_read(uint8_t *out, uint32_t frames)
{
    uint32_t done = 0;
    eta_lock(&P.mu);
    if (P.songs && P.jump) frames = 0;   /* this stream is about to be closed: what is read now belongs into the next one */
    while (done < frames && settle()) {
        if (P.d_ph != P.said.ph || P.d_rate != P.said.rate || P.gen != P.said.gen) break;   /* a command came since: this is for the next stream */
        if (P.songs && (!P.nm || P.m[P.nm - 1].idx != P.d_idx) && P.nm < MAXQ)
            P.m[P.nm++] = (mark){ P.put + P.d_lag, P.d_pos, P.d_frames, P.d_idx, P.d_ph, P.d_rate, P.d_dop, P.d_dsd, P.d_times > 1 };
        uint32_t want = frames - done, there = P.songs ? eta_dec_ready(P.d) : want;   /* sent ahead: what isn't loaded yet comes later. Live: it is silent */
        if (want > there) want = there;
        uint8_t *to = out + (size_t)done * phys_bpf(P.d_ph);
        uint32_t k = !want ? 0 : P.d_times > 1 ? eta_up_read(&P.up, up_more, NULL, to, want, P.up_last) : eta_dec_read(P.d, to, want);
        uint32_t lag = k < P.d_lag ? k : P.d_lag;
        P.d_lag -= lag;
        P.d_pos += k - lag;
        P.put += k;
        done += k;
        if (done == frames || (k == want && there != UINT32_MAX)) break;
        if (P.d_times > 1 && !P.up_last && !(P.up_on = up_goes_on())) { P.up_last = true; continue; }
        /* the end of this track: the next one carries on gaplessly if it is loaded and the same format */
        eta_phys ph = P.d_ph;
        uint32_t rate = P.d_rate;
        P.cur++;
        if (!settle() || P.d_ph != ph || P.d_rate != rate) break;
    }
    eta_unlock(&P.mu);
    return done;
}

/* ---- songs sent ahead ---- */

/* The track the DAC plays now, and where in it (locked). */
static mark playing_now(void)
{
    int i = P.nm - 1;
    while (i > 0 && P.m[i].at > P.heard) i--;
    mark m = P.m[i];
    m.from += P.heard - m.at;
    if (m.frames && m.from > m.frames) m.from = m.frames;
    return m;
}

void player_songs_begin(eta_phys ph, uint32_t rate)
{
    eta_lock(&P.mu);
    P.songs = true;
    P.unsure = false;
    P.put = P.heard = 0;
    P.nm = 0;
    P.jump = !settle() || P.d_ph != ph || P.d_rate != rate;   /* something else was chosen since OPEN */
    eta_unlock(&P.mu);
}

void player_songs_heard(uint64_t frame, bool unsure)
{
    eta_lock(&P.mu);
    if (P.songs) { P.heard = frame; P.unsure = unsure; }
    eta_unlock(&P.mu);
}

bool player_songs_stop(void)
{
    eta_lock(&P.mu);
    bool r = !P.on || P.paused || P.jump;
    eta_unlock(&P.mu);
    return r;
}

bool player_songs_jump(void)
{
    eta_lock(&P.mu);
    bool r = P.jump;
    eta_unlock(&P.mu);
    return r;
}

/* Go on in track idx at this second, whatever is decoded (locked). */
static void go_to(int idx, double s)
{
    P.cur = P.seek_idx = idx;
    P.seek_s = s;
}

void player_songs_over(uint64_t frame)
{
    eta_lock(&P.mu);
    P.heard = frame;
    if (P.songs && !P.jump && P.nm && frame < P.put) {
        P.h = playing_now();
        P.held = true;
        go_to(P.h.idx, ((double)P.h.from + 0.25) / P.h.rate);   /* + 0.25: the way back to frames must not end one short */
    }
    P.songs = P.jump = false;
    P.nm = 0;
    eta_unlock(&P.mu);
}

bool player_take_started(void)
{
    eta_lock(&P.mu);
    bool s = P.started;
    P.started = false;
    eta_unlock(&P.mu);
    return s;
}

bool player_take_pressed(void)
{
    eta_lock(&P.mu);
    bool s = P.pressed;
    P.pressed = false;
    eta_unlock(&P.mu);
    return s;
}

/* JSON string: UTF-8 kept (file names in any language), quotes, backslashes and controls escaped */
static size_t jstr(char *o, size_t cap, const char *s)
{
    size_t k = 0;
    if (cap < 3) return 0;
    o[k++] = '"';
    for (; *s && k + 8 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { o[k++] = '\\'; o[k++] = (char)c; }
        else if (c < 0x20) k += (size_t)snprintf(o + k, cap - k, "\\u%04x", c);
        else o[k++] = (char)c;
    }
    o[k++] = '"';
    o[k] = 0;
    return k;
}

void player_json(char *out, size_t cap)
{
    static const char *const names[] = { "S16", "S24_3", "S24_4", "S32", "float", "DSD" };
    eta_lock(&P.mu);
    bool ahead = P.songs && P.nm && !P.jump, loaded = P.d && P.d_idx == P.cur;
    mark m = { .idx = P.cur };
    if (ahead) m = playing_now();
    else if (P.held && P.h.idx == P.cur) m = P.h;
    else if (loaded) m = (mark){ 0, P.d_pos, P.d_frames, P.cur, P.d_ph, P.d_rate, P.d_dop, P.d_dsd, P.d_times > 1 };
    if (!P.on || m.idx >= P.n) {
        snprintf(out, cap, "null");
        eta_unlock(&P.mu);
        return;
    }
    char name[600];
    jstr(name, sizeof name, P.q[m.idx].name);
    bool have = m.rate;
    double rate = have ? m.rate : 1;
    int n = snprintf(out, cap,
        "{\"state\":\"%s\",\"track\":%s,\"index\":%d,\"count\":%d,\"format\":\"%s\",\"rate\":%u,\"dsd_rate\":%u,\"dop\":%s,"
        "\"position_s\":%.1f,\"duration_s\":%.1f,\"bit_perfect\":%s",
        P.paused ? ahead && P.unsure ? "pausing" : "paused" : ahead || loaded ? "playing" : "loading", name, m.idx, P.n, have ? names[m.ph] : "?", m.rate,
        m.dsd, m.dop ? "true" : "false",
        (double)m.from / rate, (double)m.frames / rate, m.up || (m.dsd && !m.dop && m.ph != ETA_PHYS_DSD32) ? "false" : "true");
    if (P.err[0] && n > 0 && (size_t)n < cap) {
        n += snprintf(out + n, cap - (size_t)n, ",\"error\":");
        if ((size_t)n < cap) n += (int)jstr(out + n, cap - (size_t)n, P.err);
    }
    if (n > 0 && (size_t)n + 2 < cap) { out[n++] = '}'; out[n] = 0; }
    eta_unlock(&P.mu);
}

/* ---- commands (status socket thread) ---- */

static void clear_queue(void)   /* locked */
{
    for (int i = 0; i < P.n; i++) {
        toss(P.q[i].dec);
        free(P.q[i].path);
        P.q[i] = (track){ 0 };
    }
    toss(P.d);
    P.d = NULL;
    P.d_idx = -1;
    P.n = P.cur = 0;
    P.on = P.paused = P.held = P.pressed = false;
    P.seek_idx = -1;
    P.jump = P.songs;
    P.nm = 0;
    P.err[0] = 0;
    P.gen++;
}

void player_command(const char *cmd, const player_who *who, char *reply, size_t cap)
{
#define OK()       snprintf(reply, cap, "{\"ok\":true}")
#define FAIL(why)  snprintf(reply, cap, "{\"ok\":false,\"error\":\"%s\"}", why)
    eta_lock(&P.mu);
    bool ahead = P.songs && P.nm && !P.jump;
    mark now = ahead ? playing_now() : (mark){ .idx = P.cur };
    if (!strncmp(cmd, "play files ", 11)) {
        /* play files <start index>\t<path>\t<path>...: what eta-tui sends (folders already expanded) */
        char *end;
        long start = strtol(cmd + 11, &end, 10);
        const char *p = end;
        int n = 0;
        for (const char *q = p; *q; q++) n += *q == '\t';
        if (*p != '\t' || n < 1) FAIL("play files <start>, then the files, each after a tab");
        else if (n > MAXQ) FAIL("at most 200 tracks");
        else if (start < 0 || start >= n) FAIL("no track with that number");
        else {
            clear_queue();
            for (p++; *p && P.n < MAXQ;) {
                const char *e = strchr(p, '\t');
                size_t len = e ? (size_t)(e - p) : strlen(p);
                char *path = malloc(len + 1);
                if (!path) break;
                memcpy(path, p, len);
                path[len] = 0;
                const char *base = path;
                for (const char *c = path; *c; c++) if (*c == '/' || *c == '\\') base = c + 1;
                P.q[P.n++] = (track){ .path = path, .name = base };
                p = e ? e + 1 : p + len;
            }
            P.who = *who;
            P.cur = (int)start;
            P.on = P.started = P.pressed = true;
            fprintf(stderr, "eta-send: player: %d track%s from %s\n", P.n, P.n == 1 ? "" : "s", P.q[P.cur].name);
            snprintf(reply, cap, "{\"ok\":true,\"count\":%d}", P.n);
        }
    } else if (!P.on || now.idx >= P.n) {
        FAIL("nothing is playing");
    } else if (!strcmp(cmd, "play pause")) {
        P.paused = true; OK();
    } else if (!strcmp(cmd, "play resume")) {
        P.paused = false; P.pressed = true; OK();
    } else if (!strcmp(cmd, "play toggle")) {
        P.paused = !P.paused; P.pressed = !P.paused; OK();
    } else if (!strcmp(cmd, "play stop")) {
        clear_queue(); OK();
    } else if (ahead && (!strcmp(cmd, "play next") || !strcmp(cmd, "play prev") || !strncmp(cmd, "play seek ", 10))) {   /* from what the DAC plays, not from what is decoded */
        P.paused = P.held = false;
        if (cmd[5] == 's') go_to(now.idx, strtod(cmd + 10, NULL));
        else if (cmd[5] == 'n') go_to(now.idx + 1, 0);
        else go_to(now.idx - (now.idx && (double)now.from / now.rate <= 3.0), 0);
        if (P.cur >= P.n) clear_queue();
        else if (cmd[5] != 's') P.pressed = true;
        P.jump = true;
        OK();
    } else if (!strcmp(cmd, "play next")) {
        if (P.cur + 1 >= P.n) clear_queue();
        else go_to(P.cur + 1, 0);   /* a track decoded for a stream sent ahead may be somewhere in its middle */
        P.paused = P.held = false; P.pressed = P.on; OK();
    } else if (!strcmp(cmd, "play prev")) {   /* restarts the track after 3 s, as on the Mac */
        bool restart = P.held ? (double)P.h.from / P.h.rate > 3.0 : P.d && P.d_idx == P.cur && P.d_rate && (double)P.d_pos / P.d_rate > 3.0;
        if (restart || P.cur == 0) go_to(P.cur, 0);
        else go_to(P.cur - 1, 0);
        P.paused = P.held = false; P.pressed = true; OK();
    } else if (!strncmp(cmd, "play seek ", 10)) {
        go_to(P.cur, strtod(cmd + 10, NULL));
        P.paused = P.held = false; OK();
    } else if (!strcmp(cmd, "play album-queue on") || !strcmp(cmd, "play album-queue off")) {
        eta_dec_queue = cmd[18] == 'n'; OK();   /* eta-send's main loop saves it */
    } else {
        FAIL("unknown play command");
    }
    eta_unlock(&P.mu);
#undef OK
#undef FAIL
}

/* ---- the loader thread ---- */

static struct { unsigned gen; int idx; } load;   /* the track it loads */
static bool unwanted(void)   /* another queue by now, stopped, or no longer near: a slow drive mustn't keep the track that is due waiting */
{
    eta_lock(&P.mu);
    bool no = load.gen != P.gen || !P.on || load.idx < P.cur || load.idx > P.cur + 1;
    eta_unlock(&P.mu);
    return no;
}
static const char GIVEN_UP[] = "given up";
#define READ_PIECE ((size_t)1 << 20)   /* between two looks at quit() */

#ifdef _WIN32
static const char NOT_FOUND[] = "file not found";

#define close _close

static int open_as(const char *path, const player_who *who, const char **err)
{
    (void)who;   /* eta-send runs as the user on Windows: their own files */
    wchar_t w[4096];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 4096)) { *err = "file name too long"; return -1; }
    int fd = _wopen(w, _O_RDONLY | _O_BINARY | _O_NOINHERIT);
    if (fd < 0) *err = errno == ENOENT ? NOT_FOUND : "can't open the file";
    return fd;
}

static uint8_t *read_fd(int fd, size_t most, size_t *size, const char **err, bool (*quit)(void))
{
    FILE *f = _fdopen(fd, "rb");   /* closes fd too */
    if (!f) { _close(fd); *err = "can't open the file"; return NULL; }
    _fseeki64(f, 0, SEEK_END);
    long long n = _ftelli64(f);
    rewind(f);
    if (most && n > (long long)most) { fclose(f); *err = "the file is too large"; return NULL; }
    uint8_t *b = n > 0 ? malloc((size_t)n) : NULL;
    size_t got = 0, r = 1;
    bool off = false;
    while (b && got < (size_t)n && r && !(off = quit && quit())) got += r = fread(b + got, 1, (size_t)n - got < READ_PIECE ? (size_t)n - got : READ_PIECE, f);
    fclose(f);
    if (!b || got != (size_t)n) { free(b); *err = off ? GIVEN_UP : n > 0 ? "can't read the file into memory" : "empty file"; return NULL; }
    *size = got;
    return b;
}
#else
/* Open as the user who asked. eta-send runs as root (raw Ethernet, real-time priority), so this
 * thread takes the user's file-system identity and groups for the open: the kernel checks it as
 * theirs and root can't be used to read what they can't. These raw system calls change only the
 * calling thread (glibc's wrappers would change every thread). */
static const char NOT_FOUND[] = "file not found";

static int open_as(const char *path, const player_who *who, const char **err)
{
    int fd, e;
    if (!who->known || who->uid == (uint32_t)geteuid()) {
        fd = open(path, O_RDONLY | O_CLOEXEC);
        e = errno;
    } else if (geteuid() != 0) {
        *err = "eta-send runs as another user and can't open your files";
        return -1;
    } else {
        gid_t groups[64], saved[64];
        int ng = 64, ns = getgroups(64, saved);
        struct passwd pw, *pp = NULL;
        char buf[4096];
        groups[0] = who->gid;
        if (getpwuid_r(who->uid, &pw, buf, sizeof buf, &pp) || !pp) ng = 1;
        else if (getgrouplist(pp->pw_name, who->gid, groups, &ng) < 0) ng = 64;   /* more than 64: the first 64 */
        if (ns < 0) ns = 0;
        bool as_user = !syscall(SYS_setgroups, (size_t)ng, groups);
        syscall(SYS_setfsgid, who->gid);
        syscall(SYS_setfsuid, who->uid);
        /* setfsuid reports the old value even when it changes nothing: ask again to be sure it took */
        as_user = as_user && (uint32_t)syscall(SYS_setfsuid, -1) == who->uid && (uint32_t)syscall(SYS_setfsgid, -1) == who->gid;
        fd = as_user ? open(path, O_RDONLY | O_CLOEXEC) : -1;
        e = as_user ? errno : EPERM;
        syscall(SYS_setfsuid, 0);
        syscall(SYS_setfsgid, 0);
        syscall(SYS_setgroups, (size_t)ns, saved);
        if (!as_user) { *err = "couldn't take the user's identity to open the file"; return -1; }
    }
    if (fd < 0) *err = e == ENOENT ? NOT_FOUND : e == EACCES ? "permission denied" : "can't open the file";
    return fd;
}

static uint8_t *read_fd(int fd, size_t most, size_t *size, const char **err, bool (*quit)(void))   /* closes fd */
{
    struct stat st;
    uint8_t *b = NULL;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) *err = "not a file";
    else if (st.st_size <= 0) *err = "empty file";
    else if (most && (uint64_t)st.st_size > most) *err = "the file is too large";
    else if (!(b = malloc((size_t)st.st_size))) *err = "can't read the file into memory";
    else {
        size_t got = 0, all = (size_t)st.st_size;
        ssize_t r = 1;
        bool off = false;
        while (got < all && !(off = quit && quit()) && (r = read(fd, b + got, all - got < READ_PIECE ? all - got : READ_PIECE)) > 0) got += (size_t)r;
        if (got < all) { free(b); b = NULL; *err = off ? GIVEN_UP : "can't read the file"; }
        else *size = got;
    }
    close(fd);
    return b;
}
#endif

uint8_t *player_read_file(const char *path, const player_who *who, size_t most, size_t *size, const char **err)
{
    int fd = open_as(path, who, err);
    return fd < 0 ? NULL : read_fd(fd, most, size, err, NULL);
}

static void *loader(void *arg)
{
    (void)arg;
    for (;;) {
        eta_sleep_ms(10);
        eta_dec *junk[MAXTRASH];
        int nj = 0, pick = -1;
        eta_lock(&P.mu);
        while (P.ntrash) junk[nj++] = P.trash[--P.ntrash];
        for (int i = 0; i < P.n; i++)   /* loaded tracks no longer near: skipped past, or far ahead */
            if (P.q[i].dec && (i < P.cur || i > P.cur + 1)) { junk[nj++] = P.q[i].dec; P.q[i].dec = NULL; P.q[i].state = T_NONE; }
        for (int k = 0; k < 2 && pick < 0 && P.on; k++) {   /* the track due, then the next */
            int i = P.cur + k;
            if (i < P.n && P.q[i].state == T_TAKEN && i != P.d_idx) P.q[i].state = T_NONE;   /* played before, or decoded ahead */
            if (i < P.n && P.q[i].state == T_NONE && i != P.d_idx) pick = i;
        }
        char *path = NULL;
        player_who who = P.who;
        load.gen = P.gen;
        load.idx = pick;
        if (pick >= 0 && (path = strdup(P.q[pick].path))) P.q[pick].state = T_LOADING;
        eta_unlock(&P.mu);
        for (int i = 0; i < nj; i++) eta_dec_close(junk[i]);
        if (!path) continue;
        const char *err = NULL;
        size_t size = 0;
        eta_phys ph = ETA_PHYS_S16;
        uint32_t rate = 0;
        uint64_t frames = 0;
        bool lossy = false;
        int fd = open_as(path, &who, &err);
        eta_dec *d = fd < 0 ? NULL : eta_dec_open_part(fd, &ph, &rate, &frames, &err, unwanted);
        if (d) close(fd);
        else if (fd >= 0) {
            uint8_t *ram = read_fd(fd, 0, &size, &err, unwanted);
            lossy = ram && eta_up_marked(ram, size);
            if (ram) d = eta_dec_open(ram, size, &ph, &rate, &frames, &err);   /* takes ram */
        }
        free(path);
        eta_lock(&P.mu);
        if (load.gen == P.gen && P.q[pick].state == T_LOADING) {
            track *t = &P.q[pick];
            t->dec = d;
            t->ph = ph;
            t->rate = rate;
            t->frames = frames;
            t->lossy = d && lossy && ph == ETA_PHYS_S24_3;
            t->err = err;
            t->state = d ? T_READY : T_FAILED;
            /* the next track not there yet: tried again until it is due. ETA Player on Windows
             * queues MP3s by the WAV it is still decoding them to. */
            if (!d && (err == GIVEN_UP || (err == NOT_FOUND && (pick != P.cur || (P.songs && P.heard < P.put))))) t->state = T_NONE;
            d = NULL;
        }
        eta_unlock(&P.mu);
        eta_dec_close(d);   /* a load for a queue that has since changed */
    }
    return NULL;
}

void player_init(void)
{
    eta_mutex_init(&P.mu);
    if (eta_thread(loader, NULL)) fprintf(stderr, "eta-send: player: no loader thread; playing files won't work\n");
}
