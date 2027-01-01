/* Mix without its page and without Windows: the list that ETA makes, the shuffle that needs no add-on, and what the suggestions add-on is asked and answers. As the Mac's ETAList.swift, MixShuffle.swift
 * and SuggestAddon.swift. Portable: tests/test_mix.c. SPDX-License-Identifier: MIT
 *
 * eta-send can't add to its queue, and a new one starts its song from the beginning. So it never gets a song that may still change: an album or a few songs of the listener's own go to it whole, and
 * ETA's choices one at a time (list_batch). Only what comes after those can change (list_open). ETA is asked one question at a time, and each has a number: an answer that is late, or comes twice,
 * changes nothing (list_take). On one thread, the window's. */
#ifndef MIX_H
#define MIX_H
#include "library.h"
#include <stdio.h>

typedef enum { CALM, BALANCED, ENERGETIC, SHUFFLE, MOODS } mood;
extern const char *const MOOD_WORDS[MOODS];   /* as the add-on and the listening log have them */
mood mood_from(const char *word, mood otherwise);

/* What became of one of ETA's choices. */
typedef struct { char *path; bool skipped; double played; } outcome;   /* played: seconds, of one that was skipped */
bool outcome_skips(double at, double of);   /* Next was pressed at this place: false in the last seconds of a song, which was heard to its end */

/* ---- the list: what was played, what plays, then what comes. First what the listener chose, whole and in order, then ETA's own choices. Nobody edits it ---- */

typedef enum { PICKED, FROM_ALBUM, FROM_MIX } source;   /* where the cover in the play bar leads back to. PICKED: dropped, or found by the search */
enum { WHY_GENRE = 1, WHY_TEMPO = 2, WHY_MOOD = 4 };    /* only what the engine says */
typedef struct { song *s; int id; source from; mood by; unsigned why; } mix_row;   /* id: from 1. by: the mood of one FROM_MIX */
typedef struct {
    bool on;              /* still without an answer */
    int number;
    mood by;
    bool fresh;           /* other songs for those that ETA chose before; else more of them */
    bool instead;         /* the library's shuffle, as the engine had no answer */
    char **played;        /* the paths of all songs before the first answer, the oldest first */
    int nplayed, after;   /* after: the id of the last of them */
} question;
typedef struct {
    mix_row *rows;
    int n, cap, ids;
    int now;              /* the id of the song that plays, is on its way, or played last; 0: none */
    int given[200], ngiven;   /* the ids that eta-send has, in its order */
    question q;
    int revision, dice;   /* dice: the engine's. The same question gets the same songs again, also after a crash */
    bool unfinished;      /* a new list was being made when the player ended: the same question is asked again */
    bool (*can)(const song *);   /* can it be played? */
} mixlist;
enum { LIST_FEW = 5, LIST_MOST = 100 };   /* fewer than FEW to come: more are asked for. MOST: so many stay that were played */

void list_free(mixlist *l);
int  list_row(const mixlist *l, int id);        /* -1: gone */
int  list_at(const mixlist *l);                 /* the row of `now`; -1: none */
int  list_following(const mixlist *l);          /* the row that comes next, of those that can be played; -1: none */
bool list_led(const mixlist *l);                /* whether eta-send goes on by itself to the song that comes next here */
void list_plays(mixlist *l, int id);
int  list_choose(mixlist *l, song *const *s, int n, int from, source kind);   /* the listener's own: right after the song that plays, in place of an earlier choice that isn't over. The row to play */
int  list_stands(const mixlist *l, song *const *s, int n);   /* where these songs begin, if they are what the listener chose last and one of them is the song that plays; else -1 */
int  list_batch(const mixlist *l, int row, int rows[200], int *start);   /* what eta-send gets to play this row: with the songs before it, for Previous, and none after it that may still change */
void list_gave(mixlist *l, const int *rows, int n);
int  list_ahead(const mixlist *l);              /* how many of ETA's choices are still to come */
bool list_renews(const mixlist *l);             /* a new list is being made */
bool list_ask(mixlist *l, mood by, bool fresh, bool instead, int dice);   /* makes l->q, unless more are asked for while an answer is on its way. dice 0: as before */
bool list_take(mixlist *l, int number, song *const *s, const unsigned *why, int n);   /* false: another question was asked since, or this one has its answer. n 0: there was none */
bool list_lose(mixlist *l, bool (*gone)(const mix_row *, const void *), const void *arg);   /* ETA's choices that can't be played any more. true: some went */
bool list_save(const mixlist *l, FILE *f);      /* with what a row shows, so that nothing has to be read from a NAS that is off */
bool list_load(mixlist *l, FILE *f);            /* false: damaged, and then it is empty */

/* ---- the shuffle ---- */

/* `n` songs of these by chance, skipped genres and tempos less often. If there are enough, no two in a row share an artist or album, and none comes again before all others. after: NULL, or the song before
 * the first. used: paths. chance: 0 to below 1. Returns how many; out: places in `all`. */
int shuffle_pick(int n, song *const *all, int nall, const song *after, const map *used, const outcome *heard, int nheard, double (*chance)(void *), void *arg, int *out);
double taste_weight(const outcome *heard, int nheard, song *const *all, int nall, const song *s);   /* 0.2 to 1: what the skips say about its genre and tempo */

/* ---- the suggestions add-on ---- */

typedef enum { SUGGEST_OK, SUGGEST_MISSING, SUGGEST_UNSIGNED, SUGGEST_VERSION, SUGGEST_LIBRARY, SUGGEST_NOTHING, SUGGEST_FAILED } suggest_says;
extern const char *const SUGGEST_SAID[];
char *suggest_request(const char *library, const char *seed, mood by, int count, int dice, char *const *played, int nplayed, const outcome *heard, int nheard);   /* to free */
/* The songs of an answer, each once, without the seed and those that were played. code: how the process ended. paths: to free, each and all. */
suggest_says suggest_answer(const char *json, long code, const char *seed, char *const *played, int nplayed, int most, char ***paths, unsigned **why, int *n);
#endif
