/* See insights.h. SPDX-License-Identifier: MIT */
#include "insights.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ---- days ---- */

static struct tm local(double t)
{
    time_t s = (time_t)t;
    struct tm d = { 0 };
#ifdef _WIN32
    localtime_s(&d, &s);
#else
    localtime_r(&s, &d);
#endif
    return d;
}
/* The day's number, so that neighbours differ by one, whatever the clocks do in spring and autumn. */
static int day_number(struct tm d)
{
    int y = d.tm_year + 1900, m = d.tm_mon + 1;
    if (m < 3) { y--; m += 12; }
    return 365 * y + y / 4 - y / 100 + y / 400 + (153 * (m - 3) + 2) / 5 + d.tm_mday;
}
int day_at(double t) { return day_number(local(t)); }
static int by_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return (x > y) - (x < y); }

static void days_make(insights *o, const listening *l, double now, int first_weekday)
{
    int today = day_at(now), n = 0, run = 0, *day = malloc((size_t)(l->n + 1) * sizeof *day);
    if (!day) abort();
    for (int i = 0; i < l->n; i++) day[i] = day_at(l->plays[i].start);
    qsort(day, (size_t)l->n, sizeof *day, by_int);
    for (int i = 0; i < l->n; i++) if (!n || day[i] != day[n - 1]) day[n++] = day[i];
    for (int i = 0; i < n; i++) { run = i && day[i] == day[i - 1] + 1 ? run + 1 : 1; if (run > o->longest) o->longest = run; }
    if (n && day[n - 1] >= today - 1) o->streak = run;   /* today may still come */
    struct tm d = local(now);
    int first = today - (d.tm_wday - first_weekday + 7) % 7;
    for (int w = 0; w < WEEKS; w++) {
        int from = first - 7 * (WEEKS - 1 - w);
        for (int k = 0; k < 7 && from + k <= today; k++) { int is = from + k; o->weeks[w].played[k] = bsearch(&is, day, (size_t)n, sizeof *day, by_int) != NULL; o->weeks[w].n++; }
        struct tm f = d;
        f.tm_mday -= today - from; f.tm_hour = 12; f.tm_isdst = -1;
        mktime(&f);
        o->weeks[w].month = f.tm_mon; o->weeks[w].mday = f.tm_mday;
    }
    free(day);
}

/* ---- sums by name ---- */

typedef struct { char *id, *name; double seconds, best; map names; } tally_row;   /* name: the spelling heard most, for `best` seconds */
typedef struct { tally_row *r; int n, cap; map at; } tally;
static tally_row *tally_add(tally *t, const char *id, const char *name, double seconds)
{
    void **v = map_at(&t->at, *id ? id : "\n", true);   /* a table has no empty names */
    if (!*v) {
        if (t->n == t->cap && !(t->r = realloc(t->r, (size_t)(t->cap = t->cap ? 2 * t->cap : 32) * sizeof *t->r))) abort();
        t->r[t->n] = (tally_row){ .id = strdup(id), .name = strdup(name) };
        *v = (void *)(uintptr_t)++t->n;
    }
    tally_row *r = &t->r[(uintptr_t)*v - 1];
    double **s = (double **)map_at(&r->names, *name ? name : "\n", true);
    if (!*s && !(*s = calloc(1, sizeof **s))) abort();
    **s += seconds; r->seconds += seconds;
    if (**s > r->best || (**s == r->best && strcmp(name, r->name) < 0)) { r->best = **s; if (strcmp(name, r->name)) { free(r->name); r->name = strdup(name); } }
    return r;
}
static int by_seconds(const void *a, const void *b) { const tally_row *x = a, *y = b; return x->seconds != y->seconds ? (x->seconds < y->seconds) - (x->seconds > y->seconds) : strcmp(x->id, y->id); }
static void tally_free(tally *t)
{
    for (int i = 0; i < t->n; i++) { tally_row *r = &t->r[i]; free(r->id); free(r->name); for (size_t k = 0; k < r->names.cap; k++) if (r->names.k[k]) free(r->names.v[k]); map_free(&r->names); }
    free(t->r); map_free(&t->at);
}

/* ---- genres ---- */

/* Of a tag with several genres the first one has all the time, as in the library's order by genre. */
static void first_genre(const char *tag, char *out, size_t cap)
{
    out[0] = 0;
    while (*tag && !out[0]) {
        size_t n = strcspn(tag, ";"), k = n;
        const char *s = tag;
        while (k && isspace((unsigned char)*s)) { s++; k--; }
        while (k && isspace((unsigned char)s[k - 1])) k--;
        snprintf(out, cap, "%.*s", (int)k, s);
        tag += n + (tag[n] == ';');
    }
}
int shares_of(const char *const *tags, const double *seconds, int n, share out[SHARES])
{
    tally t = { 0 };
    double all = 0, exact[SHARES], rest = 0;
    int k = 0, whole = 0, kept = 0;
    for (int i = 0; i < n; i++) if (seconds[i] > 0) {
        char name[200], id[600], bare[600];
        int m = 0;
        first_genre(tags[i], name, sizeof name);
        plain_text(name, id, sizeof id);
        for (const char *c = id; *c; c++) if (isalnum((unsigned char)*c) || (*c & 0x80)) bare[m++] = *c;   /* "Hip-Hop", "hip hop" and "HipHop" are one */
        bare[m] = 0;
        tally_add(&t, m ? bare : name, name, seconds[i]);
        all += seconds[i];
    }
    if (t.n) qsort(t.r, (size_t)t.n, sizeof *t.r, by_seconds);
    for (int i = 0; i < t.n; i++) {
        if (i >= SHARES - 1) { rest += t.r[i].seconds; continue; }
        out[k] = (share){ .kind = *t.r[i].id ? SHARE_GENRE : SHARE_UNTAGGED };
        snprintf(out[k].name, sizeof out[k].name, "%s", *t.r[i].id ? t.r[i].name : "No genre");
        exact[k++] = t.r[i].seconds / all * 100;
    }
    if (rest > 0) { out[k] = (share){ .name = "Other", .kind = SHARE_OTHER }; exact[k++] = rest / all * 100; }
    tally_free(&t);
    for (int i = 0; i < k; i++) whole += out[i].percent = (int)exact[i];
    for (; k && whole < 100; whole++) {   /* what rounding down leaves over goes to those that lost most by it */
        int most = 0;
        for (int i = 1; i < k; i++) if (exact[i] - out[i].percent > exact[most] - out[most].percent + 1e-9) most = i;
        out[most].percent++;
    }
    for (int i = 0; i < k; i++) if (out[i].percent) out[kept++] = out[i];
    return kept;
}

/* ---- artists ---- */

void artist_same(const char *name, char *out, size_t cap)
{
    char w[1200], cut[600];
    size_t n = 0;
    snprintf(cut, sizeof cut, "%.590s", name);
    plain_text(cut, w, sizeof w);
    for (char *p = strtok(w, " \t\r\n"); p; p = strtok(NULL, " \t\r\n")) { int k = snprintf(out + n, cap - n, "%s%s", n ? " " : "", p); if (k < 0 || n + (size_t)k >= cap) break; n += (size_t)k; }
    if (!n) out[0] = 0;
}
static bool word_at(const char *s, const char *word) { for (; *word; s++, word++) if (tolower((unsigned char)*s) != *word) return false; return true; }
/* "Song (feat. A) [Live]" to the length of "Song" and "A". A word before it, as in "defeat.", doesn't count. */
static size_t parted(const char *s, char *guests, size_t cap)
{
    static const char *const WORDS[] = { "featuring", "feat.", "feat", "ft.", "ft" };
    guests[0] = 0;
    for (const char *p = s; *p; p++) {
        if (p != s && !isspace((unsigned char)p[-1]) && p[-1] != '(' && p[-1] != '[') continue;
        for (size_t i = 0; i < NEL(WORDS); i++) {
            const char *g = p + strlen(WORDS[i]);
            if (!word_at(p, WORDS[i]) || !isspace((unsigned char)*g)) continue;
            const char *own = p > s ? p - 1 : p;
            char close = *own == '(' ? ')' : *own == '[' ? ']' : 0;
            while (isspace((unsigned char)*g)) g++;
            size_t n = close ? strcspn(g, (char[]){ close, 0 }) : strcspn(g, "([");
            snprintf(guests, cap, "%.*s", (int)n, g);
            return (size_t)(own - s);
        }
    }
    return strlen(s);
}
static int name_add(char out[][300], int n, int cap, const char *name, size_t len)
{
    char is[600], was[600];
    while (len && isspace((unsigned char)*name)) { name++; len--; }
    while (len && isspace((unsigned char)name[len - 1])) len--;
    if (!len || n == cap) return n;
    snprintf(out[n], 300, "%.*s", (int)(len < 299 ? len : 299), name);
    artist_same(out[n], is, sizeof is);
    if (!is[0] || !strcmp(is, "various artists")) return n;
    for (int i = 0; i < n; i++) { artist_same(out[i], was, sizeof was); if (!strcmp(is, was)) return n; }
    return n + 1;
}
static bool is_known(const map *known, const char *name, size_t len)
{
    char one[600], is[600];
    snprintf(one, sizeof one, "%.*s", (int)(len < 590 ? len : 590), name);
    artist_same(one, is, sizeof is);
    return is[0] && map_at((map *)known, is, false);
}
/* How long what parts two names is here: a comma, "/", "&", "and" or "with". 0: nothing does. */
static size_t parts_at(const char *s)
{
    static const char *const WORDS[] = { "&", "and", "with" };
    if (*s == ',' || *s == '/') return 1;
    if (*s != ' ') return 0;
    for (size_t i = 0; i < NEL(WORDS); i++) { size_t n = strlen(WORDS[i]); if (word_at(s + 1, WORDS[i]) && s[1 + n] == ' ') return n + 2; }
    return 0;
}
/* These are in bands' names, too: they part guests only if the library knows each of the names as an artist. */
static int guests_add(char out[][300], int n, int cap, const char *guests, const map *known)
{
    size_t len = strlen(guests), from[17], end[17];
    int parts = 0;
    if (is_known(known, guests, len)) return name_add(out, n, cap, guests, len);
    for (size_t i = 0, start = 0; i <= len && parts < 16;) {
        size_t cut = i < len ? parts_at(guests + i) : 1;
        if (!cut) { i++; continue; }
        size_t a = start, z = i;
        while (a < z && guests[a] == ' ') a++;
        while (z > a && guests[z - 1] == ' ') z--;
        if (z > a) { from[parts] = a; end[parts++] = z; }
        start = i += cut;
    }
    bool all = parts > 1;
    for (int i = 0; all && i < parts; i++) all = is_known(known, guests + from[i], end[i] - from[i]);
    if (!all) return name_add(out, n, cap, guests, len);
    for (int i = 0; i < parts; i++) n = name_add(out, n, cap, guests + from[i], end[i] - from[i]);
    return n;
}
int artists_of(const char *artist, const char *title, const map *known, char out[][300], int cap)
{
    char one[1000], guests[1000];
    int n = 0;
    while (*artist) {   /* several artist tags: the reader puts a semicolon between them */
        size_t len = strcspn(artist, ";");
        snprintf(one, sizeof one, "%.*s", (int)(len < 990 ? len : 990), artist);
        size_t own = parted(one, guests, sizeof guests);
        n = name_add(out, n, cap, one, own);
        n = guests_add(out, n, cap, guests, known);
        artist += len + (artist[len] == ';');
    }
    parted(title, guests, sizeof guests);
    return guests_add(out, n, cap, guests, known);
}

enum { NAMES = 12 };
static void album_key(const char *artist, const char *album, char *out, size_t cap) { char a[600]; artist_same(album, a, sizeof a); snprintf(out, cap, "%s\n%s", artist, a); }
/* The four heard longest. A song counts in full for each of its artists, so these are no shares. */
static void artists_make(insights *o, const listening *l, int from, int end, song *const *all, int nall)
{
    static const char NO_ALBUM[] = "";
    map known = { 0 }, covers = { 0 };
    tally t = { 0 }, albums = { 0 };
    char (*name)[300] = malloc(NAMES * sizeof *name), id[600], key[1300];
    if (!name) abort();
    for (int i = 0; i < nall; i++) { artist_same(all[i]->artist, id, sizeof id); if (id[0]) map_at(&known, id, true); }
    for (int i = 0; i < l->n; i++) {
        const play *p = &l->plays[i];
        int d = day_at(p->start);
        if (p->seconds <= 0 || d < from || d > end) continue;
        int n = artists_of(p->artist, p->title, &known, name, NAMES);
        for (int k = 0; k < n; k++) {
            artist_same(name[k], id, sizeof id);
            tally_add(&t, id, name[k], p->seconds);
            if (!k && p->album[0]) { album_key(id, p->album, key, sizeof key); tally_add(&albums, key, NO_ALBUM, p->seconds); }
        }
    }
    if (t.n) qsort(t.r, (size_t)t.n, sizeof *t.r, by_seconds);
    if (albums.n) qsort(albums.r, (size_t)albums.n, sizeof *albums.r, by_seconds);
    o->nartists = t.n < TOP_ARTISTS ? t.n : TOP_ARTISTS;
    for (int i = 0; o->nartists && i < nall; i++) {
        if (!artists_of(all[i]->artist, "", &known, name, NAMES)) continue;
        artist_same(name[0], id, sizeof id);
        for (int k = 0; k < o->nartists; k++) if (!strcmp(t.r[k].id, id)) { album_key(id, all[i]->album, key, sizeof key); void **v = map_at(&covers, key, true); if (!*v) *v = all[i]; }
    }
    for (int k = 0; k < o->nartists; k++) {
        top_artist *a = &o->artists[k];
        snprintf(a->name, sizeof a->name, "%s", t.r[k].name);
        a->seconds = t.r[k].seconds;
        size_t n = strlen(t.r[k].id);
        for (int i = 0; i < albums.n && !a->picture; i++) {   /* the album played most, where the library has one */
            if (strncmp(albums.r[i].id, t.r[k].id, n) || albums.r[i].id[n] != '\n') continue;
            void **v = map_at(&covers, albums.r[i].id, false);
            if (v) { const song *s = *v; a->picture = strdup(s->path); a->dated = s->changed; }
        }
    }
    free(name); tally_free(&t); tally_free(&albums); map_free(&known); map_free(&covers);
}

/* ---- all of it ---- */

void insights_make(insights *o, const listening *l, song *const *all, int nall, double now, int first_weekday)
{
    memset(o, 0, sizeof *o);
    days_make(o, l, now, first_weekday);
    int today = day_at(now), from = today - SPAN_DAYS + 1, before = from - SPAN_DAYS, some = 0, old = 0;
    map wanted = { 0 };
    const char **tags = malloc((size_t)(l->n + 1) * sizeof *tags);
    double *seconds = malloc((size_t)(l->n + 1) * sizeof *seconds), old_seconds = 0;
    if (!tags || !seconds) abort();
    for (int i = 0; i < l->n; i++) {
        const play *p = &l->plays[i];
        int d = day_at(p->start);
        if (d >= before && d < from) { old++; old_seconds += p->seconds; }
        if (d < from || d > today) continue;
        map_at(&wanted, p->key, true);
        seconds[some++] = p->seconds; o->seconds += p->seconds;
        if (d == today) { o->songs_today++; o->seconds_today += p->seconds; }
    }
    o->songs = some;
    o->songs_before = old ? old : -1; o->seconds_before = old ? old_seconds : -1;
    for (int i = 0; i < l->nchoices; i++) { int d = day_at(l->choices[i].time); if (d >= from && d <= today) { o->ended++; o->heard += !l->choices[i].skipped; } }
    for (int i = 0; some && i < nall; i++) {
        char *key = listening_key(all[i]->path, all[i]->title, all[i]->artist, all[i]->album);
        void **v = map_at(&wanted, key, false);
        if (v && !*v) *v = all[i];
        free(key);
    }
    for (int i = 0, k = 0; i < l->n; i++) {
        int d = day_at(l->plays[i].start);
        if (d < from || d > today) continue;
        const song *s = *map_at(&wanted, l->plays[i].key, false);   /* without a tag it is "No genre", also for a song that has left the library */
        tags[k++] = s ? s->genre : "";
    }
    o->nshares = shares_of(tags, seconds, some, o->shares);
    artists_make(o, l, from, today, all, nall);
    free(tags); free(seconds); map_free(&wanted);
}
void insights_free(insights *i) { for (int k = 0; k < i->nartists; k++) free(i->artists[k].picture); memset(i, 0, sizeof *i); }
int insights_gauge(const insights *i) { return i->ended < ENOUGH_ENDS ? -1 : (int)floor((double)i->heard / i->ended * 100 + 0.5); }
