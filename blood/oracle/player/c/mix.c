/* See mix.h. SPDX-License-Identifier: MIT */
#include "mix.h"
#include "json.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

const char *const MOOD_WORDS[MOODS] = { "calm", "balanced", "energetic", "shuffle" };
mood mood_from(const char *w, mood otherwise) { for (int i = 0; w && i < MOODS; i++) if (!strcmp(w, MOOD_WORDS[i])) return (mood)i; return otherwise; }
bool outcome_skips(double at, double of) { return !(of > 0 && (at >= of - 3 || at > 0.9 * of)); }

static void *room(void *p, size_t n) { if (!(p = realloc(p, n ? n : 1))) abort(); return p; }
static char *copy(const char *s) { char *t = strdup(s); if (!t) abort(); return t; }

/* ---- the list ---- */

static bool theirs(const mix_row *r) { return r->from != FROM_MIX; }   /* the listener's own choice */
static void question_drop(question *q) { for (int i = 0; i < q->nplayed; i++) free(q->played[i]); free(q->played); q->played = NULL; q->nplayed = 0; q->on = false; }
void list_free(mixlist *l)
{
    for (int i = 0; i < l->n; i++) song_drop(l->rows[i].s);
    free(l->rows);
    question_drop(&l->q);
    *l = (mixlist){ .can = l->can };
}
int list_row(const mixlist *l, int id) { for (int i = 0; id && i < l->n; i++) if (l->rows[i].id == id) return i; return -1; }
int list_at(const mixlist *l) { return list_row(l, l->now); }
int list_following(const mixlist *l) { for (int i = list_at(l) + 1; i < l->n; i++) if (l->can(l->rows[i].s)) return i; return -1; }
bool list_led(const mixlist *l)
{
    int f = list_following(l);
    for (int i = 0; f >= 0 && l->now && i + 1 < l->ngiven; i++) if (l->given[i] == l->now) return l->given[i + 1] == l->rows[f].id;
    return false;
}
static void cut(mixlist *l, int from, int to)   /* takes these rows off */
{
    if (from >= to) return;
    for (int i = from; i < to; i++) song_drop(l->rows[i].s);
    memmove(l->rows + from, l->rows + to, (size_t)(l->n - to) * sizeof *l->rows);
    l->n -= to - from;
}
static void put(mixlist *l, int at, song *s, source from, mood by, unsigned why)
{
    if (l->n == l->cap) l->rows = room(l->rows, (size_t)(l->cap = l->cap ? 2 * l->cap : 64) * sizeof *l->rows);
    memmove(l->rows + at + 1, l->rows + at, (size_t)(l->n++ - at) * sizeof *l->rows);
    l->rows[at] = (mix_row){ song_ref(s), ++l->ids, from, by, why };
}
void list_plays(mixlist *l, int id)
{
    int i = list_row(l, id);
    if (id == l->now || i < 0) return;
    l->now = id;
    if (i > LIST_MOST) cut(l, 0, i - LIST_MOST);
}
int list_choose(mixlist *l, song *const *s, int n, int from, source kind)
{
    int at = list_at(l) + 1;
    for (int i = l->n; i-- > at;) if (theirs(&l->rows[i])) cut(l, i, i + 1);
    for (int i = 0; i < n; i++) put(l, at + i, s[i], kind, SHUFFLE, 0);
    return at + from;
}
int list_stands(const mixlist *l, song *const *s, int n)
{
    int at = list_at(l);
    for (int i = at - n + 1 > 0 ? at - n + 1 : 0; at >= 0 && i <= at && i + n <= l->n; i++) {
        int k = 0;
        while (k < n && theirs(&l->rows[i + k]) && !strcmp(l->rows[i + k].s->path, s[k]->path)) k++;
        if (k == n) return i;
    }
    return -1;
}
int list_batch(const mixlist *l, int row, int rows[200], int *start)
{
    int from = row > 50 ? row - 50 : 0, end = row + 1, n = 0;
    if (theirs(&l->rows[row])) while (end < l->n && end < from + 200 && theirs(&l->rows[end])) end++;
    for (int i = from; i < end; i++) if (i == row || l->can(l->rows[i].s)) { if (i == row) *start = n; rows[n++] = i; }
    return n;
}
void list_gave(mixlist *l, const int *rows, int n) { l->ngiven = n; for (int i = 0; i < n; i++) l->given[i] = l->rows[rows[i]].id; }

static bool has(const mixlist *l, int id) { for (int i = 0; i < l->ngiven; i++) if (l->given[i] == id) return true; return false; }
/* The first row that may change: below what plays, what eta-send has and what the listener chose. */
static int list_open(const mixlist *l)
{
    int at = list_at(l), i = l->n - 1;
    while (i > at && !has(l, l->rows[i].id) && !theirs(&l->rows[i])) i--;
    return i + 1;
}
int list_ahead(const mixlist *l) { return l->n - list_open(l); }
bool list_renews(const mixlist *l) { return l->q.on && l->q.fresh; }

bool list_ask(mixlist *l, mood by, bool fresh, bool instead, int dice)
{
    if (!fresh && l->q.on) return false;
    if (dice) l->dice = dice;
    int kept = fresh ? list_open(l) : l->n;
    if (!kept && l->n) kept = 1;   /* nothing was ever played: the engine goes by the song that will be */
    question_drop(&l->q);
    l->unfinished = false;
    l->q = (question){ true, ++l->revision, by, fresh, instead, room(NULL, (size_t)kept * sizeof(char *)), kept, kept ? l->rows[kept - 1].id : 0 };
    for (int i = 0; i < kept; i++) l->q.played[i] = copy(l->rows[i].s->path);
    return true;
}
bool list_take(mixlist *l, int number, song *const *s, const unsigned *why, int n)
{
    if (!l->q.on || l->q.number != number) return false;
    int at = list_at(l), kept = l->n, open = list_open(l);
    if (l->q.fresh) { int after = l->q.by == SHUFFLE ? 0 : list_row(l, l->q.after) + 1; kept = open > after ? open : after; }
    map asked = { 0 }, there = { 0 };   /* there: played while they were looked for, and what is still to come */
    for (int i = 0; i < l->q.nplayed; i++) map_at(&asked, l->q.played[i], true);
    for (int i = 0; i < kept; i++) if (i > at || !map_at(&asked, l->rows[i].s->path, false)) map_at(&there, l->rows[i].s->path, true);
    mood by = l->q.by;
    question_drop(&l->q);
    bool cleared = false;
    for (int i = 0; i < n; i++) {
        if (map_at(&there, s[i]->path, false)) continue;
        map_at(&there, s[i]->path, true);
        if (!cleared) { cut(l, kept, l->n); cleared = true; l->revision++; }
        put(l, l->n, s[i], FROM_MIX, by, why ? why[i] : 0);
    }
    map_free(&asked); map_free(&there);
    return true;
}
bool list_lose(mixlist *l, bool (*gone)(const mix_row *, const void *), const void *arg)
{
    int at = list_at(l), was = l->n;
    if (at >= 0 && !has(l, l->now) && gone(&l->rows[at], arg)) { l->now = at ? l->rows[at - 1].id : 0; cut(l, at, at + 1); }
    for (int i = l->n, open = list_open(l); i-- > open;) if (gone(&l->rows[i], arg)) cut(l, i, i + 1);
    return l->n < was;
}

/* The first line has the version. Then the dice, and a line for each row, its values between tabs, which are in no tag and no path. */
#define FIRST "ETA list 1"
bool list_save(const mixlist *l, FILE *f)
{
    fprintf(f, FIRST "\nD\t%d\t%d\n", l->dice, list_renews(l) || l->unfinished);
    for (int i = 0; i < l->n; i++) {
        const mix_row *r = &l->rows[i];
        const song *s = r->s;
        if (r->id != l->now && !l->can(s)) continue;   /* it would look as if it could be played */
        fprintf(f, "%s\t%d\t%s\t%u\t%s\t%s\t%s\t%s\t%.3f\t%.3f\t%s\t%d\t%d\t%d\n", r->id == l->now ? "N" : "R", r->from, MOOD_WORDS[r->by], r->why, s->path, s->title, s->artist, s->album, s->changed, s->seconds,
                s->f.kind, s->f.rate, s->f.bits, s->f.channels);
    }
    fprintf(f, "end\n");
    return !ferror(f);
}
bool list_load(mixlist *l, FILE *f)
{
    enum { CAP = 32768 };
    char *b = room(NULL, CAP), *v[14];
    bool whole = false, ok = fgets(b, CAP, f) && !strncmp(b, FIRST, strlen(FIRST));
    while (ok && !whole && fgets(b, CAP, f)) {
        int n = 0;
        b[strcspn(b, "\r\n")] = 0;
        for (char *p = b; p && n < 14;) { v[n++] = p; if ((p = strchr(p, '\t'))) *p++ = 0; }
        if (!strcmp(v[0], "end")) whole = true;
        else if (*v[0] == 'D' && n == 3) { l->dice = atoi(v[1]); l->unfinished = atoi(v[2]); }
        else if ((*v[0] == 'R' || *v[0] == 'N') && n == 14) {
            tags t = { .title = v[5], .artist = v[6], .album = v[7], .seconds = strtod(v[9], NULL), .f = { .rate = atoi(v[11]), .bits = atoi(v[12]), .channels = atoi(v[13]) } };
            snprintf(t.f.kind, sizeof t.f.kind, "%.*s", (int)sizeof t.f.kind - 1, v[10]);
            int from = atoi(v[1]);
            song *s = song_new(v[4], strtod(v[8], NULL), &t, false);
            put(l, l->n, s, from == FROM_ALBUM || from == FROM_MIX ? (source)from : PICKED, mood_from(v[2], SHUFFLE), (unsigned)strtoul(v[3], NULL, 10));
            song_drop(s);
            if (*v[0] == 'N') l->now = l->rows[l->n - 1].id;
        } else ok = false;
    }
    free(b);
    if (!whole) list_free(l);
    return whole;
}

/* ---- what the skips say about genres and tempos. Never enough to silence one ---- */

/* Of "Jazz; Fusion" the first, in small letters. */
static void genre_of(const song *s, char *out, size_t cap)
{
    char one[200] = "";
    for (const char *g = s->genre; *g && !one[0]; g += strcspn(g, ";"), g += *g == ';') {
        g += strspn(g, " ");
        int n = (int)strcspn(g, ";");
        while (n && g[n - 1] == ' ') n--;
        snprintf(one, sizeof one, "%.*s", n, g);
    }
    plain_text(one, out, cap);
}
static int band_of(const song *s) { return s->bpm <= 0 ? -1 : s->bpm < 90 ? 0 : s->bpm <= 120 ? 1 : s->bpm <= 150 ? 2 : 3; }   /* those of the library's filter */
static double strength(double played) { return played <= 5 ? 1 : played >= 30 ? 0.1 : 1 - 0.9 * (played - 5) / 25; }   /* skipped at once: 1. After half a minute it says little about the song */

typedef struct { struct { char name[200]; double p; } g[101]; int n; double band[4]; } taste;   /* penalties, 0 to 0.6 */
static double *of_genre(taste *t, const char *name, bool add)
{
    if (!name[0]) return NULL;
    for (int i = 0; i < t->n; i++) if (!strcmp(t->g[i].name, name)) return &t->g[i].p;
    if (!add || t->n == (int)NEL(t->g)) return NULL;
    strcpy(t->g[t->n].name, name); t->g[t->n].p = 0;
    return &t->g[t->n++].p;
}
static void taste_make(taste *t, const outcome *heard, int n, song *const *all, int nall)
{
    memset(t, 0, sizeof *t);
    map told = { 0 };
    for (int i = 0; i < n; i++) map_at(&told, heard[i].path, true);
    for (int i = 0; n && i < nall; i++) { void **v = map_at(&told, all[i]->path, false); if (v) *v = all[i]; }
    double row = 0;
    for (int i = 0; i < n; i++) {
        const song *s = *map_at(&told, heard[i].path, false);
        char name[200] = "";
        if (s) genre_of(s, name, sizeof name);
        int band = s ? band_of(s) : -1;
        double *g = of_genre(t, name, heard[i].skipped);
        if (heard[i].skipped) {
            double more = 0.25 * strength(heard[i].played) * fmin(2, 1 + 0.5 * row);
            row++;
            if (g) *g = fmin(0.6, *g + more);
            if (band >= 0) t->band[band] = fmin(0.6, t->band[band] + more);
        } else {
            row = 0;
            if (g) *g /= 2;
            if (band >= 0) t->band[band] /= 2;
        }
    }
    map_free(&told);
}
static double weight(taste *t, const song *s, int nheard)
{
    if (!nheard) return 1;
    char name[200];
    genre_of(s, name, sizeof name);
    double *g = of_genre(t, name, false);
    int band = band_of(s);
    return fmax(0.2, (1 - (g ? *g : 0)) * (1 - (band >= 0 ? t->band[band] : 0)));
}
double taste_weight(const outcome *heard, int nheard, song *const *all, int nall, const song *s)
{
    taste *t = room(NULL, sizeof *t);
    taste_make(t, heard, nheard, all, nall);
    double w = weight(t, s, nheard);
    free(t);
    return w;
}

/* ---- the shuffle ---- */

static int number(map *names, const char *s)   /* numbers are compared faster; 0: no name, which is never the same as another */
{
    char w[1200], cut_[600];
    if (!*s) return 0;
    snprintf(cut_, sizeof cut_, "%.590s", s);
    plain_text(cut_, w, sizeof w);
    void **v = map_at(names, w, true);
    if (!*v) *v = (void *)(uintptr_t)names->n;
    return (int)(uintptr_t)*v;
}
int shuffle_pick(int n, song *const *all, int nall, const song *after, const map *used, const outcome *heard, int nheard, double (*chance)(void *), void *arg, int *out)
{
    struct { int artist, album, times; double weight; } *a = room(NULL, (size_t)nall * sizeof *a);   /* times: how often each was heard */
    taste *t = room(NULL, sizeof *t);
    map names = { 0 };
    int last = -1, by = after ? number(&names, after->artist) : 0, on = after ? number(&names, after->album) : 0, got = 0;
    taste_make(t, heard, nheard, all, nall);
    for (int i = 0; i < nall; i++) {
        a[i].artist = number(&names, all[i]->artist); a[i].album = number(&names, all[i]->album);
        a[i].weight = weight(t, all[i], nheard); a[i].times = map_at((map *)used, all[i]->path, false) != NULL;
        if (last < 0 && after && !strcmp(all[i]->path, after->path)) { last = i; a[i].times = 1; }
    }
    while (got < n) {
        int found = -1;
        for (int loose = 0; found < 0 && loose < 3; loose++) {   /* if there is no other: 1: the same album, 2: also the same artist */
            #define FITS(i) ((i) != last && (loose > 0 || !on || a[i].album != on) && (loose > 1 || !by || a[i].artist != by))
            int least = -1;
            double sum = 0;
            for (int i = 0; i < nall; i++) if ((least < 0 || a[i].times <= least) && FITS(i)) { if (a[i].times != least) { least = a[i].times; sum = 0; } sum += a[i].weight; }
            if (sum <= 0) continue;
            double at = chance(arg) * sum;
            for (int i = 0; i < nall; i++) if (a[i].times == least && FITS(i)) { found = i; if ((at -= a[i].weight) < 0) break; }
            #undef FITS
        }
        if (found < 0) break;
        out[got++] = found; a[found].times++;
        last = found; by = a[found].artist; on = a[found].album;
    }
    map_free(&names); free(t); free(a);
    return got;
}

/* ---- the suggestions add-on ---- */

const char *const SUGGEST_SAID[] = { "", "Mix needs ETA's add-on to pick songs that go together", "The suggestions add-on isn't signed by ETA", "The suggestions add-on needs an update",
                                     "Your library has no music that can be played now", "No suggestions for this song", "No suggestions right now" };

typedef struct { char *b; size_t n, cap; } said;
static void say(said *t, const char *s)
{
    size_t n = strlen(s);
    if (t->n + n >= t->cap) t->b = room(t->b, t->cap = 2 * (t->n + n) + 1000);
    memcpy(t->b + t->n, s, n + 1); t->n += n;
}
static void say_text(said *t, const char *s) { char *q = jquote(s); say(t, q); free(q); }
char *suggest_request(const char *library, const char *seed, mood by, int count, int dice, char *const *played, int nplayed, const outcome *heard, int nheard)
{
    said t = { 0 };
    char w[200];
    say(&t, "{\"version\":1,\"library\":"); say_text(&t, library); say(&t, ",\"seed\":"); say_text(&t, seed);
    snprintf(w, sizeof w, ",\"mood\":\"%s\",\"count\":%d,\"seed_rng\":%d,\"played\":[", MOOD_WORDS[by], count, dice); say(&t, w);
    for (int i = 0; i < nplayed; i++) { if (i) say(&t, ","); say_text(&t, played[i]); }
    say(&t, "],\"feedback\":[");
    for (int i = 0; i < nheard; i++) {
        say(&t, i ? ",{\"path\":" : "{\"path\":"); say_text(&t, heard[i].path);
        snprintf(w, sizeof w, ",\"event\":\"skip\",\"played_s\":%.3f}", isfinite(heard[i].played) && heard[i].played > 0 ? heard[i].played : 0);
        say(&t, heard[i].skipped ? w : ",\"event\":\"listen\"}");
    }
    say(&t, "]}");
    return t.b;
}
static bool whole_path(const char *p) { return *p == '/' || (isalpha((unsigned char)*p) && p[1] == ':' && p[2] == '\\') || (p[0] == '\\' && p[1] == '\\'); }
suggest_says suggest_answer(const char *json, long code, const char *seed, char *const *played, int nplayed, int most, char ***paths, unsigned **why, int *n)
{
    static const char *const WHY[] = { "\"same_genre\"", "\"near_tempo\"", "\"mood_tempo\"" };
    *paths = NULL; *why = NULL; *n = 0;
    if (code) return code == 3 ? SUGGEST_LIBRARY : code == 4 ? SUGGEST_NOTHING : SUGGEST_FAILED;
    json += strspn(json, " \r\n\t");
    size_t len = strlen(json);
    while (len && isspace((unsigned char)json[len - 1])) len--;
    if (len < 2 || *json != '{' || json[len - 1] != '}') return SUGGEST_FAILED;
    if (jnum(json, "version") != 1) return SUGGEST_VERSION;
    const char *p = jfind(json, "songs");
    if (!p || *p != '[') return SUGGEST_FAILED;
    const char *end = jend(p);
    if (end[-1] != ']' || end - p < 2) return SUGGEST_FAILED;   /* cut off */
    size_t cap = (size_t)(end - p) + 1;
    char *o = room(NULL, cap), *path;
    map not = { 0 };
    map_at(&not, seed, true);
    for (int i = 0; i < nplayed; i++) map_at(&not, played[i], true);
    *paths = room(NULL, (size_t)most * sizeof **paths); *why = room(NULL, (size_t)most * sizeof **why);
    while (*n < most && jnext(&p, end, o, cap)) {
        if (!(path = jtext(o, "path"))) continue;
        if (!whole_path(path) || map_at(&not, path, false)) { free(path); continue; }
        map_at(&not, path, true);
        const char *w = jfind(o, "why");
        unsigned is = 0;
        if (w && *w == '[') for (int i = 0; i < (int)NEL(WHY); i++) { const char *there = strstr(w, WHY[i]); if (there && there < jend(w)) is |= 1u << i; }
        (*paths)[*n] = path; (*why)[(*n)++] = is;
    }
    free(o); map_free(&not);
    if (*n) return SUGGEST_OK;
    free(*paths); free(*why); *paths = NULL; *why = NULL;
    return SUGGEST_NOTHING;
}
