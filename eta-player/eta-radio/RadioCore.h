/* Internet radio, the part that ETA's players on every system share. SPDX-License-Identifier: MIT */
#ifndef RADIO_CORE_H
#define RADIO_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The song titles that a station mixes into its sound (Icecast and SHOUTcast, "Icy-MetaData: 1"): after every `every` bytes of sound one byte
 * says how long the title's text is, in 16 bytes. Set `every` from the answer's icy-metaint, 0 if it has none, and the rest to 0. */
typedef struct {
    uint32_t every, sound, left, n;   /* sound: since the last title; left: of the text that is being read; n: of it in `text` */
    char text[4081], title[512];      /* title: as the station sends it, UTF-8 or Latin-1 */
} radio_titles;

/* Takes the titles out of n bytes, which may begin and end anywhere: how many bytes of sound are left, moved to the front of b. *news: there was a title, maybe an empty one. */
size_t radio_sound(radio_titles *t, uint8_t *b, size_t n, bool *news);

/* Milliseconds before a lost station is asked again, the tries-th time (from 0): 1 second, then twice as long each time up to 30, and a tenth more. */
uint32_t radio_wait(uint32_t tries);

/* What goes to ETA's player ahead of the samples (eta-sender's mac/Daemon/decode.c): "ETALIVE1", the rate, the bits, and whether they are the station's own bits. */
enum { RADIO_HEAD = 16 };
void radio_head(uint8_t out[RADIO_HEAD], uint32_t rate, uint8_t bits, bool exact);
#endif
