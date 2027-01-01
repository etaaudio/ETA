/* See listening.h. SPDX-License-Identifier: MIT */
#include "listening.h"
#include "json.h"
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include "util.h"
static FILE *file_open(const char *path, const wchar_t *mode) { wchar_t w[LONG_PATH]; return _wfopen(wide(path, w, LONG_PATH), mode); }
static bool file_gone(const char *path) { wchar_t w[LONG_PATH]; return DeleteFileW(wide(path, w, LONG_PATH)) || GetLastError() == ERROR_FILE_NOT_FOUND || GetLastError() == ERROR_PATH_NOT_FOUND; }
static struct tm day_of(double t) { time_t s = (time_t)t; struct tm d = { 0 }; localtime_s(&d, &s); return d; }
static struct tm utc_of(double t) { time_t s = (time_t)t; struct tm d = { 0 }; gmtime_s(&d, &s); return d; }
#define timegm _mkgmtime
#define APPEND L"ab"
#define READ L"rb"
#else
#include <fcntl.h>
#include <unistd.h>
#include <wchar.h>
#include <wctype.h>
static FILE *file_open(const char *path, const char *mode) { int f = open(path, *mode == 'a' ? O_WRONLY | O_APPEND | O_CREAT : O_RDONLY, 0600); return f < 0 ? NULL : fdopen(f, mode); }
static bool file_gone(const char *path) { return !unlink(path) || errno == ENOENT; }
static struct tm day_of(double t) { time_t s = (time_t)t; struct tm d; localtime_r(&s, &d); return d; }
static struct tm utc_of(double t) { time_t s = (time_t)t; struct tm d; gmtime_r(&s, &d); return d; }
#define APPEND "ab"
#define READ "rb"
#endif

static char *copy(const char *s) { char *t = strdup(s); if (!t) abort(); return t; }

/* In small letters, accents and all: the Mac's keys. */
static char *small_letters(char *s)
{
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = malloc((size_t)(n + 1) * sizeof *w);
    if (!w) abort();
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    CharLowerBuffW(w, (DWORD)n);
    int m = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    if (!(s = realloc(s, (size_t)m + 1))) abort();
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, m, NULL, NULL);
#else
    size_t n = mbstowcs(NULL, s, 0);
    if (n == (size_t)-1) return s;
    wchar_t *w = malloc((n + 1) * sizeof *w);
    if (!w) abort();
    mbstowcs(w, s, n + 1);
    for (size_t i = 0; i < n; i++) w[i] = (wchar_t)towlower((wint_t)w[i]);
    size_t m = wcstombs(NULL, w, 0);
    if (!(s = realloc(s, m + 1))) abort();
    wcstombs(s, w, m + 1);
#endif
    free(w);
    return s;
}
char *listening_key(const char *path, const char *title, const char *artist, const char *album)
{
    if (!*artist && !*album) return copy(path);   /* "Track 01" may be any album's */
    size_t n = strlen(title) + strlen(artist) + strlen(album) + 3;
    char *k = malloc(n);
    if (!k) abort();
    snprintf(k, n, "%s\x1f%s\x1f%s", artist, album, title);
    return small_letters(k);
}

static void drop(play *p) { free(p->key); free(p->title); free(p->artist); free(p->album); memset(p, 0, sizeof *p); }
static void drop_choice(log_choice *c) { free(c->path); }
typedef struct { int plays; double last; } times;
static void count(listening *l, const play *p)
{
    times **t = (times **)map_at(&l->times, p->key, true);
    if (!*t && !(*t = calloc(1, sizeof **t))) abort();
    (*t)->plays++; (*t)->last = p->start;
}
static void add_choice(listening *l, log_choice c)   /* takes it over */
{
    if (l->nchoices == l->choices_cap && !(l->choices = realloc(l->choices, (size_t)(l->choices_cap = l->choices_cap ? 2 * l->choices_cap : 64) * sizeof *l->choices))) abort();
    l->choices[l->nchoices++] = c;
}
static void add(listening *l, play p)   /* takes it over */
{
    count(l, &p);
    if (l->n == l->cap && !(l->plays = realloc(l->plays, (size_t)(l->cap = l->cap ? 2 * l->cap : 256) * sizeof *l->plays))) abort();
    l->plays[l->n++] = p;
}
static void forget_all(listening *l)
{
    for (int i = 0; i < l->n; i++) drop(&l->plays[i]);
    for (int i = 0; i < l->nchoices; i++) drop_choice(&l->choices[i]);
    for (size_t i = 0; i < l->times.cap; i++) if (l->times.k[i]) free(l->times.v[i]);
    map_free(&l->times);
    l->n = l->nchoices = 0;
}
static void forget_now(listening *l) { if (l->now.there && !l->now.counts) drop(&l->now.p); memset(&l->now, 0, sizeof l->now); }

static void put_time(FILE *f, double t)
{
    struct tm d = utc_of(t);
    char when[40];
    strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%SZ", &d);
    fprintf(f, "\"%s\"", when);
}
/* Adds a line. Its end comes first: a line that was cut off spoils no other. */
static void save(listening *l)
{
    if (!l->now.there || !l->now.counts || l->now.p.seconds == l->now.saved) return;
    FILE *f = file_open(l->file, APPEND);
    if (!f) return;
    const play *p = &l->now.p;
    fputs("\n{\"key\":", f); jput(f, p->key); fputs(",\"title\":", f); jput(f, p->title); fputs(",\"artist\":", f); jput(f, p->artist); fputs(",\"album\":", f); jput(f, p->album);
    fputs(",\"start\":", f); put_time(f, p->start);
    fprintf(f, ",\"seconds\":%.6g}", p->seconds);
    bool ok = !ferror(f);
    if (!fclose(f) && ok) l->now.saved = p->seconds;
}

static bool time_of(const char *s, double *t)
{
    struct tm d = { 0 };
    char z;
    if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d%c", &d.tm_year, &d.tm_mon, &d.tm_mday, &d.tm_hour, &d.tm_min, &d.tm_sec, &z) != 7 || z != 'Z') return false;
    d.tm_year -= 1900; d.tm_mon--;
    *t = (double)timegm(&d);
    return *t >= 0;
}
static void read_line(listening *l, const char *j)
{
    if (jfind(j, "choice")) {
        char *what = jtext(j, "choice"), *when = jtext(j, "time");
        log_choice c = { jtext(j, "path"), what && !strcmp(what, "skipped"), 0, jnum_or(j, "seconds", 0) };
        if (j[strlen(j) - 1] == '}' && c.path && time_of(when, &c.time) && what && (c.skipped || !strcmp(what, "heard"))) add_choice(l, c); else drop_choice(&c);
        free(what); free(when);
        return;
    }
    char *start = jtext(j, "start");
    play p = { jtext(j, "key"), jtext(j, "title"), jtext(j, "artist"), jtext(j, "album"), 0, jnum(j, "seconds") };
    bool ok = j[strlen(j) - 1] == '}' && time_of(start, &p.start) && p.key && p.title && p.artist && p.album && isfinite(p.seconds);
    free(start);
    play *last = l->n ? &l->plays[l->n - 1] : NULL;
    if (ok && last && last->start == p.start && !strcmp(last->key, p.key)) { drop(last); *last = p; }
    else if (ok) add(l, p);
    else drop(&p);
}
/* ponytail: all plays are read at the start and stay in memory, about 250 bytes each. Add up old years if that gets slow */
void listening_open(listening *l, const char *file, bool paused)
{
    memset(l, 0, sizeof *l);
    l->file = copy(file); l->paused = paused;
    FILE *f = file_open(file, READ);
    long size;
    char *all = NULL;
    if (f && !fseek(f, 0, SEEK_END) && (size = ftell(f)) > 0 && (all = malloc((size_t)size + 1))) {
        rewind(f);
        all[fread(all, 1, (size_t)size, f)] = 0;
        for (char *p = all, *next; p; p = next) {
            if ((next = strchr(p, '\n'))) *next++ = 0;
            p[strcspn(p, "\r")] = 0;
            if (*p) read_line(l, p);
        }
    }
    free(all);
    if (f) fclose(f);
    if (l->n) {   /* the player goes on with its last song after a restart, and that is no new play */
        l->now.p = l->plays[l->n - 1];
        l->now.at = INFINITY; l->now.seen = -1; l->now.saved = l->now.p.seconds;
        l->now.there = l->now.counts = true;
    }
}
void listening_close(listening *l)
{
    listening_rest(l);
    forget_now(l);
    forget_all(l);
    free(l->plays); free(l->choices); free(l->file);
    memset(l, 0, sizeof *l);
}

/* Not another song, one that began again, or one left on another day. */
static bool goes_on(const listening *l, const char *key, double at, double time)
{
    if (!l->now.there || strcmp(l->now.p.key, key) || (at < 3 && l->now.at >= 3)) return false;
    if (l->now.seen >= 0) return true;
    struct tm a = day_of(l->now.p.start), b = day_of(time);
    return a.tm_yday == b.tm_yday && a.tm_year == b.tm_year;
}
void listening_hear(listening *l, const song *s, double at, double of, double time)
{
    if (l->paused) return;
    char *key = listening_key(s->path, s->title, s->artist, s->album);
    if (goes_on(l, key, at, time)) {
        double step = at - l->now.at;
        if (l->now.seen >= 0 && step > 0 && step < time - l->now.seen + 2) l->now.p.seconds += step;   /* more is a jump in the song */
        free(key);
    } else {
        save(l);
        forget_now(l);
        l->now.p = (play){ key, copy(s->title), copy(s->artist), copy(s->album), floor(time), 0 };
        l->now.there = true;
    }
    l->now.at = at; l->now.seen = time;
    if (l->now.counts) l->plays[l->n - 1].seconds = l->now.p.seconds;
    else if (l->now.p.seconds >= (of > 0 ? fmin(30, of / 2) : 30)) { add(l, l->now.p); l->now.counts = true; save(l); l->changes++; }
}
void listening_chose(listening *l, const song *s, const char *mood, bool skipped, double seconds, double time)
{
    if (l->paused) return;
    add_choice(l, (log_choice){ copy(s->path), skipped, floor(time), skipped ? seconds : 0 });
    l->changes++;
    FILE *f = file_open(l->file, APPEND);
    if (!f) return;
    fprintf(f, "\n{\"choice\":\"%s\",\"path\":", skipped ? "skipped" : "heard"); jput(f, s->path);
    fputs(",\"title\":", f); jput(f, s->title); fputs(",\"artist\":", f); jput(f, s->artist); fputs(",\"album\":", f); jput(f, s->album);
    fprintf(f, ",\"mood\":\"%s\",\"time\":", mood); put_time(f, time);
    if (skipped) fprintf(f, ",\"seconds\":%.6g", seconds);
    fputs("}", f);
    fclose(f);
}
bool listening_speaks(const listening *l) { return !l->paused && (l->n || l->nchoices); }
void listening_copy(listening *to, const listening *from)
{
    memset(to, 0, sizeof *to);
    for (int i = 0; i < from->n; i++) { const play *p = &from->plays[i]; add(to, (play){ copy(p->key), copy(p->title), copy(p->artist), copy(p->album), p->start, p->seconds }); }
    for (int i = 0; i < from->nchoices; i++) { log_choice c = from->choices[i]; c.path = copy(c.path); add_choice(to, c); }
}
void listening_rest(listening *l) { save(l); l->now.seen = -1; }
void listening_pause(listening *l, bool on) { listening_rest(l); l->paused = on; }
bool listening_clear(listening *l)
{
    if (!file_gone(l->file)) return false;
    forget_now(l);
    forget_all(l);
    l->changes++;
    return true;
}
int listening_played(const listening *l, const song *s, double *last)
{
    if (l->paused || !l->n) return 0;
    char *key = listening_key(s->path, s->title, s->artist, s->album);
    times **t = (times **)map_at((map *)&l->times, key, false);
    free(key);
    if (!t) return 0;
    if (last) *last = (*t)->last;
    return (*t)->plays;
}
