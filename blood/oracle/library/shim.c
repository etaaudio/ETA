/* 2.8.1's library, as Blood can call it: slices for text, answers in lists. SPDX-License-Identifier: MIT */
#include "LibraryCore.h"
#include "RadioCore.h"
#include <stdlib.h>
#include <string.h>

/* a slice as C has text; the next eight calls keep it */
static const char *c(const uint8_t *s, size_t n)
{
    static char *all[8];
    static int at;
    at = (at + 1) % 8;
    all[at] = realloc(all[at], n + 1);
    if (!all[at]) abort();
    if (n) memcpy(all[at], s, n);
    all[at][n] = 0;
    return all[at];
}

static size_t put(uint8_t *out, size_t cap, size_t at, const void *s, size_t n)
{
    if (cap - at < 4 + n) abort();
    uint32_t l = (uint32_t)n;
    memcpy(out + at, &l, 4);
    if (n) memcpy(out + at + 4, s, n);
    return at + 4 + n;
}

/* numbers: understood, year, day, track, kbps, original, first out, rate, bits, channels. real: seconds, bpm. out: kind, the texts, the picture, each behind its length.
 * path: "": what the file says; else what is missing comes from that name. Returns how much of out there is */
size_t c_tags(const uint8_t *file, size_t n, const uint8_t *ext, size_t en, const uint8_t *path, size_t pn, int picture, int64_t *numbers, size_t nn, double *real, size_t rn, uint8_t *out, size_t on)
{
    eta_tags t;
    memset(&t, 0, sizeof t);
    if (nn < 10 || rn < 2) abort();
    numbers[0] = 0;
    if (en) {
        FILE *f = fmemopen((void *)(uintptr_t)file, n, "rb");
        if (!f) abort();
        numbers[0] = eta_tags_read(f, c(ext, en), picture != 0, &t);
        fclose(f);
    }
    if (pn) eta_tags_from_name(c(path, pn), &t);
    int v[] = { t.year, t.day, t.track, t.kbps, t.original, eta_first_out(&t), t.f.rate, t.f.bits, t.f.channels };
    for (int i = 0; i < 9; i++) numbers[i + 1] = v[i];
    real[0] = t.seconds; real[1] = t.bpm;
    const char *s[] = { t.f.kind, t.title, t.artist, t.album, t.album_artist, t.genre, t.composer };
    size_t at = 0;
    for (int i = 0; i < 7; i++) at = put(out, on, at, s[i], s[i] ? strlen(s[i]) : 0);
    at = put(out, on, at, t.pic, t.npic);
    eta_tags_free(&t);
    return at;
}

int c_date(const uint8_t *s, size_t n) { return eta_date(c(s, n)); }
int c_chosen_cover(const uint8_t *s, size_t n) { return eta_chosen_cover(s, n); }
size_t c_date_name(int year, int day, uint8_t *out, size_t on) { if (on < 24) abort(); eta_date_name(year, day, (char *)out); return strlen((char *)out); }
size_t c_clean(const uint8_t *s, size_t n, uint8_t *out, size_t on)
{
    if (on <= n) abort();
    memcpy(out, c(s, n), n + 1);
    eta_clean((char *)out);
    return strlen((char *)out);
}

/* ---- search ---- */

int c_fold(const uint8_t *s, size_t n, uint8_t *out, size_t on) { (void)on; return eta_fold(s, n, out); }
int c_find(const uint8_t *t, size_t n, const uint8_t *w, size_t m) { return eta_find(t, n, w, m); }
int c_find_folded(const uint8_t *t, size_t n, const uint8_t *w, size_t m) { return eta_find_folded(t, n, w, m); }
int c_near(const uint8_t *t, size_t n, const uint8_t *w, size_t m, int typos) { return eta_near(t, n, w, m, typos); }
int c_name_fit(const uint8_t *t, size_t n, const uint8_t *w, size_t m) { return eta_name_fit(t, n, w, m); }
void c_words_away(const uint8_t *t, size_t n, const uint32_t *starts, size_t count, const uint8_t *w, size_t m, uint8_t *out, size_t on) { (void)n; (void)on; eta_words_away(t, starts, count - 1, w, m, out); }
int64_t c_slash(const uint8_t *t, size_t n) { return eta_slash(t, n); }
int c_disc(const uint8_t *t, size_t n) { return eta_disc(t, n); }
/* what: each one's kind. real: from and to. out: each one's two words, behind their lengths */
int c_terms(const uint8_t *q, size_t n, int32_t *what, size_t wn, double *real, size_t rn, uint8_t *out, size_t on)
{
    eta_term t[ETA_TERMS];
    int k = eta_terms(c(q, n), t);
    size_t at = 0;
    if (wn < ETA_TERMS || rn < 2 * ETA_TERMS) abort();
    for (int i = 0; i < k; i++) {
        what[i] = t[i].kind; real[2 * i] = t[i].lo; real[2 * i + 1] = t[i].hi;
        at = put(out, on, at, t[i].word, strlen(t[i].word));
        at = put(out, on, at, t[i].alt, strlen(t[i].alt));
    }
    return k;
}

/* ---- orders ---- */

int c_filed(const uint8_t *s, size_t n) { const char *a = c(s, n); return (int)(eta_filed(a) - a); }
size_t c_initial(const uint8_t *s, size_t n, uint8_t *out, size_t on) { if (on < 8) abort(); eta_initial(c(s, n), (char *)out); return strlen((char *)out); }
size_t c_colour(double hue, double light, uint8_t *out, size_t on) { const char *s = eta_colour(hue, light); if (on < 8) abort(); memcpy(out, s, strlen(s)); return strlen(s); }
double c_place(double hue, double light) { return eta_place(hue, light); }
int c_key_place(int key) { return eta_key_place(key); }
/* text: artist, title, id and genre of a, then of b, each with its 0. real: bpm, worth and place, whole: key, year and day of each */
int c_compare(int order, const uint8_t *text, size_t n, const double *real, size_t rn, const int32_t *whole, size_t wn)
{
    eta_sortable s[2];
    const char *t = (const char *)text;
    if (rn < 6 || wn < 6 || !n) abort();
    for (int i = 0; i < 2; i++) {
        const char *w[4];
        for (int k = 0; k < 4; k++) { w[k] = t; t += strlen(t) + 1; }
        s[i] = (eta_sortable){ .artist = w[0], .title = w[1], .id = w[2], .genre = w[3], .bpm = real[3 * i], .worth = real[3 * i + 1], .place = real[3 * i + 2],
            .key = whole[3 * i], .year = whole[3 * i + 1], .day = whole[3 * i + 2], .filed = eta_filed(w[0]) };
    }
    int r = eta_compare(order, &s[0], &s[1]);
    return (r > 0) - (r < 0);
}
void c_labels(double *all, size_t n, double length, int here) { eta_labels((eta_label *)all, (int)(n / 5), length, here); }   /* a label is five doubles */
double c_scroll(double *m, size_t n, double albums, double now)
{
    eta_momentum k = { m[0], m[1] };
    (void)n;
    double d = eta_scroll(&k, albums, now);
    m[0] = k.gone; m[1] = k.last;
    return d;
}

/* ---- titles, and albums that are one ---- */

int c_begins(const uint8_t *a, size_t n, const uint8_t *b, size_t m) { return eta_begins(c(a, n), c(b, m)); }
/* out: without disc, disc's number, without edition, without take, mastering */
void c_title(const uint8_t *s, size_t n, uint64_t *out, size_t on)
{
    const char *t = c(s, n);
    if (on < 5) abort();
    out[0] = eta_without_disc(t); out[1] = (uint64_t)eta_disc_number(t); out[2] = eta_without_edition(t); out[3] = eta_without_take(t); out[4] = eta_mastering(t);
}
size_t c_edition(const uint8_t *s, size_t n, uint8_t *out, size_t on) { eta_edition(c(s, n), (char *)out, on); return strlen((char *)out); }
void c_odd(const int32_t *track, size_t n, const int32_t *title, size_t m, int32_t *out, size_t on)
{
    eta_odd o = eta_odd_tracks(track, title, n);
    (void)m;
    if (on < 3) abort();
    out[0] = o.kind; out[1] = o.number; out[2] = o.songs;
}
int c_loose(const uint8_t *s, size_t n) { return eta_loose(c(s, n)); }

static const uint8_t *at_;
static const char *next_text(void) { const char *s = (const char *)at_; at_ += strlen(s) + 1; return s; }
static double next_real(void) { double d; memcpy(&d, at_, 8); at_ += 8; return d; }
/* all: each album's title, artist and id, each with its 0; hue, light and a byte of flags; its 432 spots if there are any; how many songs, and of each its title, seconds and track */
void c_together(const uint8_t *all, size_t n, int editions, int32_t *root, size_t count)
{
    eta_cover *a = calloc(count + 1, sizeof *a);
    (void)n;
    at_ = all;
    for (size_t i = 0; i < count; i++) {
        a[i].title = next_text(); a[i].artist = next_text(); a[i].id = next_text(); a[i].hue = next_real(); a[i].light = next_real();
        int f = *at_++;
        a[i].seen = f & 1; a[i].gone = f & 2; a[i].tagged = f & 4; a[i].loose = f & 8;
        if (f & 16) { a[i].small = at_; at_ += ETA_SPOTS; }
        a[i].count = *at_++;
        eta_content *s = calloc((size_t)a[i].count + 1, sizeof *s);
        for (int k = 0; k < a[i].count; k++) { s[k].title = next_text(); s[k].seconds = next_real(); s[k].track = (int)next_real(); }
        a[i].songs = s;
    }
    if (!eta_together_if(a, (int)count, root, editions != 0)) abort();
    for (size_t i = 0; i < count; i++) free((void *)(uintptr_t)a[i].songs);
    free(a);
}

/* ---- formats, tempo, key, colour ---- */

/* out: label, section, quality and rate, each behind its length */
size_t c_sound(const uint8_t *kind, size_t n, int rate, int bits, double *worth, size_t wn, uint8_t *out, size_t on)
{
    eta_sound f = { .rate = rate, .bits = bits, .channels = 2 };
    void (*const names[])(eta_sound, char *, size_t) = { eta_sound_label, eta_sound_section, eta_sound_quality, eta_sound_rate };
    size_t at = 0;
    if (n > 7 || wn < 1) abort();
    if (n) memcpy(f.kind, kind, n);
    for (int i = 0; i < 4; i++) { char s[40]; names[i](f, s, sizeof s); at = put(out, on, at, s, strlen(s)); }
    worth[0] = eta_sound_worth(f);
    return at;
}
int c_fits(const uint8_t *kind, size_t n, int rate, int bits, const uint8_t *v, size_t vn)
{
    eta_sound f = { .rate = rate, .bits = bits, .channels = 2 };
    if (n > 7) abort();
    if (n) memcpy(f.kind, kind, n);
    return eta_sound_fits(f, c(v, vn));
}
int c_suggests(const uint8_t *name, size_t n, const uint8_t *v, size_t vn) { return eta_sound_suggests(c(name, n), c(v, vn)); }
int c_typed(const uint8_t *v, size_t n) { return eta_sound_typed(c(v, n)); }
double c_rank(const uint8_t *v, size_t n) { return eta_sound_rank(c(v, n)); }
int c_tint(const uint8_t *v, size_t n, float *out, size_t on) { const float *t = eta_sound_tint(c(v, n)); if (on < 3) abort(); if (t) memcpy(out, t, 12); return t != NULL; }
size_t c_key_name(int key, uint8_t *out, size_t on, float *tint, size_t tn) { if (on < 4 || tn < 3) abort(); memcpy(tint, eta_key_tint(key), 12); return strlen(eta_key_name(key, (char *)out)); }
int c_frames(int n) { return eta_frames(n); }

#define P(name) c_##name
#include "hear.h"

/* ---- radio ---- */

/* `cuts`: how long each piece is; `pieces`: of each how much sound is left and whether there was a title; titles: each behind its length. The sound goes to the front of all. */
size_t c_radio(uint32_t every, uint8_t *all, size_t n, const uint32_t *cuts, size_t m, uint32_t *pieces, size_t pn, uint8_t *titles, size_t tn, uint64_t *sound, size_t sn)
{
    radio_titles t = { .every = every };
    size_t at = 0, kept = 0, out = 0;
    if (pn < 2 * m || sn < 1) abort();
    for (size_t i = 0; i < m; i++) {
        bool news;
        uint8_t *b = malloc(cuts[i] + 1u);   /* a piece of its own, as the apps give it */
        if (cuts[i] > n - at) abort();
        memcpy(b, all + at, cuts[i]);
        size_t k = radio_sound(&t, b, cuts[i], &news);
        memmove(all + kept, b, k);
        free(b);
        at += cuts[i]; kept += k;
        pieces[2 * i] = (uint32_t)k; pieces[2 * i + 1] = news;
        if (news) out = put(titles, tn, out, t.title, strlen(t.title));
    }
    sound[0] = kept;
    return out;
}
uint32_t c_wait(uint32_t tries) { return radio_wait(tries); }
void c_head(uint32_t rate, uint8_t bits, int exact, uint8_t *out, size_t on) { if (on < RADIO_HEAD) abort(); radio_head(out, rate, bits, exact != 0); }
