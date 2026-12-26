/* The Windows player's tags, library, search, order and tempo: windows/tags.c and library.c, the same answers as the Mac's eta-library. */
#include "../windows/library.h"
#include "../windows/release.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct { uint8_t b[8192]; size_t n; } buf;
static void raw(buf *o, const void *p, size_t n) { assert(o->n + n <= sizeof o->b); memcpy(o->b + o->n, p, n); o->n += n; }
static void be(buf *o, uint64_t v, int n) { while (n--) { uint8_t c = n < 8 ? (uint8_t)(v >> 8 * n) : 0; raw(o, &c, 1); } }
static void le(buf *o, uint64_t v, int n) { for (; n--; v >>= 8) { uint8_t c = (uint8_t)v; raw(o, &c, 1); } }
static bool read_it(const buf *b, const char *ext, bool pic, tags *t) { FILE *f = fmemopen((void *)b->b, b->n, "rb"); bool ok = tags_read(f, ext, pic, t); fclose(f); return ok; }

static buf flac(void)
{
    buf o = { 0 }, c = { 0 };
    raw(&o, "fLaC", 4); be(&o, 0, 1); be(&o, 34, 3); be(&o, 0x10001000, 4); be(&o, 0, 6);
    be(&o, (uint64_t)96000 << 44 | (uint64_t)1 << 41 | (uint64_t)23 << 36 | 96000 * 90, 8); be(&o, 0, 16);
    static const char *const T[] = { "TITLE=So What", "artist=Miles Davis", "ALBUM=Kind of Blue", "GENRE=Jazz; Modal", "DATE=1959-08-17", "TRACKNUMBER=1/5", "BPM=136" };
    le(&c, 4, 4); raw(&c, "test", 4); le(&c, 7, 4);
    for (int i = 0; i < 7; i++) { le(&c, strlen(T[i]), 4); raw(&c, T[i], strlen(T[i])); }
    be(&o, 4, 1); be(&o, c.n, 3); raw(&o, c.b, c.n);
    be(&o, 0x86, 1); be(&o, 32 + 9 + 4, 3); be(&o, 3, 4); be(&o, 9, 4); raw(&o, "image/png", 9); be(&o, 0, 4); be(&o, 0, 16); be(&o, 4, 4); raw(&o, "\211PNG", 4);
    return o;
}
static buf dsf(void)   /* with ID3v2.3 at its end, a title in UTF-16 */
{
    buf o = { 0 };
    raw(&o, "DSD ", 4); le(&o, 28, 8); le(&o, 0, 8); le(&o, 92, 8); raw(&o, "fmt ", 4); le(&o, 52, 8); le(&o, 1, 4); le(&o, 0, 4); le(&o, 2, 4); le(&o, 2, 4); le(&o, 11289600, 4); le(&o, 1, 4);
    le(&o, 11289600 * 10ull, 8); le(&o, 4096, 4); le(&o, 0, 4); raw(&o, "data", 4); le(&o, 12, 8);
    raw(&o, "ID3\3\0\0", 6); be(&o, 10 + 9 + 10 + 7, 4);
    raw(&o, "TIT2", 4); be(&o, 9, 4); be(&o, 0, 2); raw(&o, "\1\xFF\xFE\xC9\0t\0\xE9\0", 9);
    raw(&o, "TBPM", 4); be(&o, 7, 4); be(&o, 0, 2); raw(&o, "\0" "98\0xxx", 7);
    return o;
}
static buf wav(void)
{
    buf o = { 0 };
    raw(&o, "RIFF\0\0\0\0WAVEfmt ", 16); le(&o, 16, 4); le(&o, 1, 2); le(&o, 2, 2); le(&o, 44100, 4); le(&o, 176400, 4); le(&o, 4, 2); le(&o, 16, 2);
    raw(&o, "LIST", 4); le(&o, 4 + 8 + 6, 4); raw(&o, "INFOINAM", 8); le(&o, 5, 4); raw(&o, "Tone\0\0", 6); raw(&o, "data", 4); le(&o, 176400 * 3, 4); be(&o, 0, 8);
    return o;
}
static void box(buf *o, const char *id, const buf *in) { be(o, in->n + 8, 4); raw(o, id, 4); raw(o, in->b, in->n); }
static buf m4a(void)
{
    buf o = { 0 }, a = { 0 }, b = { 0 }, moov = { 0 };
    be(&a, 0, 4); raw(&o, "\0\0\0\14ftypM4A ", 12);
    be(&a, 0, 8); be(&a, 1000, 4); be(&a, 61500, 4); be(&a, 0, 80); box(&moov, "mvhd", &a);
    a.n = 0; be(&a, 0, 4); be(&a, 1, 4); be(&a, 72, 4); raw(&a, "alac", 4); be(&a, 0, 8); be(&a, 0, 8); be(&a, 2, 2); be(&a, 16, 2); be(&a, 0, 4); be(&a, 0, 4);
    be(&a, 36, 4); raw(&a, "alac", 4); be(&a, 0, 4); be(&a, 4096, 4); be(&a, 0, 1); be(&a, 24, 1); be(&a, 0, 3); be(&a, 2, 1); be(&a, 0, 10); be(&a, 192000, 4);
    box(&b, "stsd", &a); a.n = 0; box(&a, "stbl", &b); b.n = 0; box(&b, "minf", &a); a.n = 0; box(&a, "mdia", &b); box(&moov, "trak", &a);
    a.n = 0; be(&a, 21, 4); raw(&a, "data", 4); be(&a, 1, 4); be(&a, 0, 4); raw(&a, "Hello", 5); b.n = 0; box(&b, "\251nam", &a);
    a.n = 0; box(&a, "ilst", &b); b.n = 0; be(&b, 0, 4); raw(&b, a.b, a.n); a.n = 0; box(&a, "meta", &b); box(&moov, "udta", &a); box(&o, "moov", &moov);
    return o;
}

static void test_tags(void)
{
    tags t;
    char l[40];
    buf f = flac();
    assert(read_it(&f, "flac", true, &t) && !strcmp(t.title, "So What") && !strcmp(t.artist, "Miles Davis") && t.year == 1959 && t.track == 1 && t.bpm == 136 && t.seconds == 90);
    assert(t.f.rate == 96000 && t.f.bits == 24 && t.f.channels == 2 && t.npic == 4 && t.front && !memcmp(t.pic, "\211PNG", 4));
    sound_label(t.f, l, sizeof l); assert(!strcmp(l, "96 kHz / 24-bit"));
    tags_free(&t);
    f = dsf(); assert(read_it(&f, "dsf", false, &t) && !strcmp(t.title, "\xC3\x89t\xC3\xA9") && t.bpm == 98 && t.seconds == 10);
    sound_label(t.f, l, sizeof l); assert(!strcmp(l, "DSD256")); tags_free(&t);
    f = wav(); assert(read_it(&f, "wav", false, &t) && !strcmp(t.title, "Tone") && t.seconds == 3 && t.f.bits == 16); tags_free(&t);
    f = m4a(); assert(read_it(&f, "m4a", false, &t) && !strcmp(t.title, "Hello") && t.seconds == 61.5 && t.f.bits == 24 && t.f.rate == 192000 && !strcmp(t.f.kind, "ALAC")); tags_free(&t);
    buf all[] = { flac(), dsf(), wav(), m4a() };
    static const char *const EXT[] = { "flac", "dsf", "wav", "m4a", "mp3", "dff", "aiff" };
    srand(1);
    for (int n = 0; n < 40000; n++) {   /* damaged files: no crash, no read past what is there (the sanitizers say) */
        buf d = all[n % 4];
        for (int k = 1 + rand() % 4; k--;) d.b[(size_t)rand() % d.n] = (uint8_t)(rand() % 3 ? rand() : 0xFF);
        if (rand() % 3 == 0) d.n = 1 + (size_t)rand() % d.n;
        read_it(&d, EXT[rand() % 5 ? n % 4 : rand() % 7], true, &t); tags_free(&t);
    }
    enum { NEST = 100000, ALL = 16 + 12 * NEST };   /* boxes in boxes, 100,000 deep: no crash */
    uint8_t *nest = calloc(1, ALL);
    memcpy(nest, "\0\0\0\010ftyp", 8);
    for (int i = -1; i < NEST; i++) {
        uint8_t *b = i < 0 ? nest + 8 : nest + 16 + 12 * i;
        uint32_t len = (uint32_t)(nest + ALL - b);
        for (int k = 0; k < 4; k++) b[k] = (uint8_t)(len >> (24 - 8 * k));
        memcpy(b + 4, i < 0 ? "moov" : "meta", 4);
    }
    FILE *deep = fmemopen(nest, ALL, "rb");
    tags_read(deep, "m4a", true, &t); tags_free(&t); fclose(deep); free(nest);
    memset(&t, 0, sizeof t); tags_from_name("C:\\Music\\Pink Floyd - Animals [DSD64]\\02 - Dogs_DSD64.dsf", &t);
    assert(!strcmp(t.title, "Dogs") && !strcmp(t.artist, "Pink Floyd") && !strcmp(t.album, "Animals")); tags_free(&t);
    tags_from_name("/home/x/Downloads/Artist - Song (DSD256).dsf", &t); assert(!strcmp(t.title, "Song") && !strcmp(t.artist, "Artist") && !t.album); tags_free(&t);
    tags_from_name("C:\\Music\\X\\99 Luftballons.flac", &t); assert(!strcmp(t.title, "Luftballons") || !strcmp(t.title, "99 Luftballons")); tags_free(&t);
    printf("ok   library: tags of FLAC, DSF, WAV and M4A, and damaged files\n");
}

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
    put(&k, "M:\\a\\blue\\1.flac", "So What", "Miles Davis", "Kind of Blue", "Jazz", 1959, 136, HI);
    put(&k, "M:\\a\\blue\\2.flac", "Blue in Green", "Miles Davis", "Kind of Blue", "jazz", 1959, 60, HI);
    put(&k, "M:\\a\\disco\\CD 1\\1.flac", "One More Time", "Daft Punk", "Discovery", "House; Pop", 2001, 123, CD);
    put(&k, "M:\\a\\disco\\CD 2\\1.flac", "Aerodynamic", "Daft Punk", "Discovery", "House", 2001, 0, CD);
    put(&k, "M:\\a\\bj\\1.dsf", "J\xC3\xB3ga", "Bj\xC3\xB6rk", "Homogenic", "Electronic", 1997, 90, DS);
    put(&k, "M:\\away\\1.flac", "Hidden", "Nobody", "Gone", "", 0, 0, CD);
    char id[200];
    for (size_t i = 0; i < k.songs.cap; i++) if (k.songs.k[i]) { const song *s = k.songs.v[i]; album_id(s, id, sizeof id); keep_look(&k, id, !strcmp(s->album, "Discovery") ? (look){ 0.6, 0.4, true } : !strcmp(s->album, "Homogenic") ? (look){ 0, 0.5, true } : (look){ -1, 0.1, true }, NULL); }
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

static void test_library(void)
{
    keep k = some();
    shelf *s = shelf_make(&k, NULL, NULL);
    assert(s->n == 3);
    assert(!strcmp(names("", s, BY_TEMPO), "Homogenic|Discovery|Kind of Blue") && !strcmp(names("", s, BY_COLOUR), "Homogenic|Discovery|Kind of Blue"));
    assert(!strcmp(names("", s, BY_FORMAT), "Homogenic|Kind of Blue|Discovery") && !strcmp(names("", s, BY_GENRE), "Homogenic|Discovery|Kind of Blue"));
    assert(!strcmp(names("blue", s, BY_TEMPO), "Discovery|Kind of Blue"));   /* blue covers first, then names */
    assert(!strcmp(names("color:blue ", s, BY_TEMPO), "Discovery|Kind of Blue") && !strcmp(names("color:bl", s, BY_TEMPO), "Discovery|Kind of Blue"));   /* black too */
    assert(!strcmp(names("bjork", s, BY_TEMPO), "Homogenic") && !strcmp(names("BJ\xC3\x96RK joga", s, BY_TEMPO), "Homogenic"));
    assert(!strcmp(names("discovrey", s, BY_TEMPO), "Discovery") && !strcmp(names("xyzzyxyz", s, BY_TEMPO), ""));   /* two letters off; nothing */
    assert(!strcmp(names("artist:\"=miles davis\" ", s, BY_TEMPO), "Kind of Blue") && !strcmp(names("artist:\"=miles\" ", s, BY_TEMPO), "") && !strcmp(names("artist:miles", s, BY_TEMPO), "Kind of Blue"));
    assert(!strcmp(names("bpm:<100", s, BY_TEMPO), "Homogenic|Kind of Blue") && !strcmp(names("bpm:120-126", s, BY_TEMPO), "Discovery") && !strcmp(names("bpm:124", s, BY_TEMPO), "Discovery") && !strcmp(names("year:1950-1999", s, BY_TEMPO), "Homogenic|Kind of Blue"));
    assert(!strcmp(names("format:dsd", s, BY_TEMPO), "Homogenic") && !strcmp(names("format:hires", s, BY_TEMPO), "Kind of Blue") && !strcmp(names("format:flac", s, BY_FORMAT), "Kind of Blue|Discovery"));
    assert(!strcmp(names("bpm:", s, BY_TEMPO), "Homogenic|Discovery|Kind of Blue"));
    for (int i = 0; i < s->n; i++) if (!strcmp(s->a[i].title, "Discovery")) assert(s->a[i].n == 2 && s->a[i].bpm == 123 && !strcmp(s->a[i].genre, "House") && !strcmp(s->a[i].format, "44.1 kHz / 16-bit"));

    hint h[40];
    int n = search_hints("", s, BY_TEMPO, h, 40);
    assert(n == 6 && !strcmp(h[0].query, "color:"));
    n = search_hints("miles for", s, BY_TEMPO, h, 40); assert(n == 1 && !strcmp(h[0].query, "miles format:"));
    n = search_hints("genre:", s, BY_TEMPO, h, 40); assert(n == 3 && h[0].count == 1 && !strcmp(h[0].query, "genre:Electronic "));
    n = search_hints("artist:mil", s, BY_TEMPO, h, 40); assert(n == 1 && !strcmp(h[0].query, "artist:\"Miles Davis\" "));
    n = search_hints("format:", s, BY_TEMPO, h, 40); assert(n == 4 && !strcmp(h[0].label, "DSD64") && !strcmp(h[1].label, "Hi-Res") && !strcmp(h[3].label, "FLAC") && h[3].count == 2);
    n = search_hints("color:b", s, BY_TEMPO, h, 40); assert(n == 2 && h[0].l.known);
    n = search_hints("bpm:", s, BY_TEMPO, h, 40); assert(n == 2);
    assert(search_boxes("miles color:blue so") == 17 && search_boxes("genre:ja") == 6 && !search_boxes("miles davis") && search_boxes("artist:\"miles davis\" ") == 21);
    /* a full-width colon, as Chinese and Japanese keyboards type it */
    assert(search_boxes("bpm\xEF\xBC\x9A") == 6 && search_boxes("genre\xEF\xBC\x9Aja") == 8 && search_boxes("bpm\xEF\xBC\x9A" "90 a") == 9 && search_boxes("bpm\xEF\xBC\x9A" "9:0") == 6);

    for (int o = BY_COLOUR; o <= BY_BOTH; o++) {
        album **row;
        search f = search_parse("");
        n = search_row(&f, s, (order)o, &row);
        strip p = strip_make(row, n, (order)o);
        double u[160], v[160];
        for (int i = 0; i < n; i++) assert(p.at[i] >= 0 && p.at[i] <= 1 && (!i || p.at[i] >= p.at[i - 1]) && fabs(strip_place(&p, p.at[i]) - i) < 1e-9);
        strip_hues(&p, row, 160, u, v);
        for (int i = 0; i < 160; i++) assert(v[i] >= 0.5 && u[i] >= 0 && u[i] <= 1);
        strip_free(&p); free(row);
    }
    shelf *none = shelf_make(&(keep){ 0 }, NULL, NULL);
    assert(!none->n && !strcmp(names("x", none, BY_TEMPO), ""));
    strip p = strip_make(NULL, 0, BY_FORMAT); assert(strip_place(&p, 0.5) <= 0.01); strip_free(&p);
    shelf_free(none);

    char *text; size_t len;   /* the index: what is written is what is read, and half a file is known as one */
    FILE *f = open_memstream(&text, &len); assert(keep_save(&k, f)); fclose(f);
    keep b = { 0 };
    f = fmemopen(text, len, "rb"); assert(keep_load(&b, f)); fclose(f);
    assert(b.songs.n == 6 && b.looks.n == 4 && b.nfolders == 1);
    shelf *t = shelf_make(&b, NULL, NULL);
    assert(!strcmp(names("bjork", t, BY_TEMPO), "Homogenic") && !strcmp(names("blue", t, BY_TEMPO), "Discovery|Kind of Blue"));
    keep_filter(&b, not_gone, NULL); assert(b.songs.n == 5 && b.looks.n == 3 && !strcmp(names("so what", t, BY_TEMPO), "Kind of Blue"));   /* the shelf still has its songs */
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
        tags t = { .title = p, .artist = (char *)(a.artist ? a.artist : "Miles"), .album = (char *)a.title, .track = i, .seconds = 200 + i + a.longer, .f = a.f };
        snprintf(path, sizeof path, "/m/%s/%d", a.dir, i);
        song *s = song_new(path, 0, &t, false);
        album_id(s, id, sizeof id);
        keep_put(k, s);
    }
    pic(small, a.cover, a.off);
    keep_look(k, id, (look){ -1, 0.5, a.cover != 0 }, a.cover ? small : NULL);
}
static bool there(const song *s, void *arg) { return !strncmp(s->path, arg, strlen(arg)); }
static shelf *one(const alb *a, int n, const char *away)
{
    keep k = { 0 };
    keep_add(&k, "/m");
    for (int i = 0; i < n; i++) on(&k, a[i]);
    shelf *s = shelf_make(&k, away ? there : NULL, (void *)away);
    end(&k);
    return s;
}
static const char *songs(const album *a) { static char out[300]; out[0] = 0; for (int i = 0; i < a->n; i++) snprintf(out + strlen(out), sizeof out - strlen(out), "%s%s", i ? "|" : "", a->songs[i]->title); return out; }
#define ONE(away, ...) one((alb[]){ __VA_ARGS__ }, (int)NEL(((alb[]){ __VA_ARGS__ })), away)
static int count_of(shelf *s) { int n = s->n; shelf_free(s); return n; }

static void test_same_cover(void)
{
    const alb plain = { "a", "Blue", "So What|Freddie", CD, .cover = 1 };
    int a, b;
    shelf *s = ONE(NULL, plain, { "b", "Blue", "So What|Freddie", CD, .cover = 1 }, { "c", "Blue (Deluxe)", "So What|Freddie|Take 2", CD, .cover = 1, .off = 25 });
    assert(s->n == 1 && !strcmp(songs(s->a), "So What|Freddie|Take 2") && s->a->nversions == 1);   /* each song once */
    assert(!shelf_find(s, "/m/a\nblue") && !shelf_find(s, "/m/b\nblue") && !shelf_find(s, "/m/c\nblue (deluxe)") && shelf_find(s, "/m/d\nblue") < 0);
    shelf_free(s);
    s = ONE(NULL, plain, { "d", "Blue", "So What|Freddie", DS, .cover = 1, .longer = 1 }, { "h", "Blue", "So What|Freddie", HI, .cover = 1 });   /* other formats stay, the best first, and each plays by itself */
    assert(s->n == 1 && s->a->n == 6 && s->a->nversions == 3 && s->a->versions[1] == 2 && s->a->versions[2] == 4 && s->a->songs[0]->f.bits == 1 && s->a->songs[2]->f.bits == 24 && s->a->songs[4]->f.bits == 16);
    album_version(s->a, 3, &a, &b); assert(a == 2 && b == 4);
    album_version(s->a, 5, &a, &b); assert(a == 4 && b == 6);
    album_version(s->a, 0, &a, &b); assert(a == 0 && b == 2);
    shelf_free(s);
    s = ONE(NULL, plain, { "b", "Blue", "So What|Freddie", CD, .cover = 1, .longer = 60 }); assert(s->n == 1 && s->a->n == 4); shelf_free(s);   /* another recording */
    s = ONE(NULL, { "a", "Blue", "So What", .cover = 1 }, { "b", "Blue", "So What", .cover = 1 }); assert(s->n == 1 && s->a->n == 2); shelf_free(s);   /* a format that isn't known */
    assert(count_of(ONE(NULL, { "a", "Live in Paris", "A", CD, .cover = 1 }, { "b", "Live in Tokyo", "B", CD, .cover = 1, .off = 9 })) == 2);   /* a word or two on the cover differ */
    assert(count_of(ONE(NULL, { "a", "Live in Paris", "A", CD, .cover = 1 }, { "b", "Live in Tokyo", "B", CD, .cover = 1 })) == 1);
    assert(count_of(ONE(NULL, { "a", "Volume 1", "A", CD, .cover = 1 }, { "b", "Volume 10", "B", CD, .cover = 1, .off = 9 })) == 2);
    assert(count_of(ONE(NULL, { "a", "Blue", "A", CD, .cover = 1 }, { "b", "Blue\xEF\xBC\x88" "SACD\xEF\xBC\x89", "B", CD, .cover = 1, .off = 9 })) == 1);
    assert(count_of(ONE(NULL, { "a", "Blue", "A", CD, .cover = 1 }, { "b", "Blue\xC3\xA9", "B", CD, .cover = 1, .off = 9 })) == 2);
    assert(count_of(ONE(NULL, plain, { "b", "Other", "X", CD, "Shop", .cover = 1 }, { "c", "Third", "Y", CD, "Else", .cover = 1 })) == 3);   /* the same picture on everything */
    assert(count_of(ONE(NULL, plain, { "b", "Blue", "B", CD, .cover = 2 }, { "c", "Blue", "C", CD, .cover = 0 }, { "e", "Blue", "E", CD, .cover = 0 })) == 4);   /* another cover, or none */
    s = ONE(NULL, { "x", "Hits", "C", CD, "Z", .cover = 1, .from = 3 }, { "y", "Hits", "A", CD, "Y", .cover = 1 }, { "z", "Hits", "B", CD, "X", .cover = 1, .from = 2 });   /* a compilation in a folder for each artist */
    assert(s->n == 1 && !strcmp(songs(s->a), "A|B|C") && !strcmp(s->a->artist, "Various Artists") && s->a->nversions == 1); shelf_free(s);
    s = ONE(NULL, { "box 10", "Box", "E|F", CD, .cover = 1 }, { "box 2", "Box", "C|D", CD, .cover = 1 }, { "box 1", "Box", "A|B", CD, .cover = 1 }); assert(s->n == 1 && !strcmp(songs(s->a), "A|B|C|D|E|F")); shelf_free(s);
    s = ONE("/m/a", plain, { "b", "Blue", "So What|Freddie", CD, .cover = 1 }); assert(s->n == 1 && s->a->n == 2 && !strncmp(s->a->songs[0]->path, "/m/b", 4)); shelf_free(s);   /* of two the one that can be read now */

    keep k = { 0 };   /* ten thousand albums of one artist */
    keep_add(&k, "/m");
    for (int i = 0; i < 10000; i++) { char d[20], t[20]; snprintf(d, sizeof d, "%d", i); snprintf(t, sizeof t, "T%d", i); on(&k, (alb){ d, t, "A", CD, "Same", .cover = i + 1 }); }
    clock_t at = clock();
    s = shelf_make(&k, NULL, NULL);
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
    static char OLD[] = "ETA library 1\nF\t/m\nS\t/m/a/1\tT\tA\tB\t\t\t\t5.000\t9.000\t120\t1999\t1\t0\tFLAC\t44100\t16\t2\nL\t/m/a\tb\t0.5\t0.5\t1\nend\n";
    f = fmemopen(OLD, sizeof OLD - 1, "rb"); c = (keep){ 0 }; assert(keep_load(&c, f)); fclose(f);
    y = *map_at(&c.looks, "/m/a\nb", false);
    assert(((song *)*map_at(&c.songs, "/m/a/1", false))->key == UNHEARD && y->l.known && !y->has);
    end(&c);
    printf("ok   library: albums with the same cover are one\n");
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
    for (int i = 0; i < 6; i++) assert(!strcmp(key_name(KEY[i], w), NAME[i]));
    unsigned all = 0;
    for (int i = 0; i < 24; i++) { all |= 1u << key_place(i); assert(key_tint(i)[0] >= 0.5f); }
    assert(all == 0xFFFFFF);
    assert(sound_tint("44.1 kHz") && sound_tint("DSD64") == sound_tint("DSD512") && sound_tint("96 kHz") != sound_tint("192 kHz") && !sound_tint("Other") && !sound_tint(""));

    keep k = { 0 };
    const look no = { 0 };
    keep_add(&k, "/m");
    keyed(&k, "a", 121, 1, (int[]){ NO_KEY }, no, ""); keyed(&k, "b", 122, 1, (int[]){ 0 }, no, ""); keyed(&k, "c", 129, 1, (int[]){ 21 }, no, ""); keyed(&k, "d", 124, 1, (int[]){ 21 }, no, "");
    keyed(&k, "e", 131, 1, (int[]){ 21 }, no, ""); keyed(&k, "f", 119, 3, (int[]){ 4, 0, 4 }, no, ""); keyed(&k, "g", 0, 1, NULL, no, "");
    shelf *s = shelf_make(&k, NULL, NULL);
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
    s = shelf_make(&k, NULL, NULL);
    assert(!strcmp(names("", s, BY_GENRE), "e|c|b|d|a"));   /* in each genre by colour, black last */
    shelf_free(s); end(&k);

    double h[160], c[160];   /* where no cover has a colour, that of the nearest */
    album r = { .l = { 0, 0, true } }, g = { .l = { -1, 0, true } }, b = { .l = { 0.6, 0, true } };
    p = strip_make((album *[]){ &r, &g, &g, &b }, 4, BY_BOTH);
    strip_hues(&p, (album *[]){ &r, &g, &g, &b }, 160, h, c);
    for (int i = 0; i < 160; i++) assert(c[i] >= 0.5);
    assert(fmin(h[60], 1 - h[60]) < 0.01 && fabs(h[100] - 0.6) < 0.01 && !p.nshelves);
    strip_hues(&p, (album *[]){ &g, &g, &g, &g }, 160, h, c); assert(!c[0] && !c[159]);
    strip_free(&p);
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
        assert(key_of(x, N_) == key);
    }
    memset(x, 0, N_ * sizeof *x); assert(key_of(x, N_) == NO_KEY && key_of(x, 2) == NO_KEY);
    free(x);
    printf("ok   library: hears all 24 keys\n");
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
    look l = look_of(px, 24 * 24); assert(l.known && (l.hue < 0.02 || l.hue > 0.98) && !strcmp(look_name(l), "Red"));
    memset(px, 250, sizeof px); l = look_of(px, 24 * 24); assert(l.hue < 0 && !strcmp(look_name(l), "White"));
    for (int i = 0; i < 24 * 24; i++) memcpy(px + 4 * i, (uint8_t[]){ 10, 20, (uint8_t)(i % 2 ? 40 : 30), 0 }, 4);
    uint8_t small[THUMB]; small_of(px, small); assert(small[0] == 35 && small[1] == 20 && small[2] == 10 && small[THUMB - 3] == 35 && small[THUMB - 1] == 10);
    printf("ok   library: tempo and the covers' colours\n");
}

static void test_release(void)
{
    assert(rel_older("1.2.0-beta.3", "1.2.0-beta.10") && rel_older("1.2.0-beta.10", "1.2.0") && rel_older("1.2.0", "1.10.0") && !rel_older("1.2.0", "1.2.0") && !rel_older("1.2.1", "1.2.0"));
    char v[40]; bool test;
    static const char *const FEED = "<id>tag:github.com,2008:Repository/1/v1.3.0-beta.1</id> <id>tag:github.com,2008:Repository/1/v1.2.0</id><id>tag:github.com,2008:Repository/1/v9;rm</id>";
    assert(!rel_pick("1.2.0", FEED, "1.2.0", v, &test) && rel_pick("1.2.0", FEED, "1.1.9", v, &test) && !strcmp(v, "1.2.0") && !test);
    assert(rel_pick("1.2.0", FEED, "1.2.0-beta.9", v, &test) && !strcmp(v, "1.3.0-beta.1") && test);   /* test versions only for who has one */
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
    r = (rel_rx){ .found = REL_NEW, .version = "1.3.0" };
    w = rel_says(&r, "beta-os", "1.2.3", "", "", 0, ""); assert(!strcmp(w.button, "Install") && !strcmp(w.title, "1.3.0 is available") && !w.red);
    r.found = REL_NO_FILE; w = rel_says(&r, "beta-os", "1.2.3", "", "", 0, ""); assert(strstr(w.note, "by hand"));
    assert(rel_repo("beta-os") && !rel_repo("lyte-os") && !rel_runs("") && !rel_runs("done") && rel_runs("writing"));
    assert(rel_sum(SUMS, "ETA-1.2.0-windows-setup.exe", sum, name) && !strncmp(sum, "fedcba98", 8) && !rel_sum(SUMS, "setup.exe", sum, name) && !rel_sum("12  x\n", "x", sum, name));
    printf("ok   library: which release to offer, and its checksum\n");
}

int main(void) { test_tags(); test_library(); test_same_cover(); test_bar(); test_key(); test_tempo(); test_release(); }
