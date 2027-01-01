/* LibraryCore.c against slow, simple versions of the same, with made-up texts. Each text is a block of exactly its size, so that
 * AddressSanitizer sees a read past it. SPDX-License-Identifier: MIT */
#include "../LibraryCore.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t r = 1;
static uint32_t any(uint32_t n) { r = r * 1664525u + 1013904223u; return (r >> 8) % n; }
static uint8_t *made(size_t n, const char *of, size_t k) { uint8_t *b = malloc(n ? n : 1); for (size_t i = 0; i < n; i++) b[i] = (uint8_t)of[any((uint32_t)k)]; return b; }

static bool find(const uint8_t *t, size_t n, const uint8_t *w, size_t m)
{
    for (size_t i = 0; i + m <= n; i++) { size_t k = 0; while (k < m && t[i + k] == w[k]) k++; if (k == m) return true; }
    return false;
}
#define S(s) (const uint8_t *)s, sizeof s - 1

/* The slow way: the whole table. */
static bool near(const uint8_t *t, size_t n, const uint8_t *w, size_t m, int typos)
{
    int d[65] = { 0 };
    for (size_t i = 0; i <= m; i++) d[i] = (int)i;
    bool yes = d[m] <= typos;
    for (size_t k = 0; k < n; k++) {
        int corner = d[0];
        for (size_t i = 1; i <= m; i++) {
            int best = corner + (t[k] != w[i - 1]);
            corner = d[i];
            if (d[i] + 1 < best) best = d[i] + 1;
            if (d[i - 1] + 1 < best) best = d[i - 1] + 1;
            d[i] = best;
        }
        yes |= d[m] <= typos;
    }
    return yes;
}

/* ---- tags: small files made here, then damaged ---- */

typedef struct { uint8_t b[8192]; size_t n; } buf;
static void put_raw(buf *o, const void *p, size_t n) { assert(o->n + n <= sizeof o->b); memcpy(o->b + o->n, p, n); o->n += n; }
static void put_be(buf *o, uint64_t v, int n) { while (n--) { uint8_t c = n < 8 ? (uint8_t)(v >> 8 * n) : 0; put_raw(o, &c, 1); } }
static void put_le(buf *o, uint64_t v, int n) { for (; n--; v >>= 8) { uint8_t c = (uint8_t)v; put_raw(o, &c, 1); } }
static bool read_it(const buf *b, const char *ext, bool pic, eta_tags *t) { FILE *f = fmemopen((void *)b->b, b->n, "rb"); bool ok = eta_tags_read(f, ext, pic, t); fclose(f); return ok; }

static buf flac_file(void)
{
    buf o = { 0 }, c = { 0 };
    put_raw(&o, "fLaC", 4); put_be(&o, 0, 1); put_be(&o, 34, 3); put_be(&o, 0x10001000, 4); put_be(&o, 0, 6);
    put_be(&o, (uint64_t)96000 << 44 | (uint64_t)1 << 41 | (uint64_t)23 << 36 | 96000 * 90, 8); put_be(&o, 0, 16);
    static const char *const T[] = { "TITLE=North Window", "artist=Odalys Verne", "ALBUM=Harbour of Blue", "GENRE=Jazz; Modal", "DATE=1959-08-17", "TRACKNUMBER=1/5", "BPM=136" };
    put_le(&c, 4, 4); put_raw(&c, "test", 4); put_le(&c, 7, 4);
    for (int i = 0; i < 7; i++) { put_le(&c, strlen(T[i]), 4); put_raw(&c, T[i], strlen(T[i])); }
    put_be(&o, 4, 1); put_be(&o, c.n, 3); put_raw(&o, c.b, c.n);
    put_be(&o, 0x86, 1); put_be(&o, 32 + 9 + 4, 3); put_be(&o, 3, 4); put_be(&o, 9, 4); put_raw(&o, "image/png", 9); put_be(&o, 0, 4); put_be(&o, 0, 16); put_be(&o, 4, 4); put_raw(&o, "\211PNG", 4);
    return o;
}
static buf dsf_file(void)   /* with ID3v2.3 at its end, a title in UTF-16 */
{
    buf o = { 0 };
    put_raw(&o, "DSD ", 4); put_le(&o, 28, 8); put_le(&o, 0, 8); put_le(&o, 92, 8); put_raw(&o, "fmt ", 4); put_le(&o, 52, 8); put_le(&o, 1, 4); put_le(&o, 0, 4); put_le(&o, 2, 4); put_le(&o, 2, 4); put_le(&o, 11289600, 4); put_le(&o, 1, 4);
    put_le(&o, 11289600 * 10ull, 8); put_le(&o, 4096, 4); put_le(&o, 0, 4); put_raw(&o, "data", 4); put_le(&o, 12, 8);
    put_raw(&o, "ID3\3\0\0", 6); put_be(&o, 10 + 9 + 10 + 7, 4);
    put_raw(&o, "TIT2", 4); put_be(&o, 9, 4); put_be(&o, 0, 2); put_raw(&o, "\1\xFF\xFE\xC9\0t\0\xE9\0", 9);
    put_raw(&o, "TBPM", 4); put_be(&o, 7, 4); put_be(&o, 0, 2); put_raw(&o, "\0" "98\0xxx", 7);
    return o;
}
static buf wav_file(void)
{
    buf o = { 0 };
    put_raw(&o, "RIFF\0\0\0\0WAVEfmt ", 16); put_le(&o, 16, 4); put_le(&o, 1, 2); put_le(&o, 2, 2); put_le(&o, 44100, 4); put_le(&o, 176400, 4); put_le(&o, 4, 2); put_le(&o, 16, 2);
    put_raw(&o, "LIST", 4); put_le(&o, 4 + 8 + 6, 4); put_raw(&o, "INFOINAM", 8); put_le(&o, 5, 4); put_raw(&o, "Tone\0\0", 6); put_raw(&o, "data", 4); put_le(&o, 176400 * 3, 4); put_be(&o, 0, 8);
    return o;
}
static void put_box(buf *o, const char *id, const buf *in) { put_be(o, in->n + 8, 4); put_raw(o, id, 4); put_raw(o, in->b, in->n); }
static buf m4a_file(void)
{
    buf o = { 0 }, a = { 0 }, b = { 0 }, moov = { 0 };
    put_be(&a, 0, 4); put_raw(&o, "\0\0\0\14ftypM4A ", 12);
    put_be(&a, 0, 8); put_be(&a, 1000, 4); put_be(&a, 61500, 4); put_be(&a, 0, 80); put_box(&moov, "mvhd", &a);
    a.n = 0; put_be(&a, 0, 4); put_be(&a, 1, 4); put_be(&a, 72, 4); put_raw(&a, "alac", 4); put_be(&a, 0, 8); put_be(&a, 0, 8); put_be(&a, 2, 2); put_be(&a, 16, 2); put_be(&a, 0, 4); put_be(&a, 0, 4);
    put_be(&a, 36, 4); put_raw(&a, "alac", 4); put_be(&a, 0, 4); put_be(&a, 4096, 4); put_be(&a, 0, 1); put_be(&a, 24, 1); put_be(&a, 0, 3); put_be(&a, 2, 1); put_be(&a, 0, 10); put_be(&a, 192000, 4);
    put_box(&b, "stsd", &a); a.n = 0; put_box(&a, "stbl", &b); b.n = 0; put_box(&b, "minf", &a); a.n = 0; put_box(&a, "mdia", &b); put_box(&moov, "trak", &a);
    a.n = 0; put_be(&a, 21, 4); put_raw(&a, "data", 4); put_be(&a, 1, 4); put_be(&a, 0, 4); put_raw(&a, "Hello", 5); b.n = 0; put_box(&b, "\251nam", &a);
    a.n = 0; put_box(&a, "ilst", &b); b.n = 0; put_be(&b, 0, 4); put_raw(&b, a.b, a.n); a.n = 0; put_box(&a, "meta", &b); put_box(&moov, "udta", &a); put_box(&o, "moov", &moov);
    return o;
}

static void put_wide(buf *o, const char *s, bool sized)   /* UTF-16 with its end, after its length */
{
    size_t n = strlen(s) + 1;
    if (sized) put_le(o, 2 * n, 2);
    for (size_t i = 0; i < n; i++) put_le(o, (uint8_t)s[i], 2);
}
static void put_obj(buf *o, const char *guid, const buf *in) { put_raw(o, guid, 16); put_le(o, in->n + 24, 8); put_raw(o, in->b, in->n); }
static buf wma_file(void)
{
    buf all = { 0 }, a = { 0 }, o = { 0 }, ext = { 0 };
    put_be(&a, 0, 40); put_le(&a, 1231500000, 8); put_be(&a, 0, 8); put_le(&a, 3150, 8); put_be(&a, 0, 16);
    put_obj(&all, "\xA1\xDC\xAB\x8C\x47\xA9\xCF\x11\x8E\xE4\x00\xC0\x0C\x20\x53\x65", &a);
    a.n = 0; put_raw(&a, "\x40\x9E\x69\xF8\x4D\x5B\xCF\x11\xA8\xFD\x00\x80\x5F\x5C\x44\x2B", 16); put_be(&a, 0, 38); put_le(&a, 0x161, 2); put_le(&a, 2, 2); put_le(&a, 44100, 4); put_le(&a, 16000, 4); put_le(&a, 5945, 2); put_le(&a, 16, 2);
    put_obj(&all, "\x91\x07\xDC\xB7\xB7\xA9\xCF\x11\x8E\xE6\x00\xC0\x0C\x20\x53\x65", &a);
    a.n = 0; put_le(&a, 26, 2); put_le(&a, 14, 2); put_be(&a, 0, 6); put_wide(&a, "North Window", false); put_wide(&a, "Odalys", false);
    put_obj(&all, "\x33\x26\xB2\x75\x8E\x66\xCF\x11\xA6\xD9\x00\xAA\x00\x62\xCE\x6C", &a);
    a.n = 0; put_le(&a, 6, 2);
    static const char *const E[][2] = { { "WM/AlbumTitle", "Harbour of Blue" }, { "WM/Genre", "(8)" }, { "WM/Year", "1959" }, { "WM/AlbumArtist", "Odalys Verne" } };
    for (int i = 0; i < 4; i++) { put_wide(&a, E[i][0], true); put_le(&a, 0, 2); put_wide(&a, E[i][1], true); }
    put_wide(&a, "WM/TrackNumber", true); put_le(&a, 3, 2); put_le(&a, 4, 2); put_le(&a, 7, 4);
    put_wide(&a, "WM/Composer", true); put_le(&a, 0, 2); put_le(&a, 6, 2); put_raw(&a, "\xFE\x73\xE3\x4E\0\0", 6);   /* its first byte is no mark */
    put_obj(&all, "\x40\xA4\xD0\xD2\x07\xE3\xD2\x11\x97\xF0\x00\xA0\xC9\x5E\xA8\x50", &a);
    a.n = 0; put_le(&a, 1, 2); put_le(&a, 0, 4); put_le(&a, 22, 2); put_le(&a, 1, 2); put_le(&a, 5 + 22 + 2 + 4, 4); put_wide(&a, "WM/Picture", false);
    put_le(&a, 3, 1); put_le(&a, 4, 4); put_wide(&a, "image/jpeg", false); put_le(&a, 0, 2); put_raw(&a, "\xFF\xD8\xFF\xE0", 4);
    put_be(&ext, 0, 8); put_be(&ext, 0, 8); put_be(&ext, 0, 6); put_obj(&ext, "\xEA\xCB\xF8\xC5\xAF\x5B\x77\x48\x84\x67\xAA\x8C\x44\xFA\x4C\xCA", &a);
    put_obj(&all, "\xB5\x03\xBF\x5F\x2E\xA9\xCF\x11\x8E\xE3\x00\xC0\x0C\x20\x53\x65", &ext);
    put_raw(&o, "\x30\x26\xB2\x75\x8E\x66\xCF\x11\xA6\xD9\x00\xAA\x00\x62\xCE\x6C", 16); put_le(&o, all.n + 30, 8); put_le(&o, 5, 4); put_le(&o, 0x201, 2); put_raw(&o, all.b, all.n);
    return o;
}

static void genre_is(const char *tag, const char *want)   /* old programs write a number */
{
    buf o = { 0 };
    size_t n = strlen(tag) + 1;
    eta_tags t = { 0 };
    put_raw(&o, "ID3\3\0\0\0\0\0", 9); put_be(&o, 10 + n, 1);
    put_raw(&o, "TCON", 4); put_be(&o, n, 4); put_be(&o, 0, 3); put_raw(&o, tag, n - 1);
    put_be(&o, 0xFFFB9064, 4); put_be(&o, 0, 413);
    read_it(&o, "mp3", false, &t);
    assert(want ? t.genre && !strcmp(t.genre, want) : !t.genre || !*t.genre);
    eta_tags_free(&t);
}
static void test_tags(void)
{
    genre_is("(17)", "Rock"); genre_is("(79)", "Hard Rock"); genre_is("(80)", "Folk"); genre_is("111", "Slow Jam"); genre_is("(191)", "Psybient"); genre_is("(80)Folk Songs", "Folk Songs"); genre_is("(192)", NULL);
    eta_tags t;
    char l[40];
    buf f = flac_file();
    assert(read_it(&f, "flac", true, &t) && !strcmp(t.title, "North Window") && !strcmp(t.artist, "Odalys Verne") && t.year == 1959 && t.track == 1 && t.bpm == 136 && t.seconds == 90);
    assert(t.f.rate == 96000 && t.f.bits == 24 && t.f.channels == 2 && t.npic == 4 && t.front && !memcmp(t.pic, "\211PNG", 4));
    eta_sound_label(t.f, l, sizeof l); assert(!strcmp(l, "96 kHz / 24-bit"));
    eta_tags_free(&t);
    char d[24];
    assert(eta_date("1959-08-17") == 19590817 && eta_date("1959-08-17T07:00:00Z") == 19590817 && eta_date("19590817") == 19590817 && eta_date("1959/08") == 19590800 && eta_date("1959") == 19590000);
    assert(eta_date("1959-13-01") == 19590000 && eta_date("1959-08-32") == 19590800 && eta_date("1959-01-01") == 19590000 && eta_date("1959-01-02") == 19590102 && eta_date("") == 0 && eta_date("x") == 0 && eta_date("0000") == 0);
    assert(eta_date("90") == 0 && eta_date("0193") == 0 && eta_date("999") == 0 && eta_date("1000") == 10000000);   /* no year at all, so not the 90s */
    eta_date_name(1959, 817, d); assert(!strcmp(d, "Aug 17, 1959")); eta_date_name(1959, 800, d); assert(!strcmp(d, "Aug 1959")); eta_date_name(1959, 0, d); assert(!strcmp(d, "1959"));
    t = (eta_tags){ .year = 1959, .others = { 19600101, 19590817 } }; dates(&t); assert(t.year == 1959 && t.day == 817);
    t = (eta_tags){ .others = { 19590817, 19970325 } }; dates(&t); assert(t.year == 1959 && t.day == 817);
    t = (eta_tags){ .year = 1997, .others = { 19590817, 0, 325 } }; dates(&t); assert(t.year == 1997 && t.day == 325);
    memset(&t, 0, sizeof t); comment(&t, "ORIGINALDATE=1959-08-17", 23); comment(&t, "date=1959", 9); dates(&t); assert(t.year == 1959 && t.day == 817);
    memset(&t, 0, sizeof t); frame(&t, "TYER", (const uint8_t *)"\0" "1959", 5, false); frame(&t, "TDAT", (const uint8_t *)"\0" "1708", 5, false); dates(&t); assert(t.year == 1959 && t.day == 817);
    eta_initial(eta_filed("the beacons"), d); assert(!strcmp(d, "B")); eta_initial(eta_filed("the the tide"), d); assert(!strcmp(d, "T")); eta_initial("2nd tide", d); assert(!strcmp(d, "#")); eta_initial("\xE6\xBC\x94\xE6\xAD\x8C", d); assert(!strcmp(d, "\xE6\xBC\x94")); eta_initial("", d); assert(!*d);
    f = dsf_file(); assert(read_it(&f, "dsf", false, &t) && !strcmp(t.title, "\xC3\x89t\xC3\xA9") && t.bpm == 98 && t.seconds == 10);
    eta_sound_label(t.f, l, sizeof l); assert(!strcmp(l, "DSD256")); eta_tags_free(&t);
    f = wav_file(); assert(read_it(&f, "wav", false, &t) && !strcmp(t.title, "Tone") && t.seconds == 3 && t.f.bits == 16); eta_tags_free(&t);
    static const struct { const char *date, *first; int year, out; } D[] = { { "2004-03-02", "1977-05-01", 2004, 19770501 }, { "2004-03-02", "1977", 2004, 19770000 }, { NULL, "1977", 1977, 19770000 }, { "1977-05-01", "1977", 1977, 19770501 },
        { "2004-03-02", NULL, 2004, 20040302 }, { "2004", "77", 2004, 20040000 }, { "2004", "unknown", 2004, 20040000 }, { "2004", "0000", 2004, 20040000 }, { "2004", "", 2004, 20040000 } };
    static const char *const N[][2] = { { "DATE", "originaldate" }, { "DATE", "ORIGINALYEAR" }, { "TDRC", "TDOR" }, { "TYER", "TORY" }, { "TYE", "TOR" }, { "TYER", "TORY" }, { "TYER", "TORY" } };
    for (size_t i = 0; i < sizeof D / sizeof *D; i++) for (int how = 0; how < 7; how++) {   /* a later edition, and when it first came out: in FLAC under two names, in ID3v2.4, 2.3 and 2.2, and in 2.3 of a DSF and a WAV */
        buf c = { 0 }, o = how < 2 ? flac_file() : how == 5 ? dsf_file() : how == 6 ? wav_file() : (buf){ 0 };
        const char *v[] = { D[i].date, D[i].first };
        for (int k = 0; k < 2; k++) if (v[k]) {
            const char *id = N[how][k];
            size_t l = strlen(v[k]), m = strlen(id);
            if (how < 2) { put_le(&c, m + 1 + l, 4); put_raw(&c, id, m); put_raw(&c, "=", 1); } else { put_raw(&c, id, m); put_be(&c, l + 1, (int)m); put_be(&c, 0, how == 4 ? 1 : 3); }
            put_raw(&c, v[k], l);
        }
        if (how < 2) { o.n = 42; put_be(&o, 0x84, 1); put_be(&o, c.n + 8, 3); put_be(&o, 0, 4); put_le(&o, (uint64_t)!!v[0] + !!v[1], 4); put_raw(&o, c.b, c.n); }
        else {
            if (how == 5) o.n = 92;   /* in the place of its own tag */
            if (how == 6) { o.n -= 16; put_raw(&o, "id3 ", 4); put_le(&o, c.n + 10, 4); }
            put_raw(&o, "ID3", 3); put_be(&o, how == 2 ? 4 : how == 4 ? 2 : 3, 1); put_be(&o, 0, 2); put_be(&o, 0, 2); put_be(&o, c.n >> 7, 1); put_be(&o, c.n & 127, 1); put_raw(&o, c.b, c.n);
            if (how < 5) { put_be(&o, 0xFFFB9064, 4); put_be(&o, 0, 413); }
        }
        read_it(&o, how < 2 ? "flac" : how == 5 ? "dsf" : how == 6 ? "wav" : "mp3", false, &t);
        if (t.year != D[i].year || eta_first_out(&t) != D[i].out) { printf("dates %zu, way %d: %d %d\n", i, how, t.year, eta_first_out(&t)); abort(); }
        eta_tags_free(&t);
    }
    f = m4a_file(); assert(read_it(&f, "m4a", false, &t) && !strcmp(t.title, "Hello") && t.seconds == 61.5 && t.f.bits == 24 && t.f.rate == 192000 && !strcmp(t.f.kind, "ALAC")); eta_tags_free(&t);
    f = wma_file(); assert(read_it(&f, "wma", true, &t) && !strcmp(t.title, "North Window") && !strcmp(t.artist, "Odalys") && !strcmp(t.album, "Harbour of Blue") && !strcmp(t.album_artist, "Odalys Verne") && !strcmp(t.genre, "Jazz"));
    assert(!strcmp(t.composer, "\xE7\x8F\xBE\xE4\xBB\xA3") && t.year == 1959 && t.track == 7 && t.kbps == 128 && fabs(t.seconds - 120) < 1e-9 && t.npic == 4 && t.front && !memcmp(t.pic, "\xFF\xD8\xFF\xE0", 4));
    eta_sound_label(t.f, l, sizeof l); assert(!strcmp(l, "WMA 44.1 kHz")); eta_tags_free(&t);
    buf all[] = { flac_file(), dsf_file(), wav_file(), m4a_file(), wma_file() };
    static const char *const EXT[] = { "flac", "dsf", "wav", "m4a", "wma", "mp3", "dff", "aiff" };
    srand(1);
    for (int n = 0; n < 50000; n++) {   /* damaged files: no crash, no read past what is there (the sanitizers say) */
        buf d = all[n % 5];
        for (int k = 1 + rand() % 4; k--;) d.b[(size_t)rand() % d.n] = (uint8_t)(rand() % 3 ? rand() : 0xFF);
        if (rand() % 3 == 0) d.n = 1 + (size_t)rand() % d.n;
        read_it(&d, EXT[rand() % 5 ? n % 5 : rand() % 8], true, &t); eta_tags_free(&t);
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
    eta_tags_read(deep, "m4a", true, &t); eta_tags_free(&t); fclose(deep); free(nest);
    memset(&t, 0, sizeof t); eta_tags_from_name("C:\\Music\\Paper Comets - Lattice [DSD64]\\02 - Undertow_DSD64.dsf", &t);
    assert(!strcmp(t.title, "Undertow") && !strcmp(t.artist, "Paper Comets") && !strcmp(t.album, "Lattice")); eta_tags_free(&t);
    eta_tags_from_name("/home/x/Downloads/Artist - Song (DSD256).dsf", &t); assert(!strcmp(t.title, "Song") && !strcmp(t.artist, "Artist") && !t.album); eta_tags_free(&t);
    eta_tags_from_name("C:\\Music\\X\\99 Paper Boats.flac", &t); assert(!strcmp(t.title, "Paper Boats") || !strcmp(t.title, "99 Paper Boats")); eta_tags_free(&t);
    printf("LibraryCore: tags of FLAC, DSF, WAV, M4A and WMA, and damaged files\n");
}

typedef struct { int x0, y0, x1, y1; unsigned colour; } patch;
static bool tone(const float c[3], unsigned want) { for (int i = 0; i < 3; i++) if (fabs(c[i] * 255 - (double)(want >> (16 - 8 * i) & 255)) > 1.5) return false; return true; }
static void test_glow(void)
{
    enum { NONE = 1 << 24 };
    static uint8_t px[240 * 240 * 4];
    const struct { patch p[3]; double main, then; unsigned want; } C[] = {
        { { { 0, 0, 24, 24, 0xC02020 }, { 4, 4, 12, 12, 0x2040C0 } }, 0, 0, 0x2244CC }, { { { 0, 0, 24, 24, 0xC02020 }, { 4, 4, 12, 12, 0x2040C0 } }, 2, 0, 0x2244CC },
        { { { 0, 0, 24, 24, 0xC02020 }, { 4, 4, 12, 12, 0xC06020 } }, 0, 0, NONE },
        { { { 0, 0, 24, 24, 0x2040C0 }, { 0, 0, 12, 8, 0xD0C030 }, { 12, 12, 18, 18, 0x30B040 } }, 0.6333, 0.6333, 0xD0C030 },
        { { { 0, 0, 24, 24, 0xFFFFFF }, { 4, 11, 20, 12, 0xE02010 } }, -1, -1, 0xE02010 }, { { { 0, 0, 24, 24, 0xFFFFFF }, { 4, 11, 20, 12, 0xE02010 } }, 2, -1, 0xE02010 },
        { { { 0, 0, 24, 24, 0xFFFFFF }, { 4, 11, 7, 12, 0xE02010 } }, -1, -1, NONE }, { { { 0, 0, 24, 24, 0x808080 }, { 4, 4, 12, 12, 0x303030 } }, 2, -1, NONE },
        { { { 0, 0, 24, 24, 0x604830 }, { 2, 2, 12, 12, 0x203860 } }, 0.0833, 0.0833, 0x4477CC } };
    for (size_t k = 0; k < sizeof C / sizeof *C; k++) for (int f = 1; f <= 10; f += f == 1 ? 1 : 8) for (int red = 0; red < 3; red += 2) {
        int side = 24 * f;
        for (int i = 0; i < 3; i++) for (int y = C[k].p[i].y0 * f; y < C[k].p[i].y1 * f; y++) for (int x = C[k].p[i].x0 * f; x < C[k].p[i].x1 * f; x++) for (int c = 0; c < 3; c++) px[(y * side + x) * 4 + (c == 1 ? 1 : c ? 2 - red : red)] = (uint8_t)(C[k].p[i].colour >> (16 - 8 * c));
        double main = C[k].main;
        float out[3];
        bool got = eta_glow_second(px, side, side * 4, red, &main, out);
        assert(got == (C[k].want != NONE) && (!got || tone(out, C[k].want)) && fabs(main - C[k].then) < 0.01);
    }
    const struct { double main; unsigned second, back; bool dark; unsigned want; } G[] = {
        { 0, 0x3355CC, 0x421111, true, 0x4060CF }, { 0, 0x3355CC, 0xEB9B9B, false, 0x3355CC }, { 0.6333, 0xCC4433, 0x421111, true, 0xE0D196 }, { -1, 0xF0D040, 0xEBEBEB, false, 0x9A8629 }, { 0, NONE, 0x421111, true, 0x26BEBE },
        { 0, NONE, 0xEB9B9B, false, 0x156969 }, { 0.1667, NONE, 0x111142, true, 0xFFFFFF }, { 0.6667, NONE, 0xEBEB9B, false, 0 }, { -1, NONE, 0x292929, true, 0xFFFFFF }, { -1, NONE, 0xEBEBEB, false, 0 }, { 0, 0xCCAA33, 0x421111, true, 0x6DB583 } };
    for (size_t k = 0; k < sizeof G / sizeof *G; k++) {
        float s[3], b[3], out[3];
        for (int i = 0; i < 3; i++) { s[i] = (float)(G[k].second >> (16 - 8 * i) & 255) / 255; b[i] = (float)(G[k].back >> (16 - 8 * i) & 255) / 255; }
        eta_glow_colour(G[k].main, G[k].second == NONE ? NULL : s, b, G[k].dark, out); assert(tone(out, G[k].want));
    }
}
static eta_odd odd_of(const int *track, size_t n, bool copies)   /* copies: those with the same number are one song */
{
    int title[600];
    for (size_t i = 0; i < n; i++) title[i] = copies ? track[i] : (int)i;
    return eta_odd_tracks(track, title, n);
}
int main(void)
{
    test_tags();
    unsigned hits = 0;
    for (int i = 0; i < 1000000; i++) {
        size_t n = any(80), m = any(i % 8 ? 6 : 40);
        uint8_t *t = made(n, "abABz[@\xc3", i % 5 ? 4 : 8), *w = made(m, "ab", 2), *low = malloc(n ? n : 1), *out = malloc(n ? n : 1);
        bool ascii = true;
        for (size_t k = 0; k < n; k++) { ascii &= t[k] < 128; low[k] = t[k] >= 'A' && t[k] <= 'Z' ? t[k] + 32 : t[k]; }
        assert(eta_fold(t, n, out) == ascii && !memcmp(out, low, ascii ? n : 0));
        assert(eta_find(t, n, w, m) == find(t, n, w, m));
        assert(eta_find_folded(t, n, w, m) == (ascii ? find(low, n, w, m) : -1));
        hits += find(low, n, w, m);
        free(t); free(w); free(low); free(out);
    }
    assert(hits > 1000);
    for (int c = 0; c < 256; c++) { uint8_t b = (uint8_t)c, o; assert(eta_fold(&b, 1, &o) == (c < 128) && o == (c >= 'A' && c <= 'Z' ? c + 32 : c)); }
    uint8_t *big = made(1025, "a", 1);
    assert(eta_find_folded(big, 1025, S("a")) == -1 && eta_find_folded(big, 1024, S("a")) == 1);
    free(big);
    assert(eta_fold(NULL, 0, NULL) && eta_find(NULL, 0, NULL, 0) && !eta_find(NULL, 0, S("a")) && eta_slash(NULL, 0) == -1 && !eta_disc(NULL, 0));

    for (int i = 0; i < 200000; i++) {
        size_t n = any(60), m = 1 + any(i % 4 ? 9 : 64);
        int k = (int)any(3);
        uint8_t *t = made(n, "abcd\xc3", 5), *w = made(m, "abcd", 4);
        assert(eta_near(t, n, w, m, k) == near(t, n, w, m, k));
        free(t); free(w);
    }
    assert(eta_near(S("vlvet"), S("velvet"), 1) && !eta_near(S("vlvt"), S("velvet"), 1) && !eta_near(S("a"), S(""), 1) && !eta_near(S("\xc3\xa9"), S("\xc3\xa9"), 0));

    assert(eta_slash(S("/a/bc/d")) == 5 && eta_slash(S("/a")) == 0);
    assert(eta_slash(S("/")) == -1 && eta_slash(S("a/b")) == -1 && eta_slash(S("/a/")) == -1 && eta_slash(S("/a//b")) == -1 && eta_slash(S("//a")) == -1);

    static const char *yes[] = { "CD 1", "cd1", "Disc 2", "DISK_-03", "cd 12 (live)", "CD1.5", "disc 1-2" };
    static const char *not[] = { "CD", "CD x", "CD 1a", "CD 12_3", "Discs 1", "cde1", "dis1", "c", "di", "A CD 1", "" };
    for (size_t i = 0; i < sizeof yes / sizeof *yes; i++) assert(eta_disc((const uint8_t *)yes[i], strlen(yes[i])) == 1);
    for (size_t i = 0; i < sizeof not / sizeof *not; i++) assert(eta_disc((const uint8_t *)not[i], strlen(not[i])) == 0);
    assert(eta_disc(S("CD 1 \xc3\xa9")) == -1);
    for (int i = 0; i < 100000; i++) { size_t n = any(12); uint8_t *t = made(n, "cdisk 1_-/\xc3", 12); eta_disc(t, n); eta_slash(t, n); free(t); }
    {   /* the rules */
        eta_term q[ETA_TERMS];
        assert(eta_terms("odalys  blue", q) == 2 && !q[0].kind && !strcmp(q[0].word, "odalys") && q[1].kind == ETA_COLOURED && !strcmp(q[1].word, "blue") && !strcmp(q[1].alt, "blue"));
        assert(eta_terms("artist:\"odalys verne\" gray color:bl color:gray color:sky", q) == 5 && q[0].kind == ETA_ARTIST && !strcmp(q[0].word, "odalys verne") && !strcmp(q[1].word, "grey") && !strcmp(q[1].alt, "gray"));
        assert(!strcmp(q[2].word, "bl") && !q[2].alt[0] && !strcmp(q[3].word, "grey") && !strcmp(q[4].alt, "sky"));
        assert(eta_terms("bpm: year:nan bpm:<nan bpm:x year:1950-1960 bpm:120 tempo:>140 bpm:118- x:y", q) == 5);
        assert(q[0].lo == 1950 && q[0].hi == 1960 && q[1].lo == 118 && q[1].hi == 122 && q[2].lo > 140 && q[2].hi == INFINITY && q[3].lo == 118 && q[3].hi == 118 && !strcmp(q[4].word, "x:y"));
        assert(eta_begins("harbour of blue (legacy)", "harbour of blue") && eta_begins("a", "a") && !eta_begins("volume 10", "volume 1") && !eta_begins("a", "ab"));
        assert(eta_disc_number("The Pier (Disc 1)") == 1 && eta_disc_number("Ultramarine (Disc Two)") == 2 && eta_disc_number("Box [CD 12 of 14]") == 12 && eta_disc_number("Lattice Disc 2of2") == 2 && !eta_disc_number("Discount") && !eta_disc_number("1999") && !eta_disc_number(""));
        assert(eta_without_disc("Lattice Disc 2of2") == 7 && eta_without_disc("The Pier (Disc 1)") == 8 && eta_without_disc("The Pier, CD two of 3") == 8 && eta_without_disc("Disc 1") == 6 && eta_without_disc("ABCD 1") == 6 && eta_without_disc("Discount") == 8);
        eta_sound flac = { "FLAC", 44100, 16, 2 }, low = { "MP3", 22050, 0, 2 }, dsd = { "DSF", 2822400, 1, 2 }, high = { "WAV", 384000, 32, 2 };
        assert(eta_sound_fits(flac, "44.1") && eta_sound_fits(flac, "44.1k") && eta_sound_fits(flac, "44.1 kHz") && eta_sound_fits(flac, "44") && eta_sound_fits(flac, "cd"));
        assert(!eta_sound_fits(flac, "4") && !eta_sound_fits(flac, "441") && !eta_sound_fits(flac, "44.2") && !eta_sound_fits(flac, "44.1x") && !eta_sound_fits(flac, "48") && !eta_sound_fits(high, "48") && !eta_sound_fits(high, "38") && eta_sound_fits(high, "384"));
        assert(eta_sound_fits(low, "22.05") && eta_sound_fits(low, "22") && !eta_sound_fits(dsd, "2822.4") && eta_sound_fits(dsd, "dsd64") && !eta_sound_fits((eta_sound){ "", 0, 0, 0 }, "0"));
        assert(eta_sound_suggests("48 kHz", "") && eta_sound_suggests("48 kHz", "4") && !eta_sound_suggests("384 kHz", "48") && !eta_sound_suggests("192 kHz", "19.2") && eta_sound_suggests("Hi-Res", "hires"));
        assert(eta_sound_typed("44") && eta_sound_typed("cd") && !eta_sound_typed("19") && !eta_sound_typed("4") && !eta_sound_typed(""));
        assert(eta_sound_rank("CD") < eta_sound_rank("768 kHz") && eta_sound_rank("48 kHz") < eta_sound_rank("44.1 kHz") && eta_sound_rank("8 kHz") < eta_sound_rank("FLAC") && eta_sound_rank("3GP") == INFINITY);
        assert(eta_terms("format:44.1 khz khz", q) == 1 && eta_terms("khz format:cd khz", q) == 3);
        for (int k = 0, was = 0; k < 24; k++) { was |= 1 << eta_key_place(k); assert(k < 23 || was == (1 << 24) - 1); }
        for (int k = 0; k < 200000; k++) {   /* anything typed: never past its end, and no more terms than fit */
            char w[600];
            size_t n = any(sizeof w);
            for (size_t i = 0; i < n; i++) w[i] = "\"\"  ::<>-0129abcdeilmoprtuy\xE2\x80\x9C\xC2\xA0"[any(33)];
            char *b = malloc(n + 1); memcpy(b, w, n); b[n] = 0;
            assert(eta_terms(b, q) <= ETA_TERMS && eta_without_disc(b) <= n && eta_without_edition(b) <= n && eta_disc_number(b) >= 0);
            eta_sound_fits(flac, b); eta_sound_suggests("44.1 kHz", b);
            free(b);
        }
        {   /* covers: the same in another size with a longer title; one that differs a little; a copy without its picture; one whose picture is gone */
            uint8_t p[4][ETA_SPOTS];
            for (int i = 0; i < ETA_SPOTS; i++) { p[0][i] = (uint8_t)any(200); p[1][i] = p[0][i] + 25; p[2][i] = p[0][i] + (i == 7) * 9; p[3][i] = (uint8_t)any(200); }
            eta_cover c[] = { { "blue", "odalys", "a", p[0], -1, .5, true, false, false, false, 0, NULL }, { "blue (deluxe)", "odalys", "b", p[1], -1, .5, true, false, false, false, 0, NULL }, { "green", "odalys", "c", p[2], -1, .5, true, false, false, false, 0, NULL }, { "blue", "odalys", "d", NULL, 0, 0, false, false, false, false, 0, NULL },
                              { "blue", "odalys", "e", NULL, -1, .5, true, true, false, false, 0, NULL }, { "blue", "", "f", p[3], -1, .5, true, false, false, false, 0, NULL }, { "red", "", "g", p[0], -1, .5, true, false, false, false, 0, NULL } };
            int r[7];
            assert(eta_together(c, 7, r) && r[1] == r[0] && r[3] == r[0]);
            for (int i = 0; i < 7; i++) for (int k = 0; k < i; k++) assert((r[i] == r[k]) == ((i == 1 && k == 0) || (i == 3 && k < 2)));
            /* Tags and songs, in any order: two "hits" of two artists, a loose song of each and one of a third; the same three songs under another name, and ten seconds longer. */
            const eta_content x[] = { { "a", 100, 1 }, { "b", 200, 2 }, { "c", 300, 3 } }, y[] = { { "p", 100, 1 }, { "q", 200, 2 }, { "r", 300, 3 } }, z[] = { { "a", 101, 0 }, { "b", 199, 0 }, { "c", 302, 0 } }, far[] = { { "a", 110, 1 }, { "b", 210, 2 }, { "c", 310, 3 } };
            const eta_cover t[] = { { "hits", "kestrel", "0", NULL, 0, 0, false, false, true, false, 3, x }, { "hits", "arlo", "1", NULL, 0, 0, false, false, true, false, 3, y },
                                    { "hits", "kestrel", "2", NULL, 0, 0, false, false, true, true, 1, x }, { "hits", "arlo", "3", NULL, 0, 0, false, false, true, true, 1, y }, { "hits", "copper", "4", NULL, 0, 0, false, false, true, true, 1, y },
                                    { "copy", "", "5", NULL, 0, 0, false, false, false, false, 3, z }, { "live", "", "6", NULL, 0, 0, false, false, false, false, 3, far } };
            static const int in[] = { 0, 1, 0, 1, 2, 0, 3 };
            for (int turn = 0; turn < 7; turn++) {
                eta_cover u[7];
                for (int i = 0; i < 7; i++) u[i] = t[(i + turn) % 7];
                assert(eta_together(u, 7, r));
                for (int i = 0; i < 7; i++) for (int k = 0; k < i; k++) assert((r[i] == r[k]) == (in[(i + turn) % 7] == in[(k + turn) % 7]));
            }
        }
        {   /* editions: the title without them, and albums that are one whatever the cover */
#define LEFT(t, n) assert(eta_without_edition(t) == (n))
            LEFT("Undertow [2009 Mono Remaster]", 8); LEFT("Undertow (Deluxe Edition) [MFSL]", 8); LEFT("Canopy - Remastered 2009", 6); LEFT("Halt! (50th Anniversary Super Deluxe Version)", 5);
            LEFT("Undertow", 8); LEFT("Alive (Live) [Remastered]", 12); LEFT("Box (Disc 1)", 12); LEFT("1988 (Marlow's Version)", 23); LEFT("[Mono]", 6); LEFT("The Beacons (Paper Album)", 25); LEFT("Trip - Mono Lake", 16); LEFT("a) [mono", 8); LEFT("", 0); LEFT(" - mono", 7); LEFT("-", 1);
            assert(eta_disc_number("The Beacons (Paper Album) [Disc 2] [2009 Mono Remaster]") == 2 && eta_disc_number("Paper Album (Disk 1) [MFSL]") == 1 && eta_disc_number("1967: Citrus Weather 1/2") == 1 && eta_disc_number("X (2/2)") == 2);
            assert(!eta_disc_number("8 1/2") && eta_disc_number("Volume 2 1982-1984") == 2 && eta_disc_number("Vol. 3") == 3 && !eta_disc_number("Volumes 1") && !eta_disc_number("Volume 2nd") && !eta_disc_number("1/2") && !eta_disc_number("X 3/2") && !eta_disc_number("X 9/11/01") && eta_without_disc("1967: Citrus Weather 1/2") == 20 && eta_without_disc("8 1/2") == 5);
            assert(!eta_mastering("Undertow") && !eta_mastering("Undertow (Deluxe Edition)") && !eta_mastering("Undertow (Stereo)") && eta_mastering("Undertow [2009 Remaster]") == eta_mastering("undertow (remastered 2009)") && eta_mastering("Undertow [2009 Remaster]") != eta_mastering("Undertow [2015 Remaster]") && eta_mastering("Undertow [Mono]") != eta_mastering("Undertow [Mono Remaster]"));
            assert(eta_mastering("Paper Album (Disk 2) [MFSL]") == ETA_MFSL && eta_mastering("X [Mobile Fidelity Sound Lab]") == ETA_MFSL && eta_mastering("X (Original Master Recording)") == ETA_MFSL && eta_mastering("/m/X MFSL/01.flac") & ETA_MFSL && !(eta_mastering("X [DCC Gold CD]") & ETA_MFSL));
            assert(eta_without_edition("X [MFSL Gold CD]") == 1 && eta_without_edition("X (Japan SHM-CD)") == 1 && eta_without_edition("X (Original Master Recording)") == 1 && eta_without_edition("X (Remaster CD 2)") == 17 && eta_without_edition("X (Bonus CD)") == 12 && eta_without_edition("Green Room [RM 1999]") == 10 && eta_without_edition("Slow Neon (Gold)") == 9 && eta_mastering("Slow Neon (Gold)"));
            assert(eta_without_take("Green Room (Live at Dover) [2009 Remaster]") == 10 && eta_without_take("Green Room - Live") == 10 && eta_without_take("Green Room (Marlow's Version)") == 29 && eta_without_take("Live") == 4 && eta_without_take("X (Live Disc 2)") == 15 && eta_without_take("Must Live") == 9);
            assert(eta_mastering("X (Live)") & ETA_TAKE && eta_mastering("X (2018 Mix)") & ETA_TAKE && !(eta_mastering("X (Mono Mix)") & ETA_TAKE) && !(eta_mastering("X (Stereo Mix)") & ETA_TAKE) && !eta_mastering("Live at Dover") && !eta_mastering("The Remix Album"));
            const eta_content st[] = { { "a", 100, 1 }, { "b", 200, 2 }, { "c", 300, 3 }, { "d", 400, 4 } }, mo[] = { { "a", 104, 1 }, { "b - remastered 2009", 195, 2 }, { "c", 306, 3 }, { "d", 440, 4 }, { "e", 90, 5 } },
                              re[] = { { "a", 160, 1 }, { "b", 260, 2 }, { "c", 390, 3 }, { "d", 480, 4 } }, no[] = { { "p", 130, 1 }, { "q", 170, 2 }, { "r", 300, 3 }, { "s", 440, 4 } };
            uint8_t p[2][ETA_SPOTS]; memset(p[0], 20, ETA_SPOTS); memset(p[1], 220, ETA_SPOTS);
            const struct { const char *a, *b, *by; int n; const eta_content *s; bool one; } T[] = {
                { "x [2009 mono remaster]", "x [2009 stereo remaster]", "y", 5, mo, true }, { "x", "x [mfsl]", "y", 5, mo, true }, { "x (deluxe edition)", "x", "y", 4, re, true }, { "x", "x (paper album)", "y", 5, mo, true },
                { "x", "x [mono]", "z", 5, mo, false }, { "x", "x [mono]", "y", 4, no, false }, { "x", "x (live)", "y", 5, mo, true }, { "x", "x - live at the y", "y", 5, mo, true }, { "x", "x (2018 mix)", "y", 5, mo, true }, { "x", "x (live)", "y", 4, no, true }, { "x", "x live", "y", 5, mo, true }, { "x", "x live", "y", 4, no, false }, { "x", "x (bonus disc)", "y", 4, no, true }, { "x", "x - rca", "y", 5, mo, true }, { "x", "x - rca", "y", 4, no, false }, { "y", "y (deluxe edition)", "y", 4, no, false }, { "x", "x (y's version)", "y", 5, mo, false },
                { "x", "x (1981)", "y", 4, re, false }, { "x (1955)", "x (1981)", "y", 5, mo, false }, { "x", "x ii", "y", 5, mo, false } };
            {   /* as they are in a real library: two discs in three editions, one of them without a cover */
                const eta_content a1[] = { { "a", 100, 1 }, { "b & c", 200, 2 }, { "don't", 300, 3 } }, a2[] = { { "p", 100, 1 }, { "q", 200, 2 }, { "r", 300, 3 } }, b1[] = { { "a", 106, 1 }, { "b and c", 195, 2 }, { "dont", 303, 3 } }, b2[] = { { "p", 92, 1 }, { "q", 203, 2 }, { "r", 301, 3 } },
                                  x2[] = { { "u", 111, 1 }, { "v", 222, 2 }, { "w", 333, 3 } }, dx[] = { { "01 a", 90, 1 }, { "velvet parallax - b & c", 220, 2 }, { "03 don't", 320, 3 } }, z1[] = { { "a", 103, 1 }, { "b & c", 201, 2 }, { "don't", 304, 3 } }, li[] = { { "a", 30, 1 }, { "b & c", 150, 2 }, { "don't", 500, 3 } }, un[] = { { "track 1", 101, 1 }, { "track 2", 201, 2 }, { "track 3", 299, 3 } };
                const struct { const char *title, *by; const eta_content *s; int is, own; } W[] = {   /* own: each edition by itself */
                    { "the beacons (paper album) [disc 1] [2009 stereo remaster]", "the beacons", a1, 0, 0 }, { "the beacons (paper album) [disc 2] [2009 stereo remaster]", "the beacons", a2, 0, 0 },
                    { "the beacons (paper album) [disc 1] [2009 mono remaster]", "the beacons", b1, 0, 1 }, { "the beacons (paper album) [disc 2] [2009 mono remaster]", "the beacons", b2, 0, 1 },
                    { "paper album (disk 1) [mfsl]", "the beacons", a1, 0, 2 }, { "paper album (disk 2) [mfsl]", "beacons", a2, 0, 2 },
                    { "1967: citrus weather 1/2", "the harbour boys", a1, 3, 3 }, { "1967: citrus weather 2/2", "the harbour boys", a2, 3, 3 }, { "1967 - citrus weather", "harbour boys", b1, 3, 3 },
                    { "citrus weather - disc 2", "the harbour boys", x2, 3, 3 }, { "evergale", "the pullovers", a1, 4, 4 }, { "the pullovers - evergale (1994)", "pullovers", un, 4, 5 },
                    { "live 1/2", "the beacons", a1, 6, 6 }, { "paper album (disk 1)", "perch", a1, 7, 7 },
                    { "volume 1 (1980-1982)", "eighties complete", a1, 8, 2 + 8 }, { "volume 2 1982-1984", "eighties complete", a2, 8, 2 + 8 }, { "volume 5 more german artists", "eighties complete", b1, 8, 2 + 8 }, { "volume 1", "salt & pine", a1, 9, 9 }, { "volume 2", "salt & pine", a2, 11, 11 },
                    { "velvet parallax iv", "velvet parallax", a1, 12, 12 }, { "velvet parallax - the complete studio recordings -1971 velvet parallax iv", "velvet parallax", z1, 12, 13 }, { "velvet parallax iv (deluxe edition)", "velvet parallax", dx, 12, 16 }, { "the complete studio recordings - 1970 velvet parallax iii", "velvet parallax", a2, 17, 17 }, { "the tide returns at nine", "velvet parallax", li, 14, 14 }, { "the very best of hana orlov [disc 1]", "hana orlov", a1, 15, 15 }, { "the very best of hana orlov [disc 2]", "hana orlov", a2, 15, 15 } };
                enum { N = sizeof W / sizeof *W };
                for (int turn = 0; turn < N; turn++) for (int own = 0; own < 2; own++) {
                    eta_cover c[N]; int r[N]; char id[N][4];
                    uint8_t pics[N][ETA_SPOTS]; eta_content sung[N][3];
#define W_(i) W[((i) + turn) % N]
                    for (int i = 0; i < N; i++) { memset(pics[i], ((i + turn) % N) * 8, ETA_SPOTS); snprintf(id[i], 4, "%d", (i * 5) % N); c[i] = (eta_cover){ W_(i).title, W_(i).by, id[i], W_(i).own == 2 || W_(i).own == 10 ? NULL : pics[i], -1, .1 * i, W_(i).own != 2 && W_(i).own != 10, false, true, false, 3, sung[i] }; for (int j = 0; j < 3; j++) { sung[i][j] = W_(i).s[j]; sung[i][j].seconds += 50 * W_(i).is; } }   /* others have other songs */
                    assert(eta_together_if(c, N, r, !own));
                    for (int i = 0; i < N; i++) for (int k = 0; k < i; k++) {
                        bool want = own ? W_(i).own == W_(k).own : W_(i).is == W_(k).is;
                        if ((r[i] == r[k]) != want) fprintf(stderr, "%d %d: %s | %s\n", turn, own, c[i].title, c[k].title);
                        assert((r[i] == r[k]) == want);
                    }
                }
            }
            {   /* pairs tagged the way real libraries are, with made-up names. one: they are one album */
                const struct { bool one; const char *a, *by_a; eta_content sa[12]; const char *b, *by_b; eta_content sb[12]; } R[] = {
                    { true, "velvet parallax - the complete studio recordings -1971 velvet parallax iv", "velvet parallax", { { "black kite", 297, 520 }, { "four lamp", 285, 525 }, { "going to kestrel bay", 211, 526 }, { "misty lantrn walk", 278, 524 }, { "rope and tide", 220, 521 }, { "stairwell toharbour", 483, 523 }, { "the ballad of undertow", 352, 522 }, { "when the gaets freeez", 427, 527 } }, "iv", "velvet parallax", { { "black kite", 297, 1 }, { "four lamps", 284, 6 }, { "going to kestrel bay", 215, 7 }, { "misty lantern walk", 279, 5 }, { "rope and tide", 221, 2 }, { "stairwell to harbour", 482, 4 }, { "the ballad of undertow", 351, 3 }, { "when the gates freeze", 429, 8 } } },
                    { true, "inkroom", "the quiet engines", { { "copper (oak and lantern)", 247, 1419 }, { "dollars & dust (rho)", 224, 1422 }, { "hard frost (noa)", 157, 1421 }, { "hollow drum (mo dale and jon reed)", 199, 1425 }, { "hope you're early (q-bit)", 131, 1426 }, { "on the landing (mo dale)", 160, 1420 }, { "stay low (ravenna)", 154, 1424 }, { "why can't i find it (nina orlov)", 258, 1423 } }, "inkroom vvr-725582j", "the quiet engines", { { "mo dale jon reed hollow drum", 198, 1408 }, { "mo dale on the landing", 158, 1404 }, { "nina orlov why can't i find it", 256, 1406 }, { "noa hard frost", 156, 1405 }, { "oak lantern copper", 247, 1403 }, { "q-bit hope you're early", 129, 1409 }, { "ravenna stay low", 152, 1407 } } },
                    { true, "orlov/aveline", "hana orlov & sol aveline", { { "corvalho (quiet harbour)", 256, 5 }, { "desalinho (off centre)", 255, 4 }, { "doravante", 166, 2 }, { "o grande mar", 327, 7 }, { "para naveghar meu veleiro", 305, 3 }, { "so danco lento", 225, 6 }, { "the lamp from itapoa", 324, 1 }, { "vivo remando", 184, 8 } }, "orlov aveline [sacd rip]", "hana orlov", { { "corvalho", 257, 16 }, { "desalinho", 248, 15 }, { "doravante", 167, 13 }, { "o grande mar", 327, 18 }, { "p'ra navegar meu veleiro", 307, 14 }, { "so danco lento", 221, 17 }, { "the lamp from itapoa", 321, 12 }, { "vivo remando", 179, 19 } } },
                    { true, "partners in chalk", "finch, marlow", { { "escapade", 276, 1 }, { "lunch bell", 276, 4 }, { "northbound", 170, 3 }, { "partners in chalk", 312, 2 } }, "partners in chalk", "marlow finch", { { "escapade", 276, 1 }, { "lunch bell", 280, 4 }, { "northbound", 172, 3 }, { "partners in chalk", 316, 2 } } },
                    { true, "mind the lanterns [mfsl]", "sol aveline", { { "century clock", 224, 5 }, { "even the ladders", 240, 3 }, { "half a meridian", 267, 2 }, { "reservoir", 202, 1 } }, "mind the lanterns", "sol aveline and the harbourmasters", { { "century clock", 224, 5 }, { "even the ladders", 239, 3 }, { "half a meridian", 266, 2 }, { "reservoir", 201, 1 } } },
                    { true, "early lighting", "odalys verne", { { "all through the harbour", 395, 9 }, { "early lighting", 428, 5 }, { "polka lines", 351, 3 }, { "rainy desk", 345, 4 }, { "that old ferry", 349, 2 }, { "when odette waved me", 344, 1 } }, "early lighting - rca", "odalys verne", { { "early lighting", 429, 371 }, { "polka lines", 352, 369 }, { "rainy desk", 343, 370 }, { "rude old clock", 342, 375 }, { "that old ferry", 348, 368 }, { "when odette waves me", 348, 367 } } },
                    { true, "undertow [1990 harbour bros. 4512-20871-2] germany", "paper comets", { { "don't settle", 192, 698 }, { "drifts", 257, 696 }, { "never coming round again", 134, 697 }, { "second hand maps", 166, 695 } }, "undertow", "paper comets", { { "don't settle", 193, 4 }, { "drifts", 258, 2 }, { "go your slow way", 223, 5 }, { "never coming round again", 124, 3 }, { "second hand maps", 168, 1 }, { "silver spoons", 273, 6 }, { "the chalk", 268, 7 } } },
                    { true, "reflectors (10-year anniversary edition)", "tessellate kids", { { "asteria", 161, 6 }, { "bound", 203, 1 }, { "carry us along", 190, 3 }, { "dusk", 255, 5 }, { "julian", 228, 2 }, { "mystery crowd", 265, 4 }, { "reflectors", 168, 7 } }, "reflectors (delux edition)", "tessellate kids", { { "01 bound", 203, 0 }, { "02 julian", 228, 0 }, { "03 carry us along", 190, 0 }, { "05 dusk", 254, 0 }, { "06 asteria", 162, 0 }, { "07 reflectors", 168, 0 } } },
                    { true, "the man who drew the map", "ivory meridian", { { "all the mapmen", 341, 2 }, { "black coastal road", 216, 3 }, { "sailor machine", 269, 6 }, { "she left me chalk", 256, 7 }, { "the surveyors", 224, 9 }, { "width of a canal", 489, 1 } }, "the man who drew the map (remastered)", "ivory meridian", { { "after noon", 235, 4 }, { "all the mapmen", 340, 2 }, { "black coastal road", 216, 3 }, { "running gate", 195, 5 }, { "she left me chalk", 256, 7 }, { "the width of a canal", 488, 1 } } },
                    { true, "countdown to evening", "nine lantern street", { { "countdown", 259, 7 }, { "forecast of a dune", 257, 4 }, { "sweeping buckets", 302, 5 }, { "symphony of instruction", 242, 2 }, { "this was my lift", 225, 6 } }, "countdown to evening [mfsl]", "nine lantern street", { { "crown of wires", 198, 1641 }, { "forecast of a dune", 263, 1636 }, { "psaltery (demo)", 322, 1643 }, { "sweeping buckets", 327, 1637 }, { "symphony of instruction", 248, 1635 }, { "this was my lift", 223, 1638 } } },
                    { true, "aveline comes alight! - disc 1 (mfsl)", "petra aveline", { { "dovetail wah", 335, 1686 }, { "show me the map", 274, 1687 }, { "something's humming", 340, 1685 } }, "aveline comes alight cd2", "petra aveline", { { "mortar", 337, 1680 }, { "penny for your thimble", 82, 1679 }, { "shiver on", 214, 1681 } } },
                    { true, "gravel [bonus cd]", "juniper static", { { "alder wine", 200, 1482 }, { "lost hallway", 264, 1481 }, { "parchment farm hymn", 378, 1484 } }, "gravel", "juniper static", { { "last gondola", 275, 3 }, { "lilac lane", 272, 4 }, { "mosaic pin", 342, 1 } } },
                    { true, "brackets (bonus cd - the attic sessions)", "the quiet engines", { { "chop", 100, 1 }, { "keep", 200, 2 }, { "oslo", 300, 3 } }, "brackets", "the quiet engines", { { "hollerin'", 251, 3 }, { "next gate", 198, 1 }, { "tighten down", 211, 2 } } },
                    { true, "gold (side 4)", "hana orlov", { { "folds", 241, 804 }, { "rosewater", 236, 803 }, { "sweet black maple", 155, 805 } }, "gold", "hana orlov", { { "answering bird", 184, 3 }, { "firebrick", 171, 2 }, { "new yard", 227, 1 } } },
                    { true, "kaleido (red album)", "kaleido", { { "greatest map (variations)", 352, 2 }, { "it's early", 190, 11 }, { "the anchor and the oar", 406, 10 } }, "kaleido (the red album)", "kaleido", { { "pins and beads", 189, 2102 }, { "the greatest map", 352, 2101 }, { "troubadour", 164, 2100 } } },
                    { true, "kaleido (the red album)", "kaleido", { { "daylight", 242, 2104 }, { "driftin'", 311, 2105 }, { "greatest map", 352, 2101 }, { "heath songs", 245, 2103 }, { "thought i saw", 181, 2106 }, { "troubadour", 164, 2100 } }, "kaleido", "kaleido", { { "daylight", 242, 5 }, { "driftin'", 311, 6 }, { "heath songs", 245, 4 }, { "miss swallow", 242, 11 }, { "thought i saw", 181, 7 }, { "troubadour", 164, 1 } } },
                    { true, "almanac live", "static mill", { { "backdrift", 226, 2 }, { "contour", 350, 4 }, { "spyglass", 351, 11 }, { "the nib", 245, 1 }, { "typeface", 252, 8 } }, "almanac", "static mill", { { "backdrift", 201, 2 }, { "clay", 245, 3 }, { "no reply", 241, 5 }, { "spyglass", 201, 4 }, { "the nib", 177, 1 } } },
                    { true, "citrus hours (studio)", "copper fable", { { "granite meadows", 446, 348 }, { "syllabus part one", 68, 344 }, { "syllabus part three", 109, 346 }, { "syllabus part two", 210, 345 } }, "citrus hours - studio album", "copper fable", { { "granite meadows", 447, 5 }, { "syllabus - part one", 69, 1 }, { "syllabus - part three", 109, 3 }, { "syllabus - part two", 210, 2 } } },
                    { true, "window for two (promo)", "copper fable", { { "harbour lights off", 309, 3 }, { "shiver on (part one)", 820, 1 }, { "weather for two", 447, 2 }, { "window for two", 333, 4 } }, "window for two", "copper fable", { { "harbour lights off", 324, 3 }, { "shiver on (parts i-v)", 818, 1 }, { "weather for two", 449, 2 }, { "window for two", 317, 4 } } },
                    { false, "kaleido (rarities edition)", "kaleido", { { "alpha", 200, 1 }, { "beta", 210, 2 }, { "gamma", 220, 3 } }, "kaleido", "kaleido", { { "bell without a ferry", 161, 3 }, { "map for juno", 205, 1 }, { "nobody's ferry", 187, 2 } } },
                    { false, "kaleido (the green album)", "kaleido", { { "dust on the dial", 179, 1 }, { "hatch pipe", 186, 3 }, { "phonograph", 139, 2 } }, "kaleido (the blue album)", "kaleido", { { "bell without a ferry", 161, 3 }, { "map for juno", 205, 1 }, { "nobody's ferry", 187, 2 } } },
                    { false, "letters to a lighthouse", "the paper comets", { { "on the road", 225, 2 }, { "speak to us", 80, 1 }, { "tide", 420, 3 } }, "letters to a lighthouse", "copper fable", { { "on the road", 225, 2 }, { "speak to us", 68, 1 }, { "tide", 413, 3 } } },
                    { false, "chance of rain 2", "ivo lind", { { "one", 100, 1 }, { "three", 300, 3 }, { "two", 200, 2 } }, "chance of rain", "ivo lind", { { "five", 250, 2 }, { "four", 150, 1 }, { "six", 350, 3 } } },
                    { false, "lattice - greatest hits", "lattice", { { "balsa", 184, 3 }, { "dozin' time", 252, 4 }, { "slow tram to verity", 174, 5 }, { "what i drew", 171, 1 }, { "wrong wave", 137, 2 } }, "lattice", "lattice", { { "garden gate", 261, 1 }, { "same in the east", 157, 4 }, { "what i drew", 171, 2 }, { "wrong wave", 137, 3 } } },
                    { false, "live at the orchard theatre", "slow neon", { { "first fire", 300, 1 }, { "four ferrymen", 330, 3 }, { "phantom lamp", 310, 2 }, { "whirligig", 280, 4 } }, "live at the harbour theatre", "slow neon", { { "first fire", 320, 1 }, { "four ferrymen", 350, 3 }, { "phantom lamp", 290, 2 }, { "whirligig", 260, 4 } } },
                    { false, "gravel around the world", "juniper static", { { "eternal lift", 293, 9 }, { "mosaic pin", 726, 3 }, { "so rural", 323, 2 } }, "gravel", "juniper static", { { "eternal lift", 292, 9 }, { "mosaic pin", 342, 1 }, { "so rural", 283, 5 } } }
                };
                bool wrong = false;
                for (size_t i = 0; i < sizeof R / sizeof *R; i++) {
                    uint8_t pic[2][ETA_SPOTS]; memset(pic[0], 20, ETA_SPOTS); memset(pic[1], 220, ETA_SPOTS);
                    int r[2], na = 0, nb = 0;
                    while (na < 12 && R[i].sa[na].title) na++;
                    while (nb < 12 && R[i].sb[nb].title) nb++;
                    const eta_cover c[2] = { { R[i].a, R[i].by_a, "a", pic[0], -1, .1, true, false, true, false, na, R[i].sa }, { R[i].b, R[i].by_b, "b", pic[1], -1, .9, true, false, true, false, nb, R[i].sb } };
                    assert(eta_together_if(c, 2, r, true));
                    if ((r[0] == r[1]) != R[i].one) { fprintf(stderr, "%s | %s: %s\n", R[i].a, R[i].b, R[i].one ? "two, not one" : "one, not two"); wrong = true; }
                }
                assert(!wrong);
            }
            for (size_t i = 0; i < sizeof T / sizeof *T; i++) for (int turn = 0; turn < 2; turn++) {
                eta_cover c[2]; int r[2];
                c[turn] = (eta_cover){ T[i].a, "y", "0", p[0], -1, .5, true, false, true, false, 4, st };
                c[!turn] = (eta_cover){ T[i].b, T[i].by, "1", p[1], -1, .5, true, false, true, false, T[i].n, T[i].s };
                assert(eta_together(c, 2, r) && (r[0] == r[1]) == T[i].one);
                if (T[i].one) { c[1].small = c[0].small; assert(eta_together_if(c, 2, r, false) && r[0] != r[1]); c[1].title = c[0].title; assert(eta_together_if(c, 2, r, false) && r[0] == r[1]); }   /* each by itself, even with the same cover, but copies are one */
            }
        }
        {   /* track numbers that look wrong, and those that only look so */
#define ODD(...) odd_of((int[]){ __VA_ARGS__ }, sizeof (int[]){ __VA_ARGS__ } / sizeof(int), false)
#define COPIES(...) odd_of((int[]){ __VA_ARGS__ }, sizeof (int[]){ __VA_ARGS__ } / sizeof(int), true)
            eta_odd o = ODD(1403, 1404, 1405, 1406);
            assert(o.kind == ETA_ODD_HIGH && o.number == 1406);
            assert(ODD(1, 2, 3, 4, 141, 142).kind == ETA_ODD_HIGH && ODD(32, 33, 34).kind == ETA_ODD_HIGH && ODD(202, 203, 204).kind == ETA_ODD_HIGH && ODD(1, 1987).number == 1987);
            o = ODD(1, 1, 1);
            assert(o.kind == ETA_ODD_SAME && o.number == 1 && o.songs == 3);
            o = ODD(5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5); assert(o.kind == ETA_ODD_SAME && o.number == 5 && o.songs == 11);
            assert(ODD(1, 1, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12).kind == ETA_ODD_SAME);   /* a song twice, and one that should be 13 */
            assert(!ODD(1, 2, 3).kind && !ODD(1999).kind && !ODD(0, 0, 0, 0).kind && !ODD(1, 1, 2, 3).kind);
            int box[600], n = 0;
            for (int t = 1; t <= 60; t++) box[n++] = t;
            assert(!odd_of(box, 60, false).kind && !ODD(1, 7, 15, 24, 33, 41).kind && !ODD(24, 25, 26, 27, 28, 29, 30, 31, 32).kind);   /* a long album, some of its songs, disc 2 that goes on from disc 1 */
            for (int d = n = 0; d < 11; d++) for (int t = 1; t <= 32 - 2 * d; t++) box[n++] = t;
            assert(!odd_of(box, (size_t)n, false).kind);   /* a box of 11 discs, each a little shorter */
            assert(!ODD(1, 1, 1, 2, 2, 2, 3, 3).kind && !ODD(101, 102, 103, 201, 202, 203, 301, 302).kind);   /* discs, in one folder or in their numbers */
            for (int t = n = 0; t < 35; t++) { box[n++] = 101 + t; box[n++] = 201 + t; }
            assert(!odd_of(box, (size_t)n, false).kind);
            assert(!COPIES(1, 1, 1).kind && !COPIES(1, 1, 1, 2, 2, 2).kind);   /* one song, three files */
            for (int k = 0; k < 20000; k++) {   /* anything a tag can say */
                static const int some[] = { 0, 1, 2, 3, 30, 31, 100, 101, 201, 999, 1000, 2147483647, -1, -2147483647 - 1 };
                size_t m = any(9);
                int *t = malloc((m + 1) * sizeof *t);
                for (size_t i = 0; i < m; i++) t[i] = some[any(sizeof some / sizeof *some)];
                o = odd_of(t, m, any(2)); assert(o.kind >= ETA_ODD_NOT && o.kind <= ETA_ODD_SAME && (m > 1 || !o.kind));
                free(t);
            }
        }
        eta_momentum m = { 0 };
        double far = 0;
        for (int i = 0; i < 20; i++) far += eta_scroll(&m, 1, i * 0.1);
        assert(far == 20 && eta_scroll(&m, 10, 2) == 20 && eta_scroll(&m, -1, 2.1) == -1 && eta_scroll(&m, 200, 2.2) == 2000 && eta_scroll(&m, 1, 9) == 1);
        /* the order is one: never a before b and b before a, and what is smaller than the smaller one is the smallest */
        static const char *const W[] = { "", "a", "b", "c" };
        for (int o = 0; o <= ETA_BY_DATE; o++) for (int k = 0; k < 40000; k++) {
            eta_sortable x[3];
            for (int i = 0; i < 3; i++) x[i] = (eta_sortable){ W[any(3)], W[any(3)], W[1 + i], W[any(3)], any(3) * 63, any(3), any(4) ? any(5) / 9.0 : INFINITY, (int)any(5) - 1, any(3) ? 1950 + (int)any(3) : 0, (int)any(3) * 101, W[any(3)] };
#define L(i, j) (eta_compare(o, &x[i], &x[j]) < 0)
            assert(L(0, 1) != L(1, 0) && !eta_compare(o, x, x) && !(L(0, 1) && L(1, 2) && L(2, 0)) && !(L(1, 0) && L(2, 1) && L(0, 2)));
        }
        {   /* which names of the sections stay on the bar */
            eta_label l[] = { { .start = 0, .end = 100, .width = 200 }, { .start = 100, .end = 110, .width = 50 }, { .start = 110, .end = 400, .width = 60 }, { .start = 400, .end = 490, .width = 40 }, { .start = 490, .end = 500, .width = 60 } };
            eta_labels(l, 5, 500, -1);   /* the first is cut short before the longest, the second has no room, nor has the last, which would end past the bar */
            assert(l[0].x == 0 && l[0].shown == 96 && !l[1].shown && l[2].x == 110 && l[2].shown == 60 && l[3].x == 400 && l[3].shown == 40 && !l[4].shown);
            eta_labels(l, 5, 500, 0); assert(l[0].shown == 200 && !l[2].shown && l[3].shown == 40);   /* where you are: whole, and what was in its way is gone */
            eta_labels(l, 5, 500, 4); assert(l[4].x == 440 && l[4].shown == 60 && !l[3].shown && l[2].shown == 60);
            eta_label c[] = { { .start = 0, .end = 200, .width = 230 }, { .start = 200, .end = 290, .width = 60 }, { .start = 290, .end = 300, .width = 50 } };
            eta_labels(c, 3, 400, -1); assert(c[0].shown == 230 && c[1].x == 244 && c[1].shown == 60 && !c[2].shown);   /* a little on, but not past the middle of its section */
            eta_labels(c, 3, 400, 2); assert(c[2].x == 290 && c[2].shown == 50 && c[0].shown == 230 && !c[1].shown);
            eta_label d[] = { { .start = 0, .end = 200, .width = 300 }, { .start = 200, .end = 290, .width = 60 } };
            eta_labels(d, 2, 400, 1); assert(d[1].x == 200 && d[1].shown == 60 && d[0].shown == 186);   /* cut short before where you are */
            for (int k = 0; k < 20000; k++) {
                eta_label r[30];
                int n = (int)any(31), at = 0, here = (int)any(32) - 1;
                double length = 200 + any(1000);
                for (int i = 0; i < n; i++) { int e = at + (int)any(60); r[i] = (eta_label){ .start = at, .end = e, .width = 20 + any(300) }; at = e; }
                for (int i = 0; i < n; i++) { r[i].start *= length / (at + 1); r[i].end *= length / (at + 1); }
                eta_labels(r, n, length, here);
                if (here >= 0 && here < n) assert(r[here].shown == fmin(r[here].width, length));
                for (int i = 0; i < n; i++) {
                    assert(r[i].shown >= 0 && (!r[i].shown || (r[i].x >= 0 && r[i].x + r[i].shown <= length + 1e-6 && (r[i].shown >= 60 || r[i].shown == r[i].width))));
                    for (int j = 0; j < i; j++) assert(!r[i].shown || !r[j].shown || r[i].x + r[i].shown + 14 <= r[j].x + 1e-6 || r[j].x + r[j].shown + 14 <= r[i].x + 1e-6);
                }
            }
        }
    }
    assert(eta_name_fit(S("sol aveline"), S("sol aveline")) == 0 && eta_name_fit(S("sol aveline"), S("sol a")) == 1 && eta_name_fit(S("sol aveline"), S("ave")) == 2 && eta_name_fit(S("sol aveline"), S("vel")) == 3);
    assert(eta_name_fit(S("odalys verne"), S("odlys verne")) == 4 && eta_name_fit(S("sol aveline"), S("solaveline")) >= 4 && eta_name_fit(S("sol aveline"), S("saveline")) >= 4 && eta_name_fit(S("odalys verne"), S("over")) == 5);
    assert(eta_name_fit(S("x2"), S("x2")) == 0 && eta_name_fit(S("x2 live"), S("x2")) == -1 && eta_name_fit(S("odalys verne"), S("ods")) == -1 && eta_name_fit(S("abc"), S("")) == -1 && eta_name_fit(S("sol aveline"), S("   ")) == -1);
    {   /* a cover that was chosen says so at its start, and nothing is read behind what is there */
        uint8_t j[22] = "\xFF\xD8\xFF\xFE\0\x12", p[65] = "\x89PNG";
        memcpy(j + 6, "ETA chosen cover", 16); memcpy(p + 37, "tEXtComment\0ETA chosen cover", 28);
        assert(eta_chosen_cover(j, 22) && eta_chosen_cover(p, 65) && !eta_chosen_cover(j, 21) && !eta_chosen_cover(p, 64) && !eta_chosen_cover(p, 0));
        j[21] = 'x'; p[0] = 0; assert(!eta_chosen_cover(j, 22) && !eta_chosen_cover(p, 65));
    }
    test_glow();
    puts("LibraryCore: ok");
    return 0;
}
