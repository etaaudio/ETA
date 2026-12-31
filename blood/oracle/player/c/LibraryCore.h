/* The library's innermost loops, in C: what runs for every song at every key pressed. Library.swift calls them and has the slow way for
 * what they hand back: text that isn't ASCII, and unusual paths. No allocation, no globals: any thread.
 * Below that the library's rules, for ETA Player on the Mac and on Windows alike (Albums.swift, SameCover.swift; eta-player's windows/library.c): what is
 * decided here is the same in both. tests/answers.txt has what comes out of it. SPDX-License-Identifier: MIT */
#ifndef LIBRARY_CORE_H
#define LIBRARY_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#ifndef __clang__
#define _Nullable
#define _Nonnull
#endif

/* n bytes of text in small letters to `out`, which has room for them. False: not ASCII, and `out` is of no use. */
bool eta_fold(const uint8_t *_Nullable text, size_t n, uint8_t *_Nullable out);

/* Is `word` in the text, byte for byte? An empty word is in every text. */
bool eta_find(const uint8_t *_Nullable text, size_t n, const uint8_t *_Nullable word, size_t m);

/* The same for a text that isn't folded yet; the word is. 1: yes, 0: no, -1: not ASCII, or too long to say. */
int eta_find_folded(const uint8_t *_Nullable text, size_t n, const uint8_t *_Nullable word, size_t m);

/* Is something at most `typos` letters away from `word` in the text? A letter wrong, missing or too many is one. The word: ASCII, 1 to 64 letters. */
bool eta_near(const uint8_t *_Nullable text, size_t n, const uint8_t *_Nullable word, size_t m, int typos);

/* Does what was typed mean this name? Both plain. 0: it is the name, 1: the name begins with it, 2: a word of it does, 3: it is inside, 4: with a letter
 * or two wrong, 5: letters that begin words or follow each other, as "saveline" for "sol aveline"; spaces don't count there. -1: no. Under 3 bytes only the name itself. */
int eta_name_fit(const uint8_t *_Nullable name, size_t n, const uint8_t *_Nullable typed, size_t m);

/* For each of `count` words, one after the other in `text` from starts[i] to starts[i + 1]: how many letters it is away from having `word` in it, 3 for
 * more than 2. The word as for eta_near; WordList.swift has the same for the graphics chip. */
void eta_words_away(const uint8_t *_Nonnull text, const uint32_t *_Nonnull starts, size_t count, const uint8_t *_Nonnull word, size_t m, uint8_t *_Nonnull out);

/* Where the last / of a plain absolute path is. -1: not one ("", "a/b", "/a/", "/a//b"). */
ptrdiff_t eta_slash(const uint8_t *_Nullable path, size_t n);

/* Is this the name of a box's folder: "CD 1", "disc_02 (live)"? 1: yes, 0: no, -1: not ASCII. */
int eta_disc(const uint8_t *_Nullable name, size_t n);

/* ---- the rules. Text ends with a 0; "plain": without capitals and accents, as each system does that ---- */
#ifdef __clang__
#pragma clang assume_nonnull begin
#endif

/* What a music file says about itself. */
typedef struct { char kind[8]; int rate, bits, channels; } eta_sound;   /* kind: "FLAC", "ALAC", "WAV", "AIFF", "CAF", "DSF", "DFF", "AAC", "MP3", "WMA". bits 1: DSD; 0: MP3 and the like, which have none. rate 0: not known */
typedef struct {
    char *_Nullable title, *_Nullable artist, *_Nullable album, *_Nullable album_artist, *_Nullable genre, *_Nullable composer;   /* UTF-8 */
    int year, day, track;            /* 0: not known. day: of the release, 817 for August 17, 800 for only August */
    int others[3];                   /* dates that count only where the main one says less: the original release, this release, day and month alone */
    double seconds, bpm;
    int kbps;                        /* of MP3, AAC and WMA: the average of the sound alone, without tags and picture. 0: not known */
    eta_sound f;
    uint8_t *_Nullable pic;          /* the cover's file (JPEG, PNG), when asked for */
    size_t npic;
    bool front;
    int original;                    /* when it first came out, as eta_date, of a remaster or a later edition, whose own date is `year` and `day`; 0: not known */
} eta_tags;
bool eta_tags_read(FILE *file, const char *ext, bool picture, eta_tags *out);   /* just opened. ext: small letters, without the dot. False: it can't be understood; what was found until then is there all the same */
void eta_tags_from_name(const char *path, eta_tags *t);   /* title, artist and album from the file's and its folder's name: what is missing is filled in */
void eta_tags_free(eta_tags *t);
int eta_date(const char *s);                                             /* "1959-08-17T07:00:00Z", "1959/08" or "1959": 19590817, 19590800, 19590000. January 1 is how programs write "only the year". 0: none */
bool eta_chosen_cover(const uint8_t *b, size_t n);                       /* of a cover.jpg or cover.png, its first 65 bytes: it was chosen in Album Art and couldn't be put into the songs, so it goes before the pictures in them */
int eta_first_out(const eta_tags *t);                                    /* what the library goes by, as eta_date: `original` where there is one, else the year and day */
void eta_date_name(int year, int day, char *out);                       /* "Aug 17, 1959", "Aug 1959" or "1959"; room for 24 */
void eta_clean(char *name);   /* without rate labels ("(DSD256)", "[DSD64]", "_DSD128"), underscores and doubled spaces */

void eta_sound_label(eta_sound f, char *out, size_t cap);     /* "DSD256", "96 kHz / 24-bit" or "AAC 44.1 kHz". cap: 40 is enough */
void eta_sound_section(eta_sound f, char *out, size_t cap);   /* where it stands in the library: "DSD256", "96 kHz", "MP3" or "AAC" for what has no bits, "" for not known */
void eta_sound_quality(eta_sound f, char *out, size_t cap);   /* what format: calls it: "DSD256", "Hi-Res" for lossless above 48 kHz or 16 bits, "CD", "Other" */
double eta_sound_worth(eta_sound f);                          /* higher comes first: DSD, then lossless, then MP3 and the like; in each by sample rate, then type, bits last */
bool eta_sound_fits(eta_sound f, const char *value);          /* does format: with this find it? The start of its quality or its type, or exactly its rate: "44.1", "44.1khz", also "44" */
void eta_sound_rate(eta_sound f, char *out, size_t cap);      /* "44.1 kHz", also of MP3 and the like; "" for DSD, which has its own names, and for not known */
bool eta_sound_suggests(const char *name, const char *typed); /* format: lists a quality, a rate or a type; does it still, with this typed after it? "4": "44.1 kHz" and "48 kHz" */
bool eta_sound_typed(const char *word);                       /* is a word without a field enough to suggest formats? From 3 letters; also "cd", "44", "48", "88" and "96" */
double eta_sound_rank(const char *name);                      /* the order of what format: lists; INFINITY: not one of them */
const float *_Nullable eta_sound_tint(const char *section);   /* red, green and blue for its sample rate, as on some DACs; NULL for MP3 and the like */
const char *eta_key_name(int key, char *out);                 /* "8A", room for 4 */
const float *eta_key_tint(int key);

/* What a cover looks like, from 24 x 24 pixels of 4 bytes. red: where in them red is, 0 or 2. hue 0 to 1, below 0: black, white or grey. small: 12 x 12 spots, to know it again */
typedef struct { double hue, light; uint8_t small[12 * 12 * 3]; } eta_seen;
void eta_look(const uint8_t *pixels, int red, eta_seen *out);
/* The glow around the cover that plays. First the cover's other colour: the most frequent one at least 60 degrees from its main hue; false: none. Pixels as for eta_look, or a larger square of `side`, `row`
 * bytes a line, which is shrunk inside. main: the hue eta_look found, below 0 without one; 2: not known, then it is worked out as there. Then the glow's colour: that one (NULL: none), else the inverse of the
 * main one, else white in dark and black in light mode, with a contrast of 3 to `back`, the colour the window goes to. Colours are 0 to 1. */
bool eta_glow_second(const uint8_t *px, int side, int row, int red, double *main, float *out);
void eta_glow_colour(double main, const float *_Nullable second, const float *back, bool dark, float *out);
double eta_hue(const uint8_t *pixels, int n, int red);        /* the strongest hue of any n pixels, without judging whether there is enough of it; below 0: none at all */

/* A minute of a song, mono at 22050 Hz. First how much louder each moment is than the one before, over all pitches: where notes start. A graphics chip may do that part. */
int eta_frames(int samples);                                  /* how many moments */
bool eta_starts(const float *x, int samples, float *out);     /* false: silence */
double eta_tempo(const float *starts, int frames);            /* beats a minute, 0: no clear beat. Half or double what a listener would tap can happen */
int eta_key(const float *x, int samples);                     /* 0 is C major, 11 B major, 12 C minor, 23 B minor; -1: too short, silence, or nothing with a pitch */

/* The orders. Colour: round the wheel, then slow to fast. Tempo: shelves of 10 BPM, each round the Camelot wheel, then by colour where no key is known. Key:
 * round that wheel, each slow to fast. Genre: A to Z, each by colour. Format: the best first, each by artist, then year. Both: by genre, each by format.
 * Artist: A to Z without "The", each from the first album to the last. Date: by when it first came out, the oldest first, in sections of ten years; in a year those whose day isn't known come before the others.
 * What isn't known comes last. Windows keeps these numbers in its settings. */
enum { ETA_COLOUR, ETA_TEMPO, ETA_GENRE, ETA_FORMAT, ETA_BOTH, ETA_KEY, ETA_BY_ARTIST, ETA_BY_DATE };
typedef struct {
    const char *artist, *title, *id, *genre;   /* genre: plain, "" for none */
    double bpm, worth, place;   /* bpm 0: not known; place: eta_place, INFINITY without a cover */
    int key, year;              /* key below 0, year 0: not known */
    int day;                    /* as in eta_tags */
    const char *filed;          /* eta_filed(artist) */
} eta_sortable;
int eta_compare(int order, const eta_sortable *a, const eta_sortable *b);   /* below 0: a comes first. 0 only for the same id */

const char *eta_filed(const char *artist);          /* a plain name from where it is sorted: "beacons" in "the beacons" */
void eta_initial(const char *filed, char *out);     /* room for 8. The artist's shelf: "B"; "#" for digits and signs, "" for no name */
const char *eta_colour(double hue, double light);   /* "Red" to "Pink", "White", "Grey" or "Black"; hue below 0: without colour */
double eta_place(double hue, double light);   /* a cover's: red first, round the colour wheel; then those without colour (hue below 0), light to dark */
int eta_key_place(int key);                   /* on the Camelot wheel: 0 is 1A, 1 is 1B, 23 is 12B. Keys: 0 is C major, 11 B major, 12 C minor, 23 B minor */

/* The names of an order's sections along the bar, each from where its section starts, or a little on if another reaches in there. The longest sections come first, and
 * none overlaps another. One with too little room is cut short, if enough of it is left to read. `here`, the section you are in, always shows, and whole: what is in
 * its way is cut short too, or goes. Below 0: none. */
typedef struct {
    double start, end, width;   /* of its section on the bar, and of its text */
    double x, shown;            /* out: where its text begins, and how much room it has; 0: it doesn't show */
} eta_label;
void eta_labels(eta_label *all, int n, double length, int here);   /* length: of the bar */

/* A search, plain, cut into its terms: "odalys blue", artist:"odalys verne" title: album: genre: composer: cover: year:1950-1960 bpm:>140 color:blue format:dsd */
enum { ETA_WORD, ETA_THING, ETA_SOUND, ETA_TITLE, ETA_ALBUM, ETA_SONG_GENRE, ETA_COMPOSER, ETA_ARTIST, ETA_BPM, ETA_YEAR, ETA_COLOURED, ETA_TERMS = 32 };
typedef struct {
    int kind;
    char word[128];   /* what to look for; ETA_COLOURED: the colour, or its first letters */
    char alt[128];    /* ETA_COLOURED: also this word in the text, unless empty */
    double lo, hi;    /* ETA_BPM, ETA_YEAR: from and to */
} eta_term;
int eta_terms(const char *query, eta_term *out);   /* room for ETA_TERMS; how many there are */

/* Albums that are one: for each of n albums in root[] the number of one of those it belongs together with, the same for all of them, or its own. False: no memory.
 *   The same cover: only of the same artist or with the same title, as a shop's logo on everything must not make one album of it all.
 *   The same album tag: of the same artist, unless their songs say otherwise: two albums called "Kaleido" have other songs with the same numbers. For loose songs of several artists the tag is enough.
 *   The same songs, as long: whatever the album is called.
 *   Nearly the same songs of the same artist, nearly as long: also in a box, where the album has a longer name.
 *   Another edition: the same artist, title (eta_without_edition) and songs, whatever the cover and however long: mono and stereo differ by seconds.
 *   A bonus disc, a side, a deluxe or live edition, even with no song in common, if one album has that title and it isn't the artist's name.
 *   Another disc of the same edition: whatever the cover. Also "Volume 1 (1980-1982)" and "Volume 2 1982-1984" of the same artist, if they have no covers. */
enum { ETA_SPOTS = 12 * 12 * 3, ETA_CONTENTS = 3 };   /* of fewer songs the contents say nothing */
typedef struct { const char *title; double seconds; int track; } eta_content;   /* title: plain; track 0: none */
typedef struct {
    const char *title, *artist, *id;     /* plain; artist "" for various ones */
    const uint8_t *_Nullable small;      /* 12 x 12 spots of red, green and blue; NULL: not known */
    double hue, light;
    bool seen;                           /* there is a cover */
    bool gone;                           /* there was one, but its picture isn't there any more: small stays NULL */
    /* All 0: only covers count. */
    bool tagged;                         /* the title is from the album tag, not the folder's name */
    bool loose;                          /* not in an album's folder, but where songs of all kinds were put: see eta_loose */
    int count;
    const eta_content *_Nullable songs;  /* sorted by title, then length */
} eta_cover;
bool eta_loose(const char *path);        /* in the folder where ETA Meta puts what it can't sort */
bool eta_together(const eta_cover *all, int n, int *root);
bool eta_together_if(const eta_cover *all, int n, int *root, bool editions);   /* editions: false keeps those apart whose titles differ in the edition; copies and other formats of one are still one album */

/* Scrolling far goes faster: the first 20 albums as the fingers go, then more and more, up to ten times as fast. A rest of half a second or turning back starts anew. */
typedef struct { double gone, last; } eta_momentum;   /* all 0 to begin with */
double eta_scroll(eta_momentum *m, double albums, double now);   /* how far to go for a scroll of so many albums, `now` in seconds */

/* "harbour of blue (legacy edition)" begins with "harbour of blue", but "volume 10" not with "volume 1". Both plain. */
bool eta_begins(const char *longer, const char *shorter);

/* How many bytes of "The Pier (Disc 1)" are left without the disc: 8. All of them if there is none, or nothing else. */
size_t eta_without_disc(const char *title);
int eta_disc_number(const char *title);   /* of "The Pier (Disc 1)" 1, of "Ultramarine, disc two" and "Ultramarine 2/2 [Mono]" 2, and so of "Volume 2 1982-1984"; 0: none */

/* How many bytes of "Undertow [2009 Mono Remaster]" or "Canopy - Remastered 2009" are left without the edition: 8 and 6. All of them if there is none, or
 * nothing else. "(Live)", "(Disc 1)" and "(Marlow's Version)" are no editions. */
size_t eta_without_edition(const char *title);
/* And without "(Live at Dover)", "(Demos)", "(2018 Mix)": for albums. */
size_t eta_without_take(const char *title);
/* What a title says of its mastering, to compare: 0 for "Undertow" and "Undertow (Deluxe Edition)", another number for "[2009 Mono Remaster]" and "[2014 Mono Remaster]" each.
 * ETA_MFSL is in it for "[MFSL]", "[MoFi]" and the like: Mobile Fidelity's.
 * One of ETA_TAKE is in it for a concert or a special mix: "(Live at Dover)", "(Demos)", "(2018 Mix)". */
#define ETA_MFSL 1u
#define ETA_TAKE 0xFC00u
uint32_t eta_mastering(const char *title);
/* Which edition a disc is of, to compare: "Box [Disc 2] [Mono]" and "Box [Mono] (Disc 1)" are the same, "box mono". "volume" of all that are only that. */
void eta_edition(const char *title, char *out, size_t room);

/* Do the track numbers of an album look wrong? For a player that then offers to look its tags up. Only for songs with an album's name, and at least two.
 * ETA_ODD_HIGH: one above 30 that comes more than 10 after the one before it, as 1403 does in an album that begins there. A long album, a box or an audiobook
 * goes on without such a jump, and 101, 102, 201, 202 are discs. number: the highest.
 * ETA_ODD_SAME: three songs or more, not all of one title, have a number that at least two fewer have right before and after it. Discs put together
 * have about as many of each, and so do copies. number: that one, songs: how many have it. */
enum { ETA_ODD_NOT, ETA_ODD_HIGH, ETA_ODD_SAME };
typedef struct { int kind, number, songs; } eta_odd;
eta_odd eta_odd_tracks(const int *track, const int *title, size_t n);   /* track: 0 is none. title: the same number for the same title */

#ifdef __clang__
#pragma clang assume_nonnull end
#endif
#endif
