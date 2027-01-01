/* SPDX-License-Identifier: MIT */
#include "RadioCore.h"
#include <stdio.h>
#include <string.h>

/* What a list such as text="Blue Shift" song_spot="M" length="00:03:34" says for a key, and how long that is; NULL if it isn't there. A value may have
 * a " of its own, so it ends where the next word=" begins, or the list. */
static const char *value(const char *list, const char *key, size_t *n)
{
    size_t len = strlen(key);
    for (const char *v = list; (v = strstr(v, key)); v++) {
        if ((v > list && !strchr(" ,\"", v[-1])) || strncmp(v + len, "=\"", 2)) continue;
        v += len + 2;
        for (const char *q = v; (q = strchr(q, '"')); q++) {
            const char *k = q + 1 + strspn(q + 1, " ,\""), *w = k + strspn(k, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_");
            if (*k && (k == q + 1 || w == k || strncmp(w, "=\"", 2))) continue;
            *n = (size_t)(q - v);
            return v;
        }
        return NULL;
    }
    return NULL;
}

/* iHeart's stations send such lists, in two forms: Copper Fable - text="Blue Shift" song_spot="M" ... and title="Blue Shift",artist="Copper Fable",url="song_spot="F" ...
 * song_spot is T for advertisements, talk and the names of the station's own files: then, and without an artist, there is no song to show. */
static void read_list(const char *a, char *out, size_t size)
{
    size_t n = 0, by = 0, spot = 0;
    const char *song = value(a, "text", &n), *artist = a, *s = value(a, "song_spot", &spot);
    if (song) for (by = (size_t)(song - 6 - a); by && strchr(" -*", a[by - 1]); ) by--;
    else if ((song = value(a, "title", &n)) && song != a + 7) song = NULL;
    else if (song) artist = value(a, "artist", &by);
    if (!song) {
        size_t w = strspn(a, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_");
        snprintf(out, size, "%s", w && !strncmp(a + w, "=\"", 2) ? "" : a);   /* adContext="...": nothing for people */
    } else if (!n || !artist || !by || (by == 4 && !memcmp(artist, "null", 4)) || (s && spot == 1 && *s == 'T')) *out = 0;
    else snprintf(out, size, "%.*s - %.*s", (int)by, artist, (int)n, song);
}

/* StreamTitle='...'; the title may have a ' of its own, so it ends at '; */
static bool read_title(radio_titles *t)
{
    t->text[t->n] = 0;
    char *a = strstr(t->text, "StreamTitle='");
    if (!a) return false;
    a += 13;
    char *e = strstr(a, "';");
    if (!e) { e = a + strlen(a); if (e > a && e[-1] == '\'') e--; }
    *e = 0;
    read_list(a, t->title, sizeof t->title);
    return true;
}

size_t radio_sound(radio_titles *t, uint8_t *b, size_t n, bool *news)
{
    size_t out = 0;
    *news = false;
    if (!t->every) return n;
    for (size_t i = 0; i < n;) {
        size_t k = n - i;
        if (t->left) {
            if (k > t->left) k = t->left;
            memcpy(t->text + t->n, b + i, k);
            t->n += (uint32_t)k;
            t->left -= (uint32_t)k;
            if (!t->left && read_title(t)) *news = true;
        } else if (t->sound < t->every) {
            if (k > t->every - t->sound) k = t->every - t->sound;
            memmove(b + out, b + i, k);
            out += k;
            t->sound += (uint32_t)k;
        } else {
            k = 1;
            t->left = b[i] * 16u;   /* at most 4080 */
            t->n = t->sound = 0;
        }
        i += k;
    }
    return out;
}

uint32_t radio_wait(uint32_t tries) { return tries < 5 ? 1100u << tries : 33000; }

void radio_head(uint8_t out[RADIO_HEAD], uint32_t rate, uint8_t bits, bool exact)
{
    memset(out, 0, RADIO_HEAD);
    memcpy(out, "ETALIVE1", 8);
    for (int i = 0; i < 4; i++) out[8 + i] = (uint8_t)(rate >> 8 * i);
    out[12] = bits;
    out[13] = exact;
}
