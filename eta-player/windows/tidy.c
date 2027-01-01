/* Tidy Up Library: a window that lets ETA Meta look through a music folder, shows what it found, and does what the user ticks. ETA Meta is a program of its own
 * (engine.c). It is started by the Start button, by the Open of Album Art and Release Dates, and by nothing else, and ends when it's done. SPDX-License-Identifier: MIT */
#include "app.h"
#include "dates.h"
#include "engine.h"
#include "../mac/App/cd.h"      /* the disc and the icons are the Mac's own */
#include "../mac/App/art_query.h"   /* and what Album Art searches for */
#include "../mac/App/steps.h"
#include <wincodec.h>
#include <dwmapi.h>
#include <initguid.h>
#include <oleacc.h>
#include <time.h>

enum { WM_ANSWER = WM_APP + 100 };
enum { T_START = ID_TIDY, T_SWITCH, T_TICK, T_ALL, T_DO, T_SKIP, T_UNDO, T_FOLDER, T_SCROLL, T_KEY, T_KEY_WEB, T_KEY_FIELD, T_KEY_SAVE, T_KEY_REMOVE, T_KEY_BACK,
       T_ART, T_BACK, T_SHOW, T_ALBUM, T_CHOICE, T_USE, T_FILE, T_SEARCH, T_FIND, T_ARTIST, T_TITLE, T_PICK, T_NEXT, T_PREV, T_END, T_PATH,
       T_DATES, T_DSHOW, T_DROW, T_DTICK, T_DASK, T_DSEARCH, T_DSAVE, T_DLINK, T_QUICK, T_SONG, T_OTHER, T_GLASS };
enum { UNPACK, DOUBLES, MERGE, FIX, SORT, COVERS, REST, STEPS };
static const struct { const wchar_t *name, *about, *key; } STEP[STEPS] = {
    { L"Unpack", L"Takes music out of .zip files", L"tidyUnpack" }, { L"Duplicates", L"Moves extra copies to another folder", L"tidyDoubles" },
    { L"Merge", L"Joins albums split over several folders", L"tidyMerge" }, { L"Fix tags", L"Asks MusicBrainz for missing names", L"tidyFix" },
    { L"Sort", L"Puts songs in folders: Artist / Album / Song", L"tidySort" }, { L"Covers", L"Finds missing covers, and puts those inside songs beside them", L"tidyCovers" },
    { L"To Be Sorted", L"Puts wrong track numbers and lost songs right", L"tidyRest" } };
typedef struct { int number, songs, under; bool on, doubt; double bytes; wchar_t head[300], sub[600]; char *folder, *song; double changed; uint8_t *pic; size_t size; ID2D1Bitmap *bmp; unsigned target; } item;   /* under: this row says more about row `under` - 1, and has no tick. song: its cover is inside this one already; the engine knows nothing of it */
enum { MOST_SONGS = 200, MOST_TITLES = 6 };
typedef struct { int n, nothers; bool guessed; wchar_t artist[150], title[150], others[MOST_TITLES][150]; struct { wchar_t name[200], file[160]; double seconds; } song[MOST_SONGS]; } album_inside;   /* an album's songs, and what to search for. guessed: from names, as its tags don't say. others: more titles it could have */
typedef struct { char **f; int n; uint8_t *body; size_t size; bool own; double changed; picture *big, *tiny; int w, h; album_inside *inside; } answer;   /* own: from a thread of this window's */
typedef enum { IDLE, LOOKING, REVIEW, DOING, UNDOING } state;   /* UNDOING: the last move; the other pages' undo is DOING */

HWND tidy_win;
static view T;
static engine *eng;
static state is;
static int step = -1, wait_for;   /* wait_for: orders without an end yet */
static bool opened, stopping, moved_any, moved_last;   /* moved_last: the last change moved files, so an undo writes into none */
static bool quick;   /* started with Quick Scan: open goes with "quick", and dupes only glances at the songs */
static bool on[STEPS];
static bool keep_note, missed, unchecked;   /* missed: something of this list couldn't be checked; unchecked: and it ended with nothing to show, in this step */
static wchar_t archive_at[60];
static wchar_t result[STEPS][100], head[200], count[200], note[300], folder[LONG_PATH];
static item *items;
static int nitems, part, done_n, closed;              /* part: of `lists`, one after the other */
static const double MOST_PIXELS = 50e6;
#define UNFINISHED L"The last change didn't finish. Undo puts your songs back as they were."
/* The lists of a step that has several. NULL: it has none, or no more. */
static const char *list_order(int step_, int k)
{
    static const char *const SORTS[] = { "sort", "pictures", "leftovers", NULL }, *const RESTS[] = { "renumber", "strays", NULL };
    return step_ == SORT ? SORTS[k] : step_ == REST ? RESTS[k] : NULL;
}
static bool renumbers(void) { return step == REST && part == 0; }
static float scrolled;
static double turned, turning_since;

/* The page for the Discogs key. The key is only ever in its field, and on its way to ETA Meta, which keeps it. */
static enum { K_ASKING, K_NONE, K_KEPT, K_GOOD, K_REFUSED, K_UNSURE, K_FAILED } key_is;
static enum { K_LOOK, K_TRY, K_REMOVE } key_did;
static bool key_page, key_there;
static HWND key_edit;
static WNDPROC key_was;

enum { BIG = 700, TINY = 96 };   /* pictures to choose from: the one on show, and in the list */
static float all_high;   /* the list as a whole */
static void again(void) { if (tidy_win) InvalidateRect(tidy_win, NULL, FALSE); }
static bool turns(void) { return is == LOOKING || is == DOING || is == UNDOING; }
static void enter(state s)
{
    bool was = turns();
    is = s;
    if (turns() && !was) { turning_since = now_s(); SetTimer(tidy_win, 1, still ? 250 : 16, NULL); }
    if (!turns() && was) { turned = fmod(turned + (now_s() - turning_since) * 150, 360); KillTimer(tidy_win, 1); }
    again();
}

/* ---- the engine ---- */

/* The player has an ETA Meta of its own beside it, which never uses the internet. The live search is an add-on, another ETA Meta in a folder that updates of the player leave alone: if it is there and can search, it is taken instead. */
static volatile LONG use_addon;   /* look_in_engine */
static bool addon_old;            /* from another version, or it doesn't start: not again before the player starts anew */
static bool addon_runs;           /* eng is the add-on */
static bool greeted;              /* eng has said which version it is */
static bool is_file(const wchar_t *p) { DWORD a = GetFileAttributesW(p); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static wchar_t *addon_exe(wchar_t *out) { return app_file(L"Add-ons\\eta-meta.exe", out); }
static bool addon_there(void) { wchar_t p[LONG_PATH]; return !addon_old && is_file(addon_exe(p)); }
static wchar_t *own_exe(void)
{
    static wchar_t p[LONG_PATH];
    if (p[0]) return p;   /* the window's thread is always first (the menu), so look_in_engine only reads it */
    DWORD n = GetModuleFileNameW(NULL, p, LONG_PATH - 20);
    wchar_t *e = n ? wcsrchr(p, '\\') : NULL;
    if (e) wcscpy(e + 1, L"eta-meta.exe");
    return p;
}
bool tidy_there(void) { return is_file(own_exe()) || (use_addon && addon_there()); }
static volatile LONG knows_online;   /* set when the window opens: look_in_engine */
bool tidy_online(void) { return knows_online && (use_addon ? addon_there() && (!eng || addon_runs) : is_file(own_exe())); }
static volatile LONG knows_rest;     /* an older one doesn't know To Be Sorted */
static bool step_there(int i) { return i == REST ? knows_rest && tidy_online() : (i != FIX && i != COVERS) || tidy_online(); }
static answer *answer_new(char **f, int n)
{
    answer *a = calloc(1, sizeof *a);
    if (a && (a->f = calloc((size_t)n + 1, sizeof *a->f))) for (; a->n < n && (a->f[a->n] = _strdup(f[a->n])); a->n++) {}
    if (a && a->n < n) abort();
    return a;
}
static void answer_free(answer *a) { for (int i = 0; i < a->n; i++) free(a->f[i]); free(a->f); free(a->body); free(a->inside); picture_free(a->big); picture_free(a->tiny); free(a); }
static void answer_post(HWND to, answer *a) { if (!PostMessageW(to, WM_ANSWER, 0, (LPARAM)a)) answer_free(a); }
static void hears(void *with, char **f, int n, const uint8_t *body, size_t size)   /* on the engine's thread, and pictures to choose from are opened there: the engine waits meanwhile, so they never pile up */
{
    answer *a = answer_new(f, n);
    (void)with;
    if (!a) return;
    if (size && !strcmp(f[0], "option")) {
        int w = atoi(f[4]), h = atoi(f[5]);
        if (w > 0 && h > 0 && (double)w * h <= MOST_PIXELS && (a->big = picture_read(body, size, BIG, &a->w, &a->h))) a->tiny = picture_read(body, size, TINY, &a->w, &a->h);
    } else if (size && (a->body = malloc(size))) { memcpy(a->body, body, size); a->size = size; }
    answer_post(tidy_win, a);
}
#define ORDER(...) do { if (engine_send(eng, __VA_ARGS__, NULL)) wait_for++; } while (0)
static void items_free(void)
{
    for (int i = 0; i < nitems; i++) { free(items[i].folder); free(items[i].song); free(items[i].pic); if (items[i].bmp) ID2D1Bitmap_Release(items[i].bmp); }
    free(items);
    items = NULL; nitems = 0; scrolled = 0;
}
static item *item_of(int number, bool make)
{
    for (int i = nitems - 1; i >= 0; i--) if (items[i].number == number) return &items[i];
    if (!make) return NULL;
    if (nitems % 64 == 0) { item *p = realloc(items, (size_t)(nitems + 64) * sizeof *p); if (!p) return NULL; items = p; }
    items[nitems] = (item){ .number = number, .on = true };
    return &items[nitems++];
}
static volatile LONG leaving;   /* ETA Metas that ended in the middle of a change: they may still be putting files back */
static DWORD WINAPI left(void *process)
{
    WaitForSingleObject(process, INFINITE);
    CloseHandle(process);
    InterlockedDecrement(&leaving);
    library_look(LOOK_CHANGED);   /* only now the songs are where they stay */
    return 0;
}

/* The engine's `covers` are only the albums without any cover. Those with one that is only inside the songs are the player's own work, on a thread of its own, which counts as an order. */
typedef struct { char *song, *title, *artist; double changed; } copy;
typedef struct { copy *c; int n; bool save; LONG turn; HWND to; } copies;
static volatile LONG copies_turn;   /* another one: nobody waits for what an earlier thread has to say */
static volatile LONG copies_off;    /* Stop was pressed */
static DWORD WINAPI copies_thread(void *arg)
{
    copies *c = arg;
    char turn[12], n[12];
    int bad = 0;
    snprintf(turn, sizeof turn, "%ld", c->turn);
    for (int i = 0; i < c->n && !copies_off && c->turn == copies_turn; i++) {
        const copy *o = &c->c[i];
        bool ok = c->save ? cover_copy(o->song) : cover_only_inside(o->song);
        answer *a = ok ? answer_new((char *[]){ c->save ? "copied" : "copy", turn, o->song, o->title, o->artist }, 5) : NULL;
        if (a) { a->own = true; a->changed = o->changed; answer_post(c->to, a); }
        bad += !ok;
    }
    snprintf(n, sizeof n, "%d", c->save ? bad : 0);
    answer *a = answer_new((char *[]){ "copies", turn, n }, 3);
    if (a) { a->own = true; answer_post(c->to, a); }
    for (int i = 0; i < c->n; i++) { free(c->c[i].song); free(c->c[i].title); free(c->c[i].artist); }
    free(c->c); free(c);
    return 0;
}
static copies *copies_new(int most, bool save)
{
    copies *c = calloc(1, sizeof *c);
    if (!c || !(c->c = calloc((size_t)most + 1, sizeof *c->c))) abort();
    c->save = save; c->turn = copies_turn; c->to = tidy_win;
    return c;
}
static void copies_add(copies *c, const char *song, double changed, const char *title, const char *artist)
{
    copy *o = &c->c[c->n++];
    if (!(o->song = _strdup(song)) || !(o->title = _strdup(title)) || !(o->artist = _strdup(artist))) abort();
    o->changed = changed;
}
static void copies_start(copies *c)
{
    InterlockedExchange(&copies_off, 0);
    wait_for++;
    HANDLE t = CreateThread(NULL, 0, copies_thread, c, 0, NULL);
    if (t) CloseHandle(t); else copies_thread(c);
}
static void copies_find(void)   /* in the library: the folders that one album has to itself */
{
    char f[LONG_PATH * 3];
    copies *c = copies_new(lib ? lib->neach : 0, false);
    utf8(folder, f, sizeof f);
    for (int i = 0; lib && i < lib->neach; i++) {
        const song *g = lib->each[i];
        if (path_inside(g->path, f) && cover_alone(g->path)) copies_add(c, g->path, g->changed, g->album, g->album_artist[0] ? g->album_artist : g->artist);
    }
    copies_start(c);
}
static void engine_stop(void)
{
    InterlockedIncrement(&copies_turn);
    InterlockedIncrement(&copies_turn);
    engine *e = eng;
    eng = NULL;
    HANDLE p = engine_end(e), t = NULL;
    if (p && wait_for && (is == DOING || is == UNDOING)) {
        InterlockedIncrement(&leaving);
        if ((t = CreateThread(NULL, 0, left, p, 0, NULL))) { CloseHandle(t); p = NULL; } else InterlockedDecrement(&leaving);
    }
    if (p) CloseHandle(p);
    MSG m;
    while (PeekMessageW(&m, tidy_win, WM_ANSWER, WM_ANSWER, PM_REMOVE)) answer_free((answer *)m.lParam);
    wait_for = 0;
}
static void art_free(void);
static void new_cover(const char *in);
static void all_anew(void)   /* after an undo that doesn't say where it was: all of the folder is read again */
{
    char p[LONG_PATH * 3];
    cover_changed(NULL, NULL); library_undone(utf8(folder, p, sizeof p)); keys_again(); redraw();
}
static void dates_free(void);
static const wchar_t *R(const char *path);
static void finish(const wchar_t *title, const wchar_t *more)
{
    engine_stop();
    dates_free();
    art_free();
    if (key_page) key_is = K_FAILED;
    opened = stopping = false; step = -1;
    if (is == UNDOING) { moved_any = true; if (!moved_last) all_anew(); moved_last = false; }   /* however it ended: some files may be back */
    items_free();
    wcscpy(head, title); lstrcpynW(count, more, N(count));
    enter(IDLE);
    if (moved_any && !leaving) library_look(LOOK_CHANGED);   /* the library has to know where its songs are now */
    moved_any = false;
}
static bool step_online(int i) { return i == FIX || i == COVERS || i == REST; }
static void step_order(void)
{
    if (step == UNPACK) ORDER("archives"); else if (step == FIX) ORDER("tags"); else if (step == DOUBLES) ORDER("dupes"); else if (step == MERGE) ORDER("merges"); else if (step == SORT || step == REST) ORDER(list_order(step, part)); else { ORDER("covers"); ORDER("search", "musicbrainz"); copies_find(); }
}
static void next_step(bool skip)
{
    char f[LONG_PATH * 3];
    items_free();
    if (step >= 0 && list_order(step, part) && list_order(step, part + 1) && (!skip || step == REST)) part++;   /* the two of To Be Sorted have nothing to do with each other */
    else {
        if (step >= 0 && unchecked) wcscpy(result[step], L"Not everything was checked");   /* whatever its other lists said */
        unchecked = false; part = done_n = 0;
        while (++step < STEPS && !(on[step] && step_there(step))) wcscpy(result[step], L"Skipped");
    }
    if (step == STEPS) { finish(L"Finished", L"Nothing changes until you press Start"); return; }
    wcscpy(head, STEP[step].name); wcscpy(count, L"Reading the folder");
    if (!keep_note) note[0] = 0;
    keep_note = missed = false;
    archive_at[0] = 0; closed = 0;
    wait_for = 0;
    if (!opened) { if (quick) ORDER("open", utf8(folder, f, sizeof f), "quick"); else ORDER("open", utf8(folder, f, sizeof f)); }
    if (greeted || !step_online(step)) step_order();   /* else once its version is known */
    enter(LOOKING);
}
static HANDLE looking;   /* look_in_engine, while it may still read */
static void looked(void) { if (looking) { WaitForSingleObject(looking, INFINITE); CloseHandle(looking); looking = NULL; } }
static void addon_off(const wchar_t *why);
static engine *start_engine(bool own)   /* own: the player's, if it has one */
{
    wchar_t p[LONG_PATH];
    for (int i = 0; leaving && i < 20; i++) Sleep(50);
    if (leaving) { wcscpy(note, L"ETA Meta is still finishing the last change. Try again in a moment."); return NULL; }   /* two would move the same files */
    looked();
    addon_runs = use_addon && addon_there() && !(own && is_file(own_exe()));
    greeted = false;
    engine *e = engine_start(addon_runs ? addon_exe(p) : own_exe(), hears, NULL);
    if (!e && addon_runs) addon_off(L"ETA Meta didn't start");
    return e;
}
static void key_order(int did, const char *k)   /* one order, then the engine ends again */
{
    if (eng || !tidy_online()) return;
    key_did = did; key_is = K_ASKING;
    if (!(eng = start_engine(false))) key_is = K_FAILED;
    else if (did == K_LOOK) ORDER("key", "discogs"); else ORDER(did == K_TRY ? "try" : "key", "discogs", k);
    again();
}
static void key_ended(bool ok, const char *why)
{
    engine_stop();
    if (!ok && !strcmp(why, "key-refused")) key_is = K_REFUSED;
    else if (key_did == K_REMOVE) { if (ok) key_there = false; key_is = ok ? K_NONE : K_FAILED; }
    else if (!ok && !strcmp(why, "no-key")) { key_there = false; key_is = K_NONE; }
    else if (ok || !strcmp(why, "busy")) { key_there = true; key_is = !ok ? K_UNSURE : key_did == K_TRY ? K_GOOD : K_KEPT; }
    else key_is = K_FAILED;
    again();
}
static void key_save(void)
{
    wchar_t w[300] = L"";
    char k[900];
    if (eng || !key_edit) return;
    GetWindowTextW(key_edit, w, N(w));
    wchar_t *from = w + wcsspn(w, L" \t\r\n");
    for (size_t n = wcslen(from); n && wcschr(L" \t\r\n", from[n - 1]); ) from[--n] = 0;
    if (*from) { SetWindowTextW(key_edit, L""); key_order(K_TRY, utf8(from, k, sizeof k)); }
    SecureZeroMemory(w, sizeof w); SecureZeroMemory(k, sizeof k);
}
static void key_close(void)
{
    if (!key_page) return;
    if (eng) engine_stop();
    key_page = false;
    HWND e = key_edit;
    key_edit = NULL;
    if (e) { SetWindowTextW(e, L""); DestroyWindow(e); }
    if (tidy_win) SetFocus(tidy_win);
    again();
}
static LRESULT CALLBACK key_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) { key_close(); return 0; }
    if (msg == WM_KEYDOWN && wp == VK_RETURN) { key_save(); return 0; }
    if (msg == WM_KEYDOWN && wp == VK_TAB) { T.focus_id = T_KEY_FIELD; T.focus_arg = 0; SetFocus(tidy_win); return SendMessageW(tidy_win, msg, wp, lp); }
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) return 0;   /* no beep */
    return CallWindowProcW(key_was, h, msg, wp, lp);
}
static void key_open(void)
{
    if (key_page || is != IDLE || !tidy_online()) return;
    if (!(key_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | ES_PASSWORD, 0, 0, 10, 10, tidy_win, NULL, GetModuleHandleW(NULL), NULL))) return;
    key_was = (WNDPROC)SetWindowLongPtrW(key_edit, GWLP_WNDPROC, (LONG_PTR)key_proc);
    SendMessageW(key_edit, EM_SETLIMITTEXT, 250, 0);
    key_page = true; key_there = false;
    key_order(K_LOOK, NULL);
    if (key_edit) SetFocus(key_edit);
}
static void start(void);
static void start_quick(bool q)
{
    if (eng) return;
    quick = q;
    start();
}
static void start(void)
{
    if (eng) return;
    bool any = false;
    looked();
    for (int i = 0; i < STEPS; i++) { any |= on[i] && step_there(i); result[i][0] = 0; }
    note[0] = 0;
    if (!folder[0]) { wcscpy(head, L"First, choose a folder"); again(); return; }
    if (!any) { wcscpy(head, L"First, switch on a step"); again(); return; }
    if (!(eng = start_engine(false))) { wcscpy(head, L"ETA Meta didn't start"); again(); return; }
    step = -1; opened = stopping = moved_any = unchecked = false;
    next_step(false);
}
static void do_it(void)
{
    char *l = malloc((size_t)nitems * 8 + 1), n[16];
    copies *c = NULL;
    size_t k = 0;
    int ticked = 0, rows = 0;
    if (!l) return;
    for (int i = 0; i < nitems; i++) rows += !items[i].under;
    wait_for = 0;
    note[0] = 0;
    for (int i = 0; i < nitems; i++) if (items[i].on && !items[i].under && (step != COVERS || items[i].pic || items[i].song)) {
        ticked++;
        if (items[i].song) { if (!c) c = copies_new(nitems, true); copies_add(c, items[i].song, items[i].changed, "", ""); }
        else if (step == COVERS) { snprintf(n, sizeof n, "%d", items[i].number); ORDER("save", n); }
        else k += (size_t)sprintf(l + k, "%s%d", k ? "," : "", items[i].number);
    }
    if (c) copies_start(c);
    if (ticked) {
        if (step == UNPACK) ORDER("unpack", l);
        else if (step == FIX || renumbers()) ORDER("write", l);
        else if (step != COVERS) ORDER("move", step == DOUBLES ? "dupes" : step == MERGE ? "merges" : list_order(step, part), ticked == rows ? "all" : l);
        wcscpy(count, step == COVERS ? L"Saving" : step == UNPACK ? L"Unpacking" : step == FIX || renumbers() ? L"Writing" : L"Moving");
        if (wait_for) enter(DOING); else { wcscpy(note, L"The list is too long. Select fewer items."); again(); }
    }
    free(l);
}
static const wchar_t *reason(const char *r)
{
    static const struct { const char *r; const wchar_t *t; } R[] = { { "busy", L"Some songs or albums couldn't be looked up. MusicBrainz is busy, or there is no internet. Try again later." },
        { "no-folder", L"Can't find the folder." }, { "unread", L"Nothing was moved, because some of the folder can't be read." }, { "unfinished", UNFINISHED },
        { "not-same", L"Nothing was moved. A song that the quick scan took for a copy isn't the same. Start again without Quick Scan to see which." } };
    for (size_t i = 0; i < N(R); i++) if (!strcmp(R[i].r, r)) return R[i].t;
    return F(L"It didn't work (%ls).", W(r));
}
static void ended(char **f, int n)   /* an order did */
{
    bool ok = !strcmp(f[0], "done");
    const char *o = n > 1 ? f[1] : "", *why = n > 2 ? f[2] : "";
    if (key_page) { key_ended(ok, why); return; }
    if (wait_for > 0) wait_for--;
    if (!strcmp(o, "open")) opened = ok;
    if (!strcmp(o, "move") && ok) { opened = false; moved_any = moved_last = true; }
    if (!strcmp(o, "unpack") || (!strcmp(o, "write") && ok)) opened = false;
    if (!ok && strcmp(why, "not-all") && strcmp(why, "stopped") && strcmp(why, "not-open") && !(note[0] && !strcmp(why, "not-moved"))) { missed = true; lstrcpynW(note, reason(why), N(note)); }
    if (wait_for) return;
    if (is == UNDOING) { finish(ok ? L"Undone" : stopping ? L"Stopped" : L"Couldn't undo", ok ? count : stopping ? L"Some files may not be back yet. To go on, press Undo Last Move" : L""); return; }
    if (stopping) {
        const wchar_t *more = is == DOING && step != COVERS && step != UNPACK && !ok ? L"All moved files are back in their place" : is == DOING ? L"Earlier changes stay" : L"Nothing was changed in this step";
        wcscpy(result[step], L"Stopped");
        finish(L"Stopped", more);
        return;
    }
    if (is == DOING) {
        if (!ok && step != COVERS && step != UNPACK) { enter(REVIEW); return; }   /* all is back; the note says why */
        next_step(false);
        return;
    }
    if (!opened) { finish(L"It didn't work", note); return; }
    int m = 0;
    for (int i = 0; i < nitems; i++) if (step != COVERS || items[i].pic || items[i].song) items[m++] = items[i];   /* covers: those that were found */
    nitems = m;
    if (!m && closed) { swprintf(result[step], N(result[step]), L"%d can't be opened", closed); next_step(false); return; }
    if (!m) { if (missed) unchecked = true; else if (!result[step][0]) wcscpy(result[step], L"Nothing to do"); next_step(false); return; }   /* start cleared them */
    count[0] = 0;
    enter(REVIEW);
}
/* What Discogs asks of programs that use it: its name with a link where something of it shows, and this sentence. Shared by the screens. */
#define DISCOGS "https://www.discogs.com/"
static const char *discogs_page(char **f, int n)   /* the first of these fields that is an address there, else its front page */
{
    for (int i = 0; i < n; i++) if (!strncmp(f[i], DISCOGS, sizeof DISCOGS - 1) && strlen(f[i]) < 120 && f[i][strspn(f[i], "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:/.-_")] == 0) return f[i];
    return DISCOGS;
}
static void discogs_open(const char *page_) { ShellExecuteW(tidy_win, L"open", W(page_), NULL, NULL, SW_SHOWNORMAL); }   /* only what discogs_page gave */

/* ---- album art ---- */

/* The user picks an album, then one of the pictures ETA Meta has for it, or a file. The engine runs from Open to Done. Its orders end one after the other, so of those that
 * wait the first `stale` are ones nobody wants any more, and the first `other` were for another album: their pictures don't count. */
enum { FIND, ARTIST, TITLE, EDITS, MOST_ALBUMS = 100000, MOST_CHOICES = 40, MOST_SHOWN = 24, MOST_BYTES = 20 << 20 };
typedef struct { int number, pictures; enum { UNSEEN, ASKED, SEEN } seen; bool has, shared, untitled; char doubt; wchar_t artist[150], title[150]; char *folder, *song, *plain, *first; double changed, first_changed; } art_album;   /* song: one with the album's cover. shared: other albums are in its folder, and has is only a guess until its song is found. untitled: the title is its folder's name, as its tags have none. doubt: the first letter of why. pictures: without a cover, how many it has to choose from; -1: not counted yet, -2: being counted. first: the file of the likeliest one, which the grid shows faded */
typedef struct { int n, w, h; bool online; char *file; wchar_t from[80], more[160]; picture *big, *tiny; } choice;   /* n: the engine's number; file: the user's own instead */
static enum { NO_ART, GRID, ALBUM, DATES } page;
static art_album *arts, *coming;
static int narts, ncoming, cur, *row, nrow, across = 1, stale, other, seeking, grid_turn, album_turn;   /* turns: an answer to an earlier one is for nobody */
static choice choices[MOST_CHOICES];
static int nchoices, chosen, used, saving, came;   /* used: the album's cover now, saving: soon; -1: none. came: with this search */
static bool beside;   /* saved in the folder only, the songs stay as they were */
static bool loading, only_none, checked, unsorted, local_there, online, unfinished;   /* loading: the list, and until it is there nothing else is ordered. checked: for covers that may be wrong */
static struct change { int nth; char *folder; } *were;   /* what Undo takes back */
static int nwere, changes;
static float grid_at;
static struct { int *ids, *pictures, n, at, none; bool on; } tour;   /* Pick Covers: the albums' numbers; at == n: it is done */
static int counting, count_next;   /* pictures are counted for so many albums now; those before count_next are asked */
static album_inside *inside;         /* of the open album; NULL: not read yet */
static bool at_once;                 /* the open album was opened by its search icon: MusicBrainz is asked as soon as it can be */
static volatile LONG inside_turn;
static HWND edits[EDITS];
static WNDPROC edit_was;

static void arts_free(art_album **a, int *n)
{
    for (int i = 0; i < *n; i++) { free((*a)[i].folder); free((*a)[i].song); free((*a)[i].plain); free((*a)[i].first); }
    free(*a);
    *a = NULL; *n = 0;
}
static void choices_free(void)
{
    for (int i = 0; i < nchoices; i++) { picture_free(choices[i].big); picture_free(choices[i].tiny); free(choices[i].file); }
    nchoices = came = 0; chosen = used = saving = -1;
    local_there = online = at_once = false;
    album_turn++;
    free(inside);
    inside = NULL;
    InterlockedIncrement(&inside_turn);
}
static void art_free(void)
{
    if (!page && !edits[FIND] && !edits[ARTIST]) return;
    page = NO_ART;
    choices_free(); arts_free(&arts, &narts); arts_free(&coming, &ncoming);
    free(row);
    row = NULL; nrow = 0;
    while (nwere) free(were[--nwere].folder);
    changes = stale = other = seeking = counting = count_next = 0; grid_at = 0;
    free(tour.ids); free(tour.pictures); memset(&tour, 0, sizeof tour);
    unfinished = checked = only_none = loading = unsorted = false;
    grid_turn++;
    DragAcceptFiles(tidy_win, FALSE);
    SetFocus(tidy_win);
    for (int i = 0; i < EDITS; i++) { HWND e = edits[i]; edits[i] = NULL; if (e) DestroyWindow(e); }
}
static art_album *art_of(int number)
{
    if (number >= 0 && number < narts && arts[number].number == number) return &arts[number];
    for (int i = 0; i < narts; i++) if (arts[i].number == number) return &arts[i];
    return NULL;
}
static void new_cover(const char *in)   /* the library and the player show it, too */
{
    char f[LONG_PATH * 3];
    snprintf(f, sizeof f, "%s", in);
    for (char *c = f; *c; c++) if (*c == '/') *c = '\\';
    moved_last = false;
    cover_changed(f, lib ? lib->s : NULL); library_cover(f);
    if (now_song && in_album_folder(now_song->path, f)) keys_again();
    for (int i = 0; i < narts; i++) if (!strcmp(arts[i].folder, in)) arts[i].seen = UNSEEN;
    redraw();
}
static int by_need(const void *a, const void *b)   /* those that may be wrong, those without one, the rest */
{
    const art_album *x = &arts[*(const int *)a], *y = &arts[*(const int *)b];
    int c = (x->doubt ? 0 : x->has ? 2 : 1) - (y->doubt ? 0 : y->has ? 2 : 1);
    return c || (c = strcmp(x->plain, y->plain)) ? c : x->number - y->number;
}
static void rows_make(void)
{
    wchar_t w[250] = L"";
    char u[800], q[800], one[800];
    if (edits[FIND]) GetWindowTextW(edits[FIND], w, N(w));
    plain_text(utf8(w, u, sizeof u), q, sizeof q);
    nrow = 0;
    for (int i = 0; i < narts; i++) {
        bool fits = !only_none || !arts[i].has;
        strcpy(one, q);
        for (char *k = strtok(one, " "); fits && k; k = strtok(NULL, " ")) fits = strstr(arts[i].plain, k);
        if (fits) row[nrow++] = i;
    }
    qsort(row, (size_t)nrow, sizeof *row, by_need);
    unsorted = false;
}
static void art_stop(void)   /* the orders that wait */
{
    if (wait_for > stale) { engine_send(eng, "stop", NULL); stale = wait_for; }
}
static void check(void)   /* no internet; what is ordered meanwhile stops it, and back in the grid it starts anew */
{
    if (checked || unfinished || wait_for > stale) return;
    ORDER("check-art");
    count[0] = 0;
    enter(LOOKING);
}
static void to_grid(void)
{
    art_stop();
    choices_free();
    page = GRID; scrolled = grid_at; count[0] = 0;
    T.focus_id = narts ? T_ALBUM : 0; T.focus_arg = cur;
    DragAcceptFiles(tidy_win, FALSE);
    SetFocus(tidy_win);
    rows_make();
    check();
}
/* What MusicBrainz is asked for (art_query.c): from the tags without disc numbers, formats, remaster and edition notes; without tags, from the folder's name. The user can change it. */
static void query_fields(const art_album *a)
{
    char by[600], title[600];
    const char *name = strrchr(a->folder, '/');
    utf8(a->artist, by, sizeof by); utf8(a->title, title, sizeof title);
    if (!strcmp(title, name ? name + 1 : a->folder)) title[0] = 0;   /* without one in the tags the grid shows the folder's name */
    art_query(by); art_query(title);
    art_query_guess(a->folder, by, sizeof by, title, sizeof title);
    SetWindowTextW(edits[ARTIST], W(by)); SetWindowTextW(edits[TITLE], W(title));
}
/* What is in the open album's folder, on a thread: its songs in order, those of "CD 1" and the like if it has none itself, and what the names say where the tags don't. */
// ponytail: of a folder with more songs only the first 200 are read, as on the Mac
typedef struct { HWND to; LONG turn; bool shared; char artist[600], title[600], folder[LONG_PATH * 3]; } seek_inside;
typedef struct { wchar_t **p; int n; } path_list;
static int by_path(const void *a, const void *b) { return StrCmpLogicalW(*(wchar_t *const *)a, *(wchar_t *const *)b); }
static void list_in(const wchar_t *dir, bool folders, path_list *to)   /* what is added is in order */
{
    wchar_t p[LONG_PATH + 4];
    char u[MAX_PATH * 3];
    WIN32_FIND_DATAW d;
    int from = to->n;
    if (swprintf(p, N(p), L"%ls\\*", dir) < 0) return;
    HANDLE h = FindFirstFileW(p, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.cFileName[0] == '.' || d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN || !(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == folders) continue;
        if ((!folders && !is_music(utf8(d.cFileName, u, sizeof u))) || swprintf(p, LONG_PATH, L"%ls\\%ls", dir, d.cFileName) < 0) continue;
        if (to->n % 64 == 0) { wchar_t **q = realloc(to->p, (size_t)(to->n + 64) * sizeof *q); if (!q) abort(); to->p = q; }
        if (!(to->p[to->n++] = _wcsdup(p))) abort();
    } while (FindNextFileW(h, &d));
    FindClose(h);
    if (to->n > from) qsort(to->p + from, (size_t)(to->n - from), sizeof *to->p, by_path);
}
static void paths_free(path_list *l) { for (int i = 0; i < l->n; i++) free(l->p[i]); free(l->p); }
static void cut_wide(const char *s, wchar_t *out, int cap) { wchar_t w[LONG_PATH]; lstrcpynW(out, wide(s, w, N(w)), cap); }
static void CALLBACK read_inside(PTP_CALLBACK_INSTANCE pool, void *p)
{
    seek_inside *s = p;
    wchar_t w[LONG_PATH];
    char u[LONG_PATH * 3], ext[12], turn[16], *paths[MOST_SONGS], *by[MOST_SONGS];
    path_list files = { 0 }, folders = { 0 };
    album_names names;
    album_inside *in = calloc(1, sizeof *in);
    if (!in) abort();
    CallbackMayRunLong(pool);
    wide(s->folder, w, N(w));
    for (wchar_t *c = w; *c; c++) if (*c == '/') *c = '\\';
    list_in(w, false, &files);
    if (!files.n) list_in(w, true, &folders);
    for (int i = 0; i < folders.n && s->turn == inside_turn; i++) list_in(folders.p[i], false, &files);
    for (int i = 0; i < files.n && i < MOST_SONGS && s->turn == inside_turn; i++) {
        tags t = { 0 }, named = { 0 };
        FILE *f = _wfopen(files.p[i], L"rb");
        utf8(files.p[i], u, sizeof u);
        if (f) { eta_tags_read(f, ext_of(u, ext, sizeof ext), false, &t); fclose(f); }
        if (f && t.f.rate <= 0 && is_mf(u)) ask_windows(u, &t);   /* AAC and the like, as the library does */
        if (!s->shared || album_is(t.album ? t.album : "", s->title)) {
            eta_tags_from_name(u, &named);
            cut_wide(t.title && t.title[0] ? t.title : named.title ? named.title : "", in->song[in->n].name, N(in->song->name));
            lstrcpynW(in->song[in->n].file, wcsrchr(files.p[i], '\\') + 1, N(in->song->file));
            in->song[in->n].seconds = t.seconds;
            if (!(paths[in->n] = _strdup(u)) || !(by[in->n] = _strdup(t.album_artist && t.album_artist[0] ? t.album_artist : t.artist ? t.artist : ""))) abort();
            in->n++;
        }
        eta_tags_free(&t); eta_tags_free(&named);
    }
    album_named(s->folder, (const char *const *)paths, (const char *const *)by, in->n, s->artist, s->title, &names);
    cut_wide(names.artist, in->artist, N(in->artist)); cut_wide(names.title, in->title, N(in->title));
    if (names.other[0]) cut_wide(names.other, in->others[in->nothers++], N(in->others[0]));
    in->guessed = names.guessed;
    for (int i = 0; i < in->n; i++) { free(paths[i]); free(by[i]); }
    paths_free(&files); paths_free(&folders);
    snprintf(turn, sizeof turn, "%ld", s->turn);
    answer *a = answer_new((char *[]){ (char *)"inside", turn }, 2);
    if (a) { a->own = true; a->inside = in; answer_post(s->to, a); } else free(in);
    free(s);
}
static void want_inside(const art_album *a)
{
    seek_inside *s = calloc(1, sizeof *s);
    if (!s) return;
    s->to = tidy_win; s->turn = inside_turn; s->shared = a->shared;
    utf8(a->artist, s->artist, sizeof s->artist);
    if (!a->untitled) utf8(a->title, s->title, sizeof s->title);
    snprintf(s->folder, sizeof s->folder, "%s", a->folder);
    if (!TrySubmitThreadpoolCallback(read_inside, s, NULL)) free(s);
}
static const wchar_t *cleaned(const wchar_t *t) { char u[600]; utf8(t, u, sizeof u); art_query(u); return W(u); }
static void suggest(int edit, const wchar_t *t) { if (t[0] && !SendMessageW(edits[edit], EM_GETMODIFY, 0, 0)) SetWindowTextW(edits[edit], cleaned(t)); }   /* not over what the user has typed */
static void other_title(const wchar_t *t)   /* once, and not the one that is suggested */
{
    char u[600], new_[600], had[600];
    t = cleaned(t);
    plain_text(utf8(t, u, sizeof u), new_, sizeof new_);
    if (!new_[0] || inside->nothers == MOST_TITLES) return;
    for (int i = -1; i < inside->nothers; i++) { plain_text(utf8(i < 0 ? cleaned(inside->title) : inside->others[i], u, sizeof u), had, sizeof had); if (!strcmp(had, new_)) return; }
    lstrcpynW(inside->others[inside->nothers++], t, N(inside->others[0]));
}
static void inside_there(album_inside *in)
{
    const art_album *a = &arts[cur];
    char u[600], who[600], by[600];
    free(inside);
    inside = in;
    if (!a->artist[0]) suggest(ARTIST, in->artist);
    if (in->nothers) { in->nothers = 0; other_title(in->others[0]); }   /* the folder's name: cleaned, it may be the title */
    if (!a->untitled) return;
    suggest(TITLE, in->title);
    plain_text(utf8(in->artist, u, sizeof u), who, sizeof who);
    if (!who[0]) return;
    for (int i = 0; i < narts && in->nothers < MOST_TITLES; i++) if (!arts[i].untitled) { plain_text(utf8(arts[i].artist, u, sizeof u), by, sizeof by); if (!strcmp(by, who)) other_title(arts[i].title); }
    for (int i = 0; lib && i < lib->s->n && in->nothers < MOST_TITLES; i++) { plain_text(lib->s->a[i].artist, by, sizeof by); if (!strcmp(by, who)) other_title(W(lib->s->a[i].title)); }
}
static void to_album(int i)
{
    char n[16];
    if (i < 0 || i >= narts || is == DOING || loading || unfinished) return;
    if (page == GRID) grid_at = scrolled;
    art_stop();
    other = wait_for;
    choices_free();
    page = ALBUM; cur = i; scrolled = 0;
    T.focus_id = T_BACK; T.focus_arg = 0;
    query_fields(&arts[i]);
    want_inside(&arts[i]);
    DragAcceptFiles(tidy_win, TRUE);
    SetFocus(tidy_win);
    snprintf(n, sizeof n, "%d", arts[i].number);
    ORDER("options", n);
    wcscpy(count, L"Looking on this computer");
    enter(LOOKING);
}
static bool can_search(void) { return (local_there || is == IDLE) && is != DOING && !loading && !unfinished; }   /* IDLE: a cover was used before all of this computer's were there */
static void search_online(void)
{
    wchar_t w[300];
    char a[900], t[900], n[16];
    if (page != ALBUM || !can_search() || !tidy_online()) return;
    GetWindowTextW(edits[ARTIST], w, N(w)); StrTrimW(w, L" \t"); utf8(w, a, sizeof a);
    GetWindowTextW(edits[TITLE], w, N(w)); StrTrimW(w, L" \t"); utf8(w, t, sizeof t);
    if (!a[0] || !t[0]) { wcscpy(note, L"First, type an artist and an album title."); return; }   /* without one the engine would send its own, and the user wouldn't see it */
    art_stop();
    came = 0; online = true; note[0] = 0;
    snprintf(n, sizeof n, "%d", arts[cur].number);
    ORDER("options-online", n, a, t);
    wcscpy(count, L"Searching online");
    enter(LOOKING);
}
static void search_at_once(void)   /* with its artist and title, which come from its names where the tags don't have them */
{
    if (!at_once || page != ALBUM || !can_search() || (!inside && (!arts[cur].artist[0] || arts[cur].untitled))) return;
    at_once = false;
    search_online();
}
static void use_cover(void)
{
    char n[16], k[16];
    if (page != ALBUM || is == DOING || loading || unfinished || chosen < 0 || chosen >= nchoices || chosen == used) return;
    choice *c = &choices[chosen];
    art_stop();
    online = beside = false; saving = chosen; note[0] = 0;
    snprintf(n, sizeof n, "%d", arts[cur].number); snprintf(k, sizeof k, "%d", c->n);
    if (c->file) ORDER("use-file", n, c->file); else ORDER("use", n, k);
    wcscpy(count, L"Saving the cover");
    enter(DOING);
}
static void undo_cover(void)
{
    char f[LONG_PATH * 3];
    if (is == DOING || loading || (!changes && !unfinished)) return;
    art_stop();
    note[0] = 0; loading = true;
    ORDER("undo", utf8(folder, f, sizeof f));
    wcscpy(count, L"Putting the old cover back");
    enter(DOING);
}
static choice *choice_new(bool own)
{
    for (int i = 0; own && i < nchoices; i++) if (choices[i].file && i != used) {   /* another file takes the last one's place */
        picture_free(choices[i].big); picture_free(choices[i].tiny); free(choices[i].file);
        choices[i] = (choice){ 0 };
        return &choices[i];
    }
    if (nchoices == MOST_CHOICES) return NULL;
    choices[nchoices] = (choice){ 0 };
    return &choices[nchoices++];
}

/* A file the user chose or dropped, on a thread: it may be on a NAS. */
typedef struct { HWND to; int turn; wchar_t path[LONG_PATH]; } own_file;
static DWORD WINAPI read_own(void *p)
{
    own_file *o = p;
    char turn[16], u[LONG_PATH * 3];
    const char *why = "no-picture";
    LARGE_INTEGER size = { 0 };
    DWORD got = 0;
    HANDLE h = CreateFileW(o->path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    uint8_t *b = NULL;
    snprintf(turn, sizeof turn, "%d", o->turn);
    if (h == INVALID_HANDLE_VALUE || !GetFileSizeEx(h, &size)) why = "unreadable"; else if (size.QuadPart > MOST_BYTES) why = "too-large";
    else if (size.QuadPart > 8 && (b = malloc((size_t)size.QuadPart)) && !ReadFile(h, b, (DWORD)size.QuadPart, &got, NULL)) why = "unreadable";
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    answer *a = answer_new((char *[]){ (char *)"own", turn, utf8(o->path, u, sizeof u), (char *)why }, 4);
    if (a) a->own = true;
    if (a && got == size.QuadPart && got && (!memcmp(b, "\xff\xd8\xff", 3) || !memcmp(b, "\x89PNG", 4))) {
        a->big = picture_read(b, got, BIG, &a->w, &a->h);
        if (a->big) a->tiny = picture_read(b, got, TINY, &a->w, &a->h);
        if ((double)a->w * a->h > MOST_PIXELS) { free(a->f[3]); a->f[3] = _strdup("too-large"); }
    }
    if (a) answer_post(o->to, a);
    free(b); free(o);
    return 0;
}
static void own_picture(const wchar_t *path)
{
    own_file *o = page == ALBUM && is != DOING && !loading ? calloc(1, sizeof *o) : NULL;
    if (!o) return;
    o->to = tidy_win; o->turn = ++album_turn;   /* the last file counts, not the one that is read last */
    lstrcpynW(o->path, path, N(o->path));
    HANDLE t = CreateThread(NULL, 0, read_own, o, 0, NULL);
    if (t) CloseHandle(t); else free(o);
}

/* The engine knows an album by its folder, and draw.c a cover by a song: this finds one, and only for what is on screen. */
typedef struct { HWND to; int turn, number; bool shared; char title[600]; wchar_t in[LONG_PATH]; } seek_song;
static bool of_album(const char *path, const char *title)
{
    wchar_t w[LONG_PATH];
    char ext[12];
    tags t;
    FILE *f = _wfopen(wide(path, w, N(w)), L"rb");
    if (!f) return false;
    eta_tags_read(f, ext_of(path, ext, sizeof ext), false, &t);
    fclose(f);
    bool is_ = t.album && !_strnicmp(t.album, title, strlen(title));   /* the engine leaves "(Disc 1)" off */
    eta_tags_free(&t);
    return is_;
}
static bool song_in(const wchar_t *dir, const seek_song *s, char *out, size_t cap, int down)
{
    wchar_t p[LONG_PATH + 4], first[MAX_PATH] = L"", in[MAX_PATH] = L"";
    char u[LONG_PATH * 3];
    WIN32_FIND_DATAW d;
    bool sure = false;
    int tried = 0;
    swprintf(p, N(p), L"%ls\\*", dir);
    HANDLE h = FindFirstFileW(p, &d);
    if (h == INVALID_HANDLE_VALUE) return false;
    do {
        bool sub = d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY;
        wchar_t *best = sub ? in : first;
        if (d.cFileName[0] == '.' || (!sub && !is_music(utf8(d.cFileName, u, sizeof u)))) continue;
        if (sub || !s->shared ? best[0] && StrCmpLogicalW(d.cFileName, best) >= 0 : sure || ++tried > 300) continue;
        swprintf(p, N(p), L"%ls\\%ls", dir, d.cFileName);
        if (!sub && s->shared) sure = of_album(utf8(p, u, sizeof u), s->title);
        if (sub || !s->shared || sure) wcscpy(best, d.cFileName);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    swprintf(p, N(p), L"%ls\\%ls", dir, first[0] ? first : in);
    if (first[0]) { utf8(p, out, cap); return true; }
    return in[0] && down && song_in(p, s, out, cap, down - 1);
}
static void CALLBACK find_song(PTP_CALLBACK_INSTANCE i, void *p)
{
    seek_song *s = p;
    char turn[16], n[16], path[LONG_PATH * 3] = "";
    (void)i;
    song_in(s->in, s, path, sizeof path, 1);
    snprintf(turn, sizeof turn, "%d", s->turn); snprintf(n, sizeof n, "%d", s->number);
    answer *a = answer_new((char *[]){ (char *)"song", turn, n, path }, 4);
    if (a) { a->own = true; a->changed = path[0] ? changed_at(path) : 0; answer_post(s->to, a); }
    free(s);
}
static void want_song(art_album *a)
{
    seek_song *s = seeking < 4 ? calloc(1, sizeof *s) : NULL;   /* the answer draws the window again, and that asks for the next */
    if (!s) return;
    s->to = tidy_win; s->turn = grid_turn; s->number = a->number; s->shared = a->shared;
    utf8(a->title, s->title, sizeof s->title);
    wide(a->folder, s->in, N(s->in));
    for (wchar_t *c = s->in; *c; c++) if (*c == '/') *c = '\\';
    if (TrySubmitThreadpoolCallback(find_song, s, NULL)) { seeking++; a->seen = ASKED; } else free(s);
}

/* How many pictures an album without a cover has to choose from, on a thread, three albums at a time: from a NAS each folder takes a while. Only names are read: the pictures beside
 * its songs, in its folders without music ("Scans") and in "CD 1"; Windows Media Player's copies only if there are no others. */
// ponytail: the same picture twice counts twice here; the album's page shows what the engine has, and its count then
typedef struct { HWND to; int turn, number; wchar_t in[LONG_PATH]; } seek_pictures;
static bool is_picture(const wchar_t *n) { const wchar_t *e = wcsrchr(n, '.'); return e && (!_wcsicmp(e, L".jpg") || !_wcsicmp(e, L".jpeg") || !_wcsicmp(e, L".png")); }
static bool disc_name(const wchar_t *n)   /* "CD 1", "Disc_2" */
{
    size_t k = !_wcsnicmp(n, L"disc", 4) || !_wcsnicmp(n, L"disk", 4) ? 4 : !_wcsnicmp(n, L"dvd", 3) ? 3 : !_wcsnicmp(n, L"cd", 2) ? 2 : 0;
    if (!k) return false;
    while (n[k] && wcschr(L" _.-", n[k])) k++;
    return iswdigit(n[k]);
}
static bool has_music(const wchar_t *dir)
{
    wchar_t p[LONG_PATH + 4];
    char u[MAX_PATH * 3];
    WIN32_FIND_DATAW d;
    bool is_ = false;
    swprintf(p, N(p), L"%ls\\*", dir);
    HANDLE h = FindFirstFileW(p, &d);
    if (h == INVALID_HANDLE_VALUE) return false;
    do is_ = !(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && is_music(utf8(d.cFileName, u, sizeof u)); while (!is_ && FindNextFileW(h, &d));
    FindClose(h);
    return is_;
}
typedef struct { int n, copies, rank; wchar_t first[LONG_PATH + 4]; } found_pictures;   /* first: the likeliest cover, as the Mac's Art.files ranks them */
static void pictures_in(const wchar_t *dir, int down, bool beside, found_pictures *to)
{
    wchar_t p[LONG_PATH + 4];
    char u[MAX_PATH * 3];
    WIN32_FIND_DATAW d;
    swprintf(p, N(p), L"%ls\\*", dir);
    HANDLE h = FindFirstFileW(p, &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (d.cFileName[0] == '.' || d.cFileName[0] == '@' || d.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) continue;   /* "@eaDir" is Synology's own */
        if (swprintf(p, N(p), L"%ls\\%ls", dir, d.cFileName) < 0) continue;
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            if (!is_picture(d.cFileName)) continue;
            bool copy = !_wcsnicmp(d.cFileName, L"AlbumArt", 8);
            int rank = art_rank(utf8(d.cFileName, u, sizeof u), beside) + (copy ? 100 : 0);
            if (copy) to->copies++; else to->n++;
            if (!to->first[0] || rank < to->rank || (rank == to->rank && StrCmpLogicalW(p, to->first) < 0)) { to->rank = rank; wcscpy(to->first, p); }
            continue;
        }
        bool disc = down == 0 && disc_name(d.cFileName);
        if (down < 2 && (disc || !has_music(p))) pictures_in(p, down + 1, disc, to);   /* a folder with other music is another album */
    } while (FindNextFileW(h, &d));
    FindClose(h);
}
static void CALLBACK count_pictures(PTP_CALLBACK_INSTANCE i, void *p)
{
    seek_pictures *s = p;
    char turn[16], n[16], k[16], first[LONG_PATH * 3] = "";
    found_pictures all = { 0 };
    (void)i;
    pictures_in(s->in, 0, true, &all);
    utf8(all.first, first, sizeof first);
    snprintf(turn, sizeof turn, "%d", s->turn); snprintf(n, sizeof n, "%d", s->number); snprintf(k, sizeof k, "%d", all.n ? all.n : all.copies);
    answer *a = answer_new((char *[]){ (char *)"pictures", turn, n, k, first }, 5);
    if (a) { a->own = true; a->changed = first[0] ? changed_at(first) : 0; answer_post(s->to, a); }
    free(s);
}
static void want_pictures(void)
{
    for (; counting < 3 && count_next < narts; count_next++) {
        art_album *a = &arts[count_next];
        seek_pictures *s = !a->has && a->pictures == -1 ? calloc(1, sizeof *s) : NULL;
        if (!s) continue;
        s->to = tidy_win; s->turn = grid_turn; s->number = a->number;
        wide(a->folder, s->in, N(s->in));
        for (wchar_t *c = s->in; *c; c++) if (*c == '/') *c = '\\';
        if (TrySubmitThreadpoolCallback(count_pictures, s, NULL)) { counting++; a->pictures = -2; } else free(s);
    }
}
static int uncounted(void) { int n = 0; for (int i = 0; i < narts; i++) n += !arts[i].has && arts[i].pictures < 0; return n; }
static int choosable(void) { int n = 0; for (int i = 0; i < narts; i++) n += !arts[i].has && arts[i].pictures > 0; return n; }

/* Pick Covers: one album without a cover after the other, those with the most pictures first. Those without any are left out, and counted. */
static void tour_go(void)
{
    art_album *a = tour.at < tour.n ? art_of(tour.ids[tour.at]) : NULL;
    note[0] = 0;
    if (a) to_album((int)(a - arts)); else { tour.at = tour.n; to_grid(); }
}
static void tour_start(void)
{
    int *pictures = calloc((size_t)narts + 1, sizeof *pictures), *order = calloc((size_t)narts + 1, sizeof *order);
    free(tour.ids); free(tour.pictures); memset(&tour, 0, sizeof tour);
    if (!pictures || !order || uncounted()) { free(pictures); free(order); return; }
    for (int i = 0; i < narts; i++) { pictures[i] = arts[i].has ? 0 : arts[i].pictures; tour.none += !arts[i].has && !arts[i].pictures; }
    tour.n = art_tour(pictures, narts, order);
    tour.ids = calloc((size_t)tour.n + 1, sizeof *tour.ids); tour.pictures = calloc((size_t)tour.n + 1, sizeof *tour.pictures);
    if (!tour.ids || !tour.pictures) abort();
    for (int k = 0; k < tour.n; k++) { tour.ids[k] = arts[order[k]].number; tour.pictures[k] = pictures[order[k]]; }
    free(pictures); free(order);
    tour.on = true;
    tour_go();
}
static void tour_end(void) { tour.on = false; note[0] = 0; to_grid(); }
static int tour_chosen(void) { int n = 0; for (int k = 0; k < tour.n; k++) { const art_album *a = art_of(tour.ids[k]); n += a && a->has; } return n; }

static void copy_text(const wchar_t *t)
{
    size_t n = (wcslen(t) + 1) * sizeof *t;
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n);
    void *p = g ? GlobalLock(g) : NULL;
    if (!p) { if (g) GlobalFree(g); return; }
    memcpy(p, t, n); GlobalUnlock(g);
    if (OpenClipboard(tidy_win)) { EmptyClipboard(); if (SetClipboardData(CF_UNICODETEXT, g)) g = NULL; CloseClipboard(); }
    if (g) GlobalFree(g);
}

static const wchar_t *art_reason(const char *r)   /* the engine's words for what went wrong, in plain ones */
{
    static const struct { const char *r; const wchar_t *t; } R[] = { { "busy", L"MusicBrainz is busy, or there is no internet. You can use the covers shown here, or try again later." },
        { "no-picture", L"This file can't be used. Choose a JPEG or PNG picture." }, { "too-large", L"This picture is too large. Choose one up to 20 MB and 50 million pixels." },
        { "unreadable", L"This file can't be opened." }, { "not-shown", L"This picture isn't there any more. Go back and open the album again." },
        { "no-room", L"Nothing was changed. There isn't enough free space." }, { "not-saved", L"Nothing was changed. The cover couldn't be saved." }, { "unfinished", UNFINISHED }, { "unknown", L"This needs a newer version of ETA Meta. Update ETA first." } };
    for (size_t i = 0; i < N(R); i++) if (!strcmp(R[i].r, r)) return R[i].t;
    return NULL;
}
static void say(const char *why) { const wchar_t *t = art_reason(why); lstrcpynW(note, t ? t : reason(why), N(note)); }
static void arts_there(void)   /* the list is whole */
{
    char *folder_ = NULL, title[600] = "";
    int back = -1;
    if (page == ALBUM && cur < narts) { folder_ = arts[cur].folder; arts[cur].folder = NULL; utf8(arts[cur].title, title, sizeof title); }
    arts_free(&arts, &narts);
    arts = coming; narts = ncoming; coming = NULL; ncoming = 0;
    grid_turn++; seeking = counting = count_next = 0;
    free(row);
    if (!(row = calloc((size_t)narts + 1, sizeof *row))) abort();
    char now_[600];
    for (int i = 0; folder_ && i < narts && back < 0; i++) if (!strcmp(arts[i].folder, folder_) && !strcmp(utf8(arts[i].title, now_, sizeof now_), title)) back = i;
    free(folder_);
    rows_make();
    checked = loading = false;
    want_pictures();
    if (page == ALBUM && back >= 0) to_album(back); else { cur = 0; to_grid(); }
}
static void changed_in(const char *in)
{
    struct change *p = realloc(were, (size_t)(nwere + 1) * sizeof *p);
    if (p) { were = p; if ((were[nwere].folder = _strdup(in))) were[nwere++].nth = changes + 1; }
    arts[cur].seen = UNSEEN;
    new_cover(in);
}
static void art_ended(char **f, int n)
{
    bool ok = !strcmp(f[0], "done"), old = stale > 0, next = false;
    const char *o = n > 1 ? f[1] : "", *why = n > 2 ? f[2] : "";
    char p[LONG_PATH * 3];
    if (!wait_for) return;
    wait_for--;
    stale -= stale > 0; other -= other > 0;
    if (!strcmp(o, "check-art")) { if (page == GRID) count[0] = 0; if (ok || !old) checked = unsorted = true; }
    if (old) { if (!wait_for && is == LOOKING) enter(IDLE); return; }
    if (!strcmp(o, "open")) {
        if (!ok && !strcmp(why, "unfinished")) { unfinished = true; loading = false; count[0] = 0; }
        else if (!ok) { finish(L"It didn't work", reason(why)); return; }
        else { arts_free(&coming, &ncoming); ORDER("arts"); }
    } else if (!strcmp(o, "arts")) {
        if (ok) arts_there(); else finish(strcmp(why, "unknown") ? L"It didn't work" : L"Please update ETA", strcmp(why, "unknown") ? reason(why) : L"Album Art needs a newer version of ETA Meta");
        if (!ok) return;
    } else if (!strcmp(o, "options")) {
        local_there = true; count[0] = 0;
        if (!ok) say(why);
        if (cur < narts && !arts[cur].has) { int k = 0; for (int i = 0; i < nchoices; i++) k += !choices[i].online && !choices[i].file; arts[cur].pictures = k; }   /* as the engine counts */
        if (ok && tour.on && nchoices == 1 && used < 0 && chosen < 0) { chosen = 0; wcscpy(note, L"The only picture on this computer. Use This Cover takes it."); }
    } else if (!strcmp(o, "options-online")) {
        int all = 0;
        online = false; count[0] = 0;
        for (int i = 0; i < nchoices; i++) all += !choices[i].file;
        if (!ok) say(why);
        else if (!came) wcscpy(note, all >= MOST_SHOWN ? L"These are the most covers for one album. To search again, go back and open the album again." : L"Nothing new was found. Change the artist or the title, then search again.");
    } else if (!strcmp(o, "use") || !strcmp(o, "use-file")) {
        if (ok && !(nwere && were[nwere - 1].nth > changes)) changed_in(arts[cur].folder);
        if (ok && beside && nwere) {
            wchar_t in[LONG_PATH + 12];
            wcscat(wide(were[nwere - 1].folder, in, LONG_PATH), L"\\cover.png");
            swprintf(note, N(note), L"Saved as cover.%ls in the album's folder%ls. Other apps may still show the picture inside the songs.", GetFileAttributesW(in) != INVALID_FILE_ATTRIBUTES ? L"png" : L"jpg", nwere > 1 && were[nwere - 2].nth > changes ? L"s" : L"");
        }
        changes += nwere && were[nwere - 1].nth > changes;
        if (ok) { used = saving; arts[cur].has = true; arts[cur].doubt = 0; wcscpy(count, L"The new cover is saved"); next = tour.on && tour.at < tour.n && arts[cur].number == tour.ids[tour.at]; }
        else { wcscpy(count, L"The cover wasn't saved"); if (!note[0]) say(why); }
        saving = -1;
    } else if (!strcmp(o, "undo")) {
        if (unfinished) all_anew();
        else for (int i = nwere; i-- && were[i].nth == changes;) new_cover(were[i].folder);   /* also if it failed: some songs may be back */
        if (ok) {
            for (; !unfinished && nwere && were[nwere - 1].nth == changes; free(were[nwere].folder)) nwere--;
            if (!unfinished && changes) changes--;
            unfinished = false;
        } else if (!note[0]) say(why);
        wcscpy(count, L"Reading the folder");
        ORDER("open", utf8(folder, p, sizeof p));   /* either way the engine forgot it all */
        enter(LOOKING);
    }
    if (!wait_for && (is == LOOKING || is == DOING)) enter(IDLE);
    if (next) { tour.at++; tour_go(); }
}
static void art_hear(answer *a)
{
    char **f = a->f;
    int n = a->n;
    if (!a->own && (!strcmp(f[0], "done") || !strcmp(f[0], "failed"))) art_ended(f, n);
    else if (!strcmp(f[0], "at") && n > 3) { if (page == GRID || is == DOING) swprintf(count, N(count), L"%.20ls of %.20ls %ls", W(f[2]), W(f[3]), !strcmp(f[1], "songs") ? L"songs read" : L"albums checked"); }
    else if (!strcmp(f[0], "unfinished")) unfinished = true;
    else if (!strcmp(f[0], "art") && n > 6 && ncoming < MOST_ALBUMS) {
        char u[2000], q[2000];
        const char *cut = strrchr(f[6], '/');
        if (ncoming % 256 == 0) { art_album *p = realloc(coming, (size_t)(ncoming + 256) * sizeof *p); if (!p) return; coming = p; }
        art_album *b = &coming[ncoming];
        *b = (art_album){ .number = atoi(f[1]), .pictures = -1, .has = strcmp(f[2], "none"), .shared = !strcmp(f[2], "shared"), .untitled = !f[5][0], .folder = _strdup(f[6]) };
        if (b->number < 0 || (ncoming && b->number <= coming[ncoming - 1].number)) { free(b->folder); return; }   /* one line for each, in order */
        lstrcpynW(b->artist, W(f[4]), N(b->artist)); lstrcpynW(b->title, W(f[5][0] ? f[5] : cut ? cut + 1 : f[6]), N(b->title));
        snprintf(u, sizeof u, "%.900s %.900s", f[4], f[5][0] ? f[5] : cut ? cut + 1 : f[6]);
        plain_text(u, q, sizeof q);
        b->plain = _strdup(q);
        if (!b->folder || !b->plain) abort();
        ncoming++;
    } else if (!strcmp(f[0], "doubt") && n > 1) {
        art_album *b = art_of(atoi(f[1]));
        if (b && b->has && !b->doubt) { b->doubt = n > 2 && f[2][0] ? f[2][0] : '?'; unsorted = true; }
    } else if (a->own && !strcmp(f[0], "pictures") && n > 4 && atoi(f[1]) == grid_turn) {
        art_album *b = art_of(atoi(f[2]));
        counting--;
        if (b && b->pictures == -2) b->pictures = atoi(f[3]);
        if (b) { free(b->first); b->first = f[4][0] ? _strdup(f[4]) : NULL; b->first_changed = a->changed; }
        want_pictures();
    } else if (a->own && !strcmp(f[0], "song") && atoi(f[1]) == grid_turn) {
        art_album *b = art_of(atoi(f[2]));
        seeking--;
        if (b) { free(b->song); b->song = f[3][0] ? _strdup(f[3]) : NULL; b->changed = a->changed; if (b->seen == ASKED) b->seen = SEEN; if (b->shared && !b->song) { b->has = false; b->pictures = 0; } }
    } else if (a->inside && atoi(f[1]) == inside_turn && page == ALBUM) { inside_there(a->inside); a->inside = NULL;
    } else if (!strcmp(f[0], "option") && n > 6 && page == ALBUM && !other && strcmp(f[2], "discogs")) {   /* an older ETA Meta still finds covers there: their terms don't let us show them */
        bool now_ = !strcmp(f[2], "now"), disk = !strcmp(f[2], "disk"), songs = !strcmp(f[2], "songs"), mb = !strcmp(f[2], "musicbrainz");
        const char *cut = strrchr(f[3], '/');
        choice *c = a->big ? choice_new(false) : NULL;
        came++;
        if (!c) { wcscpy(note, L"One of the covers can't be shown."); return; }
        c->n = atoi(f[1]); c->w = a->w; c->h = a->h; c->big = a->big; c->tiny = a->tiny; c->online = !now_ && !disk && !songs;
        a->big = a->tiny = NULL;
        lstrcpynW(c->from, now_ ? L"The cover now" : disk ? L"A picture on this computer" : songs ? L"Inside the songs" : mb ? L"MusicBrainz" : W(f[2]), N(c->from));
        if (disk || c->online) lstrcpynW(c->more, W(disk && cut ? cut + 1 : f[3]), N(c->more));   /* a file's name, or the release in words: "1973, UK, Lattice Records" */
        if (now_) { used = nchoices - 1; if (chosen < 0) chosen = used; }
    } else if (a->own && !strcmp(f[0], "own") && atoi(f[1]) == album_turn && page == ALBUM && is != DOING && !loading) {
        const wchar_t *cut = wcsrchr(W(f[2]), '\\');
        choice *c = a->big ? choice_new(true) : NULL;
        note[0] = 0;
        if (!c) { say(f[3]); return; }
        c->w = a->w; c->h = a->h; c->big = a->big; c->tiny = a->tiny; c->file = _strdup(f[2]);
        a->big = a->tiny = NULL;
        wcscpy(c->from, L"Your file");
        lstrcpynW(c->more, cut ? cut + 1 : L"", N(c->more));
        chosen = (int)(c - choices);
        scrolled = 60 * (float)chosen;
    } else if (!strcmp(f[0], "saved") && n > 2) {
        if (is == DOING && cur < narts) changed_in(f[2]);
        beside |= n > 3 && !strcmp(f[3], "beside");
    } else if (!strcmp(f[0], "unsaved") && n > 3) { if (art_reason(f[3])) say(f[3]); else swprintf(note, N(note), L"Nothing was changed: %.200ls", R(f[3])); }
    else if (!strcmp(f[0], "undone") && n > 1 && !atoi(f[1])) wcscpy(note, L"There was nothing to undo.");
    else if (!strcmp(f[0], "unmoved") && n > 1) lstrcpynW(note, R(f[1]), N(note));
}
static LRESULT CALLBACK edit_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    int id = GetDlgCtrlID(h);
    if ((msg == WM_PAINT || msg == WM_PRINT) && id == T_FIND && !GetWindowTextLengthW(h)) {   /* Windows' own hint is too dark on dark */
        LRESULT r = CallWindowProcW(edit_was, h, msg, wp, lp);
        HDC d = msg == WM_PRINT ? (HDC)wp : GetDC(h);
        HGDIOBJ was = SelectObject(d, (HGDIOBJ)SendMessageW(h, WM_GETFONT, 0, 0));
        RECT b;
        SendMessageW(h, EM_GETRECT, 0, (LPARAM)&b);
        SetBkMode(d, TRANSPARENT);
        SetTextColor(d, dark ? RGB(180, 175, 195) : RGB(85, 80, 100));
        DrawTextW(d, L"Artist or album", -1, &b, DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(d, was);
        if (msg == WM_PAINT) ReleaseDC(h, d);
        return r;
    }
    if (msg == WM_KEYDOWN && (wp == VK_ESCAPE || wp == VK_RETURN)) {
        if (id == T_FIND && wp == VK_ESCAPE && GetWindowTextLengthW(h)) { SetWindowTextW(h, L""); return 0; }
        T.focus_id = id == T_FIND ? T_FIND : page == DATES ? T_DASK : T_SEARCH; T.focus_arg = 0; T.ring = true;   /* Enter searches nothing yet: that takes the button */
        SetFocus(tidy_win); again();
        return 0;
    }
    if (msg == WM_KEYDOWN && wp == VK_TAB) { T.focus_id = id; T.focus_arg = 0; SetFocus(tidy_win); return SendMessageW(tidy_win, msg, wp, lp); }
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) return 0;   /* no beep */
    return CallWindowProcW(edit_was, h, msg, wp, lp);
}
static void edit_name(HWND e, const wchar_t *name)   /* for screen readers */
{
    IAccPropServices *s;
    if (FAILED(CoCreateInstance(&CLSID_AccPropServices, NULL, CLSCTX_INPROC_SERVER, &IID_IAccPropServices, (void **)&s))) return;
    IAccPropServices_SetHwndPropStr(s, e, (DWORD)OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_NAME, name);
    IAccPropServices_Release(s);
}
static bool edit_new(int i, const wchar_t *name)
{
    if (!(edits[i] = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, tidy_win, (HMENU)(INT_PTR)(T_FIND + i), GetModuleHandleW(NULL), NULL))) return false;
    edit_was = (WNDPROC)SetWindowLongPtrW(edits[i], GWLP_WNDPROC, (LONG_PTR)edit_proc);
    SendMessageW(edits[i], EM_SETLIMITTEXT, 240, 0);
    edit_name(edits[i], name);
    return true;
}
static void art_open(void)
{
    static const wchar_t *const NAME[EDITS] = { L"Search for an artist or album", L"Artist", L"Album title" };
    char f[LONG_PATH * 3];
    if (eng || page || is != IDLE) return;
    note[0] = 0;
    if (!folder[0]) { wcscpy(head, L"First, choose a folder"); return; }
    for (int i = 0; i < EDITS; i++) if (!edit_new(i, NAME[i])) { art_free(); return; }
    if (!(eng = start_engine(false))) { wcscpy(head, L"ETA Meta didn't start"); art_free(); return; }
    page = GRID; loading = true; step = -1; wait_for = 0; scrolled = 0;
    choices_free();
    wcscpy(head, L"Album Art"); wcscpy(count, L"Reading the folder");
    ORDER("open", utf8(folder, f, sizeof f));
    enter(LOOKING);
}

/* ---- release dates ---- */

/* When each album first came out. ETA Meta is asked for one album after the other, so that it can be stopped anywhere and go on from there. What it found is kept in dates.txt
 * until its date is in the songs. */
typedef struct { char *key; wchar_t title[150]; } undoable;
enum { D_NONE, D_SEARCH, D_ONE, D_SAVE, D_UNDO, BUSY_MOST = 5, NOT_FOUND_FOR = 30 * 86400, DISCOGS_FOR = 5 * 3600 };   /* seconds */
static const struct { const char *word; const wchar_t *text; } MARK[] = { { "sources", L"The two sources disagree" }, { "compilation", L"Compilation" }, { "live", L"Live album" }, { "match", L"Not a sure match" },
    { "later", L"Later than the year in your files" }, { "changes", L"Would replace another date" } };
static volatile LONG knows_dates;   /* the engine that is installed has these orders */
static map answers;                 /* first_out *, by key */
static bool answers_read, answers_new;
static ULONGLONG answers_kept;
static dated *ds, *ds_coming;
static int nds, nds_coming, have, cannot, *drow, ndrow, d_open = -1;   /* have, cannot: albums that aren't in the list. d_open: its details show */
static int job, job_at, job_n, job_of, in_a_row, late, saved_n, failed_n, untagged_n;   /* job_at: the album at work; late: were busy */
static bool to_check, d_heard, d_key_bad, no_room, nothing_there, go_on_undo, cut_have, untagged_other, repairing;
static double job_since;
static undoable *gone_in;           /* what Undo takes back: the last go of Save, one for each album */
static int ngone;
static char *cut_key;               /* the album at work when the engine ended */
static char **touched;              /* folders the library has to read again */
static int ntouched;
static wchar_t untagged[300], after[120];
static float d_w = 300, d_h = 300;

static bool has_word(const char *b, size_t n, const char *w, size_t len)
{
    for (const char *p = b, *end = b + n; (size_t)(end - p) >= len && (p = memchr(p, *w, (size_t)(end - p) - len + 1)); p++) if (!memcmp(p, w, len)) return true;
    return false;
}
static void look_in(const wchar_t *exe, bool *dates_, bool *online_, bool *rest_)   /* what it can do, by words in its file: nothing is started before the user does */
{
    HANDLE f = CreateFileW(exe, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER size = { 0 };
    DWORD n = 0;
    char *b = NULL;
    *dates_ = *online_ = *rest_ = false;
    if (f != INVALID_HANDLE_VALUE && GetFileSizeEx(f, &size) && size.QuadPart < 1 << 28 && (b = malloc((size_t)size.QuadPart + 1)) && ReadFile(f, b, (DWORD)size.QuadPart, &n, NULL))
        { *dates_ = has_word(b, n, "dated", 6); *online_ = has_word(b, n, "options-online", 14); *rest_ = has_word(b, n, "\0renumber", 10) && has_word(b, n, "\0strays", 8); }   /* whole words: with the 0 before and behind */
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    free(b);
}
static DWORD WINAPI look_in_engine(void *h)
{
    wchar_t p[LONG_PATH];
    bool dates_ = false, online_ = false, rest_ = false, addon = addon_there();
    if (addon) { look_in(addon_exe(p), &dates_, &online_, &rest_); addon = online_; }
    if (!addon) look_in(own_exe(), &dates_, &online_, &rest_);
    InterlockedExchange(&use_addon, addon); InterlockedExchange(&knows_dates, dates_); InterlockedExchange(&knows_rest, rest_); InterlockedExchange(&knows_online, online_);
    InvalidateRect(h, NULL, FALSE);
    return 0;
}

/* dates.txt, UTF-8: DATES_FIRST, then a line for each album with its values between tabs, as in the engine's answers, and at its end the line's own checksum, so what was cut off or damaged is left out. */
#define DATES_FIRST "ETA release dates 1"
enum { D_VALUES = 14 };
static uint32_t line_sum(const char *s, size_t n) { uint32_t h = 2166136261u; while (n--) h = (h ^ (uint8_t)*s++) * 16777619u; return h; }
static bool is_date(const char *d)
{
    size_t n = strlen(d);
    if (n != 4 && n != 7 && n != 10) return false;
    for (size_t i = 0; i < n; i++) if (i == 4 || i == 7 ? d[i] != '-' : d[i] < '0' || d[i] > '9') return false;
    return true;
}
static void answer_line(char *l)
{
    char *v[D_VALUES], *end = strrchr(l, '\t'), key[4000];
    int n = 0;
    if (!end || strlen(end) != 9 || strtoul(end + 1, NULL, 16) != line_sum(l, (size_t)(end - l))) return;
    *end = 0;
    for (char *p = l, *o; n < D_VALUES && p; ) {
        char *next = strchr(p, '\t');
        if (next) *next++ = 0;
        v[n++] = o = p;
        for (; *p; p++) if (*p == '\\' && p[1]) { p++; *o++ = *p == 't' ? '\t' : *p == 'n' ? '\n' : *p == 'r' ? '\r' : *p; } else *o++ = *p;
        *o = 0;
        p = next;
    }
    if (n < D_VALUES || (v[5][0] && !is_date(v[5])) || !strcmp(v[6], "discogs")) return;
    snprintf(key, sizeof key, "%s\x1f%s\x1f%s", v[1], v[3], v[2]);
    void **at_ = map_at(&answers, key, true);
    first_out *g = *at_ ? *at_ : calloc(1, sizeof *g);
    if (!g) abort();
    *at_ = g;
    g->at = atoll(v[0]);
    snprintf(g->year, sizeof g->year, "%s", v[4]); snprintf(g->date, sizeof g->date, "%s", v[5]); snprintf(g->by, sizeof g->by, "%s", v[6]); snprintf(g->look, sizeof g->look, "%s", v[7]);
    snprintf(g->says[0], sizeof g->says[0], "%s", v[8]); strcpy(g->says[1], strcmp(v[9], "no-key") ? "old" : "no-key"); g->link[0] = 0;
    lstrcpynW(g->name, W(v[10]), N(g->name)); lstrcpynW(g->artist, W(v[11]), N(g->artist)); lstrcpynW(g->title, W(v[12]), N(g->title));
    g->on = g->date[0] && !g->look[0];
}
static void answers_load(void)
{
    enum { CAP = 32768 };
    wchar_t p[LONG_PATH], q[LONG_PATH];
    char *l = answers_read ? NULL : malloc(CAP);
    FILE *f = l ? _wfopen(app_file(L"dates.txt", p), L"rb") : NULL;
    if (l) answers_read = true;
    if (f) {
        bool known = false, skip = false;
        if (fgets(l, CAP, f)) { l[strcspn(l, "\r\n")] = 0; known = !strcmp(l, DATES_FIRST); }
        while (known && fgets(l, CAP, f)) {   /* a line that is too long comes in parts: none of them counts */
            size_t n = strlen(l);
            bool whole = n && l[n - 1] == '\n';
            if (whole) l[strcspn(l, "\r\n")] = 0;
            if (whole && !skip) answer_line(l);
            skip = !whole;
        }
        fclose(f);
        if (!known) CopyFileW(p, app_file(L"dates.other.txt", q), FALSE);   /* a newer player's, perhaps: not lost */
    }
    free(l);
}
static void d_say(dated *a, const wchar_t *trouble);
static void drows_make(void);
typedef struct { char *b; size_t n, cap; } text_out;
static void put_value(text_out *o, const char *s, char end)
{
    size_t need = o->n + 2 * strlen(s) + 2;
    if (need > o->cap) { o->cap = need * 2; if (!(o->b = realloc(o->b, o->cap))) abort(); }
    for (; *s; s++) { char is_ = *s == '\t' ? 't' : *s == '\n' ? 'n' : *s == '\r' ? 'r' : *s == '\\' ? '\\' : 0; if (is_) { o->b[o->n++] = '\\'; o->b[o->n++] = is_; } else o->b[o->n++] = *s; }
    o->b[o->n++] = end;
}
static SRWLOCK answers_lock = SRWLOCK_INIT;
static volatile LONG answers_turn;
typedef struct { text_out t; LONG turn; wchar_t at[LONG_PATH], half[LONG_PATH]; } answers_job;
static void CALLBACK answers_write(PTP_CALLBACK_INSTANCE i, void *p)   /* a new file, whole and on the disk, takes the old one's place */
{
    answers_job *j = p;
    DWORD n = 0;
    (void)i;
    AcquireSRWLockExclusive(&answers_lock);
    if (j->turn == answers_turn) {   /* else a newer one waits */
        HANDLE h = CreateFileW(j->half, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        bool ok = h != INVALID_HANDLE_VALUE && WriteFile(h, j->t.b, (DWORD)j->t.n, &n, NULL) && n == j->t.n && FlushFileBuffers(h);
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        if (ok) MoveFileExW(j->half, j->at, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }
    ReleaseSRWLockExclusive(&answers_lock);
    free(j->t.b); free(j);
}
static void answers_keep(bool wait)
{
    answers_job *j = answers_new ? calloc(1, sizeof *j) : NULL;
    if (!j) return;
    put_value(&j->t, DATES_FIRST, '\n');
    for (size_t i = 0; i < answers.cap; i++) if (answers.k[i] && answers.v[i]) {
        const first_out *g = answers.v[i];
        char key[4000], u[4][700], at_[24], sum[12], *title, *artist;
        size_t from = j->t.n;
        if (g->saved || !strcmp(g->by, "discogs")) continue;   /* nothing that Discogs said goes into the file: its terms */
        snprintf(key, sizeof key, "%s", answers.k[i]);
        if (!(title = strchr(key, '\x1f')) || !(artist = strchr(title + 1, '\x1f'))) continue;
        *title++ = *artist++ = 0;
        snprintf(at_, sizeof at_, "%lld", g->at);
        const char *v[D_VALUES - 1] = { at_, key, artist, title, g->year, g->date, g->by, g->look, g->says[0], strcmp(g->says[1], "no-key") ? "" : "no-key", utf8(g->name, u[0], sizeof u[0]), utf8(g->artist, u[1], sizeof u[1]), utf8(g->title, u[2], sizeof u[2]) };
        for (int k = 0; k < D_VALUES - 1; k++) put_value(&j->t, v[k], '\t');
        put_value(&j->t, "end", '\t');
        snprintf(sum, sizeof sum, "%08x", (unsigned)line_sum(j->t.b + from, j->t.n - from - 1));
        put_value(&j->t, sum, '\n');
    }
    answers_new = false; answers_kept = GetTickCount64();
    app_file(L"dates.txt", j->at); app_file(L"dates.new", j->half);
    j->turn = InterlockedIncrement(&answers_turn);
    if (wait || !TrySubmitThreadpoolCallback(answers_write, j, NULL)) answers_write(NULL, j);
}

static void answers_age(void)   /* after some hours only what MusicBrainz said is left, but for those that Undo may bring back. A mark stays: it only says to look */
{
    long long now_ = time(NULL);
    for (size_t i = 0; i < answers.cap; i++) {
        first_out *g = answers.k[i] ? answers.v[i] : NULL;
        if (!g || g->saved || (!is_date(g->says[1]) && !g->link[0]) || (now_ - g->at < DISCOGS_FOR && g->at < now_ + 60)) continue;
        strcpy(g->says[1], "old"); g->link[0] = 0;
        if (strcmp(g->by, "discogs")) continue;
        answer_drop(&answers.v[i], ds, nds);
    }
}

static void d_touch(const char *key)   /* its folder */
{
    char **p = realloc(touched, (size_t)(ntouched + 1) * sizeof *p);
    if (!p) return;
    touched = p;
    if ((p[ntouched] = _strdup(key))) { char *c = p[ntouched++]; c[strcspn(c, "\x1f")] = 0; for (; *c; c++) if (*c == '/') *c = '\\'; }
}
static void d_library(void)   /* it reads them again, also where a song's date is the same as before: undo gives it back */
{
    if (!ntouched) return;
    while (ntouched) { library_cover(touched[--ntouched]); free(touched[ntouched]); }
    library_look(LOOK_CHANGED);
}
static void d_forget(void)   /* what Undo would take back: another change has come, or the screen was closed */
{
    while (ngone) free(gone_in[--ngone].key);
    free(cut_key);
    cut_key = NULL;
}
static void ds_free(dated **a, int *n)
{
    for (int i = 0; i < *n; i++) { free((*a)[i].folder); free((*a)[i].key); free((*a)[i].plain); }
    free(*a);
    *a = NULL; *n = 0;
}
static void dates_free(void)
{
    if (page != DATES) return;
    if ((job == D_SAVE || job == D_UNDO) && job_at >= 0) {   /* cut off: opened again, `dated` tells whether that one was still done */
        const char *k = job == D_SAVE ? job_at < nds ? ds[job_at].key : NULL : ngone ? gone_in[ngone - 1].key : cut_key;
        char *c = k ? _strdup(k) : NULL;
        free(cut_key);
        cut_key = c;
    }
    ds_free(&ds, &nds); ds_free(&ds_coming, &nds_coming);
    free(drow);
    drow = NULL; ndrow = 0; d_open = -1; job = D_NONE; to_check = go_on_undo = repairing = false; after[0] = 0;
    answers_keep(true);
    d_library();
}
static void undoable_add(const char *key, const wchar_t *title)
{
    undoable *p = realloc(gone_in, (size_t)(ngone + 1) * sizeof *p);
    if (!p) return;
    gone_in = p;
    if ((p[ngone].key = _strdup(key))) lstrcpynW(p[ngone++].title, title, N(p->title));
}
static const wchar_t *when(const char *d)   /* "Feb 4, 1977", "Feb 1977" or "1977" */
{
    static const wchar_t *const MONTH[] = { L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec" };
    int y = 0, m = 0, day = 0, n = sscanf(d, "%d-%d-%d", &y, &m, &day);
    return n < 2 || m < 1 || m > 12 ? F(L"%d", y) : n < 3 ? F(L"%ls %d", MONTH[m - 1], y) : F(L"%ls %d, %d", MONTH[m - 1], day, y);
}
static const wchar_t *service(const char *s) { return !strcmp(s, "musicbrainz") ? L"MusicBrainz" : !strcmp(s, "discogs") ? L"Discogs" : W(s); }
static const wchar_t *lasts(double s)
{
    int n = (int)fmax(1, s + 0.5), m = (int)(s / 60 + 0.5);
    return n < 90 ? F(L"%d second%ls", n, n == 1 ? L"" : L"s") : m < 90 ? F(L"%d minutes", m) : F(L"%d hour%ls %d minute%ls", m / 60, m < 120 ? L"" : L"s", m % 60, m % 60 == 1 ? L"" : L"s");
}
static const wchar_t *d_name(const dated *a) { const char *cut = strrchr(a->folder, '/'); return a->title[0] ? a->title : W(cut ? cut + 1 : a->folder); }
static bool to_search(const dated *a)   /* what wasn't found is asked for again after a while: the services learn */
{
    long long now_ = (long long)time(NULL);
    return !a->saved && (a->got ? !a->got->date[0] && (now_ - a->got->at > NOT_FOUND_FOR || a->got->at > now_ + 86400) : !a->untitled);
}
static void d_say(dated *a, const wchar_t *trouble)   /* what stands below its name. trouble L"": none any more; NULL: as it was */
{
    if (trouble) { a->trouble = trouble[0]; if (a->trouble) lstrcpynW(a->says, trouble, N(a->says)); }
    if (!a->trouble) {
        a->says[0] = 0;
        for (size_t i = 0; can_save(a) && i < N(MARK); i++) if (strstr(a->got->look, MARK[i].word)) { if (a->says[0]) wcscat(a->says, L" \u00b7 "); wcscat(a->says, MARK[i].text); }
        if (a->untitled && !a->got) wcscpy(a->says, L"The files have no artist or album name. Click to type them.");
    }
    a->long_ = a->says[0] ? text_width(a->says, 12, REGULAR) : 0;
}
static void drows_make(void)
{
    bool there = false;
    ndrow = 0;
    for (int i = 0; i < nds; i++) if (!to_check || ds[i].trouble || (can_save(&ds[i]) && ds[i].got->look[0])) { drow[ndrow++] = i; there |= i == d_open; }
    if (!there) d_open = -1;
}
static int by_plain(const void *a, const void *b) { const dated *x = a, *y = b; int c = strcmp(x->plain, y->plain); return c ? c : x->number - y->number; }

static void d_reload(void)   /* undo closes the folder, whatever came of it */
{
    char p[LONG_PATH * 3];
    job = D_NONE; stopping = false; loading = true;
    ORDER("open", utf8(folder, p, sizeof p));
    wcscpy(count, L"Reading the folder");
    enter(LOOKING);
}
static void d_over(void)   /* a search, a save or an undo ended, or was stopped */
{
    const wchar_t *st = stopping ? L"Stopped. " : L"";
    int was = job;
    bool any = false;
    job = D_NONE; job_at = -1;
    for (int i = 0; i < nds; i++) any |= can_save(&ds[i]);
    count[0] = 0;
    answers_keep(false);
    if (was == D_SEARCH || was == D_ONE) {
        if (was == D_SEARCH && in_a_row >= BUSY_MOST) wcscpy(note, L"MusicBrainz or Discogs is busy, or there is no internet. What was found stays. Try again later.");
        else {
            if (was == D_SEARCH) wcscpy(count, stopping ? L"Stopped. Search Online goes on from here." : any ? L"Search finished. Check the dates, then save them." : L"Search finished.");
            if (late) swprintf(note, N(note), L"%d album%ls couldn't be looked up. MusicBrainz or Discogs is busy. Try again later.", late, late == 1 ? L"" : L"s");
            else if (d_key_bad && !note[0]) wcscpy(note, L"Discogs doesn't accept your key.");
        }
    } else if (was == D_SAVE) {
        if (saved_n) swprintf(count, N(count), L"%lsSaved %d album%ls.", st, saved_n, saved_n == 1 ? L"" : L"s"); else swprintf(count, N(count), L"%lsNothing was saved.", st);
        if (no_room) wcscpy(note, L"There isn't enough room on the disk.");
        else if (failed_n) swprintf(note, N(note), L"%d album%ls couldn't be saved. The list says why.", failed_n, failed_n == 1 ? L"" : L"s");
        d_library();
    } else {
        if (!note[0]) wcscpy(after, stopping ? L"Stopped. Undo goes on from here." : nothing_there ? L"There was nothing to undo." : L"Undone. Your songs are as they were before.");
        d_library();
        d_reload();
        return;
    }
    stopping = false;
    drows_make();
    enter(IDLE);
}
static void d_next(void)   /* the next album's order, or the end */
{
    char n[16], p[LONG_PATH * 3];
    d_heard = untagged_other = false; untagged_n = 0; untagged[0] = 0;
    if (stopping || no_room || in_a_row >= BUSY_MOST) { d_over(); return; }
    if (job == D_UNDO) {
        if (!ngone && !repairing) { d_over(); return; }
        job_at = 0;
        swprintf(count, N(count), L"Undoing %d of %d album%ls", ++job_n, job_of, job_of == 1 ? L"" : L"s");
        ORDER("undo", utf8(folder, p, sizeof p));
        return;
    }
    while (++job_at < nds && !(job == D_SEARCH ? to_search(&ds[job_at]) : can_save(&ds[job_at]) && ds[job_at].got->on)) {}
    if (job_at >= nds) { d_over(); return; }
    dated *a = &ds[job_at];
    snprintf(n, sizeof n, "%d", a->number);
    if (job == D_SEARCH) {
        swprintf(count, N(count), L"Looking up %d of %d album%ls, %ls left", job_n + 1, job_of, job_of == 1 ? L"" : L"s", lasts((job_of - job_n) * (3 * 1.2 + now_s() - job_since) / (3 + job_n)));
        a->busy = false;
        ORDER("released", n);
    } else {
        swprintf(count, N(count), L"Saving %d of %d album%ls", job_n + 1, job_of, job_of == 1 ? L"" : L"s");
        d_touch(a->key);
        ORDER("write-released", n, a->got->date);
    }
    job_n++;
}
static void d_start(int what, int of)
{
    job = what; job_of = of; job_at = -1; job_n = in_a_row = late = saved_n = failed_n = 0;
    d_key_bad = no_room = nothing_there = stopping = false;
    note[0] = count[0] = 0;
    job_since = now_s();
}
static int searchable(void) { int n = 0; for (int i = 0; i < nds; i++) n += to_search(&ds[i]); return n; }
static void d_search(void)
{
    int n = searchable();
    if (is != IDLE || !n) return;
    d_start(D_SEARCH, n);
    enter(LOOKING);
    d_next();
}
static void d_search_one(void)   /* the open one, with what is typed there */
{
    wchar_t w[300];
    char a[900], t[900], n[16];
    if (is != IDLE || d_open < 0 || !can_ask(&ds[d_open])) return;
    GetWindowTextW(edits[ARTIST], w, N(w)); StrTrimW(w, L" \t"); utf8(w, a, sizeof a);
    GetWindowTextW(edits[TITLE], w, N(w)); StrTrimW(w, L" \t"); utf8(w, t, sizeof t);
    if (!a[0] || !t[0]) { wcscpy(note, L"First, type an artist and an album title."); return; }   /* without one the engine would send its own, and the user wouldn't see it */
    d_start(D_ONE, 1);
    job_at = d_open; job_n = 1; d_heard = false;
    wcscpy(count, L"Looking\u2026");
    snprintf(n, sizeof n, "%d", ds[job_at].number);
    ORDER("released", n, a, t);
    enter(LOOKING);
}
static int ticked_dates(void) { int n = 0; for (int i = 0; i < nds; i++) n += can_save(&ds[i]) && ds[i].got->on; return n; }
static void d_save(void)
{
    int n = ticked_dates();
    if (is != IDLE || unfinished || !n) return;
    moved_last = false;
    d_start(D_SAVE, n);
    enter(DOING);
    d_next();
}
static void d_undo(void)   /* one order for each album, the last one first */
{
    if (is != IDLE || (!ngone && !unfinished)) return;
    repairing = unfinished;   /* the change that was cut off is on top, and isn't one of the saved */
    d_start(D_UNDO, repairing ? 1 : ngone);
    enter(DOING);
    d_next();
}
static void d_stop(void) { if (job && !stopping) { stopping = true; engine_send(eng, "stop", NULL); } }

static void d_list(void)   /* it is whole */
{
    ds_free(&ds, &nds);
    ds = ds_coming; nds = nds_coming; ds_coming = NULL; nds_coming = 0;
    free(drow);
    if (!(drow = calloc((size_t)nds + 1, sizeof *drow))) abort();
    if (nds) qsort(ds, (size_t)nds, sizeof *ds, by_plain);
    d_open = -1; scrolled = 0; loading = false;
    if (cut_key && !unfinished) {
        bool on_top = ngone && !strcmp(gone_in[ngone - 1].key, cut_key);
        if (cut_have && !on_top) undoable_add(cut_key, L""); else if (on_top && !cut_have) free(gone_in[--ngone].key);
        free(cut_key);
        cut_key = NULL;
    }
    drows_make();
    T.focus_id = 0;
    wcscpy(count, after);
    after[0] = 0;
    enter(IDLE);
    if (go_on_undo) { go_on_undo = false; if (ngone && !unfinished) d_undo(); }
}
static void d_found(char **f, int n)   /* "first", for the album that was asked for */
{
    if (job_at < 0 || job_at >= nds || atoi(f[1]) != ds[job_at].number) return;
    dated *a = &ds[job_at];
    bool date = is_date(f[3]);
    d_heard = true;
    d_key_bad |= !strcmp(f[7], "key-refused");
    if (!date && (f[3][0] || !strcmp(f[6], "busy") || !strcmp(f[7], "busy"))) { a->busy = true; return; }
    void **v = map_at(&answers, a->key, true);
    first_out *g = *v ? *v : calloc(1, sizeof *g);
    if (!g) abort();
    *v = g;
    *g = (first_out){ .at = (long long)time(NULL), .on = date && !f[5][0] };
    utf8(a->year, g->year, sizeof g->year);
    snprintf(g->date, sizeof g->date, "%s", f[3]); snprintf(g->by, sizeof g->by, "%s", f[4]); snprintf(g->look, sizeof g->look, "%s", f[5]);
    snprintf(g->says[0], sizeof g->says[0], "%s", f[6]); snprintf(g->says[1], sizeof g->says[1], "%s", f[7]);
    lstrcpynW(g->name, W(f[12]), N(g->name));
    if (n > 13) snprintf(g->link, sizeof g->link, "%s", f[13]);
    if (job == D_ONE) { GetWindowTextW(edits[ARTIST], g->artist, N(g->artist)); GetWindowTextW(edits[TITLE], g->title, N(g->title)); }
    else { wcscpy(g->artist, a->artist); wcscpy(g->title, a->title); }
    a->got = g; a->busy = false;
    answers_new = true;
    if (GetTickCount64() - answers_kept > 30000) answers_keep(false);
}
static void d_ended(char **f, int n)
{
    bool ok = !strcmp(f[0], "done");
    const char *o = n > 1 ? f[1] : "", *why = n > 2 ? f[2] : "";
    dated *a = job_at >= 0 && job_at < nds ? &ds[job_at] : NULL;
    if (!wait_for || (loading ? strcmp(o, "open") && strcmp(o, "dated") : strcmp(o, job == D_SAVE ? "write-released" : job == D_UNDO ? "undo" : "released"))) return;   /* nothing that was asked for */
    wait_for--;
    if (!strcmp(o, "open") && loading) {
        if (!ok && !strcmp(why, "unfinished")) { unfinished = true; loading = false; count[0] = 0; enter(IDLE); }
        else if (!ok) finish(L"It didn't work", reason(why));
        else { ds_free(&ds_coming, &nds_coming); have = cannot = 0; cut_have = false; answers_age(); ORDER("dated"); }
    } else if (!strcmp(o, "dated") && loading) {
        bool old = !strcmp(why, "unknown");
        if (ok) d_list(); else finish(old ? L"Please update ETA" : L"It didn't work", old ? L"Release Dates needs a newer version of ETA Meta" : reason(why));
    } else if (!strcmp(o, "released") && (job == D_SEARCH || job == D_ONE) && a) {
        if (!strcmp(why, "stopped")) stopping = true;
        else if (!strcmp(why, "no-format")) d_say(a, L"This kind of file can't keep the date.");
        else if (!strcmp(why, "no-title")) { a->untitled = true; d_say(a, L""); }
        else if (!ok && strcmp(why, "busy")) { lstrcpynW(note, reason(why), N(note)); stopping = true; }
        else {
            if (!d_heard) a->busy = true;
            late += a->busy; in_a_row = a->busy ? in_a_row + 1 : 0;
            if (!a->busy) d_say(a, L"");
        }
        if (to_check) drows_make();
        if (job == D_ONE) d_over(); else d_next();
    } else if (!strcmp(o, "write-released") && job == D_SAVE && a) {
        const wchar_t *some = untagged_n ? F(L"%d song%ls couldn't be changed. %ls", untagged_n, untagged_n == 1 ? L"" : L"s", untagged) : L"";
        if (ok) {
            if (!saved_n++) while (ngone) free(gone_in[--ngone].key);   /* only the last go can be undone */
            undoable_add(a->key, d_name(a));
            a->saved = a->got->saved = answers_new = true;
            d_say(a, some);
        } else if (!strcmp(why, "stopped")) stopping = true;
        else {
            failed_n++;
            no_room = !strcmp(why, "no-room");
            d_say(a, no_room ? L"There isn't enough room on the disk." : !strcmp(why, "no-date") ? L"That date can't be right. It must be from 1860 to next year." : !strcmp(why, "no-format") ? L"This kind of file can't keep the date."
                : some[0] ? some : !strcmp(why, "not-moved") ? L"The files couldn't be changed. Is the disk write-protected?" : reason(why));
        }
        d_next();
    } else if (!strcmp(o, "undo") && job == D_UNDO) {
        if (ok && repairing) {
            unfinished = repairing = false;
            all_anew();   /* it may have been a cover */
            if (cut_key) d_touch(cut_key); else library_look(LOOK_CHANGED);
            go_on_undo = !stopping && (ngone || cut_key);
            d_over();
        } else if (ok && nothing_there) { d_forget(); d_over(); }
        else if (ok) {
            void **v = map_at(&answers, gone_in[--ngone].key, false);
            first_out *g = v ? *v : NULL;
            if (g) { g->saved = false; g->on = answers_new = true; }   /* ready to be saved again */
            d_touch(gone_in[ngone].key);
            free(gone_in[ngone].key);
            d_next();
        } else {
            if (!strcmp(why, "stopped")) stopping = true;
            else {
                wchar_t more[200];
                lstrcpynW(more, note[0] ? note : strcmp(why, "not-moved") ? reason(why) : L"", N(more));
                if (!repairing && ngone && gone_in[ngone - 1].title[0]) swprintf(note, N(note), L"Undo didn't work for \u201c%.80ls\u201d, and stopped there. %.180ls", gone_in[ngone - 1].title, more);
                else swprintf(note, N(note), L"Undo didn't work. %.200ls", more);
            }
            repairing = false;
            d_over();
        }
    }
}
static void dates_hear(answer *a)
{
    char **f = a->f;
    int n = a->n;
    if (a->own) return;
    if (!strcmp(f[0], "done") || !strcmp(f[0], "failed")) d_ended(f, n);
    else if (!strcmp(f[0], "at") && n > 3) { if (loading && !strcmp(f[1], "songs")) swprintf(count, N(count), L"%.20ls of %.20ls songs read", W(f[2]), W(f[3])); }
    else if (!strcmp(f[0], "unfinished")) unfinished = true;
    else if (!strcmp(f[0], "dated") && n > 7 && loading && nds_coming < MOST_ALBUMS) {
        char u[4000], q[2000];
        const char *cut = strrchr(f[7], '/');
        bool untitled = !strcmp(f[3], "no-title"), none = untitled || !strcmp(f[3], "none"), has = !strcmp(f[3], "have");
        snprintf(u, sizeof u, "%.2200s\x1f%.800s\x1f%.800s", f[7], f[6], f[5]);
        void **v = map_at(&answers, u, false);
        first_out *g = v ? *v : NULL;
        if (g && !g->saved && (has || strcmp(g->year, f[2]))) { answer_drop(v, ds, nds); g = NULL; answers_new = true; }   /* it has a date from elsewhere, or is another edition now */
        if (!none) { have += has; cannot += !has; cut_have |= has && cut_key && !strcmp(cut_key, u); return; }
        if (g) g->saved = false;   /* it was, but isn't any more */
        if (nds_coming % 256 == 0) { dated *p = realloc(ds_coming, (size_t)(nds_coming + 256) * sizeof *p); if (!p) return; ds_coming = p; }
        dated *b = &ds_coming[nds_coming];
        *b = (dated){ .number = atoi(f[1]), .folder = _strdup(f[7]), .key = _strdup(u), .untitled = untitled, .got = g };
        lstrcpynW(b->year, W(f[2]), N(b->year)); lstrcpynW(b->artist, W(f[5]), N(b->artist)); lstrcpynW(b->title, W(f[6]), N(b->title));
        snprintf(u, sizeof u, "%.900s %.900s", f[5], f[6][0] ? f[6] : cut ? cut + 1 : f[7]);
        plain_text(u, q, sizeof q);
        b->plain = _strdup(q);
        if (!b->folder || !b->key || !b->plain) abort();
        d_say(b, NULL);
        nds_coming++;
    } else if (!strcmp(f[0], "first") && n > 12) d_found(f, n);
    else if (!strcmp(f[0], "untagged") && n > 2) {   /* the one to name is one that isn't just of another kind */
        const char *cut = strrchr(f[1], '/');
        size_t l = strlen(f[1]);
        bool kind = strstr(f[2], "Tags can only be written to") != NULL;
        cut = cut ? cut + 1 : f[1];
        untagged_n++;
        if (untagged[0] && (kind || untagged_other)) return;
        untagged_other = !kind;
        if (kind) swprintf(untagged, N(untagged), L"%.100ls: This kind of file can't keep the date.", W(cut));
        else if (!strncmp(f[2], f[1], l)) swprintf(untagged, N(untagged), L"%.100ls%.180ls", W(cut), W(f[2] + l));   /* "D:/Music/03.mp3 can't be written": its name is enough */
        else swprintf(untagged, N(untagged), L"%.100ls: %.180ls", W(cut), W(f[2]));
    } else if (!strcmp(f[0], "undone") && n > 1) nothing_there = !atoi(f[1]);
    else if (!strcmp(f[0], "unmoved") && n > 1 && job == D_UNDO) lstrcpynW(note, R(f[1]), N(note));
}
static void dates_open(void)
{
    char f[LONG_PATH * 3];
    if (eng || page || is != IDLE) return;
    note[0] = 0;
    if (!folder[0]) { wcscpy(head, L"First, choose a folder"); return; }
    if (!edit_new(ARTIST, L"Artist") || !edit_new(TITLE, L"Album")) { art_free(); return; }
    if (!(eng = start_engine(false))) { wcscpy(head, L"ETA Meta didn't start"); art_free(); return; }
    answers_load();
    page = DATES; step = -1; wait_for = 0; scrolled = 0; job_at = -1; T.focus_id = 0;
    loading = true;
    wcscpy(head, L"Release Dates"); wcscpy(count, L"Reading the folder");
    ORDER("open", utf8(folder, f, sizeof f));
    enter(LOOKING);
}

static const wchar_t *R(const char *path)   /* without the music folder in front, which is the same for all */
{
    const wchar_t *w = W(path);
    size_t n = 0;
    while (folder[n] && (towlower(folder[n]) == towlower(w[n]) || (folder[n] == '\\' && w[n] == '/'))) n++;
    return n && !folder[n] && w[n] == '/' ? w + n + 1 : n && !folder[n] && w[n - 1] == '/' ? w + n : w;
}
static void addon_off(const wchar_t *why)   /* it can't be used, and nothing was changed yet: the player's own from now on */
{
    addon_old = true;
    key_close();
    finish(why, L"Nothing changes until you press Start");
    for (int i = 0; i < STEPS; i++) result[i][0] = 0;
    look_in_engine(tidy_win);
    wcscpy(note, L"The live search add-on needs an update.");
    again();
}
static void one_saved(void) { swprintf(result[step], N(result[step]), L"%d saved", ++done_n); }
static void copies_hear(const answer *a)
{
    char **f = a->f;
    if (a->n < 3 || atol(f[1]) != copies_turn || step != COVERS) return;
    if (!strcmp(f[0], "copied")) one_saved();
    else if (!strcmp(f[0], "copies")) {
        int bad = atoi(f[2]);
        if (bad) { keep_note = true; swprintf(note, N(note), L"%d cover%ls couldn't be saved beside the songs. Is the folder write-protected?", bad, bad == 1 ? L"" : L"s"); }
        ended((char *[]){ "done", "copies" }, 2);
    } else if (a->n > 4) {
        item *i = item_of(-1 - nitems, true);
        if (!i) return;
        if (!(i->song = _strdup(f[2]))) abort();
        i->changed = a->changed;
        lstrcpynW(i->head, W(f[3]), N(i->head)); lstrcpynW(i->sub, W(f[4]), N(i->sub));
    }
}
static void hear(answer *a)
{
    char **f = a->f;
    int n = a->n;
    if (!eng) return;
    if (!greeted && !a->own) {
        greeted = true;
        if (n > 1 && !strcmp(f[0], "eta-meta") && !strcmp(f[1], "1")) {
            if (is == LOOKING && step_online(step) && !page && !stopping) step_order();
            return;
        }
        if (addon_runs) { addon_off(n ? L"Different versions" : L"ETA Meta stopped"); return; }
        if (n) { finish(L"Please update ETA", L"ETA Player and ETA Meta are from different versions"); return; }
    }
    if (!n && page == DATES) { finish(L"ETA Meta stopped", L"There was a problem. Open Release Dates to try again"); return; }
    if (!n && page) {
        if (is == DOING && cur < narts) new_cover(arts[cur].folder);   /* it may be there */
        finish(L"ETA Meta stopped", L"There was a problem. Open Album Art to try again");
        return;
    }
    if (!n) { finish(L"ETA Meta stopped", L"There was a problem. Press Start to try again"); return; }
    if (page == DATES) dates_hear(a);
    else if (page) { art_hear(a); search_at_once(); }
    else if (a->own) copies_hear(a);
    else if (!strcmp(f[0], "unfinished")) { finish(L"First, press Undo", L""); lstrcpynW(note, UNFINISHED, N(note)); return; }
    else if (!strcmp(f[0], "at") && n > 3) swprintf(count, N(count), L"%ls%ls of %ls %ls", archive_at, W(f[2]), W(f[3]), !strcmp(f[1], "archives") ? L"archives" : !strcmp(f[1], "files") ? L"files" : !strcmp(f[1], "folders") ? L"folders checked" : !strcmp(f[1], "written") ? L"songs written" : !strcmp(f[1], "songs") ? L"songs read" : !strcmp(f[1], "moved") ? L"files moved" : !strcmp(f[1], "albums") ? L"albums checked" : L"songs compared");
    else if (!strcmp(f[0], "looks") && n > 3) swprintf(count, N(count), L"%ls of %ls albums", W(f[2]), W(f[3]));
    else if (!strcmp(f[0], "again") && n > 1) swprintf(count, N(count), L"MusicBrainz is busy. Trying %.20ls again\u2026", W(f[1]));   /* as many albums, after a wait */
    else if (!strcmp(f[0], "twice") && n > 5) {
        item *i = item_of(atoi(f[1]), true);
        if (i) {
            bool guess = n > 6 && !strcmp(f[6], "quick");   /* a quick scan: only the start and the end were compared; not ticked beforehand */
            i->songs = atoi(f[2]); i->bytes = atof(f[3]); lstrcpynW(i->head, R(f[4]), N(i->head)); i->doubt = guess; i->on = !guess;
            swprintf(i->sub, N(i->sub), L"%ls%d song%ls, %.1f MB. Stays in %.400ls", guess ? L"Probably the same: only the start and the end were compared. " : L"", i->songs, i->songs == 1 ? L"" : L"s", i->bytes / 1e6, R(f[5]));
        }
    } else if (!strcmp(f[0], "merge") && n > 6) {
        item *i = item_of(atoi(f[1]), true);
        if (i) {
            i->songs = atoi(f[2]); i->doubt = f[3][0]; i->on = !i->doubt;   /* two editions, perhaps: the user has to tick it */
            swprintf(i->head, N(i->head), L"%.140ls, %.140ls", W(f[5]), W(f[4]));
            swprintf(i->sub, N(i->sub), L"%ls%d file%ls to %.400ls", i->doubt ? strstr(f[3], "years") ? L"Check this one: the years differ. " : L"Check this one: the folder names differ. " : L"", i->songs, i->songs == 1 ? L"" : L"s", R(f[6]));
        }
    } else if (!strcmp(f[0], "archive") && n > 7) {
        bool can = !strcmp(f[2], "can"), over = !strcmp(f[2], "left-over");
        int k = atoi(f[3]), there = atoi(f[4]);
        closed += !strcmp(f[2], "closed");
        item *i = can || over ? item_of(atoi(f[1]), true) : NULL;
        if (i) {
            i->songs = 1;
            lstrcpynW(i->head, R(f[7]), N(i->head));
            if (over) wcscpy(i->sub, L"You already have all its songs. Only the .zip file moves");
            else swprintf(i->sub, N(i->sub), L"%ls%.1f MB%ls%ls", k ? F(L"%d song%ls, ", k, k == 1 ? L"" : L"s") : L"", atof(f[6]) / 1e6, there ? F(L", %d songs are already there", there) : L"", atoi(f[5]) ? L", with .zip files inside" : L"");
        }
    } else if (!strcmp(f[0], "unpacking") && n > 2) { swprintf(archive_at, N(archive_at), L"Archive %ls of %ls: ", W(f[1]), W(f[2]));
    } else if (!strcmp(f[0], "unpacked") && n > 1) { moved_any = moved_last = true; swprintf(result[step], N(result[step]), L"%d unpacked", ++done_n);
    } else if (!strcmp(f[0], "not-unpacked") && n > 3) { keep_note = true; lstrcpynW(note, W(f[3]), N(note)); if (!done_n) wcscpy(result[step], L"Not unpacked");
    } else if (!strcmp(f[0], "fix") && n > 7) {
        item *i = item_of(atoi(f[1]), true);
        if (i) {
            i->songs = atoi(f[2]); i->folder = _strdup(f[7]);
            bool sure = !strcmp(f[4], "renumbered");   /* the same songs at MusicBrainz, or the files' names agree with it */
            i->doubt = f[4][0] && !sure; i->on = !i->doubt;
            swprintf(i->head, N(i->head), L"%.140ls, %.140ls", W(f[6]), W(f[5]));
            swprintf(i->sub, N(i->sub), L"%ls%d of %ls songs, in %.400ls", sure ? L"MusicBrainz has these songs with other numbers. " : !i->doubt ? L"" : !strcmp(f[4], "renumbered names") ? L"Check this one: the file names have other numbers. " : L"Check this one: not every song matches. ", i->songs, W(f[3]), R(f[7]));
        }
    } else if (!strcmp(f[0], "tag") && n > 7) {
        item *of = item_of(atoi(f[1]), false);
        int under = of ? (int)(of - items) + 1 : 0;
        item *i = under ? item_of(-1 - nitems, true) : NULL;
        const char *cut = strrchr(f[2], '/');
        if (i) {
            i->under = under; i->on = false;
            lstrcpynW(i->head, W(cut ? cut + 1 : f[2]), N(i->head));
            size_t k = 0;
            for (int j = 3; j < 6; j++) if (f[j][0]) k += (size_t)swprintf(i->sub + k, N(i->sub) - k, L"%ls%ls \u201c%.150ls\u201d", k ? L", " : L"", j == 3 ? L"title" : j == 4 ? L"artist" : L"album", W(f[j]));
            for (int j = 6; j < 8; j++) if (atoi(f[j])) k += (size_t)swprintf(i->sub + k, N(i->sub) - k, L"%ls%ls %d", k ? L", " : L"", j == 6 ? L"number" : L"year", atoi(f[j])) + (j == 6 && n > 8 && atoi(f[8]) ? (size_t)swprintf(i->sub + wcslen(i->sub), N(i->sub) - wcslen(i->sub), L" instead of %d", atoi(f[8])) : 0);
        }
    } else if (!strcmp(f[0], "wrote") && n > 1) { moved_any = true; for (int i = 0; i < nitems; i++) if (items[i].on && items[i].folder) new_cover(items[i].folder); swprintf(result[step], N(result[step]), step == REST ? L"%d put right" : L"%d written", done_n += atoi(f[1]));
    } else if (!strcmp(f[0], "untagged") && n > 2) { const char *cut = strrchr(f[1], '/'); keep_note = true; swprintf(note, N(note), L"%.100ls was not changed: %.150ls", W(cut ? cut + 1 : f[1]), W(f[2]));
    } else if (!strcmp(f[0], "place") && n > 5) {
        item *i = item_of(atoi(f[1]), true);
        if (i) {
            int k = atoi(f[3]);
            wchar_t from[300];
            i->songs = 1;
            lstrcpynW(from, R(f[4]), N(from));
            if (!strncmp(f[2], "stray", 5) && n > 8) {   /* album artist title, and whether the album is here */
                const char *cut = strrchr(f[5], '/');
                wchar_t song[300], *dot;
                lstrcpynW(song, W(cut ? cut + 1 : f[5]), N(song));
                if ((dot = wcsrchr(song, '.'))) *dot = 0;
                i->doubt = !strcmp(f[2], "stray-mix"); i->on = !i->doubt;
                swprintf(i->head, N(i->head), L"%.120ls, to %.80ls, %.80ls", song, W(f[8]), W(f[7]));
                swprintf(i->sub, N(i->sub), L"%ls%ls. Its tags and MusicBrainz agree. It is now %ls", i->doubt ? L"Check this one: it is part of a mix. " : L"", !strcmp(f[6], "joins") ? L"This album lacks it" : L"A new album", from);
            } else if (!strcmp(f[2], "album")) { lstrcpynW(i->head, R(f[5]), N(i->head)); swprintf(i->sub, N(i->sub), L"%d song%ls, now in %ls", k, k == 1 ? L"" : L"s", from); }
            else { wcscpy(i->head, from); swprintf(i->sub, N(i->sub), L"%lsto %.300ls", !strcmp(f[2], "aside") ? L"Its tags don't say where it belongs. Moves, for you to check, " : !strcmp(f[2], "archive") ? L"It is not in an album's folder. Moves " : !strcmp(f[2], "cover") ? L"Its album is not here. Moves " : L"", R(f[5])); }
        }
    } else if (!strcmp(f[0], "album") && n > 6 && !strcmp(f[2], "open")) {
        const char *cut = strrchr(f[6], '/');
        item *i = item_of(atoi(f[1]), true);
        if (i) { lstrcpynW(i->head, W(f[5][0] ? f[5] : cut ? cut + 1 : f[6]), N(i->head)); lstrcpynW(i->sub, W(f[4]), N(i->sub)); }
    } else if (!strcmp(f[0], "found") && a->body) {
        item *i = item_of(atoi(f[1]), false);
        if (i) { free(i->pic); i->pic = a->body; i->size = a->size; a->body = NULL; if (i->bmp) ID2D1Bitmap_Release(i->bmp); i->bmp = NULL; }
    } else if (!strcmp(f[0], "moved") && n > 1) swprintf(result[step], N(result[step]), step == REST ? L"%d put right" : L"%d moved", done_n += atoi(f[1]));
    else if (!strcmp(f[0], "saved")) { if (n > 2) new_cover(f[2]); one_saved(); }
    else if (!strcmp(f[0], "unmoved") && n > 1) lstrcpynW(note, W(f[1]), N(note));
    else if (!strcmp(f[0], "undone") && n > 1) { if (atoi(f[1])) swprintf(count, N(count), L"%ls files moved back", W(f[1])); else wcscpy(count, L"There was nothing to undo"); }
    else if (!strcmp(f[0], "done") || !strcmp(f[0], "failed")) ended(f, n);
    again();
}

/* ---- drawing ---- */

static ID2D1Bitmap *disc[CD_LAYERS];
static unsigned disc_target;
static void discs_free(void) { for (int i = 0; i < CD_LAYERS; i++) { if (disc[i]) ID2D1Bitmap_Release(disc[i]); disc[i] = NULL; } }
static void cd(view *v, float x, float y, float r)
{
    enum { SIDE = 512 };
    if (!disc[0] || disc_target != v->target) {
        D2D1_BITMAP_PROPERTIES p = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96, 96 };
        uint8_t *px = malloc(SIDE * SIDE * 4);
        discs_free();
        disc_target = v->target;
        for (int i = 0; px && i < CD_LAYERS; i++) { cd_draw(px, SIDE, (cd_layer)i); ID2D1RenderTarget_CreateBitmap(v->t, ((D2D1_SIZE_U){ SIDE, SIDE }), px, SIDE * 4, &p, &disc[i]); }
        free(px);
    }
    float a = (float)fmod(turned + (turns() && !still ? (now_s() - turning_since) * 150 : 0), 360) * 3.14159265f / 180, c = cosf(a), s = sinf(a), h = r / CD_PART;
    D2D1_RECT_F to = { x - h, y - h, x + h, y + h };
    D2D1_MATRIX_3X2_F was, turn = { ._11 = c, ._12 = s, ._21 = -s, ._22 = c, ._31 = x - c * x + s * y, ._32 = y - s * x - c * y };
    ID2D1RenderTarget_GetTransform(v->t, &was);
    for (int i = 0; i < CD_LAYERS; i++) if (disc[i]) {
        if (i == CD_DISC) ID2D1RenderTarget_SetTransform(v->t, &turn);
        ID2D1RenderTarget_DrawBitmap(v->t, disc[i], &to, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, NULL);
        ID2D1RenderTarget_SetTransform(v->t, &was);
    }
}
static void button(view *v, box b, int id, const wchar_t *name, bool main_)
{
    spot_add(v, b, id, 0, ROLE_BUTTON, name);
    float h = is_down(v, id, 0) ? 0.1f : is_hot(v, id, 0) ? 0.05f : 0;
    round_box(v, b, b.h / 2, main_ ? mix(rgba(0.2f, 0.48f, 0.95f, 1), grey(0, 1), h * 2) : fg(0.1f + h));
    text(v, b, name, 13, MEDIUM, CENTRE, main_ ? grey(1, 1) : fg(1));
}
static void button_if(view *v, box b, int id, const wchar_t *name, bool main_, bool can)
{
    if (can) { button(v, b, id, name, main_); return; }
    spot_add(v, b, id, 0, ROLE_BUTTON, name)->off = true;
    round_box(v, b, b.h / 2, fg(0.06f));
    text(v, b, name, 13, MEDIUM, CENTRE, fg(0.4f));
}
static ink warn(void) { return rgba(dark ? 1 : 0.6f, dark ? 0.75f : 0.35f, dark ? 0.3f : 0, 1); }
static void tick(view *v, float x, float y, bool yes)
{
    round_box(v, at(x, y, 18, 18), 5, yes ? rgba(0.2f, 0.48f, 0.95f, 1) : fg(0.12f));
    if (yes) icon(v, x + 9, y + 9, 0xE73E, 11, grey(1, 1)); else round_line(v, at(x, y, 18, 18), 5, 1, fg(0.35f));
}
static ID2D1Bitmap *bitmap_of(view *v, item *i)   /* of this window's own: draw.c's are found by a song's path */
{
    enum { SIDE = 320 };
    if (i->bmp && i->target == v->target) return i->bmp;
    if (i->bmp) ID2D1Bitmap_Release(i->bmp);
    i->bmp = NULL; i->target = v->target;
    IWICImagingFactory *f = NULL; IWICStream *s = NULL; IWICBitmapDecoder *d = NULL; IWICBitmapFrameDecode *fr = NULL; IWICBitmapScaler *sc = NULL; IWICFormatConverter *cv = NULL;
    UINT w = 0, h = 0;
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f)) && SUCCEEDED(IWICImagingFactory_CreateStream(f, &s))
        && SUCCEEDED(IWICStream_InitializeFromMemory(s, i->pic, (DWORD)i->size)) && SUCCEEDED(IWICImagingFactory_CreateDecoderFromStream(f, (IStream *)s, NULL, WICDecodeMetadataCacheOnDemand, &d))
        && SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &fr)) && SUCCEEDED(IWICBitmapFrameDecode_GetSize(fr, &w, &h)) && w && h && (double)w * h <= 50e6
        && SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(f, &sc)) && SUCCEEDED(IWICBitmapScaler_Initialize(sc, (IWICBitmapSource *)fr, SIDE, SIDE, WICBitmapInterpolationModeFant))
        && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(f, &cv)) && SUCCEEDED(IWICFormatConverter_Initialize(cv, (IWICBitmapSource *)sc, &GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom)))
        ID2D1RenderTarget_CreateBitmapFromWicBitmap(v->t, (IWICBitmapSource *)cv, NULL, &i->bmp);
    if (cv) IWICFormatConverter_Release(cv);
    if (sc) IWICBitmapScaler_Release(sc);
    if (fr) IWICBitmapFrameDecode_Release(fr);
    if (d) IWICBitmapDecoder_Release(d);
    if (s) IWICStream_Release(s);
    if (f) IWICImagingFactory_Release(f);
    return i->bmp;
}
static void bend(ID2D1GeometrySink *s, float cx, float cy, float r, float from, float to)   /* part of a circle, as curves of at most a quarter each */
{
    int n = (int)ceilf((to - from) / 90);
    float d = (to - from) / (float)n * 3.14159265f / 180, a = from * 3.14159265f / 180, k = 4.0f / 3 * tanf(d / 4) * r;
    for (int i = 0; i < n; i++, a += d) {
        float b = a + d;
        D2D1_BEZIER_SEGMENT z = { { cx + r * cosf(a) - k * sinf(a), cy + r * sinf(a) + k * cosf(a) }, { cx + r * cosf(b) + k * sinf(b), cy + r * sinf(b) - k * cosf(b) }, { cx + r * cosf(b), cy + r * sinf(b) } };
        ID2D1GeometrySink_AddBezier(s, &z);
    }
}
static void strokes(view *v, float x, float y, float size, const char *p, float wide, ink c)   /* one string of steps.h */
{
    ID2D1Factory *f;
    ID2D1PathGeometry *g = NULL;
    ID2D1GeometrySink *s = NULL;
    ID2D1StrokeStyle *round = NULL;
    D2D1_STROKE_STYLE_PROPERTIES how = { D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND, 10, D2D1_DASH_STYLE_SOLID, 0 };
    float k = size / 48;
    bool in = false;
    if (!*p) return;
    ID2D1RenderTarget_GetFactory(v->t, &f);
    if (SUCCEEDED(ID2D1Factory_CreatePathGeometry(f, &g)) && SUCCEEDED(ID2D1PathGeometry_Open(g, &s))) {
        while (*p) {
            char what = *p++, *e;
            float a[6] = { 0 };
            for (int i = 0; i < 6 && (strtof(p, &e), e != p); i++) { a[i] = strtof(p, &e) * k; p = e; }
            while (*p == ' ') p++;
            D2D1_POINT_2F to = { x + a[0], y + a[1] };
            if (what == 'A') to = (D2D1_POINT_2F){ to.x + a[2] * cosf(a[3] / k * 3.14159265f / 180), to.y + a[2] * sinf(a[3] / k * 3.14159265f / 180) }; else if (what == 'O') to.x += a[2];
            if (what == 'M' || what == 'O' || what == 'A') { if (in) ID2D1GeometrySink_EndFigure(s, D2D1_FIGURE_END_OPEN); ID2D1GeometrySink_BeginFigure(s, to, D2D1_FIGURE_BEGIN_HOLLOW); in = true; }
            if (what == 'L') ID2D1GeometrySink_AddLine(s, to);
            if (what == 'C') { D2D1_BEZIER_SEGMENT z = { to, { x + a[2], y + a[3] }, { x + a[4], y + a[5] } }; ID2D1GeometrySink_AddBezier(s, &z); }
            if (what == 'O') bend(s, x + a[0], y + a[1], a[2], 0, 360);
            if (what == 'A') bend(s, x + a[0], y + a[1], a[2], a[3] / k, a[4] / k);
            if (what == 'Z' || what == 'O') { ID2D1GeometrySink_EndFigure(s, D2D1_FIGURE_END_CLOSED); in = false; }
        }
        if (in) ID2D1GeometrySink_EndFigure(s, D2D1_FIGURE_END_OPEN);
        if (SUCCEEDED(ID2D1GeometrySink_Close(s)) && SUCCEEDED(ID2D1Factory_CreateStrokeStyle(f, &how, NULL, 0, &round))) {
            ID2D1SolidColorBrush_SetColor(v->b, &c);
            ID2D1RenderTarget_DrawGeometry(v->t, (ID2D1Geometry *)g, (ID2D1Brush *)v->b, wide * k, round);
        }
    }
    if (round) ID2D1StrokeStyle_Release(round);
    if (s) ID2D1GeometrySink_Release(s);
    if (g) ID2D1PathGeometry_Release(g);
    ID2D1Factory_Release(f);
}
static void step_icon_at(view *v, float x, float y, float size, const step_icon *i, float a)
{
    ink line = dark ? rgba(0.78f, 0.76f, 0.96f, a) : rgba(0.18f, 0.165f, 0.43f, a), faint = line, gold = dark ? rgba(0.91f, 0.785f, 0.447f, a) : rgba(0.79f, 0.635f, 0.247f, a);
    faint.a *= 0.7f;
    strokes(v, x, y, size, i->line, 2.6f, line); strokes(v, x, y, size, i->faint, 2.6f, faint); strokes(v, x, y, size, i->gold, 3, gold);
}
static ink key_back(void) { return mix(wash(), rgba(1, 1, 1, 1), dark ? 0.12f : 0.45f); }
static void edit_draw(view *v, box f, int id, const wchar_t *name, HWND e)   /* a text field in this box */
{
    static HFONT font;
    static float font_k;
    float k = v->dpi / 96;
    spot_add(v, f, id, 0, ROLE_BUTTON, name);
    round_box(v, f, 8, key_back());
    round_line(v, f, 8, 1, fg(0.2f));
    if (!e) return;
    if (font_k != k) {
        HFONT was = font;
        font = CreateFontW(-(int)(14 * k + 0.5f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        font_k = k;
        SendMessageW(e, WM_SETFONT, (WPARAM)font, FALSE);
        if (was) DeleteObject(was);
    } else if ((HFONT)SendMessageW(e, WM_GETFONT, 0, 0) != font) SendMessageW(e, WM_SETFONT, (WPARAM)font, FALSE);
    RECT was, want = { (LONG)((f.x + 12) * k), (LONG)((f.y + f.h / 2 - 10) * k), (LONG)((f.x + f.w - 12) * k), (LONG)((f.y + f.h / 2 + 11) * k) };
    GetWindowRect(e, &was);
    MapWindowPoints(NULL, tidy_win, (POINT *)&was, 2);
    if (memcmp(&was, &want, sizeof was) || !IsWindowVisible(e)) SetWindowPos(e, HWND_TOP, want.left, want.top, want.right - want.left, want.bottom - want.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}
static const step_icon ART_ICON = { "art", "M 10 7 L 18 7 C 19.7 7 21 8.3 21 10 L 21 18 C 21 19.7 19.7 21 18 21 L 10 21 C 8.3 21 7 19.7 7 18 L 7 10 C 7 8.3 8.3 7 10 7 Z M 10 27 L 18 27 C 19.7 27 21 28.3 21 30 L 21 38 C 21 39.7 19.7 41 18 41 L 10 41 C 8.3 41 7 39.7 7 38 L 7 30 C 7 28.3 8.3 27 10 27 Z M 30 7 L 38 7 C 39.7 7 41 8.3 41 10 L 41 18 C 41 19.7 39.7 21 38 21 L 30 21 C 28.3 21 27 19.7 27 18 L 27 10 C 27 8.3 28.3 7 30 7 Z", "",
    "M 30 27 L 38 27 C 39.7 27 41 28.3 41 30 L 41 38 C 41 39.7 39.7 41 38 41 L 30 41 C 28.3 41 27 39.7 27 38 L 27 30 C 27 28.3 28.3 27 30 27 Z" };   /* four covers, and the one that was picked */
static const step_icon DATES_ICON = { "dates", "M 12 11 L 36 11 C 38.8 11 41 13.2 41 16 L 41 36 C 41 38.8 38.8 41 36 41 L 12 41 C 9.2 41 7 38.8 7 36 L 7 16 C 7 13.2 9.2 11 12 11 Z M 16 7 L 16 14 M 32 7 L 32 14", "M 7 20 L 41 20", "O 24 30.5 5" };   /* a calendar with one day marked */
static void opens(view *v, box r, const step_icon *i, const wchar_t *name, const wchar_t *about, int id)   /* a screen of its own */
{
    step_icon_at(v, r.x + 54, r.y + r.h / 2 - 16, 32, i, 1);
    text(v, at(r.x + 100, r.y + r.h / 2 - 19, r.w - 186, 20), name, 14, SEMIBOLD, LEFT, fg(1));
    text(v, at(r.x + 100, r.y + r.h / 2, r.w - 186, 18), about, 12, REGULAR, LEFT, fg(0.65f));
    button(v, at(r.x + r.w - 78, r.y + r.h / 2 - 14, 70, 28), id, L"Open", false);
    swprintf(v->spots[v->nspots - 1].name, N(v->spots->name), L"Open %ls", name);
}
static void switches(view *v, box b)
{
    bool dates_too = knows_dates && tidy_online();
    float each = dates_too ? fminf(52, (b.h - 112) / (STEPS + 2)) : 52, mid = each / 2;   /* closer together in a small window */
    int k = 0;
    for (int i = 0; i < STEPS; i++) if (step_there(i)) {
        box r = { b.x, b.y + each * (float)k++, b.w, each };
        bool now = step == i && is != IDLE;
        spot *s = spot_add(v, r, T_SWITCH, i, ROLE_CHECK, now || !result[i][0] ? STEP[i].name : F(L"%ls, %ls", STEP[i].name, result[i]));
        s->on = on[i];
        if (is_hot(v, T_SWITCH, i)) round_box(v, inset(r, 1), 8, fg(0.05f));
        switch_box(v, r.x + 8, r.y + mid - 10, on[i]);
        step_icon_at(v, r.x + 54, r.y + mid - 16, 32, &STEP_ICON[i == REST ? SORT : i], on[i] ? 1 : 0.45f);
        text(v, at(r.x + 100, r.y + mid - 19, r.w - 220, 20), STEP[i].name, 14, SEMIBOLD, LEFT, fg(1));
        text(v, at(r.x + 100, r.y + mid, r.w - 108, 18), STEP[i].about, 12, REGULAR, LEFT, fg(0.65f));
        text(v, at(r.x + r.w - 128, r.y + mid - 19, 120, 20), now ? L"Looking\u2026" : result[i], 12, REGULAR, RIGHT, fg(0.6f));
    }
    if (is != IDLE) return;
    box r = { b.x, b.y + each * (float)k, b.w, each };
    if (tidy_there()) {
        opens(v, r, &ART_ICON, L"Album Art", L"Choose or replace a cover", T_ART);
        if (dates_too) { r.y += each; opens(v, r, &DATES_ICON, L"Release Dates", L"When albums first came out", T_DATES); }
        if (tidy_online()) button(v, at(b.x + 100, r.y + each + 8, 118, 28), T_KEY, L"Discogs Key\u2026", false);
    }
    if (tidy_online()) para(v, b.x + 100, r.y + each + 44, b.w - 108, L"Fix tags, Covers and To Be Sorted search MusicBrainz. Release Dates also asks Discogs if you add a key. They send only the names of artists and albums, never your music files.", 12, REGULAR, LEFT, 4, fg(0.65f));
}
static float discogs_says(view *v, float x, float y, float w)   /* how high it is; v NULL: only that */
{
    return para(v, x, y, w, L"This application uses Discogs\u2019 API but is not affiliated with, sponsored or endorsed by Discogs. \u2018Discogs\u2019 is a trademark of Zink Media, LLC.", 11, REGULAR, LEFT, 0, fg(0.65f));
}
static void key_draw(view *v, box b)
{
    static const wchar_t *const SAYS[] = { L"One moment\u2026", L"You haven't added a key yet.", L"You have a saved key. A new key replaces it.", L"The key works and is saved.", L"Discogs doesn't accept that key. Nothing was changed.", L"The key is saved, but Discogs can't be reached now to check it.", L"That didn't work. Please try again." };
    float x = b.x + 8, w = fminf(b.w - 16, 460), y = b.y;
    bool bad = key_is == K_REFUSED || key_is == K_FAILED;
    text(v, at(x, y, w, 24), L"Discogs key", 16, SEMIBOLD, LEFT, fg(1));
    para(v, x, y + 30, w, L"Release Dates also asks Discogs when an album first came out. It is free, but you need your own key.", 13, REGULAR, LEFT, 2, fg(0.75f));
    text(v, at(x, y + 84, w, 20), L"1.  Sign in at Discogs and press \u201cGenerate new token\u201d.", 13, MEDIUM, LEFT, fg(1));
    button(v, at(x, y + 110, 150, 28), T_KEY_WEB, L"Open discogs.com", false);
    text(v, at(x, y + 156, w, 20), L"2.  Copy the token and paste it here.", 13, MEDIUM, LEFT, fg(1));
    edit_draw(v, at(x, y + 182, w, 34), T_KEY_FIELD, L"Discogs token", key_edit);
    button_if(v, at(x, y + 230, 90, 32), T_KEY_SAVE, L"Save", true, key_is != K_ASKING);
    if (key_there) button_if(v, at(x + 100, y + 230, 110, 32), T_KEY_REMOVE, L"Remove Key", false, key_is != K_ASKING);
    button(v, at(x + w - 80, y + 230, 80, 32), T_KEY_BACK, L"Back", false);
    text(v, at(x, y + 276, w, 20), SAYS[key_is], 13, MEDIUM, LEFT, bad ? warn() : fg(1));
    para(v, x, y + 304, w, L"Windows saves the key with your other passwords. ETA sends it only to Discogs.", 12, REGULAR, LEFT, 2, fg(0.6f));
    discogs_says(v, x, y + 346, w);
}
static void review(view *v, box b)
{
    int ticked = 0, files = 0, rows = 0, inside_ = 0;
    bool pics = step == COVERS;
    for (int i = 0; i < nitems; i++) inside_ += items[i].song != NULL;
    for (int i = 0; i < nitems; i++) if (items[i].under) continue; else if (rows++, items[i].on) { ticked++; files += items[i].songs; }
    const wchar_t *say = pics ? F(L"%d cover%ls found%ls. Clear the ones that are wrong.", nitems, nitems == 1 ? L"" : L"s", inside_ ? F(L", %d of them inside the songs", inside_) : L"") : step == FIX ? L"This adds only what is missing. It keeps the originals." : step == UNPACK ? L"The music goes to Unsorted/Unpacked. You can sort it next." : step == DOUBLES ? L"You have two copies of these. Nothing is deleted." : step == MERGE ? L"These folders hold parts of one album. Nothing is overwritten." : renumbers() ? L"The track numbers of these albums look wrong. The old tags are kept." : step == REST ? L"These songs lost their album. Nothing is overwritten." : part == 0 ? L"Each album moves to its artist's folder. Nothing is overwritten." : part == 1 ? L"The albums of these covers are in another folder" : L"These folders have no music. They move to Unsorted.";
    if (text_width(say, 14, SEMIBOLD) < b.w - 130) text(v, at(b.x + 8, b.y, b.w - 130, 24), say, 14, SEMIBOLD, LEFT, fg(1));
    else para(v, b.x + 8, b.y - 6, b.w - 130, say, 14, SEMIBOLD, LEFT, 2, fg(1));
    button(v, at(b.x + b.w - 108, b.y, 100, 24), T_ALL, ticked == rows ? L"Clear All" : L"Select All", false);
    box l = { b.x, b.y + 32, b.w, b.h - 32 - 44 };
    int across = pics ? (int)fmaxf(1, (l.w - 14) / 132) : 1;
    float each = pics ? 172 : 48;
    clip_push(v, l);
    for (int i = 0; i < nitems; i++) {
        item *t = &items[i];
        float y = l.y + each * (float)(i / across) - scrolled;
        if (y > l.y + l.h || y + each < l.y) continue;
        box r = pics ? at(l.x + 4 + 132 * (float)(i % across), y, 128, each - 4) : at(l.x, y, l.w - 14, each - 2);
        if (t->under) {   /* narrower, and in the shade when its folder isn't ticked */
            float a = items[t->under - 1].on ? 1 : 0.5f;
            fill(v, at(r.x + 46, r.y + 2, 2, r.h - 4), fg(0.15f));
            text(v, at(r.x + 60, r.y + 5, r.w - 68, 19), t->head, 12, REGULAR, LEFT, fg(0.85f * a));
            text(v, at(r.x + 60, r.y + 22, r.w - 68, 18), t->sub, 12, REGULAR, LEFT, fg(0.6f * a));
            continue;
        }
        spot *s = spot_add(v, r, T_TICK, i, ROLE_CHECK, t->head);
        s->on = t->on;
        lstrcpynW(s->tip, t->sub, N(s->tip));
        if (is_hot(v, T_TICK, i)) round_box(v, r, 8, fg(0.07f));
        if (pics) {
            box p = { r.x + 6, r.y + 6, 116, 116 };
            ID2D1Bitmap *m = t->song ? NULL : bitmap_of(v, t);
            picture *own = t->song ? cover(t->song, t->changed, false, NULL) : NULL;
            D2D1_RECT_F to = { p.x, p.y, p.x + p.w, p.y + p.h };
            fill(v, p, fg(0.1f));
            if (own) draw_picture(v, own, p, t->on ? 1 : 0.35f);
            if (m) ID2D1RenderTarget_DrawBitmap(v->t, m, &to, t->on ? 1 : 0.35f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, NULL);
            tick(v, p.x + p.w - 22, p.y + 4, t->on);
            text(v, at(r.x + 6, r.y + 126, 116, 18), t->head, 12, MEDIUM, LEFT, fg(1));
            text(v, at(r.x + 6, r.y + 143, 116, 18), t->sub, 11, REGULAR, LEFT, fg(0.6f));
        } else {
            tick(v, r.x + 8, r.y + 14, t->on);
            text(v, at(r.x + 38, r.y + 5, r.w - 46, 19), t->head, 13, MEDIUM, LEFT, fg(1));
            text(v, at(r.x + 38, r.y + 23, r.w - 46, 18), t->sub, 12, REGULAR, LEFT, t->doubt ? warn() : fg(0.6f));
        }
    }
    clip_pop(v);
    scroll_bar(v, at(l.x + l.w - 10, l.y, 10, l.h), &scrolled, all_high = each * ceilf((float)nitems / (float)across), T_SCROLL);
    if (is != REVIEW) return;
    float y = b.y + b.h - 34;
    button(v, at(b.x + b.w - 208, y, 200, 34), ticked ? T_DO : T_SKIP, !ticked ? L"Go On" : pics ? F(L"Save %d Cover%ls", ticked, ticked == 1 ? L"" : L"s") : step == UNPACK ? F(L"Unpack %d", ticked) : step == FIX || renumbers() ? F(L"Write %d Song%ls", files, files == 1 ? L"" : L"s") : step == SORT || step == REST ? F(L"Move %d", ticked) : F(L"Move %d File%ls", files, files == 1 ? L"" : L"s"), true);
    if (ticked) button(v, at(b.x + b.w - 318, y, 100, 34), T_SKIP, L"Skip", false);
}
/* ---- album art: its two pages ---- */

static void waits(view *v, box b) { fill(v, b, fg(0.1f)); icon(v, b.x + b.w / 2, b.y + b.h / 2, 0xEC4F, b.w * 0.35f, fg(0.4f)); }
static float tall = 172;   /* one album in the grid */
static void grid_draw(view *v, box b)
{
    static const wchar_t *const SHOW[] = { L"All", L"No Cover" };
    float x = b.x + 4;
    for (int i = 0; i < 2; i++) {
        box r = { x, b.y, i ? 88 : 48, 30 };
        spot *s = spot_add(v, r, T_SHOW, i, ROLE_RADIO, SHOW[i]);
        s->on = only_none == i;
        round_box(v, r, 15, s->on ? rgba(0.2f, 0.48f, 0.95f, 1) : fg(is_hot(v, T_SHOW, i) ? 0.15f : 0.1f));
        text(v, r, SHOW[i], 13, MEDIUM, CENTRE, s->on ? grey(1, 1) : fg(1));
        x += r.w + 6;
    }
    int left = uncounted(), some = choosable();
    if (!tour.on) { button_if(v, at(x + 6, b.y, 150, 30), T_PICK, left ? L"Counting pictures" : F(L"Pick Covers (%d)", some), false, !left && some && is != DOING && !loading); x += 162; }
    float w = fminf(b.x + b.w - 14 - x - 8, 240);
    edit_draw(v, at(b.x + b.w - 14 - w, b.y, w, 30), T_FIND, L"Search for an artist or album", edits[FIND]);
    if (unsorted && !scrolled && !v->ring && v->hot_id != T_ALBUM) rows_make();   /* not under the mouse, and not while the user is further down */
    box l = { b.x, b.y + 42, b.w, b.h - 42 };
    if (tour.on) {   /* Pick Covers is done */
        int chosen_ = tour_chosen();
        float y = l.y + 50;
        text(v, at(l.x, y, l.w, 30), L"Pick Covers is done", 20, SEMIBOLD, CENTRE, fg(1));
        y += 40 + para(v, l.x + 40, y + 40, l.w - 80, F(L"%d cover%ls chosen, %d skipped.", chosen_, chosen_ == 1 ? L"" : L"s", tour.n - chosen_), 13, REGULAR, CENTRE, 2, fg(0.9f));
        if (tour.none) y += 8 + para(v, l.x + 40, y + 8, l.w - 80, F(L"%d album%ls without a cover %ls no picture on this computer, so %ls in Pick Covers.%ls", tour.none, tour.none == 1 ? L"" : L"s", tour.none == 1 ? L"has" : L"have",
                                                                    tour.none == 1 ? L"it wasn't" : L"they weren't", tidy_online() ? L" Open one to search online." : L""), 12, REGULAR, CENTRE, 3, fg(0.65f));
        button_if(v, at(l.x + l.w / 2 - 154, y + 24, 140, 32), T_PREV, L"Previous", false, tour.n > 0 && is != DOING && !loading);
        button_if(v, at(l.x + l.w / 2 + 14, y + 24, 140, 32), T_END, L"Done", true, is != DOING);
        return;
    }
    across = (int)fmaxf(1, (l.w - 14) / 132);
    float wide_ = (l.w - 14) / (float)across, side = wide_ - 16;
    tall = wide_ + 40;
    scroll_bar(v, at(l.x + l.w - 10, l.y, 10, l.h), &scrolled, all_high = tall * ceilf((float)nrow / (float)across), T_SCROLL);
    int from = (int)(scrolled / tall) * across, to = ((int)((scrolled + l.h) / tall) + 1) * across;
    bool large = side * v->dpi / 96 > 176 && to - from <= 50;   /* the small ones have 160 pixels; draw.c keeps 60 large ones */
    clip_push(v, l);
    for (int i = from; i < to && i < nrow; i++) {
        art_album *a = &arts[row[i]];
        box r = { l.x + 2 + wide_ * (float)(i % across), l.y + tall * (float)(i / across) - scrolled, wide_ - 4, tall - 4 }, p = { r.x + 6, r.y + 6, side, side };
        bool none;
        spot *s = spot_add(v, r, T_ALBUM, row[i], ROLE_BUTTON, F(L"%ls, %ls%ls%ls", a->title, a->artist, a->doubt ? L", may be wrong" : a->has ? L"" : L", no cover", !a->has && a->pictures > 0 ? F(L", %d to choose from", a->pictures) : L""));
        lstrcpynW(s->tip, a->artist, N(s->tip));
        if (is_hot(v, T_ALBUM, row[i])) round_box(v, r, 8, fg(0.07f));
        if (a->has && a->seen == UNSEEN) want_song(a);
        picture *m = a->has && a->song ? cover(a->song, a->changed, large, &none) : NULL;
        if (!a->has && a->pictures > 0 && a->first && (m = cover(a->first, a->first_changed, false, NULL))) { fill(v, p, fg(0.1f)); draw_picture(v, m, p, 0.45f); }   /* faded: nobody has chosen it yet */
        else if (m) draw_picture(v, m, p, 1); else waits(v, p);
        if (a->shared && a->has && a->song && !m && none) { a->has = false; a->pictures = 0; }   /* 0, as on the Mac: nobody knows whose the pictures in a shared folder are */
        if (a->doubt) { round_box(v, at(p.x + 6, p.y + p.h - 26, 92, 20), 10, rgba(0.1f, 0.08f, 0.05f, 0.85f)); text(v, at(p.x + 6, p.y + p.h - 26, 92, 20), L"May be wrong", 11, SEMIBOLD, CENTRE, rgba(1, 0.8f, 0.35f, 1)); }
        else if (!a->has && a->pictures > 0) {   /* it has pictures to choose from */
            const wchar_t *k = F(L"%d picture%ls", a->pictures, a->pictures == 1 ? L"" : L"s");
            float kw = fminf(text_width(k, 11, SEMIBOLD) + 18, side - 12);
            round_box(v, at(p.x + 6, p.y + 6, kw, 20), 10, grey(0, 0.65f)); text(v, at(p.x + 6, p.y + 6, kw, 20), k, 11, SEMIBOLD, CENTRE, grey(1, 1));
        }
        if (tidy_online()) {
            box g = at(p.x + p.w - 32, p.y + 6, 26, 26);
            wcscpy(spot_add(v, g, T_GLASS, row[i], ROLE_BUTTON, F(L"Search MusicBrainz for the cover of %.90ls", a->title))->tip, L"Search MusicBrainz for this cover. Sends the artist and album title, never a file.");
            shadow(v, g, 13, 5, 1, 0.3f);
            round_box(v, g, 13, mix(rgba(0.2f, 0.48f, 0.95f, 1), grey(0, 1), is_hot(v, T_GLASS, row[i]) ? 0.15f : 0));
            icon(v, g.x + 13, g.y + 13, 0xE721, 12, grey(1, 1));
        }
        text(v, at(p.x, p.y + side + 4, side, 18), a->title, 12, MEDIUM, LEFT, fg(1));
        text(v, at(p.x, p.y + side + 21, side, 18), a->artist, 11, REGULAR, LEFT, fg(0.65f));
    }
    clip_pop(v);
    if (!nrow && narts) para(v, l.x + 20, l.y + 60, l.w - 40, only_none && !GetWindowTextLengthW(edits[FIND]) ? L"Every album has a cover." : L"No album fits this search.", 13, REGULAR, CENTRE, 2, fg(0.7f));
}
static void album_draw(view *v, box b)
{
    if (cur >= narts) return;
    const art_album *a = &arts[cur];
    bool busy = is == DOING || loading;
    float x = b.x + 4, w = b.w - 8, m = b.y + 46;
    static const wchar_t *const GUESSED = L"The songs' tags are incomplete, so this comes from the names of the files and the folder. Please check it.";
    bool guessed = tidy_online() && inside && inside->guessed;
    float says = guessed ? para(NULL, 0, 0, w, GUESSED, 12, REGULAR, LEFT, 3, fg(1)) + 8 : 0, more = guessed && inside->nothers ? 36 : 0;
    float low = b.y + b.h - (tidy_online() ? 92 : -8) - says - more, right = 0;   /* where the search begins */
    button_if(v, at(x, b.y, 74, 28), T_BACK, tour.on ? L"End" : L"Back", false, !busy);
    if (tour.on) {   /* Pick Covers: how far, and on */
        int k = tour.at < tour.n ? tour.pictures[tour.at] : 0;
        button_if(v, at(x + w - 74, b.y, 74, 28), T_NEXT, L"Skip", false, !busy);
        button_if(v, at(x + w - 168, b.y, 88, 28), T_PREV, L"Previous", false, !busy && tour.at > 0);
        text(v, at(x + w - 390, b.y - 3, 210, 18), F(L"Album %d of %d, %d picture%ls", tour.at + 1, tour.n, k, k == 1 ? L"" : L"s"), 12, MEDIUM, LEFT, fg(0.8f));
        round_box(v, at(x + w - 390, b.y + 20, 210, 4), 2, fg(0.2f));
        round_box(v, at(x + w - 390, b.y + 20, 210 * (float)tour.at / (float)max(tour.n, 1), 4), 2, fg(0.75f));
        right = 400;
    }
    text(v, at(x + 88, b.y - 3, w - 88 - right, 20), a->title, 15, SEMIBOLD, LEFT, fg(1));
    text(v, at(x + 88, b.y + 16, w - 88 - right, 18), a->artist[0] || !inside ? a->artist : inside->artist, 12, REGULAR, LEFT, fg(0.65f));

    float side = fmaxf(100, fminf(fminf(w * 0.46f, low - 14 - m - 150), 400));
    const choice *c = chosen >= 0 ? &choices[chosen] : NULL;
    box p = { x, m, side, side };
    bool none;
    picture *big = c ? c->big : !local_there && a->has && a->song ? cover(a->song, a->changed, true, &none) : NULL;
    if (big) draw_picture(v, big, p, 1); else waits(v, p);
    text(v, at(x, m + side + 4, side, 20), c ? chosen != used ? L"Not used yet" : a->doubt ? L"May be wrong" : L"The cover now" : !local_there ? L"" : nchoices ? L"No cover. Choose one" : L"No cover", 12, MEDIUM, CENTRE, a->doubt && c && chosen == used ? warn() : fg(0.8f));
    button_if(v, at(x, m + side + 30, side, 32), T_USE, L"Use This Cover", true, c && chosen != used && !busy && !unfinished);
    button_if(v, at(x, m + side + 70, side, 28), T_FILE, L"Choose File\u2026", false, !busy);
    {   /* the folder, as it is on the disk, for the user to read the names themselves; a click copies it */
        const wchar_t *path = W(a->folder);
        float ph = para(NULL, 0, 0, side, path, 11, REGULAR, LEFT, 3, fg(1));
        box pb = { x, m + side + 106, side, ph };
        spot_add(v, pb, T_PATH, 0, ROLE_BUTTON, F(L"Folder: %ls. Copies it", path));
        para(v, x, pb.y, side, path, 11, REGULAR, LEFT, 3, is_hot(v, T_PATH, 0) ? fg(0.85f) : fg(0.55f));
    }

    box l = { x + side + 14, m, w - side - 14, low - 14 - m };
    const wchar_t *empty = !local_there || online || nchoices > (used >= 0) ? NULL : tidy_online() ? L"There are no other covers on this computer. Search online, choose a file, or drop a picture here." : L"There are no other covers on this computer. Choose a file, or drop a picture here.";
    float under = 60 * (float)nchoices + (empty ? 20 + para(NULL, 0, 0, l.w - 20, empty, 12, REGULAR, LEFT, 5, fg(1)) : 0);   /* the songs come after the pictures */
    scroll_bar(v, at(l.x + l.w - 10, l.y, 10, l.h), &scrolled, all_high = under + (inside && inside->n ? 34 + 22 * (float)inside->n : 0), T_SCROLL);
    clip_push(v, l);
    for (int i = 0; i < nchoices; i++) {
        const choice *o = &choices[i];
        box r = { l.x, l.y + 60 * (float)i - scrolled, l.w - 14, 56 };
        if (r.y > l.y + l.h || r.y + r.h < l.y) continue;
        const wchar_t *name = !o->online && i == used ? L"The cover now" : used >= 0 && i != used && !wcscmp(o->from, L"The cover now") ? L"The cover before" : o->from, *size = F(L"%d \u00d7 %d%ls%ls", o->w, o->h, o->more[0] ? L", " : L"", o->more);
        spot *s = spot_add(v, r, T_CHOICE, i, ROLE_RADIO, F(L"%ls, %ls%ls", name, size, i == used && o->online ? L", the cover now" : L""));
        s->on = i == chosen;
        if (s->on) round_box(v, r, 8, fg(0.13f)); else if (is_hot(v, T_CHOICE, i)) round_box(v, r, 8, fg(0.06f));
        if (s->on) round_line(v, r, 8, 2, rgba(0.2f, 0.48f, 0.95f, 1));
        if (o->tiny) draw_picture(v, o->tiny, at(r.x + 4, r.y + 4, 48, 48), 1);
        text(v, at(r.x + 62, r.y + 9, r.w - 68 - (i == used ? 22 : 0), 20), name, 13, MEDIUM, LEFT, fg(1));
        text(v, at(r.x + 62, r.y + 28, r.w - 68, 18), size, 12, REGULAR, LEFT, fg(0.65f));
        if (i == used) icon(v, r.x + r.w - 16, r.y + 19, 0xE73E, 13, fg(0.9f));
    }
    if (empty) para(v, l.x + 6, l.y + 60 * (float)nchoices + 10 - scrolled, l.w - 20, empty, 12, REGULAR, LEFT, 5, fg(0.65f));
    if (inside && inside->n) {
        const char *cut = strrchr(a->folder, '/');
        text(v, at(l.x + 6, l.y + under + 6 - scrolled, l.w - 26, 20), F(L"%d song%ls in \u201c%ls\u201d", inside->n, inside->n == 1 ? L"" : L"s", W(cut ? cut + 1 : a->folder)), 12, SEMIBOLD, LEFT, fg(0.9f));
        for (int i = 0; i < inside->n; i++) {
            box r = { l.x, l.y + under + 30 + 22 * (float)i - scrolled, l.w - 14, 22 };
            wchar_t time[16] = L"";
            if (r.y > l.y + l.h || r.y + r.h < l.y) continue;
            if (inside->song[i].seconds >= 1) mmss(inside->song[i].seconds, time);
            spot *s = spot_add(v, r, T_SONG, i, ROLE_ROW, F(L"%ls%ls%ls", inside->song[i].name, time[0] ? L", " : L"", time));
            s->off = true;   /* to read, not to press */
            lstrcpynW(s->tip, inside->song[i].file, N(s->tip));
            text(v, at(r.x + 6, r.y, r.w - 66, r.h), inside->song[i].name, 12, REGULAR, LEFT, fg(0.8f));
            text(v, at(r.x + 6, r.y, r.w - 12, r.h), time, 12, REGULAR, RIGHT, fg(0.6f));
        }
    }
    clip_pop(v);

    if (!tidy_online()) return;
    if (guessed) para(v, x, low, w, GUESSED, 12, REGULAR, LEFT, 3, fg(0.8f));
    if (more) {
        float to = x + 62;
        text(v, at(x, low + says, 60, 28), L"Or is it", 12, REGULAR, LEFT, fg(0.8f));
        for (int i = 0; i < inside->nothers; i++) {   /* as many as there is room for, the first one always */
            box r = { to, low + says, fminf(text_width(inside->others[i], 12, MEDIUM) + 26, w - 62), 28 };
            if (i && r.x + r.w > x + w) break;
            spot *s = spot_add(v, r, T_OTHER, i, ROLE_BUTTON, F(L"Search for the title %ls", inside->others[i]));
            s->off = busy;
            lstrcpynW(s->tip, inside->others[i], N(s->tip));
            round_box(v, r, 14, fg(busy ? 0.06f : is_hot(v, T_OTHER, i) ? 0.15f : 0.1f));
            text(v, r, inside->others[i], 12, MEDIUM, CENTRE, fg(busy ? 0.4f : 1));
            to += r.w + 6;
        }
    }
    low += says + more;
    float f = (w - 134) / 2;
    for (int i = 0; i < 2; i++) {
        text(v, at(x + (f + 8) * (float)i, low, f, 16), i ? L"Album title" : L"Artist", 11, MEDIUM, LEFT, fg(0.7f));
        edit_draw(v, at(x + (f + 8) * (float)i, low + 18, f, 32), T_ARTIST + i, i ? L"Album title" : L"Artist", edits[ARTIST + i]);
    }
    button_if(v, at(x + w - 118, low + 18, 118, 32), T_SEARCH, L"Search Online", false, can_search());
    para(v, x, low + 58, w, L"Sends this artist and album title to MusicBrainz. Never a file.", 12, REGULAR, LEFT, 2, fg(0.65f));
}
static const wchar_t *art_count(void)
{
    int none = 0, doubts = 0;
    if (page == ALBUM) return cur < narts && arts[cur].doubt == 'f' ? L"This cover may be wrong: another picture in its folder is different" : cur < narts && arts[cur].doubt == 'c' ? L"This cover may be wrong: a copy of this album has another one" : L"Nothing changes until you press Use This Cover";
    for (int i = 0; i < narts; i++) { none += !arts[i].has; doubts += arts[i].doubt != 0; }
    return unfinished && !narts ? L"" : F(L"%d album%ls, %d without a cover%ls", narts, narts == 1 ? L"" : L"s", none, doubts ? F(L", %d may be wrong", doubts) : is == LOOKING ? L". Looking for covers that may be wrong" : L"");
}
static bool art_key(WPARAM k)
{
    int by = k == VK_DOWN ? 1 : k == VK_UP ? -1 : 0;
    if (k == VK_ESCAPE && page == ALBUM) { tidy_press(T_BACK, 0); return true; }
    if (k == VK_ESCAPE && page == GRID && tour.on) { tidy_press(T_END, 0); return true; }
    if (page == ALBUM) {
        if (k == VK_NEXT || k == VK_PRIOR) { scrolled += k == VK_NEXT ? 180 : -180; return true; }   /* down to the songs */
        if (!by || T.focus_id != T_CHOICE || !nchoices) return false;
        chosen = T.focus_arg = min(max(T.focus_arg + by, 0), nchoices - 1);
        scrolled = fminf(fmaxf(scrolled, 60 * (float)chosen + 120 - 180), 60 * (float)chosen);
        T.ring = true;
        return true;
    }
    if (k == 'F' && GetKeyState(VK_CONTROL) < 0) { SetFocus(edits[FIND]); return true; }
    int rows = max(1, (int)((T.h_ - 78) / tall)), i = 0;
    by = k == VK_DOWN ? across : k == VK_UP ? -across : k == VK_RIGHT ? 1 : k == VK_LEFT ? -1 : k == VK_NEXT ? rows * across : k == VK_PRIOR ? -rows * across : k == VK_HOME ? -nrow : k == VK_END ? nrow : 0;
    if (!by || !nrow) return false;
    while (i < nrow && (T.focus_id != T_ALBUM || row[i] != T.focus_arg)) i++;
    i = i == nrow ? 0 : min(max(i + by, 0), nrow - 1);
    float y = tall * (float)(i / across), see = T.h_ - 78;
    scrolled = fminf(fmaxf(scrolled, y + tall - see), y);
    T.focus_id = T_ALBUM; T.focus_arg = row[i]; T.ring = true;
    return true;
}
static void art_press(int id, int arg)
{
    bool busy = is == DOING || loading;
    if (id == T_START) { if (is != DOING) finish(L"", L""); }
    else if (id == T_UNDO) undo_cover();
    else if (id >= T_FIND && id < T_FIND + EDITS) { if (id == T_FIND || tidy_online()) SetFocus(edits[id - T_FIND]); }
    else if (id == T_PATH && page == ALBUM && cur < narts) { copy_text(W(arts[cur].folder)); wcscpy(note, L"The folder's path is copied."); }
    else if (page == GRID) {
        if (id == T_SHOW) { only_none = arg; scrolled = 0; rows_make(); }
        else if (id == T_PICK && !busy) { note[0] = 0; tour_start(); }
        else if (id == T_END) tour_end();
        else if (id == T_PREV && tour.on && !busy && tour.n) { tour.at = tour.n - 1; tour_go(); }
        else if (id == T_ALBUM && !busy) { note[0] = 0; to_album(arg); }
        else if (id == T_GLASS && !busy) { note[0] = 0; to_album(arg); at_once = page == ALBUM; }
    } else if (busy) return;
    else if (id == T_BACK) { if (tour.on) tour_end(); else { note[0] = 0; to_grid(); } }
    else if (id == T_NEXT && tour.on) { tour.at = min(tour.at + 1, tour.n); tour_go(); }
    else if (id == T_PREV && tour.on && tour.at > 0) { tour.at--; tour_go(); }
    else if (id == T_CHOICE && arg >= 0 && arg < nchoices) chosen = arg;
    else if (id == T_USE) use_cover();
    else if (id == T_SEARCH) search_online();
    else if (id == T_OTHER) { if (inside && arg >= 0 && arg < inside->nothers) SetWindowTextW(edits[TITLE], inside->others[arg]); }
    else if (id == T_FILE) {
        char **p = NULL;
        wchar_t w[LONG_PATH];
        int turn = album_turn, n = pick_paths(PICK_PICTURE, &p);
        if (n && turn == album_turn) own_picture(wide(p[0], w, N(w)));
        for (int i = 0; i < n; i++) free(p[i]);
        free(p);
    }
}

/* ---- release dates: its page ---- */

enum { D_TICK = 34, D_YEAR = 62, D_FIRST = 118, D_ROW = 46 };
static float d_says_high(const dated *a) { return a->says[0] ? 16 * fminf(ceilf(a->long_ * 1.06f / (d_w - D_TICK - 8)), 4) + 4 : 0; }
static const wchar_t *const D_SENDS = L"Sends this artist and album title to MusicBrainz, and to Discogs if you added a key. Never a file.";
static bool from_discogs(const first_out *g) { return is_date(g->says[1]) || g->link[0]; }
static float d_owner_high(void) { return discogs_says(NULL, 0, 0, d_w - D_TICK - 6); }
static float d_more_high(const dated *a) { return (a->got ? 40 + (a->got->name[0] ? 18 : 0) + (from_discogs(a->got) ? 28 + d_owner_high() : 0) : 4) + 56 + fmaxf(28, para(NULL, 0, 0, d_w - D_TICK - 130, D_SENDS, 12, REGULAR, LEFT, 0, fg(1))) + 10; }
static float d_high(int i) { return D_ROW + d_says_high(&ds[i]) + (i == d_open ? d_more_high(&ds[i]) : 0); }
static void d_see(int i)   /* scrolls it into view, as much of it as fits */
{
    float y = 0;
    for (int k = 0; k < ndrow; k++) if (drow[k] == i) { scrolled = fminf(fmaxf(scrolled, y + d_high(i) - d_h), y); return; } else y += d_high(drow[k]);
}
static void d_toggle(int i)
{
    if (i < 0 || i >= nds) return;
    const dated *a = &ds[i];
    d_open = d_open == i ? -1 : i;
    if (d_open < 0) { SetFocus(tidy_win); return; }
    SetWindowTextW(edits[ARTIST], a->got ? a->got->artist : a->artist); SetWindowTextW(edits[TITLE], a->got ? a->got->title : a->title);
    d_see(i);
}
static const wchar_t *d_first(const dated *a)
{
    bool now_ = (job == D_SEARCH || job == D_ONE) && job_at == (int)(a - ds);
    return now_ ? L"Looking\u2026" : can_save(a) || (a->saved && a->got) ? when(a->got->date) : a->busy ? L"Service busy" : a->got ? L"Not found" : L"Not looked up yet";
}
static const wchar_t *d_said(const char *s) { return !s[0] ? L"Not found" : !strcmp(s, "busy") ? L"Service busy" : !strcmp(s, "old") ? L"search again to see it" : !strcmp(s, "no-key") ? L"You haven't added a key yet." : !strcmp(s, "key-refused") ? L"Discogs doesn't accept your key." : is_date(s) ? when(s) : W(s); }
static void d_field(view *v, box l, box f, int i, const wchar_t *name)   /* only while all of it can be seen: a text field is a window, and nothing cuts that */
{
    text(v, at(f.x, f.y - 17, f.w, 16), name, 11, MEDIUM, LEFT, fg(0.7f));
    if (f.y >= l.y && f.y + f.h <= l.y + l.h) { edit_draw(v, f, T_FIND + i, name, edits[i]); return; }
    round_line(v, f, 8, 1, fg(0.2f));
    if (GetFocus() == edits[i]) SetFocus(tidy_win);
    if (IsWindowVisible(edits[i])) ShowWindow(edits[i], SW_HIDE);
}
static void d_details(view *v, box l, box r)
{
    const dated *a = &ds[d_open];
    const first_out *g = a->got;
    float y = r.y;
    if (g) {
        text(v, at(r.x, y, r.w, 18), F(L"MusicBrainz: %ls", d_said(g->says[0])), 12, REGULAR, LEFT, fg(0.8f));
        text(v, at(r.x, y + 18, r.w, 18), F(L"Discogs: %ls", d_said(g->says[1])), 12, REGULAR, LEFT, fg(0.8f));
        y += 36;
        if (from_discogs(g)) {
            box b = { r.x, y, text_width(L"Data provided by Discogs", 12, REGULAR) + 2, 20 };
            ink c = dark ? rgba(0.55f, 0.72f, 1, 1) : rgba(0.1f, 0.33f, 0.78f, 1);
            spot_add(v, b, T_DLINK, 0, ROLE_BUTTON, L"Data provided by Discogs. Opens its page in the browser");
            text(v, b, L"Data provided by Discogs", 12, REGULAR, LEFT, c);
            fill(v, at(b.x, b.y + 18, b.w - 2, 1), fade(c, is_hot(v, T_DLINK, 0) ? 1 : 0.5f));
            y += 22;
            y += discogs_says(v, r.x, y, r.w) + 6;
        }
        if (g->name[0]) { text(v, at(r.x, y, r.w, 18), F(L"Found as \u201c%ls\u201d", g->name), 12, REGULAR, LEFT, fg(0.8f)); y += 18; }
    }
    float half = (r.w - 8) / 2;
    d_field(v, l, at(r.x, y + 20, half, 30), ARTIST, L"Artist"); d_field(v, l, at(r.x + half + 8, y + 20, half, 30), TITLE, L"Album");
    y += 58;
    button_if(v, at(r.x, y, 112, 28), T_DASK, g ? L"Search Again" : L"Search", false, is == IDLE && can_ask(a));
    para(v, r.x + 122, y - 1, r.w - 122, D_SENDS, 12, REGULAR, LEFT, 0, fg(0.65f));
}
static void dates_draw(view *v, box b)
{
    static const wchar_t *const SHOW[] = { L"All", L"To Check" }, *const SENDS = L"Sends artist and album title to MusicBrainz, and to Discogs if you added a key. Never a file.";
    float x = b.x + 4, w = b.w - 18, y = b.y;
    int n = ticked_dates(), left = searchable();
    y += para(v, x, y, w, L"Finds when each album first came out, so that a new edition of an old album is in the right decade.", 12, REGULAR, LEFT, 3, fg(0.65f)) + 8;
    for (int i = 0; i < 2; i++) {
        box r = { x + (i ? 54 : 0), y, i ? 88 : 48, 30 };
        spot *s = spot_add(v, r, T_DSHOW, i, ROLE_RADIO, SHOW[i]);
        s->on = to_check == i;
        round_box(v, r, 15, s->on ? rgba(0.2f, 0.48f, 0.95f, 1) : fg(is_hot(v, T_DSHOW, i) ? 0.15f : 0.1f));
        text(v, r, SHOW[i], 13, MEDIUM, CENTRE, s->on ? grey(1, 1) : fg(1));
    }
    if (nds && (have || cannot)) {
        const wchar_t *s = have ? F(L"%d album%ls already ha%ls the date%ls", have, have == 1 ? L"" : L"s", have == 1 ? L"s" : L"ve", cannot ? F(L", %d can't keep one", cannot) : L"") : F(L"%d album%ls can't keep the date", cannot, cannot == 1 ? L"" : L"s");
        float h = para(NULL, 0, 0, w - 154, s, 12, REGULAR, RIGHT, 2, fg(1));
        para(v, x + 154, y + (30 - h) / 2, w - 154, s, 12, REGULAR, RIGHT, 2, fg(0.65f));
    }
    y += 36;

    const wchar_t *hint = n ? L"Save adds the first release to the files. The year in them stays." : L"Click an album for details, or to search again.";
    float sends = para(NULL, 0, 0, w, SENDS, 12, REGULAR, LEFT, 3, fg(1)), hints = para(NULL, 0, 0, w, hint, 12, REGULAR, LEFT, 2, fg(1));
    float low = b.y + b.h - sends - 40 - hints - 6;
    bool looks = job == D_SEARCH || job == D_ONE;
    if (nds) para(v, x, low, w, hint, 12, REGULAR, LEFT, 2, fg(0.65f));
    box c = { x, low + hints + 6, 118, 32 };
    if (looks) button_if(v, c, T_DSEARCH, stopping ? L"Stopping\u2026" : L"Stop", false, !stopping); else button_if(v, c, T_DSEARCH, L"Search Online", !n, left && is == IDLE);
    if (!looks && left && !loading) {
        const wchar_t *s = F(L"%d album%ls, about %ls", left, left == 1 ? L"" : L"s", lasts(left * 1.2));
        float r = w - 118 - 140 - 16, h = para(NULL, 0, 0, r, s, 12, REGULAR, LEFT, 2, fg(1));
        para(v, x + 126, c.y + 16 - h / 2, r, s, 12, REGULAR, LEFT, 2, fg(0.65f));
    }
    box d = { x + w - 140, c.y, 140, 32 };
    if (job == D_SAVE) button_if(v, d, T_DSAVE, stopping ? L"Stopping\u2026" : L"Stop", false, !stopping);
    else button_if(v, d, T_DSAVE, n ? F(L"Save %d Date%ls", n, n == 1 ? L"" : L"s") : L"Save Dates", true, n && is == IDLE && !unfinished);
    para(v, x, c.y + 38, w, SENDS, 12, REGULAR, LEFT, 3, fg(0.65f));

    text(v, at(x + D_TICK, y, w - D_TICK - D_YEAR - D_FIRST, 16), L"Album", 11, MEDIUM, LEFT, fg(0.7f));
    text(v, at(x + w - D_FIRST - D_YEAR, y, D_YEAR, 16), L"Year now", 11, MEDIUM, LEFT, fg(0.7f));
    text(v, at(x + w - D_FIRST, y, D_FIRST, 16), L"First release", 11, MEDIUM, LEFT, fg(0.7f));
    box l = { b.x, y + 20, b.w, low - 6 - y - 20 };
    d_w = w; d_h = l.h;
    all_high = 0;
    for (int i = 0; i < ndrow; i++) all_high += d_high(drow[i]);
    scroll_bar(v, at(l.x + l.w - 10, l.y, 10, l.h), &scrolled, all_high, T_SCROLL);
    clip_push(v, l);
    bool fields = false;
    float to = l.y - scrolled;
    for (int k = 0; k < ndrow && to < l.y + l.h; k++) {
        int i = drow[k];
        const dated *a = &ds[i];
        float h = d_high(i), at_ = to;
        to += h;
        if (to < l.y) continue;
        box r = { l.x, at_, l.w - 14, h - 2 }, top = { r.x, r.y, r.w, D_ROW - 2 + d_says_high(a) };
        const wchar_t *first = d_first(a);
        bool dated_ = a->got && (can_save(a) || a->saved);
        const wchar_t *name = d_name(a), *by = a->saved ? L"Saved" : dated_ ? service(a->got->by) : L"";
        spot *s = spot_add(v, top, T_DROW, i, ROLE_BUTTON, F(L"%.70ls, %.40ls. Year now: %ls. First release: %ls%ls", name, a->artist, a->year[0] ? a->year : L"None", first, a->saved ? L", Saved" : L""));
        lstrcpynW(s->tip, a->says, N(s->tip));
        if (i == d_open) round_box(v, r, 8, fg(0.07f)); else if (is_hot(v, T_DROW, i)) round_box(v, r, 8, fg(0.05f));
        text(v, at(x + D_TICK, r.y + 4, w - D_TICK - D_YEAR - D_FIRST - 8, 19), name, 13, MEDIUM, LEFT, fg(1));
        text(v, at(x + D_TICK, r.y + 22, w - D_TICK - D_YEAR - D_FIRST - 8, 18), a->artist, 12, REGULAR, LEFT, fg(0.65f));
        text(v, at(x + w - D_FIRST - D_YEAR, r.y + 4, D_YEAR - 4, 19), a->year[0] ? a->year : L"None", 13, REGULAR, LEFT, fg(a->year[0] ? 0.85f : 0.55f));
        text(v, at(x + w - D_FIRST, r.y + 4, D_FIRST, 19), first, dated_ ? 13 : 12, dated_ ? SEMIBOLD : REGULAR, LEFT, fg(dated_ ? 1 : 0.65f));
        text(v, at(x + w - D_FIRST, r.y + 22, D_FIRST, 18), by, 12, REGULAR, LEFT, fg(0.65f));
        if (a->says[0]) para(v, x + D_TICK, r.y + D_ROW - 5, w - D_TICK - 4, a->says, 12, REGULAR, LEFT, 4, a->untitled && !a->trouble ? fg(0.65f) : warn());
        if (can_save(a)) {
            s = spot_add(v, at(r.x, r.y, D_TICK, D_ROW - 2), T_DTICK, i, ROLE_CHECK, F(L"Save %.80ls, %ls", name, first));
            s->on = a->got->on; s->off = is == DOING;
            lstrcpynW(s->tip, a->says, N(s->tip));
            tick(v, r.x + 9, r.y + 13, s->on);
        }
        if (i == d_open) fields = true, d_details(v, l, at(x + D_TICK, r.y + D_ROW + d_says_high(a), w - D_TICK - 6, 0));
    }
    clip_pop(v);
    for (int i = ARTIST; !fields && i <= TITLE; i++) if (edits[i] && IsWindowVisible(edits[i])) { if (GetFocus() == edits[i]) SetFocus(tidy_win); ShowWindow(edits[i], SW_HIDE); }
    if (!ndrow && !loading && !(unfinished && !have && !cannot && !nds)) para(v, l.x + 20, l.y + 50, l.w - 40, nds ? L"Nothing to check" : have || cannot ? L"No album needs a date" : L"No music in this folder", 13, REGULAR, CENTRE, 2, fg(0.7f));
}
static bool dates_key(WPARAM k)
{
    if (k == VK_ESCAPE && d_open >= 0) { T.focus_id = T_DROW; T.focus_arg = d_open; d_toggle(d_open); return true; }
    int page_ = max(1, (int)(d_h / 60)), i = 0, by = k == VK_DOWN ? 1 : k == VK_UP ? -1 : k == VK_NEXT ? page_ : k == VK_PRIOR ? -page_ : k == VK_HOME ? -ndrow : k == VK_END ? ndrow : 0;
    bool row_ = T.focus_id == T_DROW || T.focus_id == T_DTICK;
    if (k == VK_SPACE && row_ && T.ring) { tidy_press(T_DTICK, T.focus_arg); return true; }
    if (!by || !ndrow) return false;
    while (i < ndrow && (!row_ || drow[i] != T.focus_arg)) i++;
    i = i == ndrow ? 0 : min(max(i + by, 0), ndrow - 1);
    if (!row_) T.focus_id = T_DROW;
    T.focus_arg = drow[i]; T.ring = true;
    if (T.focus_id == T_DTICK && !can_save(&ds[drow[i]])) T.focus_id = T_DROW;
    d_see(drow[i]);
    return true;
}
static void dates_press(int id, int arg)
{
    if (id == T_START) { if (is != DOING) { finish(L"", L""); d_forget(); } }
    else if (id == T_UNDO) { if (job == D_UNDO) d_stop(); else d_undo(); }
    else if (id == T_ARTIST || id == T_TITLE) SetFocus(edits[id - T_FIND]);
    else if (loading) return;
    else if (id == T_DSHOW) { to_check = arg; scrolled = 0; drows_make(); }
    else if (id == T_DROW) d_toggle(arg);
    else if (id == T_DTICK) { if (is != DOING && arg >= 0 && arg < nds && can_save(&ds[arg])) ds[arg].got->on = !ds[arg].got->on; }
    else if (id == T_DLINK) { if (d_open >= 0 && ds[d_open].got) discogs_open(discogs_page(&(char *){ ds[d_open].got->link }, 1)); }
    else if (id == T_DASK) d_search_one();
    else if (id == T_DSEARCH) { if (job == D_SEARCH || job == D_ONE) d_stop(); else d_search(); }
    else if (id == T_DSAVE) { if (job == D_SAVE) d_stop(); else d_save(); }
}

static void paint(void)
{
    view *v = &T;
    if (!view_begin(v, wash())) return;
    float x = 130, r = 84;
    for (int i = 0; i < EDITS; i++) if (edits[i] && IsWindowVisible(edits[i]) && page != (i == FIND ? GRID : ALBUM) && (i == FIND || page != DATES)) ShowWindow(edits[i], SW_HIDE);
    cd(v, x, 24 + r, r);
    text(v, at(10, 204, 240, 24), head[0] ? head : L"Ready", 16, SEMIBOLD, CENTRE, fg(1));
    para(v, 20, 230, 220, is == REVIEW ? L"Check the list, then choose" : count[0] ? count : page == DATES ? L"Nothing changes until you press Save Dates" : page ? art_count() : L"Nothing changes until you press Start", 12, REGULAR, CENTRE, 2, fg(0.65f));
    para(v, 20, 266, 220, L"Warning: you could lose music. Make a backup before you start.", 12, SEMIBOLD, CENTRE, 2, warn());
    if (page) {
        button_if(v, at(x - 60, 308, 120, 34), T_START, L"Done", false, is != DOING);
        if (page == DATES && job == D_UNDO) button_if(v, at(x - 70, 350, 140, 28), T_UNDO, stopping ? L"Stopping\u2026" : L"Stop", false, !stopping);
        else if (page == DATES ? ngone || unfinished : changes || unfinished) button_if(v, at(x - 70, 350, 140, 28), T_UNDO, L"Undo", unfinished, page == DATES ? is == IDLE : is != DOING && !loading);
    } else button(v, at(x - 60, 308, 120, 34), T_START, is == IDLE ? L"Start" : stopping ? L"Stopping\u2026" : L"Stop", is == IDLE);
    if (is == IDLE && !page) button(v, at(x - 70, 348, 140, 28), T_QUICK, L"Quick Scan", false);
    if (is == IDLE && !page) button(v, at(x - 70, 382, 140, 28), T_UNDO, L"Undo Last Move", false);
    const wchar_t *says = page && unfinished && !note[0] ? UNFINISHED : note;
    if (says[0]) para(v, 20, 418, 220, says, 12, REGULAR, CENTRE, 5, warn());
    wchar_t *cut = wcsrchr(folder, '\\');
    box f = { 20, v->h_ - 48, 220, 32 };
    if (is == IDLE && !page) { spot *s = spot_add(v, f, T_FOLDER, 0, ROLE_BUTTON, L"Choose the folder"); lstrcpynW(s->tip, folder, N(s->tip)); if (is_hot(v, T_FOLDER, 0)) round_box(v, f, 8, fg(0.08f)); }
    icon(v, f.x + 18, f.y + 16, 0xE8B7, 15, fg(0.8f));
    text(v, at(f.x + 36, f.y, f.w - 44, f.h), folder[0] ? cut && cut[1] ? cut + 1 : folder : L"Choose a folder", 13, MEDIUM, LEFT, fg(1));
    fill(v, at(260, 16, 1, v->h_ - 32), fg(0.12f));
    box right = { 272, 20, v->w - 288, v->h_ - 36 };
    if (key_page) key_draw(v, right); else if (page == DATES) dates_draw(v, right); else if (page == GRID) grid_draw(v, right); else if (page == ALBUM) album_draw(v, right); else if (nitems && (is == REVIEW || is == DOING)) review(v, right); else switches(v, right);
    view_end(v);
    access_focus(v);
}

/* ---- what clicks do ---- */

static void choose(void)
{
    const wchar_t *t[24];
    static wchar_t names[20][300];
    int ids[24], n = 0;
    for (int i = 0; lib && i < lib->nfolders && i < 20; i++) { t[n] = wide(lib->folders[i], names[i], 300); ids[n++] = 10 + i; }
    if (n) { t[n] = NULL; ids[n++] = 0; }
    t[n] = L"Another Folder\u2026"; ids[n++] = 1;
    int r = menu(tidy_win, t, ids, n);
    moved_last = false;   /* this may be another folder */
    if (r >= 10) lstrcpynW(folder, names[r - 10], N(folder));
    if (r == 1) {
        char **p = NULL;
        int m = pick_paths(PICK_TIDY, &p);
        if (m) wide(p[0], folder, N(folder));
        for (int i = 0; i < m; i++) free(p[i]);
        free(p);
    }
}
void tidy_press(int id, int arg)
{
    char f[LONG_PATH * 3];
    int ticked = 0, rows = 0;
    if (page == DATES) { dates_press(id, arg); again(); return; }
    if (page) { art_press(id, arg); again(); return; }
    switch (id) {
    case T_ART: if (is == IDLE) { key_close(); d_forget(); art_open(); } break;
    case T_DATES: if (is == IDLE && tidy_online()) { key_close(); dates_open(); } break;
    case T_KEY: key_open(); break;
    case T_KEY_WEB: if (key_page) ShellExecuteW(tidy_win, L"open", L"https://www.discogs.com/settings/developers", NULL, NULL, SW_SHOWNORMAL); break;
    case T_KEY_FIELD: if (key_edit) SetFocus(key_edit); break;
    case T_KEY_SAVE: key_save(); break;
    case T_KEY_REMOVE: if (key_there && !eng) key_order(K_REMOVE, ""); break;
    case T_KEY_BACK: key_close(); break;
    case T_QUICK:
        if (is != IDLE || page) break;
        key_close();
        d_forget();
        start_quick(true);
        break;
    case T_START:
        key_close();
        if (is == IDLE) { d_forget(); quick = false; start(); }
        else if (is == REVIEW) { wcscpy(result[step], L"Skipped"); finish(L"Stopped", L"Earlier changes stay"); }
        else if (!stopping) { stopping = true; InterlockedExchange(&copies_off, 1); engine_send(eng, "stop", NULL); }
        break;
    case T_SWITCH:
        if (arg < 0 || arg >= STEPS || !step_there(arg)) break;
        on[arg] = !on[arg];
        set_setting(STEP[arg].key, on[arg]);
        if (is == IDLE) result[arg][0] = 0;
        break;
    case T_TICK: if (is == REVIEW && arg >= 0 && arg < nitems) items[arg].on = !items[arg].on; break;
    case T_ALL:
        if (is != REVIEW) break;
        for (int i = 0; i < nitems; i++) { ticked += items[i].on; rows += !items[i].under; }
        for (int i = 0; i < nitems; i++) items[i].on = ticked != rows && !items[i].under;
        break;
    case T_DO: if (is == REVIEW) do_it(); break;
    case T_SKIP: if (is == REVIEW) { if (!done_n) wcscpy(result[step], L"Skipped"); next_step(true); } break;
    case T_FOLDER: if (is == IDLE) { d_forget(); choose(); } break;
    case T_UNDO:
        if (is != IDLE || !folder[0]) break;
        key_close();
        if (MessageBoxW(tidy_win, L"This moves the files from the last move back, or takes back the last cover or release date. It puts back one .zip file at a time.\n\nUndo it?", L"Undo Last Move", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) break;
        if (!(eng = start_engine(true))) { wcscpy(head, L"ETA Meta didn't start"); break; }   /* the order goes out before its version is known */
        d_forget();
        note[0] = 0; wait_for = 0; step = -1;
        wcscpy(head, L"Undo"); wcscpy(count, L"Putting files back");
        ORDER("undo", utf8(folder, f, sizeof f));
        enter(UNDOING);
        break;
    }
    again();
}
static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    float k = T.dpi > 0 ? 96 / T.dpi : 1, x = (float)(short)LOWORD(lp) * k, y = (float)(short)HIWORD(lp) * k;
    spot *s;
    switch (msg) {
    case WM_ANSWER: { answer *a = (answer *)lp; hear(a); answer_free(a); return 0; }
    case WM_TIMER: again(); return 0;
    case WM_COMMAND: if (HIWORD(wp) == EN_CHANGE && LOWORD(wp) == T_FIND && page == GRID && row) { InvalidateRect((HWND)lp, NULL, TRUE); scrolled = 0; rows_make(); again(); } return 0;
    case WM_DROPFILES: {
        wchar_t p[LONG_PATH];
        if (DragQueryFileW((HDROP)wp, 0, p, N(p))) own_picture(p);
        DragFinish((HDROP)wp);
        return 0;
    }
    case WM_CTLCOLOREDIT: {
        static HBRUSH b;
        ink c = key_back();
        COLORREF q = RGB((int)(c.r * 255 + 0.5f), (int)(c.g * 255 + 0.5f), (int)(c.b * 255 + 0.5f));
        if (b) DeleteObject(b);
        b = CreateSolidBrush(q);
        SetBkColor((HDC)wp, q);
        SetTextColor((HDC)wp, dark ? RGB(255, 255, 255) : RGB(13, 13, 13));
        return (LRESULT)b;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: again(); return 0;
    case WM_PAINT: { PAINTSTRUCT p; BeginPaint(h, &p); paint(); EndPaint(h, &p); return 0; }
    case WM_GETMINMAXINFO: { int d = (int)GetDpiForWindow(h); ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){ MulDiv(660, d, 96), MulDiv(560, d, 96) }; return 0; }
    case WM_DPICHANGED: { const RECT *r = (const RECT *)lp; SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
        TrackMouseEvent(&t);
        if (T.down_id == T_SCROLL) { for (int i = 0; i < T.nspots; i++) if (T.spots[i].id == T_SCROLL) { scroll_drag(T.spots[i].b, &scrolled, all_high, y); again(); break; } return 0; }
        s = spot_at(&T, x, y);
        int id = s ? s->id : 0, arg = s ? s->arg : 0;
        if (id != T.hot_id || arg != T.hot_arg) { T.hot_id = id; T.hot_arg = arg; again(); }
        return 0;
    }
    case WM_MOUSELEAVE: T.hot_id = 0; again(); return 0;
    case WM_MOUSEWHEEL: scrolled -= (float)(short)HIWORD(wp) / 120 * 72; again(); return 0;   /* scroll_bar keeps it in its limits */
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        T.ring = false;
        s = spot_at(&T, x, y);
        T.down_id = s && !s->off ? s->id : 0; T.down_arg = s ? s->arg : 0;
        if (T.down_id) SetCapture(h);
        again();
        return 0;
    case WM_LBUTTONUP: {
        int was = T.down_id, arg = T.down_arg;
        T.down_id = 0;
        ReleaseCapture();
        s = spot_at(&T, x, y);
        if (was && was != T_SCROLL && s && s->id == was && s->arg == arg) tidy_press(was, arg);
        again();
        return 0;
    }
    case WM_CAPTURECHANGED: if (T.down_id) { T.down_id = 0; again(); } return 0;
    case WM_KEYDOWN: if ((page == DATES ? dates_key(wp) : page && art_key(wp)) || tab_key(&T, wp)) { again(); return 0; } break;
    case WM_GETOBJECT: { LRESULT r = access_object(&T, wp, lp); if (r) return r; break; }
    case WM_APP_PRESS: tidy_press((int)wp, (int)lp); return 0;
    case WM_CLOSE: tidy_close(); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}
void tidy_end(void)
{
    if (!tidy_win) return;
    KillTimer(tidy_win, 1);
    key_close();
    finish(L"", L"");
    d_forget();
    note[0] = 0;
    HWND h = tidy_win;
    tidy_win = NULL;
    DestroyWindow(h);
    discs_free();
    view_free(&T);
    free(T.spots);
    memset(&T, 0, sizeof T);
}
bool tidy_close(void)
{
    static bool asks;
    const wchar_t *q = is == UNDOING ? L"Files are being moved back. Stop?\n\nSome files may not be back yet. To go on later, open this window again and press Undo Last Move."
                     : is != DOING ? NULL : page == DATES ? L"Your songs are still being changed. Close anyway?\n\nIf an album is only partly changed, open Release Dates again and press Undo."
                     : page ? L"The cover isn't saved yet. Close anyway?\n\nIf your songs are only partly changed, open Album Art again and press Undo." : L"Files are being moved. Stop, and put them back?";
    if (asks) return false;   /* the main window can be closed too while the question is there */
    if (q) {
        bool back = is == DOING && !page;
        tidy_show();
        asks = true;
        int r = MessageBoxW(tidy_win, q, L"Tidy Up Library (Beta)", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2);
        if (r == IDOK && back && is != DOING) { r = 0; MessageBoxW(tidy_win, L"This ended before it could be stopped. Check what was done, then close the window again.", L"Tidy Up Library (Beta)", MB_ICONINFORMATION); }
        asks = false;
        if (r != IDOK) return false;
    }
    tidy_end();
    return true;
}
bool tidy_rest(void)
{
    static bool asked;
    if (!asked && tidy_there()) { asked = true; looked(); looking = CreateThread(NULL, 0, look_in_engine, tidy_win ? tidy_win : win, 0, NULL); }
    return knows_rest && tidy_online();
}
void tidy_show_rest(const char *in)
{
    tidy_show();
    if (!tidy_win || is != IDLE) return;
    if (key_page) { if (eng && key_did != K_LOOK) return; key_close(); }   /* a key being saved or removed goes on */
    if (page == DATES && job) return;   /* a search goes on */
    if (page) { finish(L"", L""); d_forget(); }   /* as Done on Album Art or Release Dates */
    wide(in, folder, N(folder));
    for (int i = 0; i < STEPS; i++) { on[i] = i == REST; result[i][0] = 0; }   /* the switches the user chose are kept as they were */
    wcscpy(head, L""); wcscpy(count, L""); note[0] = 0;
    again();
}
void tidy_show(void)   /* starts nothing but the window */
{
    static bool known;
    if (tidy_win) { ShowWindow(tidy_win, IsIconic(tidy_win) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(tidy_win); return; }
    if (!known) {
        WNDCLASSEXW c = { .cbSize = sizeof c, .style = CS_DBLCLKS, .lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .hIcon = app_icon, .hCursor = LoadCursorW(NULL, IDC_ARROW), .lpszClassName = L"EtaTidy" };
        known = RegisterClassExW(&c);
    }
    for (int i = 0; i < STEPS; i++) { on[i] = setting(STEP[i].key, 1); result[i][0] = 0; }
    if (!folder[0] && lib && lib->nfolders == 1) wide(lib->folders[0], folder, N(folder));
    int d = (int)GetDpiForSystem();
    tidy_win = CreateWindowExW(0, L"EtaTidy", L"Tidy Up Library (Beta)", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(840, d, 96), MulDiv(640, d, 96), NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!tidy_win) return;
    BOOL black = dark;
    DwmSetWindowAttribute(tidy_win, 20, &black, sizeof black);
    T.h = tidy_win;
    looked();
    looking = CreateThread(NULL, 0, look_in_engine, tidy_win, 0, NULL);
    ShowWindow(tidy_win, SW_SHOW);
}
