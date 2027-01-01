/* The library's folders, read on a thread of their own: a NAS can hang in any file. SPDX-License-Identifier: MIT
 *
 * That thread alone has the index (`keep`); the window gets a finished shelf each time (WM_APP_SHELF). What was found before shows at once; the folders are
 * looked through 15 s later, quietly. Windows gives every file's date with its name, so a look reads only files that are new or changed. */
#include "app.h"
#include <shlwapi.h>

typedef struct { char *path; double changed; } file;
typedef struct { file *f; int n, cap; char **unread; int nunread; map beside; } files;   /* unread: folders that couldn't be listed: what was known of them stays; beside: for cover_look, of each folder that was */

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
static void files_free(files *o) { for (int i = 0; i < o->n; i++) free(o->f[i].path); for (int i = 0; i < o->nunread; i++) free(o->unread[i]); free(o->f); free(o->unread); map_free(&o->beside); memset(o, 0, sizeof *o); }

typedef void (*inner)(void *arg, const wchar_t *dir, int deep);   /* for each folder in a folder */
/* A folder's music, in Explorer's order. Hidden folders, @eaDir (a Synology's own copies) and links are left out: a link could lead round in a circle. */
static void list_one(files *o, const wchar_t *dir, int deep, volatile LONG *stop, inner sub, void *arg)
{
    wchar_t p[LONG_PATH];
    char u[3 * LONG_PATH];
    entry *e = NULL;
    int n = 0, cap = 0;
    if (deep > 40 || (stop && *stop) || swprintf(p, N(p), L"%ls\\*", dir) < 0) return;
    WIN32_FIND_DATAW d;
    uint64_t beside = NO_COVER_FILES;
    HANDLE h = FindFirstFileExW(p, FindExInfoBasic, &d, FindExSearchNameMatch, NULL, FIND_FIRST_EX_LARGE_FETCH);
    DWORD err = 0;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            bool sub = d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
            for (int i = 0; i < 5; i++) if (!_wcsicmp(d.cFileName, COVER_FILES[i])) beside += (uint64_t)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime;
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
    else { void **v = map_at(&o->beside, utf8(dir, u, sizeof u), true); if (v) *v = (void *)(uintptr_t)beside; }
    if (n) qsort(e, (size_t)n, sizeof *e, by_name);
    for (int i = 0; i < n; i++) {
        if (swprintf(p, N(p), L"%ls\\%ls", dir, e[i].name) < 0) continue;   /* longer than anything of ours takes */
        if (e[i].dir) sub(arg, p, deep + 1); else put_file(o, utf8(p, u, sizeof u), e[i].changed);
    }
    free(e);
}
static void go_in(void *o, const wchar_t *dir, int deep) { list_one(o, dir, deep, NULL, go_in, o); }
static void list_folder(files *o, const wchar_t *dir) { go_in(o, dir, 0); }   /* with all in it, in order */

enum { UNREADABLE = -1 };   /* a rate: Windows was asked and doesn't know either. 0 in the library is from before it was asked */
song *read_song(const char *path, double changed)
{
    wchar_t w[LONG_PATH];
    char ext[12];
    tags t;
    memset(&t, 0, sizeof t);
    ext_of(path, ext, sizeof ext);
    FILE *f = _wfopen(wide(path, w, N(w)), L"rb");
    if (f) { eta_tags_read(f, ext, false, &t); fclose(f); }
    if (f && !t.f.kind[0] && is_mf(path)) for (int i = 0; ext[i] && i < 7; i++) t.f.kind[i] = (char)toupper((unsigned char)ext[i]);   /* AAC, WMA: only Windows can read those */
    if (f && t.f.rate <= 0 && is_mf(path) && !ask_windows(path, &t) && GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES) t.f.rate = UNREADABLE;
    eta_tags_from_name(path, &t);
    song *s = song_new(path, f ? changed : -1, &t, false);   /* -1: read it again next time */
    eta_tags_free(&t);
    return s;
}

/* ---- files to play, and folders for the library ---- */

void added_free(added *a) { for (int i = 0; i < a->n; i++) song_drop(a->s[i]); for (int i = 0; i < a->ndirs; i++) free(a->dirs[i]); free(a->s); free(a->dirs); free(a); }

typedef struct { char **p; int n; } paths;
static DWORD WINAPI add_thread(void *arg)
{
    paths *j = arg;
    added *a = calloc(1, sizeof *a);
    files all = { 0 };
    wchar_t w[LONG_PATH];
    if (!a || !(a->dirs = calloc((size_t)j->n + 1, sizeof(char *)))) abort();
    for (int i = 0; i < j->n; i++) {
        DWORD at = GetFileAttributesW(wide(j->p[i], w, N(w)));
        if (at != INVALID_FILE_ATTRIBUTES && at & FILE_ATTRIBUTE_DIRECTORY) {
            files in = { 0 };
            a->folders = true;
            list_folder(&in, w);
            if (in.n) a->dirs[a->ndirs++] = j->p[i]; else free(j->p[i]);
            files_free(&in);
            continue;
        }
        if (at != INVALID_FILE_ATTRIBUTES && is_music(j->p[i])) put_file(&all, j->p[i], changed_at(j->p[i]));
        free(j->p[i]);
    }
    if (!(a->s = calloc((size_t)all.n + 1, sizeof *a->s))) abort();
    for (int i = 0; i < all.n; i++) a->s[a->n++] = read_song(all.f[i].path, all.f[i].changed);
    files_free(&all);
    free(j->p); free(j);
    if (!PostMessageW(win, WM_APP_ADDED, 0, (LPARAM)a)) added_free(a);
    return 0;
}
void add_paths(char **p, int n)
{
    paths *j = malloc(sizeof *j);
    if (!j) abort();
    *j = (paths){ p, n };
    HANDLE t = CreateThread(NULL, 0, add_thread, j, 0, NULL);
    if (t) CloseHandle(t);
}

static DWORD WINAPI read_thread(void *arg)
{
    song *s = read_song(arg, changed_at(arg));
    free(arg);
    if (!PostMessageW(win, WM_APP_READ, 0, (LPARAM)s)) song_drop(s);
    return 0;
}
void read_later(const char *path)
{
    char *p = _strdup(path);
    HANDLE t = p ? CreateThread(NULL, 0, read_thread, p, 0, NULL) : NULL;
    if (t) CloseHandle(t); else free(p);
}

/* ---- the library ---- */

typedef struct order_ { struct order_ *next; int what; char *folder; } job;   /* what: 'a'dd, 'r'emove, another 'c'over, 'u'ndone, 'e'ditions, or LOOK_... */
static job *jobs;
static CRITICAL_SECTION mu;
static HANDLE wake;
static volatile LONG as_one;   /* all editions of an album */
static volatile LONG stop;   /* something else is wanted: leave off, the next look goes on */
static keep K;
static int said_missing;   /* how many of `gone` the window knows of */
static map again;     /* songs to read once more whatever their date says: something wrote into them. The value: NULL once that is done */
static char **gone;   /* folders that couldn't be listed in the last look */
static int ngone;
static char near_ids[2][NEAR_MOST][2300];
static int nnear[2];
static bool unsaved;
static bool anew;     /* everything is to be read again: until a look got through the files and the covers. ponytail: after another order it starts over; a mark at each song if that ever takes too long */
static HANDLE rests;   /* set while nothing is looked for: all is saved */

void news_free(news *n) { if (!n) return; shelf_free(n->s); for (int i = 0; i < n->neach; i++) song_drop(n->each[i]); free(n->each); for (int i = 0; i < n->nfolders; i++) free(n->folders[i]); for (int i = 0; i < n->nmissing; i++) free(n->missing[i]); free(n->folders); free(n->missing); free(n); }

static bool is_gone(const song *s, void *arg) { (void)arg; for (int i = 0; i < ngone; i++) if (path_inside(s->path, gone[i])) return true; return false; }
static void publish(void)
{
    news *n = calloc(1, sizeof *n);
    if (!n || !(n->folders = calloc((size_t)K.nfolders + 1, sizeof(char *)))) abort();
    for (int i = 0; i < K.nfolders; i++) n->folders[n->nfolders++] = _strdup(K.folders[i]);
    n->s = shelf_make(&K, as_one, is_gone, NULL);
    n->each = keep_folders(&K, &n->neach);
    if (ngone && !(n->missing = calloc((size_t)ngone, sizeof(char *)))) abort();
    for (int i = 0; i < ngone; i++) n->missing[n->nmissing++] = _strdup(gone[i]);
    said_missing = ngone;
    if (!PostMessageW(win, WM_APP_SHELF, 0, (LPARAM)n)) news_free(n);
}
static void doing(const wchar_t *t) { wchar_t *w = _wcsdup(t); if (w && !PostMessageW(win, WM_APP_DOING, 0, (LPARAM)w)) free(w); }

/* The same for the suggestions add-on, which reads the Mac's format. It may have the file open: then the next save does it, or the next start, as this one is older than library.txt. */
static void save_json(void)
{
    wchar_t p[LONG_PATH], q[LONG_PATH];
    FILE *f = _wfopen(app_file(L"library.json.new", q), L"wb");
    if (!f) return;
    bool ok = keep_json(&K, f);
    app_file(L"library.json", p);
    if (fclose(f) || !ok) return;
    for (int i = 0; i < 20 && !MoveFileExW(q, p, MOVEFILE_REPLACE_EXISTING); i++) Sleep(50);
}
static bool json_old(void)
{
    WIN32_FILE_ATTRIBUTE_DATA a, b;
    wchar_t w[LONG_PATH];
    return GetFileAttributesExW(app_file(L"library.txt", w), GetFileExInfoStandard, &a) && (!GetFileAttributesExW(app_file(L"library.json", w), GetFileExInfoStandard, &b) || CompareFileTime(&b.ftLastWriteTime, &a.ftLastWriteTime) < 0);
}

static void save(void)
{
    wchar_t p[LONG_PATH], q[LONG_PATH];
    FILE *f = _wfopen(app_file(L"library.new", q), L"wb");
    if (!f) return;
    bool ok = keep_save(&K, f);
    if (!fclose(f) && ok && MoveFileExW(q, app_file(L"library.txt", p), MOVEFILE_REPLACE_EXISTING)) { unsaved = false; save_json(); }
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

/* ---- many files at once ---- */

/* Most of the time goes on waiting for the network. Twice the cores, as on the Mac, where that was measured with 3,000 songs on a share. */
enum { HANDS_LEAST = 8, HANDS_MOST = 32, COVERS_AT_ONCE = 4 };   /* covers: so that a NAS keeps up */
static int hands(void) { SYSTEM_INFO si; GetSystemInfo(&si); int n = 2 * (int)si.dwNumberOfProcessors; return n < HANDS_LEAST ? HANDS_LEAST : n > HANDS_MOST ? HANDS_MOST : n; }
static int hire(HANDLE *h, int most, LPTHREAD_START_ROUTINE work, void *arg) { int n = 0; while (n < most && (h[n] = CreateThread(NULL, 0, work, arg, 0, NULL))) n++; if (!n) work(arg); return n; }
static SRWLOCK disk = SRWLOCK_INIT;   /* hard disks are read one file at a time */
static bool disk_turn(const char *path) { bool is = on_hard_disk(path); if (is) AcquireSRWLockExclusive(&disk); return is; }
static void disk_done(bool was) { if (was) ReleaseSRWLockExclusive(&disk); }

typedef struct { wchar_t *dir; int deep; } level;
typedef struct { SRWLOCK l; CONDITION_VARIABLE more; level *todo; int n, cap, busy; files all; } listing;
static void to_list(void *arg, const wchar_t *dir, int deep)
{
    listing *t = arg;
    AcquireSRWLockExclusive(&t->l);
    if (t->n == t->cap) { t->cap = t->cap ? 2 * t->cap : 64; if (!(t->todo = realloc(t->todo, (size_t)t->cap * sizeof *t->todo))) abort(); }
    t->todo[t->n].deep = deep;
    if (!(t->todo[t->n++].dir = _wcsdup(dir))) abort();
    ReleaseSRWLockExclusive(&t->l);
    WakeConditionVariable(&t->more);
}
static void files_join(files *to, files *f)
{
    if (f->n && !(to->f = realloc(to->f, (size_t)(to->cap = to->n + f->n) * sizeof *to->f))) abort();
    if (f->nunread && !(to->unread = realloc(to->unread, (size_t)(to->nunread + f->nunread) * sizeof *to->unread))) abort();
    for (int i = 0; i < f->n; i++) to->f[to->n++] = f->f[i];
    for (int i = 0; i < f->nunread; i++) to->unread[to->nunread++] = f->unread[i];
    for (size_t i = 0; i < f->beside.cap; i++) if (f->beside.k[i]) *map_at(&to->beside, f->beside.k[i], true) = f->beside.v[i];
    free(f->f); free(f->unread); map_free(&f->beside);
}
static DWORD WINAPI lister(void *arg)
{
    listing *t = arg;
    files mine = { 0 };
    char u[3 * LONG_PATH];
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);
    AcquireSRWLockExclusive(&t->l);
    for (;;) {
        while (!t->n && t->busy) SleepConditionVariableSRW(&t->more, &t->l, INFINITE, 0);   /* one that is being listed may have more in it */
        if (!t->n) break;
        level one = t->todo[--t->n];
        t->busy++;
        ReleaseSRWLockExclusive(&t->l);
        bool turn = disk_turn(utf8(one.dir, u, sizeof u));
        list_one(&mine, one.dir, one.deep, &stop, to_list, t);
        disk_done(turn);
        free(one.dir);
        AcquireSRWLockExclusive(&t->l);
        if (!--t->busy) WakeAllConditionVariable(&t->more);
    }
    files_join(&t->all, &mine);
    ReleaseSRWLockExclusive(&t->l);
    return 0;
}
static files list_all(void)   /* the library's folders, in any order */
{
    listing t = { .l = SRWLOCK_INIT, .more = CONDITION_VARIABLE_INIT };
    wchar_t w[LONG_PATH];
    HANDLE h[HANDS_MOST];
    for (int i = 0; i < K.nfolders; i++) to_list(&t, wide(K.folders[i], w, N(w)), 0);
    int n = hire(h, hands(), lister, &t);
    if (n) WaitForMultipleObjects((DWORD)n, h, TRUE, INFINITE);
    for (int i = 0; i < n; i++) CloseHandle(h[i]);
    free(t.todo);
    return t.all;
}

/* job(arg, i) for each i below n on threads of their own, and got(arg, i) on this one as each is done, so that a slow file holds up only itself. Once `stop` is set no more begin; got has those that did. i is -1 while nothing comes. */
typedef void (*part)(void *arg, int i);
typedef struct { part job; void *arg; int n; volatile LONG next, ndone, *done; HANDLE some; } crew;   /* done: which, + 1; 0: not yet */
static DWORD WINAPI hand(void *arg)
{
    crew *c = arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);   /* the music comes first, also at the disk */
    for (LONG i; !stop && (i = InterlockedIncrement(&c->next) - 1) < c->n;) {
        c->job(c->arg, i);
        InterlockedExchange(&c->done[InterlockedIncrement(&c->ndone) - 1], i + 1);
        SetEvent(c->some);
    }
    CoUninitialize();
    return 0;
}
static void many(int n, int most, part job, part got, void *arg)
{
    crew c = { .job = job, .arg = arg, .n = n, .some = CreateEventW(NULL, FALSE, FALSE, NULL) };
    HANDLE h[HANDS_MOST];
    int k = 0, hired = 0;
    if (!(c.done = calloc((size_t)n + 1, sizeof *c.done)) || !c.some) abort();
    if (n) hired = hire(h, most < n ? most : n, hand, &c);
    while (k < n && !stop) { if (c.done[k]) { got(arg, c.done[k] - 1); k++; } else if (WaitForSingleObject(c.some, 500) == WAIT_TIMEOUT) got(arg, -1); }
    if (hired) WaitForMultipleObjects((DWORD)hired, h, TRUE, INFINITE);
    for (int i = 0; i < hired; i++) CloseHandle(h[i]);
    for (; k < n && c.done[k]; k++) got(arg, c.done[k] - 1);
    CloseHandle(c.some);
    free((void *)c.done);
}

/* Songs are heard side by side, a batch at a time: as many as should take five seconds, going by the batch before. What was heard then goes into the library together. */
enum { EARS_MOST = 8, BATCH_MOST = 512, BATCH_MS = 5000 };
static struct { const song *g; int at, key; double bpm; bool done; } ear[BATCH_MOST + 3];   /* at: what the progress says; + 3: an album stays together */
static int nears, batch = EARS_MOST;
static volatile LONG next_ear;

static DWORD WINAPI listener(void *arg)
{
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);   /* the music comes first */
    wchar_t w[LONG_PATH];
    for (LONG i; !stop && (i = InterlockedIncrement(&next_ear) - 1) < nears;) {
        listen_to(ear[i].g->path, ear[i].g->seconds, &ear[i].bpm, &ear[i].key);
        ear[i].done = GetFileAttributesW(wide(ear[i].g->path, w, N(w))) != INVALID_FILE_ATTRIBUTES;   /* its folder went away meanwhile: next time */
    }
    CoUninitialize();
    return 0;
}

static void hear(const song *g, int at) { ear[nears].g = g; ear[nears].at = at; ear[nears++].done = false; }
static void hear_batch(const wchar_t *what, int of)   /* what `hear` was given */
{
    wchar_t t[120];
    SYSTEM_INFO si;
    HANDLE h[EARS_MOST];
    ULONGLONG from = GetTickCount64();
    GetSystemInfo(&si);
    int most = (int)si.dwNumberOfProcessors - 1;
    most = most < 1 ? 1 : most > EARS_MOST ? EARS_MOST : most;
    next_ear = 0;
    int n = hire(h, most < nears ? most : nears, listener, NULL);
    do { LONG i = next_ear; swprintf(t, N(t), L"%ls, %d of %d", what, ear[i < 1 ? 0 : i > nears ? nears - 1 : i - 1].at, of); doing(t); } while (n && WaitForMultipleObjects((DWORD)n, h, TRUE, 500) == WAIT_TIMEOUT);
    for (int i = 0; i < n; i++) CloseHandle(h[i]);
    for (int i = 0; i < nears; i++) if (ear[i].done) { keep_put(&K, song_heard(ear[i].g, ear[i].bpm, ear[i].key)); unsaved = true; }
    ULONGLONG took = GetTickCount64() - from;
    double fit = (double)nears * BATCH_MS / (double)(took ? took : 1);
    if (!stop) batch = fit < EARS_MOST ? EARS_MOST : fit > BATCH_MOST ? BATCH_MOST : (int)fit;
    nears = 0;
}

void library_near(int which, const char *const *ids, int n)
{
    EnterCriticalSection(&mu);
    nnear[which] = n = n < NEAR_MOST ? n : NEAR_MOST;
    for (int i = 0; i < n; i++) snprintf(near_ids[which][i], sizeof near_ids[which][i], "%s", ids[i]);
    LeaveCriticalSection(&mu);
}

static const song *unheard(const album *a, int i)   /* song i of the three that speak for an album, if its key isn't known yet */
{
    void **v = i < a->n ? map_at(&K.songs, a->songs[i]->path, false) : NULL;
    return v && ((song *)*v)->key == UNHEARD ? *v : NULL;
}
static bool quiet(void) { return !playing || paused; }
/* The keys take the longest, so they come last: first the albums on screen, and while music plays only those in the queue. */
static void listen_for_keys(const shelf *s)
{
    wchar_t w[LONG_PATH];
    char *todo = calloc((size_t)s->n + 1, 1);
    int left = 0, many, at_ = 0;
    bool some = false, said = false;
    ULONGLONG shown = GetTickCount64(), saved = shown;
    if (!todo) return;
    for (int i = 0; i < s->n; i++) if (unheard(&s->a[i], 0) || unheard(&s->a[i], 1) || unheard(&s->a[i], 2)) todo[i] = 1, left++;
    for (many = left; left && !stop;) {
        if (unsaved && GetTickCount64() - saved > 30000) { save(); saved = GetTickCount64(); }   /* not in every turn: the disk may be full */
        int i = -1, which = quiet() ? ON_SCREEN : IN_QUEUE;
        EnterCriticalSection(&mu);
        for (int k = 0; k < nnear[which] && i < 0; k++) { int f = shelf_find(s, near_ids[which][k]); if (f >= 0 && todo[f]) i = f; }
        LeaveCriticalSection(&mu);
        if (i < 0 && which == ON_SCREEN) { while (!todo[at_]) at_++; i = at_; }
        if (i < 0 && !nears) {   /* music plays, and its keys are known */
            if (some) { publish(); some = false; }
            if (said) { doing(L""); said = false; }
            Sleep(500);
            continue;
        }
        if (i >= 0) {
            todo[i] = 0; left--;
            for (int j = 0; j < 3; j++) {
                const song *g = unheard(&s->a[i], j);
                if (g && GetFileAttributesW(wide(g->path, w, N(w))) != INVALID_FILE_ATTRIBUTES) hear(g, many - left);   /* else its folder is away: next time */
            }
            if (left && nears < EARS_MOST) continue;   /* few, so that what comes on screen has its turn soon */
        }
        if (nears) { hear_batch(L"Finding musical keys", many); said = some = true; }
        if (some && GetTickCount64() - shown > 5000) { publish(); shown = GetTickCount64(); some = false; }
    }
    nears = 0;
    if (some) publish();
    if (unsaved) save();
    free(todo);
}

static uint64_t beside(files *all, const char *song)   /* for cover_look; 0: its folder wasn't read */
{
    char dir[3 * LONG_PATH];
    snprintf(dir, sizeof dir, "%s", song);
    char *cut = strrchr(dir, '\\');
    if (cut) *cut = 0;
    void **v = map_at(&all->beside, dir, false);
    uint64_t of = v ? (uint64_t)(uintptr_t)*v : 0;
    return of && of != NO_COVER_FILES && cover_alone(song) ? of + 1 : of;   /* + 1: whether albums share the folder decides which cover goes first, so a sample from before that changed is made anew, and so is one from 2.6.0 or older, which went by the other rule */
}
static void share(const shelf *parts) { map m = { 0 }; shelf_shared(parts, &m); covers_shared(m); }

/* A look through the folders. Only the library's thread has it; the others read files for it. */
typedef struct { const char *first; double date; uint64_t by; int at; bool knew, away, skipped, is, kept; eta_seen e; } face;   /* a cover to look at. at: its album */
typedef struct {
    files all;
    int *todo; song **got;   /* which of all.f are read, and what came of it */
    map fresh;               /* albums with something new: their cover may be another too */
    const shelf *s; face *faces; int nfaces;
    volatile LONG failed;    /* samples, one after the other: the disk is full, so don't read every cover for nothing */
    int read, told;          /* songs; and how many the window has */
    bool some;
    ULONGLONG shown, saved;
} look_;

static bool known_song(const file *f, const song **had, void ***once)   /* nothing to read */
{
    void **v = map_at(&K.songs, f->path, false);
    *had = v && ((song *)*v)->changed == f->changed && !anew ? *v : NULL;
    *once = map_at(&again, f->path, false);
    return *had && !song_lacks(*had) && !(*once && **once) && !(!(*had)->f.rate && is_mf((*had)->path));
}
static void read_job(void *arg, int i)
{
    look_ *l = arg;
    const file *f = &l->all.f[l->todo[i]];
    bool turn = disk_turn(f->path);
    l->got[i] = read_song(f->path, f->changed);
    disk_done(turn);
}
static void read_told(look_ *l)
{
    wchar_t t[120];
    ULONGLONG now = GetTickCount64();
    if (l->read != l->told && now - l->shown > 1000) { swprintf(t, N(t), L"Reading music, %d songs", l->told = l->read); doing(t); publish(); l->shown = GetTickCount64(); }
    if (unsaved && now - l->saved > 30000) { save(); l->saved = now; }
}
static void read_got(void *arg, int i)
{
    look_ *l = arg;
    if (i < 0) { read_told(l); return; }
    const song *had;
    void **once;
    char id[2300];
    song *s = l->got[i];
    known_song(&l->all.f[l->todo[i]], &had, &once);
    bool more = once && *once, ask = had && !had->f.rate && is_mf(had->path);
    if (more && s->changed >= 0) {
        *once = NULL;
        cover_gone(s->path, s->changed);
        if (had && (had->heard || s->bpm)) { song *h = song_heard(s, had->bpm, had->key); song_drop(s); s = h; }   /* it sounds as before */
        had = NULL;
    }
    if (had && s->changed < 0) { song_drop(s); return; }   /* it can't be read now: next time */
    if (had && ask) {   /* with its length known it is also heard anew: from its first quarter on, not from its start */
        if (s->f.rate <= 0 && (had->heard || s->bpm)) { song *h = song_heard(s, had->bpm, had->key); song_drop(s); s = h; }
        had = NULL;
    }
    if (had) { song *h = song_filled(had, s->year, s->day, s->kbps); song_drop(s); keep_put(&K, h); }   /* known, but from before there were days and original dates, or bitrates */
    else { keep_put(&K, s); album_id(s, id, sizeof id); *map_at(&l->fresh, id, true) = s->path; }
    l->some = unsaved = true;
    l->read++;
    read_told(l);
}
static void face_job(void *arg, int i)
{
    look_ *l = arg;
    face *f = &l->faces[i];
    wchar_t w[LONG_PATH];
    uint8_t px[24 * 24 * 4];
    if ((f->skipped = f->knew && l->failed > 2)) return;
    if ((f->away = GetFileAttributesW(wide(f->first, w, N(w))) == INVALID_FILE_ATTRIBUTES)) return;
    bool turn = disk_turn(f->first);
    f->is = cover_look(f->first, f->date, f->by, px);
    disk_done(turn);
    f->kept = sample_there(f->first, f->date, f->by);
    if (f->is) eta_look(px, 2, &f->e);
}
static bool face_done(look_ *l, const face *f, const wchar_t *what, int of)   /* false: it wasn't looked at */
{
    wchar_t t[120];
    if (f->skipped || f->away) return false;
    InterlockedExchange(&l->failed, f->kept ? 0 : l->failed + 1);
    if (GetTickCount64() - l->shown > 1500) { swprintf(t, N(t), L"%ls, %d of %d", what, f->at + 1, of); doing(t); if (l->some) publish(); l->shown = GetTickCount64(); }
    return true;
}
static void colour_got(void *arg, int i)
{
    look_ *l = arg;
    if (i < 0) return;
    const face *f = &l->faces[i];
    const char *id = l->s->a[f->at].id;
    if (f->skipped || f->away) return;
    if (f->is || f->kept || !map_at(&K.looks, id, false)) {   /* else its folder went away just now */
        keep_look(&K, id, f->is ? (look){ f->e.hue, f->e.light, true } : (look){ -1, 0, false }, f->is ? f->e.small : NULL);
        unsaved = l->some = true;
    }
    face_done(l, f, L"Finding cover colors", l->s->n);
}
static void sample_got(void *arg, int i) { look_ *l = arg; if (i >= 0) face_done(l, &l->faces[i], L"Looking at covers", l->s->n); }

static void look_through(int what)
{
    look_ l = { .shown = GetTickCount64(), .saved = GetTickCount64() };
    wchar_t w[LONG_PATH];
    const song *had;
    void **once;
    int n = 0;
    if (what) doing(L"Looking for music\u2026");
    l.all = list_all();
    for (int i = 0; i < ngone; i++) free(gone[i]);
    free(gone);
    gone = calloc((size_t)l.all.nunread + 1, sizeof *gone);
    for (ngone = 0; gone && ngone < l.all.nunread; ngone++) if (!(gone[ngone] = _strdup(l.all.unread[ngone]))) break;
    if (!(l.todo = malloc(((size_t)l.all.n + 1) * sizeof *l.todo)) || !(l.got = calloc((size_t)l.all.n + 1, sizeof *l.got))) abort();
    for (int i = 0; i < l.all.n; i++) if (!known_song(&l.all.f[i], &had, &once)) l.todo[n++] = i;
    many(n, hands(), read_job, read_got, &l);
    free(l.todo); free(l.got);
    if (!stop) {
        here h = { { 0 }, &l.all };
        size_t songs = K.songs.n;
        for (int i = 0; i < l.all.n; i++) map_at(&h.found, l.all.f[i].path, true);
        keep_filter(&K, stays, &h);
        map_free(&h.found);
        if (K.songs.n != songs) l.some = unsaved = true;
    }
    if (l.some || ngone || said_missing) publish();

    shelf *s = shelf_parts(&K);
    share(s);
    l.s = s;
    if (!(l.faces = calloc((size_t)s->n + 1, sizeof *l.faces))) abort();
    for (int i = 0; i < s->n && !stop; i++) {   /* the covers' colours */
        face f = { .first = s->a[i].songs[0]->path, .date = s->a[i].songs[0]->changed, .at = i };
        f.by = beside(&l.all, f.first);
        void **v = map_at(&K.looks, s->a[i].id, false);
        const sight *k = v ? *v : NULL;
        const bool as_it_was = k && !map_at(&l.fresh, s->a[i].id, false) && !(what && !k->l.known) && !(k->l.known && !k->has);
        if (as_it_was && sample_there(f.first, f.date, f.by)) continue;
        f.knew = as_it_was;
        l.faces[l.nfaces++] = f;
    }
    many(l.nfaces, COVERS_AT_ONCE, face_job, colour_got, &l);
    free(l.faces);
    if (!stop) anew = false;
    if (l.some) publish();
    if (unsaved) save();
    l.some = false;
    shelf *row = shelf_make(&K, as_one, is_gone, NULL);   /* as the window has it: albums put together may begin with another song */
    if (!(l.faces = calloc((size_t)row->n + 1, sizeof *l.faces))) abort();
    l.s = row; l.nfaces = 0;
    for (int i = 0; i < row->n && !stop; i++) {   /* their samples */
        face f = { .first = row->a[i].face, .date = row->a[i].dated, .at = i, .knew = true };
        f.by = beside(&l.all, f.first);
        if (f.date >= 0 && !sample_there(f.first, f.date, f.by)) l.faces[l.nfaces++] = f;
    }
    many(l.nfaces, COVERS_AT_ONCE, face_job, sample_got, &l);
    free(l.faces);
    shelf_free(row);
    if (!stop) samples_tidy(s);
    /* ponytail: three songs speak for an album without tempo tags; all of them if that ever sorts badly. */
    for (int i = 0; i <= s->n && !stop; i++) {
        for (int j = 0; i < s->n && !s->a[i].bpm && j < s->a[i].n && j < 3; j++) {
            const song *g = s->a[i].songs[j];
            if (!g->heard && GetFileAttributesW(wide(g->path, w, N(w))) != INVALID_FILE_ATTRIBUTES) hear(g, i + 1);
        }
        if (!nears || (i < s->n && nears < batch)) continue;
        hear_batch(L"Finding tempos", s->n);
        l.some = true;
        if (GetTickCount64() - l.shown > BATCH_MS / 2) { publish(); l.shown = GetTickCount64(); l.some = false; }
        if (unsaved && GetTickCount64() - l.saved > 30000) { save(); l.saved = GetTickCount64(); }
    }
    nears = 0;   /* stopped before they were heard */
    if (l.some) publish();
    if (unsaved) save();
    listen_for_keys(s);
    shelf_free(s); files_free(&l.all); map_free(&l.fresh);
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
    shelf *s = shelf_parts(&K);
    share(s);
    shelf_free(s);
    publish();
    if (json_old()) save_json();
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);   /* the music comes first, also at the disk */
    bool due = K.nfolders > 0;
    if (due && !K.songs.n) library_look(LOOK_CHANGED);   /* it was closed before anything was read: at once, and it says so */
    for (;;) {
        SetEvent(rests);
        bool told = WaitForSingleObject(wake, due ? 15000 : INFINITE) == WAIT_OBJECT_0;
        ResetEvent(rests);
        int what = 0;
        EnterCriticalSection(&mu);
        job *j = jobs;
        jobs = NULL;
        InterlockedExchange(&stop, 0);
        LeaveCriticalSection(&mu);
        if (told && !j) continue;
        told = j;   /* also when the order came just as the time was over */
        bool look = due || !told, removed = false;
        while (j) {
            job *n = j->next;
            look |= j->what != 'e';
            if (j->what == 'a') { unsaved |= keep_add(&K, j->folder); if (what < LOOK_CHANGED) what = LOOK_CHANGED; }
            else if (j->what == 'r') { keep_remove(&K, j->folder); unsaved = removed = true; }
            else if (j->what == 'c' || j->what == 'u') {   /* the dates needn't tell: its picture may be a file beside the songs, and a drive's clock may be coarse */
                char id[2300];
                for (size_t i = 0; i < K.songs.cap; i++) if (K.songs.k[i] && (j->what == 'c' ? in_album_folder : path_inside)(K.songs.k[i], j->folder)) { *map_at(&again, K.songs.k[i], true) = &again; album_id(K.songs.v[i], id, sizeof id); keep_unlook(&K, id); unsaved = true; }
            } else if (j->what != 'e' && j->what > what) what = j->what;
            free(j->folder); free(j);
            j = n;
        }
        if (removed) save();   /* first: Mix asks the add-on, which reads the file, once the window knows */
        if (told) { publish(); if (unsaved) save(); }   /* the player may be closed before anything is read */
        if (!look) continue;   /* no file is different */
        anew |= what == LOOK_EVERYTHING;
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
void library_cover(const char *folder) { post('c', folder); }
void library_undone(const char *folder) { post('u', folder); }
void library_look(int what) { post(what, NULL); }
void library_editions(bool one) { InterlockedExchange(&as_one, one); post('e', NULL); }

bool library_kept(void)
{
    wchar_t p[LONG_PATH];
    char l[40];
    FILE *f = _wfopen(app_file(L"library.txt", p), L"rb");
    bool is = f && fgets(l, sizeof l, f) && fgets(l, sizeof l, f) && l[0] == 'F';   /* its folders come first (keep_save) */
    if (f) fclose(f);
    return is;
}
void library_start(bool one)
{
    as_one = one;
    InitializeCriticalSection(&mu);
    wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    rests = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE t = CreateThread(NULL, 0, library, NULL, 0, NULL);
    if (t) CloseHandle(t);
}
void library_end(void) { InterlockedExchange(&stop, 1); WaitForSingleObject(rests, 3000); }   /* what was found since the last save goes in */
