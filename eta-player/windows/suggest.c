/* Chooses the songs of Mix: asks the suggestions add-on for the mood that is chosen, and shuffles the library without it; and works out the numbers on its cards. As the Mac's Chooser.swift. Both take a while,
 * so each has a thread of its own, which gets copies of all it needs and tells the window what it found (WM_APP_MIX, WM_APP_NUMBERS). SPDX-License-Identifier: MIT */
#define _CRT_RAND_S
#include "app.h"
#include "insights.h"
#include "suggest_run.h"

enum { MANY = 25, LIMIT_MS = 10000, ASK_MS = 20000, HEARD_MOST = 100 };   /* LIMIT_MS: for looking whether the files are there */
mood mix_mood = BALANCED;
wchar_t mix_note[200];   /* why the songs aren't by the mood, or why there are none */
insights mix_numbers;
bool mix_counted;
static outcome learnt[HEARD_MOST];   /* the last ones, the oldest first. The listening log has those of before a restart */
static int nlearnt;

static char *copy(const char *s) { char *t = _strdup(s); if (!t) abort(); return t; }
static void *room(size_t n) { void *p = calloc(1, n ? n : 1); if (!p) abort(); return p; }
static double chance(void *arg) { unsigned r = 0; (void)arg; rand_s(&r); return r / 4294967296.0; }
static int roll(void) { return 1 + (int)(chance(NULL) * 2147483646); }
static song **library_songs(int *n)   /* each held; to songs_free */
{
    int all = 0;
    for (int i = 0; lib && i < lib->s->n; i++) all += lib->s->a[i].n;
    song **s = room((size_t)all * sizeof *s);
    *n = 0;
    for (int i = 0; lib && i < lib->s->n; i++) for (int k = 0; k < lib->s->a[i].n; k++) s[(*n)++] = song_ref(lib->s->a[i].songs[k]);
    return s;
}
static void songs_free(song **s, int n) { for (int i = 0; i < n; i++) song_drop(s[i]); free(s); }

/* ---- is it there? ---- */

/* A file on a drive that has gone may never answer: its thread is left to wait alone, and the last one to leave frees this. */
typedef struct { volatile LONG users, left; HANDLE done; int n; struct { wchar_t path[LONG_PATH]; volatile LONG there; } f[]; } looks;
typedef struct { looks *l; int i; } one_look;
static void leave(looks *l) { if (!InterlockedDecrement(&l->users)) { CloseHandle(l->done); free(l); } }
static DWORD WINAPI look_thread(void *arg)
{
    one_look o = *(one_look *)arg;
    free(arg);
    DWORD a = GetFileAttributesW(o.l->f[o.i].path);
    o.l->f[o.i].there = a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
    if (!InterlockedDecrement(&o.l->left)) SetEvent(o.l->done);
    leave(o.l);
    return 0;
}
static void are_there(song *const *s, int n, ULONGLONG by, bool *there)   /* and can be played */
{
    looks *l = room(sizeof *l + (size_t)n * sizeof *l->f);
    l->users = 1; l->left = n; l->n = n; l->done = CreateEventW(NULL, TRUE, n == 0, NULL);
    for (int i = 0; i < n; i++) {
        one_look *o = room(sizeof *o);
        *o = (one_look){ l, i };
        wide(s[i]->path, l->f[i].path, LONG_PATH);
        InterlockedIncrement(&l->users);
        HANDLE t = CreateThread(NULL, 1 << 16, look_thread, o, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (t) CloseHandle(t); else look_thread(o);
    }
    ULONGLONG now = GetTickCount64();
    WaitForSingleObject(l->done, by > now ? (DWORD)(by - now) : 0);
    for (int i = 0; i < n; i++) there[i] = l->f[i].there && playable(s[i]);
    leave(l);
}

/* ---- looking for songs ---- */

typedef struct {
    int number, dice, nplayed, nheard, nall;
    mood by;
    bool fresh, instead;
    char **played, *seed;
    song *after, **all;          /* after: the song before the first answer */
    outcome *heard;
    suggest_says says;           /* what came of it */
    song *got[MANY]; unsigned why[MANY]; int n;
} job;
static volatile LONG newest;     /* the number of the question that is open */

static void job_free(job *j)
{
    for (int i = 0; i < j->nplayed; i++) free(j->played[i]);
    for (int i = 0; i < j->nheard; i++) free(j->heard[i].path);
    for (int i = 0; i < j->n; i++) song_drop(j->got[i]);
    songs_free(j->all, j->nall); song_drop(j->after);
    free(j->played); free(j->heard); free(j->seed); free(j);
}
static void suggested(job *j)
{
    wchar_t w[LONG_PATH];
    char library[3 * LONG_PATH], *answer = NULL, **paths;
    unsigned *why;
    int n = 0;
    DWORD code = 0;
    char *q = suggest_request(utf8(app_file(L"library.json", w), library, sizeof library), j->seed, j->by, MANY, j->dice, j->played, j->nplayed, j->heard, j->nheard);
    addon_folders where = addon_where("eta-suggest");
    j->says = suggest_ask(&where, NULL, q, strlen(q), ASK_MS, &answer, &code);
    free(q);
    if (j->says != SUGGEST_OK) return;
    j->says = suggest_answer(answer, (long)code, j->seed, j->played, j->nplayed, MANY, &paths, &why, &n);
    free(answer);
    if (j->says != SUGGEST_OK) return;
    map known = { 0 };
    song *s[MANY], *fresh[MANY] = { 0 };
    bool there[MANY];
    for (int i = 0; i < n; i++) map_at(&known, paths[i], true);
    for (int i = 0; i < j->nall; i++) { void **v = map_at(&known, j->all[i]->path, false); if (v) *v = j->all[i]; }
    for (int i = 0; i < n; i++) { song *k = *map_at(&known, paths[i], false); s[i] = song_ref(k ? k : (fresh[i] = song_new(paths[i], 0, &(tags){ 0 }, false))); }   /* not there: its album shows another copy */
    are_there(s, n, GetTickCount64() + LIMIT_MS, there);
    for (int i = 0; i < n; i++) if (fresh[i]) {   /* read only now: a drive that has gone may never answer */
        song_drop(fresh[i]);
        if (there[i]) { song_drop(s[i]); s[i] = read_song(paths[i], changed_at(paths[i])); there[i] = playable(s[i]); }
    }
    for (int i = 0; i < n; i++) { if (there[i]) { j->why[j->n] = why[i]; j->got[j->n++] = s[i]; } else song_drop(s[i]); free(paths[i]); }
    if (!j->n) j->says = SUGGEST_NOTHING;
    free(paths); free(why); map_free(&known);
}
static bool alike(const song *a, const song *b)   /* the same artist or the same album */
{
    char x[600], y[600];
    artist_same(a->artist, x, sizeof x); artist_same(b->artist, y, sizeof y);
    if (x[0] && !strcmp(x, y)) return true;
    artist_same(a->album, x, sizeof x); artist_same(b->album, y, sizeof y);
    return x[0] && !strcmp(x, y);
}
static void shuffled(job *j)
{
    map used = { 0 };
    ULONGLONG by = GetTickCount64() + LIMIT_MS;
    const song *after = j->after;
    int total = j->nall;
    for (int i = 0; i < j->nplayed; i++) map_at(&used, j->played[i], true);
    for (bool gone = true; gone && j->n < MANY && GetTickCount64() < by;) {
        int at[MANY], n = shuffle_pick(MANY - j->n, j->all, j->nall, after, &used, j->heard, j->nheard, chance, NULL, at);
        song *s[MANY];
        bool there[MANY], gap = false;
        for (int i = 0; i < n; i++) s[i] = j->all[at[i]];
        are_there(s, n, by, there);
        gone = false;
        for (int i = 0; i < n; i++) {
            if (!there[i]) { gone = gap = true; continue; }
            if (gap && after && alike(s[i], after)) continue;   /* the song that stood between them can't be played */
            gap = false; after = s[i];
            map_at(&used, s[i]->path, true);
            j->got[j->n++] = song_ref(s[i]);
        }
        for (int i = 0; gone && i < n; i++) if (!there[i]) for (int k = 0; k < j->nall; k++) if (j->all[k] == s[i]) { song_drop(s[i]); j->all[k] = j->all[--j->nall]; break; }
    }
    map_free(&used);
    if (!j->n) j->says = total == 1 ? SUGGEST_NOTHING : SUGGEST_LIBRARY;
}
static DWORD WINAPI look_for_songs(void *arg)
{
    static SRWLOCK one[2] = { SRWLOCK_INIT, SRWLOCK_INIT };   /* Next pressed ten times doesn't start ten of them. The shuffle doesn't wait for a slow add-on */
    job *j = arg;
    SRWLOCK *mine = &one[j->by == SHUFFLE];
    AcquireSRWLockExclusive(mine);
    if (j->number == newest) { if (j->by == SHUFFLE) shuffled(j); else suggested(j); }
    ReleaseSRWLockExclusive(mine);
    if (!PostMessageW(win, WM_APP_MIX, 0, (LPARAM)j)) job_free(j);
    return 0;
}

static void ask_for(bool fresh, bool instead, bool again)
{
    mixlist *l = &mix_list;
    bool first = instead || list_at(l) + 1 >= l->n;   /* an empty list doesn't wait for the engine */
    if (!l->dice) again = true;
    if (!list_ask(l, first ? SHUFFLE : mix_mood, fresh, instead, again ? roll() : 0)) return;
    const question *q = &l->q;
    int at = list_at(l), after = list_row(l, q->after);
    const song *seed = at >= 0 ? l->rows[at].s : last_song ? last_song : l->n ? l->rows[0].s : NULL;
    job *j = room(sizeof *j);
    *j = (job){ .number = q->number, .dice = l->dice, .by = q->by, .fresh = q->fresh, .instead = q->instead, .seed = copy(seed ? seed->path : "") };
    j->played = room((size_t)q->nplayed * sizeof(char *));
    for (int i = 0; i < q->nplayed; i++) j->played[j->nplayed++] = copy(q->played[i]);
    j->heard = room((size_t)nlearnt * sizeof *j->heard);
    for (int i = 0; i < nlearnt; i++) { j->heard[j->nheard] = learnt[i]; j->heard[j->nheard++].path = copy(learnt[i].path); }
    const song *before = after >= 0 ? l->rows[after].s : seed;
    j->after = before ? song_ref((song *)before) : NULL;
    j->all = library_songs(&j->nall);
    InterlockedExchange(&newest, q->number);
    HANDLE t = CreateThread(NULL, 0, look_for_songs, j, 0, NULL);
    if (t) CloseHandle(t); else { j->says = SUGGEST_FAILED; PostMessageW(win, WM_APP_MIX, 0, (LPARAM)j); }
    list_changed();
}
static bool in_library(const song *s)   /* its folder may have been removed since */
{
    for (int i = 0; lib && i < lib->nfolders; i++) if (path_inside(s->path, lib->folders[i])) return true;
    return !lib;
}
static bool left_library(const mix_row *r, const void *arg) { (void)arg; return r->from == FROM_MIX && !in_library(r->s); }
void mix_library_came(void)
{
    if (list_lose(&mix_list, left_library, NULL)) list_changed();
    if (lib && lib->s->n) mix_more();
}
void mix_came(void *arg)
{
    job *j = arg;
    for (int i = 0; i < j->n;) if (in_library(j->got[i])) i++; else { song_drop(j->got[i]); j->n--; memmove(j->got + i, j->got + i + 1, (size_t)(j->n - i) * sizeof *j->got); memmove(j->why + i, j->why + i + 1, (size_t)(j->n - i) * sizeof *j->why); }
    if (!list_take(&mix_list, j->number, j->got, j->why, j->n)) { job_free(j); return; }
    if (j->says != SUGGEST_OK) {
        bool next = j->by != SHUFFLE;
        swprintf(mix_note, N(mix_note), L"%hs%ls", SUGGEST_SAID[j->says], !next ? L"." : j->says == SUGGEST_MISSING ? L". Until it's installed, your library is shuffled." : L". Your library is shuffled instead.");
        if (next) { ask_for(j->fresh, true, false); job_free(j); return; }
    } else if (!j->instead) mix_note[0] = 0;
    list_changed();
    songs_came();
    if (j->says == SUGGEST_OK && j->by != mix_mood && !j->instead) ask_for(true, false, false);   /* the shuffle was only for the start */
    job_free(j);
}

/* ---- what the window asks ---- */

void mix_start(void)
{
    wchar_t w[20];
    char m[20];
    setting_words(L"etaMood", w, N(w));
    mix_mood = mood_from(utf8(w, m, sizeof m), BALANCED);
    for (int i = heard_log.nchoices > HEARD_MOST ? heard_log.nchoices - HEARD_MOST : 0; i < heard_log.nchoices; i++) { const log_choice *c = &heard_log.choices[i]; learnt[nlearnt++] = (outcome){ copy(c->path), c->skipped, c->seconds }; }
}
/* Other songs to come. What plays, and what the listener chose, stays. */
void mix_choose(mood m)
{
    mix_mood = m; mix_note[0] = 0;
    set_setting_words(L"etaMood", F(L"%hs", MOOD_WORDS[m]));
    ask_for(true, false, true);
}
/* A new list by the same mood. Asked again while one is being made, it goes on with that. */
void mix_refresh(void) { if (!list_renews(&mix_list)) ask_for(true, false, true); }
/* Fills the list when few songs are left. Asked twice, it does so once. */
void mix_more(void) { if (mix_list.unfinished || list_ahead(&mix_list) < LIST_FEW) ask_for(mix_list.unfinished, false, false); }
/* One of its own songs was left, or is over. After a skip it chooses anew. */
void mix_left(const song *s, mood by, bool skipped, double played)
{
    if (nlearnt == HEARD_MOST) { free(learnt[0].path); memmove(learnt, learnt + 1, sizeof learnt - sizeof *learnt); nlearnt--; }
    learnt[nlearnt++] = (outcome){ copy(s->path), skipped, skipped ? played : 0 };
    listening_chose(&heard_log, s, MOOD_WORDS[by], skipped, played, unix_s());
    if (skipped) ask_for(true, false, false); else mix_more();
}

/* ---- the numbers on the cards ---- */

typedef struct { listening log; song **all; int nall, first_weekday; double now; insights got; } count_job;
static bool counting;
static DWORD WINAPI count_thread(void *arg)
{
    count_job *j = arg;
    insights_make(&j->got, &j->log, j->all, j->nall, j->now, j->first_weekday);
    listening_close(&j->log); songs_free(j->all, j->nall);
    if (!PostMessageW(win, WM_APP_NUMBERS, 0, (LPARAM)j)) { insights_free(&j->got); free(j); }
    return 0;
}
/* While the page is drawn: counts again when a song was added to the log, the library changed, or a day began. */
void mix_count(void)
{
    static int changes = -1, albums = -1, day = -1;
    double now = unix_s();
    if (!listening_speaks(&heard_log)) { mix_counted = false; changes = -1; return; }
    int n = lib ? lib->s->n : 0, today = day_at(now);
    if (counting || (changes == heard_log.changes && albums == n && day == today)) return;
    changes = heard_log.changes; albums = n; day = today;
    count_job *j = room(sizeof *j);
    DWORD first = 0;
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK | LOCALE_RETURN_NUMBER, (wchar_t *)&first, sizeof first / sizeof(wchar_t));   /* 0: Monday */
    j->first_weekday = (int)(first + 1) % 7; j->now = now;
    listening_copy(&j->log, &heard_log);
    j->all = library_songs(&j->nall);
    HANDLE t = CreateThread(NULL, 0, count_thread, j, 0, NULL);
    if (t) { counting = true; CloseHandle(t); } else { listening_close(&j->log); songs_free(j->all, j->nall); free(j); }
}
void mix_numbers_came(void *arg)
{
    count_job *j = arg;
    counting = false;
    insights_free(&mix_numbers);
    mix_numbers = j->got; mix_counted = listening_speaks(&heard_log);
    free(j);
}
