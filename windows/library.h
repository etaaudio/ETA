/* The music library: songs, albums, and how they are searched and sorted, as the Mac's (eta-library's Albums.swift). Nothing here opens a music file or
 * draws, so tests/test_library.c runs it anywhere. Text is UTF-8. SPDX-License-Identifier: MIT */
#ifndef LIBRARY_H
#define LIBRARY_H
#include "tags.h"

#define NEL(a) (sizeof(a) / sizeof *(a))

/* What a cover looks like. hue 0 to 1, below 0: black, white or grey. known: there is a cover. */
typedef struct { double hue, light; bool known; } look;
enum { SPOTS = 12, THUMB = SPOTS * SPOTS * 3 };   /* a cover as 12 x 12 spots of red, green and blue, to know it again */
typedef struct { look l; bool has; uint8_t small[THUMB]; } sight;   /* has: small is there; an index from before doesn't have it */

/* Never changed once made: the thread that reads folders and the window share them. One block of memory, counted. */
typedef struct {
    char *path, *title, *artist, *album, *album_artist, *genre, *composer, *text;   /* never NULL; text: what a search looks through */
    double changed, seconds, bpm;   /* bpm 0: not known */
    int year, track, refs;
    int key;                        /* the musical key, heard: 0 is C major, 11 B major, 12 C minor, 23 B minor; or NO_KEY, UNHEARD */
    bool heard;                     /* the tempo was listened for, not in a tag */
    sound f;
} song;
enum { NO_KEY = -1, UNHEARD = -2 };
song *song_new(const char *path, double changed, const tags *t, bool heard);
song *song_heard(const song *s, double bpm, int key);   /* a copy that was listened to; a tempo from a tag stays */
song *song_ref(song *s);
void song_drop(song *s);

/* A table of names. The keys are copied; the values are the caller's. */
typedef struct { char **k; void **v; size_t n, cap; } map;
void **map_at(map *m, const char *key, bool add);
void map_free(map *m);

/* What is known, as it is on disk. songs also has those of folders that were removed, in case they come back. */
typedef struct { char **folders; int nfolders; map songs, looks; } keep;   /* song *, sight * */
void keep_put(keep *k, song *s);   /* takes it over */
void keep_look(keep *k, const char *album, look l, const uint8_t *small);   /* small: NULL without a cover */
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
    int *versions, nversions;       /* where each begins in `songs`; more than one: the same songs in several formats */
    int key;                        /* the one most of its songs have, or NO_KEY */
    look l;
    const uint8_t *small;           /* NULL: no cover, or not known yet */
    double bpm, worth;
    bool heard;
} album;
typedef struct { album *a; int n; struct block *mem; map home; } shelf;   /* read only. home: for shelf_find */
shelf *shelf_parts(const keep *k);   /* every album as it is in the folders */
/* The same with those that have the same cover put together: only of the same artist or with the same title, as a shop's logo on everything must not make one
 * album of it all. away: it can't be played now, so another copy goes first; may be NULL. */
shelf *shelf_make(const keep *k, bool (*away)(const song *, void *), void *arg);
void shelf_free(shelf *s);
int shelf_find(const shelf *s, const char *id);   /* the album with this ID, or the one it is part of now; -1: none */
void album_version(const album *a, int song, int *from, int *to);   /* the songs of the same version: an album in DSD and in FLAC plays one of them */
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

/* Where each album is on the slab below the covers, 0 to 1. Each has the same share, so a colour, a genre, a format or 10 BPM is as long as the part of the albums that have it. */
typedef struct { double *at; int n, *from, nshelves; } strip;   /* from[i]: the first album of shelf i, from[nshelves] = n; none by colour and by both */
strip strip_make(album *const *row, int n, order o);
void strip_free(strip *s);
double strip_place(const strip *s, double x);   /* 2.5: between the third and the fourth album */
int strip_album(const strip *s, double x);
void strip_hues(const strip *s, album *const *row, int n, double *hue, double *clear);   /* the main colour around each place; clear 0: there is none at all */

/* "DSD256", "96 kHz / 24-bit", "AAC 44.1 kHz"; and the short one of the playlist, "FLAC 24/96" */
void sound_label(sound f, char *out, size_t cap);
void sound_section(sound f, char *out, size_t cap);
void sound_quality(sound f, char *out, size_t cap);
double sound_worth(sound f);
const float *sound_tint(const char *section);   /* the colour of its sample rate, red, green and blue, as on some DACs; NULL for MP3 and the like */

/* The keys as DJs number them: neighbours on this wheel go well together. 8A is A minor, 8B C major. */
int key_place(int key);                         /* 0 is 1A, 1 is 1B, 23 is 12B */
const char *key_name(int key, char out[4]);
const float *key_tint(int key);

/* The cover's strongest hue and how light it is, from n x n BGRA pixels (n = 24). */
look look_of(const uint8_t *bgra, int pixels);
void small_of(const uint8_t *bgra, uint8_t out[THUMB]);   /* from 24 x 24 pixels */
double hue_of(const uint8_t *bgra, int pixels);   /* the same without judging whether the cover has colour: below 0 for none at all */

/* Beats a minute from mono sound at 22050 Hz, 0: no clear beat. Half or double what a listener would tap can happen. */
double tempo_of(const float *x, int n);
/* The key of the same sound, or NO_KEY: too short, silence, or nothing with a pitch. A guess, one for the whole song. */
int key_of(const float *x, int n);
#endif
