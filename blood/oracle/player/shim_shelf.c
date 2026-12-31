/* 2.8.1's albums, search and orders behind plain functions, for the tests. SPDX-License-Identifier: MIT */
#include "library.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* An answer as text. Cut off: -1, which no test takes for an answer. */
typedef struct { char *b; size_t cap; int n; } text;
static void say(text *t, const char *f, ...)
{
    va_list a;
    va_start(a, f);
    int n = t->n < 0 ? -1 : vsnprintf(t->b + t->n, t->cap - (size_t)t->n, f, a);
    va_end(a);
    t->n = n < 0 || (size_t)(t->n + n) >= t->cap ? -1 : t->n + n;
}

static keep k;
static shelf *parts, *one;
static bool gone(const song *s, void *arg) { (void)arg; return strstr(s->path, "/away/"); }
static void shut(void)
{
    if (parts) shelf_free(parts);
    if (one) shelf_free(one);
    parts = one = NULL;
    for (size_t i = 0; i < k.songs.cap; i++) if (k.songs.k[i]) song_drop(k.songs.v[i]);
    for (size_t i = 0; i < k.looks.cap; i++) if (k.looks.k[i]) free(k.looks.v[i]);
    for (int i = 0; i < k.nfolders; i++) free(k.folders[i]);
    free(k.folders); map_free(&k.songs); map_free(&k.looks);
    k = (keep){ 0 };
}
/* A line for each song, its fields apart by 0x1F: path, title, artist, album, album artist, genre, composer, year, day, track, seconds, bpm, key, kbps, kind, rate, bits, and the look of its album: hue, light, picture
 * (hue "-": none; below 0: grey; picture 0: not known). */
void c_shelf_open(const char *l, size_t size, bool editions)
{
    (void)size;
    shut();
    keep_add(&k, "/m");
    for (; *l; l += strcspn(l, "\n") + 1) {
        enum { MOST = 20 };
        char w[MOST][300], id[2300];
        const char *at = l;
        for (int i = 0; i < MOST; i++) { size_t n = strcspn(at, "\x1F\n"); snprintf(w[i], sizeof w[i], "%.*s", (int)n, at); at += n + (at[n] == '\x1F'); }
        tags t = { .title = w[1], .artist = w[2], .album = w[3], .album_artist = w[4], .genre = w[5], .composer = w[6], .year = atoi(w[7]), .day = atoi(w[8]), .track = atoi(w[9]), .seconds = atof(w[10]), .bpm = atof(w[11]), .kbps = atoi(w[13]) };
        snprintf(t.f.kind, sizeof t.f.kind, "%s", w[14]);
        t.f.rate = atoi(w[15]); t.f.bits = atoi(w[16]); t.f.channels = 2;
        song *s = song_new(w[0], 5, &t, false);
        s->key = atoi(w[12]);
        keep_put(&k, s);
        if (!strcmp(w[17], "-")) continue;
        album_id(s, id, sizeof id);
        uint8_t small[THUMB];
        int p = atoi(w[19]);
        for (int i = 0; i < THUMB; i++) small[i] = (uint8_t)((i * p * 37 + p * 90) % 200);
        keep_look(&k, id, (look){ atof(w[17]), atof(w[18]), true }, p ? small : NULL);
    }
    parts = shelf_parts(&k);
    one = shelf_make(&k, editions, gone, NULL);
}
static const shelf *of(bool all) { return all ? one : parts; }

/* Everything about album i. all: of those put together. -2: there is none. */
int32_t c_shelf_album(bool all, uint32_t i, char *b, size_t cap)
{
    text t = { b, cap, 0 };
    if ((int)i >= of(all)->n) return -2;
    const album *a = of(all)->a + i;
    char h[1200];
    say(&t, "%s|%s|%s|%s|%s|%s|%s|%s|%d|%d|%s|%d|%.6g|%.6g", a->title, a->artist, a->genre, a->genre_id, a->format, a->kind, a->section, look_name(a->l), a->year, a->year ? a->day : 0, album_singles(a) ? "" : a->filed, a->key, a->bpm, a->worth);
    say(&t, "|%s", a->small || a->l.known ? a->face : "");
    if (!all) { uint64_t mark; eta_odd o = album_odd(a, h, sizeof h, &mark); say(&t, "|odd %d", (int)o.kind); }
    for (int v = 0; v < a->nversions; v++) { int from, to; album_version(a, a->versions[v], &from, &to); say(&t, "|%d-%d %s", from, to, a->nversions > 1 ? album_heading(a, a->versions[v], h, sizeof h) : ""); }
    for (int o = 0; o < 8; o++) say(&t, "|%s", shelf_name((order)o, a, h, sizeof h));
    for (int n = 0; n < a->n; n++) say(&t, "\n%s", a->songs[n]->path);
    return t.n;
}
/* Which album has the songs of that part now. */
int32_t c_shelf_home(uint32_t i) { return shelf_find(one, parts->a[i].id); }

/* The albums that fit, in order: each one's first song, and which of its songs fit. Then where the shelves begin. */
int32_t c_shelf_row(const char *q, size_t n, uint32_t o, char *b, size_t cap)
{
    (void)n;
    text t = { b, cap, 0 };
    album **row;
    search s = search_parse(q);
    int many = search_row(&s, one, (order)o, &row);
    for (int i = 0; i < many; i++) {
        say(&t, "%s:", row[i]->songs[0]->path);
        for (int j = 0; j < row[i]->n; j++) if (search_fits(&s, row[i], j)) say(&t, "%d,", j);
        say(&t, "\n");
    }
    strip p = strip_make(row, many, (order)o);
    for (int i = 0; i < p.nshelves; i++) say(&t, "%d ", p.from[i]);
    strip_free(&p);
    free(row);
    return t.n;
}
int32_t c_shelf_hints(const char *q, size_t n, char *b, size_t cap)
{
    (void)n;
    text t = { b, cap, 0 };
    hint h[40];
    int many = search_hints(q, one, BY_TEMPO, h, 40);
    for (int i = 0; i < many; i++) say(&t, "%s|%s|%d|%s\n", h[i].label, h[i].query, h[i].count, h[i].l.known ? look_name(h[i].l) : "");
    return t.n;
}
int32_t c_shelf_boxes(const char *q, size_t n) { (void)n; return search_boxes(q); }
/* What the suggestions add-on reads. */
int32_t c_shelf_json(char *b, size_t cap)
{
    FILE *f = fmemopen(b, cap, "w");
    if (!f) return -1;
    bool ok = keep_json(&k, f);
    long n = ftell(f);
    return fclose(f) || !ok || (size_t)n >= cap ? -1 : (int32_t)n;
}
