/* What Release Dates knows of an album: its row on the screen, and the answer it shows, which the row doesn't own. Apart from tidy.c, so that a test can try it anywhere. SPDX-License-Identifier: MIT */
#ifndef DATES_H
#define DATES_H
#include <stdbool.h>
#include <stdlib.h>
#include <wchar.h>

typedef struct { char *key; char year[8], date[12], by[16], look[80], says[2][16], link[200]; long long at; wchar_t name[160], artist[150], title[150]; bool on, saved; } first_out;   /* year: the one in the tags then. date "": nothing was found. by: whose date it is; says: MusicBrainz' and Discogs'. at: when, in seconds since 1970. artist, title: what was asked for. link: the page at Discogs */
typedef struct { int number; char *folder, *key, *plain; wchar_t year[8], artist[150], title[150], says[400]; float long_; first_out *got; bool untitled, busy, saved, trouble; } dated;   /* says: below its name; long_: in one line */

static inline bool can_save(const dated *a) { return a->got && a->got->date[0] && !a->saved; }
static inline bool can_ask(const dated *a) { return !a->saved; }   /* the date that is in its files stays the one that shows; Undo first */
static inline void answer_drop(void **v, dated *rows, int n)   /* rows: those on the screen, which may still show it until the new list is whole */
{
    for (int i = 0; i < n; i++) if (rows[i].got == *v) rows[i].got = NULL;
    free(*v);
    *v = NULL;
}
#endif
