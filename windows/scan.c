/* The library's folders, read on a thread of their own: a NAS can hang in any file. SPDX-License-Identifier: MIT
 *
 * That thread alone has the index (`keep`); the window gets a finished shelf each time (WM_APP_SHELF). What was found before shows at once; the folders are
 * looked through 15 s later, quietly. Windows gives every file's date with its name, so a look reads only files that are new or changed. */
#include "app.h"
#include <shlwapi.h>

typedef struct { char *path; double changed; } file;
typedef struct { file *f; int n, cap; char **unread; int nunread; } files;   /* unread: folders that couldn't be listed: what was known of them stays */

static double seconds_of(FILETIME t) { return (double)(((ULONGLONG)t.dwHighDateTime << 32 | t.dwLowDateTime) / 10000) / 1000; }   /* whole ms, as library.txt keeps it: else every start reads all songs again */
double changed_at(const char *path)
{
    wchar_t w[LONG_PATH];
    WIN32_FILE_ATTRIBUTE_DATA d;
    return GetFileAttributesExW(wide(path, w, N(w)), GetFileExInfoStandard, &d) ? seconds_of(d.ftLastWriteTime) : 0;
}

typedef struct { wchar_t name[MAX_PATH]; bool dir; double changed; } entry;
static int by_name(const void *a, const void *b) { return StrCmpLogicalW(((const entry *)a)->name, ((const entry *)b)->name); }

static void put_file(files *o, const char *path, double changed)
{
    if (o->n == o->cap) {
        file *f = realloc(o->f, (size_t)(o->cap ? 2 * o->cap : 256) * sizeof *f);
        if (!f) return;
        o->f = f; o->cap = o->cap ? 2 * o->cap : 256;
    }
    if ((o->f[o->n].path = _strdup(path))) o->f[o->n++].changed = changed;
}
static void files_free(files *o) { for (int i = 0; i < o->n; i++) free(o->f[i].path); for (int i = 0; i < o->nunread; i++) free(o->unread[i]); free(o->f); free(o->unread); memset(o, 0, sizeof *o); }

/* A folder's music, in Explorer's order. Hidden folders, @eaDir (a Synology's own copies) and links are left out: a link could lead round in a circle. */
static void list_folder(files *o, const wchar_t *dir, int deep, volatile LONG *stop)
{
    wchar_t p[LONG_PATH];
    char u[3 * LONG_PATH];
    entry *e = NULL;
    int n = 0, cap = 0;
    if (deep > 40 || (stop && *stop) || swprintf(p, N(p), L"%ls\\*", dir) < 0) return;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW(p, FindExInfoBasic, &d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    DWORD err = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            bool sub = d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
            if (d.cFileName[0] == '.' || !wcscmp(d.cFileName, L"@eaDir") || (d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) || (sub && (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && d.dwReserved0 != IO_REPARSE_TAG_CLOUD)) continue;
            if (!sub && !is_music(utf8(d.cFileName, u, sizeof u))) continue;
            if (n == cap) { entry *t = realloc(e, (size_t)(cap ? 2 * cap : 64) * sizeof *t); if (!t) break; e = t; cap = cap ? 2 * cap : 64; }
            wcscpy(e[n].name, d.cFileName); e[n].dir = sub; e[n++].changed = seconds_of(d.ftLastWriteTime);
        } while (FindNextFileW(h, &d));
        err = GetLastError();
        FindClose(h);
    } else err = GetLastError();
    if (err != ERROR_NO_MORE_FILES && err != ERROR_FILE_NOT_FOUND) {   /* a NAS that is off, or went off meanwhile */
        char **t = realloc(o->unread, (size_t)(o->nunread + 1) * sizeof *t);
        if (t) { o->unread = t; if ((t[o->nunread] = _strdup(utf8(dir, u, sizeof u)))) o->nunread++; }
    }
    if (n) qsort(e, (size_t)n, sizeof *e, by_name);
    for (int i = 0; i < n; i++) {
        if (swprintf(p, N(p), L"%ls\\%ls", dir, e[i].name) < 0) continue;   /* longer than anything of ours takes */
        if (e[i].dir) list_folder(o, p, deep + 1, stop); else put_file(o, utf8(p, u, sizeof u), e[i].changed);
    }
    free(e);
}

song *read_song(const char *path, double changed)
{
    wchar_t w[LONG_PATH];
    char ext[12];
    tags t;
    memset(&t, 0, sizeof t);
    ext_of(path, ext, sizeof ext);
    FILE *f = _wfopen(wide(path, w, N(w)), L"rb");
    if (f) { tags_read(f, ext, false, &t); fclose(f); }
    if (f && !t.f.kind[0] && is_mf(path)) for (int i = 0; ext[i] && i < 7; i++) t.f.kind[i] = (char)toupper((unsigned char)ext[i]);   /* AAC, WMA: only Windows can read those */
    tags_from_name(path, &t);
    song *s = song_new(path, f ? changed : -1, &t, false);   /* -1: read it again next time */
    tags_free(&t);
    return s;
}

/* ---- files for the playlist ---- */

void added_free(added *a) { for (int i = 0; i < a->n; i++) song_drop(a->s[i]); for (int i = 0; i < a->ndirs; i++) free(a->dirs[i]); free(a->s); free(a->dirs); free(a); }

typedef struct { char **p; int n; bool dropped; } paths;
static DWORD WINAPI add_thread(void *arg)
{
    paths *j = arg;
    added *a = calloc(1, sizeof *a);
    files all = { 0 };
    wchar_t w[LONG_PATH];
    if (!a || !(a->dirs = calloc((size_t)j->n + 1, sizeof(char *)))) abort();
    a->dropped = j->dropped;
    for (int i = 0; i < j->n; i++) {
        DWORD at = GetFileAttributesW(wide(j->p[i], w, N(w)));
        if (at == INVALID_FILE_ATTRIBUTES) { free(j->p[i]); continue; }
        if (at & FILE_ATTRIBUTE_DIRECTORY) { a->folders = true; list_folder(&all, w, 0, NULL); a->dirs[a->ndirs++] = j->p[i]; continue; }
        if (is_music(j->p[i])) { a->files = true; put_file(&all, j->p[i], changed_at(j->p[i])); }
        free(j->p[i]);
    }
    if (!(a->s = calloc((size_t)all.n + 1, sizeof *a->s))) abort();
    for (int i = 0; i < all.n; i++) a->s[a->n++] = read_song(all.f[i].path, all.f[i].changed);
    files_free(&all);
    free(j->p); free(j);
    if (!PostMessageW(win, WM_APP_ADDED, 0, (LPARAM)a)) added_free(a);
    return 0;
}
void add_paths(char **p, int n, bool dropped)
{
    paths *j = malloc(sizeof *j);
    if (!j) abort();
    *j = (paths){ p, n, dropped };
    HANDLE t = CreateThread(NULL, 0, add_thread, j, 0, NULL);
    if (t) CloseHandle(t);
}

static DWORD WINAPI list_thread(void *arg)
{
    added *all = arg, *a = NULL;
    ULONGLONG since = GetTickCount64();
    for (int i = 0; i < all->n; i++) {
        if (!a) { a = calloc(1, sizeof *a); if (!a || !(a->s = calloc((size_t)(all->n - i), sizeof *a->s))) abort(); a->from = i; }
        a->s[a->n++] = read_song(all->s[i]->path, changed_at(all->s[i]->path));
        if (i + 1 < all->n && GetTickCount64() - since < 400) continue;
        PostMessageW(win, WM_APP_READ, i + 1 == all->n, (LPARAM)a);
        a = NULL;
        since = GetTickCount64();
    }
    added_free(all);
    return 0;
}
void read_list(song *const *s, int n)
{
    added *a = calloc(1, sizeof *a);
    if (!a || !(a->s = calloc((size_t)n + 1, sizeof *a->s))) abort();
    for (int i = 0; i < n; i++) a->s[a->n++] = song_ref(s[i]);
    HANDLE t = CreateThread(NULL, 0, list_thread, a, 0, NULL);
    if (t) CloseHandle(t); else added_free(a);
}

/* ---- the library ---- */

typedef struct order_ { struct order_ *next; int what; char *folder; } job;   /* what: 'a'dd, 'r'emove, or LOOK_... */
static job *jobs;
static CRITICAL_SECTION mu;
static HANDLE wake;
static volatile LONG stop;   /* something else is wanted: leave off, the next look goes on */
static keep K;
static int nmissing;
static bool unsaved;

void news_free(news *n) { if (!n) return; shelf_free(n->s); for (int i = 0; i < n->nfolders; i++) free(n->folders[i]); free(n->folders); free(n); }

static void publish(void)
{
    news *n = calloc(1, sizeof *n);
    if (!n || !(n->folders = calloc((size_t)K.nfolders + 1, sizeof(char *)))) abort();
    for (int i = 0; i < K.nfolders; i++) n->folders[n->nfolders++] = _strdup(K.folders[i]);
    n->s = shelf_make(&K);
    n->nmissing = nmissing;
    if (!PostMessageW(win, WM_APP_SHELF, 0, (LPARAM)n)) news_free(n);
}
static void doing(const wchar_t *t) { wchar_t *w = _wcsdup(t); if (w && !PostMessageW(win, WM_APP_DOING, 0, (LPARAM)w)) free(w); }

static void save(void)
{
    wchar_t p[LONG_PATH], q[LONG_PATH];
    FILE *f = _wfopen(app_file(L"library.new", q), L"wb");
    if (!f) return;
    bool ok = keep_save(&K, f);
    if (!fclose(f) && ok && MoveFileExW(q, app_file(L"library.txt", p), MOVEFILE_REPLACE_EXISTING)) unsaved = false;
}

typedef struct { map found; files *f; } here;
static bool stays(const song *s, void *arg)   /* there, or in a folder that can't be listed now, or in one that isn't in the library: it may come back */
{
    here *h = arg;
    if (map_at(&h->found, s->path, false)) return true;
    for (int i = 0; i < h->f->nunread; i++) if (path_inside(s->path, h->f->unread[i])) return true;
    for (int i = 0; i < K.nfolders; i++) if (path_inside(s->path, K.folders[i])) return false;
    return true;
}

static void look_through(int what)
{
    files all = { 0 };
    wchar_t w[LONG_PATH], t[120];
    char id[2300];
    map fresh = { 0 };   /* albums with something new: their cover may be another too */
    ULONGLONG shown = GetTickCount64(), saved = shown;
    bool some = false;
    int read = 0;
    if (what) doing(L"Looking for music\u2026");
    nmissing = 0;
    for (int i = 0; i < K.nfolders && !stop; i++) { int was = all.nunread; list_folder(&all, wide(K.folders[i], w, N(w)), 0, &stop); nmissing += all.nunread > was; }
    for (int i = 0; i < all.n && !stop; i++) {
        void **v = map_at(&K.songs, all.f[i].path, false);
        if (v && ((song *)*v)->changed == all.f[i].changed && what != LOOK_EVERYTHING) continue;
        song *s = read_song(all.f[i].path, all.f[i].changed);
        keep_put(&K, s);
        album_id(s, id, sizeof id);
        *map_at(&fresh, id, true) = s->path;
        some = unsaved = true;
        read++;
        ULONGLONG now = GetTickCount64();
        if (now - shown > 1000) { swprintf(t, N(t), L"Reading music, %d songs", read); doing(t); publish(); shown = GetTickCount64(); }
        if (now - saved > 30000) { save(); saved = now; }
    }
    if (!stop) {
        here h = { { 0 }, &all };
        size_t had = K.songs.n;
        for (int i = 0; i < all.n; i++) map_at(&h.found, all.f[i].path, true);
        keep_filter(&K, stays, &h);
        map_free(&h.found);
        if (K.songs.n != had) some = unsaved = true;
    }
    if (some || nmissing) publish();

    shelf *s = shelf_make(&K);
    for (int i = 0; i < s->n && !stop; i++) {   /* the covers' colours */
        uint8_t px[24 * 24 * 4];
        const char *first = s->a[i].songs[0]->path;
        void **l = map_at(&K.looks, s->a[i].id, false);
        if (l && *l && !map_at(&fresh, s->a[i].id, false) && !(what && !((look *)*l)->known)) continue;
        if (GetFileAttributesW(wide(first, w, N(w))) == INVALID_FILE_ATTRIBUTES) continue;   /* its folder is away */
        keep_look(&K, s->a[i].id, cover_look(first, px) ? look_of(px, 24 * 24) : (look){ -1, 0, false });
        unsaved = some = true;
        if (GetTickCount64() - shown > 1500) { swprintf(t, N(t), L"Looking at covers, %d of %d", i + 1, s->n); doing(t); publish(); shown = GetTickCount64(); }
    }
    if (some) publish();
    if (unsaved) save();
    some = false;
    /* ponytail: three songs speak for an album without tempo tags; all of them if that ever sorts badly. */
    for (int i = 0; i < s->n && !stop; i++) {
        if (s->a[i].bpm) continue;
        for (int j = 0; j < s->a[i].n && j < 3 && !stop; j++) {
            const song *g = s->a[i].songs[j];
            if (g->heard || GetFileAttributesW(wide(g->path, w, N(w))) == INVALID_FILE_ATTRIBUTES) continue;
            swprintf(t, N(t), L"Listening for tempo, %d of %d", i + 1, s->n); doing(t);
            keep_put(&K, song_tempo(g, listen_tempo(g->path, g->seconds)));
            unsaved = some = true;
        }
        if (some && GetTickCount64() - shown > 5000) { publish(); shown = GetTickCount64(); some = false; }
        if (unsaved && GetTickCount64() - saved > 30000) { save(); saved = GetTickCount64(); }
    }
    if (some) publish();
    if (unsaved) save();
    shelf_free(s); files_free(&all); map_free(&fresh);
    doing(L"");
}

static DWORD WINAPI library(void *arg)
{
    (void)arg;
    wchar_t p[LONG_PATH], q[LONG_PATH];
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    FILE *f = _wfopen(app_file(L"library.txt", p), L"rb");
    if (f) {
        bool ok = keep_load(&K, f);
        fclose(f);
        if (!ok) CopyFileW(p, app_file(L"library.damaged.txt", q), FALSE);   /* what could be read of it is there; the folders have the rest */
    }
    publish();
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);   /* the music comes first, also at the disk */
    bool due = K.nfolders > 0;
    for (;;) {
        bool told = WaitForSingleObject(wake, due ? 15000 : INFINITE) == WAIT_OBJECT_0;
        int what = 0;
        EnterCriticalSection(&mu);
        job *j = jobs;
        jobs = NULL;
        InterlockedExchange(&stop, 0);
        LeaveCriticalSection(&mu);
        if (told && !j) continue;
        while (j) {
            job *n = j->next;
            if (j->what == 'a') { unsaved |= keep_add(&K, j->folder); if (what < LOOK_CHANGED) what = LOOK_CHANGED; }
            else if (j->what == 'r') { keep_remove(&K, j->folder); unsaved = true; }
            else if (j->what > what) what = j->what;
            free(j->folder); free(j);
            j = n;
        }
        if (told) { publish(); if (unsaved) save(); }   /* the player may be closed before anything is read */
        look_through(what);
        due = stop;
    }
    return 0;
}

static void post(int what, const char *folder)
{
    job *j = calloc(1, sizeof *j), **p;
    if (!j) return;
    j->what = what;
    j->folder = folder ? _strdup(folder) : NULL;
    EnterCriticalSection(&mu);
    for (p = &jobs; *p; p = &(*p)->next) {}
    *p = j;
    InterlockedExchange(&stop, 1);
    LeaveCriticalSection(&mu);
    SetEvent(wake);
}
void library_add(const char *folder) { post('a', folder); }
void library_remove(const char *folder) { post('r', folder); }
void library_look(int what) { post(what, NULL); }

void library_start(void)
{
    InitializeCriticalSection(&mu);
    wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE t = CreateThread(NULL, 0, library, NULL, 0, NULL);
    if (t) CloseHandle(t);
}
