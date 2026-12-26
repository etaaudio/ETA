/* Which release of ETA to offer, as the Mac's CheckUpdate.swift picks it. Header-only and portable: tests/test_library.c. SPDX-License-Identifier: MIT */
#ifndef RELEASE_H
#define RELEASE_H
#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int rel_cmp(const char *a, const char *b)   /* numbers by their value: beta.3 before beta.10 */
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
static bool rel_older(const char *a, const char *b)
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
static bool rel_ok(const char *v)
{
    if (!isdigit((unsigned char)*v) || strlen(v) > 38) return false;
    for (; *v; v++) if (!isalnum((unsigned char)*v) && *v != '.' && *v != '-') return false;
    return true;
}
/* The newest version to offer, to out[40]. A stable version is offered stable ones only. latest: GitHub's newest stable one, or ""; feed: its releases.atom. */
static bool rel_pick(const char *latest, const char *feed, const char *running, char *out, bool *test)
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
/* The file's checksum in SHA256SUMS ("<sum>  <name>" on each line), in small letters. */
static bool rel_sum(const char *sums, const char *file, char out[65])
{
    for (const char *l = sums; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        size_t n = strspn(l, "0123456789abcdefABCDEF");
        const char *f = l + n + strspn(l + n, " ");
        if (*f == '*') f++;
        if (n != 64 || strcspn(f, "\r\n") != strlen(file) || strncmp(f, file, strlen(file))) continue;
        for (int i = 0; i < 64; i++) out[i] = (char)tolower((unsigned char)l[i]);
        out[64] = 0;
        return true;
    }
    return false;
}
#endif
