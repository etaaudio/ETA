/* A new receiver takes the place of the paired one when that is gone (SPEC 11.5). One rule for eta-send, BAE
 * Sender and the Mac's etad, asked once a second (each HELLO) while the paired receiver doesn't answer.
 * SPDX-License-Identifier: MIT */
#ifndef ETA_SWITCH_H
#define ETA_SWITCH_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SWITCH_SEC     1000000000ull
#define SWITCH_WAIT    (60 * SWITCH_SEC)   /* the others were on all along: the old one may only be restarting */
#define SWITCH_FRESH   (3 * SWITCH_SEC)    /* first answer this long after the old one went: turned on since */
#define SWITCH_FRESH_WIFI (7 * SWITCH_SEC) /* Wi-Fi is asked a few seconds later than the cable */
#define SWITCH_SURE    (3 * SWITCH_SEC)    /* it has to answer this long: our cable back in brings the old one back too */
#define SWITCH_LOOK    1                   /* HELLO rounds to the old one alone before everyone is asked */
#define SWITCH_LOOK_WIFI 4
#define SWITCH_HEARD   2500000000ull       /* ns: "answers now", so one lost reply doesn't matter */
#define SWITCH_LAPSE   (5 * SWITCH_SEC)    /* silent for longer: it answers anew */
#define SWITCH_SHOWN 600000000000ull       /* ns the apps say so */

/* A receiver other than the paired one that answers now. same_addr: at the paired one's address. busy: it plays
 * from another sender. used: its place in known_rx, -1 for a stranger. since: when it began to answer. */
typedef struct { bool same_addr, busy, wifi; int used; uint64_t since; } switch_seen;

/* Index of the one to pair with, or -1. lost_at: when the paired one stopped answering. */
static inline int switch_pick(const switch_seen *o, int n, uint64_t lost_at, uint64_t now)
{
    int fresh = -1, used = -1, only = -1, can = 0;
    bool tie = false;
    for (int i = 0; i < n; i++) {
        if (o[i].same_addr) return i;   /* a new card in the same computer: the old one can't come back beside it */
        if (o[i].busy || (o[i].wifi && o[i].used < 0)) continue;   /* a stranger on Wi-Fi may be the neighbour's */
        can++;
        only = i;
        if (o[i].used >= 0 && (used < 0 || o[i].used < o[used].used)) used = i;
        if (o[i].since < lost_at + (o[i].wifi ? SWITCH_FRESH_WIFI : SWITCH_FRESH)) continue;
        if (fresh < 0 || o[i].since > o[fresh].since + SWITCH_SEC / 2) { fresh = i; tie = false; continue; }
        if (o[i].since + SWITCH_SEC / 2 < o[fresh].since) continue;
        tie = o[i].used < 0 && o[fresh].used < 0;   /* both answered the same HELLO: the last used */
        if (o[i].used >= 0 && (o[fresh].used < 0 || o[i].used < o[fresh].used)) fresh = i;
    }
    if (fresh >= 0) return now - o[fresh].since >= SWITCH_SURE && !tie ? fresh : -1;   /* one off, another on: the newest is meant */
    if (now - lost_at < SWITCH_WAIT) return -1;
    return can == 1 ? only : used;   /* several, none played to before: the user picks */
}

/* Two receiver programs at one address (a test beside the installed one) answer in turn. A receiver that restarted never
 * comes back with its last epoch, so that one is the other program: keep to the newer while it answers, else each answer
 * looks like a restart, whose HELLO both answer again, without end. */
typedef struct { uint16_t old; bool have_old, told; uint64_t heard; } epoch_watch;   /* heard: any packet of the one we keep to */

static inline void epoch_changed(epoch_watch *w, uint16_t was) { w->old = was; w->have_old = true; w->told = false; }

/* A packet with this epoch is the other program's: leave it. cur: the one we keep to, if have. */
static inline bool epoch_stray(epoch_watch *w, bool have, uint16_t cur, uint16_t epoch, uint64_t now, const char *who)
{
    if (!have) w->have_old = false;
    if (w->have_old && epoch == w->old && epoch != cur && now - w->heard < SWITCH_HEARD) {
        if (!w->told) fprintf(stderr, "%s: two receivers answer at one address; keeping to the one that came last\n", who);
        return w->told = true;
    }
    w->heard = now;
    return false;
}

/* The receivers this sender played to, the last one first. Kept in the file "known": 16 bytes of DEVICE_ID each. */
typedef struct { uint8_t id[16][16]; int n; } known_rx;

static inline int known_find(const known_rx *k, const uint8_t id[16])
{
    for (int i = 0; i < k->n; i++) if (!memcmp(k->id[i], id, 16)) return i;
    return -1;
}

static inline void known_load(known_rx *k, const char *path)
{
    FILE *f = fopen(path, "rb");
    k->n = f ? (int)fread(k->id, 16, 16, f) : 0;
    if (f) fclose(f);
}

static inline void known_save(const known_rx *k, const char *path)   /* path NULL: not kept */
{
    FILE *f = path ? fopen(path, "wb") : NULL;
    if (!f) return;
    fwrite(k->id, 16, (size_t)k->n, f);
    fclose(f);
}

/* It plays to id. alone: not in a group, whose members keep their order. */
static inline void known_use(known_rx *k, const uint8_t id[16], bool alone, const char *path)
{
    int at = known_find(k, id);
    if (at == 0 || (at > 0 && !alone)) return;
    if (at < 0) at = k->n < 16 ? k->n++ : 15;   /* full: the oldest goes */
    memmove(k->id[1], k->id[0], (size_t)at * 16);
    memcpy(k->id[0], id, 16);
    known_save(k, path);
}

static inline void known_del(known_rx *k, const uint8_t id[16], const char *path)
{
    int at = known_find(k, id);
    if (at < 0) return;
    k->n--;
    memmove(k->id[at], k->id[at + 1], (size_t)(k->n - at) * 16);
    known_save(k, path);
}

/* ---- receivers switched off because they don't answer (SPEC 11.6) ---- */
#define GONE_ROUNDS 60                              /* seconds a member may be silent while another answers */
#define GONE_NOW    3000000000ull                   /* ns: not answering, when the user picks another */
#define GONE_ASK    5000000000ull                   /* ns between HELLOs to everyone while one is listed as not answering */

typedef struct { uint8_t id[16]; char name[65]; uint64_t at; } gone_rx;   /* at 0: a free place */
#define GONE_MAX 8

/* Has it an id? Else it was chosen by this name, and never answered. */
static inline bool gone_known(const gone_rx *g) { static const uint8_t none[16]; return memcmp(g->id, none, 16) != 0; }

static inline void gone_del(gone_rx *g, const uint8_t id[16])
{
    for (int i = 0; i < GONE_MAX; i++) if (!memcmp(g[i].id, id, 16)) g[i].at = 0;
}

static inline void gone_add(gone_rx *g, const uint8_t id[16], const char *name, uint64_t now)
{
    int k = 0;
    for (int i = 0; i < GONE_MAX; i++) if (!memcmp(g[i].id, id, 16) && (gone_known(&g[i]) || !strcmp(g[i].name, name))) g[i].at = 0;
    for (int i = 1; i < GONE_MAX; i++) if (g[i].at < g[k].at) k = i;   /* a free place, else the oldest */
    memcpy(g[k].id, id, 16);
    snprintf(g[k].name, sizeof g[k].name, "%s", name);
    g[k].at = now;
}

/* Any listed still? They go after SWITCH_SHOWN. */
static inline bool gone_any(gone_rx *g, uint64_t now)
{
    bool any = false;
    for (int i = 0; i < GONE_MAX; i++) {
        if (g[i].at && now - g[i].at > SWITCH_SHOWN) g[i].at = 0;
        any |= g[i].at != 0;
    }
    return any;
}

/* ---- ETA's defaults, when the first stream to a newly paired receiver fails (SPEC 11.7) ---- */
#define DEF_CYCLE_US  500
#define DEF_BUFFER_US 20000
#define WIFI_CYCLE_US  4000     /* Wi-Fi delivers in bursts: fewer, bigger packets, and a buffer that rides them out */
#define WIFI_BUFFER_US 200000
static inline uint32_t def_cycle(bool wifi) { return wifi ? WIFI_CYCLE_US : DEF_CYCLE_US; }
static inline uint32_t def_buffer(bool wifi, uint32_t min_us) { uint32_t us = wifi ? WIFI_BUFFER_US : DEF_BUFFER_US; return min_us > us ? min_us : us; }
#define FIRST_OK 5000000000ull   /* ns a first stream has to play */

/* WATCH: the first stream hasn't played yet. WANT, UNDO: change the settings before the next one. ON: trying the defaults. */
typedef struct { enum { TRY_OFF, TRY_WATCH, TRY_WANT, TRY_ON, TRY_UNDO } st; uint32_t cycle_us, buffer_us; } try_set;

static inline void try_failed(try_set *t)
{
    if (t->st == TRY_WATCH) t->st = TRY_WANT;
    else if (t->st == TRY_ON) t->st = TRY_UNDO;
}

/* Another receiver, or a group: the trial starts anew (watch) or is over. Defaults still being tried were
 * the last one's: the user's own cycle comes back. The buffer is the receiver's. */
static inline void try_anew(try_set *t, bool watch, uint32_t *cycle_us)
{
    if (t->st == TRY_ON || t->st == TRY_UNDO) *cycle_us = t->cycle_us;
    t->st = watch ? TRY_WATCH : TRY_OFF;
}

/* The receiver is reached another way than last time (was: 0 cable, 1 Wi-Fi, -1 not known): ETA's defaults follow, true if
 * they change. Any other settings are the user's own and stay. 50 ms is what a new receiver starts with. */
static inline bool path_step(int *was, bool wifi, uint32_t *cycle_us, uint32_t *buffer_us, uint32_t min_us)
{
    if (*was == wifi || !*buffer_us) return false;
    bool known = *was >= 0;
    *was = wifi;
    if (!known && !wifi) return false;   /* the first start with this rule: on the cable nothing was wrong */
    if (*cycle_us != def_cycle(!wifi) && !(wifi && *cycle_us == WIFI_CYCLE_US)) return false;
    if (*buffer_us != def_buffer(!wifi, min_us) && *buffer_us != 50000) return false;
    *cycle_us = def_cycle(wifi);
    *buffer_us = def_buffer(wifi, min_us);
    return true;
}

/* The settings for the next stream: true if they change. min_us: the receiver's smallest buffer; buffer 0: it has no such setting. */
static inline bool try_step(try_set *t, bool wifi, uint32_t *cycle_us, uint32_t *buffer_us, uint32_t min_us)
{
    uint32_t def = def_buffer(wifi, min_us);
    if (t->st == TRY_WANT) {
        t->st = TRY_OFF;
        if (*cycle_us == def_cycle(wifi) && (!*buffer_us || *buffer_us == def)) return false;   /* they are the defaults already */
        t->cycle_us = *cycle_us;
        t->buffer_us = *buffer_us;
        *cycle_us = def_cycle(wifi);
        if (*buffer_us) *buffer_us = def;
        t->st = TRY_ON;
        return true;
    }
    if (t->st != TRY_UNDO) return false;
    t->st = TRY_OFF;
    *cycle_us = t->cycle_us;
    *buffer_us = t->buffer_us;
    return true;
}

/* ---- receivers join the music by themselves (SPEC 11.8) ---- */
#define JOIN_FREE   (60 * SWITCH_SEC)   /* it played for another computer: a pause there doesn't bring our music */
#define SYNC_MAX_NS 1000000             /* further from the leader than this, for SYNC_BAD: out of sync. A first guess, to be measured */
#define SYNC_BAD    (5 * SWITCH_SEC)
#define FAIL_WINDOW (60 * SWITCH_SEC)   /* a member that fails three times within this ends the group */
#define GROUP_WIFI_US 200000            /* the smallest buffer with a member on Wi-Fi. To be measured: 50, 100 or 200 ms */
#define GROW_MIN_US   50000             /* a buffer this much too small grows at once; the clock takes minutes for it */

/* busy_at: when it last played for another sender, 0 = never heard so. */
static inline bool join_may(bool busy, uint64_t busy_at, bool wifi, bool used, uint64_t now)
{
    return !busy && (!busy_at || now - busy_at >= JOIN_FREE) && (!wifi || used);
}

typedef struct { bool settled; uint64_t good, bad; } sync_watch;   /* settled: it has been in sync for SYNC_BAD */

/* Asked every 100 ms while the group plays; true once the member has failed. newcomer: joined by itself, so it has to start
 * and get in sync. fresh: it and the leader report their lag. One that never synced (before revision 1.9) and was chosen by
 * the user plays on. */
static inline bool sync_failed(sync_watch *w, bool newcomer, bool fresh, int64_t off_ns, uint64_t now)
{
    if (fresh && off_ns <= SYNC_MAX_NS && off_ns >= -SYNC_MAX_NS) {
        w->bad = 0;
        if (!w->good) w->good = now;
        if (now - w->good >= SYNC_BAD) w->settled = true;
        return false;
    }
    w->good = 0;
    if (w->settled ? !fresh : !newcomer) { w->bad = 0; return false; }
    if (!w->bad) w->bad = now;
    return now - w->bad >= SYNC_BAD;
}

typedef struct { uint64_t at[3]; } fail_log;

static inline bool failed_thrice(fail_log *f, uint64_t now)
{
    f->at[0] = f->at[1], f->at[1] = f->at[2], f->at[2] = now;
    return f->at[0] && now - f->at[0] <= FAIL_WINDOW;
}
#endif
