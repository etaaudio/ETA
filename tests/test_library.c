/* The Windows player's tags, library, search, order and tempo: windows/tags.c and library.c, the same answers as the Mac's eta-library. */
#include "../windows/library.h"
#include "../windows/release.h"
#include <assert.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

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
    for (size_t i = 0; i < k.songs.cap; i++) if (k.songs.k[i]) { const song *s = k.songs.v[i]; album_id(s, id, sizeof id); keep_look(&k, id, !strcmp(s->album, "Discovery") ? (look){ 0.6, 0.4, true } : !strcmp(s->album, "Homogenic") ? (look){ 0, 0.5, true } : (look){ -1, 0.1, true }); }
    return k;
}
static void end(keep *k)
{
    for (size_t i = 0; i < k->songs.cap; i++) if (k->songs.k[i]) song_drop(k->songs.v[i]);
    for (size_t i = 0; i < k->looks.cap; i++) if (k->looks.k[i]) free(k->looks.v[i]);
    for (int i = 0; i < k->nfolders; i++) free(k->folders[i]);
    free(k->folders); map_free(&k->songs); map_free(&k->looks);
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
    shelf *s = shelf_make(&k);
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

    for (int o = BY_COLOUR; o <= BY_BOTH; o++) {
        album **row;
        search f = search_parse("");
        n = search_row(&f, s, (order)o, &row);
        strip p = strip_make(row, n, (order)o);
        double c[160], u[160], v[160];
        for (int i = 0; i < n; i++) assert(p.at[i] >= 0 && p.at[i] <= 1 && (!i || p.at[i] >= p.at[i - 1]) && fabs(strip_place(&p, p.at[i]) - i) < 0.02);
        strip_crowd(&p, 160, c); strip_hues(&p, row, 160, u, v);
        for (int i = 0; i < 160; i++) assert(c[i] >= 0 && c[i] <= 1 && u[i] >= 0 && u[i] <= 1);
        strip_free(&p); free(row);
    }
    shelf *none = shelf_make(&(keep){ 0 });
    assert(!none->n && !strcmp(names("x", none, BY_TEMPO), ""));
    strip p = strip_make(NULL, 0, BY_FORMAT); assert(strip_place(&p, 0.5) <= 0.01); strip_free(&p);
    shelf_free(none);

    char *text; size_t len;   /* the index: what is written is what is read, and half a file is known as one */
    FILE *f = open_memstream(&text, &len); assert(keep_save(&k, f)); fclose(f);
    keep b = { 0 };
    f = fmemopen(text, len, "rb"); assert(keep_load(&b, f)); fclose(f);
    assert(b.songs.n == 6 && b.looks.n == 4 && b.nfolders == 1);
    shelf *t = shelf_make(&b);
    assert(!strcmp(names("bjork", t, BY_TEMPO), "Homogenic") && !strcmp(names("blue", t, BY_TEMPO), "Discovery|Kind of Blue"));
    keep_filter(&b, not_gone, NULL); assert(b.songs.n == 5 && b.looks.n == 3 && !strcmp(names("so what", t, BY_TEMPO), "Kind of Blue"));   /* the shelf still has its songs */
    assert(!keep_add(&b, "M:\\a\\blue") && keep_add(&b, "M:\\") && b.nfolders == 1);
    end(&b); shelf_free(t);
    f = fmemopen(text, len / 2, "rb"); b = (keep){ 0 }; assert(!keep_load(&b, f)); fclose(f); end(&b); free(text);
    shelf_free(s); end(&k);
    printf("ok   library: albums, search, orders, hints, strip and index\n");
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

int main(void) { test_tags(); test_library(); test_tempo(); test_release(); }
