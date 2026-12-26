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
/* The newest version to offer, to out[40]. A stable version is offered stable ones only. latest: GitHub's newest stable one, or ""; feed: its releases.atom. */
static inline bool rel_pick(const char *latest, const char *feed, const char *running, char *out, bool *test)
{
    char best[40] = "", v[40];
    bool stable = rel_ok(latest) && !strchr(latest, '-');
#define TEST(v) (strchr(v, '-') || !stable || rel_older(latest, v))
    if (stable && rel_older(running, latest)) snprintf(best, sizeof best, "%.39s", latest);
    if (TEST(running))
        for (const char *p = feed; (p = strstr(p, "<id>tag:github.com,2008:Repository/"));) {
            p += 35;
            const char *s = p + strspn(p, "0123456789");
            size_t n = strcspn(s, "<");
            if (strncmp(s, "/v", 2) || n < 3 || n > 40) continue;
            snprintf(v, sizeof v, "%.*s", (int)n - 2, s + 2);
            if (rel_ok(v) && rel_older(running, v) && (!best[0] || rel_older(best, v))) strcpy(best, v);
        }
    strcpy(out, best);
    *test = best[0] && TEST(best);
#undef TEST
    return best[0] != 0;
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

enum { REL_NONE, REL_UP_TO_DATE, REL_NEW, REL_NO_FILE, REL_FAILED };
typedef struct {
    int found;              /* what a check found */
    bool test, checking, getting, started;   /* started: from here; an older update's failure isn't shown */
    char of[120], repo[40], version[40], name[100], sum[65];   /* of: the system and version it was found for */
    char error[400];
} rel_rx;
typedef struct { char title[120], note[460]; const char *button; bool red, busy; } rel_row;

/* Where each system's releases are. Others can't be updated over the network yet. */
static inline const char *rel_repo(const char *system) { return !strcmp(system, "beta-os") ? "etaaudio/beta-os" : NULL; }
static inline const char *rel_system(const char *s) { return !strcmp(s, "beta-os") ? "\316\262ETA OS" : !strcmp(s, "lyte-os") ? "Lyte OS" : !strcmp(s, "ode-os") ? "ODE" : s; }
static inline bool rel_runs(const char *state) { return state[0] && strcmp(state, "done") && strcmp(state, "failed"); }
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
        note = "Leave the receiver switched on.";
        o.busy = true;
    } else if (r->checking) { note = "Checking"; o.busy = true; }
    else if (r->found == REL_NEW) {
        snprintf(o.title, sizeof o.title, "%.40s is available", r->version);
        note = r->error[0] ? r->error : r->test ? "Test version. The music stops for about a minute." : "The music stops for about a minute.";
        o.red = r->error[0];
        o.button = "Install";
    } else if (r->error[0]) { note = r->error; o.red = r->found != REL_FAILED; }
    else if (r->found == REL_UP_TO_DATE) note = "Up to date";
    else if (r->found == REL_NO_FILE) { snprintf(o.note, sizeof o.note, "%.40s is available, but not as an update. Write it to the card by hand.", r->version); note = o.note; }
    else if (r->started && !strcmp(state, "failed")) { note = why[0] ? why : "The update failed."; o.red = true; }
    else if (r->started && !strcmp(state, "done")) note = "Up to date";
    if (note != o.note) snprintf(o.note, sizeof o.note, "%s", note);
    if (o.busy) o.button = NULL;
    return o;
}
#endif
