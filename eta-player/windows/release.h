/* Which release of ETA or of a receiver's system to offer, and what the receiver's row says of it, as the Mac's CheckUpdate.swift picks it. Header-only and portable: tests/test_library.c. SPDX-License-Identifier: MIT */
#ifndef RELEASE_H
#define RELEASE_H
#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline int rel_cmp(const char *a, const char *b)   /* numbers by their value: beta.3 before beta.10 */
{
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            char *e, *f;
            unsigned long x = strtoul(a, &e, 10), y = strtoul(b, &f, 10);
            if (x != y) return x < y ? -1 : 1;
            a = e; b = f;
        } else if (*a != *b) return *a < *b ? -1 : 1;
        else a++, b++;
    }
    return !!*a - !!*b;
}
/* 1.2.0-beta.3 < 1.2.0-beta.10 < 1.2.0 < 1.10.0 */
static inline bool rel_older(const char *a, const char *b)
{
    char x[40], y[40];
    snprintf(x, sizeof x, "%.39s", a); snprintf(y, sizeof y, "%.39s", b);
    char *p = strchr(x, '-'), *q = strchr(y, '-');
    if (p) *p++ = 0;
    if (q) *q++ = 0;
    int c = rel_cmp(x, y);
    if (c) return c < 0;
    if (!p != !q) return p != NULL;   /* a test version comes before its release */
    return p && rel_cmp(p, q) < 0;
}
static inline bool rel_ok(const char *v)
{
    if (!isdigit((unsigned char)*v) || strlen(v) > 38) return false;
    for (; *v; v++) if (!isalnum((unsigned char)*v) && *v != '.' && *v != '-') return false;
    return true;
}
/* The newest version to offer, to out[40]. A stable version is offered stable ones only. latest: GitHub's newest stable one, or ""; feed: its releases.atom. below: only what is older than this one; "": any. */
static inline bool rel_pick(const char *latest, const char *feed, const char *running, const char *below, char *out, bool *test)
{
    char best[40] = "", v[40];
    bool stable = rel_ok(latest) && !strchr(latest, '-');
#define TEST(v) (strchr(v, '-') || !stable || rel_older(latest, v))
#define FITS(v) (rel_older(running, v) && (!*below || rel_older(v, below)))
    if (stable && FITS(latest)) snprintf(best, sizeof best, "%.39s", latest);
    if (TEST(running))
        for (const char *p = feed; (p = strstr(p, "<id>tag:github.com,2008:Repository/"));) {
            p += 35;
            const char *s = p + strspn(p, "0123456789");
            size_t n = strcspn(s, "<");
            if (strncmp(s, "/v", 2) || n < 3 || n > 40) continue;
            snprintf(v, sizeof v, "%.*s", (int)n - 2, s + 2);
            if (rel_ok(v) && FITS(v) && (!best[0] || rel_older(best, v))) strcpy(best, v);
        }
    strcpy(out, best);
    *test = best[0] && TEST(best);
#undef FITS
#undef TEST
    return best[0] != 0;
}
enum { REL_NONE, REL_UP_TO_DATE, REL_NEW, REL_NO_FILE, REL_FAILED };   /* what a check found */
/* From the newest version down to the first that GitHub has: its feed also names the tag of a release that is still a draft, whose files nobody can get.
 * look: REL_NONE for such a version, or else what the check found. version[40] is "" if none is left. */
static inline int rel_offer(const char *latest, const char *feed, const char *running, int (*look)(void *ctx, const char *version), void *ctx, char *version, bool *test)
{
    char below[40] = "";
    while (rel_pick(latest, feed, running, below, version, test)) {
        int found = look(ctx, version);
        if (found != REL_NONE) return found;
        strcpy(below, version);
    }
    return REL_UP_TO_DATE;
}
static inline bool rel_hex(const char *l, char out[65])
{
    if (strspn(l, "0123456789abcdefABCDEF") != 64) return false;
    for (int i = 0; i < 64; i++) out[i] = (char)tolower((unsigned char)l[i]);
    out[64] = 0;
    return true;
}
/* A receiver's update file: its name goes into an address and a path here. n: the name's length */
static inline bool rel_update(const char *f, size_t n, char name[100])
{
    if (n < 8 || n > 99 || strncmp(f + n - 7, ".update", 7) || *f == '.') return false;
    for (size_t i = 0; i < n; i++) if (!isalnum((unsigned char)f[i]) && !strchr("._-", f[i])) return false;
    snprintf(name, 100, "%.*s", (int)n, f);
    return true;
}
/* The file's checksum in SHA256SUMS ("<sum>  <name>" on each line), in small letters. file NULL: the receiver's update file, to name. */
static inline bool rel_sum(const char *sums, const char *file, char out[65], char name[100])
{
    for (const char *l = sums; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        size_t n = strspn(l, "0123456789abcdefABCDEF"), len;
        const char *f = l + n + strspn(l + n, " ");
        if (*f == '*') f++;
        len = strcspn(f, "\r\n");
        if (file ? len != strlen(file) || strncmp(f, file, len) : !rel_update(f, len, name)) continue;
        if (rel_hex(l, out)) return true;
    }
    return false;
}
/* ETA's installer for Windows: with the beta driver on a PC that has it, if the release has that one, or else the normal one. */
static inline bool rel_setup(const char *sums, const char *version, bool driver, char out[65], char name[100])
{
    for (int d = driver; d >= 0; d--) {
        snprintf(name, 100, "ETA-%.38s-windows-setup%s.exe", version, d ? "-tester-driver" : "");
        if (rel_sum(sums, name, out, name)) return true;
    }
    return false;
}
/* The same for the update file from GitHub's description of a release, for those without SHA256SUMS. In an asset the name comes before the digest. */
static inline bool rel_described(const char *json, char out[65], char name[100])
{
    for (const char *p = json; p && (p = strstr(p, "\"name\":"));) {
        p += 7;
        p += strspn(p, " ");
        const char *next = strstr(p, "\"name\":"), *d = strstr(p, "\"sha256:");
        if (*p++ == '"' && rel_update(p, strcspn(p, "\""), name) && d && (!next || d < next) && rel_hex(d + 8, out)) return true;
    }
    return false;
}

/* ---- the receiver's row ---- */

typedef struct {
    int found;              /* what a check found */
    bool test, checking, getting;
    double started;         /* when, from here; 0: it wasn't, and an older update's failure isn't shown */
    char of[120], repo[40], version[40], name[100], sum[65];   /* of: the system and version it was found for */
    char error[400];
} rel_rx;
typedef struct { char title[120], note[460]; const char *button; bool red, busy; } rel_row;

/* Where each system's releases are. Others can't be updated over the network yet. */
static inline const char *rel_repo(const char *system) { return !strcmp(system, "beta-os") ? "etaaudio/beta-os" : NULL; }
static inline const char *rel_system(const char *s) { return !strcmp(s, "beta-os") ? "\316\262ETA OS" : !strcmp(s, "lyte-os") ? "Lyte OS" : !strcmp(s, "ode-os") ? "ODE" : s; }
/* A βETA OS file that brings another system to put beside it (beta-os kernel/other.h): front is its first n bytes, of size in all */
static inline bool rel_brings_other(const unsigned char *front, size_t n, unsigned long long size) { return (n >= 196 && !memcmp(front + 180, "ETA-WITH-OTHER-1", 16)) || size > 180 + (16u << 20); }
static inline bool rel_runs(const char *state) { return state[0] && strcmp(state, "done") && strcmp(state, "failed"); }
static inline bool rel_begins(const rel_rx *r, double now) { return r->getting || (r->started > 0 && now - r->started < 4); }   /* eta-send's update says it a moment later */
/* What came of a check, and of a download that eta-send has now. A dropped file makes the row anew: then an answer to something older is for nobody. */
static inline void rel_checked(rel_rx *r, int found, bool test, const char *version, const char *name, const char *sum, const char *error)
{
    if (!r->checking) return;
    r->checking = false; r->found = found; r->test = test;
    snprintf(r->version, sizeof r->version, "%s", version); snprintf(r->name, sizeof r->name, "%s", name); snprintf(r->sum, sizeof r->sum, "%s", sum); snprintf(r->error, sizeof r->error, "%s", error);
}
static inline void rel_got(rel_rx *r, const char *error, double now)
{
    if (!r->getting) return;
    r->getting = false;
    snprintf(r->error, sizeof r->error, "%s", error);
    if (!error[0]) { r->started = now; r->found = REL_NONE; }
}
/* state, to, percent, why: eta-send's update, which can also come from a dropped file */
static inline rel_row rel_says(const rel_rx *r, const char *system, const char *version, const char *state, const char *to, int percent, const char *why)
{
    rel_row o = { .button = "Check for Update" };
    const char *note = "";
    snprintf(o.title, sizeof o.title, "%.60s %.40s", rel_system(system), version);
    if (r->getting) { snprintf(o.title, sizeof o.title, "Updating to %.40s\342\200\246", r->version); note = "Downloading it"; o.busy = true; }
    else if (rel_runs(state)) {
        char pc[20] = "";
        if (!strcmp(state, "sending")) snprintf(pc, sizeof pc, " %d%%", percent);
        snprintf(o.title, sizeof o.title, "Updating to %.40s\342\200\246%s", to, pc);
        note = "Keep the receiver switched on.";
        o.busy = true;
    } else if (r->checking) { note = "Checking"; o.busy = true; }
    else if (r->found == REL_NEW) {
        snprintf(o.title, sizeof o.title, "%.40s is available", r->version);
        note = r->error[0] ? r->error : r->test ? "This is a test version. The music stops for about a minute." : "The music stops for about a minute.";
        o.red = r->error[0];
        o.button = "Install";
    } else if (r->error[0]) { note = r->error; o.red = r->found != REL_FAILED; }
    else if (r->found == REL_UP_TO_DATE) note = "Up to date";
    else if (r->found == REL_NO_FILE) { snprintf(o.note, sizeof o.note, "%.40s is available, but you can't install it from here. Write it to the receiver's card on your computer.", r->version); note = o.note; }
    else if (r->started > 0 && !strcmp(state, "failed")) { note = why[0] ? why : "The update failed."; o.red = true; }
    else if (r->started > 0 && !strcmp(state, "done")) note = "Up to date";
    if (note != o.note) snprintf(o.note, sizeof o.note, "%s", note);
    if (o.busy) o.button = NULL;
    return o;
}

/* ---- "Switch to ODE" (the Mac's CheckUpdate.swift) ---- */

#define REL_SWITCH_ASK "The music stops and the Pi restarts. ODE then starts every time. You can go back on ODE's page: System \342\206\222 \316\262ETA OS."
#define REL_SWITCH_AGAIN "ODE didn't come up last time. If it doesn't show up within 5 minutes, switch the Pi off and on, and \316\262ETA OS is back."
static inline const char *rel_switch_ask(bool no_way_back) { return no_way_back ? REL_SWITCH_ASK "\n\n" REL_SWITCH_AGAIN : REL_SWITCH_ASK; }
/* The row in the receiver panel. other: rx_other; update, state: how far eta-send's update and its switch are; why: the switch's error.
 * since: when it was asked for here; 0: it wasn't, and the end of an older one isn't shown. In the first 2 s the status may still have that one. */
static inline bool rel_switch_runs(const char *state, double since, double now) { return rel_runs(state) || (since > 0 && now - since < 2); }
/* The update's state for rel_switch_says: one that is still downloaded, or just handed over, counts as under way. */
static inline const char *rel_update_for_switch(const rel_rx *r, const char *update, double now) { return !rel_runs(update) && rel_begins(r, now) ? "asking" : update; }
static inline rel_row rel_switch_says(const char *other, const char *update, const char *state, const char *why, double since, double now)
{
    rel_row o = { 0 };
    const char *note = "";
    o.busy = rel_switch_runs(state, since, now);
    if (o.busy) note = "Switching to ODE\342\200\246";
    else if (since > 0 && !strcmp(state, "done")) note = "ODE is running.";
    else if (since > 0 && !strcmp(state, "failed")) {
        o.red = true;
        note = !strncmp(why, "ODE doesn't answer", 18) ? "ETA can't reach the Pi. Open ODE's page: if it is there, ODE runs, and ETA may be switched off on it. If there is no page, switch the Pi off and on: \316\262ETA OS comes back, or ODE starts again."
             : why[0] ? why : "The switch failed.";   /* "ODE didn't start. \316\262ETA OS is running again.", or why it wasn't begun */
    }
    snprintf(o.note, sizeof o.note, "%s", note);
    if (!o.busy && !rel_runs(update) && !strcmp(other, "ode-os")) o.button = "Switch to ODE";
    return o;
}
#endif
