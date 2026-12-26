/* Songs, albums, search and order: see library.h. SPDX-License-Identifier: MIT */
#include "library.h"
#include "../eta-player/eta-library/LibraryCore.h"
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
#ifndef M_PI
#define M_PI 3.14159265358979323846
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
    s->changed = changed; s->seconds = t->seconds; s->bpm = t->bpm; s->year = t->year; s->track = t->track; s->heard = heard; s->key = key; s->f = t->f; s->refs = 1;
    return s;
}
song *song_new(const char *path, double changed, const tags *t, bool heard)
{
#define S(x) ((x) ? (x) : "")
    return make(path, changed, (const char *const[]){ S(t->title), S(t->artist), S(t->album), S(t->album_artist), S(t->genre), S(t->composer) }, t, heard, UNHEARD);
#undef S
}
song *song_heard(const song *s, double bpm, int key)
{
    tags t = { .year = s->year, .track = s->track, .seconds = s->seconds, .bpm = s->bpm ? s->bpm : bpm, .f = s->f };
    return make(s->path, s->changed, (const char *const[]){ s->title, s->artist, s->album, s->album_artist, s->genre, s->composer }, &t, s->heard || !s->bpm, key);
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

void keep_remove(keep *k, const char *f)
{
    int j = 0;
    for (int i = 0; i < k->nfolders; i++) if (strcmp(k->folders[i], f)) k->folders[j++] = k->folders[i]; else free(k->folders[i]);
    k->nfolders = j;
}
bool keep_add(keep *k, const char *f)
{
    for (int i = 0; i < k->nfolders; i++) if (!strcmp(k->folders[i], f) || path_inside(f, k->folders[i])) return false;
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
        fprintf(f, "S\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%.3f\t%.3f\t%g\t%d\t%d\t%d\t%s\t%d\t%d\t%d\t%d\n", s->path, s->title, s->artist, s->album, s->album_artist, s->genre, s->composer,
                s->changed, s->seconds, s->bpm, s->year, s->track, s->heard, s->f.kind, s->f.rate, s->f.bits, s->f.channels, s->key);
    }
    for (size_t i = 0; i < k->looks.cap; i++) if (k->looks.k[i]) {   /* the album's name has a line of its own: its key has a line break */
        const sight *l = k->looks.v[i];
        char hex[2 * THUMB + 1] = "";
        for (int j = 0; l->has && j < THUMB; j++) snprintf(hex + 2 * j, 3, "%02x", l->small[j]);
        const char *nl = strchr(k->looks.k[i], '\n');
        fprintf(f, "L\t%.*s\t%s\t%g\t%g\t%d\t%s\n", (int)(nl - k->looks.k[i]), k->looks.k[i], nl + 1, l->l.hue, l->l.light, l->l.known, hex);
    }
    fprintf(f, "end\n");
    return !ferror(f);
}
static int cut_line(char *l, char **v, int most)
{
    int n = 0;
    l[strcspn(l, "\r\n")] = 0;
    for (char *p = l; p && n < most;) { v[n++] = p; if ((p = strchr(p, '\t'))) *p++ = 0; }
    return n;
}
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
    char *l = malloc(CAP), *v[20], id[2300];
    bool whole = false;
    if (!l) abort();
    if (!fgets(l, (int)CAP, f) || strncmp(l, FIRST, strlen(FIRST))) { free(l); return false; }
    while (fgets(l, (int)CAP, f)) {
        int n = cut_line(l, v, NEL(v));
        if (n == 2 && *v[0] == 'F') keep_add(k, v[1]);
        else if ((n == 18 || n == 19) && *v[0] == 'S') {   /* 18, and 6 below: from before the keys and the small covers */
            tags t = { .seconds = atof(v[9]), .bpm = atof(v[10]), .year = atoi(v[11]), .track = atoi(v[12]), .f = { .rate = atoi(v[15]), .bits = atoi(v[16]), .channels = atoi(v[17]) } };
            snprintf(t.f.kind, sizeof t.f.kind, "%s", v[14]);
            keep_put(k, make(v[1], atof(v[8]), (const char *const *)v + 2, &t, atoi(v[13]) != 0, n == 19 ? key_kept(atoi(v[18])) : UNHEARD));
        } else if ((n == 6 || n == 7) && *v[0] == 'L') {
            uint8_t small[THUMB];
            snprintf(id, sizeof id, "%s\n%s", v[1], v[2]);
            keep_look(k, id, (look){ atof(v[3]), atof(v[4]), atoi(v[5]) != 0 }, n == 7 && unhex(v[6], small) ? small : NULL);
        } else if (n == 1 && !strcmp(v[0], "end")) whole = true;
    }
    free(l);
    return whole;
}

/* ---- formats ---- */

static void khz(int rate, char *out, size_t cap) { int n = (rate + 50) / 100; if (n % 10) snprintf(out, cap, "%d.%d kHz", n / 10, n % 10); else snprintf(out, cap, "%d kHz", n / 10); }
void sound_label(sound f, char *out, size_t cap)
{
    char k[24];
    khz(f.rate, k, sizeof k);
    if (f.bits == 1) {
        if (f.rate <= 0) snprintf(out, cap, "DSD"); else if (f.rate % 2822400 == 0) snprintf(out, cap, "DSD%d", f.rate / 44100); else snprintf(out, cap, "DSD %.3f MHz", f.rate / 1e6);
    } else if (!f.kind[0] || f.rate <= 0) out[0] = 0;
    else if (f.bits > 0) snprintf(out, cap, "%s / %d-bit", k, f.bits);
    else snprintf(out, cap, "%s %s", f.kind, k);
}
void sound_section(sound f, char *out, size_t cap)
{
    if (f.bits == 1) sound_label(f, out, cap); else if (!f.kind[0] || f.rate <= 0) out[0] = 0; else if (!f.bits) snprintf(out, cap, "Other"); else khz(f.rate, out, cap);
}
void sound_quality(sound f, char *out, size_t cap)
{
    if (f.bits == 1) { sound_label(f, out, cap); return; }
    snprintf(out, cap, "%s", !f.kind[0] || f.rate <= 0 ? "" : !f.bits ? "Other" : f.rate > 48000 || f.bits > 16 ? "Hi-Res" : f.bits == 16 && f.rate >= 44100 ? "CD" : "Other");
}
static const char *const KINDS[] = { "DSF", "DFF", "FLAC", "ALAC", "WAV", "AIFF" };
double sound_worth(sound f)
{
    size_t i = 0;
    while (i < NEL(KINDS) && strcmp(KINDS[i], f.kind)) i++;
    return (f.bits == 1 ? 2e13 : f.bits > 0 ? 1e13 : 0) + f.rate * 1e4 + (double)(NEL(KINDS) - i) * 100 + f.bits;
}
const float *sound_tint(const char *n)
{
    static const struct { const char *name; float c[3]; } T[] = { { "44.1 kHz", { .90f, .28f, .21f } }, { "48 kHz", { .93f, .61f, .22f } }, { "88.2 kHz", { .92f, .86f, .27f } }, { "96 kHz", { .46f, .75f, .32f } },
        { "176.4 kHz", { .45f, .78f, .82f } }, { "192 kHz", { .29f, .45f, .76f } }, { "352.8 kHz", { .72f, .31f, .65f } }, { "384 kHz", { .52f, .41f, .73f } }, { "705.6 kHz", { .80f, .68f, .79f } }, { "768 kHz", { .80f, .68f, .79f } } };
    static const float DSD[] = { .86f, .87f, .87f };
    if (!strncmp(n, "DSD", 3)) return DSD;
    for (size_t i = 0; i < NEL(T); i++) if (!strcmp(T[i].name, n)) return T[i].c;
    return NULL;
}
static void bare(const char *s, char *out, size_t cap) { size_t n = 0; for (; *s && n + 1 < cap; s++) if (isalnum((unsigned char)*s) || (*s & 0x80)) out[n++] = (char)tolower((unsigned char)*s); out[n] = 0; }
static bool sound_fits(sound f, const char *v)
{
    char q[40], b[40], w[100];
    bare(v, w, sizeof w);
    sound_quality(f, q, sizeof q); bare(q, b, sizeof b);
    if (!strncmp(b, w, strlen(w))) return true;
    bare(f.kind, b, sizeof b);
    return !strncmp(b, w, strlen(w));
}

/* ---- keys ---- */

int key_place(int k) { return ((k % 12 + (k < 12 ? 0 : 3)) * 7 + 7) % 12 * 2 + (k < 12); }
const char *key_name(int k, char out[4]) { int p = key_place(k); snprintf(out, 4, "%u%c", (unsigned)(p / 2 + 1) % 100, p & 1 ? 'B' : 'A'); return out; }
const float *key_tint(int k)
{
    static const float C[2][12][3] = {
        { { .71f, 1, .88f }, { .77f, 1, .74f }, { .82f, .97f, .66f }, { .88f, .89f, .65f }, { .96f, .77f, .67f }, { .99f, .69f, .72f }, { .96f, .68f, .80f }, { .89f, .68f, .91f }, { .82f, .69f, .98f }, { .76f, .77f, .99f }, { .71f, .90f, .99f }, { .69f, .99f, .98f } },
        { { .55f, 1, .82f }, { .63f, 1, .61f }, { .71f, .96f, .46f }, { .82f, .81f, .45f }, { .94f, .63f, .47f }, { .99f, .50f, .55f }, { .94f, .49f, .69f }, { .82f, .49f, .86f }, { .70f, .50f, .99f }, { .63f, .62f, 1 }, { .55f, .83f, .99f }, { .50f, .99f, .97f } } };
    int p = key_place(k);
    return C[p & 1][p / 2];
}

static double sound_rank(const char *n)   /* what format: lists, high to low */
{
    static const char *const R[] = { "Hi-Res", "CD", "FLAC", "ALAC", "WAV", "AIFF" };
    for (size_t i = 0; i < NEL(R); i++) if (!strcmp(R[i], n)) return (double)i;
    return strncmp(n, "DSD", 3) ? INFINITY : -(atof(n + 3) > 0 ? atof(n + 3) : 1);
}

/* ---- albums ---- */

typedef struct { char *id; song *s; char *dir; } filed;
static int by_id(const void *a, const void *b)
{
    const filed *x = a, *y = b;
    int c = strcmp(x->id, y->id);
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
    int n = a->n < 200 ? a->n : 200, nt = 0, nb = 0;   /* a folder with thousands of loose songs is no album: its start speaks for it */
    double tagged[200], all[200], worth[200] = { 0 };
    char (*v)[40] = malloc(200 * sizeof *v), (*g)[40] = malloc(200 * sizeof *g);
    if (!v || !g) abort();
    bool one = true;
    for (int i = 0; i < n; i++) {
        const song *t = a->songs[i];
        one &= !strcmp(t->artist, s->artist);
        if (t->bpm) { all[nb++] = t->bpm; if (!t->heard) tagged[nt++] = t->bpm; }
        if (t->year && (!a->year || t->year < a->year)) a->year = t->year;
    }
    int cut = slash(s->path);
    snprintf(w, sizeof w, "%.*s", cut > 0 ? cut : 0, s->path);
    a->title = s->album[0] ? s->album : text_in(m, w + slash(w) + 1);
    a->artist = s->album_artist[0] ? s->album_artist : one ? s->artist : (char *)"Various Artists";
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
    for (int i = 0; i < n; i++) { sound_section(a->songs[i]->f, v[i], sizeof *v); worth[i] = sound_worth(a->songs[i]->f); }
    if ((at = most(v, worth, n)) >= 0) {
        a->section = text_in(m, v[at]);
        for (int i = 0; i < n; i++) { if (!strcmp(v[i], a->section)) snprintf(v[i], sizeof *v, "%s", a->songs[i]->f.kind); else v[i][0] = 0; }
        at = most(v, worth, n);
        a->kind = a->songs[at]->f.kind;
        for (int i = 0; i < n; i++) if (v[i][0]) { if (!strcmp(v[i], a->kind)) sound_label(a->songs[i]->f, v[i], sizeof *v); else v[i][0] = 0; }
        at = most(v, worth, n);
        a->format = text_in(m, v[at]);
        a->worth = worth[at];
    }
    free(v); free(g);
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
        bool in = false;
        for (int j = 0; j < k->nfolders && !in; j++) in = path_inside(s->path, k->folders[j]);
        if (!in) continue;
        char id[2300], dir[1100];
        album_id(s, id, sizeof id);
        int cut = slash(s->path);
        snprintf(dir, sizeof dir, "%.*s", cut > 0 ? cut : 0, s->path);
        f[n++] = (filed){ text_in(&tmp, id), song_ref(s), text_in(&tmp, dir) };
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
int shelf_find(const shelf *s, const char *id) { void **v = map_at((map *)&s->home, id, false); return v ? (int)(uintptr_t)*v - 1 : -1; }
void album_version(const album *a, int i, int *from, int *to)
{
    *from = 0; *to = a->n;
    for (int k = 0; k < a->nversions; k++) { if (a->versions[k] <= i) *from = a->versions[k]; else { *to = a->versions[k]; break; } }
}

/* ---- albums with the same cover are one (the Mac's SameCover.swift) ---- */

/* Do two small covers differ by at most this in every spot? The same cover in another size or quality stays within 30, different covers are above 130; but those
 * with only a few small words changed can be as near as 0 to 17. */
static bool alike(const uint8_t *a, const uint8_t *b, int limit) { for (int i = 0; i < THUMB; i++) if (abs(a[i] - b[i]) > limit) return false; return true; }

/* "Kind of Blue (Legacy Edition)" begins with "Kind of Blue", but "Volume 10" not with "Volume 1". */
static bool begins(const char *l, const char *s)
{
    size_t n = strlen(s);
    if (strncmp(l, s, n)) return false;
    const uint8_t *c = (const uint8_t *)l + n;
    if (*c < 0x80) return !isalnum(*c);
    return (*c == 0xE2 && c[1] == 0x80) || (*c == 0xE3 && c[1] == 0x80) || (*c == 0xEF && c[1] == 0xBC && c[2] < 0x90);   /* a dash or a quote; a bracket as in Japanese */
}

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

typedef struct { const char *key, *title, *id; int i; } named;
static int by_named(const void *a, const void *b)   /* the shortest title first: the others may begin with it */
{
    const named *x = a, *y = b;
    int c = strcmp(x->key, y->key);
    if (!c) c = (strlen(x->title) > strlen(y->title)) - (strlen(x->title) < strlen(y->title));
    return c ? c : strcmp(x->id, y->id);
}
typedef struct { album *a; bool away; int v, from, n; } part;   /* v: the version it is in; its songs in `in` */
static int by_best(const void *a, const void *b)   /* what can be played now, then the best format, then the most songs: "Deluxe" before the plain one */
{
    const part *x = a, *y = b;
    int c = x->away - y->away;
    if (!c) c = (x->a->worth < y->a->worth) - (x->a->worth > y->a->worth);
    if (!c) c = (x->a->n < y->a->n) - (x->a->n > y->a->n);
    return c ? c : strcmp(x->a->id, y->a->id);
}
static song *const *parts_in;   /* for by_first: the songs of the parts. Only the thread that reads folders gets here */
static int by_first(const void *a, const void *b) { const part *x = a, *y = b; int c = x->v - y->v; return c ? c : natural(parts_in[x->from]->path, parts_in[y->from]->path); }
static int by_track(const void *a, const void *b) { return (*(song *const *)a)->track - (*(song *const *)b)->track; }

static album one(part *p, int np, struct block **m)
{
    album a = { 0 };
    map there = { 0 }, *names = calloc((size_t)np, sizeof *names);   /* there: each song's name, to the last one of `in` with it, from there to the one before in `next` */
    struct block *tmp = NULL;
    int most_ = 0, n = 0, k = 0, out = 0;
    qsort(p, (size_t)np, sizeof *p, by_best);
    for (int i = 0; i < np; i++) most_ += p[i].a->n;
    song **in = malloc((size_t)most_ * sizeof *in);
    int *next = malloc((size_t)most_ * sizeof *next);
    char **name = malloc((size_t)most_ * sizeof *name);
    if (!names || !in || !next || !name) abort();
    for (int i = 0; i < np; i++) {
        p[i].from = n; p[i].n = 0;
        for (int j = 0; j < p[i].a->n; j++) {   /* a song that is there already in the same type, sample rate and bits stays out; its file isn't touched */
            song *s = p[i].a->songs[j];
            char w[2300], t[1100], cut[1000];
            snprintf(cut, sizeof cut, "%s", s->title); plain_text(cut, t, sizeof t);
            size_t l = (size_t)snprintf(w, sizeof w, "%s\n", t);
            snprintf(cut, sizeof cut, "%s", s->artist); plain_text(cut, w + l, sizeof w - l);
            void **at = map_at(&there, w, false);
            bool twice = false;
            for (int q = at ? (int)(uintptr_t)*at : 0; q && !twice; q = next[q - 1]) {
                const song *o = in[q - 1];
                twice = q <= p[i].from && s->f.kind[0] && !strcmp(o->f.kind, s->f.kind) && o->f.rate == s->f.rate && o->f.bits == s->f.bits && fabs(o->seconds - s->seconds) <= 2;
            }
            if (twice) { song_drop(s); continue; }
            at = map_at(&there, w, true);
            next[n] = (int)(uintptr_t)*at; name[n] = text_in(&tmp, w); in[n++] = s;
            *at = (void *)(uintptr_t)n;
        }
        p[i].n = n - p[i].from;
        if (!p[i].n) { p[i].v = np; continue; }   /* nothing of it is new */
        /* The same songs in another format are another version; other songs belong to the first: a compilation kept in a folder for each artist, or disc 2. */
        int v = 0;
        for (; v < k; v++) { int had = 0; for (int j = p[i].from; j < n; j++) had += map_at(&names[v], name[j], false) != NULL; if (had * 2 < p[i].n) break; }
        if (v == k) k++;
        for (int j = p[i].from; j < n; j++) map_at(&names[v], name[j], true);
        p[i].v = v;
    }
    a.id = p[0].a->id; a.l = p[0].a->l; a.small = p[0].a->small; a.n = n;
    a.songs = take(m, (size_t)n * sizeof *a.songs);
    a.versions = take(m, (size_t)k * sizeof(int)); a.nversions = k;
    int real = 0;
    for (int i = 0; i < np; i++) if (p[i].n) p[real++] = p[i];
    parts_in = in;
    qsort(p, (size_t)real, sizeof *p, by_first);
    for (int i = 0; i < real;) {
        int v = p[i].v, start = out, many = 0;
        for (; i < real && p[i].v == v; i++, many++) { memcpy(a.songs + out, in + p[i].from, (size_t)p[i].n * sizeof *in); out += p[i].n; }
        a.versions[v] = start;
        if (many < 2) continue;
        int len = out - start;   /* by track, if every one has another number */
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
    while (tmp) { struct block *b = tmp->next; free(tmp); tmp = b; }
    map_free(&there); free(names); free(in); free(next); free(name);
    fill(&a, m);
    return a;
}

static int root(const int *into, int i) { while (into[i] != i) i = into[i]; return i; }
shelf *shelf_make(const keep *k, bool (*away)(const song *, void *), void *arg)
{
    shelf *h = shelf_parts(k);
    size_t cap = (size_t)h->n + 1;
    int *into = malloc(cap * sizeof *into), *firsts = malloc(2 * cap * sizeof *firsts), nn = 0, count = 0;
    named *g = malloc(2 * cap * sizeof *g);
    part *p = malloc(cap * sizeof *p);
    album *a = calloc(cap, sizeof *a);
    struct block *tmp = NULL;
    char w[1101], cut[1000];
    if (!into || !firsts || !g || !p || !a) abort();
    for (int i = 0; i < h->n; i++) {
        into[i] = i;
        if (!h->a[i].small) continue;
        w[0] = 't';
        snprintf(cut, sizeof cut, "%s", h->a[i].title); plain_text(cut, w + 1, sizeof w - 1);
        char *t = text_in(&tmp, w);
        g[nn++] = (named){ t, t + 1, h->a[i].id, i };
        w[0] = 'a';
        snprintf(cut, sizeof cut, "%s", h->a[i].artist); plain_text(cut, w + 1, sizeof w - 1);
        if (w[1] && strcmp(h->a[i].artist, "Various Artists")) g[nn++] = (named){ text_in(&tmp, w), t + 1, h->a[i].id, i };
    }
    qsort(g, (size_t)nn, sizeof *g, by_named);
    for (int i = 0, nf = 0; i < nn; i++) {
        if (i && strcmp(g[i].key, g[i - 1].key)) nf = 0;
        int f = 0;
        while (f < nf && !alike(h->a[g[firsts[f]].i].small, h->a[g[i].i].small, begins(g[i].title, g[firsts[f]].title) ? 32 : 3)) f++;
        if (f < nf) into[root(into, g[i].i)] = root(into, g[firsts[f]].i); else firsts[nf++] = i;
    }
    /* The parts of each, one after the other: firsts and into are lists now. */
    int *head = firsts, *next = firsts + cap;
    for (int i = 0; i < h->n; i++) head[i] = -1;
    for (int i = h->n; i-- > 0;) { int r = root(into, i); next[i] = head[r]; head[r] = i; }
    for (int r = 0; r < h->n; r++) {
        if (head[r] < 0) continue;
        int np = 0;
        for (int i = head[r]; i >= 0; i = next[i]) { p[np++] = (part){ .a = &h->a[i], .away = away && away(h->a[i].songs[0], arg) }; *map_at(&h->home, h->a[i].id, true) = (void *)(uintptr_t)(count + 1); }
        a[count++] = np == 1 ? *p[0].a : one(p, np, &h->mem);
    }
    while (tmp) { struct block *b = tmp->next; free(tmp); tmp = b; }
    free(into); free(firsts); free(g); free(p); free(h->a);
    h->a = a; h->n = count;
    return h;
}

/* ---- order ---- */

static const char *const COLOURS[] = { "red", "orange", "yellow", "green", "cyan", "blue", "purple", "pink", "white", "grey", "black" };
static look sample(size_t i) { static const double H[] = { 0, 1, 2, 4, 6, 7.5, 9, 10.5 }, L[] = { 0.95, 0.5, 0.05 }; return i < 8 ? (look){ H[i] / 12, 0.5, true } : (look){ -1, L[i - 8], true }; }

const char *look_name(look l)
{
    static const char *const N12[] = { "Red", "Orange", "Yellow", "Green", "Green", "Green", "Cyan", "Blue", "Blue", "Purple", "Pink", "Pink" };
    return !l.known ? "No cover" : l.hue < 0 ? l.light > 0.7 ? "White" : l.light < 0.25 ? "Black" : "Grey" : N12[(int)((l.hue + 1.0 / 24) * 12) % 12];
}
/* Red first, round the colour wheel; then covers without colour, light to dark. */
static double look_place(look l) { return !l.known ? INFINITY : l.hue >= 0 ? fmod(l.hue + 1.0 / 24, 1) : 2 - l.light; }

const char *shelf_name(order o, const album *a, char *out, size_t cap)
{
    char t[40] = "No tempo";
    if (a->bpm) snprintf(t, sizeof t, "%d\xE2\x80\x93%d BPM", (int)(a->bpm / 10) * 10, (int)(a->bpm / 10) * 10 + 9);
    snprintf(out, cap, "%s%s%s", o == BY_GENRE ? a->genre[0] ? a->genre : "No genre" : o == BY_FORMAT ? a->section[0] ? a->section : "No format" : o == BY_COLOUR ? look_name(a->l) : t,
             o == BY_BOTH ? " \xC2\xB7 " : "", o == BY_BOTH ? look_name(a->l) : "");
    return out;
}

/* Tempo: shelves of 10 BPM, each round the Camelot wheel, then by colour where no key is known. Both: the same shelves, each by colour. Genre: A to Z, each by
 * colour. Format: the best first, each by artist, then year. What isn't known comes last. */
static int cmp(double x, double y) { return (x > y) - (x < y); }
static int by_order(order o, const album *a, const album *b)
{
    int c = 0;
    double ta = a->bpm ? a->bpm : INFINITY, tb = b->bpm ? b->bpm : INFINITY, ca = look_place(a->l), cb = look_place(b->l);
    if (o == BY_GENRE) { if (!(c = !a->genre_id[0] - !b->genre_id[0]) && !(c = strcmp(a->genre_id, b->genre_id))) c = cmp(ca, cb); }
    else if (o == BY_FORMAT) c = cmp(b->worth, a->worth);
    else if (o == BY_TEMPO) { if (!(c = cmp(floor(ta / 10), floor(tb / 10))) && !(c = cmp(a->key < 0 ? 99 : key_place(a->key), b->key < 0 ? 99 : key_place(b->key)))) c = a->key < 0 ? cmp(ca, cb) : cmp(ta, tb); }
    else if (o == BY_COLOUR) { if (!(c = cmp(ca, cb))) c = cmp(ta, tb); }
    else if (!(c = cmp(floor(ta / 10), floor(tb / 10)))) c = cmp(ca, cb);
    if (!c) c = strcmp(a->artist, b->artist);
    if (!c && o == BY_FORMAT) c = cmp(a->year ? a->year : 99999, b->year ? b->year : 99999);
    if (!c) c = strcmp(a->title, b->title);
    return c ? c : strcmp(a->id, b->id);
}
#define SORT(o) static int sort_##o(const void *a, const void *b) { return by_order(o, *(album *const *)a, *(album *const *)b); }
SORT(BY_COLOUR) SORT(BY_TEMPO) SORT(BY_GENRE) SORT(BY_FORMAT) SORT(BY_BOTH)
static int (*const SORTS[])(const void *, const void *) = { sort_BY_COLOUR, sort_BY_TEMPO, sort_BY_GENRE, sort_BY_FORMAT, sort_BY_BOTH };

/* ---- search ---- */

enum { T_WORD, T_FORMAT, T_FIELD, T_ARTIST, T_BPM, T_YEAR, T_COLOUR };
static const struct { const char *name, *key, *note; size_t at; } FIELDS[] = {
    [F_COLOUR] = { "Color", "color:", "Blue covers first, then blue in names", 0 }, [F_GENRE] = { "Genre", "genre:", "Jazz, electronic and others you have", offsetof(song, genre) },
    [F_YEAR] = { "Year", "year:", "A decade, or a year such as 1959", 0 }, [F_TEMPO] = { "Tempo", "bpm:", "Slow to fast, or beats a minute", 0 },
    [F_ARTIST] = { "Artist", "artist:", "Albums by an artist", offsetof(song, artist) }, [F_FORMAT] = { "Format", "format:", "DSD256, hi-res, CD or a type such as FLAC", 0 },
    [F_COMPOSER] = { "Composer", "composer:", "Albums with a composer's music", offsetof(song, composer) }, [F_ALBUM] = { "Album", "album:", "Only in album names", offsetof(song, album) },
    [F_TITLE] = { "Title", "title:", "Only in song titles", offsetof(song, title) } };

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
static bool range(const char *s, double slack, double *lo, double *hi)
{
    char *e;
    if (*s == '<' || *s == '>') {
        double v = strtod(s + 1, &e);
        if (e == s + 1 || *e) return false;
        *lo = *s == '<' ? -INFINITY : nextafter(v, INFINITY); *hi = *s == '<' ? nextafter(v, -INFINITY) : INFINITY;
        return true;
    }
    if (!isdigit((unsigned char)*s)) return false;
    double a = strtod(s, &e), b = a;
    if (*e == '-') { if (isdigit((unsigned char)e[1])) { const char *f = e + 1; b = strtod(f, &e); } else e++; slack = 0; }
    if (*e) return false;
    *lo = fmin(a, b) - slack; *hi = fmax(a, b) + slack;
    return true;
}
static bool colour_named(const char *w) { for (size_t i = 0; i < NEL(COLOURS); i++) if (!strcmp(COLOURS[i], w)) return true; return false; }

search search_parse(const char *query)
{
    search s = { 0 };
    char q[1100], w[100], cut[400];
    snprintf(cut, sizeof cut, "%s", query);
    plain_text(cut, q, sizeof q);
    for (const char *p = q; *p && s.n < (int)NEL(s.t);) {
        size_t n = word_at(p);
        unquote(p, n, w, sizeof w);
        p += n;
        if (!w[0]) continue;
        term *t = &s.t[s.n];
        int f = field_of(w);
        const char *v = f >= 0 ? strchr(w, ':') + 1 : w;
        memset(t, 0, sizeof *t);
        snprintf(t->word, sizeof t->word, "%s", v);
        if (f < 0) {
            const char *c = !strcmp(w, "gray") ? "grey" : w;
            if (colour_named(c)) { t->kind = T_COLOUR; strcpy(t->alt, w); strcpy(t->word, c); }
        } else if (!v[0]) continue;   /* a field that isn't finished yet ("bpm:") finds everything */
        else if (f == F_TEMPO || f == F_YEAR) { t->kind = f == F_TEMPO ? T_BPM : T_YEAR; if (!range(v, f == F_TEMPO ? 2 : 0, &t->lo, &t->hi)) continue; }   /* heard tempos are a little off */
        else if (f == F_COLOUR) {   /* half typed, only covers: "bl" is in too many words */
            t->kind = T_COLOUR;
            if (!strcmp(v, "gray")) strcpy(t->word, "grey");
            bool part = false;
            for (size_t i = 0; i < NEL(COLOURS); i++) part |= !strncmp(COLOURS[i], t->word, strlen(t->word));
            if (colour_named(t->word) || !part) strcpy(t->alt, v);
        } else { t->kind = f == F_ARTIST ? T_ARTIST : f == F_FORMAT ? T_FORMAT : T_FIELD; t->field = FIELDS[f].at; }
        s.n++;
    }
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
    for (int i = 0; i < s->n; i++) if (s->t[i].kind == T_COLOUR) { any = true; if (!is_colour(a, s->t[i].word)) return false; }
    return any;
}

bool search_fits(const search *q, const album *a, int i)
{
    const song *s = a->songs[i];
    for (int k = 0; k < q->n; k++) {
        const term *t = &q->t[k];
        bool ok = false;
        switch (t->kind) {
        case T_WORD: ok = has(s->text, t->word, q->typos); break;
        case T_FORMAT: ok = sound_fits(s->f, t->word); break;
        case T_FIELD: ok = has_raw(*(char *const *)((const char *)s + t->field), t->word, q->typos); break;
        case T_ARTIST: ok = t->word[0] == '=' ? is_name(s->artist, t->word + 1) || is_name(s->album_artist, t->word + 1) || is_name(a->artist, t->word + 1)   /* the whole name: "Air" isn't Fairport Convention */
                               : has_raw(s->artist, t->word, q->typos) || has_raw(s->album_artist, t->word, q->typos); break;
        case T_BPM: { double b = s->bpm ? s->bpm : a->bpm; ok = b && b >= t->lo && b <= t->hi; break; }
        case T_YEAR: ok = s->year && s->year >= t->lo && s->year <= t->hi; break;
        case T_COLOUR: ok = is_colour(a, t->word) || (t->alt[0] && has(s->text, t->alt, q->typos)); break;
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
    if (n) qsort(row, (size_t)n, sizeof *row, SORTS[o]);
    bool colour = false;
    for (int i = 0; i < s->n; i++) colour |= s->t[i].kind == T_COLOUR;
    if (colour) {   /* those whose cover has it come first */
        album **t = row + all->n + 1;
        int k = 0;
        for (int pass = 1; pass >= 0; pass--) for (int i = 0; i < n; i++) if (search_colour(s, row[i]) == pass) t[k++] = row[i];
        memcpy(row, t, (size_t)n * sizeof *row);
    }
    *out = row;
    return n;
}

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
    if (formats) return cmp(sound_rank(x->label), sound_rank(y->label));
    return x->count != y->count ? y->count - x->count : strcmp(x->label, y->label);
}

int search_hints(const char *q, const shelf *all, order o, hint *out, int cap)
{
    size_t at = 0, last = 0;
    int n = 0;
    char open[1100], head[400], cut[400], w[400];
    while (q[at]) { last = at; at += word_at(q + at); }
    if (at && space(q[at - 1])) last = at;
    unquote(q + last, at - last, cut, sizeof cut);
    plain_text(cut, open, sizeof open);
    snprintf(head, sizeof head, "%.*s", (int)last, q);
    int f = field_of(open);
    if (f < 0) {
        size_t l = strlen(open);
        for (size_t i = 0; i < NEL(FIELDS) && n < cap; i++) {
            char name[20];
            bare(FIELDS[i].name, name, sizeof name);
            if (l ? l < 2 || (strncmp(name, open, l) && strncmp(FIELDS[i].key, open, l)) : head[0] || i > F_FORMAT) continue;
            hint *h = &out[n++];
            *h = (hint){ .field = (int)i };
            snprintf(h->label, sizeof h->label, "%s", FIELDS[i].name); snprintf(h->note, sizeof h->note, "%s", FIELDS[i].note);
            snprintf(h->query, sizeof h->query, "%.300s%s", head, FIELDS[i].key);
        }
        if ((l >= 3 || !strcmp(open, "cd")) && !strchr(open, ':')) {   /* "flac" finds names; the formats are a click away */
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
                if (!sound_fits(a->songs[j]->f, t.v)) continue;
                sound_quality(a->songs[j]->f, b, sizeof b);
                for (int k = 0; k < 2; k++, strcpy(b, a->songs[j]->f.kind)) {
                    char x[60], y[100];
                    bare(b, x, sizeof x); bare(t.v, y, sizeof y);
                    snprintf(c, sizeof c, "%s", b); for (char *p = c; *p; p++) *p = (char)tolower((unsigned char)*p);
                    if (isfinite(sound_rank(b)) && !strncmp(x, y, strlen(y))) count(&t, &mem, i, x, b, c);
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
    return o == BY_GENRE ? !strcmp(a->genre_id, b->genre_id) : o == BY_FORMAT ? !strcmp(a->section, b->section) : (a->bpm ? (int)(a->bpm / 10) : -1) == (b->bpm ? (int)(b->bpm / 10) : -1);
}
strip strip_make(album *const *row, int n, order o)
{
    strip s = { calloc((size_t)n + 1, sizeof(double)), n, NULL, 0 };
    if (!s.at) abort();
    for (int i = 0; i < n; i++) s.at[i] = (i + 0.5) / n;
    if (o == BY_COLOUR || o == BY_BOTH) return s;
    if (!(s.from = calloc((size_t)n + 1, sizeof(int)))) abort();
    for (int i = 0; i < n; i++) if (!i || !same_shelf(o, row[i], row[i - 1])) s.from[s.nshelves++] = i;
    s.from[s.nshelves] = n;
    return s;
}
void strip_free(strip *s) { free(s->at); free(s->from); memset(s, 0, sizeof *s); }
double strip_place(const strip *s, double x) { return s->n ? clamp(x * s->n - 0.5, 0, s->n - 1) : 0; }
int strip_album(const strip *s, double x) { return (int)floor(strip_place(s, x) + 0.5); }
void strip_hues(const strip *s, album *const *row, int n, double *hue, double *clear)
{
    double (*c)[3] = calloc((size_t)n, sizeof *c), *weight = malloc((size_t)n * sizeof *weight);
    int wide = n / 24;
    if (!c || !weight) abort();
    for (int i = 0; i < n; i++) weight[i] = exp(-(double)(i * i) / (2 * wide * wide));   /* to both ends: a place without a colour takes the nearest one's */
    for (int i = 0; i < s->n; i++) if (row[i]->l.known && row[i]->l.hue >= 0) { double *p = c[(int)clamp(s->at[i] * n, 0, n - 1)]; p[0] += cos(2 * M_PI * row[i]->l.hue); p[1] += sin(2 * M_PI * row[i]->l.hue); p[2]++; }
    for (int i = 0; i < n; i++) {
        double x = 0, y = 0, z = 0;
        for (int k = 0; k < n; k++) { double w = weight[abs(i - k)]; x += w * c[k][0]; y += w * c[k][1]; z += w * c[k][2]; }
        double turn = atan2(y, x) / (2 * M_PI);
        hue[i] = z < 1e-300 ? 0 : turn < 0 ? turn + 1 : turn;
        clear[i] = z < 1e-300 ? 0 : 0.5 + 0.5 * fmin(sqrt(x * x + y * y) / z, 1);
    }
    free(c); free(weight);
}

/* ---- the cover's colour (the Mac's CoverHue.swift) ---- */

double hue_of(const uint8_t *px, int n)
{
    double weight[12] = { 0 }, hue[12] = { 0 };   /* twelve hues that start half a step early, so that red isn't split at zero */
    for (int k = 0; k < n; k++, px += 4) {
        double r = px[2] / 255.0, g = px[1] / 255.0, b = px[0] / 255.0, top = fmax(r, fmax(g, b)), span = top - fmin(r, fmin(g, b));
        if (span <= 0.12) continue;
        double h = top == r ? (g - b) / span : top == g ? 2 + (b - r) / span : 4 + (r - g) / span, v = span * span / top;   /* the vivid parts decide: a red car, not its brown seats */
        h = fmod(h / 6 + 1 + 1.0 / 24, 1);
        weight[(int)(h * 12) % 12] += v; hue[(int)(h * 12) % 12] += h * v;
    }
    int i = 0;
    for (int k = 1; k < 12; k++) if (weight[k] > weight[i]) i = k;
    return weight[i] > 0 ? fmod(hue[i] / weight[i] - 1.0 / 24 + 1, 1) : -1;
}
look look_of(const uint8_t *px, int n)
{
    double light = 0;
    int coloured = 0;
    for (int k = 0; k < n; k++) {
        const uint8_t *p = px + 4 * k;
        int hi = p[0] > p[1] ? p[0] : p[1], lo = p[0] < p[1] ? p[0] : p[1];
        if (p[2] > hi) hi = p[2];
        if (p[2] < lo) lo = p[2];
        light += (0.3 * p[2] + 0.59 * p[1] + 0.11 * p[0]) / 255;
        coloured += hi - lo > 30;
    }
    return (look){ coloured * 6 < n ? -1 : hue_of(px, n), light / n, true };   /* a white cover with a little gold text stands with the white ones */
}
void small_of(const uint8_t *px, uint8_t out[THUMB])
{
    enum { ROW = 2 * SPOTS * 4 };
    for (int i = 0; i < SPOTS * SPOTS; i++) for (int c = 0; c < 3; c++) {   /* the mean of 2 x 2 */
        const uint8_t *p = px + i / SPOTS * 2 * ROW + i % SPOTS * 8 + 2 - c;
        out[3 * i + c] = (uint8_t)((p[0] + p[4] + p[ROW] + p[ROW + 4]) / 4);
    }
}

/* ---- tempo and key (the Mac's Tempo.swift) ---- */

enum { SPAN = 1024, HOP = 256, KEY_SPAN = 8192, KEY_HOP = 4096 };
static void fft(double *re, double *im, int size)
{
    for (int i = 1, j = 0; i < size; i++) {
        int b = size >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j ^= b;
        if (i < j) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= size; len <<= 1) {
        double cr = cos(2 * M_PI / len), ci = -sin(2 * M_PI / len);
        for (int i = 0; i < size; i += len) {
            double wr = 1, wi = 0;
            for (int k = i; k < i + len / 2; k++) {
                int m = k + len / 2;
                double xr = re[m] * wr - im[m] * wi, xi = re[m] * wi + im[m] * wr, t = wr * cr - wi * ci;
                re[m] = re[k] - xr; im[m] = im[k] - xi; re[k] += xr; im[k] += xi;
                wi = wr * ci + wi * cr; wr = t;
            }
        }
    }
}
double tempo_of(const float *x, int n)
{
    int frames = (n - SPAN) / HOP;
    if (frames <= 500) return 0;
    float peak = 0;
    for (int i = 0; i < n; i++) peak = fmaxf(peak, fabsf(x[i]));
    if (peak <= 1e-4f) return 0;   /* silence */
    double *starts = calloc((size_t)frames, sizeof *starts), last[SPAN / 2] = { 0 }, re[SPAN], im[SPAN], mean = 0;
    if (!starts) return 0;
    for (int f = 0; f < frames; f += 1) {   /* how much louder each moment is than the one before, over all pitches: where notes start */
        for (int i = 0; i < SPAN; i++) re[i] = x[f * HOP + i] / peak * (0.5 - 0.5 * cos(2 * M_PI * i / SPAN)), im[i] = 0;
        fft(re, im, SPAN);
        for (int i = 0; i < SPAN / 2; i++) { double l = log1p(2 * hypot(re[i], im[i])); if (f && l > last[i]) starts[f] += l - last[i]; last[i] = l; }   /* 2: as the Mac's vDSP scales it, for the thresholds below */
        mean += starts[f] / frames;
    }
    for (int f = 0; f < frames; f++) starts[f] -= mean;
    double fps = 22050.0 / HOP, best = 0, bpm = 0, same[400];
    int most_lag = (int)(4 * fps) + 2;
    for (int lag = 0; lag <= most_lag; lag++) { double d = 0; for (int f = 0; f + lag < frames; f++) d += starts[f] * starts[f + lag]; same[lag] = d / (frames - lag); }
    free(starts);
    if (same[0] <= 45) return 0;   /* measured on the Mac: a steady tone up to 23, the softest song 98 */
    for (double b = 60; b <= 200; b += 0.5) {   /* the beat is the distance at which the starts of the notes repeat best */
        double sum = 0;
        for (int k = 1; k <= 4; k++) { double l = fps * 60 / b * k, d = l - floor(l); sum += (same[(int)l] * (1 - d) + same[(int)l + 1] * d) / 4; }
        double e = log2(b / 120) / 0.8, score = sum * exp(-0.5 * e * e);   /* of a tempo, its half and its double: the one nearest to 120 */
        if (score > best) best = score, bpm = b;
    }
    return best > 0.08 * same[0] ? bpm : 0;
}

/* Which of the twelve notes sound how much, low and high apart, compared with what each key has. Measured on the Mac: 65% right, 70% the right Camelot number. */
int key_of(const float *x, int n)
{
    /* From C on, for C major and C minor: below 52 (E3), then above. */
    static const double FITS[2][24] = {
        { 5.75, 1.04, -1.18, 0.48, -0.11, -0.87, 2.01, 1.27, -0.03, 1.34, -1.58, -3.35, 21.77, -20.63, -4.23, -22.01, 26.40, -11.02, -1.02, 25.80, -7.58, -14.43, 4.28, 1.99 },
        { 8.79, -3.94, -2.78, -1.89, -0.60, -3.77, 1.10, 1.86, -1.49, 0.39, -1.58, -0.84, 17.54, -13.01, 5.50, 15.48, -4.17, -7.30, -6.01, 17.46, -8.74, -21.64, 9.82, -4.25 } }, BIAS[] = { -1.475, 1.475 };
    const double step = 22050.0 / KEY_SPAN;
    const int low = (int)(50 / step), high = (int)(2100 / step), wide = high - low + 3, frames = (n - KEY_SPAN) / KEY_HOP;
    float peak = 0;
    for (int i = 0; i < n; i++) peak = fmaxf(peak, fabsf(x[i]));
    if (frames <= 20 || peak <= 1e-4f) return NO_KEY;
    double *m = malloc((size_t)frames * (size_t)wide * sizeof *m), *re = malloc(2 * KEY_SPAN * sizeof *re), *im = re + KEY_SPAN, top = 0, tx = 0, ty = 0, notes[2][12] = { 0 }, had[24];
    if (!m || !re) { free(m); free(re); return NO_KEY; }
    for (int f = 0; f < frames; f++) {   /* how loud each pitch from one below `low` to one above `high` is */
        for (int i = 0; i < KEY_SPAN; i++) re[i] = x[f * KEY_HOP + i] * (0.5 - 0.5 * cos(2 * M_PI * i / KEY_SPAN)), im[i] = 0;
        fft(re, im, KEY_SPAN);
        for (int i = 0; i < wide; i++) { double l = hypot(re[low - 1 + i], im[low - 1 + i]); m[f * wide + i] = l; top = fmax(top, l); }
    }
    free(re);
    double tuning = 0;
    for (int pass = 0; pass < 2; pass++) {   /* first how far from 440 Hz its A is, then the notes */
        for (int f = 0; f < frames; f++) {
            double now[2][12] = { 0 };
            for (int i = 1; i < wide - 1; i++) {
                double a = m[f * wide + i - 1], b = m[f * wide + i], c = m[f * wide + i + 1];
                if (b <= 0.004 * top || b <= a || b < c) continue;
                double pitch = 69 + 12 * log2((i + low - 1 + 0.5 * (a - c) / (a - 2 * b + c)) * step / 440), loud = sqrt(b);   /* between two bins, as MIDI counts */
                if (!pass) { tx += loud * cos(2 * M_PI * pitch); ty += loud * sin(2 * M_PI * pitch); continue; }
                double note = round(pitch - tuning), off = cos(M_PI * (pitch - tuning - note));
                now[note >= 52][((int)note % 12 + 12) % 12] += loud * off * off;
            }
            for (int b = 0; b < 2; b++) { double t = 0; for (int i = 0; i < 12; i++) t += now[b][i]; if (t > 0) for (int i = 0; i < 12; i++) notes[b][i] += now[b][i] / sqrt(t); }   /* a loud moment counts for less than it is loud */
        }
        if (!pass) tuning = atan2(ty, tx) / (2 * M_PI);
    }
    free(m);
    double sum = 0, best = -INFINITY;
    for (int b = 0; b < 2; b++) { double t = 0; for (int i = 0; i < 12; i++) t += notes[b][i]; sum += t; for (int i = 0; i < 12; i++) had[12 * b + i] = sqrt(notes[b][i] / fmax(t, 1e-9)); }
    if (sum <= 0) return NO_KEY;
    int key = NO_KEY;
    for (int k = 0; k < 24; k++) {
        double s = BIAS[k / 12];
        for (int i = 0; i < 24; i++) s += FITS[k / 12][i] * had[i / 12 * 12 + (i + k) % 12];
        if (s > best) best = s, key = k;
    }
    return key;
}
