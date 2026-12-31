/* The listening log: which songs were played on this PC, when and for how long. It stays on this PC, in one file with the same lines as the Mac's (mac/App/ListeningLog.swift):
 * {"key":..,"title":..,"artist":..,"album":..,"start":"2026-12-01T20:15:30Z","seconds":61}. A play that went on after it was saved has several, and the last one counts.
 * And what became of one of ETA's choices: {"choice":"skipped","path":..,"title":..,"artist":..,"album":..,"mood":"calm","time":..,"seconds":3}. A version that doesn't know it passes over it.
 * On one thread, the window's. Portable: tests/test_listening.c. SPDX-License-Identifier: MIT */
#ifndef LISTENING_H
#define LISTENING_H
#include "library.h"

typedef struct { char *key, *title, *artist, *album; double start, seconds; } play;   /* start: since 1970 */
typedef struct { char *path; bool skipped; double time, seconds; } log_choice;   /* seconds: of one that was skipped, how much was heard */
typedef struct {
    play *plays;
    int n, cap;
    log_choice *choices;
    int nchoices, choices_cap;
    map times;          /* of each song, by its key: how often it was played and when last. A list asks for many */
    int changes;        /* of what the cards show, but for the seconds of the song that plays */
    bool paused;
    char *file;
    struct {   /* the song that plays or played last */
        play p;                     /* once it counts, its texts are those of the last of `plays` */
        double at, seen, saved;     /* seen: when it was at `at`; below 0: it doesn't play, and where it goes on is no listening */
        bool there, counts;
    } now;
} listening;

void listening_open(listening *l, const char *file, bool paused);
void listening_close(listening *l);
void listening_hear(listening *l, const song *s, double at, double of, double time);   /* the song that plays and where it is, about once a second. It counts as a play once 30 seconds of it were heard, or half of a shorter one */
void listening_rest(listening *l);               /* none plays */
void listening_pause(listening *l, bool on);     /* stops recording, or goes on with it. What is there stays */
bool listening_clear(listening *l);              /* false: the file couldn't be deleted, and nothing was cleared */
void listening_chose(listening *l, const song *s, const char *mood, bool skipped, double seconds, double time);   /* one of ETA's choices was heard to its end, or skipped */
bool listening_speaks(const listening *l);       /* false: paused or empty, so there are no numbers */
void listening_copy(listening *to, const listening *from);   /* what the cards need of it, for another thread; to listening_close, which writes nothing then */
int  listening_played(const listening *l, const song *s, double *last);   /* how often, and when last; 0 while it is paused. last may be NULL */
char *listening_key(const char *path, const char *title, const char *artist, const char *album);   /* to free. The same for another file with the same tags */
#endif
