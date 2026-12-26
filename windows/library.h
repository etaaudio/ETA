/* The music library: songs, albums, and how they are searched and sorted, as the Mac's (eta-library's Albums.swift). Nothing here opens a music file or
 * draws, so tests/test_library.c runs it anywhere. Text is UTF-8. SPDX-License-Identifier: MIT */
#ifndef LIBRARY_H
#define LIBRARY_H
#include "tags.h"

#define NEL(a) (sizeof(a) / sizeof *(a))

/* What a cover looks like. hue 0 to 1, below 0: black, white or grey. known: there is a cover. */
typedef struct { double hue, light; bool known; } look;

/* Never changed once made: the thread that reads folders and the window share them. One block of memory, counted. */
typedef struct {
    char *path, *title, *artist, *album, *album_artist, *genre, *composer, *text;   /* never NULL; text: what a search looks through */
    double changed, seconds, bpm;   /* bpm 0: not known */
    int year, track, refs;
    bool heard;                     /* the tempo was listened for, not in a tag */
    sound f;
} song;
song *song_new(const char *path, double changed, const tags *t, bool heard);
song *song_tempo(const song *s, double bpm);   /* a copy that was listened to */
song *song_ref(song *s);
void song_drop(song *s);

/* A table of names. The keys are copied; the values are the caller's. */
typedef struct { char **k; void **v; size_t n, cap; } map;
void **map_at(map *m, const char *key, bool add);
void map_free(map *m);

/* What is known, as it is on disk. songs also has those of folders that were removed, in case they come back. */
typedef struct { char **folders; int nfolders; map songs, looks; } keep;   /* song *, look * */
void keep_put(keep *k, song *s);   /* takes it over */
void keep_look(keep *k, const char *album, look l);
bool keep_add(keep *k, const char *folder);   /* false: it is in one already */
void keep_remove(keep *k, const char *folder);
void keep_filter(keep *k, bool (*stays)(const song *, void *), void *arg);   /* also forgets the looks of albums that are gone */
bool keep_load(keep *k, FILE *f);
bool keep_save(const keep *k, FILE *f);
bool path_inside(const char *path, const char *folder);

typedef struct {
    char *id, *title, *artist, *genre, *genre_id, *format, *kind, *section;   /* genre_id: "Hip-Hop", "hip hop" and "HipHop" stand together */
    song **songs;
    int n, year;
    look l;
    double bpm, worth;
    bool heard;
} album;
typedef struct { album *a; int n; struct block *mem; } shelf;   /* every album in the folders; read only */
shelf *shelf_make(const keep *k);
void shelf_free(shelf *s);
void album_id(const song *s, char *out, size_t cap);

typedef enum { BY_COLOUR, BY_TEMPO, BY_GENRE, BY_FORMAT, BY_BOTH } order;
const char *shelf_name(order o, const album *a, char *out, size_t cap);
const char *look_name(look l);

/* "miles blue", and artist:"miles davis" title: album: genre: composer: year:1950-1960 bpm:118-126 bpm:>140 color:blue format:dsd */
typedef struct { int kind; char word[100], alt[100]; size_t field; double lo, hi; } term;
typedef struct { term t[16]; int n, typos; } search;
search search_parse(const char *query);
bool search_fits(const search *s, const album *a, int song);
bool search_colour(const search *s, const album *a);   /* its cover has every colour asked for */
/* The albums that fit, in order, those with the colour asked for first. Only when none fits, the same with a letter wrong, then two. Free *out. */
int search_row(search *s, const shelf *all, order o, album ***out);

typedef struct { char label[120], query[420], note[60]; int field, count; look l; } hint;   /* field: which filter, for its icon; note empty: a value */
enum { F_COLOUR, F_GENRE, F_YEAR, F_TEMPO, F_ARTIST, F_FORMAT, F_COMPOSER, F_ALBUM, F_TITLE };
int search_hints(const char *query, const shelf *all, order o, hint *out, int cap);
int search_boxes(const char *query);   /* bytes of the query, from its start, that are finished filters: they show as boxes */
void plain_text(const char *s, char *out, size_t cap);   /* without capitals and accents */

/* Where each album is on the slab below the covers, 0 to 1. */
typedef struct { double *at; int n, *from, nshelves; } strip;   /* from[i]: the first album of shelf i, from[nshelves] = n */
strip strip_make(album *const *row, int n, order o);
void strip_free(strip *s);
double strip_place(const strip *s, double x);   /* 2.5: between the third and the fourth album */
void strip_crowd(const strip *s, int n, double *out);
void strip_hues(const strip *s, album *const *row, int n, double *hue, double *clear);

/* "DSD256", "96 kHz / 24-bit", "AAC 44.1 kHz"; and the short one of the playlist, "FLAC 24/96" */
void sound_label(sound f, char *out, size_t cap);
void sound_section(sound f, char *out, size_t cap);
void sound_quality(sound f, char *out, size_t cap);
double sound_worth(sound f);

/* The cover's strongest hue and how light it is, from n x n BGRA pixels (n = 24). */
look look_of(const uint8_t *bgra, int pixels);
double hue_of(const uint8_t *bgra, int pixels);   /* the same without judging whether the cover has colour: below 0 for none at all */

/* Beats a minute from mono sound at 22050 Hz, 0: no clear beat. Half or double what a listener would tap can happen. */
double tempo_of(float *x, int n);
#endif
