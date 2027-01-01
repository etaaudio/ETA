/* All the pictures of an album, those in its folders and those inside its songs, as a small row of covers. The Mac's: eta-library's Art.swift and ArtFlow. SPDX-License-Identifier: MIT */
#include "app.h"
#include <shlwapi.h>

enum { MOST = 300, AROUND = 6, SIDE = 250, TALL = 260, WIDE = 640, LARGE_ = 700, HAS_NONE = -1 };
typedef struct { char *file; bool inside; wchar_t name[200]; uint64_t size; uint8_t *data; size_t n; picture *p; bool asked, failed; } pic_;   /* inside: data has it, and file is its song */
/* Two threads look for the pictures and read them, for a NAS may take long; the pane may be closed by then. The last of the three frees it. The pictures are drawn on the window's thread, so that frees them. */
typedef struct {
    volatile LONG users, closed;
    SRWLOCK l;                       /* for the rest */
    HANDLE more;
    pic_ a[MOST]; int n; bool ready;
    double at, target, from, since;  /* 2.5: between the third and the fourth */
    char **songs; int nsongs;        /* only read */
    map taken;                       /* only read: the folders with music and all above them: what is in there belongs to other albums */
    float held, x0; bool down, moved;
} flow;

static void leave(flow *f)
{
    if (InterlockedDecrement(&f->users)) return;
    for (int i = 0; i < f->n; i++) { free(f->a[i].file); free(f->a[i].data); }
    for (int i = 0; i < f->nsongs; i++) free(f->songs[i]);
    free(f->songs); map_free(&f->taken); CloseHandle(f->more); free(f);
}

/* ---- which there are ---- */

static bool is_disc(const wchar_t *dir)   /* "CD 1", "Disc 2", "DVD-1" */
{
    static const wchar_t *const D[] = { L"cd", L"disc", L"disk", L"dvd" };
    const wchar_t *n = wcsrchr(dir, L'\\');
    n = n ? n + 1 : dir;
    for (size_t i = 0; i < N(D); i++) if (!_wcsnicmp(n, D[i], wcslen(D[i]))) { const wchar_t *r = n + wcslen(D[i]); r += wcsspn(r, L" _.-"); if (*r >= L'0' && *r <= L'9') return true; }
    return false;
}
static bool is_picture(const wchar_t *name)
{
    static const wchar_t *const K[] = { L".jpg", L".jpeg", L".png", L".gif", L".bmp", L".tif", L".tiff", L".webp", L".heic" };
    for (size_t i = 0; i < N(K); i++) if (!_wcsicmp(PathFindExtensionW(name), K[i])) return true;
    return false;
}
static bool is_taken(const flow *f, const wchar_t *dir) { char u[3 * LONG_PATH]; return map_at((map *)&f->taken, utf8(dir, u, sizeof u), false); }
typedef struct { pic_ *a; int n; wchar_t (*dirs)[LONG_PATH]; int ndirs; } heap;   /* dirs: the songs' own folders, and those above "CD 1" */
static void look_in(const flow *f, heap *o, const wchar_t *dir, int deep, bool songs_here)
{
    wchar_t p[LONG_PATH], (*sub)[MAX_PATH] = NULL;
    char u[3 * LONG_PATH];
    int nsub = 0;
    WIN32_FIND_DATAW d;
    if (f->closed || swprintf(p, N(p), L"%ls\\*", dir) < 0) return;
    int from = o->n;
    HANDLE h = FindFirstFileW(p, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.cFileName[0] == L'.' || d.cFileName[0] == L'@' || (d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) continue;   /* "@eaDir" is Synology's own */
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
            if (!(nsub & 15)) { void *t = realloc(sub, ((size_t)nsub + 16) * sizeof *sub); if (!t) break; sub = t; }
            wcscpy(sub[nsub++], d.cFileName);
        } else if (is_picture(d.cFileName) && o->n < MOST && swprintf(p, N(p), L"%ls\\%ls", dir, d.cFileName) > 0) {
            pic_ *a = &o->a[o->n];
            memset(a, 0, sizeof *a);
            if (!(a->file = _strdup(utf8(p, u, sizeof u)))) break;
            lstrcpynW(a->name, d.cFileName, N(a->name));
            a->size = (uint64_t)d.nFileSizeHigh << 32 | d.nFileSizeLow;
            o->n++;
        }
    } while (FindNextFileW(h, &d));
    FindClose(h);
    bool others = false;   /* above "CD 1", but not of one album */
    for (int i = 0; i < nsub && !deep && !songs_here; i++) others |= swprintf(p, N(p), L"%ls\\%ls", dir, sub[i]) > 0 && is_taken(f, p) && !is_disc(p);
    if (others) while (o->n > from) free(o->a[--o->n].file);
    else for (int i = 0; i < nsub && deep < 2; i++) if (swprintf(p, N(p), L"%ls\\%ls", dir, sub[i]) > 0 && !is_taken(f, p)) look_in(f, o, p, deep + 1, false);
    free(sub);
}
static bool a_players(const pic_ *a) { return !wcsncmp(a->name, L"AlbumArt_{", 10) || !wcscmp(a->name, L"AlbumArtSmall.jpg"); }   /* Windows Media Player's small copies of the cover */
static const heap *ranks;   /* for by_rank, on one thread at a time */
static SRWLOCK ranking = SRWLOCK_INIT;
static int rank_of(const pic_ *a)
{
    wchar_t w[LONG_PATH];
    wide(a->file, w, N(w));
    wchar_t *cut = wcsrchr(w, L'\\');
    if (cut) *cut = 0;
    for (int i = 0; i < 5; i++) if (!_wcsicmp(a->name, COVER_FILES[i])) for (int k = 0; k < ranks->ndirs; k++) if (!_wcsicmp(w, ranks->dirs[k])) return i;
    return StrStrIW(a->name, L"cover") || StrStrIW(a->name, L"front") ? 10 : 11;
}
static int by_rank(const void *a, const void *b)
{
    wchar_t x[LONG_PATH], y[LONG_PATH];
    int d = rank_of(a) - rank_of(b);
    return d ? d : StrCmpLogicalW(wide(((const pic_ *)a)->file, x, N(x)), wide(((const pic_ *)b)->file, y, N(y)));
}
static uint8_t *read_file(const char *file, size_t *n)
{
    wchar_t w[LONG_PATH];
    FILE *f = _wfopen(wide(file, w, N(w)), L"rb");
    uint8_t *b = NULL;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    rewind(f);
    if (l > 0 && l < 64 << 20 && (b = malloc((size_t)l)) && fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); b = NULL; }
    fclose(f);
    *n = (size_t)l;
    return b;
}
static bool same_bytes(const pic_ *a, const pic_ *b)
{
    size_t n = 0, m = 0;
    uint8_t *x = a->size == b->size ? read_file(a->file, &n) : NULL, *y = x ? read_file(b->file, &m) : NULL;
    bool is = x && y && n == m && !memcmp(x, y, n);
    free(x); free(y);
    return is;
}
/* The cover first: of the songs' folders and those in them without music, such as "Scans"; from "CD 1" also of the folder it is in. None where albums share a folder: nobody knows whose they are. */
static void find_files(flow *f)
{
    heap o = { calloc(MOST, sizeof(pic_)), 0, malloc((2 * (size_t)f->nsongs + 1) * sizeof *o.dirs), 0 };
    wchar_t two[2][LONG_PATH];
    char u[3 * LONG_PATH + 4];
    if (!o.a || !o.dirs) abort();
    for (int i = 0; i < f->nsongs; i++) {
        wide(f->songs[i], two[1], LONG_PATH);
        wchar_t *cut = wcsrchr(two[1], L'\\');
        if (!cut) continue;
        *cut = 0;
        wcscpy(two[0], two[1]);
        if ((cut = wcsrchr(two[0], L'\\'))) *cut = 0;
        for (int k = cut && is_disc(two[1]) ? 0 : 1; k < 2; k++) {
            bool had = false;
            for (int j = 0; j < o.ndirs && !had; j++) had = !_wcsicmp(o.dirs[j], two[k]);
            if (had || !cover_alone(strcat(utf8(two[k], u, sizeof u - 3), "\\x"))) continue;
            wcscpy(o.dirs[o.ndirs++], two[k]);
        }
    }
    for (int i = 0; i < o.ndirs; i++) {
        bool songs = false;
        for (int j = 0; j < f->nsongs && !songs; j++) { utf8(o.dirs[i], u, sizeof u); size_t n = strlen(u); songs = !_strnicmp(f->songs[j], u, n) && f->songs[j][n] == '\\' && !strchr(f->songs[j] + n + 1, '\\'); }
        look_in(f, &o, o.dirs[i], 0, songs);
    }
    int own = 0, n = 0;
    for (int i = 0; i < o.n; i++) own += !a_players(&o.a[i]);
    for (int i = 0; i < o.n; i++) if (own && a_players(&o.a[i])) free(o.a[i].file); else o.a[n++] = o.a[i];
    AcquireSRWLockExclusive(&ranking);
    ranks = &o;
    qsort(o.a, (size_t)n, sizeof *o.a, by_rank);
    ReleaseSRWLockExclusive(&ranking);
    o.n = 0;
    for (int i = 0; i < n; i++) {   /* a copy with the same bytes shows once */
        bool had = false;
        for (int k = 0; k < o.n && !had && !f->closed; k++) had = same_bytes(&o.a[k], &o.a[i]);
        if (had) free(o.a[i].file); else o.a[o.n++] = o.a[i];
    }
    AcquireSRWLockExclusive(&f->l);
    memcpy(f->a, o.a, (size_t)o.n * sizeof *o.a);
    f->n = o.n;
    ReleaseSRWLockExclusive(&f->l);
    free(o.a); free(o.dirs);
}
typedef struct { uint8_t s[THUMB]; } small_look;
static bool look_at(const uint8_t *b, size_t n, small_look *out)
{
    uint8_t px[24 * 24 * 4];
    eta_seen e;
    if (!b || !picture_look(b, n, px)) return false;
    eta_look(px, 2, &e);
    memcpy(out->s, e.small, THUMB);
    return true;
}
static bool alike(const small_look *a, const small_look *b) { int d = 0; for (int i = 0; i < THUMB; i++) d += abs(a->s[i] - b->s[i]); return d < 5 * THUMB; }   /* the same picture, saved again: closer than any two pages of a booklet */
/* The pictures inside the songs that aren't among the files, also not in another size. */
static void find_inside(flow *f)
{
    uint64_t *seen = malloc(((size_t)f->nsongs + 1) * sizeof *seen);
    small_look *looks = malloc((MOST + 1) * sizeof *looks), l;
    int nseen = 0, nlooks = HAS_NONE;
    if (!seen || !looks) abort();
    for (int i = 0; i < f->nsongs && !f->closed && f->n < MOST; i++) {
        size_t n = 0;
        uint8_t *b = cover_inside(f->songs[i], &n);
        uint64_t sum = b ? sum_of(b, n, 0) : 0;
        bool had = !b;
        for (int k = 0; k < nseen && !had; k++) had = seen[k] == sum;
        if (!had) {
            seen[nseen++] = sum;
            if (nlooks == HAS_NONE) {   /* only this thread adds to them, so it may read them */
                nlooks = 0;
                for (int k = 0; k < f->n && !f->closed; k++) { size_t m = 0; uint8_t *file = read_file(f->a[k].file, &m); nlooks += look_at(file, m, &looks[nlooks]); free(file); }
            }
            had = !look_at(b, n, &l);
            for (int k = 0; k < nlooks && !had; k++) had = alike(&looks[k], &l);
        }
        if (had) { free(b); continue; }
        looks[nlooks++] = l;
        const char *cut = strrchr(f->songs[i], '\\');
        wchar_t w[LONG_PATH];
        pic_ a = { .file = _strdup(f->songs[i]), .inside = true, .data = b, .n = n };
        swprintf(a.name, N(a.name), L"In \u201c%.180ls\u201d", wide(cut ? cut + 1 : f->songs[i], w, N(w)));
        AcquireSRWLockExclusive(&f->l);
        f->a[f->n++] = a;
        ReleaseSRWLockExclusive(&f->l);
        SetEvent(f->more);
    }
    free(seen); free(looks);
}
static DWORD WINAPI finder(void *arg)
{
    flow *f = arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    find_files(f);
    SetEvent(f->more);
    find_inside(f);
    AcquireSRWLockExclusive(&f->l);
    f->ready = true;
    ReleaseSRWLockExclusive(&f->l);
    CoUninitialize();
    leave(f);
    return 0;
}
static DWORD WINAPI reader(void *arg)   /* those around the middle, the nearest first */
{
    flow *f = arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    while (!f->closed) {
        int k = -1, w, h;
        AcquireSRWLockExclusive(&f->l);
        for (int i = 0; i < f->n; i++) if (!f->a[i].asked && fabs(i - f->target) < AROUND && (k < 0 || fabs(i - f->target) < fabs(k - f->target))) k = i;
        if (k >= 0) f->a[k].asked = true;
        pic_ a = k >= 0 ? f->a[k] : (pic_){ 0 };
        ReleaseSRWLockExclusive(&f->l);
        if (k < 0) { WaitForSingleObject(f->more, 1000); continue; }
        uint8_t *b = a.inside ? a.data : read_file(a.file, &a.n);
        picture *p = b ? picture_read(b, a.n, LARGE_, &w, &h) : NULL;
        if (!a.inside) free(b);
        AcquireSRWLockExclusive(&f->l);
        bool late = f->closed;
        if (!late) { f->a[k].p = p; f->a[k].failed = !p; }
        ReleaseSRWLockExclusive(&f->l);
        if (late) picture_free(p);
    }
    CoUninitialize();
    leave(f);
    return 0;
}

/* ---- how they look ---- */

enum { P_FLOW = 1, P_PICTURE };
static int middle(const flow *f) { int i = (int)floor(f->target + 0.5); return i < 0 ? 0 : i >= f->n ? f->n - 1 : i; }
static void go(flow *f, double to, bool glides)
{
    double last = f->n > 0 ? f->n - 1 : 0;
    f->from = f->at; f->target = fmin(fmax(to, 0), last); f->since = now_s();
    if (!glides || still) { f->at = f->from = f->target; f->since = -9; }
    SetEvent(f->more);
}
static float flow_draw(pane *p)
{
    flow *f = p->data;
    view *v = &p->v;
    AcquireSRWLockExclusive(&f->l);
    float turn = p->scroll / 64;
    p->scroll = 0;
    if (turn != 0) go(f, turn == floorf(turn) ? floor(f->target + 0.5) + (turn > 0 ? 1 : -1) : f->target + turn, turn == floorf(turn));   /* a wheel with notches; two fingers move it freely */
    if (f->down && !v->down_id) { f->down = false; if (f->moved) go(f, floor(f->at + 0.5), true); }   /* let go */
    double t = (now_s() - f->since) / 0.35;
    f->at = t >= 1 ? f->target : f->from + (f->target - f->from) * (1 - pow(1 - t, 3));
    box all = at(0, 18, v->w, TALL);
    clip_push(v, all);
    spot_add(v, all, P_FLOW, 0, ROLE_AREA, L"");
    if (!f->n) text(v, all, f->ready ? L"No pictures" : L"Looking for pictures\u2026", 14, REGULAR, CENTRE, fg(0.6f));
    int m = middle(f);
    for (int d = AROUND; d >= 0; d--) for (int s = -1; s <= 1; s += 2) {   /* the far ones first */
        int i = m + s * d;
        if ((!d && s < 0) || i < 0 || i >= f->n || fabs(i - f->at) >= AROUND) continue;
        const pic_ *a = &f->a[i];
        float off = (float)(i - f->at), c = fminf(fmaxf(off, -1), 1), size = SIDE * (1 - 0.16f * fabsf(c)), x = v->w / 2 + SIDE * (c * 0.68f + (off - c) * 0.24f), y = all.y + all.h / 2;
        float w = 0.5f, h = 0.5f;   /* whole, as a booklet's pages are wide */
        if (a->p) picture_fit(a->p, &w, &h);
        lean l = leaning_box(x, y, size, still ? 0 : c * 62 * 3.14159265f / 180, w, h);
        lean_glow(v, leaning_box(x, y + 3, size, still ? 0 : c * 62 * 3.14159265f / 180, w * (1 + 2 * GLOW_ROOM), h * (1 + 2 * GLOW_ROOM)), false, grey(0, 0.4f));
        if (a->p) draw_lean_whole(v, a->p, l); else { lean_fill(v, l, grey(0.24f, 1)); if (a->failed) icon(v, x, y, 0xE91B, 34, grey(1, 0.7f)); }
        spot *q = spot_add(v, at(l.left, all.y, l.right - l.left, all.h), P_PICTURE, i, i == m ? ROLE_BUTTON : ROLE_AREA, i == m ? F(L"%ls, %d of %d", a->name, i + 1, f->n) : L"");
        if (i == m) lstrcpynW(q->tip, a->name, N(q->tip));
    }
    clip_pop(v);
    float y = all.y + all.h + 10;
    if (f->n) {
        text(v, at(20, y, v->w - 40, 20), f->a[m].name, 14, SEMIBOLD, CENTRE, fg(1));
        text(v, at(20, y + 22, v->w - 40, 18), F(L"%d of %d", m + 1, f->n), 13, REGULAR, CENTRE, fg(0.6f));
    }
    ReleaseSRWLockExclusive(&f->l);
    return y + 40 + 18;
}
static void flow_press(pane *p, int id, int i)
{
    flow *f = p->data;
    if (id != P_PICTURE || f->moved) return;
    AcquireSRWLockExclusive(&f->l);
    go(f, i, true);
    ReleaseSRWLockExclusive(&f->l);
}
static void flow_drag(pane *p, int id, float x)
{
    flow *f = p->data;
    (void)id;
    AcquireSRWLockExclusive(&f->l);
    if (!f->down) { f->down = true; f->moved = false; f->x0 = x; f->held = (float)f->at; }
    if (fabsf(x - f->x0) > 4) f->moved = true;
    if (f->moved) go(f, f->held - (x - f->x0) / 100, false);
    ReleaseSRWLockExclusive(&f->l);
}
static void flow_key(pane *p, WPARAM k)
{
    flow *f = p->data;
    AcquireSRWLockExclusive(&f->l);
    double t = floor(f->target + 0.5);
    if (k == VK_LEFT) go(f, t - 1, true); else if (k == VK_RIGHT) go(f, t + 1, true); else if (k == VK_HOME) go(f, 0, true); else if (k == VK_END) go(f, f->n - 1, true);
    ReleaseSRWLockExclusive(&f->l);
}

void pictures_show(const album *a, POINT beside)
{
    flow *f = calloc(1, sizeof *f);
    char d[2300];
    if (!f || !(f->songs = malloc(((size_t)a->n + 1) * sizeof *f->songs))) abort();
    f->users = 3; f->since = -9; f->more = CreateEventW(NULL, FALSE, FALSE, NULL);
    for (int i = 0; i < a->n; i++) if ((f->songs[f->nsongs] = _strdup(a->songs[i]->path))) f->nsongs++;
    for (int i = 0; lib && i < lib->neach; i++) {
        snprintf(d, sizeof d, "%s", lib->each[i]->path);
        for (char *cut; (cut = strrchr(d, '\\')) && cut > d + 2;) { *cut = 0; if (map_at(&f->taken, d, false)) break; map_at(&f->taken, d, true); }
    }
    pane p = { .owner = win, .at = beside, .name = L"All pictures of the album", .w = WIDE, .lives = true,   /* so what comes shows */ .draw = flow_draw, .press = flow_press, .drag = flow_drag, .key = flow_key, .data = f };
    LPTHREAD_START_ROUTINE both[] = { finder, reader };
    for (int i = 0; i < 2; i++) { HANDLE t = CreateThread(NULL, 0, both[i], f, 0, NULL); if (t) CloseHandle(t); else leave(f); }
    pane_run(&p);
    AcquireSRWLockExclusive(&f->l);
    f->closed = true;
    for (int i = 0; i < f->n; i++) { picture_free(f->a[i].p); f->a[i].p = NULL; }
    ReleaseSRWLockExclusive(&f->l);
    SetEvent(f->more);
    leave(f);
}
