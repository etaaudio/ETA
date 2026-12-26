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
#else   /* for the tests: Latin letters */
    static const char BASE[] = "aaaaaaaceeeeiiiidnooooo oouuuuypsaaaaaaaceeeeiiiidnooooo oouuuuypy";
    size_t o = 0;
    for (size_t i = 0; i < n && o + 2 < cap; i++) {
        uint8_t c = (uint8_t)s[i], e = (uint8_t)s[i + 1];
        if (c == 0xC3 && e >= 0x80 && e < 0xC0 && BASE[e - 0x80] != ' ') out[o++] = BASE[e - 0x80], i++;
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

static song *make(const char *path, double changed, const char *const v[6], const tags *t, bool heard)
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
    s->changed = changed; s->seconds = t->seconds; s->bpm = t->bpm; s->year = t->year; s->track = t->track; s->heard = heard; s->f = t->f; s->refs = 1;
    return s;
}
song *song_new(const char *path, double changed, const tags *t, bool heard)
{
#define S(x) ((x) ? (x) : "")
    return make(path, changed, (const char *const[]){ S(t->title), S(t->artist), S(t->album), S(t->album_artist), S(t->genre), S(t->composer) }, t, heard);
#undef S
}
song *song_tempo(const song *s, double bpm)
{
    tags t = { .year = s->year, .track = s->track, .seconds = s->seconds, .bpm = bpm, .f = s->f };
    return make(s->path, s->changed, (const char *const[]){ s->title, s->artist, s->album, s->album_artist, s->genre, s->composer }, &t, true);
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
void keep_look(keep *k, const char *id, look l) { void **v = map_at(&k->looks, id, true); if (!*v && !(*v = malloc(sizeof l))) abort(); *(look *)*v = l; }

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
        fprintf(f, "S\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%.3f\t%.3f\t%g\t%d\t%d\t%d\t%s\t%d\t%d\t%d\n", s->path, s->title, s->artist, s->album, s->album_artist, s->genre, s->composer,
                s->changed, s->seconds, s->bpm, s->year, s->track, s->heard, s->f.kind, s->f.rate, s->f.bits, s->f.channels);
    }
    for (size_t i = 0; i < k->looks.cap; i++) if (k->looks.k[i]) {   /* the album's name has a line of its own: its key has a line break */
        const look *l = k->looks.v[i];
        const char *nl = strchr(k->looks.k[i], '\n');
        fprintf(f, "L\t%.*s\t%s\t%g\t%g\t%d\n", (int)(nl - k->looks.k[i]), k->looks.k[i], nl + 1, l->hue, l->light, l->known);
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
        else if (n == 18 && *v[0] == 'S') {
            tags t = { .seconds = atof(v[9]), .bpm = atof(v[10]), .year = atoi(v[11]), .track = atoi(v[12]), .f = { .rate = atoi(v[15]), .bits = atoi(v[16]), .channels = atoi(v[17]) } };
            snprintf(t.f.kind, sizeof t.f.kind, "%s", v[14]);
            keep_put(k, make(v[1], atof(v[8]), (const char *const *)v + 2, &t, atoi(v[13]) != 0));
        } else if (n == 6 && *v[0] == 'L') {
            snprintf(id, sizeof id, "%s\n%s", v[1], v[2]);
            keep_look(k, id, (look){ atof(v[3]), atof(v[4]), atoi(v[5]) != 0 });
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
    double tagged[200], all[200], worth[200];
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

shelf *shelf_make(const keep *k)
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
            if (l && *l) a->l = *(look *)*l;
        }
        h->a[h->n - 1].n++;
    }
    for (int i = 0; i < h->n; i++) fill(&h->a[i], &h->mem);
    while (tmp) { struct block *b = tmp->next; free(tmp); tmp = b; }
    free(f);
    return h;
}
void shelf_free(shelf *s)
{
    if (!s) return;
    for (int i = 0; i < s->n; i++) for (int j = 0; j < s->a[i].n; j++) song_drop(s->a[i].songs[j]);
    while (s->mem) { struct block *b = s->mem->next; free(s->mem); s->mem = b; }
    free(s->a); free(s);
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

static int cmp(double x, double y) { return (x > y) - (x < y); }
static int by_order(order o, const album *a, const album *b)
{
    int c = 0;
    double ta = a->bpm ? a->bpm : INFINITY, tb = b->bpm ? b->bpm : INFINITY, ca = look_place(a->l), cb = look_place(b->l);
    if (o == BY_GENRE) { if (!(c = !a->genre_id[0] - !b->genre_id[0])) c = strcmp(a->genre_id, b->genre_id); }
    else if (o == BY_FORMAT) c = cmp(b->worth, a->worth);
    else if (o == BY_TEMPO) { if (!(c = cmp(ta, tb))) c = cmp(ca, cb); }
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

int search_boxes(const char *q)
{
    size_t at = 0, end = 0;
    while (q[at]) {
        char w[400], p[1100];
        size_t n = word_at(q + at);
        snprintf(w, sizeof w, "%.*s", (int)n, q + at);
        plain_text(w, p, sizeof p);
        if (field_of(p) >= 0) end = at + (space(q[at + n - 1]) ? n : (size_t)(strchr(q + at, ':') - (q + at)) + 1);   /* still being typed: only its name in a box */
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
static double strip_colour(const album *a) { return !a->l.known ? 1 : a->l.hue < 0 ? 0.9 + 0.09 * (1 - clamp(a->l.light, 0, 1)) : 0.86 * clamp(look_place(a->l), 0, 1); }

strip strip_make(album *const *row, int n, order o)
{
    strip s = { calloc((size_t)n + 1, sizeof(double)), n, NULL, 0 };
    if (!s.at) abort();
    double low = INFINITY, high = 0;
    for (int i = 0; i < n; i++) if (row[i]->bpm) { low = fmin(low, row[i]->bpm); high = fmax(high, row[i]->bpm); }
    if (!high) low = 0;
    double span = fmax(high - low, 1), first = floor(low / 10), tens = floor((low + span) / 10) - first + 2;
    for (int i = 0; i < n; i++) {
        double b = row[i]->bpm;
        if (o == BY_COLOUR) s.at[i] = strip_colour(row[i]);
        if (o == BY_TEMPO) s.at[i] = b ? 0.01 + 0.93 * (b - low) / span : 0.99;
        if (o == BY_BOTH) s.at[i] = ((b ? floor(b / 10) - first : tens - 1) + strip_colour(row[i])) / tens;
    }
    if (o != BY_GENRE && o != BY_FORMAT) return s;
    if (!(s.from = calloc((size_t)n + 1, sizeof(int)))) abort();
#define SHELF(i) (o == BY_GENRE ? row[i]->genre_id : row[i]->section)
    for (int i = 0; i < n; i++) if (!i || strcmp(SHELF(i), SHELF(i - 1))) s.from[s.nshelves++] = i;
    s.from[s.nshelves] = n;
    for (int k = 0; k < s.nshelves; k++) for (int i = s.from[k]; i < s.from[k + 1]; i++) s.at[i] = (k + (i - s.from[k] + 0.5) / (s.from[k + 1] - s.from[k])) / s.nshelves;
    return s;
}
void strip_free(strip *s) { free(s->at); free(s->from); memset(s, 0, sizeof *s); }

static double between(const strip *s, double x)
{
    if (!s->n || x <= s->at[0]) return 0;
    int a = 0, b = s->n;   /* the first one after x */
    while (a < b) { int m = (a + b) / 2; if (s->at[m] > x) b = m; else a = m + 1; }
    return a >= s->n ? s->n - 1 : a - 1 + (x - s->at[a - 1]) / (s->at[a] - s->at[a - 1]);
}
double strip_place(const strip *s, double x)
{
    if (!s->nshelves) return between(s, x);
    int k = (int)clamp(floor(x * s->nshelves), 0, s->nshelves - 1);   /* not on the next shelf before x is there */
    return fmin(clamp(between(s, x), fmax(s->from[k] - 0.49, 0), s->from[k + 1] - 0.51), s->n - 1);
}
void strip_crowd(const strip *s, int n, double *out)
{
    double *c = calloc((size_t)n, 2 * sizeof *c), *o = c + n, top = 0;
    if (!c) abort();
    for (int i = 0; i < s->n; i++) c[(int)clamp(s->at[i] * n, 0, n - 1)]++;
    for (int i = 0; i < n; i++) { out[i] = 0; for (int d = -9; d <= 9; d++) if (i + d >= 0 && i + d < n) out[i] += c[i + d] * exp(-d * d / 8.0); top = fmax(top, out[i]); }
    memcpy(o, out, (size_t)n * sizeof *o);
    qsort(o, (size_t)n, sizeof *o, by_number);
    double full = fmax(fmax(o[n * 9 / 10], top * 0.35), 1e-9);
    for (int i = 0; i < n; i++) out[i] = fmin(out[i] / full, 1);
    free(c);
}
void strip_hues(const strip *s, album *const *row, int n, double *hue, double *clear)
{
    double (*c)[3] = calloc((size_t)n, sizeof *c);
    int wide = n / 24, reach = 3 * wide;
    if (!c) abort();
    for (int i = 0; i < s->n; i++) if (row[i]->l.known && row[i]->l.hue >= 0) { double *p = c[(int)clamp(s->at[i] * n, 0, n - 1)]; p[0] += cos(2 * M_PI * row[i]->l.hue); p[1] += sin(2 * M_PI * row[i]->l.hue); p[2]++; }
    for (int i = 0; i < n; i++) {
        double x = 0, y = 0, z = 0;
        for (int d = -reach; d <= reach; d++) if (i + d >= 0 && i + d < n) { double w = exp(-(double)(d * d) / (2 * wide * wide)); x += w * c[i + d][0]; y += w * c[i + d][1]; z += w * c[i + d][2]; }
        double turn = atan2(y, x) / (2 * M_PI);
        hue[i] = z < 1e-6 ? 0 : turn < 0 ? turn + 1 : turn;
        clear[i] = z < 1e-6 ? 0 : 0.5 + 0.5 * fmin(sqrt(x * x + y * y) / z, 1);
    }
    free(c);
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

/* ---- tempo (the Mac's Tempo.swift) ---- */

enum { SPAN = 1024, HOP = 256 };
static void fft(double *re, double *im)
{
    for (int i = 1, j = 0; i < SPAN; i++) {
        int b = SPAN >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j ^= b;
        if (i < j) { double t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= SPAN; len <<= 1) {
        double cr = cos(2 * M_PI / len), ci = -sin(2 * M_PI / len);
        for (int i = 0; i < SPAN; i += len) {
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
double tempo_of(float *x, int n)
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
        fft(re, im);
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
