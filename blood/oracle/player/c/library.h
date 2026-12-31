/* The music library: songs, albums, and how they are searched and sorted, as the Mac's (eta-library's Albums.swift). Nothing here opens a music file or
 * draws, so tests/test_library.c runs it anywhere. What a file says, how a song sounds, the order, a search's terms and which covers are the same: eta-library's
 * LibraryCore.h, for both players. Text is UTF-8. SPDX-License-Identifier: MIT */
#ifndef LIBRARY_H
#define LIBRARY_H
#include <stdbool.h>
#include <stdint.h>
#include "LibraryCore.h"

typedef eta_sound sound;
typedef eta_tags tags;

#define NEL(a) (sizeof(a) / sizeof *(a))

/* What a cover looks like. hue 0 to 1, below 0: black, white or grey. known: there is a cover. */
typedef struct { double hue, light; bool known; } look;
enum { THUMB = ETA_SPOTS };   /* a cover as 12 x 12 spots of red, green and blue, to know it again */
typedef struct { look l; bool has; uint8_t small[THUMB]; } sight;   /* has: small is there; an index from before doesn't have it */

/* Never changed once made: the thread that reads folders and the window share them. One block of memory, counted. */
typedef struct {
    char *path, *title, *artist, *album, *album_artist, *genre, *composer, *text;   /* never NULL; text: what a search looks through */
    double changed, seconds, bpm;   /* bpm 0: not known */
    int year, day, track, refs;     /* the date it first came out, if its file knows that, else its own. day: 817 for August 17, 800 for only August, 0: not known, UNDATED: not read for yet */
    int kbps;                       /* of MP3 and the like, to know the better of two copies; 0: not known, or lossless; UNREAD: not read for yet */
    int key;                        /* the musical key, heard: 0 is C major, 11 B major, 12 C minor, 23 B minor; or NO_KEY, UNHEARD */
    bool heard;                     /* the tempo was listened for, not in a tag */
    sound f;
} song;
enum { NO_KEY = -1, UNHEARD = -2, UNDATED = -1, UNREAD = -1 };
song *song_new(const char *path, double changed, const tags *t, bool heard);
bool song_lacks(const song *s);   /* read by an older ETA Player, which left something out */
song *song_filled(const song *s, int year, int day, int kbps);   /* a copy with what that left out, as song_new found it; year 0: it keeps its own */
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
void keep_unlook(keep *k, const char *album);   /* it has another cover now: not looked at yet */
bool keep_add(keep *k, const char *folder);   /* false: it is in one already */
void keep_remove(keep *k, const char *folder);
void keep_filter(keep *k, bool (*stays)(const song *, void *), void *arg);   /* also forgets the looks of albums that are gone */
bool keep_load(keep *k, FILE *f);
bool keep_save(const keep *k, FILE *f);
bool keep_json(const keep *k, FILE *f);   /* what the suggestions add-on reads: those lists of the Mac's library.json (eta-library's Library.swift) that it looks at */
bool path_inside(const char *path, const char *folder);

typedef struct {
    char *id, *title, *artist, *genre, *genre_id, *format, *kind, *section;   /* genre_id: "Hip-Hop", "hip hop" and "HipHop" stand together */
    song **songs;
    int n, year, day;               /* of the first song to come out */
    char *filed;                    /* the artist as it is sorted: "beacons" */
    int *versions, nversions;       /* where each begins in `songs`; more than one: the same songs in several formats, or several editions */
    int key;                        /* the one most of its songs have, or NO_KEY */
    look l;
    const uint8_t *small;           /* NULL: no cover, or not known yet */
    const char *face; double dated; /* the song whose cover it shows, and that file's date. Not always one of `songs` */
    double bpm, worth;
    bool heard;
} album;
typedef struct { album *a; int n; struct block *mem; map home; } shelf;   /* read only. home: for shelf_find */
song **keep_folders(const keep *k, int *n);   /* one song of each folder in the library, also of those whose songs a copy stands for in a shelf: song_drop each, and free it */
shelf *shelf_parts(const keep *k);   /* every album as it is in the folders */
/* The same with each song once, of two copies in a folder the one with the higher bitrate, and with those that are one put together: when they are is at eta_together in LibraryCore.h.
 * Without `editions`,
 * "Ultramarine" and "Ultramarine [2009 Mono Remaster]" are two. Loose songs that are still alone then share one album, Singles; one that an album has already, as good or better, stands behind that. away: it can't be played now, so another copy goes
 * first; may be NULL. */
shelf *shelf_make(const keep *k, bool editions, bool (*away)(const song *, void *), void *arg);
bool album_singles(const album *a);
void shelf_free(shelf *s);
void shelf_shared(const shelf *parts, map *out);   /* the folders with songs of several albums */
int shelf_find(const shelf *s, const char *id);   /* the album with this ID, or the one it is part of now; -1: none */
int shelf_song(const shelf *s, const song *t, int *at);   /* the album that shows this file, and which of its songs that is: itself, or the one that stands for it, where the same song is there from another folder. -1: none */
void album_version(const album *a, int song, int *from, int *to);   /* the songs of the same version: an album in DSD and in FLAC plays one of them */
const char *album_heading(const album *a, int song, char *out, size_t cap);   /* what stands above the version that begins with this song */
void album_id(const song *s, char *out, size_t cap);
int disc_of(const song *s);   /* 0: not known */
/* Track numbers that look wrong (LibraryCore.h), of the first of its folders with such: that folder, and a sum of its tags, to know whether they are still the same. */
uint64_t album_mark(const album *a);   /* another number once its songs or their tags change, whatever their order */
eta_odd album_odd(const album *a, char *folder, size_t cap, uint64_t *mark);

typedef enum { BY_COLOUR = ETA_COLOUR, BY_TEMPO = ETA_TEMPO, BY_GENRE = ETA_GENRE, BY_FORMAT = ETA_FORMAT, BY_BOTH = ETA_BOTH, BY_KEY = ETA_KEY, BY_ARTIST = ETA_BY_ARTIST, BY_DATE = ETA_BY_DATE } order;   /* both: genre, each by format */
const char *shelf_name(order o, const album *a, char *out, size_t cap);
const char *look_name(look l);

/* "odalys blue", and artist:"odalys verne" title: album: genre: composer: year:1950-1960 bpm:118-126 bpm:>140 color:blue format:dsd */
typedef struct { eta_term t[ETA_TERMS]; int n, typos; } search;
search search_parse(const char *query);
bool search_fits(const search *s, const album *a, int song);
bool search_colour(const search *s, const album *a);   /* its cover has every colour asked for */
/* The albums that fit, in order, those with the colour asked for first. Only when none fits, the same with a letter wrong, then two. Free *out. */
int search_row(search *s, const shelf *all, order o, album ***out);
/* What shows of a row: places in it, in order. After news, the same albums again, wherever they stand now; free it. */
int *row_same(album *const *was, const int *shown, int n, const shelf *now, album *const *row, int nrow, int *many);
int row_near(const int *shown, int n, int k);   /* which of them is the row's number k, or the nearest to it */

typedef struct { char label[120], query[420], note[60]; int field, count; look l; } hint;   /* field: which filter, for its icon; note empty: a value */
enum { F_COLOUR, F_GENRE, F_YEAR, F_TEMPO, F_ARTIST, F_FORMAT, F_COMPOSER, F_ALBUM, F_TITLE };
int search_hints(const char *query, const shelf *all, order o, hint *out, int cap);
int search_boxes(const char *query);   /* bytes of the query, from its start, that are finished filters: they show as boxes */
void plain_text(const char *s, char *out, size_t cap);   /* without capitals and accents */

/* What Album Art searches for, as the Mac's AlbumInside.swift. songs: their paths; by: the artist in each one's tags, or "". artist, title: what the album's tags say, or "", and then the songs' and the folder's names are asked.
 * other: the folder's name, if the title was guessed and is another. */
typedef struct { char artist[800], title[800], other[800]; bool guessed; } album_names;   /* guessed: from names, not from tags */
void album_named(const char *folder, const char *const *songs, const char *const *by, int n, const char *artist, const char *title, album_names *out);
bool album_is(const char *tag, const char *title);   /* is a song with this album tag of the album ETA Meta calls that? It leaves "(Disc 1)" off */

/* Where each album is on the slab below the covers, 0 to 1. Each has the same share, so a colour, a genre, a format, a key or 10 BPM is as long as the part of the albums that have it. */
typedef struct { double *at; int n, *from, nshelves; } strip;   /* from[i]: the first album of shelf i, from[nshelves] = n; none by colour */
strip strip_make(album *const *row, int n, order o);
void strip_free(strip *s);
double strip_place(const strip *s, double x);   /* 2.5: between the third and the fourth album */
int strip_album(const strip *s, double x);
/* A small cover kept on this computer: its file's name, from the song's path and date, so a changed song has another. */
enum { SAMPLE_NAME = 23 };
void sample_name(const char *song, double changed, bool large, char out[SAMPLE_NAME]);
bool sample_ours(const char *name, bool *unfinished);   /* made by us; unfinished: under the name it had while it was written */
uint64_t sum_of(const void *p, size_t n, uint64_t before);   /* FNV-1a; before: 0, or the sum of what comes before */
/* Beats a minute from mono sound at 22050 Hz, 0: no clear beat. Half or double what a listener would tap can happen. */
double tempo_of(const float *x, int n);
#endif
