// SPDX-License-Identifier: MIT
/* The Windows player's tags, library, search, order and tempo: eta-library's C and windows/library.c, with the same answers as the Mac (its tests/answers.txt). */
#include "../windows/dates.h"
#include "../windows/library.h"
#include "../windows/release.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void put(keep *k, const char *path, const char *title, const char *artist, const char *album, const char *genre, int year, double bpm, sound f)
{
    tags t = { .title = (char *)title, .artist = (char *)artist, .album = (char *)album, .genre = (char *)genre, .year = year, .bpm = bpm, .seconds = 200, .f = f };
    keep_put(k, song_new(path, 5, &t, false));
}
static const sound CD = { "FLAC", 44100, 16, 2 }, HI = { "FLAC", 96000, 24, 2 }, DS = { "DSF", 2822400, 1, 2 };
static keep some(void)
{
    keep k = { 0 };
    keep_add(&k, "M:\\a");
    put(&k, "M:\\a\\blue\\1.flac", "North Window", "Odalys Verne", "Harbour of Blue", "Jazz", 1959, 136, HI);
    put(&k, "M:\\a\\blue\\2.flac", "Blue Shift", "Odalys Verne", "Harbour of Blue", "jazz", 1959, 60, HI);
    put(&k, "M:\\a\\disco\\CD 1\\1.flac", "Parallax", "Copper Fable", "Ultramarine", "House; Pop", 2001, 123, CD);
    put(&k, "M:\\a\\disco\\CD 2\\1.flac", "Undertow", "Copper Fable", "Ultramarine", "House", 2001, 0, CD);
    put(&k, "M:\\a\\bj\\1.dsf", "T\xC3\xAD" "de", "Bl\xC3\xB6ma", "Kaleido", "Electronic", 1997, 90, DS);
    put(&k, "M:\\away\\1.flac", "Hidden", "Nobody", "Gone", "", 0, 0, CD);
    char id[200];
    for (size_t i = 0; i < k.songs.cap; i++) if (k.songs.k[i]) { const song *s = k.songs.v[i]; album_id(s, id, sizeof id); keep_look(&k, id, !strcmp(s->album, "Ultramarine") ? (look){ 0.6, 0.4, true } : !strcmp(s->album, "Kaleido") ? (look){ 0, 0.5, true } : (look){ -1, 0.1, true }, NULL); }
    return k;
}
static void end(keep *k)
{
    for (size_t i = 0; i < k->songs.cap; i++) if (k->songs.k[i]) song_drop(k->songs.v[i]);
    for (size_t i = 0; i < k->looks.cap; i++) if (k->looks.k[i]) free(k->looks.v[i]);
    for (int i = 0; i < k->nfolders; i++) free(k->folders[i]);
    free(k->folders); map_free(&k->songs); map_free(&k->looks);
    *k = (keep){ 0 };
}
static const char *names(const char *q, const shelf *s, order o)
{
    static char out[300];
    album **row;
    search f = search_parse(q);
    int n = search_row(&f, s, o, &row);
    out[0] = 0;
    for (int i = 0; i < n; i++) snprintf(out + strlen(out), sizeof out - strlen(out), "%s%s", i ? "|" : "", row[i]->title);
    free(row);
    return out;
}
static bool not_gone(const song *s, void *arg) { (void)arg; return strcmp(s->title, "Hidden") != 0; }

static void test_odd(void)   /* the album's folder without "CD 1"; another sum with other tags; loose songs say nothing */
{
    static const char *const DIR[] = { "good", "high\\CD 1", "same", "loose" }, *const ALBUM[] = { "Good", "High", "Same", "" }, *const TITLE[4][3] = { { "Dawn", "Noon", "Dusk" }, { "Salt", "Pepper", "Thyme" }, { "Oak", "Birch", "Elm" }, { "Red", "Green", "Blue" } };
    keep k = { 0 };
    char p[60], dir[300] = "";
    uint64_t mark = 0, was;
    keep_add(&k, "M:\\a");
    for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) {
        snprintf(p, sizeof p, "M:\\a\\%s\\%d.flac", DIR[i], j);
        tags t = { .title = (char *)TITLE[i][j], .artist = "Ann", .album = (char *)ALBUM[i], .track = i == 0 ? j + 1 : i == 2 ? 1 : 1405 + j, .seconds = 200, .f = CD };
        keep_put(&k, song_new(p, 5, &t, false));
    }
    shelf *s = shelf_make(&k, true, NULL, NULL);
    assert(s->n == 4);
    for (int i = 0; i < s->n; i++) {
        eta_odd o = album_odd(&s->a[i], dir, sizeof dir, &mark);
        const char *t = s->a[i].title;
        assert(o.kind == (!strcmp(t, "High") ? ETA_ODD_HIGH : !strcmp(t, "Same") ? ETA_ODD_SAME : ETA_ODD_NOT));
        if (o.kind == ETA_ODD_SAME) assert(o.songs == 3 && o.number == 1);
        if (o.kind != ETA_ODD_HIGH) continue;
        assert(o.number == 1407 && !strcmp(dir, "M:\\a\\high"));
        was = mark; album_odd(&s->a[i], dir, sizeof dir, &mark); assert(mark == was);
        song *x = s->a[i].songs[0]; s->a[i].songs[0] = s->a[i].songs[2]; s->a[i].songs[2] = x;
        album_odd(&s->a[i], dir, sizeof dir, &mark); assert(mark == was);   /* in another order too */
        s->a[i].songs[0]->track++; album_odd(&s->a[i], dir, sizeof dir, &mark); assert(mark != was);
    }
    shelf_free(s); end(&k);
}
static void test_library(void)
{
    keep k = some();
    shelf *s = shelf_make(&k, true, NULL, NULL);
    assert(s->n == 3);
    assert(!strcmp(names("", s, BY_TEMPO), "Kaleido|Ultramarine|Harbour of Blue") && !strcmp(names("", s, BY_COLOUR), "Kaleido|Ultramarine|Harbour of Blue"));
    assert(!strcmp(names("", s, BY_FORMAT), "Kaleido|Harbour of Blue|Ultramarine") && !strcmp(names("", s, BY_GENRE), "Kaleido|Ultramarine|Harbour of Blue"));
    assert(!strcmp(names("blue", s, BY_TEMPO), "Ultramarine|Harbour of Blue"));   /* blue covers first, then names */
    assert(!strcmp(names("color:blue ", s, BY_TEMPO), "Ultramarine|Harbour of Blue") && !strcmp(names("color:bl", s, BY_TEMPO), "Ultramarine|Harbour of Blue"));   /* black too */
    assert(!strcmp(names("bloma", s, BY_TEMPO), "Kaleido") && !strcmp(names("BL\xC3\x96MA tide", s, BY_TEMPO), "Kaleido"));
    assert(!strcmp(names("ultramairne", s, BY_TEMPO), "Ultramarine") && !strcmp(names("xyzzyxyz", s, BY_TEMPO), ""));   /* two letters off; nothing */
    assert(!strcmp(names("artist:\"=odalys verne\" ", s, BY_TEMPO), "Harbour of Blue") && !strcmp(names("artist:\"=odalys\" ", s, BY_TEMPO), "") && !strcmp(names("artist:odalys", s, BY_TEMPO), "Harbour of Blue"));
    assert(!strcmp(names("bpm:<100", s, BY_TEMPO), "Kaleido|Harbour of Blue") && !strcmp(names("bpm:120-126", s, BY_TEMPO), "Ultramarine") && !strcmp(names("bpm:124", s, BY_TEMPO), "Ultramarine") && !strcmp(names("year:1950-1999", s, BY_TEMPO), "Kaleido|Harbour of Blue"));
    assert(!strcmp(names("format:dsd", s, BY_TEMPO), "Kaleido") && !strcmp(names("format:hires", s, BY_TEMPO), "Harbour of Blue") && !strcmp(names("format:flac", s, BY_FORMAT), "Harbour of Blue|Ultramarine"));
    assert(!strcmp(names("bpm:", s, BY_TEMPO), "Kaleido|Ultramarine|Harbour of Blue"));
    for (int i = 0; i < s->n; i++) if (!strcmp(s->a[i].title, "Ultramarine")) assert(s->a[i].n == 2 && s->a[i].bpm == 123 && !strcmp(s->a[i].genre, "House") && !strcmp(s->a[i].format, "44.1 kHz / 16-bit"));

    hint h[40];
    int n = search_hints("", s, BY_TEMPO, h, 40);
    assert(n == 6 && !strcmp(h[0].query, "color:"));
    n = search_hints("odalys form", s, BY_TEMPO, h, 40); assert(n == 1 && !strcmp(h[0].query, "odalys format:"));
    static const char *const TYPED[] = { "odalys v", "Odalys Verne", "odalysverne", "overne", "odlys verne", "verne", "odalys verne " };
    for (size_t i = 0; i < NEL(TYPED); i++) { n = search_hints(TYPED[i], s, BY_TEMPO, h, 40); assert(n >= 1 && !strcmp(h[0].query, "artist:\"Odalys Verne\" ") && !strcmp(h[0].label, "artist:\"Odalys Verne\"") && h[0].count == 1 && h[0].note[0]); }
    n = search_hints("odalys verne north wi", s, BY_TEMPO, h, 40); assert(n == 1 && !strcmp(h[0].query, "artist:\"Odalys Verne\" north wi"));   /* it stays suggested, and what follows is kept */
    n = search_hints("artist:bloma odalys", s, BY_TEMPO, h, 40); assert(n == 0);
    n = search_hints("genre:", s, BY_TEMPO, h, 40); assert(n == 3 && h[0].count == 1 && !strcmp(h[0].query, "genre:Electronic "));
    n = search_hints("artist:oda", s, BY_TEMPO, h, 40); assert(n == 1 && !strcmp(h[0].query, "artist:\"Odalys Verne\" "));
    n = search_hints("format:", s, BY_TEMPO, h, 40); assert(n == 6 && !strcmp(h[0].label, "DSD64") && !strcmp(h[1].label, "Hi-Res") && !strcmp(h[2].label, "CD") && strstr(h[3].label, " kHz") && !strcmp(h[4].label, "44.1 kHz") && !strcmp(h[5].label, "FLAC") && h[5].count == 2);
    n = search_hints("odalys 44.1 k", s, BY_TEMPO, h, 40); assert(n == 0);
    n = search_hints("house 44.1 k", s, BY_TEMPO, h, 40); assert(n == 1 && !strcmp(h[0].query, "house format:44.1 "));   /* one word, and what stands before it stays */
    n = search_hints("color:b", s, BY_TEMPO, h, 40); assert(n == 2 && h[0].l.known);
    n = search_hints("bpm:", s, BY_TEMPO, h, 40); assert(n == 2);
    assert(search_boxes("odalys color:blue so") == 18 && search_boxes("genre:ja") == 6 && !search_boxes("odalys verne") && search_boxes("artist:\"odalys verne\" ") == 22);
    /* a full-width colon, as Chinese and Japanese keyboards type it */
    assert(search_boxes("bpm\xEF\xBC\x9A") == 6 && search_boxes("genre\xEF\xBC\x9Aja") == 8 && search_boxes("bpm\xEF\xBC\x9A" "90 a") == 9 && search_boxes("bpm\xEF\xBC\x9A" "9:0") == 6);

    for (int o = BY_COLOUR; o <= BY_KEY; o++) {
        album **row;
        search f = search_parse("");
        n = search_row(&f, s, (order)o, &row);
        strip p = strip_make(row, n, (order)o);
        for (int i = 0; i < n; i++) assert(p.at[i] >= 0 && p.at[i] <= 1 && (!i || p.at[i] >= p.at[i - 1]) && fabs(strip_place(&p, p.at[i]) - i) < 1e-9);
        strip_free(&p); free(row);
    }
    shelf *none = shelf_make(&(keep){ 0 }, true, NULL, NULL);
    assert(!none->n && !strcmp(names("x", none, BY_TEMPO), ""));
    strip p = strip_make(NULL, 0, BY_FORMAT); assert(strip_place(&p, 0.5) <= 0.01); strip_free(&p);
    shelf_free(none);

    char *text; size_t len;   /* the index: what is written is what is read, and half a file is known as one */
    FILE *f = open_memstream(&text, &len); assert(keep_save(&k, f)); fclose(f);
    keep b = { 0 };
    f = fmemopen(text, len, "rb"); assert(keep_load(&b, f)); fclose(f);
    assert(b.songs.n == 6 && b.looks.n == 4 && b.nfolders == 1);
    shelf *t = shelf_make(&b, true, NULL, NULL);
    assert(!strcmp(names("bloma", t, BY_TEMPO), "Kaleido") && !strcmp(names("blue", t, BY_TEMPO), "Ultramarine|Harbour of Blue"));
    keep_filter(&b, not_gone, NULL); assert(b.songs.n == 5 && b.looks.n == 3 && !strcmp(names("north window", t, BY_TEMPO), "Harbour of Blue"));   /* the shelf still has its songs */
    assert(!keep_add(&b, "M:\\a\\blue") && keep_add(&b, "M:\\") && b.nfolders == 1);
    end(&b); shelf_free(t);
    f = fmemopen(text, len / 2, "rb"); b = (keep){ 0 }; assert(!keep_load(&b, f)); fclose(f); end(&b); free(text);
    shelf_free(s); end(&k);
    printf("ok   library: albums, search, orders, hints, strip and index\n");
}

/* ---- albums with the same cover ---- */

static void pic(uint8_t out[THUMB], int n, int off) { for (int i = 0; i < THUMB; i++) out[i] = (uint8_t)(((unsigned)(i + 1) * 7919u ^ (unsigned)n * 104729u) * 2654435761u >> 8) % 200 + (i == 7 ? off : 0); }
/* An album in a folder of its own: its songs with a | between them. cover 0: none; off: how much one spot of it differs. */
typedef struct { const char *dir, *title, *songs; sound f; const char *artist; int cover, off, from; double longer; } alb;
static void on(keep *k, alb a)
{
    char all[200], path[300], id[600];
    uint8_t small[THUMB];
    int i = a.from ? a.from : 1;
    snprintf(all, sizeof all, "%s", a.songs);
    for (char *p = strtok(all, "|"); p; p = strtok(NULL, "|"), i++) {
        tags t = { .title = p, .artist = (char *)(a.artist ? a.artist : "Odalys"), .album = (char *)a.title, .track = i, .seconds = 200 + i + a.longer, .f = a.f };
        snprintf(path, sizeof path, "/m/%s/%d", a.dir, i);
        song *s = song_new(path, 0, &t, false);
        album_id(s, id, sizeof id);
        keep_put(k, s);
    }
    pic(small, a.cover, a.off);
    keep_look(k, id, (look){ -1, 0.5, a.cover != 0 }, a.cover ? small : NULL);
}
static bool there(const song *s, void *arg) { return !strncmp(s->path, arg, strlen(arg)); }
static shelf *one_or(bool editions, const alb *a, int n, const char *away)
{
    keep k = { 0 };
    keep_add(&k, "/m");
    for (int i = 0; i < n; i++) on(&k, a[i]);
    shelf *s = shelf_make(&k, editions, away ? there : NULL, (void *)away);
    end(&k);
    return s;
}
static const char *songs(const album *a) { static char out[300]; out[0] = 0; for (int i = 0; i < a->n; i++) snprintf(out + strlen(out), sizeof out - strlen(out), "%s%s", i ? "|" : "", a->songs[i]->title); return out; }
#define EACH(...) one_or(false, (alb[]){ __VA_ARGS__ }, (int)NEL(((alb[]){ __VA_ARGS__ })), NULL)   /* each edition by itself */
#define ONE(away, ...) one_or(true, (alb[]){ __VA_ARGS__ }, (int)NEL(((alb[]){ __VA_ARGS__ })), away)
static int count_of(shelf *s) { int n = s->n; shelf_free(s); return n; }

/* Copies in one folder: of two the one with the higher bitrate. */
static const char *files(const keep *k)
{
    static char out[200];
    shelf *s = shelf_make(k, true, NULL, NULL);
    assert(s->n == 1);
    out[0] = 0;
    for (int i = 0; i < s->a->n; i++) snprintf(out + strlen(out), sizeof out - strlen(out), "%s%s", i ? "|" : "", strrchr(s->a->songs[i]->path, '/') + 1);
    shelf_free(s);
    return out;
}
static void copy(keep *k, const char *path, const char *title, int track, int kbps, double seconds, sound f)
{
    tags t = { .title = (char *)title, .artist = "Odalys", .album = "Blue", .track = track, .kbps = kbps, .seconds = seconds, .f = f };
    keep_put(k, song_new(path, 0, &t, false));
}
static void test_copies(void)
{
    static const sound MP3 = { "MP3", 44100, 0, 2 };
    keep k = { 0 };
    keep_add(&k, "/m");
    copy(&k, "/m/f/1", "A", 1, 256, 200, MP3); copy(&k, "/m/f/1b", "\xC3\x80", 1, 320, 201, MP3); copy(&k, "/m/f/2", "B", 2, 256, 200, MP3);
    assert(!strcmp(files(&k), "1b|2"));   /* whichever comes first */
    copy(&k, "/m/f/1", "A", 1, 320, 200, MP3); copy(&k, "/m/f/1b", "A", 1, 256, 200, MP3); copy(&k, "/m/f/1c", "A", 1, 128, 200, MP3);
    assert(!strcmp(files(&k), "1|2"));
    end(&k); keep_add(&k, "/m");
    /* not another song, length, number or format, nor without a number, nor on another disc */
    copy(&k, "/m/f/1", "A", 1, 256, 200, MP3); copy(&k, "/m/f/1b", "B", 1, 320, 200, MP3); copy(&k, "/m/f/1c", "A", 1, 320, 260, MP3); copy(&k, "/m/f/1d", "A", 1, 0, 200, CD);
    copy(&k, "/m/f/2", "A", 2, 320, 200, MP3); copy(&k, "/m/f/3", "C", 0, 256, 200, MP3); copy(&k, "/m/f/3b", "C", 0, 320, 200, MP3); copy(&k, "/m/f/CD 2/1", "A", 1, 320, 200, MP3);
    assert(strlen(files(&k)) == strlen("3|3b|1|1b|1c|1d|2|1"));
    end(&k);
    /* an index from before the bitrates: copies are one at once, and MP3s are read once more, but nothing lossless */
    static char OLD[] = "ETA library 1\nF\t/m\nS\t/m/a/1\tT\tA\tB\t\t\t\t5.000\t9.000\t120\t1999\t1\t0\tMP3\t44100\t0\t2\t-2\t0\nS\t/m/a/1b\tT\tA\tB\t\t\t\t5.000\t9.000\t120\t1999\t1\t0\tMP3\t44100\t0\t2\t-2\t0\nS\t/m/a/2\tU\tA\tB\t\t\t\t5.000\t9.000\t120\t1999\t2\t0\tFLAC\t44100\t16\t2\t-2\t0\nend\n";
    FILE *f = fmemopen(OLD, sizeof OLD - 1, "rb"); assert(keep_load(&k, f)); fclose(f);
    const song *a = *map_at(&k.songs, "/m/a/1", false), *b = *map_at(&k.songs, "/m/a/1b", false), *c = *map_at(&k.songs, "/m/a/2", false);
    assert(!strcmp(files(&k), "1|2") && song_lacks(a) && song_lacks(b) && !song_lacks(c));
    keep_put(&k, song_filled(a, 0, 0, 256)); keep_put(&k, song_filled(b, 0, 0, 320));
    char *text; size_t len;
    f = open_memstream(&text, &len); assert(keep_save(&k, f)); fclose(f); end(&k);
    f = fmemopen(text, len, "rb"); assert(keep_load(&k, f)); fclose(f); free(text);
    b = *map_at(&k.songs, "/m/a/1b", false);
    assert(!strcmp(files(&k), "1b|2") && b->kbps == 320 && !song_lacks(b)); end(&k);
    printf("ok   library: of two copies in a folder the better one\n");
}

static void test_same_cover(void)
{
    const alb plain = { "a", "Blue", "North Window|Stairwell", CD, .cover = 1 };
    int a, b;
    shelf *s = ONE(NULL, plain, { "b", "Blue", "North Window|Stairwell", CD, .cover = 1 }, { "c", "Blue (Deluxe)", "North Window|Stairwell|Take 2", CD, .cover = 1, .off = 25 });
    assert(s->n == 1 && !strcmp(songs(s->a), "North Window|Stairwell|Take 2") && s->a->nversions == 1);   /* each song once */
    assert(!shelf_find(s, "/m/a\nblue") && !shelf_find(s, "/m/b\nblue") && !shelf_find(s, "/m/c\nblue (deluxe)") && shelf_find(s, "/m/d\nblue") < 0);
    shelf_free(s);
    s = ONE(NULL, plain, { "d", "Blue", "North Window|Stairwell", DS, .cover = 1, .longer = 1 }, { "h", "Blue", "North Window|Stairwell", HI, .cover = 1 });   /* other formats stay, the best first, and each plays by itself */
    assert(s->n == 1 && s->a->n == 6 && s->a->nversions == 3 && s->a->versions[1] == 2 && s->a->versions[2] == 4 && s->a->songs[0]->f.bits == 1 && s->a->songs[2]->f.bits == 24 && s->a->songs[4]->f.bits == 16);
    album_version(s->a, 3, &a, &b); assert(a == 2 && b == 4);
    album_version(s->a, 5, &a, &b); assert(a == 4 && b == 6);
    album_version(s->a, 0, &a, &b); assert(a == 0 && b == 2);
    shelf_free(s);
    s = ONE(NULL, plain, { "b", "Blue", "North Window|Stairwell", CD, .cover = 1, .longer = 60 }); assert(s->n == 1 && s->a->n == 4); shelf_free(s);   /* another recording */
    s = ONE(NULL, { "a", "Blue", "North Window", .cover = 1 }, { "b", "Blue", "North Window", .cover = 1 }); assert(s->n == 1 && s->a->n == 2); shelf_free(s);   /* a format that isn't known */
    assert(count_of(ONE(NULL, { "a", "Live in Paris", "A", CD, .cover = 1 }, { "b", "Live in Tokyo", "B", CD, .cover = 1, .off = 9 })) == 2);   /* a word or two on the cover differ */
    assert(count_of(ONE(NULL, { "a", "Live in Paris", "A", CD, .cover = 1 }, { "b", "Live in Tokyo", "B", CD, .cover = 1 })) == 1);
    assert(count_of(ONE(NULL, { "a", "Volume 1", "A", CD, .cover = 1 }, { "b", "Volume 10", "B", CD, .cover = 1, .off = 9 })) == 2);
    assert(count_of(ONE(NULL, { "a", "Blue", "A", CD, .cover = 1 }, { "b", "Blue\xEF\xBC\x88" "SACD\xEF\xBC\x89", "B", CD, .cover = 1, .off = 9 })) == 1);
    assert(count_of(ONE(NULL, { "a", "Blue", "A", CD, .cover = 1 }, { "b", "Blue\xC3\xA9", "B", CD, .cover = 1, .off = 9 })) == 2);
    assert(count_of(ONE(NULL, plain, { "b", "Other", "X", CD, "Shop", .cover = 1 }, { "c", "Third", "Y", CD, "Else", .cover = 1 })) == 3);   /* the same picture on everything */
    assert(count_of(ONE(NULL, plain, { "b", "Blue", "B", CD, .cover = 2 }, { "c", "Blue", "C", CD, .cover = 0 }, { "e", "Blue", "E", CD, .cover = 0 })) == 2);   /* another cover; copies without their picture belong to the first */
    s = ONE(NULL, { "x", "Hits", "C", CD, "Z", .cover = 1, .from = 3 }, { "y", "Hits", "A", CD, "Y", .cover = 1 }, { "z", "Hits", "B", CD, "X", .cover = 1, .from = 2 });   /* a compilation in a folder for each artist */
    assert(s->n == 1 && !strcmp(songs(s->a), "A|B|C") && !strcmp(s->a->artist, "Various Artists") && s->a->nversions == 1); shelf_free(s);
    s = ONE(NULL, { "box 10", "Box", "E|F", CD, .cover = 1 }, { "box 2", "Box", "C|D", CD, .cover = 1 }, { "box 1", "Box", "A|B", CD, .cover = 1 }); assert(s->n == 1 && !strcmp(songs(s->a), "A|B|C|D|E|F")); shelf_free(s);
    s = ONE(NULL, { "a", "The Pier (Disc 1)", "A", CD, .cover = 1 }, { "b", "The Pier (Disc 2)", "B", CD, .cover = 1, .from = 2 }); assert(s->n == 1 && !strcmp(s->a->title, "The Pier")); shelf_free(s);
    s = ONE(NULL, { "a", "The Pier (Disc One)", "A|B", CD, .cover = 1 }, { "b", "The Pier (Disc Three)", "E", CD, .cover = 1 }, { "c", "The Pier (Disc Two)", "C|D", CD, .cover = 1 }); assert(s->n == 1 && !strcmp(songs(s->a), "A|B|C|D|E")); shelf_free(s);   /* by number, not A to Z */
    s = ONE(NULL, { "b", "The Pier CD1", "A|B", CD, .cover = 1, .from = 5 }, { "a", "The Pier CD2", "C|D|E", CD, .cover = 1 }); assert(s->n == 1 && s->a->nversions == 1 && !strcmp(songs(s->a), "A|B|C|D|E")); shelf_free(s);   /* though the track numbers and the folders say otherwise */
    s = ONE(NULL, { "a", "Blue (Disc 1)", "North Window|Stairwell", CD, .cover = 1 }, { "b", "Blue (Disc 2)", "North Window|Stairwell|Take 2", CD, .cover = 1 }); assert(s->n == 1 && s->a->nversions == 1 && !strcmp(songs(s->a), "North Window|Stairwell|North Window|Stairwell|Take 2")); shelf_free(s);   /* the same songs live, and more of them */
    s = ONE(NULL, { "a", "Blue", "A", CD, .cover = 1 }, { "0", "Blue (Disc 2)", "B|C", CD, .cover = 1 }); assert(s->n == 1 && !strcmp(songs(s->a), "A|B|C")); shelf_free(s);
    s = ONE(NULL, { "a", "Blue (Disc 1)", "A|B", CD, .cover = 1 }, { "b", "Blue (Disc 2)", "C|D|E", CD, .cover = 1 }, { "c", "Blue (Disc 2)", "C|D|E", DS, .cover = 1 }, { "d", "Blue (Disc 1)", "A|B", DS, .cover = 1 });   /* discs in two formats: two versions */
    assert(s->n == 1 && s->a->nversions == 2 && s->a->versions[1] == 5 && s->a->songs[0]->f.bits == 1 && s->a->songs[5]->f.bits == 16 && !strcmp(songs(s->a), "A|B|C|D|E|A|B|C|D|E")); shelf_free(s);
    s = ONE(NULL, { "box/cd 10", "Box", "E", CD, .cover = 1 }, { "box/cd 2", "Box", "C|D", CD, .cover = 1 }, { "box/cd 1", "Box", "A|B", CD, .cover = 1 }); assert(s->n == 1 && !strcmp(songs(s->a), "A|B|C|D|E")); shelf_free(s);   /* only the folders say it */
    s = ONE(NULL, { "x/cd 2", "Box", "B|C", CD, .cover = 1 }, { "y/cd 1", "Box", "A", CD, .cover = 1, .from = 9 }); assert(s->n == 1 && !strcmp(songs(s->a), "A|B|C")); shelf_free(s);
    s = ONE(NULL, { "x/Disc 2", "Box", "A|B", CD, .cover = 1 }, { "y", "Box", "M|N", CD, .cover = 1, .from = 13 }); assert(s->n == 1 && !strcmp(songs(s->a), "A|B|M|N")); shelf_free(s);   /* the rest of disc 2, in a folder without a number */
    s = ONE(NULL, { "x/Disc 2", "Box", "C|D", CD, .cover = 1 }, { "y", "Box", "A|B", CD, .cover = 1 }); assert(s->n == 1 && !strcmp(songs(s->a), "A|B|C|D")); shelf_free(s);   /* the same track numbers: disc 1 */
    s = ONE(NULL, { "a", "Blue (Mono)", "A", CD, .cover = 1 }, { "b", "Blue (Stereo)", "A", CD, .cover = 1 }); assert(s->n == 1 && s->a->n == 2); shelf_free(s);   /* not the same recording */
    s = ONE("/m/a", plain, { "b", "Blue", "North Window|Stairwell", CD, .cover = 1 }); assert(s->n == 1 && s->a->n == 2 && !strncmp(s->a->songs[0]->path, "/m/b", 4)); shelf_free(s);   /* of two the one that can be read now */

    keep k = { 0 };   /* ten thousand albums of one artist */
    keep_add(&k, "/m");
    for (int i = 0; i < 10000; i++) { char d[20], t[20]; snprintf(d, sizeof d, "%d", i); snprintf(t, sizeof t, "T%d", i); on(&k, (alb){ d, t, "A", CD, "Same", .cover = i + 1 }); }
    clock_t at = clock();
    s = shelf_make(&k, true, NULL, NULL);
    printf("     10,000 albums of one artist: %d ms\n", (int)((double)(clock() - at) / CLOCKS_PER_SEC * 1000));
    assert(s->n == 10000 && (double)(clock() - at) / CLOCKS_PER_SEC < 10);
    shelf_free(s); end(&k);

    char *text; size_t len;   /* the small covers and the keys are kept, and an index from before them opens */
    on(&k, plain);
    keep_put(&k, song_heard(*map_at(&k.songs, "/m/a/1", false), 0, 21));
    keep_add(&k, "/m");
    FILE *f = open_memstream(&text, &len); assert(keep_save(&k, f)); fclose(f);
    keep c = { 0 };
    f = fmemopen(text, len, "rb"); assert(keep_load(&c, f)); fclose(f); free(text);
    const sight *x = *map_at(&k.looks, "/m/a\nblue", false), *y = *map_at(&c.looks, "/m/a\nblue", false);
    assert(y->has && !memcmp(x->small, y->small, THUMB));
    int keys = 0;
    for (size_t i = 0; i < c.songs.cap; i++) if (c.songs.k[i]) { const song *g = c.songs.v[i]; keys += g->key == 21; assert(g->key == 21 || g->key == UNHEARD); }
    assert(keys == 1);
    end(&k); end(&c);
    tags t = { .title = "T", .artist = "A", .album = "B", .year = 2011, .day = 509, .original = 19690926, .seconds = 9 };   /* the original date is the one the library knows, in the search too */
    song *now = song_new("/m/r/1", 5, &t, false);
    assert(now->year == 1969 && now->day == 926 && strstr(now->text, "1969") && !strstr(now->text, "2011"));
    t.original = 20110000; song *own = song_new("/m/r/1", 5, &t, false);   /* the same year, without a day: its own says more */
    assert(own->year == 2011 && own->day == 509);
    t.original = 0; t.day = UNDATED; song *before = song_new("/m/r/1", 5, &t, false), *filled = song_filled(before, now->year, now->day, 0), *none = song_filled(before, 0, 0, 0);
    assert(before->year == 2011 && before->day == UNDATED && filled->year == 1969 && filled->day == 926 && strstr(filled->text, "1969") && none->year == 2011 && none->day == 0);
    song_drop(now); song_drop(own); song_drop(before); song_drop(none);
    k = (keep){ 0 }; keep_add(&k, "/m"); keep_put(&k, filled);
    put(&k, "/m/s/1", "x", "C", "Later", "Jazz", 1960, 0, (sound){ "FLAC", 44100, 16, 2 }); put(&k, "/m/t/1", "x", "D", "Next", "Jazz", 1970, 0, (sound){ "FLAC", 44100, 16, 2 }); put(&k, "/m/u/1", "x", "E", "Never", "Jazz", 0, 0, (sound){ "FLAC", 44100, 16, 2 });
    s = shelf_make(&k, true, NULL, NULL);
    assert(!strcmp(names("", s, BY_DATE), "Later|B|Next|Never") && !strcmp(names("year:1969", s, BY_DATE), "B") && !strcmp(names("year:2011", s, BY_DATE), ""));
    { search q = search_parse(""); album **row; int n = search_row(&q, s, BY_DATE, &row); strip d = strip_make(row, n, BY_DATE); char l[40];   /* decades, never a year; without a date last */
      assert(n == 4 && d.nshelves == 3 && d.from[1] == 2 && d.from[2] == 3 && !strcmp(shelf_name(BY_DATE, row[0], l, sizeof l), "1960s") && !strcmp(shelf_name(BY_DATE, row[1], l, sizeof l), "1960s") && !strcmp(shelf_name(BY_DATE, row[3], l, sizeof l), "No date"));
      strip_free(&d); free(row); }
    shelf_free(s); end(&k);
    k = (keep){ 0 }; keep_add(&k, "/m"); put(&k, "/m/v/1", "x", "F", "Short", "Jazz", 90, 0, (sound){ "FLAC", 44100, 16, 2 }); put(&k, "/m/v/2", "y", "F", "Short", "Jazz", 1991, 0, (sound){ "FLAC", 44100, 16, 2 }); put(&k, "/m/w/1", "x", "G", "Bad", "Jazz", 90, 0, (sound){ "FLAC", 44100, 16, 2 });   /* "90" is no year, in an index from before too */
    s = shelf_make(&k, true, NULL, NULL);
    for (int i = 0; i < s->n; i++) assert(s->a[i].year == (strcmp(s->a[i].title, "Bad") ? 1991 : 0));
    assert(s->n == 2 && !eta_date("90") && !eta_date("0190") && eta_date("1780") == 17800000);
    shelf_free(s); end(&k);
    static char OLD[] = "ETA library 1\nF\t/m\nS\t/m/a/1\tT\tA\tB\t\t\t\t5.000\t9.000\t120\t1999\t1\t0\tFLAC\t44100\t16\t2\nL\t/m/a\tb\t0.5\t0.5\t1\nend\n";
    f = fmemopen(OLD, sizeof OLD - 1, "rb"); c = (keep){ 0 }; assert(keep_load(&c, f)); fclose(f);
    y = *map_at(&c.looks, "/m/a\nb", false);
    assert(((song *)*map_at(&c.songs, "/m/a/1", false))->key == UNHEARD && ((song *)*map_at(&c.songs, "/m/a/1", false))->day == UNDATED && y->l.known && !y->has);
    end(&c);
    printf("ok   library: albums with the same cover are one\n");
}

/* ---- one album tag is one album, and editions of one (the cases of eta-library's library_test.swift) ---- */

static const album *titled(const shelf *s, const char *title) { for (int i = 0; i < s->n; i++) if (!strcmp(s->a[i].title, title)) return &s->a[i]; return NULL; }
static bool begins(const album *a, int n, const int *at) { if (a->nversions != n) return false; for (int i = 0; i < n; i++) if (a->versions[i] != at[i]) return false; return true; }
#define AT(a, ...) begins(a, (int)NEL(((int[]){ __VA_ARGS__ })), (int[]){ __VA_ARGS__ })
static const album *in(const shelf *s, const char *id) { int i = shelf_find(s, id); return i < 0 ? NULL : &s->a[i]; }

static void test_tags(void)
{
    static const char BLUE[] = "Slow Tide|Lanterns", FOUR[] = "A|B|C|D";
    const alb plain = { "a", "Blue", BLUE, CD, .cover = 1 };
    shelf *s;
    assert(count_of(ONE(NULL, plain, { "b", "Blue", "Slow Tide|Lanterns|Take 2", CD, .cover = 2 })) == 1 && count_of(ONE(NULL, plain, { "b", "Blue", "X", CD, .cover = 2, .from = 3 })) == 1);   /* another cover, but the same songs or the missing ones */
    assert(count_of(ONE(NULL, { "a", "Hits", "A", CD, "Copper Fable", .cover = 1 }, { "b", "Hits", "B", CD, "Velvet Parallax", .cover = 2 })) == 2);   /* of two artists */
    assert(count_of(ONE(NULL, { "a", "Paper Moons", "A|B|C", CD, .cover = 1 }, { "b", "Paper Moons", "D|E|F", CD, .cover = 2 })) == 2);   /* the same numbers, other songs */
    assert(count_of(ONE(NULL, { "a", "Name 0", "X|Y|Z", CD, "P", .cover = 1 }, { "b", "Name 1", "X|Y|Z", CD, "Q", .cover = 2 }, { "c", "Name 2", "X|Y|Z", CD, "R", .cover = 3 })) == 1);   /* the same songs, as long */
    assert(count_of(ONE(NULL, { "a", "Name 0", "X|Y|Z", CD, "P", .cover = 1 }, { "b", "Name 1", "X|Y|Z", CD, "Q", .cover = 2, .longer = 9 })) == 2);   /* a concert with them */
    s = ONE(NULL, { "a", "Mile", "A|B|C", CD, .cover = 1 }, { "b", "Nowhere", "D|E", CD, .cover = 2 }, { "c", "Mile", "G", CD, .cover = 2, .from = 7 });   /* the tag of one and the cover of another: doesn't join the two */
    assert(s->n == 2 && in(s, "/m/a\nmile")->n == 4 && in(s, "/m/b\nnowhere")->n == 2 && in(s, "/m/c\nmile") == in(s, "/m/a\nmile")); shelf_free(s);
    for (int i = 0; i < 2; i++) {   /* a copy without its picture shows the other's, whichever comes first */
        s = ONE(NULL, plain, { i ? "0" : "c", "Blue", BLUE, CD, .cover = 0 });
        assert(s->n == 1 && s->a->n == 2 && s->a->l.known && s->a->small && !strncmp(s->a->face, "/m/a/", 5)); shelf_free(s);
    }
    s = ONE(NULL, { "h", "Small Hours", FOUR, CD, "Marlow, Edith", .cover = 1 }, { "r", "Small Hours", FOUR, HI, "Edith Marlow", .cover = 2, .longer = 4 });
    assert(s->n == 1 && !strcmp(s->a->artist, "Edith Marlow") && !strcmp(s->a->filed, "edith marlow")); shelf_free(s);
    s = ONE(NULL, { "a", "Thimble", FOUR, CD, "Rust N' Ribbons", .cover = 1 }, { "b", "Thimble", FOUR, HI, "Rust N\xE2\x80\x99 Ribbons", .cover = 1 }); assert(s->n == 1 && !strcmp(s->a->artist, "Rust N' Ribbons")); shelf_free(s);
    s = ONE(NULL, { "Box A/CD 2", "Glass Harbor", FOUR, CD, .cover = 1 }, { "Box B/CD 3", "Glass Harbor", FOUR, CD, .cover = 1 }); assert(s->n == 1 && s->a->n == 4); shelf_free(s);   /* one album in two boxes: a copy, whatever the folders' numbers */
    s = ONE(NULL, { "Box A/CD 2", "Glass Harbor", FOUR, DS, .cover = 1 }, { "Box B/CD 3", "Glass Harbor", FOUR, CD, .cover = 1 }); assert(s->n == 1 && AT(s->a, 0, 4)); shelf_free(s);   /* and another format is another version */
    s = ONE(NULL, { "a", "Volume 10 More", "C", CD, "Eighties", .cover = 0 }, { "b", "Volume 1 (1980-1982)", "A", CD, "Eighties", .cover = 0 }, { "c", "Volume 2 1982-1984", "B", CD, "Eighties", .cover = 0 });   /* a box, in order */
    assert(s->n == 1 && !strcmp(s->a->title, "Eighties") && !strcmp(songs(s->a), "A|B|C") && AT(s->a, 0)); shelf_free(s);
    s = ONE(NULL, { "a", "CD 1", "A", CD, .cover = 1 }, { "b", "CD 2", "B", CD, .cover = 1 }); assert(s->n == 1 && !strcmp(s->a->title, "CD 1")); shelf_free(s);   /* a name that is nothing else */

    /* What an album put together plays, and in which order. */
#define ST { "s", "Ultramarine [2009 Stereo Remaster]", FOUR, CD, .cover = 1 }
#define MO { "t", "Ultramarine [2009 Mono Remaster]", FOUR, CD, .cover = 2, .longer = 5 }
    s = ONE(NULL, ST, MO, { "u", "Ultramarine", FOUR, DS, .cover = 3, .longer = 9 });   /* both masterings before the plain one, though that is in DSD */
    assert(s->n == 1 && !strcmp(s->a->title, "Ultramarine") && AT(s->a, 0, 4, 8) && s->a->songs[8]->f.bits == 1); shelf_free(s);
    s = ONE(NULL, { "s", "Ultramarine", FOUR, CD, .cover = 1 }, { "t", "Ultramarine [Mono]", FOUR, CD, .cover = 2 }); assert(s->n == 1 && AT(s->a, 0, 4)); shelf_free(s);   /* mono is no copy, though it is as long */
    s = ONE(NULL, { "s", "Ultramarine", FOUR, CD, .cover = 1 }, { "t", "Ultramarine (Deluxe Edition)", "A|B|C|D|A (Mono)|B (Mono)", CD, .cover = 2 }); assert(s->n == 1 && AT(s->a, 0) && s->a->n == 6); shelf_free(s);
    s = ONE(NULL, { "s", "Ultramarine", FOUR, HI, .cover = 1 }, { "t", "Ultramarine [2009 Remaster]", "A - Remastered 2009|B - Remastered 2009|C - Remastered 2009|D - Remastered 2009", CD, .cover = 2 }); assert(s->n == 1 && AT(s->a, 0, 4)); shelf_free(s);
    s = ONE(NULL, { "s", "Ultramarine", FOUR, CD, .cover = 1 }, { "t", "Ultramarine (Bonus Disc)", "P|Q", CD, .cover = 2, .from = 5 }); assert(s->n == 1 && !strcmp(s->a->title, "Ultramarine") && AT(s->a, 0) && !strcmp(songs(s->a), "A|B|C|D|P|Q")); shelf_free(s);
    s = ONE(NULL, { "t", "Ultramarine (Live)", "A (Live)|B (Live)|C (Live)|D (Live)", HI, .cover = 2, .longer = 60 }, ST, { "u", "Ultramarine (2022 Mix)", FOUR, CD, .cover = 3 });   /* a concert and a special mix come after it */
    assert(s->n == 1 && !strcmp(s->a->title, "Ultramarine") && AT(s->a, 0, 4, 8) && !strncmp(s->a->songs[0]->path, "/m/s/", 5)); shelf_free(s);
    s = ONE(NULL, { "s", "Ultramarine", FOUR, CD, .cover = 1 }, { "t", "Ultramarine Live", FOUR, HI, .cover = 2, .longer = 60 }); assert(s->n == 1 && AT(s->a, 0, 4) && !strcmp(s->a->songs[0]->album, "Ultramarine")); shelf_free(s);
    s = ONE(NULL, { "s", "Ultramarine", FOUR, CD, .cover = 1 }, { "t", "Ultramarine Alive", FOUR, HI, .cover = 1, .longer = 60 }); assert(s->n != 1 || strcmp(s->a->songs[0]->album, "Ultramarine")); shelf_free(s);   /* "alive" is no concert */
    assert(count_of(ONE(NULL, { "s", "Odalys", FOUR, CD, .cover = 1 }, { "t", "Odalys", "E|F|G|H", CD, .cover = 2 }, { "u", "Odalys (Deluxe Edition)", "P|Q|R", CD, .cover = 3 })) == 3);   /* only the artist's name */
    s = ONE(NULL, { "a", "Quiet Harbor", FOUR, DS, .cover = 1 }, { "b", "Quiet Harbor [2009 Remaster]", FOUR, HI, .cover = 2 }, { "c", "Quiet Harbor [MFSL]", FOUR, CD, .cover = 3 });
    assert(s->n == 1 && !strcmp(s->a->title, "Quiet Harbor") && AT(s->a, 0, 4, 8) && !strncmp(s->a->face, "/m/c/", 5) && !strncmp(s->a->songs[4]->path, "/m/b/", 5)); shelf_free(s);   /* MFSL first, with its cover, then the remaster */
    s = ONE(NULL, { "a", "Quiet Harbor", FOUR, CD, .cover = 1 }, { "MFSL/b", "Quiet Harbor", FOUR, CD, .cover = 1 }); assert(s->n == 1 && AT(s->a, 0, 4) && strstr(s->a->songs[0]->path, "MFSL")); shelf_free(s);   /* only its folder says so */
    static const char *const OTHER[] = { "Velvet Season [RM 1999]", "Velvet Season (Gold)", "Velvet Season - RCA", "Velvet Season (Black)" };
    for (size_t i = 0; i < NEL(OTHER); i++) { s = ONE(NULL, { "a", "Velvet Season", FOUR, CD, .cover = 1 }, { "b", OTHER[i], FOUR, CD, .cover = 1 }); assert(s->n == 1 && !strcmp(s->a->title, "Velvet Season") && AT(s->a, 0, 4) && !strcmp(s->a->songs[0]->album, OTHER[i])); shelf_free(s); }
    s = ONE(NULL, { "a", "Copper Fable - The Complete Lantern Recordings -1971 Copper Fable IV", FOUR, CD, .longer = 3 }, { "b", "Copper Fable IV", FOUR, CD, .cover = 2 }); assert(s->n == 1 && !strcmp(s->a->title, "Copper Fable IV") && AT(s->a, 0, 4)); shelf_free(s);
#define W "The Lanterns (Paper Album)"
    s = ONE(NULL, { "a1", W " [Disc 1] [2009 Stereo Remaster]", FOUR, CD, .cover = 1 }, { "a2", W " [Disc 2] [2009 Stereo Remaster]", "P|Q|R|S", CD, .cover = 2 }, { "b1", W " [Disc 1] [2009 Mono Remaster]", FOUR, CD, .cover = 3, .longer = 5 },
            { "b2", W " [Disc 2] [2009 Mono Remaster]", "P|Q|R|S", CD, .cover = 4, .longer = -5 }, { "c1", "Paper Album (Disk 1) [MFSL]", FOUR, HI, .cover = 0 }, { "c2", "Paper Album (Disk 2) [MFSL]", "P|Q|R|S", HI, .cover = 0 });
    assert(s->n == 1 && AT(s->a, 0, 8, 16) && !strcmp(songs(s->a), "A|B|C|D|P|Q|R|S|A|B|C|D|P|Q|R|S|A|B|C|D|P|Q|R|S"));   /* both discs of each edition together */
    for (int v = 0; v < 3; v++) for (int i = 1; i < 8; i++) assert(s->a->songs[8 * v + i]->path[3] == s->a->songs[8 * v]->path[3]);
    shelf_free(s);
    keep k = { 0 };   /* a remaster stays whole, though two of its songs are as long */
    keep_add(&k, "/m"); on(&k, (alb){ "s", "Ultramarine", FOUR, CD, .cover = 1 }); on(&k, (alb){ "t", "Ultramarine [2009 Remaster]", "A|B", CD, .cover = 2 }); on(&k, (alb){ "t", "Ultramarine [2009 Remaster]", "C|D", CD, .cover = 2, .from = 3, .longer = 5 });
    s = shelf_make(&k, true, NULL, NULL); end(&k);
    assert(s->n == 1 && AT(s->a, 0, 4) && !strcmp(songs(s->a), "A|B|C|D|A|B|C|D")); shelf_free(s);
    printf("ok   library: albums with the same album tag or the same songs are one\n");
}

static const char *headings(const album *a) { static char out[2000]; char h[600]; out[0] = 0; for (int i = 0; i < a->nversions; i++) snprintf(out + strlen(out), sizeof out - strlen(out), "%s%s", i ? "|" : "", album_heading(a, a->versions[i], h, sizeof h)); return out; }
static void test_editions(void)
{
#define DOT " \xC2\xB7 "
#define CD_ "44.1 kHz / 16-bit" DOT "FLAC"
    static const char FOUR[] = "A|B|C|D";
    shelf *s = ONE(NULL, ST, MO, { "u", "Ultramarine", FOUR, DS, .cover = 3, .longer = 9 });
    assert(!strcmp(headings(s->a), CD_ DOT "Ultramarine [2009 Stereo Remaster]|" CD_ DOT "Ultramarine [2009 Mono Remaster]|DSD64")); shelf_free(s);   /* the masterings by name, the plain one by its format */
    s = ONE(NULL, { "a", "Velvet Season", FOUR, CD, .cover = 1 }, { "b", "Velvet Season - RCA", FOUR, CD, .cover = 1 }); assert(!strcmp(headings(s->a), CD_ DOT "Velvet Season - RCA|" CD_ DOT "Velvet Season")); shelf_free(s);   /* both by name in the same format */
    s = ONE(NULL, { "a", "Quiet Harbor", FOUR, DS, .cover = 1 }, { "MFSL/b", "Quiet Harbor", FOUR, CD, .cover = 1 }); assert(!strcmp(headings(s->a), CD_ DOT "MFSL|DSD64")); shelf_free(s);
    char cut[8]; s = ONE(NULL, ST, MO); assert(strlen(album_heading(s->a, 0, cut, sizeof cut)) < sizeof cut); shelf_free(s);

    s = EACH(ST, MO, { "u", "Ultramarine", FOUR, DS, .cover = 1, .longer = 1 }, { "v", "Ultramarine", FOUR, CD, .cover = 1 });   /* each by itself, with its formats */
    assert(s->n == 3 && titled(s, "Ultramarine") && titled(s, "Ultramarine")->nversions == 2 && in(s, "/m/u\nultramarine") == in(s, "/m/v\nultramarine") && titled(s, "Ultramarine [2009 Mono Remaster]") && titled(s, "Ultramarine [2009 Stereo Remaster]"));
    shelf *all = ONE(NULL, ST, MO, { "u", "Ultramarine", FOUR, DS, .cover = 1, .longer = 1 }, { "v", "Ultramarine", FOUR, CD, .cover = 1 });
    assert(all->n == 1);
    for (int i = 0; i < s->n; i++) assert(shelf_find(all, s->a[i].id) == 0);   /* the switch stays where you are, there and back */
    assert(in(s, all->a->id)); shelf_free(all); shelf_free(s);
    assert(count_of(EACH({ "t", "Ultramarine (Live)", "A (Live)|B (Live)|C (Live)|D (Live)", HI, .cover = 2, .longer = 60 }, ST, { "u", "Ultramarine (2022 Mix)", FOUR, CD, .cover = 3 })) == 3);
    s = EACH({ "a1", W " [Disc 1] [2009 Stereo Remaster]", FOUR, CD, .cover = 1 }, { "a2", W " [Disc 2] [2009 Stereo Remaster]", "P|Q|R|S", CD, .cover = 2 }, { "b1", W " [Disc 1] [2009 Mono Remaster]", FOUR, CD, .cover = 3, .longer = 5 },
             { "b2", W " [Disc 2] [2009 Mono Remaster]", "P|Q|R|S", CD, .cover = 4, .longer = -5 }, { "c1", "Paper Album (Disk 1) [MFSL]", FOUR, HI, .cover = 0 }, { "c2", "Paper Album (Disk 2) [MFSL]", "P|Q|R|S", HI, .cover = 0 });
    assert(s->n == 3 && titled(s, W " [2009 Mono Remaster]") && titled(s, W " [2009 Stereo Remaster]") && titled(s, "Paper Album [MFSL]") && titled(s, "Paper Album [MFSL]")->n == 8); shelf_free(s);   /* the discs of one edition keep its name */
    printf("ok   library: editions of an album are one, each by name, or each by itself\n");
}

/* A song that plays and isn't listed itself: 1 if the one that stands for it has its title and length, 0 if not, -1 without one. */
static int plays(const shelf *s, const char *dir, const char *title, sound f, const char *artist, double seconds)
{
    char path[200];
    snprintf(path, sizeof path, "/m/%s/9", dir);
    song *t = song_new(path, 0, &(tags){ .title = (char *)title, .artist = (char *)artist, .seconds = seconds, .f = f }, false);
    int j = -1, i = shelf_song(s, t, &j);
    bool is = i >= 0 && j >= 0 && j < s->a[i].n && !strcmp(s->a[i].songs[j]->title, title) && fabs(s->a[i].songs[j]->seconds - seconds) <= 2;
    song_drop(t);
    return i < 0 ? -1 : is ? 1 : 0;
}
static void test_singles(void)
{
#define BELLS { "VoltAmp/Back", "Back", "Tin Bells|Back by Dusk", CD, "Volt/Amp", .cover = 1 }
#define STRAY(artist_, f_, longer_) { "Unsorted/Missing tags/x", "", "Back by Dusk", f_, artist_, .longer = longer_ }
    static const char S[] = "\nSingles";
    shelf *s = ONE(NULL, { "Unsorted/Mixes/F01", "Fever", "A", CD, "P", .cover = 1 }, { "Unsorted/Mixes/F02", "Fever", "B", CD, "Q", .cover = 2 }, { "Unsorted/Mixes/F01/x", "", "C|D|E", CD, "R", .cover = 0 },
                   { "Unsorted/Loose songs", "Alone", "F", CD, "A", .cover = 3 }, { "Artist/Single", "Single", "G", CD, .cover = 4 });
    assert(s->n == 3 && titled(s, "Fever")->n == 2);   /* songs of a mix with one album tag are one album, whatever the artist */
    const album *a = in(s, S);
    assert(a && album_singles(a) && !strcmp(a->title, "Singles") && !strcmp(a->artist, "Various Artists") && !strcmp(songs(a), "F|C|D|E") && a->nversions == 1 && a->l.known && !strcmp(a->face, a->songs[0]->path));   /* by artist */
    assert(in(s, "/m/Unsorted/Loose songs\nalone") == a && in(s, "/m/Unsorted/Mixes/F01/x\n") == a && !album_singles(in(s, "/m/Artist/Single\nsingle")));   /* a single in its artist's folder isn't loose */
    static const order ALL[] = { BY_COLOUR, BY_TEMPO, BY_GENRE, BY_FORMAT, BY_BOTH, BY_KEY, BY_ARTIST, BY_DATE };
    for (size_t i = 0; i < NEL(ALL); i++) {
        album **row; char l[600];
        search f = search_parse("");
        int n = search_row(&f, s, ALL[i], &row);
        strip p = strip_make(row, n, ALL[i]);
        assert(n == 3 && album_singles(row[2]));   /* at the end in every order, in a section of its own */
        if (ALL[i] != BY_COLOUR) assert(p.from[p.nshelves - 1] == 2 && !strcmp(shelf_name(ALL[i], row[2], l, sizeof l), "Singles"));
        strip_free(&p); free(row);
    }
    shelf_free(s);
    s = ONE(NULL, BELLS, STRAY("", CD, 2)); assert(s->n == 1 && s->a->n == 2 && in(s, "/m/Unsorted/Missing tags/x\n") == s->a); shelf_free(s);   /* an album has it: it stands behind that one */
    s = ONE(NULL, BELLS, STRAY("Volt/Amp", CD, 2)); assert(s->n == 1 && s->a->n == 2); shelf_free(s);
    s = ONE(NULL, { "VoltAmp/Back", "Back", "Tin Bells|Back by Dusk", HI, "Volt/Amp", .cover = 1 }, STRAY("", CD, 1)); assert(s->n == 1 && plays(s, "Unsorted/Missing tags/x", "Back by Dusk", CD, "", 202) == 1);   /* while it plays, its album is the open one: also with a better format, and without an artist tag */
    assert(plays(s, "Unsorted/Missing tags/x", "Back by Dusk", CD, "Volt/Amp", 202) == 1 && plays(s, "Unsorted/Missing tags/x", "Back by Dusk", CD, "Cover Band", 202) == -1 && plays(s, "Unsorted/Missing tags/x", "Back by Dusk", CD, "", 260) == -1); shelf_free(s);
    s = ONE(NULL, BELLS, { "Tern/Low", "Low", "Glass Pier|Ferry", CD, "Tern", .cover = 2, .longer = 20 }, { "Unsorted/Mixes/F04", "", "Back by Dusk", CD, "Volt/Amp", .longer = 1 }, { "Unsorted/Mixes/F04", "", "Ferry", CD, "Tern", .from = 2, .longer = 20 });   /* two of one folder, each behind an album of its own */
    assert(s->n == 2 && plays(s, "Unsorted/Mixes/F04", "Back by Dusk", CD, "Volt/Amp", 202) == 1 && plays(s, "Unsorted/Mixes/F04", "Ferry", CD, "Tern", 222) == 1); shelf_free(s);
    s = ONE(NULL, BELLS, STRAY("", HI, 1)); assert(s->n == 2 && in(s, S)); shelf_free(s);            /* a better copy */
    s = ONE(NULL, BELLS, STRAY("", CD, 60)); assert(s->n == 2 && in(s, S)); shelf_free(s);           /* another recording */
    s = ONE(NULL, BELLS, STRAY("Cover Band", CD, 1)); assert(s->n == 2 && in(s, S)); shelf_free(s);  /* another artist's */
    s = ONE(NULL, BELLS, { "Cover", "Cover", "Back by Dusk", CD, "Cover Band", .cover = 1, .from = 2 }, STRAY("", CD, 1)); assert(s->n == 3 && in(s, S)); shelf_free(s);   /* two artists have it */
    s = ONE(NULL, BELLS, { "Unsorted/Mixes/F03", "", "Tin Bells|Back by Dusk", CD, "Volt/Amp", .cover = 0 }); assert(s->n == 1 && in(s, "/m/Unsorted/Mixes/F03\n") == s->a); shelf_free(s);
    s = ONE(NULL, BELLS, { "Unsorted/Mixes/F03", "", "Tin Bells|Z", CD, "Volt/Amp", .cover = 0 }); a = in(s, S); assert(a && a->n == 1 && !strcmp(songs(a), "Z") && in(s, "/m/Unsorted/Mixes/F03\n") == a); shelf_free(s);   /* one is left over */
    keep k = { 0 };   /* as Windows writes a path */
    keep_add(&k, "M:\\m");
    put(&k, "M:\\m\\Unsorted\\Mixes\\1\\a.flac", "One", "P", "", "", 0, 0, CD); put(&k, "M:\\m\\Unsorted\\Mixes\\1\\b.flac", "Two", "Q", "", "", 0, 0, CD); put(&k, "M:\\m\\P\\X\\1.flac", "Three", "P", "X", "", 0, 0, CD);
    s = shelf_make(&k, true, NULL, NULL); end(&k);
    assert(s->n == 2 && in(s, S) && in(s, S)->n == 2); shelf_free(s);
    k = (keep){ 0 }; keep_add(&k, "/m");   /* the format most songs have, of a box with more than a few hundred */
    for (int i = 0; i < 260; i++) { char d[40], t[20]; snprintf(d, sizeof d, "/m/X/Box/%03d", i); snprintf(t, sizeof t, "S%d", i); put(&k, d, t, "X", "Box", "", 0, 0, i < 110 ? DS : CD); }
    s = shelf_make(&k, true, NULL, NULL); end(&k);
    assert(s->n == 1 && !strcmp(s->a->kind, "FLAC")); shelf_free(s);
    printf("ok   library: loose songs that are still alone are in Singles, at the end\n");
}

/* ---- keys, and the bar ---- */

static void keyed(keep *k, const char *id, double bpm, int n, const int *key, look l, const char *genre)
{
    char p[60];
    for (int i = 0; i < n; i++) {
        tags t = { .title = "x", .artist = (char *)"X", .album = (char *)id, .genre = (char *)genre, .bpm = bpm, .f = CD };
        snprintf(p, sizeof p, "/m/%s/%d", id, i);
        song *s = song_new(p, 0, &t, false);
        if (key) { song *h = song_heard(s, 77, key[i]); assert(h->bpm == (bpm ? bpm : 77) && h->heard == !bpm); song_drop(s); s = h; }   /* a tempo from a tag stays */
        keep_put(k, s);
    }
    snprintf(p, sizeof p, "/m/%s\n%s", id, id);
    keep_look(k, p, l, NULL);
}
static void test_bar(void)
{
    static const char *const NAME[] = { "8B", "8A", "9B", "12B", "6A", "7B" };
    static const int KEY[] = { 0, 21, 7, 4, 19, 5 };
    char w[4];
    for (int i = 0; i < 6; i++) assert(!strcmp(eta_key_name(KEY[i], w), NAME[i]));
    unsigned all = 0;
    for (int i = 0; i < 24; i++) { all |= 1u << eta_key_place(i); assert(eta_key_tint(i)[0] >= 0.5f); }
    assert(all == 0xFFFFFF);
    assert(eta_sound_tint("44.1 kHz") && eta_sound_tint("DSD64") == eta_sound_tint("DSD512") && eta_sound_tint("96 kHz") != eta_sound_tint("192 kHz") && !eta_sound_tint("MP3") && !eta_sound_tint(""));

    keep k = { 0 };
    const look no = { 0 };
    keep_add(&k, "/m");
    keyed(&k, "a", 121, 1, (int[]){ NO_KEY }, no, ""); keyed(&k, "b", 122, 1, (int[]){ 0 }, no, ""); keyed(&k, "c", 129, 1, (int[]){ 21 }, no, ""); keyed(&k, "d", 124, 1, (int[]){ 21 }, no, "");
    keyed(&k, "e", 131, 1, (int[]){ 21 }, no, ""); keyed(&k, "f", 119, 3, (int[]){ 4, 0, 4 }, no, ""); keyed(&k, "g", 0, 1, NULL, no, "");
    shelf *s = shelf_make(&k, true, NULL, NULL);
    assert(!strcmp(names("", s, BY_TEMPO), "f|d|c|b|a|e|g"));   /* in each 10 BPM round the wheel, then slow to fast, no key last */
    album **row;
    search f = search_parse("");
    int n = search_row(&f, s, BY_TEMPO, &row);
    assert(row[0]->key == 4 && row[4]->key == NO_KEY);
    strip p = strip_make(row, n, BY_TEMPO);
    assert(p.nshelves == 4 && p.from[1] == 1 && p.from[2] == 5 && p.from[3] == 6 && p.from[4] == 7);   /* each 10 BPM as long as it has albums */
    assert(fabs(p.at[0] - 0.5 / 7) < 1e-9 && strip_album(&p, -1) == 0 && strip_album(&p, 2) == 6 && strip_album(&p, 0.5) == 3);
    strip_free(&p); free(row); shelf_free(s); end(&k);

    keep_add(&k, "/m");
    keyed(&k, "a", 0, 1, NULL, (look){ 0.6, 0, true }, "Rock"); keyed(&k, "b", 0, 1, NULL, (look){ -1, 0, true }, "Jazz"); keyed(&k, "c", 0, 1, NULL, (look){ 0.3, 0, true }, "Jazz");
    keyed(&k, "d", 0, 1, NULL, (look){ 0.1, 0, true }, "Rock"); keyed(&k, "e", 0, 1, NULL, (look){ 0, 0, true }, "Jazz");
    s = shelf_make(&k, true, NULL, NULL);
    assert(!strcmp(names("", s, BY_GENRE), "e|c|b|d|a"));   /* in each genre by colour, black last */
    shelf_free(s); end(&k);

    /* by both the genres stand apart, by key the keys; faster after 20 albums */
    keep_add(&k, "/m");
    keyed(&k, "a", 0, 1, (int[]){ 21 }, no, "Rock"); keyed(&k, "b", 0, 1, (int[]){ 0 }, no, "Jazz"); keyed(&k, "c", 0, 1, (int[]){ 21 }, no, "Jazz");
    s = shelf_make(&k, true, NULL, NULL);
    for (int o = BY_BOTH; o <= BY_KEY; o++) {
        f = search_parse("");
        n = search_row(&f, s, (order)o, &row);
        p = strip_make(row, n, (order)o);
        assert(p.nshelves == 2 && p.from[1] == 2 && p.from[2] == 3);
        strip_free(&p); free(row);
    }
    shelf_free(s); end(&k);
    printf("ok   library: orders by key and by colour, and the bar\n");
}
static void test_key(void)   /* I, IV, V, I in every one, a little out of tune */
{
    enum { N_ = 22050 * 12 };
    float *x = malloc(N_ * sizeof *x);
    static const int R[] = { 0, 5, 7, 0 };
    assert(x);
    for (int key = 0; key < 24; key++) {
        for (int i = 0; i < N_; i++) {
            double t = i / 22050.0, v = 0;
            int r = R[(int)(t / 0.75) % 4], c[] = { r - 24, r, r + (key >= 12 && r != 7 ? 3 : 4), r + 7 };
            for (int n = 0; n < 4; n++) { double f = 264.2 * pow(2, (c[n] + key % 12) / 12.0); for (int o = 1; o <= 4; o++) v += sin(2 * 3.14159265358979 * f * o * t) / (o * o); }
            x[i] = (float)(v / 8);
        }
        assert(eta_key(x, N_) == key);
    }
    memset(x, 0, N_ * sizeof *x); assert(eta_key(x, N_) == NO_KEY && eta_key(x, 2) == NO_KEY);
    free(x);
    printf("ok   library: hears all 24 keys\n");
}

/* The songs of eta-library's answers.txt, which the Mac is tested with too. */
static void test_answers(void)
{
    static const char *const O[] = { [BY_COLOUR] = "color", [BY_TEMPO] = "tempo", [BY_GENRE] = "genre", [BY_FORMAT] = "format", [BY_BOTH] = "both", [BY_KEY] = "key", [BY_ARTIST] = "artist", [BY_DATE] = "date" };
    FILE *in = fopen("eta-library/tests/answers.txt", "rb");
    keep k = { 0 };
    shelf *s = NULL;
    char line[1000], path[300];
    int asked = 0, wrong = 0;
    assert(in);
    keep_add(&k, "/m");
    while (fgets(line, sizeof line, in)) {
        char *f[16], *p = line, said[1000];
        int nf = 0;
        line[strcspn(line, "\r\n")] = 0;
        if (!*line || *line == '#') continue;
        snprintf(said, sizeof said, "%s", line);
        while (p && nf < 16) { f[nf++] = p; if ((p = strchr(p, '|'))) *p++ = 0; }
        if (nf == 16 && !strcmp(f[0], "song")) {
            tags t = { .title = f[2], .artist = f[3], .album = f[4], .album_artist = f[5], .genre = f[6], .composer = f[7], .year = eta_date(f[8]) / 10000, .day = eta_date(f[8]) % 10000, .track = atoi(f[9]), .seconds = atof(f[10]), .bpm = atof(f[11]), .f = { .rate = atoi(f[14]), .bits = atoi(f[15]), .channels = 2 } };
            snprintf(t.f.kind, sizeof t.f.kind, "%s", f[13]); snprintf(path, sizeof path, "/m/%s", f[1]);
            song *w = song_new(path, 0, &t, false), *h = song_heard(w, 0, atoi(f[12]));
            song_drop(w); keep_put(&k, h);
            continue;
        }
        if (nf == 5 && !strcmp(f[0], "cover")) { snprintf(path, sizeof path, "/m/%s\n%s", f[1], f[2]); keep_look(&k, path, (look){ atof(f[3]), atof(f[4]), true }, NULL); continue; }
        if (!s) s = shelf_make(&k, true, NULL, NULL);
        char got[600] = "";
        int o = 0;
        if (nf == 4) while (o < (int)NEL(O) && strcmp(O[o], f[1])) o++;
        assert(o < (int)NEL(O) && (nf == 4 || (nf == 3 && !strcmp(f[0], "hints"))));
        if (nf == 3) { hint h[40]; int n = search_hints(f[1], s, BY_COLOUR, h, 40); for (int i = 0; i < n; i++) snprintf(got + strlen(got), sizeof got - strlen(got), "%s%s", i ? "/" : "", h[i].label); }
        else if (!strcmp(f[0], "row")) { snprintf(got, sizeof got, "%s", names(f[2], s, (order)o)); for (char *c = got; *c; c++) if (*c == '|') *c = '/'; }
        else for (int i = 0; i < s->n; i++) if (!strcmp(s->a[i].title, f[2])) shelf_name((order)o, &s->a[i], got, sizeof got);
        asked++;
        if (strcmp(got, f[nf - 1])) { printf("FAIL %s, not %s\n", said, got); wrong++; }
    }
    fclose(in); shelf_free(s); end(&k);
    assert(asked > 40 && !wrong);
    printf("ok   library: %d answers as on the Mac\n", asked);
}

static void test_tempo(void)
{
    int n = 22050 * 40;
    float *x = calloc((size_t)n, sizeof *x);
    for (int bpm = 80; bpm <= 160; bpm += 20) {
        for (int i = 0; i < n; i++) { double beat = fmod(i / 22050.0 * bpm / 60, 1) * 60 / bpm; x[i] = (float)(exp(-beat * 40) * sin(i * 0.3) + (rand() % 100) * 1e-5); }
        assert(fabs(tempo_of(x, n) - bpm) <= 1.5);
    }
    for (int i = 0; i < n; i++) x[i] = (float)sin(i * 0.1);
    assert(!tempo_of(x, n));
    memset(x, 0, (size_t)n * sizeof *x); assert(!tempo_of(x, n) && !tempo_of(x, 100));
    free(x);
    uint8_t px[24 * 24 * 4];
    for (int i = 0; i < 24 * 24; i++) memcpy(px + 4 * i, i < 200 ? "\20\20\360\0" : "\0\0\0\0", 4);
    eta_seen l; eta_look(px, 2, &l); assert((l.hue < 0.02 || l.hue > 0.98) && !strcmp(look_name((look){ l.hue, l.light, true }), "Red"));
    memset(px, 250, sizeof px); eta_look(px, 2, &l); assert(l.hue < 0 && !strcmp(look_name((look){ l.hue, l.light, true }), "White"));
    for (int i = 0; i < 24 * 24; i++) memcpy(px + 4 * i, (uint8_t[]){ 10, 20, (uint8_t)(i % 2 ? 40 : 30), 0 }, 4);
    eta_look(px, 2, &l); assert(l.small[0] == 35 && l.small[1] == 20 && l.small[2] == 10 && l.small[THUMB - 3] == 35 && l.small[THUMB - 1] == 10);
    printf("ok   library: tempo and the covers' colours\n");
}

static int looks(void *ctx, const char *version)   /* a made-up GitHub: " <version>=<what a check finds>" for each release it has */
{
    char key[44];
    snprintf(key, sizeof key, " %s=", version);
    const char *p = strstr(ctx, key);
    return p ? atoi(p + strlen(key)) : REL_NONE;
}
static void offers(const char *has, const char *latest, const char *feed, const char *running, int want, const char *version, bool is_test)
{
    char v[40]; bool test = false;
    int found = rel_offer(latest, feed, running, looks, (void *)has, v, &test);
    if (found != want || strcmp(v, version) || test != is_test) { printf("FAIL running %s, GitHub has%s: %d \"%s\"%s\n", running, has, found, v, test ? " test" : ""); exit(1); }
}
static void test_release(void)
{
    assert(rel_older("1.2.0-beta.3", "1.2.0-beta.10") && rel_older("1.2.0-beta.10", "1.2.0") && rel_older("1.2.0", "1.10.0") && !rel_older("1.2.0", "1.2.0") && !rel_older("1.2.1", "1.2.0"));
    char v[40]; bool test;
    static const char *const FEED = "<id>tag:github.com,2008:Repository/1/v1.3.0-beta.1</id> <id>tag:github.com,2008:Repository/1/v1.2.0</id><id>tag:github.com,2008:Repository/1/v9;rm</id>";
    assert(!rel_pick("1.2.0", FEED, "1.2.0", "", v, &test) && rel_pick("1.2.0", FEED, "1.1.9", "", v, &test) && !strcmp(v, "1.2.0") && !test);
    assert(rel_pick("1.2.0", FEED, "1.2.0-beta.9", "", v, &test) && !strcmp(v, "1.3.0-beta.1") && test);   /* test versions only for who has one */
    /* the feed names v1.3.0-beta.3, a draft: its files are "not found" for everyone */
    static const char *const DRAFT = "<id>tag:github.com,2008:Repository/1/v1.3.0-beta.3</id><id>tag:github.com,2008:Repository/1/v1.3.0-beta.2</id><id>tag:github.com,2008:Repository/1/v1.3.0-beta.1</id><id>tag:github.com,2008:Repository/1/v1.2.0</id>";
    offers(" 1.3.0-beta.3=2 1.3.0-beta.2=2", "1.2.0", DRAFT, "1.3.0-beta.1", REL_NEW, "1.3.0-beta.3", true);
    offers(" 1.3.0-beta.2=2", "1.2.0", DRAFT, "1.3.0-beta.1", REL_NEW, "1.3.0-beta.2", true);
    offers(" 1.2.0=2", "1.2.0", DRAFT, "1.3.0-beta.2", REL_UP_TO_DATE, "", false);   /* only the draft is newer */
    offers(" 1.2.0=2", "1.2.0", DRAFT, "1.2.0-beta.9", REL_NEW, "1.2.0", false);      /* down to the stable one, which is no test version */
    offers(" 1.2.0=2", "1.2.0", DRAFT, "1.1.0", REL_NEW, "1.2.0", false);
    offers("", "1.2.0", DRAFT, "1.1.0", REL_UP_TO_DATE, "", false);
    offers(" 1.3.0-beta.3=3 1.3.0-beta.2=2", "1.2.0", DRAFT, "1.3.0-beta.1", REL_NO_FILE, "1.3.0-beta.3", true);   /* it is there, without a file for this PC: said, not passed over */
    offers(" 1.3.0-beta.3=4 1.3.0-beta.2=2", "1.2.0", DRAFT, "1.3.0-beta.1", REL_FAILED, "1.3.0-beta.3", true);    /* no answer isn't "not found" */
    char sum[65];
    static const char *const SUMS = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  ETA-1.2.0-macOS.pkg\r\n"
                                    "FEDCBA9876543210fedcba9876543210fedcba9876543210fedcba9876543210 *ETA-1.2.0-windows-setup.exe\n";
    char name[100];
    assert(!rel_sum(SUMS, NULL, sum, name));
    static const char *const RX = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  beta-os.img.xz\nfedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210  ../x.update\n"
                                  "aedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210  beta-os-1.3.0.update";
    assert(rel_sum(RX, NULL, sum, name) && sum[0] == 'a' && !strcmp(name, "beta-os-1.3.0.update"));
    static const char *const API = "{\"name\":\"1.3.0\",\"assets\":[{\"name\":\"x.img.xz\",\"digest\":\"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"},"
                                   "{\"name\": \"b.update\",\"digest\": \"sha256:AEDCBA9876543210fedcba9876543210fedcba9876543210fedcba9876543210\"}]}";
    assert(rel_described(API, sum, name) && !strncmp(sum, "aedc", 4) && !strcmp(name, "b.update"));
    assert(!rel_described("{\"name\":\"b.update\",\"digest\":null},{\"name\":\"c\",\"digest\":\"sha256:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\"}", sum, name));   /* another file's */
    rel_rx r = { 0 };
    rel_row w = rel_says(&r, "beta-os", "1.2.3", "failed", "1.3.0", 100, "It went back.");
    assert(!w.note[0] && !strcmp(w.button, "Check for Update") && strstr(w.title, "ETA OS 1.2.3"));   /* an older update's failure */
    r.started = true;
    w = rel_says(&r, "beta-os", "1.2.3", "failed", "1.3.0", 100, "It went back."); assert(w.red && !strcmp(w.note, "It went back."));
    w = rel_says(&r, "beta-os", "1.2.3", "sending", "1.3.0", 42, ""); assert(strstr(w.title, "1.3.0") && strstr(w.title, " 42%") && !w.button && w.busy);
    r = (rel_rx){ .getting = true }; assert(rel_begins(&r, 100)); rel_got(&r, "", 100); assert(!r.getting && rel_begins(&r, 101) && !rel_begins(&r, 105));   /* until eta-send's own status says it */
    r = (rel_rx){ .checking = true }; rel_checked(&r, REL_NEW, false, "1.3.0", "a.update", "", ""); assert(r.found == REL_NEW && !r.checking && !rel_begins(&r, 0));
    r = (rel_rx){ .started = 100 }; rel_checked(&r, REL_NEW, false, "1.3.0", "a.update", "", ""); rel_got(&r, "wait", 101); assert(!r.found && !r.error[0]);   /* a file was dropped meanwhile */
    r = (rel_rx){ .found = REL_NEW, .version = "1.3.0" };
    w = rel_says(&r, "beta-os", "1.2.3", "", "", 0, ""); assert(!strcmp(w.button, "Install") && !strcmp(w.title, "1.3.0 is available") && !w.red);
    r.found = REL_NO_FILE; w = rel_says(&r, "beta-os", "1.2.3", "", "", 0, ""); assert(strstr(w.note, "can't install it from here"));
#define SAYS(...) (w = rel_switch_says(__VA_ARGS__))
    SAYS("", "", "", "", 0, 100); assert(!w.button && !w.note[0]);   /* no ODE on the card, or an eta-send that doesn't know */
    SAYS("beta-os", "", "", "", 0, 100); assert(!w.button);   /* ODE itself runs */
    SAYS("ode-os", "", "", "", 0, 100); assert(!strcmp(w.button, "Switch to ODE") && !w.note[0]);
    SAYS("ode-os", "sending", "", "", 0, 100); assert(!w.button);   /* an update first */
    SAYS("ode-os", "", "restarting", "", 0, 100); assert(!w.button && w.busy && !strncmp(w.note, "Switching to ODE", 16));
    SAYS("ode-os", "", "failed", "x", 99, 100); assert(!w.button && w.busy);   /* just asked: that is still the one before */
    SAYS("", "", "done", "", 50, 100); assert(!strcmp(w.note, "ODE is running.") && !w.red && !w.button);
    SAYS("ode-os", "", "done", "", 0, 100); assert(!w.note[0] && w.button);   /* an older one, and back since */
    SAYS("ode-os", "", "failed", "ODE didn't start. \316\262ETA OS is running again.", 50, 100); assert(!strcmp(w.note, "ODE didn't start. \316\262ETA OS is running again.") && w.red && w.button);
    SAYS("", "", "failed", "ODE doesn't answer. Switch the receiver's power off and on: the old system comes back.", 50, 100);
    assert(!strcmp(w.note, "ETA can't reach the Pi. Open ODE's page: if it is there, ODE runs, and ETA may be switched off on it. If there is no page, switch the Pi off and on: \316\262ETA OS comes back, or ODE starts again.") && w.red);
    SAYS("ode-os", "", "failed", "The receiver doesn't answer. Check its power and the network, then try again.", 50, 100); assert(strstr(w.note, "Check its power"));   /* it was never asked */
    r = (rel_rx){ .getting = true }; SAYS("ode-os", rel_update_for_switch(&r, "done", 100), "", "", 0, 100); assert(!w.button);   /* an update is downloaded */
    r = (rel_rx){ 0 }; SAYS("ode-os", rel_update_for_switch(&r, "done", 100), "", "", 0, 100); assert(w.button);
    assert(rel_switch_runs("", 99, 100) && !rel_switch_runs("done", 90, 100) && !rel_switch_runs("", 0, 1));   /* the installer waits from the click on */
#undef SAYS
    static const char FIRST[] = "The music stops and the Pi restarts. ODE then starts every time. You can go back on ODE's page: System \342\206\222 \316\262ETA OS.";
    assert(!strcmp(rel_switch_ask(false), FIRST) && !strncmp(rel_switch_ask(true), FIRST, sizeof FIRST - 1));
    assert(!strcmp(rel_switch_ask(true) + sizeof FIRST - 1, "\n\nODE didn't come up last time. If it doesn't show up within 5 minutes, switch the Pi off and on, and \316\262ETA OS is back."));
    unsigned char front[196] = { 0 };
    assert(!rel_brings_other(front, sizeof front, sizeof front) && rel_brings_other(front, sizeof front, 180 + (16u << 20) + 1) && !rel_brings_other(front, sizeof front, 180 + (16u << 20)));
    memcpy(front + 180, "ETA-WITH-OTHER-1", 16);
    assert(rel_brings_other(front, sizeof front, sizeof front) && !rel_brings_other(front, 195, 195));
    assert(rel_repo("beta-os") && !rel_repo("lyte-os") && !rel_runs("") && !rel_runs("done") && rel_runs("writing"));
    assert(rel_setup(SUMS, "1.2.0", false, sum, name) && rel_setup(SUMS, "1.2.0", true, sum, name) && !strcmp(name, "ETA-1.2.0-windows-setup.exe") && !rel_setup(SUMS, "1.2.1", true, sum, name));   /* one installer, as up to 2.0.3 */
    static const char *const TWO = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  ETA-2.1.0-windows-setup-tester-driver.exe\nfedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210  ETA-2.1.0-windows-setup.exe\n";
    assert(rel_setup(TWO, "2.1.0", true, sum, name) && sum[0] == '0' && strstr(name, "-tester-driver.exe") && rel_setup(TWO, "2.1.0", false, sum, name) && sum[0] == 'f' && !strcmp(name, "ETA-2.1.0-windows-setup.exe"));
    assert(rel_sum(SUMS, "ETA-1.2.0-windows-setup.exe", sum, name) && !strncmp(sum, "fedcba98", 8) && !rel_sum(SUMS, "setup.exe", sum, name) && !rel_sum("12  x\n", "x", sum, name));
    printf("ok   library: which release to offer, and its checksum\n");
}

static void test_folders(void)   /* one song of each, also where a copy stands for them */
{
    static const char *const P[] = { "/m/A/2.flac", "/m/A/1.flac", "/m/Copy of A/1.flac", "/m/Copy of A/2.flac", "/m/3.flac", "/away/B/1.flac" };
    keep k = { 0 };
    int n = 0;
    keep_add(&k, "/m");
    for (size_t i = 0; i < NEL(P); i++) { tags t = { .seconds = 100, .year = 1970 }; eta_tags_from_name(P[i], &t); keep_put(&k, song_new(P[i], 1, &t, false)); eta_tags_free(&t); }
    song **s = keep_folders(&k, &n);
    bool a = false, copy = false, top = false;
    for (int i = 0; i < n; i++) { a |= !strcmp(s[i]->path, P[1]); copy |= !strcmp(s[i]->path, P[2]); top |= !strcmp(s[i]->path, P[4]); song_drop(s[i]); }
    assert(n == 3 && a && copy && top);
    free(s);
    for (size_t i = 0; i < k.songs.cap; i++) if (k.songs.k[i]) song_drop(k.songs.v[i]);
    map_free(&k.songs); free(k.folders[0]); free(k.folders);
    printf("ok   library: a song of each folder\n");
}
static void test_samples(void)
{
    char a[SAMPLE_NAME], b[SAMPLE_NAME];
    bool half;
    assert(sum_of("a", 1, 0) == 0xaf63dc4c8601ec8cu && sum_of("foobar", 6, 0) == 0x85944171f73967e8u && sum_of("bar", 3, sum_of("foo", 3, 0)) == sum_of("foobar", 6, 0));   /* FNV-1a's own examples */
    sample_name("D:\\Music\\\xe9\x9f\xb3\xe6\xa5\xbd\\1.flac", 13442868188.634, false, a);
    assert(strlen(a) == SAMPLE_NAME - 1 && sample_ours(a, &half) && !half);
    sample_name("D:\\Music\\\xe9\x9f\xb3\xe6\xa5\xbd\\1.flac", 13442868188.635, false, b); assert(strcmp(a, b));   /* changed */
    sample_name("D:\\Music\\\xe9\x9f\xb3\xe6\xa5\xbd\\2.flac", 13442868188.634, false, b); assert(strcmp(a, b));
    sample_name("D:\\Music\\\xe9\x9f\xb3\xe6\xa5\xbd\\1.flac", 13442868188.634, true, b); assert(strcmp(a, b) && sample_ours(b, &half) && !half);   /* the large one */
    assert(sample_ours("0123456789abcdef-89abcdef.new", &half) && half);
    static const char *const NOT[] = { "", "cover", "0123456789abcdef", "0123456789ABCDEF.cover", "0123456789abcde.cover", "0123456789abcdef0.cover", "0123456789abcdef.cover.bak", "0123456789abcdef.jpg",
                                       "x0123456789abcdef.cover", "0123456789abcdef-89abcde.new", "0123456789abcdef-89abcdef.cover", "0123456789abcdef.new", "0123456789abcdef-89abcdef0.new", "folder.jpg" };
    for (size_t i = 0; i < NEL(NOT); i++) assert(!sample_ours(NOT[i], &half));   /* anything else in the folder stays */
    printf("ok   library: the names of the small covers\n");
}

static void test_shared(void)   /* folders with several albums: there cover.jpg goes before the picture in a song only if it was chosen */
{
    keep k = some();
    map m = { 0 };
    shelf *s = shelf_parts(&k);
    shelf_shared(s, &m); shelf_free(s);
    assert(!m.n);   /* an album in two folders, CD 1 and CD 2, shares neither */
    put(&k, "M:\\a\\blue\\3.flac", "Ultramarine", "Copper Fable", "Ultramarine", "Jazz", 1958, 0, HI);
    put(&k, "M:\\a\\disco\\CD 2\\2.flac", "Slow Tide", "Velvet Parallax", "Northern Lines", "House", 1997, 0, CD);
    s = shelf_parts(&k);
    shelf_shared(s, &m); shelf_free(s);
    assert(m.n == 2 && map_at(&m, "M:\\a\\blue", false) && map_at(&m, "M:\\a\\disco\\CD 2", false));
    map_free(&m); end(&k);
    printf("ok   library: folders that albums share\n");
}

static void test_unlook(void)   /* an album with another cover: its look goes, and an index without it is saved and read */
{
    keep k = { 0 }, l = { 0 };
    FILE *f = tmpfile();
    keep_look(&k, "/m/a\nOne", (look){ 0.5, 0.5, true }, NULL); keep_look(&k, "/m/b\nTwo", (look){ 0.5, 0.5, true }, NULL);
    keep_unlook(&k, "/m/a\nOne"); keep_unlook(&k, "/m/c\nNone");
    assert(f && keep_save(&k, f));
    rewind(f);
    assert(keep_load(&l, f) && !map_at(&l.looks, "/m/a\nOne", false) && map_at(&l.looks, "/m/b\nTwo", false));
    fclose(f); end(&k); end(&l);
    printf("ok   library: an album with another cover is looked at again\n");
}

static bool not_d(const song *s, void *arg) { (void)arg; return strcmp(s->album, "D") != 0; }
static void test_stretch(void)   /* the albums chosen on the slab are the same ones after the library has read more, wherever they stand then */
{
    keep k = { 0 };
    keep_add(&k, "M:\\");
    put(&k, "M:\\b\\1.flac", "One", "B", "B", "", 1990, 0, CD); put(&k, "M:\\d\\1.flac", "One", "D", "D", "", 1990, 0, CD); put(&k, "M:\\e\\1.flac", "One", "E", "E", "", 1990, 0, CD); put(&k, "M:\\f\\1.flac", "One", "F", "F", "", 1990, 0, CD);
    shelf *s = shelf_make(&k, true, NULL, NULL), *t;
    album **row, **now;
    search f = search_parse("");
    int n = search_row(&f, s, BY_ARTIST, &row), shown[] = { 1, 2 }, many = 0;   /* D and E */
    assert(n == 4 && !strcmp(row[1]->title, "D") && !strcmp(row[2]->title, "E"));
    put(&k, "M:\\a\\1.flac", "One", "A", "A", "", 1990, 0, CD); put(&k, "M:\\dd\\1.flac", "One", "DD", "DD", "", 1990, 0, CD);
    t = shelf_make(&k, true, NULL, NULL);
    n = search_row(&f, t, BY_ARTIST, &now);   /* A B D DD E F */
    int *same = row_same(row, shown, 2, t, now, n, &many);
    assert(n == 6 && many == 2 && !strcmp(now[same[0]]->title, "D") && !strcmp(now[same[1]]->title, "E") && same[0] == 2 && same[1] == 4);
    assert(row_near(same, many, 0) == 0 && row_near(same, many, 2) == 0 && row_near(same, many, 4) == 1 && row_near(same, many, 5) == 1);   /* what the bubble goes to beside them */
    free(same);
    keep_filter(&k, not_d, NULL);
    free(now); shelf_free(t);
    t = shelf_make(&k, true, NULL, NULL);
    n = search_row(&f, t, BY_ARTIST, &now);
    same = row_same(row, shown, 2, t, now, n, &many); assert(many == 1 && !strcmp(now[same[0]]->title, "E")); free(same);   /* one is gone */
    same = row_same(row, shown, 1, t, now, n, &many); assert(!many); free(same);   /* all are */
    free(now); free(row); shelf_free(t); shelf_free(s); end(&k);
    printf("ok   library: the chosen stretch stays after news\n");
}

static void test_dates(void)   /* the folder is read again while the old rows still show: an answer that goes then is in none of them any more */
{
    first_out *a = calloc(1, sizeof *a), *b = calloc(1, sizeof *b);
    dated rows[] = { { .number = 1, .got = a }, { .number = 2, .got = b }, { .number = 3 } };
    void *v = a;
    strcpy(a->date, "1971"); strcpy(b->date, "1972");
    assert(can_save(&rows[0]) && can_ask(&rows[0]) && can_save(&rows[1]) && !can_save(&rows[2]) && can_ask(&rows[2]));
    answer_drop(&v, rows, 3);
    assert(!v && !can_save(&rows[0]) && !rows[0].got && can_save(&rows[1]));
    rows[1].saved = true; assert(!can_save(&rows[1]) && !can_ask(&rows[1]));   /* what is saved stays as it is in the files */
    free(b);
    printf("ok   release dates: what a row shows is there\n");
}

static album_names named(const char *folder, const char *songs, const char *by, const char *artist, const char *title)   /* songs: with | between them, all by `by` in their tags */
{
    char list[600], path[8][300];
    const char *p[8], *b[8];
    int n = 0;
    album_names a;
    snprintf(list, sizeof list, "%s", songs);
    for (char *s = strtok(list, "|"); s; s = strtok(NULL, "|"), n++) { snprintf(path[n], sizeof path[n], "%s\\%s", folder, s); p[n] = path[n]; b[n] = by; }
    album_named(folder, p, b, n, artist, title, &a);
    return a;
}
static bool is(album_names a, const char *artist, const char *title, const char *other, bool guessed) { return !strcmp(a.artist, artist) && !strcmp(a.title, title) && !strcmp(a.other, other) && a.guessed == guessed; }
static void test_names(void)   /* what Album Art searches for: the Mac's album_inside_test.swift has the same cases */
{
    assert(is(named("M:\\Glass Harbor", "Glass Harbor - Track 1.wav|Glass Harbor - Track 2.wav", "", "", ""), "Glass Harbor", "Glass Harbor", "", true));
    assert(is(named("M:\\Glass Harbor - Live In Session", "01 One.wav|02 Two.wav", "", "", ""), "Glass Harbor", "Live In Session", "Glass Harbor - Live In Session", true));
    assert(is(named("M:/x/Glass Harbor - Northern Lines [DSD64]", "01 One.dsf", "", "", ""), "Glass Harbor", "Northern Lines", "Glass Harbor - Northern Lines", true));
    assert(is(named("M:\\1976 - Paper Moons", "01 One.wav", "", "", ""), "", "Paper Moons", "", true));   /* a year is no artist */
    assert(is(named("M:\\2010- Paper Moons", "01 a.wav", "", "", ""), "", "Paper Moons", "", true));
    assert(is(named("M:\\1984", "01 a.wav", "", "", ""), "", "1984", "", true) && is(named("M:\\1973-03-04", "01 a.wav", "", "", ""), "", "1973-03-04", "", true));
    assert(is(named("M:\\Mix", "A - x.wav|B - y.wav", "", "", ""), "", "Mix", "", true));   /* songs by several */
    assert(is(named("M:\\Some Folder", "A - x.wav", "C", "S\xC3\xB6ren Vale", "Tide Tables"), "S\xC3\xB6ren Vale", "Tide Tables", "", false));   /* tags go first */
    assert(is(named("M:\\Some Folder", "A - x.wav", "C", "", "Tide Tables"), "C", "Tide Tables", "", false) && is(named("M:\\Some Folder", "A - x.wav", "", "", "Tide Tables"), "A", "Tide Tables", "", true));
    assert(is(named("M:\\Box", "CD 1\\01 a.wav|CD 1\\02 b.wav|CD 2\\01 c.wav", "", "", ""), "", "Box", "", true));   /* a disc's folder is no title */
    assert(is(named("M:\\None", "", "", "", ""), "", "None", "", true));
    assert(album_is("Blue", "blue") && album_is("Blue (Disc 1)", "Blue") && album_is("Blue CD 2", "Blue") && !album_is("Blue Harbor", "Blue") && !album_is("Blue (Live)", "Blue"));
    assert(album_is("", "") && !album_is("Blue", "") && !album_is("", "Blue"));   /* the songs without an album in a shared folder */
    printf("ok   album art: names from the files and the folder\n");
}

int main(void) { test_odd(); test_names(); test_library(); test_stretch(); test_dates(); test_shared(); test_unlook(); test_answers(); test_copies(); test_same_cover(); test_tags(); test_editions(); test_singles(); test_bar(); test_key(); test_tempo(); test_release(); test_samples(); test_folders(); }
