/* The listener's own numbers for the cards of Mix, worked out from the listening log and the library's tags, as the Mac's Insights.swift. Nothing is drawn here, and nothing leaves the PC. Portable: tests/test_mix.c.
 * The log has no genres, and old entries stay as they are: a play is joined with the library's song of the same artist, album and title when the numbers are shown. SPDX-License-Identifier: MIT */
#ifndef INSIGHTS_H
#define INSIGHTS_H
#include "listening.h"

enum { SPAN_DAYS = 30, ENOUGH_ENDS = 10, WEEKS = 12, SHARES = 6, TOP_ARTISTS = 4 };   /* ENOUGH_ENDS: so many of ETA's choices have to be over before they say something */
typedef enum { SHARE_GENRE, SHARE_OTHER, SHARE_UNTAGGED } share_kind;
typedef struct { char name[200]; int percent; share_kind kind; } share;
typedef struct { char name[300]; double seconds; char *picture; double dated; } top_artist;   /* picture: the path of a song that has the cover, or NULL; dated: that file's date */
typedef struct {
    int streak, longest;                       /* days in a row */
    struct { int n; bool played[7]; int month, mday; } weeks[WEEKS];   /* the calendar: a column each, the oldest first; the last one ends today. month, mday: of its first day */
    int songs, songs_before;                   /* in the span, and in as many days before it; below 0: the log doesn't go back that far */
    double seconds, seconds_before;
    int songs_today; double seconds_today;
    int heard, ended;                          /* ETA's choices in the span */
    share shares[SHARES]; int nshares;
    top_artist artists[TOP_ARTISTS]; int nartists;
} insights;
extern insights mix_numbers;   /* the window's: suggest.c */

void insights_make(insights *i, const listening *l, song *const *all, int nall, double now, int first_weekday);   /* first_weekday: 0 Sunday, 1 Monday */
void insights_free(insights *i);
int  day_at(double t);                       /* the day's number, local: neighbours differ by one */
int  insights_gauge(const insights *i);       /* how many of ETA's choices were heard to their end, in percent; -1: too few to say */
int  shares_of(const char *const *tags, const double *seconds, int n, share out[SHARES]);   /* the five largest, then all others as one. The percentages add up to 100, and none is 0 */
int  artists_of(const char *artist, const char *title, const map *known, char out[][300], int cap);   /* the artists of a song, each once, the main one first, then its guests. known: the library's, as artist_same has them */
void artist_same(const char *name, char *out, size_t cap);   /* the same artist in another case or with other spaces */
#endif
