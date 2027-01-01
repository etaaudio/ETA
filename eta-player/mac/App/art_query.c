/* What Album Art searches MusicBrainz for (art_query.h). Words, not regular expressions: Windows has none in C. Only ASCII is looked at; other letters stay as they are.
 * SPDX-License-Identifier: MIT */
#include "art_query.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *s; size_t n; } word;

static char low(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
static bool digit(char c) { return c >= '0' && c <= '9'; }
static bool letter(char c) { c = low(c); return c >= 'a' && c <= 'z'; }
static bool is(word w, const char *t) { size_t n = strlen(t); if (w.n != n) return false; for (size_t i = 0; i < n; i++) if (low(w.s[i]) != t[i]) return false; return true; }
static bool starts(word w, const char *t) { size_t n = strlen(t); if (w.n < n) return false; for (size_t i = 0; i < n; i++) if (low(w.s[i]) != t[i]) return false; return true; }
static bool any(word w, const char *const *l) { for (; *l; l++) if (is(w, *l)) return true; return false; }
static size_t digits(word w) { size_t i = 0; while (i < w.n && digit(w.s[i])) i++; return i; }
static bool number(word w) { return w.n && digits(w) == w.n; }
static bool year(word w) { return w.n == 4 && number(w) && (w.s[0] == '1' || w.s[0] == '2'); }
/* "320kbps", "96kHz", "44.1khz", "24bit" */
static bool unit(word w, const char *u)
{
    size_t i = digits(w);
    if (!i) return false;
    if (i < w.n && w.s[i] == '.') { size_t k = i + 1; while (k < w.n && digit(w.s[k])) k++; if (k == i + 1) return false; i = k; }
    return is((word){ w.s + i, w.n - i }, u);
}
/* Without what is around a word: "(", ",", ":" */
static word bare(word w)
{
    while (w.n && strchr("([{,;:\"'", w.s[0])) w.s++, w.n--;
    while (w.n && strchr(")]},;:\"'", w.s[w.n - 1])) w.n--;
    return w;
}

static bool format(word w)   /* these say how a song was saved, never what it is called */
{
    static const char *const F[] = { "flac", "mp3", "aac", "alac", "wav", "aiff", "ape", "dsf", "dff", "sacd", "mqa", "lossless", "hires", "hi-res", "320k", NULL };
    if (any(w, F) || unit(w, "kbps") || unit(w, "khz") || unit(w, "bit") || (starts(w, "dsd") && number((word){ w.s + 3, w.n - 3 }))) return true;
    for (size_t i = 1; i + 1 < w.n; i++) if (w.s[i] == '-' || w.s[i] == '/') {   /* "24-96", "24/192", "24bit-96khz" */
        word a = { w.s, i }, b = { w.s + i + 1, w.n - i - 1 };
        bool deep = is(a, "16") || is(a, "24") || is(a, "32") || unit(a, "bit");
        size_t k = digits(b);
        return deep && k >= 2 && k <= 3 && (k == b.n || unit(b, "khz") || (b.s[k] == '.' && unit(b, "")));
    }
    return false;
}
static bool disc(word w) { return is(w, "cd") || is(w, "cds") || is(w, "disc") || is(w, "disk") || is(w, "dvd"); }
static bool disc_number(word w)   /* "CD1", "Disc02", "CD1of2" */
{
    size_t k = starts(w, "disc") || starts(w, "disk") ? 4 : starts(w, "cd") ? 2 : 0;
    if (!k || k == w.n) return false;
    word r = { w.s + k, w.n - k };
    size_t d = digits(r);
    return d && (d == r.n || (is((word){ r.s + d, 2 }, "of") && r.n > d + 2 && number((word){ r.s + d + 2, r.n - d - 2 })));
}
static bool edition(word w)   /* what comes before "Edition" */
{
    static const char *const E[] = { "deluxe", "expanded", "special", "limited", "anniversary", "collector's", "collectors", "legacy", "super", "bonus", "remastered", "japanese", "japan", "digital", NULL };
    size_t d = digits(w);
    return any(w, E) || (d && d + 2 == w.n && (is((word){ w.s + d, 2 }, "th") || is((word){ w.s + d, 2 }, "st") || is((word){ w.s + d, 2 }, "nd") || is((word){ w.s + d, 2 }, "rd")));
}
static bool capital(char c) { return c >= 'A' && c <= 'Z'; }
static bool catalog(word w)   /* "ABC-1234", "ABCD12345"; only in capitals: "Part-100" is a title */
{
    size_t i = 0, d;
    while (i < w.n && capital(w.s[i])) i++;
    if (i < 2 || i > 6) return false;
    if (i < w.n && (w.s[i] == '-' || w.s[i] == '.')) i++;
    d = digits((word){ w.s + i, w.n - i });
    return d >= 3 && (i + d == w.n || (i + d + 1 == w.n && letter(w.s[w.n - 1])));
}
static bool separator(word w) { return (w.n == 1 && strchr("-.,:;/|~+", w.s[0])) || is(w, "\xe2\x80\x93") || is(w, "\xe2\x80\x94"); }

static size_t split(char *s, word *l, size_t most)
{
    size_t n = 0;
    for (char *p = s; *p && n < most;) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        char *e = p;
        while (*e && *e != ' ' && *e != '\t') e++;
        l[n++] = (word){ p, (size_t)(e - p) };
        p = e;
    }
    return n;
}

/* What is in brackets says nothing of the album: "(Remastered 2011)", "[FLAC]", "(Disc 2)", "[2011]", "(Deluxe Edition)", "[ABC-1234]". Every word has to: "(Bonus Beats)" and "(Live 2011 Remaster)" stay. */
static bool noise(char *in)
{
    static const char *const G[] = { "web", "vinyl", "rip", "deluxe", "edition", "expanded", "anniversary", "bonus", "reissue", "explicit", "remaster", "remastered", "remasterd", "v0", "v2", "vbr", "cbr", "16bit", "24bit", NULL };
    static const char *const BESIDE[] = { "and", "&", "with", "the", "version", "album", "track", "tracks", "original", "recording", "mastering", "mono", "stereo", "audio", "tour", "uk", "us", "eu", "european", "international", NULL };   /* nothing by themselves */
    word l[64];
    size_t n = split(in, l, 64), years = 0, says = 0, beside = 0;
    if (!n) return true;
    if (n == 1 && catalog(bare(l[0]))) return true;
    if (n == 2 && l[0].n >= 2 && l[0].n <= 6 && number(l[1]) && l[1].n >= 3) { bool all = true; for (size_t i = 0; i < l[0].n; i++) all = all && capital(l[0].s[i]); if (all) return true; }   /* "ABCD 12345" */
    if (disc_number(bare(l[0])) || (n > 1 && disc(l[0]) && number(bare(l[1])))) return true;   /* "Disc 2: Live" too */
    for (size_t i = 0; i < n; i++) {
        word w = bare(l[i]);
        if (format(w) || disc(w) || disc_number(w) || any(w, G) || starts(w, "remaster")) says++;
        else if (number(w)) years++;
        else if (!w.n || any(w, BESIDE) || edition(w)) beside++;
    }
    return years == n || (says && says + years + beside == n);
}

/* "Ape", "Deluxe" and "Edition" are words of titles too. Beside another word about the format or the edition they are none: "24bit APE", "Super Deluxe", "Deluxe Edition". */
static bool also_a_title(word w) { return is(w, "ape") || is(w, "deluxe") || is(w, "edition"); }
static bool about(word w, word of) { return w.n && (format(w) || edition(w) || starts(w, "remaster") || (is(w, "edition") && !is(of, "ape"))) && !is(w, "ape"); }

#define KEPT '\1'   /* a space in brackets that stay */
void art_query(char *s)
{
    size_t len = strlen(s);
    char *b = malloc(len + 1), *was = malloc(len + 1);
    word *l = malloc((len / 2 + 2) * sizeof *l);
    bool *drop = calloc(len / 2 + 2, sizeof *drop);
    if (!b || !was || !l || !drop) { free(b); free(was); free(l); free(drop); return; }
    for (size_t i = 0; i <= len; i++) b[i] = s[i] == '_' ? ' ' : s[i];
    memcpy(was, b, len + 1);

    /* brackets first: what is between them goes as one */
    for (char *p = b; *p; p++) {
        char *open = strchr("([{", *p), close_ = open ? ")]}"[open - "([{"] : 0, *e = close_ ? strchr(p + 1, close_) : NULL;
        if (!e) continue;
        size_t n = (size_t)(e - p - 1);
        char *in = malloc(n + 1);
        if (!in) continue;
        memcpy(in, p + 1, n); in[n] = 0;
        for (char *c = in; *c; c++) if (*c == '-' && (c == in || c[-1] == ' ' || c[1] == ' ' || !c[1])) *c = ' ';   /* "(Remastered - 2011)" */
        if (noise(in)) memset(p, ' ', (size_t)(e - p + 1));
        else for (char *c = p; c < e; c++) if (*c == ' ' || *c == '\t') *c = KEPT;   /* what stays, stays whole: one word */
        free(in);
    }

    size_t n = split(b, l, len / 2 + 2);
    for (size_t i = 0; i < n; i++) {
        word w = bare(l[i]), next = i + 1 < n ? bare(l[i + 1]) : (word){ "", 0 }, before = i ? bare(l[i - 1]) : (word){ "", 0 };
        if (memchr(l[i].s, KEPT, l[i].n)) continue;
        if (also_a_title(w)) {
            if (!about(before, w) && !about(next, w)) continue;
            drop[i] = true;
            for (size_t k = i; k && edition(bare(l[k - 1])) && !is(w, "ape"); k--) drop[k - 1] = true;   /* "20th Anniversary Edition" */
        } else if (format(w) || disc_number(w)) drop[i] = true;
        else if (disc(w) && number(next)) {   /* "CD 1", "Disc 2 of 3" */
            drop[i] = drop[i + 1] = true;
            if (i + 3 < n && is(bare(l[i + 2]), "of") && number(bare(l[i + 3]))) drop[i + 2] = drop[i + 3] = true;
        } else if (starts(w, "remaster")) {
            drop[i] = true;
            if (year(next)) drop[i + 1] = true;
            if (i && year(bare(l[i - 1]))) drop[i - 1] = true;
        }
    }
    /* in front: "01 ", "01 - ", "1. ", "2011 - " */
    size_t first = 0;
    while (first < n && drop[first]) first++;
    if (first + 1 < n) {
        word w = l[first], next = l[first + 1];
        size_t d = digits(w);
        if (number(w) && d <= 3 && (w.s[0] == '0' || separator(next))) { drop[first] = true; if (separator(next)) drop[first + 1] = true; }
        else if (d && d <= 3 && d + 1 == w.n && (w.s[d] == '.' || w.s[d] == '-')) drop[first] = true;
        else if (year(w) && separator(next) && first + 2 < n) drop[first] = drop[first + 1] = true;
    }

    /* together again, one space between, no separator at either end or twice */
    char *o = s;
    bool sep = false;
    for (size_t i = 0; i < n; i++) {
        if (drop[i]) continue;
        bool is_sep = separator(l[i]);
        if (is_sep && (o == s || sep)) continue;
        if (o != s) *o++ = ' ';
        for (size_t k = 0; k < l[i].n; k++) if (l[i].s[k] != KEPT) *o++ = l[i].s[k]; else if (o > s && o[-1] != ' ') *o++ = ' ';
        sep = is_sep;
    }
    *o = 0;
    for (;;) {   /* "Glass Harbor -", "Glass Harbor," */
        size_t k = strlen(s);
        while (k && strchr(" -,:;/|", s[k - 1])) s[--k] = 0;
        if (k >= 3 && (!strcmp(s + k - 3, "\xe2\x80\x93") || !strcmp(s + k - 3, "\xe2\x80\x94"))) { s[k - 3] = 0; continue; }
        break;
    }
    if (!s[0]) {   /* only noise: then as it was, without underscores */
        char *p = was;
        while (*p == ' ') p++;
        memmove(s, p, strlen(p) + 1);
        for (size_t k = strlen(s); k && s[k - 1] == ' ';) s[--k] = 0;
    }
    free(b); free(was); free(l); free(drop);
}

void art_query_guess(const char *folder, char *artist, size_t artist_size, char *title, size_t title_size)
{
    if (artist[0] && title[0]) return;
    size_t len = strlen(folder);
    char *f = malloc(len + 1), *name, *cut;
    if (!f) return;
    memcpy(f, folder, len + 1);
    for (;;) {
        while (len && (f[len - 1] == '/' || f[len - 1] == '\\')) f[--len] = 0;
        name = f;
        for (char *c = f; *c; c++) if (*c == '/' || *c == '\\') name = c + 1;
        word w[3];
        char probe[64];
        snprintf(probe, sizeof probe, "%s", name);
        size_t n = split(probe, w, 3);
        bool is_disc = (n == 1 && disc_number(w[0])) || (n == 2 && disc(w[0]) && number(w[1]));
        if (!is_disc || name == f) break;
        name[-1] = 0; len = strlen(f);   /* "CD 1": the album is the folder above */
    }
    for (char *c = name; *c; c++) if (*c == '_') *c = ' ';
    while ((cut = strstr(name, " - ")) && cut - name <= 4 && number((word){ name, (size_t)(cut - name) })) name = cut + 3;   /* "2009 - Title", "01 - Artist - Title": no artist is called that */
    if (cut) {   /* "Artist - Title"; with an artist from the tags, only if it is the one in front */
        char by[600];
        *cut = 0;
        snprintf(by, sizeof by, "%s", name); art_query(by);
        if (!artist[0]) snprintf(artist, artist_size, "%s", by);
        bool same = strlen(by) == strlen(artist);
        for (size_t i = 0; same && by[i]; i++) same = low(by[i]) == low(artist[i]);
        if (same) name = cut + 3; else *cut = ' ';
    }
    if (!title[0]) { snprintf(title, title_size, "%s", name); art_query(title); }
    free(f);
}

typedef struct { int pictures, at; } album_pictures;
static int by_pictures(const void *a, const void *b)
{
    const album_pictures *x = a, *y = b;
    return x->pictures != y->pictures ? y->pictures - x->pictures : x->at - y->at;
}
int art_tour(const int *pictures, int n, int *order)
{
    album_pictures *l = malloc((size_t)(n > 0 ? n : 1) * sizeof *l);
    int k = 0;
    if (!l) return 0;
    for (int i = 0; i < n; i++) if (pictures[i] > 0) l[k++] = (album_pictures){ pictures[i], i };
    qsort(l, (size_t)k, sizeof *l, by_pictures);
    for (int i = 0; i < k; i++) order[i] = l[i].at;
    free(l);
    return k;
}

static int same_name(const char *a, const char *b) { while (*a && low(*a) == *b) { a++; b++; } return !*a && !*b; }
static int has_word(const char *s, const char *word)
{
    size_t i = 0;
    for (; *s; s++) { for (i = 0; word[i] && low(s[i]) == word[i]; i++) {} if (!word[i]) return 1; }
    return 0;
}
int art_rank(const char *name, int beside)
{
    static const char *const COVER[] = { "cover.jpg", "cover.png", "folder.jpg", "folder.png", "front.jpg" };
    for (int i = 0; beside && i < 5; i++) if (same_name(name, COVER[i])) return i;
    return has_word(name, "cover") || has_word(name, "front") ? 10 : 11;
}
