/* eta-send's file player (player.h). SPDX-License-Identifier: MIT
 *
 * Three threads touch it, all under one mutex: the status socket (commands), the loader
 * (reads files into RAM and opens decoders, never holding the lock while it does), and the
 * main loop (decodes from RAM, a cycle's worth at a time). Decoders the main loop is done
 * with go to the loader to free, so a cycle never waits on freeing a large buffer.
 * ponytail: the whole file in RAM, as on the Mac: a 24-bit/192 kHz album track is ~150 MB.
 * Streaming from disk is the upgrade if a small Pi runs out of memory. */
#include "player.h"
#include "eta_decode.h"
#include "eta_thread.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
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
    const char *err;         /* T_FAILED */
} track;

static struct {
    eta_mutex mu;
    track q[MAXQ];
    int n, cur;              /* the queue; the track that is due */
    bool on, paused, started;
    player_who who;
    unsigned gen;            /* a new queue: loads for the old one are dropped */
    bool seek_req;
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
    uint32_t dop_rate;       /* DSD at this word rate goes as DoP (the DAC has no native DSD there); 0 = none */
    char err[192];           /* the last track skipped, and why */
} P = { .d_idx = -1 };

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

/* Locked. Make the main loop's track the one due, applying a seek. false: nothing to send. */
static bool settle(void)
{
    for (;;) {
        if (!P.on || P.paused) return false;
        if (P.cur >= P.n) { P.on = false; fprintf(stderr, "eta-send: player: end of the queue\n"); return false; }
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
            if (P.d_ph == ETA_PHYS_DSD32 && P.dop_rate == P.d_rate) {
                eta_dec_set_dop(P.d);
                P.d_dop = true;
                P.d_ph = ETA_PHYS_S24_3;
                P.d_rate *= 2;
                P.d_frames *= 2;
            }
        }
        if (P.seek_req) {
            P.seek_req = false;
            uint64_t f = P.seek_s <= 0 ? 0 : (uint64_t)(P.seek_s * P.d_rate);
            if (P.d_dop) f &= ~(uint64_t)1;   /* DoP: start on a 0x05 marker frame */
            if (P.d_frames && f > P.d_frames) f = P.d_frames;
            if (!eta_dec_seek(P.d, f)) P.d_pos = f;
        }
        return true;
    }
}

bool player_want(eta_phys *phys, uint32_t *rate)
{
    eta_lock(&P.mu);
    bool ok = settle();
    if (ok) { *phys = P.d_ph; *rate = P.d_rate; }
    eta_unlock(&P.mu);
    return ok;
}

void player_dsd_changed(void)
{
    eta_lock(&P.mu);
    P.dop_rate = 0;   /* "DoP at this rate" was auto's choice: the next DSD track asks again */
    eta_unlock(&P.mu);
}

void player_dop(void)
{
    eta_lock(&P.mu);
    if (P.d && P.d_ph == ETA_PHYS_DSD32) {
        P.dop_rate = P.d_rate;
        eta_dec_set_dop(P.d);
        P.d_dop = true;
        P.d_ph = ETA_PHYS_S24_3;
        P.d_rate *= 2;
        P.d_frames *= 2;
        P.d_pos *= 2;
        fprintf(stderr, "eta-send: player: the DAC lists no native DSD at %u Hz: sending DoP\n", P.dop_rate * 32);
    }
    eta_unlock(&P.mu);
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
    while (done < frames && settle()) {
        uint32_t k = eta_dec_read(P.d, out + (size_t)done * phys_bpf(P.d_ph), frames - done);
        P.d_pos += k;
        done += k;
        if (done == frames) break;
        /* the end of this track: the next one carries on gaplessly if it is loaded and the same format */
        eta_phys ph = P.d_ph;
        uint32_t rate = P.d_rate;
        P.cur++;
        if (!settle() || P.d_ph != ph || P.d_rate != rate) break;
    }
    eta_unlock(&P.mu);
    return done;
}

bool player_take_started(void)
{
    eta_lock(&P.mu);
    bool s = P.started;
    P.started = false;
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
    if (!P.on || P.cur >= P.n) {
        snprintf(out, cap, "null");
        eta_unlock(&P.mu);
        return;
    }
    char name[600];
    jstr(name, sizeof name, P.q[P.cur].name);
    bool have = P.d && P.d_idx == P.cur;
    double rate = have && P.d_rate ? P.d_rate : 1;
    int n = snprintf(out, cap,
        "{\"state\":\"%s\",\"track\":%s,\"index\":%d,\"count\":%d,\"format\":\"%s\",\"rate\":%u,\"dsd_rate\":%u,\"dop\":%s,"
        "\"position_s\":%.1f,\"duration_s\":%.1f,\"bit_perfect\":true",
        P.paused ? "paused" : have ? "playing" : "loading", name, P.cur, P.n, have ? names[P.d_ph] : "?", have ? P.d_rate : 0,
        !have ? 0 : P.d_dop ? P.d_rate / 2 * 32 : P.d_ph == ETA_PHYS_DSD32 ? P.d_rate * 32 : 0, P.d_dop ? "true" : "false",
        have ? (double)P.d_pos / rate : 0.0, have ? (double)P.d_frames / rate : 0.0);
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
    P.on = P.paused = P.seek_req = false;
    P.err[0] = 0;
    P.gen++;
}

void player_command(const char *cmd, const player_who *who, char *reply, size_t cap)
{
#define OK()       snprintf(reply, cap, "{\"ok\":true}")
#define FAIL(why)  snprintf(reply, cap, "{\"ok\":false,\"error\":\"%s\"}", why)
    eta_lock(&P.mu);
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
            P.on = P.started = true;
            fprintf(stderr, "eta-send: player: %d track%s from %s\n", P.n, P.n == 1 ? "" : "s", P.q[P.cur].name);
            snprintf(reply, cap, "{\"ok\":true,\"count\":%d}", P.n);
        }
    } else if (!P.on || P.cur >= P.n) {
        FAIL("nothing is playing");
    } else if (!strcmp(cmd, "play pause")) {
        P.paused = true; OK();
    } else if (!strcmp(cmd, "play resume")) {
        P.paused = false; OK();
    } else if (!strcmp(cmd, "play toggle")) {
        P.paused = !P.paused; OK();
    } else if (!strcmp(cmd, "play stop")) {
        clear_queue(); OK();
    } else if (!strcmp(cmd, "play next")) {
        if (P.cur + 1 >= P.n) clear_queue(); else P.cur++;
        P.paused = false; OK();
    } else if (!strcmp(cmd, "play prev")) {   /* restarts the track after 3 s, as on the Mac */
        bool restart = P.d && P.d_idx == P.cur && P.d_rate && (double)P.d_pos / P.d_rate > 3.0;
        if (restart || P.cur == 0) { P.seek_req = true; P.seek_s = 0; }
        else P.cur--;
        P.paused = false; OK();
    } else if (!strncmp(cmd, "play seek ", 10)) {
        P.seek_s = strtod(cmd + 10, NULL);
        P.seek_req = true;
        P.paused = false; OK();
    } else {
        FAIL("unknown play command");
    }
    eta_unlock(&P.mu);
#undef OK
#undef FAIL
}

/* ---- the loader thread ---- */

#ifdef _WIN32
static const char NOT_FOUND[] = "file not found";

static uint8_t *read_file(const char *path, const player_who *who, size_t *size, const char **err)
{
    (void)who;   /* eta-send runs as the user on Windows: their own files */
    wchar_t w[4096];
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, w, 4096)) { *err = "file name too long"; return NULL; }
    FILE *f = _wfopen(w, L"rb");
    if (!f) { *err = errno == ENOENT ? NOT_FOUND : "can't open the file"; return NULL; }
    _fseeki64(f, 0, SEEK_END);
    long long n = _ftelli64(f);
    rewind(f);
    uint8_t *b = n > 0 ? malloc((size_t)n) : NULL;
    if (!b || fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); fclose(f); *err = n > 0 ? "can't read the file into memory" : "empty file"; return NULL; }
    fclose(f);
    *size = (size_t)n;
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

static uint8_t *read_file(const char *path, const player_who *who, size_t *size, const char **err)
{
    int fd = open_as(path, who, err);
    if (fd < 0) return NULL;
    struct stat st;
    uint8_t *b = NULL;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) *err = "not a file";
    else if (st.st_size <= 0) *err = "empty file";
    else if (!(b = malloc((size_t)st.st_size))) *err = "can't read the file into memory";
    else {
        size_t got = 0;
        ssize_t r = 1;
        while (got < (size_t)st.st_size && (r = read(fd, b + got, (size_t)st.st_size - got)) > 0) got += (size_t)r;
        if (got < (size_t)st.st_size) { free(b); b = NULL; *err = "can't read the file"; }
        else *size = got;
    }
    close(fd);
    return b;
}
#endif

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
            if (i < P.n && P.q[i].state == T_NONE && i != P.d_idx) pick = i;
        }
        char *path = NULL;
        player_who who = P.who;
        unsigned gen = P.gen;
        if (pick >= 0 && (path = strdup(P.q[pick].path))) P.q[pick].state = T_LOADING;
        eta_unlock(&P.mu);
        for (int i = 0; i < nj; i++) eta_dec_close(junk[i]);
        if (!path) continue;
        const char *err = NULL;
        size_t size = 0;
        uint8_t *ram = read_file(path, &who, &size, &err);
        eta_phys ph = ETA_PHYS_S16;
        uint32_t rate = 0;
        uint64_t frames = 0;
        eta_dec *d = ram ? eta_dec_open(ram, size, &ph, &rate, &frames, &err) : NULL;   /* takes ram */
        free(path);
        eta_lock(&P.mu);
        if (gen == P.gen && P.q[pick].state == T_LOADING) {
            track *t = &P.q[pick];
            t->dec = d;
            t->ph = ph;
            t->rate = rate;
            t->frames = frames;
            t->err = err;
            t->state = d ? T_READY : T_FAILED;
            /* the next track not there yet: tried again until it is due. ETA Player on Windows
             * queues MP3s by the WAV it is still decoding them to. */
            if (!d && err == NOT_FOUND && pick != P.cur) t->state = T_NONE;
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
