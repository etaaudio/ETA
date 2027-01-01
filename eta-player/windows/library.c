/* Songs, albums, search and order: see library.h. SPDX-License-Identifier: MIT */
#include "library.h"
#include "json.h"
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <strings.h>
#include <wchar.h>
#include <wctype.h>
#endif

/* ---- memory: blocks that go all at once ---- */

struct block { struct block *next; size_t used, cap; char d[]; };
static void *take(struct block **m, size_t n)
{
    n = (n + 15) & ~(size_t)15;
    if (!*m || (*m)->cap - (*m)->used < n) {
        size_t c = n > 1 << 16 ? n : 1 << 16;
        struct block *b = malloc(sizeof *b + 16 + c);
        if (!b) abort();   /* a player without 64 KB can't go on */
        b->next = *m; b->used = 0; b->cap = c;
        *m = b;
    }
    void *p = (*m)->d + (*m)->used;
    (*m)->used += n;
    return p;
}
static char *text_in(struct block **m, const char *s) { size_t n = strlen(s) + 1; return memcpy(take(m, n), s, n); }
static char *take_two(struct block **m, const char *a, const char *b) { size_t n = strlen(a); char *t = take(m, n + strlen(b) + 1); memcpy(t, a, n); strcpy(t + n, b); return t; }

/* ---- a table of names ---- */

static size_t hash(const char *s) { uint64_t h = 1469598103934665603ULL; for (; *s; s++) { h ^= (uint8_t)*s; h *= 1099511628211ULL; } return (size_t)(h ^ h >> 32); }

void **map_at(map *m, const char *key, bool add)
{
    if (add && 2 * m->n >= m->cap) {
        map b = { calloc(m->cap ? 2 * m->cap : 64, sizeof(char *)), calloc(m->cap ? 2 * m->cap : 64, sizeof(void *)), m->n, m->cap ? 2 * m->cap : 64 };
        if (!b.k || !b.v) abort();
        for (size_t i = 0; i < m->cap; i++) if (m->k[i]) {
            size_t j = hash(m->k[i]) & (b.cap - 1);
            while (b.k[j]) j = (j + 1) & (b.cap - 1);
            b.k[j] = m->k[i]; b.v[j] = m->v[i];
        }
        free(m->k); free(m->v);
        *m = b;
    }
    if (!m->cap) return NULL;
    size_t i = hash(key) & (m->cap - 1);
    for (; m->k[i]; i = (i + 1) & (m->cap - 1)) if (!strcmp(m->k[i], key)) return &m->v[i];
    if (!add) return NULL;
    if (!(m->k[i] = strdup(key))) abort();
    m->n++;
    return &m->v[i];
}
void map_free(map *m) { for (size_t i = 0; i < m->cap; i++) free(m->k[i]); free(m->k); free(m->v); memset(m, 0, sizeof *m); }

/* ---- text ---- */

void plain_text(const char *s, char *out, size_t cap)
{
    size_t n = strlen(s);
    if (n < cap && eta_fold((const uint8_t *)s, n, (uint8_t *)out)) { out[n] = 0; return; }
#ifdef _WIN32
    wchar_t w[1024], d[2048];
    int k = MultiByteToWideChar(CP_UTF8, 0, s, -1, w, NEL(w)), j = 0;
    if (k <= 0) { snprintf(out, cap, "%.1000s", s); return; }
    int l = NormalizeString(NormalizationKD, w, -1, d, NEL(d));
    if (l <= 0) { memcpy(d, w, (size_t)k * sizeof *w); l = k; }
    for (int i = 0; i < l; i++) if (d[i] < 0x300 || d[i] > 0x36F) d[j++] = d[i];   /* without its accents */
    CharLowerBuffW(d, (DWORD)j);
    if (WideCharToMultiByte(CP_UTF8, 0, d, -1, out, (int)cap, NULL, NULL) <= 0) out[cap - 1] = 0;
#else   /* for the tests: Latin letters and the wide colon */
    static const char BASE[] = "aaaaaaaceeeeiiiidnooooo oouuuuypsaaaaaaaceeeeiiiidnooooo oouuuuypy";
    size_t o = 0;
    for (size_t i = 0; i < n && o + 2 < cap; i++) {
        uint8_t c = (uint8_t)s[i], e = (uint8_t)s[i + 1];
        if (c == 0xC3 && e >= 0x80 && e < 0xC0 && BASE[e - 0x80] != ' ') out[o++] = BASE[e - 0x80], i++;
        else if (!strncmp(s + i, "\xEF\xBC\x9A", 3)) out[o++] = ':', i += 2;   /* a full-width colon, as Windows does */
        else out[o++] = (char)(c < 0x80 ? tolower(c) : c);
    }
    out[o] = 0;
#endif
}

/* ---- names for an album without tags ---- */

static const char *most_say(char *const *all, int n)   /* what more than half of them say, or "" */
{
    const char *is = "";
    int lead = 0, times = 0;
    for (int i = 0; i < n; i++) { if (!lead) is = all[i]; lead += strcmp(all[i], is) ? -1 : 1; }
    for (int i = 0; i < n; i++) times += !strcmp(all[i], is);
    return times * 2 > n ? is : "";
}
static const char *after_year(const char *s)   /* "1976 - Title"; "1984" and "1973-03-04" stay */
{
    if ((strncmp(s, "19", 2) && strncmp(s, "20", 2)) || !isdigit((unsigned char)s[2]) || !isdigit((unsigned char)s[3])) return s;
    const char *p = s + 4 + strspn(s + 4, " ");
    if (*p != '-') return s;
    const char *q = p + 1 + strspn(p + 1, " ");
    return !*q || (q == p + 1 && isdigit((unsigned char)*q)) ? s : q;
}
void album_named(const char *folder, const char *const *songs, const char *const *by, int n, const char *artist, const char *title, album_names *out)
{
    char **artists = calloc((size_t)n + 1, sizeof *artists), **titles = calloc((size_t)n + 1, sizeof *titles), name[800];
    if (!artists || !titles) abort();
    for (int i = 0; i < n; i++) {
        tags t = { 0 };
        eta_tags_from_name(songs[i], &t);
        const char *a = t.artist ? t.artist : "", *b = t.album ? t.album : "";
        if (!a[strspn(a, "0123456789")]) a = "";   /* "1976 - Title" isn't by 1976 */
        if (eta_disc((const uint8_t *)b, strlen(b)) == 1) b = "";   /* the folder of a box's disc */
        if (!(artists[i] = strdup(a)) || !(titles[i] = strdup(b))) abort();
        eta_tags_free(&t);
    }
    *out = (album_names){ 0 };
    snprintf(out->artist, sizeof out->artist, "%s", artist[0] ? artist : most_say((char *const *)by, n));
    if (!out->artist[0]) { snprintf(out->artist, sizeof out->artist, "%s", most_say(artists, n)); out->guessed = out->artist[0]; }
    snprintf(out->title, sizeof out->title, "%s", title);
    if (!title[0]) {
        const char *cut = folder;
        for (const char *p = folder; *p; p++) if ((*p == '/' || *p == '\\') && p[1]) cut = p + 1;
        snprintf(name, sizeof name, "%s", cut);
        eta_clean(name);
        const char *whole = after_year(name), *t = after_year(most_say(titles, n));
        snprintf(out->title, sizeof out->title, "%s", t[0] ? t : whole);
        if (strcmp(whole, out->title)) snprintf(out->other, sizeof out->other, "%s", whole);
        out->guessed = true;
    }
    for (int i = 0; i < n; i++) { free(artists[i]); free(titles[i]); }
    free(artists); free(titles);
}
bool album_is(const char *tag, const char *title)
{
    char a[800], b[800];
    plain_text(tag, a, sizeof a); plain_text(title, b, sizeof b);
    size_t n = strlen(b);
    if (!n || strncmp(a, b, n)) return !n && !a[0];
    const char *rest = a + n + strspn(a + n, " ([,-");
    return !a[n] || (rest > a + n && eta_disc((const uint8_t *)rest, strlen(rest)) == 1);
}

static int slash(const char *p) { int at = -1; for (int i = 0; p[i]; i++) if (p[i] == '/' || p[i] == '\\') at = i; return at; }
bool path_inside(const char *path, const char *folder)
{
    size_t n = strlen(folder);
    while (n && (folder[n - 1] == '/' || folder[n - 1] == '\\')) n--;
#ifdef _WIN32
    return !_strnicmp(path, folder, n) && (path[n] == '\\' || path[n] == '/');
#else
    return !strncmp(path, folder, n) && (path[n] == '/' || path[n] == '\\');
#endif
}

/* ---- songs ---- */

static song *make(const char *path, double changed, const char *const v[6], const tags *t, bool heard, int key)
{
    char text[4096], w[1100], year[16] = "";
    size_t n = 0;
    if (t->year) snprintf(year, sizeof year, "%d", t->year);
    const char *all[] = { v[0], v[1], v[2], v[3], v[4], v[5], year, path + slash(path) + 1 };
    for (size_t i = 0; i < NEL(all); i++) {
        char cut[1000];
        snprintf(cut, sizeof cut, "%s", all[i]);
        plain_text(cut, w, sizeof w);
        n += (size_t)snprintf(text + n, sizeof text - n, "%s%s", i ? "\n" : "", w);
        if (n >= sizeof text) { n = sizeof text - 1; break; }
    }
    const char *in[] = { path, v[0], v[1], v[2], v[3], v[4], v[5], text };
    size_t len = sizeof(song);
    for (size_t i = 0; i < NEL(in); i++) len += strlen(in[i]) + 1;
    song *s = calloc(1, len);
    if (!s) abort();
    char *p = (char *)(s + 1), **to[] = { &s->path, &s->title, &s->artist, &s->album, &s->album_artist, &s->genre, &s->composer, &s->text };
    for (size_t i = 0; i < NEL(in); i++) { size_t l = strlen(in[i]) + 1; *to[i] = memcpy(p, in[i], l); p += l; }
    s->changed = changed; s->seconds = t->seconds; s->bpm = t->bpm; s->year = t->year; s->day = t->day; s->track = t->track; s->kbps = t->kbps; s->heard = heard; s->key = key; s->f = t->f; s->refs = 1;
    return s;
}
song *song_new(const char *path, double changed, const tags *all, bool heard)
{
    tags own = *all, *t = &own;
    if (t->original) { int d = eta_first_out(t); t->year = d / 10000; t->day = d % 10000; }   /* from here on the library knows only this date */
#define S(x) ((x) ? (x) : "")
    return make(path, changed, (const char *const[]){ S(t->title), S(t->artist), S(t->album), S(t->album_artist), S(t->genre), S(t->composer) }, t, heard, UNHEARD);
#undef S
}
song *song_heard(const song *s, double bpm, int key)
{
    tags t = { .year = s->year, .day = s->day, .track = s->track, .seconds = s->seconds, .bpm = s->bpm ? s->bpm : bpm, .kbps = s->kbps, .f = s->f };
    return make(s->path, s->changed, (const char *const[]){ s->title, s->artist, s->album, s->album_artist, s->genre, s->composer }, &t, s->heard || !s->bpm, key);
}
bool song_lacks(const song *s) { return s->day == UNDATED || (s->f.kind[0] && !s->f.bits && s->kbps == UNREAD); }
song *song_filled(const song *s, int year, int day, int kbps)
{
    tags t = { .year = year ? year : s->year, .day = day, .track = s->track, .seconds = s->seconds, .bpm = s->bpm, .kbps = kbps, .f = s->f };
    return make(s->path, s->changed, (const char *const[]){ s->title, s->artist, s->album, s->album_artist, s->genre, s->composer }, &t, s->heard, s->key);
}
song *song_ref(song *s) { __atomic_add_fetch(&s->refs, 1, __ATOMIC_RELAXED); return s; }
void song_drop(song *s) { if (s && !__atomic_sub_fetch(&s->refs, 1, __ATOMIC_ACQ_REL)) free(s); }

/* Songs with the same album name in the same folder; "CD 1" and "Disc 2" folders count as the one they are in. */
void album_id(const song *s, char *out, size_t cap)
{
    char dir[1100], a[1100], cut[1000];
    int n = slash(s->path);
    snprintf(dir, sizeof dir, "%.*s", n > 0 ? n : 0, s->path);
    int up = slash(dir);
    if (up > 0 && eta_disc((const uint8_t *)dir + up + 1, strlen(dir + up + 1)) == 1) dir[up] = 0;
    snprintf(cut, sizeof cut, "%s", s->album);
    plain_text(cut, a, sizeof a);
    snprintf(out, cap, "%s\n%s", dir, a);
}

/* ---- what is kept ---- */

void keep_put(keep *k, song *s) { void **v = map_at(&k->songs, s->path, true); song_drop(*v); *v = s; }
void keep_look(keep *k, const char *id, look l, const uint8_t *small)
{
    void **v = map_at(&k->looks, id, true);
    if (!*v && !(*v = malloc(sizeof(sight)))) abort();
    sight *s = *v;
    s->l = l; s->has = small;
    if (small) memcpy(s->small, small, THUMB);
}

void keep_unlook(keep *k, const char *id) { void **v = map_at(&k->looks, id, false); if (v) { free(*v); *v = NULL; } }

void keep_remove(keep *k, const char *f)
{
    int j = 0;
    for (int i = 0; i < k->nfolders; i++) if (strcmp(k->folders[i], f)) k->folders[j++] = k->folders[i]; else free(k->folders[i]);
    k->nfolders = j;
}
#ifdef _WIN32
static bool same_folder(const char *a, const char *b) { return !_stricmp(a, b); }   /* \\NAS\music, \\nas\music */
#else
static bool same_folder(const char *a, const char *b) { return !strcmp(a, b); }
#endif
bool keep_add(keep *k, const char *f)
{
    for (int i = 0; i < k->nfolders; i++) if (same_folder(k->folders[i], f) || path_inside(f, k->folders[i])) return false;
    for (int i = k->nfolders; i-- > 0;) if (path_inside(k->folders[i], f)) { free(k->folders[i]); memmove(k->folders + i, k->folders + i + 1, (size_t)(--k->nfolders - i) * sizeof(char *)); }   /* now part of the new one */
    if (!(k->folders = realloc(k->folders, (size_t)(k->nfolders + 1) * sizeof(char *))) || !(k->folders[k->nfolders++] = strdup(f))) abort();
    return true;
}
void keep_filter(keep *k, bool (*stays)(const song *, void *), void *arg)
{
    map s = { 0 }, l = { 0 };
    char id[2300];
    for (size_t i = 0; i < k->songs.cap; i++) if (k->songs.k[i]) {
        song *g = k->songs.v[i];
        if (!stays(g, arg)) { song_drop(g); continue; }
        *map_at(&s, g->path, true) = g;
        album_id(g, id, sizeof id);
        void **at = map_at(&k->looks, id, false);
        if (at && *at) { *map_at(&l, id, true) = *at; *at = NULL; }
    }
    for (size_t i = 0; i < k->looks.cap; i++) if (k->looks.k[i]) free(k->looks.v[i]);
    map_free(&k->songs); map_free(&k->looks);
    k->songs = s; k->looks = l;
}

/* One line for each folder, song and cover, its values between tabs. The first line has the version. */
#define FIRST "ETA library 1"
bool keep_save(const keep *k, FILE *f)
{
    fprintf(f, FIRST "\n");
    for (int i = 0; i < k->nfolders; i++) fprintf(f, "F\t%s\n", k->folders[i]);
    for (size_t i = 0; i < k->songs.cap; i++) if (k->songs.k[i]) {
        const song *s = k->songs.v[i];
        fprintf(f, "S\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%.3f\t%.3f\t%g\t%d\t%d\t%d\t%s\t%d\t%d\t%d\t%d\t%d\t%d\n", s->path, s->title, s->artist, s->album, s->album_artist, s->genre, s->composer,
                s->changed, s->seconds, s->bpm, s->year, s->track, s->heard, s->f.kind, s->f.rate, s->f.bits, s->f.channels, s->key, s->day, s->kbps);
    }
    for (size_t i = 0; i < k->looks.cap; i++) if (k->looks.k[i] && k->looks.v[i]) {   /* the album's name has a line of its own: its key has a line break */
        const sight *l = k->looks.v[i];
        char hex[2 * THUMB + 1] = "";
        for (int j = 0; l->has && j < THUMB; j++) snprintf(hex + 2 * j, 3, "%02x", l->small[j]);
        const char *nl = strchr(k->looks.k[i], '\n');
        fprintf(f, "L\t%.*s\t%s\t%g\t%g\t%d\t%s\n", (int)(nl - k->looks.k[i]), k->looks.k[i], nl + 1, l->l.hue, l->l.light, l->l.known, hex);
    }
    fprintf(f, "end\n");
    return !ferror(f);
}

/* A list for each field: one value for each song, or for each cover. */
static void list_open(FILE *f, const char *name) { fprintf(f, "%s\"%s\":[", strcmp(name, "folders") ? "," : "{", name); }
static void base64(FILE *f, const uint8_t *b, int n)   /* n: a multiple of 3 */
{
    static const char C64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (; n > 0; n -= 3, b += 3) { putc(C64[b[0] >> 2], f); putc(C64[(b[0] & 3) << 4 | b[1] >> 4], f); putc(C64[(b[1] & 15) << 2 | b[2] >> 6], f); putc(C64[b[2] & 63], f); }
}
_Static_assert(THUMB % 3 == 0, "base64 without padding");
bool keep_json(const keep *k, FILE *f)
{
    enum { TEXTS = 6 };
    static const char *const NAMES[TEXTS] = { "path", "title", "artist", "album", "albumArtist", "genre" };
    map named = { 0 };   /* the albums' names as the tags have them: a cover's key has them without accents */
    char id[2300];
    const char *comma = "";
    #define EACH_SONG for (size_t i = (comma = "", 0); i < k->songs.cap; i++) if (k->songs.k[i] && (s = k->songs.v[i]))
    #define EACH_LOOK for (size_t i = (comma = "", 0); i < k->looks.cap; i++) if (k->looks.k[i] && (l = k->looks.v[i]))
    const song *s;
    const sight *l;
    list_open(f, "folders");
    for (int i = 0; i < k->nfolders; i++) { if (i) putc(',', f); jput(f, k->folders[i]); }
    for (int t = 0; t < TEXTS; t++) {
        putc(']', f); list_open(f, NAMES[t]);
        EACH_SONG { fputs(comma, f); comma = ","; jput(f, (const char *const[TEXTS]){ s->path, s->title, s->artist, s->album, s->album_artist, s->genre }[t]); }
    }
    putc(']', f); list_open(f, "seconds");
    EACH_SONG { fprintf(f, "%s%.3f", comma, isfinite(s->seconds) ? s->seconds : 0); comma = ","; }
    putc(']', f); list_open(f, "bpm");
    EACH_SONG { if (isfinite(s->bpm) && s->bpm > 0) fprintf(f, "%s%g", comma, s->bpm); else fprintf(f, "%snull", comma); comma = ","; album_id(s, id, sizeof id); *map_at(&named, id, true) = s->album; }
    putc(']', f); list_open(f, "lookID");
    EACH_LOOK {
        void **name = map_at(&named, k->looks.k[i], false);
        const char *nl = strchr(k->looks.k[i], '\n');
        if (name) snprintf(id, sizeof id, "%.*s%s", (int)(nl + 1 - k->looks.k[i]), k->looks.k[i], (const char *)*name);
        fputs(comma, f); comma = ","; jput(f, name ? id : k->looks.k[i]);
    }
    putc(']', f); list_open(f, "hue");
    EACH_LOOK { if (l->l.known && l->l.hue >= 0) fprintf(f, "%s%g", comma, l->l.hue); else fprintf(f, "%snull", comma); comma = ","; }
    putc(']', f); list_open(f, "light");
    EACH_LOOK { fprintf(f, "%s%g", comma, l->l.known ? l->l.light : -1); comma = ","; }   /* -1: no cover */
    putc(']', f); list_open(f, "small");
    EACH_LOOK { fputs(comma, f); comma = ","; if (!l->has) { fputs("null", f); continue; } putc('"', f); base64(f, l->small, THUMB); putc('"', f); }
    fputs("]}\n", f);
    #undef EACH_SONG
    #undef EACH_LOOK
    map_free(&named);
    return !ferror(f);
}
static int cut_line(char *l, char **v, int most)
{
    int n = 0;
    l[strcspn(l, "\r\n")] = 0;
    for (char *p = l; p && n < most;) { v[n++] = p; if ((p = strchr(p, '\t'))) *p++ = 0; }
    return n;
}
static int day_kept(int d) { return d >= UNDATED && d <= 1231 ? d : UNDATED; }
static int key_kept(int k) { return k >= UNHEARD && k < 24 ? k : UNHEARD; }
static int nibble(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
static bool unhex(const char *s, uint8_t out[THUMB])
{
    if (strlen(s) != 2 * THUMB) return false;
    for (int i = 0; i < THUMB; i++, s += 2) { int a = nibble(s[0]), b = nibble(s[1]); if (a < 0 || b < 0) return false; out[i] = (uint8_t)(a << 4 | b); }
    return true;
}
/* C numbers whatever the PC's language: this program never calls setlocale. False: not a whole file; what was read is there. */
bool keep_load(keep *k, FILE *f)
{
    static const size_t CAP = 16384;
    char *l = malloc(CAP), *v[22], id[2300];
    bool whole = false;
    if (!l) abort();
    if (!fgets(l, (int)CAP, f) || strncmp(l, FIRST, strlen(FIRST))) { free(l); return false; }
    while (fgets(l, (int)CAP, f)) {
        int n = cut_line(l, v, NEL(v));
        if (n == 2 && *v[0] == 'F') keep_add(k, v[1]);
        else if (n >= 18 && n <= 21 && *v[0] == 'S') {   /* 18 to 20, and 6 below: from before the keys, the days, the bitrates and the small covers */
            tags t = { .seconds = atof(v[9]), .bpm = atof(v[10]), .year = atoi(v[11]), .day = n >= 20 ? day_kept(atoi(v[19])) : UNDATED, .kbps = n == 21 && atoi(v[20]) >= 0 ? atoi(v[20]) : UNREAD, .track = atoi(v[12]), .f = { .rate = atoi(v[15]), .bits = atoi(v[16]), .channels = atoi(v[17]) } };
            snprintf(t.f.kind, sizeof t.f.kind, "%s", v[14]);
            keep_put(k, make(v[1], atof(v[8]), (const char *const *)v + 2, &t, atoi(v[13]) != 0, n >= 19 ? key_kept(atoi(v[18])) : UNHEARD));
        } else if ((n == 6 || n == 7) && *v[0] == 'L') {
            uint8_t small[THUMB];
            snprintf(id, sizeof id, "%s\n%s", v[1], v[2]);
            keep_look(k, id, (look){ atof(v[3]), atof(v[4]), atoi(v[5]) != 0 }, n == 7 && unhex(v[6], small) ? small : NULL);
        } else if (n == 1 && !strcmp(v[0], "end")) whole = true;
    }
    free(l);
    return whole;
}

static void bare(const char *s, char *out, size_t cap) { size_t n = 0; for (; *s && n + 1 < cap; s++) if (isalnum((unsigned char)*s) || (*s & 0x80)) out[n++] = (char)tolower((unsigned char)*s); out[n] = 0; }

/* ---- small covers kept on this computer ---- */

uint64_t sum_of(const void *p, size_t n, uint64_t s)
{
    if (!s) s = 14695981039346656037u;
    for (const uint8_t *b = p; n--; b++) s = (s ^ *b) * 1099511628211u;
    return s;
}
void sample_name(const char *song, double changed, bool large, char out[SAMPLE_NAME])
{
    uint64_t sum = sum_of(&changed, sizeof changed, sum_of(song, strlen(song) + 1, 0));
    snprintf(out, SAMPLE_NAME, "%016llx.cover", (unsigned long long)(large ? sum_of("large", 5, sum) : sum));
}
bool sample_ours(const char *n, bool *unfinished)   /* 0123456789abcdef.cover, or 0123456789abcdef-01234567.new */
{
    static const char HEX[] = "0123456789abcdef";
    if (strspn(n, HEX) != 16) return false;
    n += 16;
    *unfinished = *n == '-';
    return *unfinished ? strspn(n + 1, HEX) == 8 && !strcmp(n + 9, ".new") : !strcmp(n, ".cover");
}

/* ---- albums ---- */

/* The number in "(Disc Two)", "CD 2" or "disc_02 (live)": where the disc begins, with or without a bracket before it. */
static int disc_number(const char *p)
{
    p += strcspn(p, "cCdD");
    if (!*p) return 0;
    p += tolower((unsigned char)*p) == 'c' ? 2 : 4;   /* cd; disc or disk */
    p += strspn(p, " _-");
    if (isdigit((unsigned char)*p)) { long n = strtol(p, NULL, 10); return n > 9999 ? 9999 : (int)n; }
    int a = tolower((unsigned char)p[0]), b = a ? tolower((unsigned char)p[1]) : 0;
    return a == 'o' ? 1 : a == 'f' ? 4 : a != 't' ? 0 : b == 'w' ? 2 : 3;
}
/* Which disc a song is on, by its album's title or else its folder's name. 0: neither says. */
int disc_of(const song *s)
{
    int n = disc_number(s->album + eta_without_disc(s->album));
    if (n) return n;
    char dir[1100];
    int cut = slash(s->path);
    snprintf(dir, sizeof dir, "%.*s", cut > 0 ? cut : 0, s->path);
    const char *name = dir + slash(dir) + 1;
    return eta_disc((const uint8_t *)name, strlen(name)) == 1 ? disc_number(name) : 0;
}

/* ponytail: of a song that is in two of its folders only the copy that shows counts; ask shelf_parts if that ever hides a folder */
static uint64_t tags_sum(const song *s)
{
    const char *all[] = { s->title, s->artist, s->album_artist, s->album };
    uint64_t one = sum_of(&s->track, sizeof s->track, 0);
    for (int k = 0; k < 4; k++) one = sum_of(all[k], strlen(all[k]) + 1, one);
    return one;
}
uint64_t album_mark(const album *a) { uint64_t m = sum_of(a->id, strlen(a->id), 0); for (int i = 0; i < a->n; i++) m += tags_sum(a->songs[i]); return m; }
eta_odd album_odd(const album *a, char *folder, size_t cap, uint64_t *mark)
{
    size_t most = (size_t)a->n + 1;
    int *track = malloc(most * sizeof *track), *title = malloc(most * sizeof *title);
    char (*name)[1100] = malloc(most * sizeof *name), (*id)[2300] = malloc(most * sizeof *id);
    eta_odd odd = { ETA_ODD_NOT, 0, 0 };
    if (!track || !title || !name || !id) abort();
    for (int i = 0; i < a->n; i++) album_id(a->songs[i], id[i], sizeof *id);
    for (int i = 0, n, first; i < a->n && odd.kind == ETA_ODD_NOT && !album_singles(a); i++) {   /* Singles gathers loose songs of many folders */
        for (first = 0; strcmp(id[first], id[i]); first++) {}
        if (first < i || !a->songs[i]->album[0]) continue;   /* without an album's name they are loose ones, whose numbers say nothing */
        *mark = sum_of(id[i], strlen(id[i]), 0);
        n = 0;
        for (int j = i; j < a->n; j++) if (!strcmp(id[j], id[i])) {
            const song *s = a->songs[j];
            char cut[1000];
            snprintf(cut, sizeof cut, "%s", s->title[0] ? s->title : s->path + slash(s->path) + 1);
            plain_text(cut, name[n], sizeof *name);
            track[n] = s->track;
            for (title[n] = 0; strcmp(name[title[n]], name[n]); title[n]++) {}
            *mark += tags_sum(s);   /* added, so that the same songs in another order have the same sum */
            n++;
        }
        odd = eta_odd_tracks(track, title, (size_t)n);
        snprintf(folder, cap, "%.*s", (int)strcspn(id[i], "\n"), id[i]);
    }
    free(track); free(title); free(name); free(id);
    return odd;
}

typedef struct { char *id; song *s; char *dir; int disc; } filed;
static int by_id(const void *a, const void *b)
{
    const filed *x = a, *y = b;
    int c = strcmp(x->id, y->id);
    if (!c) c = x->disc - y->disc;   /* "CD 2" before "CD 10" */
    if (!c) c = strcmp(x->dir, y->dir);
    if (!c) c = (x->s->track > y->s->track) - (x->s->track < y->s->track);
    return c ? c : strcmp(x->s->path, y->s->path);
}
static int by_number(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }

/* Of n names the most frequent; of two as frequent the one that is worth more, else the first. */
static int most(char (*v)[40], const double *worth, int n)
{
    int best = -1, times = 0;
    for (int i = 0; i < n; i++) {
        if (!v[i][0]) continue;
        int c = 0;
        for (int j = 0; j < n; j++) c += !strcmp(v[i], v[j]);
        if (c > times || (c == times && worth && worth[i] > worth[best])) best = i, times = c;
    }
    return best;
}

static void fill(album *a, struct block **m)
{
    const song *s = a->songs[0];
    char w[1100], b[1100];
    enum { MOST = 1000 };
    int n = a->n < MOST ? a->n : MOST, nt = 0, nb = 0;   /* a folder with thousands of loose songs is no album: its start speaks for it */
    double tagged[MOST], all[MOST], worth[MOST] = { 0 };
    char (*v)[40] = malloc((size_t)n * sizeof *v), (*g)[40] = malloc((size_t)n * sizeof *g);
    if (!v || !g) abort();
    bool one = true;
    for (int i = 0; i < n; i++) {
        const song *t = a->songs[i];
        one &= !strcmp(t->artist, s->artist);
        if (t->bpm) { all[nb++] = t->bpm; if (!t->heard) tagged[nt++] = t->bpm; }
        if (t->year < 1000) continue;   /* none, or "90" in an index from before */
        if (!a->year || t->year < a->year) { a->year = t->year; a->day = 0; }
        if (t->year == a->year && t->day > 0 && (!a->day || t->day < a->day)) a->day = t->day;
    }
    int cut = slash(s->path);
    snprintf(w, sizeof w, "%.*s", cut > 0 ? cut : 0, s->path);
    a->title = s->album[0] ? s->album : text_in(m, w + slash(w) + 1);
    a->artist = s->album_artist[0] ? s->album_artist : one ? s->artist : (char *)"Various Artists";
    snprintf(b, sizeof b, "%.1000s", a->artist); plain_text(b, w, sizeof w);
    a->filed = text_in(m, eta_filed(w));
    qsort(tagged, (size_t)nt, sizeof *tagged, by_number); qsort(all, (size_t)nb, sizeof *all, by_number);
    a->heard = !nt && nb;
    a->bpm = nt ? tagged[nt / 2] : nb ? all[nb / 2] : 0;
    int often[24] = { 0 };
    a->key = NO_KEY;
    for (int i = 0; i < n; i++) if (a->songs[i]->key >= 0) often[a->songs[i]->key]++;
    for (int i = 0; i < n; i++) { int k = a->songs[i]->key; if (k >= 0 && (a->key < 0 || often[k] > often[a->key])) a->key = k; }

    for (int i = 0; i < n; i++) {   /* the genre most of its songs have; of "Jazz; Fusion" the first */
        const char *p = a->songs[i]->genre + strspn(a->songs[i]->genre, "; ");
        snprintf(w, sizeof w, "%.*s", (int)strcspn(p, ";"), p);
        for (size_t l = strlen(w); l && w[l - 1] == ' ';) w[--l] = 0;
        plain_text(w, b, sizeof b); bare(b, g[i], sizeof g[i]);
        if (!g[i][0]) snprintf(g[i], sizeof g[i], "%.39s", b);
    }
    int at = most(g, NULL, n);
    a->genre = a->genre_id = (char *)"";
    if (at >= 0) {
        const char *p = a->songs[at]->genre + strspn(a->songs[at]->genre, "; ");
        snprintf(w, sizeof w, "%.*s", (int)strcspn(p, ";"), p);
        for (size_t l = strlen(w); l && w[l - 1] == ' ';) w[--l] = 0;
        a->genre = text_in(m, w); a->genre_id = text_in(m, g[at]);
    }

    /* The format most of its songs have: first by its section, in that by type, in that by bits. */
    a->format = a->kind = a->section = (char *)""; a->worth = -1;
    for (int i = 0; i < n; i++) { eta_sound_section(a->songs[i]->f, v[i], sizeof *v); worth[i] = eta_sound_worth(a->songs[i]->f); }
    if ((at = most(v, worth, n)) >= 0) {
        a->section = text_in(m, v[at]);
        for (int i = 0; i < n; i++) { if (!strcmp(v[i], a->section)) snprintf(v[i], sizeof *v, "%s", a->songs[i]->f.kind); else v[i][0] = 0; }
        at = most(v, worth, n);
        a->kind = a->songs[at]->f.kind;
        for (int i = 0; i < n; i++) if (v[i][0]) { if (!strcmp(v[i], a->kind)) eta_sound_label(a->songs[i]->f, v[i], sizeof *v); else v[i][0] = 0; }
        at = most(v, worth, n);
        a->format = text_in(m, v[at]);
        a->worth = worth[at];
    }
    free(v); free(g);
}

static bool in_library(const keep *k, const song *s) { for (int i = 0; i < k->nfolders; i++) if (path_inside(s->path, k->folders[i])) return true; return false; }
song **keep_folders(const keep *k, int *n)
{
    map one = { 0 };
    char dir[2300];
    for (size_t i = 0; i < k->songs.cap; i++) if (k->songs.k[i] && in_library(k, k->songs.v[i])) {
        song *s = k->songs.v[i];
        snprintf(dir, sizeof dir, "%s", s->path);
        dir[slash(dir)] = 0;
        void **v = map_at(&one, dir, true);
        if (!*v || strcmp(s->path, ((song *)*v)->path) < 0) *v = s;
    }
    song **all = malloc((one.n + 1) * sizeof *all);
    if (!all) abort();
    *n = 0;
    for (size_t i = 0; i < one.cap; i++) if (one.k[i]) all[(*n)++] = song_ref(one.v[i]);
    map_free(&one);
    return all;
}
shelf *shelf_parts(const keep *k)
{
    shelf *h = calloc(1, sizeof *h);
    filed *f = malloc((k->songs.n + 1) * sizeof *f);
    struct block *tmp = NULL;
    size_t n = 0;
    if (!h || !f) abort();
    for (size_t i = 0; i < k->songs.cap; i++) if (k->songs.k[i]) {
        song *s = k->songs.v[i];
        if (!in_library(k, s)) continue;
        char id[2300], dir[1100];
        album_id(s, id, sizeof id);
        int cut = slash(s->path);
        snprintf(dir, sizeof dir, "%.*s", cut > 0 ? cut : 0, s->path);
        f[n++] = (filed){ text_in(&tmp, id), song_ref(s), text_in(&tmp, dir), disc_of(s) };
    }
    qsort(f, n, sizeof *f, by_id);
    int count = 0;
    for (size_t i = 0; i < n; i++) count += !i || strcmp(f[i].id, f[i - 1].id);
    h->a = calloc((size_t)count + 1, sizeof *h->a);
    song **all = take(&h->mem, (n + 1) * sizeof *all);
    if (!h->a) abort();
    for (size_t i = 0; i < n; i++) {
        all[i] = f[i].s;
        if (!i || strcmp(f[i].id, f[i - 1].id)) {
            album *a = &h->a[h->n++];
            a->id = text_in(&h->mem, f[i].id); a->songs = all + i;
            void **l = map_at((map *)&k->looks, a->id, false);
            if (l && *l) {
                const sight *w = *l;
                a->l = w->l;
                if (w->l.known && w->has) a->small = memcpy(take(&h->mem, THUMB), w->small, THUMB);
            }
        }
        h->a[h->n - 1].n++;
    }
    for (int i = 0; i < h->n; i++) {
        album *a = &h->a[i];
        fill(a, &h->mem);
        a->face = text_in(&h->mem, a->songs[0]->path); a->dated = a->songs[0]->changed;   /* of its own: that song may turn out to be a copy, and go */
        a->versions = memset(take(&h->mem, sizeof(int)), 0, sizeof(int)); a->nversions = 1;
        *map_at(&h->home, a->id, true) = (void *)(uintptr_t)(i + 1);
    }
    while (tmp) { struct block *b = tmp->next; free(tmp); tmp = b; }
    free(f);
    return h;
}
void shelf_free(shelf *s)
{
    if (!s) return;
    for (int i = 0; i < s->n; i++) for (int j = 0; j < s->a[i].n; j++) song_drop(s->a[i].songs[j]);
    while (s->mem) { struct block *b = s->mem->next; free(s->mem); s->mem = b; }
    map_free(&s->home); free(s->a); free(s);
}
void shelf_shared(const shelf *parts, map *out)
{
    map one = { 0 };   /* of each folder an album in it, counted from 1 */
    char dir[1100];
    for (int i = 0; i < parts->n; i++) for (int j = 0; j < parts->a[i].n; j++) {
        const char *p = parts->a[i].songs[j]->path;
        int cut = slash(p);
        snprintf(dir, sizeof dir, "%.*s", cut > 0 ? cut : 0, p);
        void **v = map_at(&one, dir, true), *own = (void *)(uintptr_t)(i + 1);
        if (*v && *v != own) map_at(out, dir, true);
        *v = own;
    }
    map_free(&one);
}
int shelf_find(const shelf *s, const char *id) { void **v = map_at((map *)&s->home, id, false); return v ? (int)(uintptr_t)*v - 1 : -1; }
void album_version(const album *a, int i, int *from, int *to)
{
    *from = 0; *to = a->n;
    for (int k = 0; k < a->nversions; k++) { if (a->versions[k] <= i) *from = a->versions[k]; else { *to = a->versions[k]; break; } }
}

/* ---- albums with the same cover, album tag or songs are one (the Mac's SameCover.swift) ---- */

/* As Explorer sorts: "CD 2" before "CD 10". */
static int natural(const char *a, const char *b)
{
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            a += strspn(a, "0"); b += strspn(b, "0");
            size_t x = strspn(a, "0123456789"), y = strspn(b, "0123456789");
            if (x != y) return x < y ? -1 : 1;
            int c = strncmp(a, b, x);
            if (c) return c;
            a += x; b += y;
        } else {
            int c = tolower((unsigned char)*a) - tolower((unsigned char)*b);
            if (c) return c;
            a++; b++;
        }
    }
    return (*a != 0) - (*b != 0);
}

static bool alike(const song *a, const song *b) { return a->f.kind[0] && !strcmp(a->f.kind, b->f.kind) && a->f.rate == b->f.rate && a->f.bits == b->f.bits && fabs(a->seconds - b->seconds) <= 2; }
static size_t named(const song *s) { size_t n = strcspn(s->text, "\n"); return n + (s->text[n] ? 1 + strcspn(s->text + n + 1, "\n") : 0); }   /* its text begins with the title and the artist, plain */
static bool copies(const song *a, const song *b)   /* in one folder, with the same number */
{
    int d = slash(a->path);
    size_t n = named(a);
    return a->track > 0 && a->track == b->track && d == slash(b->path) && !strncmp(a->path, b->path, (size_t)(d + 1)) && alike(a, b) && n == named(b) && !memcmp(a->text, b->text, n);
}
/* Of copies in the same folder the one with the most kbit/s stays; the files aren't touched. Its songs stand by folder and number, so copies are near each other. */
static void once(album *a, struct block **m)
{
    int n = 0, had = a->n;
    for (int i = 0; i < had; i++) {
        song *s = a->songs[i];
        int at = n - 1;
        while (at >= 0 && a->songs[at]->track == s->track && s->track > 0 && !copies(a->songs[at], s)) at--;
        if (at < 0 || !copies(a->songs[at], s)) { a->songs[n++] = s; continue; }
        bool better = s->kbps > a->songs[at]->kbps;
        song_drop(better ? a->songs[at] : s);
        if (better) a->songs[at] = s;
    }
    if (n == had) return;
    a->n = n; a->year = a->day = 0;
    fill(a, m);
}

static bool same_format(const song *a, const song *b) { return !strcmp(a->f.kind, b->f.kind) && a->f.rate == b->f.rate && a->f.bits == b->f.bits; }

/* What its album's title says of the mastering. MFSL also if only a folder says so. */
static uint32_t mastering(const song *s) { return eta_mastering(s->album) | (eta_mastering(s->path) & ETA_MFSL); }
static void sound_name(const song *s, char out[80])   /* "96 kHz / 24-bit · FLAC", "DSD64" */
{
    char l[60];
    eta_sound_label(s->f, l, sizeof l);
    bool kind = s->f.bits != 1 && s->f.kind[0];
    snprintf(out, 80, "%s%s%s", l, kind ? " \xC2\xB7 " : "", kind ? s->f.kind : "");
}
/* Its format, and its name if it is a mastering of its own or another version has the same format. */
const char *album_heading(const album *a, int i, char *out, size_t cap)
{
    const song *s = a->songs[i];
    char f[80], other[80];
    uint32_t title = eta_mastering(s->album);
    bool called = title != 0;
    sound_name(s, f);
    for (int k = 0; k < a->nversions && !called; k++) if (a->versions[k] != i) { sound_name(a->songs[a->versions[k]], other); called = !strcmp(f, other); }
    const char *part[] = { f, called ? s->album : "", mastering(s) & ~title & ETA_MFSL ? "MFSL" : "" };
    out[0] = 0;
    for (size_t k = 0; k < NEL(part); k++) if (part[k][0]) { size_t n = strlen(out); snprintf(out + n, cap - n, "%s%s", n ? " \xC2\xB7 " : "", part[k]); }
    return out;
}

typedef struct {
    album *a;
    bool away;
    int rank;                             /* MFSL 0, another mastering 1, the album as it always was 2, a concert or a special mix 3 */
    const char *title, *edition, *bare;   /* its title, plain; which edition that is; and that without "(Live)" or "(2018 Mix)" */
    uint32_t made;                        /* eta_mastering */
    int number, disc;                     /* number: in its title. disc: that, or its folder's. 0: not known, or it has several */
    int v, from, n;                       /* the version it is in; its songs in `in` */
} part;
static int by_best(const void *a, const void *b)   /* what can be played now, then by rank, of each the best format, then the most songs: "Deluxe" before the plain one */
{
    const part *x = a, *y = b;
    int c = x->away - y->away;
    if (!c) c = x->rank - y->rank;
    if (!c) c = (x->a->worth < y->a->worth) - (x->a->worth > y->a->worth);
    if (!c) c = (x->a->n < y->a->n) - (x->a->n > y->a->n);
    return c ? c : strcmp(x->a->id, y->a->id);
}
static const char *edition_in(struct block **m, const char *plain, size_t n)
{
    char t[1100], e[256];
    snprintf(t, sizeof t, "%.*s", (int)n, plain);
    eta_edition(t, e, sizeof e);
    return text_in(m, e);
}
static bool has_live(const char *s) { for (; (s = strstr(s, "live")); s += 4) if (s[-1] == ' ' && (!s[4] || s[4] == ' ')) return true; return false; }   /* never at the start */
static void read_titles(part *p, int np, struct block **tmp)
{
    const char *name = NULL;   /* the shortest */
    for (int i = 0; i < np; i++) {
        const album *a = p[i].a;
        char w[1100], cut[1000];
        snprintf(cut, sizeof cut, "%s", a->title); plain_text(cut, w, sizeof w);
        p[i].title = text_in(tmp, w);
        p[i].edition = edition_in(tmp, w, strlen(w));
        p[i].bare = edition_in(tmp, w, eta_without_take(w));
        p[i].made = eta_mastering(a->title) | mastering(a->songs[0]);
        p[i].number = eta_disc_number(a->title);
        p[i].disc = p[i].number ? p[i].number : disc_of(a->songs[0]);
        for (int j = 1; j < a->n && p[i].disc && !p[i].number; j++) if (disc_of(a->songs[j]) != p[i].disc) p[i].disc = 0;
        size_t l = strlen(p[i].bare), least = name ? strlen(name) : 0;
        if (!name || l < least || (l == least && strcmp(p[i].bare, name) < 0)) name = p[i].bare;
    }
    for (int i = 0; i < np; i++) {
        uint32_t m = p[i].made;
        if (!m && strcmp(p[i].bare, name) && eta_begins(p[i].bare, name)) p[i].rank = has_live(p[i].bare + strlen(name)) ? 3 : 1;   /* "Velvet Season - RCA" beside "Velvet Season" is another mastering, though no word says so */
        else p[i].rank = m & ETA_TAKE ? 3 : m & ETA_MFSL ? 0 : m ? 1 : 2;
    }
}
/* A song's title and artist, plain; keep: how much of the title counts, or NULL. */
static void song_key(const song *s, size_t (*keep)(const char *), char *out, size_t cap)
{
    char t[1100];
    size_t title = strcspn(s->text, "\n"), both = named(s);
    snprintf(t, sizeof t, "%.*s", (int)title, s->text);
    snprintf(out, cap, "%.*s%.*s", (int)(keep ? keep(t) : strlen(t)), t, (int)(both - title), s->text + title);
}

static song *const *parts_in;   /* for by_first: the songs of the parts. Only the thread that reads folders gets here */
static int place(const part *p) { return p->disc ? p->disc : 1; }   /* "The Pier" is before "The Pier (Disc 2)" */
static int by_first(const void *a, const void *b) { const part *x = a, *y = b; int c = x->v - y->v; if (!c) c = place(x) - place(y); return c ? c : natural(parts_in[x->from]->path, parts_in[y->from]->path); }
static int by_track(const void *a, const void *b) { return (*(song *const *)a)->track - (*(song *const *)b)->track; }

/* The bytes at s that are no part of a word: a space or a sign, also a curly quote or a long dash; 0: none. */
static size_t gap(const char *s)
{
    uint8_t c = (uint8_t)s[0], d = c ? (uint8_t)s[1] : 0;
    if (c < 0x80) return c && !isalnum(c);
    if (c == 0xC2) return d ? 2 : 1;                                   /* U+0080 to U+00BF */
    return c == 0xE2 && (d == 0x80 || d == 0x81) && s[2] ? 3 : 0;      /* U+2000 to U+207F */
}
static const char *next_word(const char *s, size_t *n)   /* NULL: no more */
{
    for (size_t g; (g = gap(s));) s += g;
    for (*n = 0; s[*n] && !gap(s + *n);) ++*n;
    return *n ? s : NULL;
}
/* Does every word of the artist's name stand in the other one? "Edith Marlow" and "Edith Marlow and the Lanterns", "Marlow, Edith" and "Edith Marlow". */
static bool words_in(const char *few, const char *all)
{
    char x[1100], y[1100], cut[1000];
    size_t n, l;
    bool any = false;
    snprintf(cut, sizeof cut, "%s", few); plain_text(cut, x, sizeof x);
    snprintf(cut, sizeof cut, "%s", all); plain_text(cut, y, sizeof y);
    for (const char *w = x; (w = next_word(w, &n)); w += n, any = true) {
        bool in = false;
        for (const char *o = y; !in && (o = next_word(o, &l)); o += l) in = l == n && !memcmp(o, w, n);
        if (!in) return false;
    }
    return any;
}
static void one_artist(album *a, const part *p, int np, struct block **m)   /* of parts that write it differently, not "Various Artists" */
{
    char w[1100], cut[1000];
    char *least = p[0].a->artist;
    bool differ = false;
    if (strcmp(a->artist, "Various Artists")) return;
    for (int i = 0; i < np; i++) {
        char *s = p[i].a->artist;
        if (!strcmp(s, a->artist)) return;
        differ |= strcmp(s, p[0].a->artist) != 0;
        int c = (strchr(s, ',') != NULL) - (strchr(least, ',') != NULL);
        if (!c) c = (strlen(s) > strlen(least)) - (strlen(s) < strlen(least));
        if (c < 0 || (!c && strcmp(s, least) < 0)) least = s;
    }
    if (!differ) return;
    for (int i = 0; i < np; i++) if (!words_in(least, p[i].a->artist)) return;
    a->artist = text_in(m, least);   /* that song may be a copy, and go */
    snprintf(cut, sizeof cut, "%s", least); plain_text(cut, w, sizeof w);
    a->filed = text_in(m, eta_filed(w));
}
static void one_title(album *a, const part *p, int np, struct block **m)   /* "Northern Lines (Disc 1)" and its others are "Northern Lines", and the editions of "Ultramarine" are "Ultramarine" */
{
    bool differ = false, same = true, volumes = true;
    for (int i = 0; i < np; i++) { differ |= strcmp(p[i].a->title, p[0].a->title) != 0; same &= !strcmp(p[i].edition, p[0].edition); volumes &= !strcmp(p[i].edition, "volume"); }
    if (!differ) return;
    if (same && !volumes) {   /* the discs of one edition keep its name */
        char *t = text_in(m, a->title);
        size_t take = eta_without_take(t);
        const char *edition = a->title + take;
        t[take] = 0; t[eta_without_disc(t)] = 0;
        a->title = take_two(m, t, edition);
        return;
    }
    if (volumes && a->artist[0]) { a->title = a->artist; return; }
    const char *least = NULL;   /* not "The Complete Lantern Recordings - 1971 Copper Fable IV" */
    size_t n = 0;
    for (int i = 0; i < np; i++) { size_t l = eta_without_take(p[i].a->title); if (!least || l < n) { least = p[i].a->title; n = l; } }
    a->title = text_in(m, least);
    a->title[n] = 0; a->title[eta_without_disc(a->title)] = 0; a->title[eta_without_take(a->title)] = 0;
}

static album one(part *p, int np, struct block **m)
{
    album a = { 0 };
    map there = { 0 }, *names = calloc((size_t)np, sizeof *names);   /* there: each song's name, to the last one of `in` with it, from there to the one before in `next` */
    struct block *tmp = NULL;
    int most_ = 0, n = 0, k = 0, out = 0;
    read_titles(p, np, &tmp);
    qsort(p, (size_t)np, sizeof *p, by_best);
    for (int i = 0; i < np; i++) most_ += p[i].a->n;
    song **in = malloc((size_t)most_ * sizeof *in);
    int *next = malloc((size_t)most_ * sizeof *next), *of = malloc((size_t)most_ * sizeof *of);   /* of: the part each is from */
    int *starts = malloc((size_t)np * sizeof *starts);   /* the part each version began with */
    bool *had = malloc((size_t)most_ * sizeof *had);
    if (!names || !in || !next || !of || !starts || !had) abort();
    for (int i = 0; i < np; i++) {
        const album *b = p[i].a;
        char w[2300];
        bool anew = false;   /* a song of another edition in the same format is longer or shorter: it was made anew, and stays whole, also with the songs that are as long by chance */
        int new_ = 0;
        for (int j = 0; j < b->n; j++) {   /* a song that is there already in the same type, sample rate and bits stays out; its file isn't touched */
            const song *s = b->songs[j];
            song_key(s, NULL, w, sizeof w);
            void **at = map_at(&there, w, false);
            bool twice = false, other = false;
            for (int q = at ? (int)(uintptr_t)*at : 0; q; q = next[q - 1]) {
                const song *o = in[q - 1];
                const part *r = &p[of[q - 1]];
                twice |= alike(o, s) && (eta_begins(r->title, p[i].title) || eta_begins(p[i].title, r->title))
                         && r->made == p[i].made && !strcmp(r->bare, p[i].bare);   /* "Copper Fable (Black)" is none of "Copper Fable"; nor is "(Mono)" a copy of one that doesn't say, though it is as long */
                other |= same_format(o, s) && strcmp(r->title, p[i].title);
            }
            had[j] = twice;
            new_ += !twice;
            anew |= !twice && other;
        }
        if (anew) new_ = b->n;
        p[i].from = n; p[i].n = new_;
        for (int j = 0; j < b->n; j++) if (anew || !had[j]) { of[n] = i; in[n++] = b->songs[j]; } else song_drop(b->songs[j]);
        if (!new_) { p[i].v = np; continue; }   /* nothing of it is new */
        /* The same songs in another format are another version, and so is a disc of another edition; other songs belong to the first: a compilation kept in a folder for each artist,
         * or disc 2, even with the same songs live. What a deluxe edition has besides the album, such as "Slow Tide (Mono)", belongs to it. */
        bool take_ = p[i].made & ETA_TAKE;
        size_t (*keep)(const char *) = take_ ? eta_without_take : new_ == b->n ? eta_without_edition : NULL;
        int v = 0;
        for (; v < k; v++) {
            bool edition = !strcmp(p[starts[v]].edition, p[i].edition), other = edition && p[i].number;   /* other: it has only other discs. By their titles: folders called "CD 2" and "CD 3" in two boxes may have the same album */
            if ((p[i].number || take_) && !edition) continue;
            for (int j = starts[v]; j < i && other; j++) if (p[j].v == v) other = p[j].number && p[j].number != p[i].number;
            if (other) break;
            int shared = 0;
            for (int j = p[i].from; j < n; j++) { song_key(in[j], keep, w, sizeof w); shared += map_at(&names[v], w, false) != NULL; }
            if (shared * 2 < new_) break;
        }
        if (v == k) starts[k++] = i;
        p[i].v = v;
        for (int j = p[i].from; j < n; j++) {
            song_key(in[j], keep, w, sizeof w); map_at(&names[v], w, true);
            song_key(in[j], NULL, w, sizeof w); map_at(&names[v], w, true);
            void **at = map_at(&there, w, true);
            next[j] = (int)(uintptr_t)*at;
            *at = (void *)(uintptr_t)(j + 1);
        }
    }
    const album *seen = p[0].a;   /* whose cover shows */
    for (int i = 1; i < np && !seen->l.known; i++) if (p[i].a->l.known) seen = p[i].a;
    a.l = seen->l; a.small = seen->small; a.face = seen->face; a.dated = seen->dated;
    a.id = p[0].a->id; a.n = n;
    a.songs = take(m, (size_t)n * sizeof *a.songs);
    a.versions = take(m, (size_t)k * sizeof(int)); a.nversions = k;
    part *all = malloc((size_t)np * sizeof *all);   /* also those with nothing new, for the names */
    if (!all) abort();
    memcpy(all, p, (size_t)np * sizeof *all);
    int real = 0;
    for (int i = 0; i < np; i++) if (p[i].n) p[real++] = p[i];
    bool some = false;   /* has a number */
    for (int i = 0; i < real; i++) some |= p[i].disc != 0;
    for (int i = 0; i < real && some; i++) for (int j = 0; j < real && !p[i].disc; j++) {   /* without a number, but with a disc's title and none of its track numbers: more of that disc */
        if (!p[j].disc || p[j].v != p[i].v || strcmp(p[j].a->title, p[i].a->title)) continue;
        bool more = true;
        for (int x = p[i].from; x < p[i].from + p[i].n; x++) for (int y = p[j].from; y < p[j].from + p[j].n; y++) more &= in[x]->track > 0 && in[x]->track != in[y]->track;
        if (more) p[i].disc = p[j].disc;
    }
    parts_in = in;
    qsort(p, (size_t)real, sizeof *p, by_first);
    for (int i = 0; i < real;) {
        int v = p[i].v, disc = place(&p[i]), start = out, many = 0;
        bool first = !i || p[i - 1].v != v;
        for (; i < real && p[i].v == v && place(&p[i]) == disc; i++, many++) { memcpy(a.songs + out, in + p[i].from, (size_t)p[i].n * sizeof *in); out += p[i].n; }
        if (first) a.versions[v] = start;
        if (many < 2) continue;
        int len = out - start;   /* by track, if every one on this disc has another number */
        song **by = malloc((size_t)len * sizeof *by);
        if (!by) abort();
        memcpy(by, a.songs + start, (size_t)len * sizeof *by);
        qsort(by, (size_t)len, sizeof *by, by_track);
        bool own = by[0]->track > 0;
        for (int j = 1; j < len; j++) own &= by[j]->track != by[j - 1]->track;
        if (own) memcpy(a.songs + start, by, (size_t)len * sizeof *by);
        free(by);
    }
    for (int i = 0; i < k; i++) map_free(&names[i]);
    map_free(&there); free(names); free(in); free(next); free(of); free(starts); free(had);
    fill(&a, m);
    one_artist(&a, all, np, m);
    one_title(&a, all, np, m);
    free(all);
    while (tmp) { struct block *b = tmp->next; free(tmp); tmp = b; }
    return a;
}

/* ---- loose songs: Singles ---- */

static const char SINGLES[] = "\nSingles";   /* no folder has this ID */
bool album_singles(const album *a) { return !strcmp(a->id, SINGLES); }

static bool in_mixes(const char *path) { return strstr(path, "/Unsorted/Mixes/") || strstr(path, "\\Unsorted\\Mixes\\"); }
/* Are these albums, which are one, only a loose song? Or a folder of a mix without album tags, whose songs have nothing to do with each other. */
static bool stray(const album *a, int first, const int *next)
{
    const song *s = a[first].songs[0];
    size_t n = named(s);
    for (int i = first; i >= 0; i = next[i]) if (!eta_loose(a[i].songs[0]->path)) return false;
    if (next[first] < 0 && !s->album[0] && in_mixes(s->path)) return true;
    for (int i = first; i >= 0; i = next[i]) for (int j = 0; j < a[i].n; j++) if (named(a[i].songs[j]) != n || memcmp(a[i].songs[j]->text, s->text, n)) return false;
    return true;
}
typedef struct { song *s; int part, home; } left;   /* home: the album it stands behind, as in root; -1: none, it is in Singles */
static int by_artist(const void *a, const void *b)
{
    const song *x = ((const left *)a)->s, *y = ((const left *)b)->s;
    char v[2300], w[2300];
    size_t i = strcspn(x->text, "\n"), j = strcspn(y->text, "\n");
    snprintf(v, sizeof v, "%.*s\n%.*s", (int)(named(x) - i), x->text + i, (int)i, x->text);
    snprintf(w, sizeof w, "%.*s\n%.*s", (int)(named(y) - j), y->text + j, (int)j, y->text);
    int c = strcmp(v, w);
    return c ? c : strcmp(x->path, y->path);
}
/* A song left over that an album has, as good or better, stands behind that one: the same title, as long, and the same artist, or without one only a single artist has it. */
static void find_homes(left *l, int n, const album *a, int na, const int *root)
{
    typedef struct { const song *s; int part, next; } had;
    map titles = { 0 };   /* to the last of `h` with it */
    had *h = NULL;
    int nh = 0, cap = 0;
    char w[1100];
#define TITLE(s) snprintf(w, sizeof w, "%.*s", (int)strcspn((s)->text, "\n"), (s)->text)
    for (int i = 0; i < n; i++) { TITLE(l[i].s); if (w[0]) map_at(&titles, w, true); }
    for (int i = 0; i < na && titles.n; i++) {
        if (eta_loose(a[i].songs[0]->path)) continue;
        for (int j = 0; j < a[i].n; j++) {
            TITLE(a[i].songs[j]);
            void **at = map_at(&titles, w, false);
            if (!at) continue;
            if (nh == cap && !(h = realloc(h, (size_t)(cap = cap ? 2 * cap : 64) * sizeof *h))) abort();
            h[nh] = (had){ a[i].songs[j], i, (int)(uintptr_t)*at };
            *at = (void *)(uintptr_t)++nh;
        }
    }
    for (int i = 0; i < n; i++) {
        const song *s = l[i].s, *is = NULL;
        size_t t = strcspn(s->text, "\n"), len = named(s);
        bool nobody = len <= t + 1, several = false;
        int home = -1;
        TITLE(s);
        void **at = map_at(&titles, w, false);
        for (int q = at ? (int)(uintptr_t)*at : 0; q; q = h[q - 1].next) {
            const song *o = h[q - 1].s;
            if (fabs(o->seconds - s->seconds) > 2 || (!nobody && (named(o) != len || memcmp(o->text, s->text, len)))) continue;
            several |= is && (named(is) != named(o) || memcmp(is->text, o->text, named(o)));
            is = o;
            if (eta_sound_worth(o->f) >= eta_sound_worth(s->f)) home = root[h[q - 1].part];
        }
        if (is && !several && named(is) > t + 1) l[i].home = home;
    }
#undef TITLE
    map_free(&titles); free(h);
}

static int by_content(const void *a, const void *b) { const eta_content *x = a, *y = b; int c = strcmp(x->title, y->title); return c ? c : by_number(&x->seconds, &y->seconds); }
shelf *shelf_make(const keep *k, bool editions, bool (*away)(const song *, void *), void *arg)
{
    shelf *h = shelf_parts(k);
    size_t cap = (size_t)h->n + 1;
    int *root = malloc(cap * sizeof *root), *head = malloc(2 * cap * sizeof *head), *next = head + cap, count = 0;
    eta_cover *c = malloc(cap * sizeof *c);
    part *p = malloc(cap * sizeof *p);
    album *a = calloc(cap, sizeof *a);
    struct block *tmp = NULL;
    char w[1100], cut[1000];
    if (!root || !head || !c || !p || !a) abort();
    int most_ = 0, ns = 0, nl = 0;
    for (int i = 0; i < h->n; i++) { once(&h->a[i], &h->mem); most_ += h->a[i].n; }
    eta_content *inside = malloc(((size_t)most_ + 1) * sizeof *inside);
    left *l = malloc(((size_t)most_ + 1) * sizeof *l);
    if (!inside || !l) abort();
    for (int i = 0; i < h->n; i++) {
        const album *b = &h->a[i];
        c[i] = (eta_cover){ .id = b->id, .small = b->small, .hue = b->l.hue, .light = b->l.light, .seen = b->l.known, .artist = "",
                            .tagged = b->songs[0]->album[0], .loose = eta_loose(b->songs[0]->path), .count = b->n, .songs = inside + ns };
        snprintf(cut, sizeof cut, "%s", b->title); plain_text(cut, w, sizeof w); c[i].title = text_in(&tmp, w);
        if (strcmp(b->artist, "Various Artists")) { snprintf(cut, sizeof cut, "%s", b->artist); plain_text(cut, w, sizeof w); c[i].artist = text_in(&tmp, w); }
        for (int j = 0; j < b->n; j++) {
            const song *s = b->songs[j];
            snprintf(w, sizeof w, "%.*s", (int)strcspn(s->text, "\n"), s->text);
            inside[ns + j] = (eta_content){ text_in(&tmp, w), s->seconds, s->track };
        }
        qsort(inside + ns, (size_t)b->n, sizeof *inside, by_content);
        ns += b->n;
    }
    if (!eta_together_if(c, h->n, root, editions)) abort();
    /* The parts of each, one after the other. */
    for (int i = 0; i < h->n; i++) head[i] = -1;
    for (int i = h->n; i-- > 0;) { int r = root[i]; next[i] = head[r]; head[r] = i; }
    /* Loose songs that are still alone share one album, at the end. */
    for (int r = 0; r < h->n; r++) {
        if (head[r] < 0 || !stray(h->a, head[r], next)) continue;
        for (int i = head[r]; i >= 0; i = next[i]) for (int j = 0; j < h->a[i].n; j++) l[nl++] = (left){ h->a[i].songs[j], i, -1 };
        head[r] = -1;
    }
    find_homes(l, nl, h->a, h->n, root);
    int *at = root;   /* from here on: where each album is now, 0: not yet */
    for (int i = 0; i < nl; i++) if (l[i].home >= 0) l[i].home = head[l[i].home];   /* one of its parts, as root goes */
    for (int i = 0; i < h->n; i++) at[i] = 0;
    for (int r = 0; r < h->n; r++) {
        if (head[r] < 0) continue;
        int np = 0;
        for (int i = head[r]; i >= 0; i = next[i]) { p[np++] = (part){ .a = &h->a[i], .away = away && away(h->a[i].songs[0], arg) }; at[i] = count + 1; }
        a[count++] = np == 1 ? *p[0].a : one(p, np, &h->mem);
    }
    int still = 0;
    for (int i = 0; i < nl; i++) if (l[i].home >= 0) { if (!at[l[i].part]) at[l[i].part] = at[l[i].home]; song_drop(l[i].s); } else l[still++] = l[i];
    if (still) {
        qsort(l, (size_t)still, sizeof *l, by_artist);
        const album *first = &h->a[l[0].part];
        album *s = &a[count++];
        *s = (album){ .id = text_in(&h->mem, SINGLES), .songs = take(&h->mem, (size_t)still * sizeof *s->songs), .n = still, .nversions = 1, .l = first->l, .small = first->small };
        s->versions = memset(take(&h->mem, sizeof(int)), 0, sizeof(int));
        for (int i = 0; i < still; i++) { s->songs[i] = l[i].s; at[l[i].part] = count; }   /* a folder of a mix is in Singles as long as one of its songs is */
        fill(s, &h->mem);
        s->title = text_in(&h->mem, "Singles"); s->artist = text_in(&h->mem, "Various Artists");
        s->face = l[0].s->path; s->dated = l[0].s->changed;
        *map_at(&h->home, s->id, true) = (void *)(uintptr_t)count;
    }
    for (int i = 0; i < h->n; i++) *map_at(&h->home, h->a[i].id, true) = (void *)(uintptr_t)at[i];
    while (tmp) { struct block *b = tmp->next; free(tmp); tmp = b; }
    free(root); free(head); free(c); free(p); free(inside); free(l); free(h->a);
    h->a = a; h->n = count;
    return h;
}

static bool same_words(const char *a, const char *b)
{
    char x[1100], y[1100], cut[1000];
    snprintf(cut, sizeof cut, "%s", a); plain_text(cut, x, sizeof x);
    snprintf(cut, sizeof cut, "%s", b); plain_text(cut, y, sizeof y);
    return !strcmp(x, y);
}
/* How well one of an album's songs stands for t: 0 not at all, 4 a copy with its number too: there is an "Intro" on each disc. */
static int stands_for(const song *o, const song *t)
{
    if (fabs(o->seconds - t->seconds) > 2 || !same_words(o->title, t->title)) return 0;
    if (!same_words(o->artist, t->artist)) return t->artist[0] ? 0 : 1;
    return !same_format(o, t) ? 2 : disc_of(o) != disc_of(t) || o->track != t->track ? 3 : 4;
}
int shelf_song(const shelf *s, const song *t, int *at)
{
    char id[2300];
    int in = -1, best = 0;
    for (int i = 0; i < s->n; i++) for (int j = 0; j < s->a[i].n; j++) if (!strcmp(s->a[i].songs[j]->path, t->path)) { *at = j; return i; }
    album_id(t, id, sizeof id);
    int home = shelf_find(s, id);
    /* The loose songs of a folder have one ID, but each can stand behind an album of its own (find_homes): then those too, for a song that this one is no better than. */
    for (int all = 0; all < 2 && !best && (!all || eta_loose(t->path)); all++) for (int i = all ? 0 : home; i >= 0 && i < (all ? s->n : home + 1); i++) for (int j = 0; j < s->a[i].n; j++) {
        const song *o = s->a[i].songs[j];
        int k = !all || eta_sound_worth(o->f) >= eta_sound_worth(t->f) ? stands_for(o, t) : 0;
        if (k > best) { best = k; in = i; *at = j; }
    }
    return in;
}

/* ---- order ---- */

static const char *const COLOURS[] = { "red", "orange", "yellow", "green", "cyan", "blue", "purple", "pink", "white", "grey", "black" };
static look sample(size_t i) { static const double H[] = { 0, 1, 2, 4, 6, 7.5, 9, 10.5 }, L[] = { 0.95, 0.5, 0.05 }; return i < 8 ? (look){ H[i] / 12, 0.5, true } : (look){ -1, L[i - 8], true }; }

const char *look_name(look l) { return l.known ? eta_colour(l.hue, l.light) : "No cover"; }

const char *shelf_name(order o, const album *a, char *out, size_t cap)
{
    char k[8];
    if (album_singles(a) && o != BY_COLOUR) { snprintf(out, cap, "%s", a->title); return out; }   /* a section of its own */
    const char *genre = a->genre[0] ? a->genre : "No genre", *format = a->section[0] ? a->section : "No format";
    if (o == BY_ARTIST) { eta_initial(a->filed, k); snprintf(out, cap, "%s", k[0] ? k : "No artist"); }
    else if (o == BY_DATE) { if (a->year) snprintf(out, cap, "%ds", a->year / 10 * 10); else snprintf(out, cap, "No date"); }
    else if (o == BY_BOTH) snprintf(out, cap, "%s \xC2\xB7 %s", genre, format);
    else if (o == BY_TEMPO && a->bpm) snprintf(out, cap, "%d\xE2\x80\x93%d BPM", (int)(a->bpm / 10) * 10, (int)(a->bpm / 10) * 10 + 9);
    else snprintf(out, cap, "%s", o == BY_GENRE ? genre : o == BY_FORMAT ? format : o == BY_COLOUR ? look_name(a->l) : o == BY_TEMPO ? "No tempo" : a->key < 0 ? "No key" : eta_key_name(a->key, k));
    return out;
}

typedef struct { eta_sortable k; order o; album *a; } placed;   /* the order in each: qsort has no argument for it */
static int by_order(const void *a, const void *b) { const placed *x = a, *y = b; int c = album_singles(x->a) - album_singles(y->a); return c ? c : eta_compare(x->o, &x->k, &y->k); }   /* Singles is at the end in every order */
static void sort_row(album **row, int n, order o)
{
    placed *p = malloc((size_t)n * sizeof *p);
    if (!p) abort();
    for (int i = 0; i < n; i++) {
        album *a = row[i];
        p[i] = (placed){ { a->artist, a->title, a->id, a->genre_id, a->bpm, a->worth, a->l.known ? eta_place(a->l.hue, a->l.light) : INFINITY, a->key, a->year, a->day, a->filed }, o, a };
    }
    qsort(p, (size_t)n, sizeof *p, by_order);
    for (int i = 0; i < n; i++) row[i] = p[i].a;
    free(p);
}

/* ---- search ---- */

static const struct { const char *name, *key, *note; } FIELDS[] = {
    [F_COLOUR] = { "Color", "color:", "Blue shows blue covers first, then names with blue" }, [F_GENRE] = { "Genre", "genre:", "Jazz, electronic or another genre you have" },
    [F_YEAR] = { "Year", "year:", "A decade, or a year such as 1959" }, [F_TEMPO] = { "Tempo", "bpm:", "From slow to fast, or in beats per minute" },
    [F_ARTIST] = { "Artist", "artist:", "Albums by an artist" }, [F_FORMAT] = { "Format", "format:", "DSD256, hi-res, CD, 44.1 kHz or a file type such as FLAC" },
    [F_COMPOSER] = { "Composer", "composer:", "Albums with a composer's music" }, [F_ALBUM] = { "Album", "album:", "Search only album names" },
    [F_TITLE] = { "Title", "title:", "Search only song titles" } };

/* A quote's length at p, straight or curly; 0: none. */
static int quote(const char *p) { return *p == '"' ? 1 : !strncmp(p, "\xE2\x80\x9C", 3) || !strncmp(p, "\xE2\x80\x9D", 3) ? 3 : 0; }
static bool space(char c) { return c == ' ' || c == '\t'; }

/* The word at p with the spaces after it: its length. Quotes keep words together. */
static size_t word_at(const char *p)
{
    bool in = false;
    size_t i = 0;
    while (p[i]) { int q = quote(p + i); if (q) { in = !in; i += (size_t)q; } else if (space(p[i]) && !in) { i++; break; } else i++; }
    return i;
}
static void unquote(const char *p, size_t n, char *out, size_t cap)
{
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < cap;) { int q = quote(p + i); if (q) i += (size_t)q; else out[o++] = p[i++]; }
    while (o && space(out[o - 1])) o--;
    out[o] = 0;
}
static int field_of(const char *w)   /* "bpm:..." -> F_TEMPO; -1: none */
{
    for (size_t i = 0; i < NEL(FIELDS); i++) if (!strncmp(w, FIELDS[i].key, strlen(FIELDS[i].key))) return (int)i;
    return !strncmp(w, "colour:", 7) ? F_COLOUR : !strncmp(w, "tempo:", 6) ? F_TEMPO : -1;
}

search search_parse(const char *query)
{
    search s = { 0 };
    char q[1100], cut[400];
    snprintf(cut, sizeof cut, "%s", query);
    plain_text(cut, q, sizeof q);
    s.n = eta_terms(q, s.t);
    return s;
}

static bool ascii(const char *s) { for (; *s; s++) if (*s & 0x80) return false; return true; }
/* Is the word in this plain text? With typos, one letter may be wrong from 5 letters, two from 8: a shorter one would fit almost any song. */
static bool has(const char *text, const char *w, int typos)
{
    size_t n = strlen(text), m = strlen(w);
    int may = m < 5 ? 0 : m < 8 ? 1 : 2;
    if (may > typos) may = typos;
    return eta_find((const uint8_t *)text, n, (const uint8_t *)w, m) || (may && m <= 64 && ascii(w) && eta_near((const uint8_t *)text, n, (const uint8_t *)w, m, may));
}
static bool has_raw(const char *text, const char *w, int typos)
{
    char p[1100], cut[1000];
    if (!typos) { int r = eta_find_folded((const uint8_t *)text, strlen(text), (const uint8_t *)w, strlen(w)); if (r >= 0) return r; }
    snprintf(cut, sizeof cut, "%s", text);
    plain_text(cut, p, sizeof p);
    return has(p, w, typos);
}
static bool is_name(const char *text, const char *name)   /* the whole name, or one of "A; B" */
{
    char p[1100], cut[1000];
    snprintf(cut, sizeof cut, "%s", text);
    plain_text(cut, p, sizeof p);
    if (!strcmp(p, name)) return true;
    for (char *q = strtok(p, ";"); q; q = strtok(NULL, ";")) { q += strspn(q, " "); for (size_t l = strlen(q); l && q[l - 1] == ' ';) q[--l] = 0; if (!strcmp(q, name)) return true; }
    return false;
}
static bool is_colour(const album *a, const char *c) { char n[16]; if (!a->l.known) return false; bare(look_name(a->l), n, sizeof n); return !strncmp(n, c, strlen(c)); }
bool search_colour(const search *s, const album *a)
{
    bool any = false;
    for (int i = 0; i < s->n; i++) if (s->t[i].kind == ETA_COLOURED) { any = true; if (!is_colour(a, s->t[i].word)) return false; }
    return any;
}

bool search_fits(const search *q, const album *a, int i)
{
    const song *s = a->songs[i];
    for (int k = 0; k < q->n; k++) {
        const eta_term *t = &q->t[k];
        bool ok = false;
        switch (t->kind) {
        case ETA_WORD: ok = has(s->text, t->word, q->typos); break;
        case ETA_SOUND: ok = eta_sound_fits(s->f, t->word); break;
        case ETA_THING: break;   /* what is on the cover: only the Mac's neural engine sees that */
        case ETA_TITLE: ok = has_raw(s->title, t->word, q->typos); break;
        case ETA_ALBUM: ok = has_raw(s->album, t->word, q->typos); break;
        case ETA_SONG_GENRE: ok = has_raw(s->genre, t->word, q->typos); break;
        case ETA_COMPOSER: ok = has_raw(s->composer, t->word, q->typos); break;
        case ETA_ARTIST: ok = t->word[0] == '=' ? is_name(s->artist, t->word + 1) || is_name(s->album_artist, t->word + 1) || is_name(a->artist, t->word + 1)   /* the whole name: "Arlo" isn't Marlow Finch Trio */
                               : has_raw(s->artist, t->word, q->typos) || has_raw(s->album_artist, t->word, q->typos); break;
        case ETA_BPM: { double b = s->bpm ? s->bpm : a->bpm; ok = b && b >= t->lo && b <= t->hi; break; }
        case ETA_YEAR: ok = s->year && s->year >= t->lo && s->year <= t->hi; break;
        case ETA_COLOURED: ok = is_colour(a, t->word) || (t->alt[0] && has(s->text, t->alt, q->typos)); break;
        }
        if (!ok) return false;
    }
    return true;
}

int search_row(search *s, const shelf *all, order o, album ***out)
{
    album **row = malloc(((size_t)all->n + 1) * 2 * sizeof *row);
    int n = 0;
    if (!row) abort();
    for (s->typos = 0;; s->typos++) {
        for (int i = 0; i < all->n; i++) for (int j = 0; j < all->a[i].n; j++) if (search_fits(s, &all->a[i], j)) { row[n++] = &all->a[i]; break; }
        if (n || s->typos == 2 || !s->n) break;
    }
    if (n) sort_row(row, n, o);
    bool colour = false;
    for (int i = 0; i < s->n; i++) colour |= s->t[i].kind == ETA_COLOURED;
    if (colour) {   /* those whose cover has it come first */
        album **t = row + all->n + 1;
        int k = 0;
        for (int pass = 1; pass >= 0; pass--) for (int i = 0; i < n; i++) if (search_colour(s, row[i]) == pass) t[k++] = row[i];
        memcpy(row, t, (size_t)n * sizeof *row);
    }
    *out = row;
    return n;
}
int *row_same(album *const *was, const int *shown, int n, const shelf *now, album *const *row, int nrow, int *many)
{
    bool *in = calloc((size_t)now->n + 1, sizeof *in);
    int *out = calloc((size_t)nrow + 1, sizeof *out), k;
    if (!in || !out) abort();
    for (int i = 0; i < n; i++) if ((k = shelf_find(now, was[shown[i]]->id)) >= 0) in[k] = true;
    *many = 0;
    for (int i = 0; i < nrow; i++) if (in[row[i] - now->a]) out[(*many)++] = i;
    free(in);
    return out;
}
int row_near(const int *shown, int n, int k) { int i = 0; while (i + 1 < n && abs(shown[i + 1] - k) < abs(shown[i] - k)) i++; return i; }

/* The bytes up to and with the first colon as typed: the wide, small and vertical ones are ':' in plain_text. */
static size_t to_colon(const char *w, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (w[i] == ':') return i + 1;
        if (i + 3 <= n && (!memcmp(w + i, "\xEF\xBC\x9A", 3) || !memcmp(w + i, "\xEF\xB9\x95", 3) || !memcmp(w + i, "\xEF\xB8\x93", 3))) return i + 3;
    }
    return n;
}

int search_boxes(const char *q)
{
    size_t at = 0, end = 0;
    while (q[at]) {
        char w[400], p[1100];
        size_t n = word_at(q + at);
        snprintf(w, sizeof w, "%.*s", (int)n, q + at);
        plain_text(w, p, sizeof p);
        if (field_of(p) >= 0) end = at + (space(q[at + n - 1]) ? n : to_colon(q + at, n));   /* still being typed: only its name in a box */
        at += n;
    }
    return (int)end;
}

/* What is counted: each album once for each of these, under its plain name. */
typedef struct { map m; const char *v; bool exact; } tally;
typedef struct { char *label, *value; int count, seen; } counted;
static void count(tally *t, struct block **mem, int nth, const char *key, const char *label, const char *value)
{
    if (!key[0]) return;
    void **at = map_at(&t->m, key, true);
    if (!*at) { counted *c = take(mem, sizeof *c); *c = (counted){ text_in(mem, label), text_in(mem, value), 0, -1 }; *at = c; }
    counted *c = *at;
    if (c->seen != nth) c->seen = nth, c->count++;
}
static void count_name(tally *t, struct block **mem, int nth, const char *name)
{
    char p[1100], cut[100];
    snprintf(cut, sizeof cut, "%s", name);
    plain_text(cut, p, sizeof p);
    if (strstr(p, t->v)) count(t, mem, nth, p, cut, cut);
}
static bool formats;   /* how to sort the hints: qsort has no argument for it. Only the window's thread asks for hints */
static int by_count(const void *a, const void *b)
{
    const hint *x = a, *y = b;
    if (formats) return (eta_sound_rank(x->label) > eta_sound_rank(y->label)) - (eta_sound_rank(x->label) < eta_sound_rank(y->label));
    return x->count != y->count ? y->count - x->count : strcmp(x->label, y->label);
}

/* The artists meant by what is typed after the filters, up to three: "saveline" and "so aveline" suggest artist:"Sol Aveline". Once the whole name is there it stays
 * suggested while more is typed, which is kept: "sol aveline stay" is artist:"Sol Aveline" stay. */
typedef struct { char typed[9][1100]; size_t end[9]; int n; bool all; } typing;
static int artist_fit(const typing *t, const char *name, int *words)   /* the rank, and how many of the words are the name; -1: not meant */
{
    for (int i = t->n; i-- > 0;) {
        int r = eta_name_fit((const uint8_t *)name, strlen(name), (const uint8_t *)t->typed[i], strlen(t->typed[i]));
        if (!r || (r > 0 && t->all && i == t->n - 1)) { *words = i; return r; }
    }
    return -1;
}
static void count_artist(tally *t, struct block **mem, int nth, const typing *ty, const char *name)
{
    char p[1100], cut[100];
    int k;
    if (strlen(name) >= sizeof cut || strchr(name, '"')) return;
    snprintf(cut, sizeof cut, "%s", name);
    plain_text(cut, p, sizeof p);
    if (artist_fit(ty, p, &k) >= 0) count(t, mem, nth, p, cut, cut);
}
static int artist_hints(const char *q, const shelf *all, order o, hint *out, int cap)
{
    typing ty = { .n = 0 };
    char head[400], cut[400], p[1100];
    size_t from = (size_t)search_boxes(q), at = from;
    snprintf(head, sizeof head, "%.*s", (int)from, q);
    plain_text(head, p, sizeof p);
    if (!q[from] || strstr(p, "artist:")) return 0;
    while (q[at] && ty.n < 8) {
        at += word_at(q + at);
        unquote(q + from, at - from, cut, sizeof cut);
        plain_text(cut, ty.typed[ty.n], sizeof ty.typed[0]);
        ty.end[ty.n++] = at;
    }
    ty.all = !q[at];
    tally t = { 0 };
    struct block *mem = NULL;
    album **row;
    search s = search_parse(head);
    int many = search_row(&s, all, o, &row), n = 0, most = 0, rank[3];
    for (int i = 0; i < many; i++) {
        const album *a = row[i];
        count_artist(&t, &mem, i, &ty, a->artist);
        for (int j = 0; j < a->n; j++) if (!j || strcmp(a->songs[j]->artist, a->songs[j - 1]->artist)) count_artist(&t, &mem, i, &ty, a->songs[j]->artist);
    }
    if (cap > 3) cap = 3;
    for (size_t i = 0; i < t.m.cap; i++) if (t.m.k[i]) {
        const counted *c = t.m.v[i];
        int k, r, to;
        plain_text(c->label, p, sizeof p);
        r = artist_fit(&ty, p, &k);
        if (k < most) continue;
        if (k > most) { most = k; n = 0; }
        for (to = n; to > 0; to--) {   /* the best first, then those with the most albums */
            const hint *b = &out[to - 1];
            char than[120];
            snprintf(than, sizeof than, strchr(c->label, ' ') ? "artist:\"%s\"" : "artist:%s", c->label);
            if (rank[to - 1] != r ? rank[to - 1] < r : b->count != c->count ? b->count > c->count : strcmp(b->label, than) < 0) break;
        }
        if (to >= cap) continue;
        if (n < cap) n++;
        for (int j = n - 1; j > to; j--) { out[j] = out[j - 1]; rank[j] = rank[j - 1]; }
        hint *h = &out[to];
        *h = (hint){ .field = F_ARTIST, .count = c->count, .note = "Albums by this artist" };
        rank[to] = r;
        snprintf(h->label, sizeof h->label, strchr(c->label, ' ') ? "artist:\"%s\"" : "artist:%s", c->label);
        snprintf(h->query, sizeof h->query, "%.150s%s %.140s", head, h->label, q + ty.end[k]);
    }
    free(row); map_free(&t.m);
    while (mem) { struct block *b = mem->next; free(mem); mem = b; }
    return n;
}

int search_hints(const char *q, const shelf *all, order o, hint *out, int cap)
{
    size_t at = 0, last = 0, before = 0;
    int n = 0;
    char open[1100], head[400], cut[400], w[400];
    while (q[at]) { before = last; last = at; at += word_at(q + at); }
    if (at && space(q[at - 1])) last = at;
    unquote(q + last, at - last, cut, sizeof cut);
    plain_text(cut, open, sizeof open);
    if (last < at && before < last && open[0] && !strncmp("khz", open, strlen(open))) {   /* "44.1 kHz" is one word */
        char rate[400], *end;
        unquote(q + before, last - before, rate, sizeof rate);
        if (isdigit((unsigned char)rate[0]) && (strtod(rate, &end), !*end)) { snprintf(w, sizeof w, "%.380s%.10s", rate, open); strcpy(open, w); last = before; }
    }
    snprintf(head, sizeof head, "%.*s", (int)last, q);
    int f = field_of(open);
    if (f < 0) {
        size_t l = strlen(open);
        if (!strchr(open, ':')) n = artist_hints(q, all, o, out, cap);
        for (size_t i = 0; i < NEL(FIELDS) && n < cap; i++) {
            char name[20];
            bare(FIELDS[i].name, name, sizeof name);
            if (l ? l < 2 || (strncmp(name, open, l) && strncmp(FIELDS[i].key, open, l)) : head[0] || i > F_FORMAT) continue;
            hint *h = &out[n++];
            *h = (hint){ .field = (int)i };
            snprintf(h->label, sizeof h->label, "%s", FIELDS[i].name); snprintf(h->note, sizeof h->note, "%s", FIELDS[i].note);
            snprintf(h->query, sizeof h->query, "%.300s%s", head, FIELDS[i].key);
        }
        if (eta_sound_typed(open) && !strchr(open, ':')) {   /* "flac" finds names; the formats are a click away */
            snprintf(w, sizeof w, "%.280sformat:%.90s", head, open);
            hint more[8];
            int m = search_hints(w, all, o, more, 5);
            for (int i = 0; i < m && n < cap; i++) { out[n] = more[i]; strcpy(out[n++].note, "Format"); }
        }
        return n;
    }
    char *v = strchr(open, ':');
    tally t = { .v = v + 1 };
    struct block *mem = NULL;
    album **row;
    search s = search_parse(head);
    int many = search_row(&s, all, o, &row);
    *v = 0;
    for (int i = 0; i < many; i++) {
        const album *a = row[i];
        char b[60], c[60];
        switch (f) {
        case F_COLOUR: bare(look_name(a->l), b, sizeof b); if (a->l.known && !strncmp(b, !strcmp(t.v, "gray") ? "grey" : t.v, strlen(t.v))) count(&t, &mem, i, b, look_name(a->l), b); break;
        case F_GENRE: snprintf(cut, sizeof cut, "%.99s", a->genre); plain_text(cut, w, sizeof w); if (strstr(w, t.v)) count(&t, &mem, i, a->genre_id, a->genre, a->genre); break;
        case F_ARTIST: count_name(&t, &mem, i, a->artist); for (int j = 0; j < a->n; j++) if (!j || strcmp(a->songs[j]->artist, a->songs[j - 1]->artist)) count_name(&t, &mem, i, a->songs[j]->artist); break;
        case F_COMPOSER: for (int j = 0; j < a->n; j++) if (!j || strcmp(a->songs[j]->composer, a->songs[j - 1]->composer)) count_name(&t, &mem, i, a->songs[j]->composer); break;
        case F_FORMAT:
            for (int j = 0; j < a->n; j++) {
                for (int k = 0; k < 3; k++) {
                    char *unit;
                    if (k == 0) eta_sound_quality(a->songs[j]->f, b, sizeof b); else if (k == 1) eta_sound_rate(a->songs[j]->f, b, sizeof b); else snprintf(b, sizeof b, "%s", a->songs[j]->f.kind);
                    if (!isfinite(eta_sound_rank(b)) || !eta_sound_suggests(b, t.v)) continue;
                    snprintf(c, sizeof c, "%s", b); for (char *p = c; *p; p++) *p = (char)tolower((unsigned char)*p);
                    if ((unit = strstr(c, " khz"))) *unit = 0;
                    count(&t, &mem, i, b, b, c);
                }
            }
            break;
        case F_YEAR: if (!t.v[0] && a->year) { int d = a->year / 10 * 10; snprintf(b, sizeof b, "%ds", d); snprintf(c, sizeof c, "%d-%d", d, d + 9); count(&t, &mem, i, b, b, c); } break;
        case F_TEMPO:
            if (!t.v[0] && a->bpm) {
                static const char *const N4[][3] = { { "a", "Under 90", "<90" }, { "b", "90\xE2\x80\x93" "120", "90-120" }, { "c", "120\xE2\x80\x93" "150", "120-150" }, { "d", "Over 150", ">150" } };
                const char *const *x = N4[a->bpm < 90 ? 0 : a->bpm <= 120 ? 1 : a->bpm <= 150 ? 2 : 3];
                count(&t, &mem, i, x[0], x[1], x[2]);
            }
        }
    }
    hint *h = calloc(t.m.n + 1, sizeof *h);
    int m = 0;
    if (!h) abort();
    for (size_t i = 0; i < t.m.cap; i++) if (t.m.k[i]) {
        const counted *c = t.m.v[i];
        hint *x = &h[m++];
        x->field = f; x->count = c->count;
        const char *k = strchr(c->value, ' ') ? "\"" : "";
        snprintf(x->label, sizeof x->label, "%s", c->label);
        snprintf(x->query, sizeof x->query, "%.250s%.10s:%s%.120s%s ", head, open, k, c->value, k);
        for (size_t j = 0; f == F_COLOUR && j < NEL(COLOURS); j++) if (!strcmp(COLOURS[j], c->value)) x->l = sample(j);
    }
    formats = f == F_FORMAT;
    qsort(h, (size_t)m, sizeof *h, by_count);
    if (m > cap) m = cap;
    if (m > 40) m = 40;
    memcpy(out, h, (size_t)m * sizeof *h);
    free(h); free(row); map_free(&t.m);
    while (mem) { struct block *b = mem->next; free(mem); mem = b; }
    return m;
}

/* ---- the strip ---- */

static double clamp(double x, double lo, double hi) { return x < lo ? lo : x > hi ? hi : x; }
static bool same_shelf(order o, const album *a, const album *b)   /* do they stand on the same one? */
{
    char x[8], y[8];
    if (album_singles(a) || album_singles(b)) return album_singles(a) && album_singles(b);
    if (o == BY_ARTIST) { eta_initial(a->filed, x); eta_initial(b->filed, y); return !strcmp(x, y); }
    return o == BY_DATE ? a->year / 10 == b->year / 10 : o == BY_GENRE || o == BY_BOTH ? !strcmp(a->genre_id, b->genre_id) : o == BY_FORMAT ? !strcmp(a->section, b->section) : o == BY_KEY ? a->key == b->key
         : (a->bpm ? (int)(a->bpm / 10) : -1) == (b->bpm ? (int)(b->bpm / 10) : -1);
}
strip strip_make(album *const *row, int n, order o)
{
    strip s = { calloc((size_t)n + 1, sizeof(double)), n, NULL, 0 };
    if (!s.at) abort();
    for (int i = 0; i < n; i++) s.at[i] = (i + 0.5) / n;
    if (o == BY_COLOUR) return s;
    if (!(s.from = calloc((size_t)n + 1, sizeof(int)))) abort();
    for (int i = 0; i < n; i++) if (!i || !same_shelf(o, row[i], row[i - 1])) s.from[s.nshelves++] = i;
    s.from[s.nshelves] = n;
    return s;
}
void strip_free(strip *s) { free(s->at); free(s->from); memset(s, 0, sizeof *s); }
double strip_place(const strip *s, double x) { return s->n ? clamp(x * s->n - 0.5, 0, s->n - 1) : 0; }
int strip_album(const strip *s, double x) { return (int)floor(strip_place(s, x) + 0.5); }

/* ---- tempo ---- */

double tempo_of(const float *x, int n)
{
    int frames = eta_frames(n);
    float *s = frames > 0 ? malloc((size_t)frames * sizeof *s) : NULL;
    double bpm = s && eta_starts(x, n, s) ? eta_tempo(s, frames) : 0;
    free(s);
    return bpm;
}
