/* A music file's tags, length, format and cover, from its own bytes: FLAC, WAV, AIFF, DSF, DFF, MP3 and M4A. SPDX-License-Identifier: MIT */
#ifndef TAGS_H
#define TAGS_H
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct { char kind[8]; int rate, bits, channels; } sound;   /* bits 1: DSD; 0: MP3 and the like, which have none. rate 0: not known */

typedef struct {
    char *title, *artist, *album, *album_artist, *genre, *composer;   /* UTF-8, or NULL */
    int year, track;                                                  /* 0: not known */
    double seconds, bpm;
    sound f;
    uint8_t *pic;                                                     /* the cover's file (JPEG, PNG), when asked for */
    size_t npic;
    bool front;
} tags;

/* ext: small letters, without the dot. False: the file can't be understood; what was found until then is there all the same. */
bool tags_read(FILE *f, const char *ext, bool picture, tags *t);
void tags_free(tags *t);

/* Title, artist and album from the file's and its folder's name: what is missing is filled in. */
void tags_from_name(const char *path, tags *t);
#endif
