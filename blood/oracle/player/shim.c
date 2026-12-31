/* 2.8.1's own C behind plain functions, for the tests to call with the same inputs as the Blood code. SPDX-License-Identifier: MIT */
#include "listening.h"
#include <locale.h>
#include <time.h>
#include <unistd.h>
#include "insights.h"
#include "mix.h"
#include <stdarg.h>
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

/* ---- the list. Song i has the path "/i"; every seventh can't be played ---- */

static mixlist list;
static song *songs[64];
static bool can(const song *s) { return atoi(s->path + 1) % 7 != 6; }
static song *a_song(uint32_t i)
{
    char p[20];
    snprintf(p, sizeof p, "/%u", i);
    if (!songs[i]) songs[i] = song_new(p, 5, &(tags){ .title = p, .seconds = 200, .f = { "FLAC", 44100, 16, 2 } }, false);
    return songs[i];
}
static song **these(const uint32_t *i, size_t n)
{
    static song *s[64];
    for (size_t k = 0; k < n; k++) s[k] = a_song(i[k]);
    return s;
}
void c_list_new(int32_t dice) { list_free(&list); list = (mixlist){ .can = can, .dice = dice }; }
void c_list_plays(uint32_t id) { list_plays(&list, (int)id); }
int32_t c_list_choose(const uint32_t *i, size_t n, uint32_t from, uint32_t album) { return list_choose(&list, these(i, n), (int)n, (int)from, album ? FROM_ALBUM : PICKED); }
int32_t c_list_stands(const uint32_t *i, size_t n) { return list_stands(&list, these(i, n), (int)n); }
bool c_list_ask(uint32_t by, bool fresh, bool instead, int32_t dice) { return list_ask(&list, (mood)by, fresh, instead, dice); }
bool c_list_take(uint32_t number, const uint32_t *i, size_t n, const uint32_t *why, size_t nwhy) { (void)nwhy; return list_take(&list, (int)number, these(i, n), why, (int)n); }
static bool in_three(const mix_row *r, const void *k) { return atoi(r->s->path + 1) % 3 == *(const int *)k; }
void c_list_lose(int32_t k) { list_lose(&list, in_three, &k); }
/* The rows of the batch, and which one starts. give: eta-send has them now. */
int32_t c_list_batch(uint32_t row, bool give, char *b, size_t cap)
{
    text t = { b, cap, 0 };
    int rows[200], start = -1, n = list_batch(&list, (int)row, rows, &start);
    say(&t, "%d", start);
    for (int i = 0; i < n; i++) say(&t, " %d", list.rows[rows[i]].id);
    if (give) list_gave(&list, rows, n);
    return t.n;
}
int32_t c_list_state(char *b, size_t cap)
{
    text t = { b, cap, 0 };
    say(&t, "now %d following %d led %d ahead %d renews %d dice %d", list.now, list_following(&list), list_led(&list), list_ahead(&list), list_renews(&list), list.dice);
    for (int i = 0; i < list.n; i++) say(&t, "\n%d %s %d %d %u", list.rows[i].id, list.rows[i].s->path, list.rows[i].from, list.rows[i].from == FROM_MIX ? (int)list.rows[i].by : -1, list.rows[i].why);
    if (list.q.on) {
        say(&t, "\nasks %d %d %d %d after %d:", list.q.number, list.q.by, list.q.fresh, list.q.instead, list.q.after);
        for (int i = 0; i < list.q.nplayed; i++) say(&t, " %s", list.q.played[i]);
    }
    return t.n;
}

/* ---- the shuffle ---- */

static double next_chance(void *at) { const double **p = at; return *(*p)++; }
/* Songs as columns: a text with a line for each, "artist\talbum\tgenre\tbpm", and "\ttitle" if that isn't its path. Song i has the path "/i". */
static song *made_song(uint32_t i, const char *line)
{
    char p[20], w[3][200] = { "", "", "" }, name[200], *e;
    snprintf(p, sizeof p, "/%u", i);
    for (int k = 0; k < 3; k++) { size_t n = strcspn(line, "\t"); snprintf(w[k], sizeof w[k], "%.*s", (int)n, line); line += n + 1; }
    double bpm = strtod(line, &e);
    if (*e == '\t') snprintf(name, sizeof name, "%.*s", (int)strcspn(e + 1, "\n"), e + 1); else snprintf(name, sizeof name, "%s", p);
    return song_new(p, 5, &(tags){ .title = name, .artist = w[0], .album = w[1], .genre = w[2], .bpm = bpm, .seconds = 200, .f = { "FLAC", 44100, 16, 2 } }, false);
}
static song *lib[2000];
static uint32_t nlib;
void c_songs(const char *lines, size_t n)
{
    (void)n;
    for (uint32_t i = 0; i < nlib; i++) song_drop(lib[i]);
    for (nlib = 0; *lines && nlib < 2000; lines += strcspn(lines, "\n") + 1) { lib[nlib] = made_song(nlib, lines); nlib++; }
}
/* heard: the song of each outcome, and its seconds, below 0: heard to its end. Their weights with that, then the shuffle. after: -1 none. */
int32_t c_pick(uint32_t n, int32_t after, const uint32_t *used, size_t nused, const uint32_t *heard, size_t nheard, const double *played, size_t nplayed,
               const double *chances, size_t nchances, double *weights, size_t nweights, uint32_t *out, size_t nout)
{
    (void)nchances; (void)nplayed;
    outcome o[200];
    char p[200][20];
    if (nheard > 200 || nweights < nlib || nout < n) return -1;
    for (size_t i = 0; i < nheard; i++) { snprintf(p[i], 20, "/%u", heard[i]); o[i] = (outcome){ p[i], played[i] >= 0, played[i] }; }
    for (uint32_t i = 0; i < nlib; i++) weights[i] = taste_weight(o, (int)nheard, lib, (int)nlib, lib[i]);
    map there = { 0 };
    for (size_t i = 0; i < nused; i++) { char u[20]; snprintf(u, 20, "/%u", used[i]); map_at(&there, u, true); }
    int got[200], k = shuffle_pick((int)n, lib, (int)nlib, after < 0 ? NULL : lib[after], &there, o, (int)nheard, next_chance, &chances, got);
    for (int i = 0; i < k; i++) out[i] = (uint32_t)got[i];
    map_free(&there);
    return k;
}
bool c_skips(double at, double of) { return outcome_skips(at, of); }

/* What an answer gives, "path why" a line, or "!" and what is said. */
int32_t c_answer(const char *json, size_t n, int32_t code, char *b, size_t cap)
{
    (void)n;
    text t = { b, cap, 0 };
    char *played[] = { "/m/0.flac", "/m/2.flac" }, **paths;
    unsigned *why;
    int k;
    suggest_says s = suggest_answer(json, code, "/m/1.flac", played, 2, 5, &paths, &why, &k);
    if (s != SUGGEST_OK) say(&t, "!%s", SUGGEST_SAID[s]);
    for (int i = 0; i < k; i++) { say(&t, "%s %u\n", paths[i], why[i]); free(paths[i]); }
    if (s == SUGGEST_OK) { free(paths); free(why); }
    return t.n;
}

/* ---- the listening log ---- */

static listening logs;
static char log_file[300];
static song *log_song(const char *s)   /* path, title, artist, album, a line each */
{
    char w[4][300];
    for (int i = 0; i < 4; i++) { size_t n = strcspn(s, "\n"); snprintf(w[i], 300, "%.*s", (int)n, s); s += n + 1; }
    return song_new(w[0], 5, &(tags){ .title = w[1], .artist = w[2], .album = w[3], .seconds = 200, .f = { "FLAC", 44100, 16, 2 } }, false);
}
/* With this in its file, in this time zone. Where the file is only one at a time. */
void c_log_open(const char *has, size_t n, const char *zone, size_t nz, bool paused)
{
    (void)nz;
    setlocale(LC_CTYPE, "C.UTF-8");
    setenv("TZ", zone, 1); tzset();
    const char *dir = getenv("TMPDIR");
    snprintf(log_file, sizeof log_file, "%s/eta-log-XXXXXX", dir ? dir : "/tmp");
    int fd = mkstemp(log_file);
    if (fd < 0 || write(fd, has, n) != (ssize_t)n) abort();
    close(fd);
    listening_open(&logs, log_file, paused);
}
void c_log_close(void) { listening_close(&logs); unlink(log_file); }
void c_log_hear(const char *s, size_t n, double at, double of, double time) { (void)n; song *x = log_song(s); listening_hear(&logs, x, at, of, time); song_drop(x); }
void c_log_rest(void) { if (!logs.paused) listening_rest(&logs); }
void c_log_pause(bool on) { listening_pause(&logs, on); }
bool c_log_clear(void) { return listening_clear(&logs); }
void c_log_chose(const char *s, size_t n, bool skipped, double seconds, double time) { (void)n; song *x = log_song(s); listening_chose(&logs, x, "calm", skipped, seconds, time); song_drop(x); }
int32_t c_log_state(char *b, size_t cap)
{
    text t = { b, cap, 0 };
    say(&t, "%d %d\n", listening_speaks(&logs), logs.changes);
    for (int i = 0; i < logs.n; i++) { play *p = &logs.plays[i]; say(&t, "%s|%s|%s|%s|%.0f|%.2f\n", p->key, p->title, p->artist, p->album, p->start, p->seconds); }
    for (int i = 0; i < logs.nchoices; i++) { log_choice *c = &logs.choices[i]; say(&t, "%s %d %.0f %.2f\n", c->path, c->skipped, c->time, c->seconds); }
    return t.n;
}
int32_t c_log_played(const char *s, size_t n, char *b, size_t cap)
{
    (void)n;
    song *x = log_song(s);
    double last = 0;
    int k = listening_played(&logs, x, &last);
    text t = { b, cap, 0 };
    say(&t, "%d %.0f", k, last);
    song_drop(x);
    return t.n;
}
int32_t c_log_file(char *b, size_t cap)
{
    FILE *f = fopen(log_file, "rb");
    if (!f) return 0;
    size_t n = fread(b, 1, cap, f);
    fclose(f);
    return (int32_t)n;
}

/* ---- the numbers of Mix: of the open log, and the songs of c_songs ---- */

int32_t c_insights(double now, int32_t first_weekday, char *b, size_t cap)
{
    static insights i;
    insights_make(&i, &logs, lib, (int)nlib, now, first_weekday);
    text t = { b, cap, 0 };
    say(&t, "row %d %d gauge %d\n", i.streak, i.longest, insights_gauge(&i));
    for (int w = 0; w < WEEKS; w++) { for (int k = 0; k < i.weeks[w].n; k++) say(&t, "%d", i.weeks[w].played[k]); say(&t, " "); }
    say(&t, "\n%d %.3f, %d %.3f, %d %.3f, %d %d\n", i.songs, i.seconds, i.songs_before, i.seconds_before, i.songs_today, i.seconds_today, i.heard, i.ended);
    for (int k = 0; k < i.nshares; k++) say(&t, "%s %d %d\n", i.shares[k].name, i.shares[k].percent, i.shares[k].kind);
    for (int k = 0; k < i.nartists; k++) say(&t, "%s %.3f %s\n", i.artists[k].name, i.artists[k].seconds, i.artists[k].picture ? i.artists[k].picture : "-");
    insights_free(&i);
    return t.n;
}
