/* ETA Player for Windows: drag-and-drop playlist and library, bit-perfect. SPDX-License-Identifier: MIT
 *
 * It looks and works like the Mac's (eta-player/mac/App): the playing album on its cover's colour, the library as a row of covers, the player floating below and
 * the receiver at the right. It drives eta-send's own file player over the local status socket (eta-protocol/docs/status-socket.md): every track plays from
 * eta-send's memory straight to the network, so Windows' mixer and volume are never in the way. This file has the window, the playlist and the player. */
#include "app.h"
#include <commctrl.h>
#include <dwmapi.h>

#define CLASS L"ETAPlayer"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VALUE L"ETA Player"
enum { P_LIST = ID_PLAYER, P_LIBRARY, P_SEARCH, P_ADD, P_FOLDERS, P_MORE, P_PILL, P_PREV, P_PLAY, P_NEXT, P_COVER, P_SEEK, P_ROW, P_ROW_MORE, P_TOP_PLAY, P_ARTIST, P_TOP, P_NOTHING, P_SCROLL, P_BAR };
enum { BAR = 52, BELOW = 98 };   /* the bar's height, and the player's with the space around it */

HWND win;
bool dark, still, art = true, browsing, playing, paused;
song **tracks;
bool *picked;
int ntracks, now_row = -1;
double position, duration;
wchar_t now_title[300], now_more[600], now_quality[300];
order sort_by = BY_TEMPO;
HICON app_icon;

static view V;
static HWND tips;
static HICON icon_small;
static UINT taskbar_created;
static int cap_tracks, anchor_row = -1, queue[200], nqueue;   /* queue: the rows eta-send's queue came from; -1: removed */
static int loading;
static float scroll, tall;   /* the playlist's place and height */
static double held = -1, held_until;   /* where the line is dragged to */
static bool holding, ticking, over_pill, tag_on;
static float down_x, down_y;
static bool moved, twice;

/* ---- small things ---- */

double now_s(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)f.QuadPart;
}
void redraw(void) { InvalidateRect(win, NULL, FALSE); small_redraw(); }
void go_on(void) { if (!ticking) { ticking = true; SetTimer(win, 1, 15, NULL); } }

static wchar_t texts[16][700];
static unsigned text_at;
const wchar_t *W(const char *s) { wchar_t *w = texts[text_at++ % 16]; return wide(s, w, 700); }
const wchar_t *F(const wchar_t *fmt, ...)
{
    wchar_t *w = texts[text_at++ % 16];
    va_list ap;
    va_start(ap, fmt);
    if (vswprintf(w, 700, fmt, ap) < 0) w[699] = 0;
    va_end(ap);
    return w;
}
void mmss(double s, wchar_t *out)
{
    int t = isfinite(s) && s > 0 && s < 1e8 ? (int)s : 0;
    if (t < 3600) swprintf(out, 16, L"%d:%02d", t / 60, t % 60); else swprintf(out, 16, L"%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
}

static wchar_t *settings_file(void) { static wchar_t p[LONG_PATH]; return p[0] ? p : app_file(L"player.ini", p); }
int setting(const wchar_t *name, int otherwise)
{
    wchar_t v[20];
    GetPrivateProfileStringW(L"player", name, L"", v, N(v), settings_file());
    return v[0] ? _wtoi(v) : otherwise;
}
void set_setting(const wchar_t *name, int v) { wchar_t t[20]; swprintf(t, N(t), L"%d", v); WritePrivateProfileStringW(L"player", name, t, settings_file()); }

ink fg(float a) { return dark ? grey(1, a) : grey(0.05f, a); }
static bool same(ink a, ink b) { return fabsf(a.r - b.r) + fabsf(a.g - b.g) + fabsf(a.b - b.b) < 0.002f; }
ink glide_to(glide *g, ink to, double wait, double takes)
{
    double t = now_s();
    double k = !g->set ? 1 : fmin(fmax((t - g->since) / takes, 0), 1);
    ink now = mix(g->from, g->to, (float)(k * k * (3 - 2 * k)));
    if (!g->set || still) { g->from = g->to = now = to; g->set = true; g->since = 0; }
    else if (!same(to, g->to)) { g->from = now; g->to = to; g->since = t + wait; }
    if (t < g->since + takes) go_on();
    return now;
}
float glide_place(glide_x *g, float to, double takes)   /* soon there: fast at first */
{
    double t = now_s(), k = g->set ? fmin(fmax((t - g->since) / takes, 0), 1) : 1;
    g->at = g->from + (g->to - g->from) * (float)(1 - pow(1 - k, 3));
    if (!g->set || still) { g->at = g->from = g->to = to; g->set = true; g->since = 0; }
    else if (to != g->to) { g->from = g->at; g->to = to; g->since = t; }
    if (t < g->since + takes) go_on();
    return g->at;
}
/* The playing album's colour, deep in dark mode and pale in light mode, so that text always reads the same: ETA's purple without a cover, grey for a cover without colour. */
ink wash(void)
{
    static glide g;
    static double hue = 0.72;
    double found = 0.72;
    if (now_row < 0 || !art || cover_hue(tracks[now_row]->path, tracks[now_row]->changed, &found)) hue = found > 1 ? 0.72 : found;   /* not read yet: the colour stays */
    return glide_to(&g, hsv(hue < 0 ? 0 : hue, hue < 0 ? 0 : dark ? 0.75 : 0.34, dark ? 0.31 : 0.92), 0, 1);
}
ink solid(float up) { return mix(browsing ? covers_floor() : wash(), dark ? grey(1, 1) : grey(up > 0 ? 1 : 0, 1), dark ? up : fminf(1, 6 * fabsf(up))); }

bool click_button(view *v, box b, int id, int arg, const wchar_t *name)
{
    spot *s = spot_add(v, b, id, arg, ROLE_BUTTON, name);
    lstrcpynW(s->tip, name, N(s->tip));
    bool hot = is_hot(v, id, arg);
    if (hot) round_box(v, b, 99, fg(is_down(v, id, arg) ? 0.2f : 0.11f));
    return hot;
}
void cover_box(view *v, const char *path, double changed, box b)
{
    bool none;
    picture *p = path ? cover(path, changed, b.w > 80, &none) : NULL;
    if (!p && path && b.w > 80) p = cover(path, changed, false, &none);
    if (p) { draw_picture(v, p, b, 1); return; }
    fill(v, b, fg(0.1f));
    icon(v, b.x + b.w / 2, b.y + b.h / 2, 0xEC4F, b.w * 0.4f, fg(0.5f));
}
void switch_box(view *v, float x, float y, bool on)
{
    box b = { x, y, 34, 20 };
    round_box(v, b, 10, on ? rgba(0.2f, 0.48f, 0.95f, 1) : fg(0.22f));
    circle(v, x + (on ? 24 : 10), y + 10, 7, grey(1, 1));
}
void scroll_bar(view *v, box b, float *top, float all, int id)
{
    float most = fmaxf(all - b.h, 0);
    *top = fminf(fmaxf(*top, 0), most);
    if (most < 1) return;
    float h = fmaxf(b.h * b.h / all, 30), y = b.y + (b.h - h) * *top / most;
    bool hot = is_hot(v, id, 0) || is_down(v, id, 0);
    spot_add(v, b, id, 0, ROLE_AREA, L"");
    round_box(v, hot ? at(b.x + b.w - 11, y + 3, 8, h - 6) : at(b.x + b.w - 7, y + 3, 4, h - 6), 4, fg(hot ? 0.5f : 0.3f));
}
void scroll_drag(box b, float *top, float all, float y)   /* the bar's middle follows the mouse */
{
    float h = fmaxf(b.h * b.h / all, 30);
    if (b.h > h) *top = (y - b.y - h / 2) / (b.h - h) * (all - b.h);
    redraw();
}

int menu(HWND h, const wchar_t *const *items, const int *ids, int n)
{
    HMENU m = CreatePopupMenu();
    for (int i = 0; i < n; i++) {
        if (!items[i]) { AppendMenuW(m, MF_SEPARATOR, 0, NULL); continue; }
        wchar_t t[300];   /* & would underline what follows it */
        size_t k = 0;
        for (const wchar_t *c = items[i]; *c && k + 2 < N(t); c++) { if (*c == '&') t[k++] = '&'; t[k++] = *c; }
        t[k] = 0;
        AppendMenuW(m, MF_STRING | (ids[i] ? 0 : MF_GRAYED) | (ids[i] < 0 ? MF_CHECKED : 0), (UINT_PTR)abs(ids[i]), t);
    }
    POINT p;
    GetCursorPos(&p);
    if (h == win && V.ring && V.focus_id)   /* opened with the keyboard: at what has it */
        for (int i = 0; i < V.nspots; i++) if (V.spots[i].id == V.focus_id && V.spots[i].arg == V.focus_arg) {
            box b = V.spots[i].b;
            p = (POINT){ (LONG)(b.x * V.dpi / 96), (LONG)((b.y + b.h) * V.dpi / 96) };
            ClientToScreen(win, &p);
        }
    SetForegroundWindow(h);
    int r = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, h, NULL);
    DestroyMenu(m);
    PostMessageW(h, WM_NULL, 0, 0);
    return r;
}
void message(const wchar_t *text) { MessageBoxW(win, text, L"ETA", MB_OK | MB_ICONWARNING); }

/* ---- the playlist ---- */

static void save(void)   /* %LOCALAPPDATA%\ETA\playlist.txt, one path a line, UTF-8 */
{
    wchar_t p[LONG_PATH], q[LONG_PATH];
    FILE *f = _wfopen(app_file(L"playlist.new", q), L"wb");
    if (!f) return;
    bool ok = true;
    for (int i = 0; i < ntracks; i++) ok &= fprintf(f, "%s\r\n", tracks[i]->path) > 0;
    if (!fclose(f) && ok) MoveFileExW(q, app_file(L"playlist.txt", p), MOVEFILE_REPLACE_EXISTING);
}

static song *unread(const char *path)   /* until its tags are read: what its name says */
{
    tags t;
    memset(&t, 0, sizeof t);
    tags_from_name(path, &t);
    song *s = song_new(path, 0, &t, false);
    tags_free(&t);
    return s;
}
static void put(song *s)   /* takes it over */
{
    if (ntracks == cap_tracks) {
        int cap = cap_tracks ? 2 * cap_tracks : 256;
        song **t = realloc(tracks, (size_t)cap * sizeof *t);
        if (t) tracks = t;
        bool *p = realloc(picked, (size_t)cap * sizeof *p);
        if (p) picked = p;
        if (!t || !p) { song_drop(s); return; }
        cap_tracks = cap;
    }
    picked[ntracks] = false;
    tracks[ntracks++] = s;
}
static void load(void)
{
    wchar_t p[LONG_PATH];
    char l[3 * LONG_PATH];
    FILE *f = _wfopen(app_file(L"playlist.txt", p), L"rb");
    if (!f) return;
    while (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; if (l[0] && is_music(l)) put(unread(l)); }
    fclose(f);
}
void add_songs(song *const *s, int n)
{
    for (int i = 0; i < n; i++) put(song_ref(s[i]));
    save();
    redraw();
}
bool on_playlist(const song *s) { for (int i = 0; i < ntracks; i++) if (!strcmp(tracks[i]->path, s->path)) return true; return false; }

/* Takes rows off. The song that plays goes on: the rows of eta-send's queue are counted anew. */
static void remove_rows(bool (*gone)(int row, const void *arg), const void *arg)
{
    int n = 0, *to = malloc((size_t)(ntracks + 1) * sizeof *to);
    if (!to) return;
    for (int i = 0; i < ntracks; i++) {
        if (gone(i, arg)) { to[i] = -1; song_drop(tracks[i]); continue; }
        to[i] = n; picked[n] = false; tracks[n++] = tracks[i];
    }
    for (int i = 0; i < nqueue; i++) if (queue[i] >= 0) queue[i] = to[queue[i]];
    if (now_row >= 0) now_row = to[now_row];
    free(to);
    bool some = n < ntracks;
    ntracks = n;
    anchor_row = -1;
    if (some) save();
    redraw();
}
static bool gone_picked(int r, const void *arg) { (void)arg; return picked[r]; }
static bool gone_folder(int r, const void *arg) { return path_inside(tracks[r]->path, arg); }

void play_row(int row)
{
    if (row < 0 || row >= ntracks) return;
    if (!playable(tracks[row])) {
        wchar_t f[80];
        char l[60];
        sound_label(tracks[row]->f, l, sizeof l);
        message(F(L"%ls: %ls", W(tracks[row]->title), tracks[row]->f.channels && tracks[row]->f.channels != 2 ? L"not stereo" : wide(l[0] ? l : "can't be read", f, N(f))));
        return;
    }
    const char *p[200];
    int n = 0, start = 0;
    for (int i = row > 50 ? row - 50 : 0; i < ntracks && n < 200; i++) if (playable(tracks[i])) { if (i == row) start = n; queue[n] = i; p[n++] = tracks[i]->path; }   /* eta-send takes up to 200 */
    nqueue = n;
    decode_want(p + (start ? start - 1 : 0), n - (start ? start - 1 : 0) < 5 ? n - (start ? start - 1 : 0) : 5);
    play_files(p, n, start);
}
static void near_queue(int at_)   /* what plays and what comes next: their keys are heard while music plays */
{
    static char id[NEAR_MOST][2300];
    const char *p[NEAR_MOST];
    int n = 0;
    for (int i = at_ < 0 ? 0 : at_; i < nqueue && n < NEAR_MOST; i++) {
        if (queue[i] < 0) continue;
        album_id(tracks[queue[i]], id[n], sizeof id[n]);
        if (!n || strcmp(id[n], id[n - 1])) { p[n] = id[n]; n++; }
    }
    library_near(IN_QUEUE, p, n);
}
/* An album from the library, in the format that song is in: it joins the end of the playlist, unless it is there already, and plays. */
void play_album(const album *a, int song_)
{
    int from, n;
    album_version(a, song_, &from, &n);
    song *const *s = a->songs + from;
    n -= from;
    for (int i = 0; i + n <= ntracks; i++) {
        int k = 0;
        while (k < n && !strcmp(tracks[i + k]->path, s[k]->path)) k++;
        if (k == n) { play_row(i + song_ - from); return; }
    }
    int at_ = ntracks;
    add_songs(s, n);
    play_row(at_ + song_ - from);
}
static int first_picked(void) { for (int i = 0; i < ntracks; i++) if (picked[i]) return i; return -1; }
void play_pause(void)
{
    if (playing) { run("play toggle"); return; }
    int r = browsing ? -1 : first_picked();
    for (int i = 0; r < 0 && i < ntracks; i++) if (playable(tracks[i])) r = i;
    if (r >= 0) play_row(r);
}
void show_artist(const char *name) { if (covers_artist(name)) { browsing = true; set_setting(L"library", 1); redraw(); } }
static void browse(bool on) { browsing = on; set_setting(L"library", on); V.focus_id = 0; search_open(false); redraw(); }
static void to_covers(void) { covers_open(NULL); browse(true); }

static void added_here(added *a)
{
    char id[2300] = "", other[2300];
    int albums = 0;
    loading--;
    for (int i = 0; i < a->n && albums < 2; i++) { album_id(a->s[i], other, sizeof other); if (!albums || strcmp(id, other)) { albums++; strcpy(id, other); } }
    if (!a->n) message(a->folders ? L"There is no music in this folder that ETA Player can play." : L"ETA Player can't play this file.");
    else if (a->dropped && a->folders) {   /* folders join the library: one album shows there, several are a playlist too */
        for (int i = 0; i < a->ndirs; i++) library_add(a->dirs[i]);
        if (albums == 1 && !a->files) { covers_open(id); browse(true); } else { add_songs(a->s, a->n); browse(false); }
    } else { add_songs(a->s, a->n); if (a->dropped) browse(false); }
    added_free(a);
    redraw();
}
static void read_here(added *a, bool last)
{
    int r = 0;
    for (int i = 0; i < a->n; i++) {
        while (r < ntracks && strcmp(tracks[r]->path, a->s[i]->path)) r++;
        if (r == ntracks) { r = 0; continue; }   /* taken off meanwhile */
        song_drop(tracks[r]);
        tracks[r++] = song_ref(a->s[i]);
    }
    if (last) loading--;
    added_free(a);
    redraw();
}

int pick_paths(bool folders, char ***out)
{
    IFileOpenDialog *d;
    IShellItemArray *all = NULL;
    DWORD n = 0, o = 0;
    int got = 0;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d))) return 0;
    IFileOpenDialog_GetOptions(d, &o);
    IFileOpenDialog_SetOptions(d, o | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | (folders ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    if (!folders) IFileOpenDialog_SetFileTypes(d, 2, ((COMDLG_FILTERSPEC[]){ { L"Music", L"*.flac;*.wav;*.wave;*.aif;*.aiff;*.aifc;*.dsf;*.dff;*.m4a;*.mp3;*.aac;*.wma" }, { L"All files", L"*.*" } }));
    IFileOpenDialog_SetTitle(d, folders ? L"Add a folder of music" : L"Add music");
    if (SUCCEEDED(IFileOpenDialog_Show(d, win)) && SUCCEEDED(IFileOpenDialog_GetResults(d, &all)) && SUCCEEDED(IShellItemArray_GetCount(all, &n)) && n && (*out = calloc(n, sizeof(char *))))
        for (DWORD i = 0; i < n; i++) {
            IShellItem *it;
            wchar_t *p;
            char u[3 * LONG_PATH];
            if (FAILED(IShellItemArray_GetItemAt(all, i, &it))) continue;
            if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) { if (((*out)[got] = _strdup(utf8(p, u, sizeof u)))) got++; CoTaskMemFree(p); }
            IShellItem_Release(it);
        }
    if (all) IShellItemArray_Release(all);
    IFileOpenDialog_Release(d);
    return got;
}
static void add(bool folders)
{
    char **p = NULL;
    int n = pick_paths(folders, &p);
    if (n) { loading++; add_paths(p, n, false); redraw(); } else free(p);
}
static void dropped(HDROP d)
{
    UINT n = DragQueryFileW(d, 0xFFFFFFFF, NULL, 0);
    char **p = calloc(n + 1, sizeof *p), u[3 * LONG_PATH];
    wchar_t w[LONG_PATH];
    int k = 0;
    for (UINT i = 0; p && i < n; i++) if (DragQueryFileW(d, i, NULL, 0) < N(w) && DragQueryFileW(d, i, w, N(w)) && (p[k] = _strdup(utf8(w, u, sizeof u)))) k++;
    DragFinish(d);
    SetForegroundWindow(win);
    if (k == 1 && rx_file(p[0])) { free(p[0]); k = 0; }
    if (k) { loading++; add_paths(p, k, true); } else free(p);
}

/* ---- what plays ---- */

static void on_player(const char *j)
{
    static double was_at, was_long;
    static int was_index = -1;
    static bool was_playing;
    char pl[2048], t[600], k[40];
    wchar_t w[300];
    jsub(j, "player", pl, sizeof pl);
    playing = pl[0] == '{';
    int idx = playing ? (int)jnum_or(pl, "index", -1) : -1, row = -1;   /* 0-based on Linux and Windows */
    if (idx >= 0 && idx < nqueue) row = queue[idx];
    else if (playing && !nqueue) {   /* it played on while ETA Player was closed: by the file's name */
        jraw(pl, "track", t, sizeof t);
        for (int i = 0; t[0] && row < 0 && i < ntracks; i++) { const char *f = strrchr(tracks[i]->path, '\\'); f = f ? f + 1 : tracks[i]->path; if (!strncmp(f, t, strlen(t)) && (!f[strlen(t)] || f[strlen(t)] == '.')) row = i; }
    }
    jraw(pl, "state", k, sizeof k);
    bool pausing = !strcmp(k, "pausing");   /* the receiver doesn't answer, and plays the songs it has stored */
    paused = pausing || !strcmp(k, "paused");
    bool runs = playing && !paused && strcmp(k, "loading");
    if (row != now_row && row >= 0 && idx >= 0) {   /* decoded songs: what is kept moves along */
        const char *p[5];
        int n = 0;
        for (int i = idx > 0 ? idx - 1 : 0; i < nqueue && n < 5; i++) if (queue[i] >= 0) p[n++] = tracks[queue[i]]->path;
        decode_want(p, n);
        near_queue(idx);
    }
    now_row = row;
    position = playing ? jnum_or(pl, "position_s", 0) : 0;
    duration = playing ? jnum_or(pl, "duration_s", 0) : 0;
    if (held >= 0 && !holding && now_s() > held_until) held = -1;
    const song *s = row >= 0 ? tracks[row] : NULL;
    if (s) wide(s->title, now_title, N(now_title)); else if (playing) jstr(pl, "track", now_title, N(now_title)); else wcscpy(now_title, L"Not Playing");
    now_more[0] = 0;
    if (s) swprintf(now_more, N(now_more), L"%ls%ls%ls", W(s->artist), s->artist[0] && s->album[0] ? L" \u2014 " : L"", W(s->album));
    double dsd = jnum_or(pl, "dsd_rate", 0), rate = jnum_or(pl, "rate", 0);
    now_quality[0] = 0;
    if (jstr(pl, "error", w, N(w))[0]) swprintf(now_quality, N(now_quality), L"%ls", w);
    else if (pausing) wcscpy(now_quality, L"Pausing\u2026");
    else if (!strcmp(k, "loading")) wcscpy(now_quality, L"Loading into RAM\u2026");
    else if (s && lossy(s)) swprintf(now_quality, N(now_quality), L"%hs, decoded by Windows: not bit-perfect \u00b7 %g kHz", s->f.kind, rate / 1000);
    else if (dsd > 0) swprintf(now_quality, N(now_quality), L"Bit-perfect \u00b7 DSD%g \u00b7 %ls", dsd / 44100, jbool(pl, "dop") ? L"DoP" : L"native DSD");
    else if (playing && rate > 0) swprintf(now_quality, N(now_quality), L"Bit-perfect \u00b7 %d-bit / %g kHz", atoi(jraw(pl, "format", k, sizeof k) + strcspn(k, "0123456789")), rate / 1000);
    /* eta-send gets its queue when a song is started. When it ends, whatever stands below it in the playlist comes next: songs added meanwhile, or a list longer than eta-send takes. */
    int last = nqueue ? queue[nqueue - 1] : -1;
    if (j && !playing && was_playing && was_index == nqueue - 1 && last >= 0 && was_long > 0 && was_at > was_long - 3)   /* not when it was stopped */
        for (int i = last + 1; i < ntracks; i++) if (playable(tracks[i])) { play_row(i); break; }
    was_at = position; was_long = duration; was_index = idx; was_playing = runs;
    keys_tell();
}

double shown_at(void) { return held >= 0 ? held : position; }
void seek_line(view *v, box b, int id)
{
    bool can = playing && duration > 0, hot = can && (is_hot(v, id, 0) || is_down(v, id, 0));
    wchar_t a[16], z[16];
    mmss(shown_at(), a); mmss(duration, z);
    spot *s = spot_add(v, b, id, 0, ROLE_SLIDER, F(L"Position: %ls of %ls", a, z));
    s->off = !can;
    float h = hot ? 6 : 3, k = duration > 0 ? (float)fmin(fmax(shown_at() / duration, 0), 1) : 0;
    round_box(v, at(b.x, b.y + (b.h - h) / 2, b.w, h), 3, fg(0.2f));
    round_box(v, at(b.x, b.y + (b.h - h) / 2, b.w * k, h), 3, fg(0.75f));
}
static void seek(double to) { held = to; held_until = now_s() + 1; run("play seek %.1f", to); redraw(); }   /* held: until the new position arrives */
void seek_drag(int phase, box b, float x)
{
    if (!playing || duration <= 0) return;
    held = fmin(fmax((x - b.x) / b.w, 0), 1) * duration;
    holding = phase != RELEASE;
    if (!holding) seek(held);
    redraw();
}

/* ---- drawing ---- */

static float header(view *v, float y, const song *t)
{
    float x = 28, h = art ? 262 : 206;
    bool one = true;
    for (int i = 0; one && i < ntracks; i++) one = strcmp(tracks[i]->album, t->album) || !strcmp(tracks[i]->artist, t->artist);
    spot_add(v, at(0, y, v->w, h), P_TOP, 0, ROLE_AREA, L"");
    if (art) {
        shadow(v, at(28, y + 16, 230, 230), 0, 14, 8, 0.35f);
        cover_box(v, t->path, t->changed, at(28, y + 16, 230, 230));
        spot_add(v, at(28, y + 16, 230, 230), P_NOTHING, 0, ROLE_AREA, L"");
        x += 262;
    }
    float w = v->w - x - 28;
    const wchar_t *name = W(t->album[0] ? t->album : t->title), *who = one ? W(t->artist) : L"Various Artists";
    float th = para(NULL, 0, 0, w, name, 28, BOLD, LEFT, art ? 2 : 1, fg(1)), all = th + 4 + (who[0] ? 34 : 0) + 22 + 20 + 36, q = y + (h - all) / 2;
    para(v, x, q, w, name, 28, BOLD, LEFT, art ? 2 : 1, fg(1));
    q += th + 4;
    if (who[0]) {
        float ww = fminf(text_width(who, 22, REGULAR), w);
        spot *s = spot_add(v, at(x, q, ww, 32), P_ARTIST, 0, ROLE_BUTTON, who);
        wcscpy(s->tip, L"Show only this artist in the library");
        text(v, at(x, q, w, 32), who, 22, REGULAR, LEFT, fg(is_hot(v, P_ARTIST, 0) ? 0.7f : 1));
        q += 34;
    }
    char l[60];
    sound_label(t->f, l, sizeof l);
    text(v, at(x, q, w, 20), W(l), 13, SEMIBOLD, LEFT, fg(0.6f));
    q += 42;
    bool on = playing && !paused;
    box b = at(x, q, 130, 36);
    spot_add(v, b, P_TOP_PLAY, 0, ROLE_BUTTON, on ? L"Pause" : L"Play");
    round_box(v, b, 18, fg(is_hot(v, P_TOP_PLAY, 0) ? 0.85f : 1));
    ink back = dark ? grey(0, 1) : grey(1, 1);
    icon(v, b.x + 36, b.y + 18, on ? 0xE769 : 0xF5B0, 15, back);
    text(v, at(b.x + 54, b.y, 70, 36), on ? L"Pause" : L"Play", 16, SEMIBOLD, LEFT, back);
    b = at(x + 142, q, 36, 36);
    round_box(v, b, 18, fg(0.12f));
    click_button(v, b, P_ADD, 1, L"Add files or folders");
    icon(v, b.x + 18, b.y + 18, 0xE710, 15, fg(1));
    return h;
}

static void row(view *v, int i, box b, bool mixed)
{
    const song *t = tracks[i];
    bool now = i == now_row, can = playable(t);
    wchar_t len[16];
    char q[40];
    if (t->seconds > 0) mmss(t->seconds, len); else len[0] = 0;
    spot *s = spot_add(v, b, P_ROW, i, ROLE_ROW, F(L"%ls%ls%ls%ls%ls", W(t->title), t->artist[0] ? L", " : L"", W(t->artist), now ? L", " : L"", now ? paused ? L"paused" : L"playing" : L""));
    s->on = picked[i];
    bool hot = is_hot(v, P_ROW, i) || is_hot(v, P_ROW_MORE, i);
    if (picked[i] || hot) round_box(v, at(b.x - 14, b.y + 1, b.w + 28, b.h - 2), 8, fg(picked[i] ? 0.16f : 0.06f));
    else if (i) fill(v, at(b.x + 40, b.y, b.w - 40, 1), fg(0.08f));
    float x = b.x, r = b.x + b.w;
    if (now) icon(v, x + 13, b.y + b.h / 2, paused ? 0xE769 : 0xE767, 15, fg(1)); else text(v, at(x - 6, b.y, 32, b.h), F(L"%d", i + 1), 14, REGULAR, RIGHT, fg(0.55f));
    x += 40;
    if (mixed && art) { cover_box(v, t->path, t->changed, at(x, b.y + (b.h - 40) / 2, 40, 40)); x += 54; }
    r -= 26;
    if (hot || picked[i]) { if (click_button(v, at(r, b.y + b.h / 2 - 14, 28, 28), P_ROW_MORE, i, L"More")) {} icon(v, r + 14, b.y + b.h / 2, 0xE712, 14, fg(0.8f)); }
    r -= 66;
    text(v, at(r, b.y, 58, b.h), len, 14, REGULAR, RIGHT, fg(0.6f));
    r -= 106;
    sound_quality(t->f, q, sizeof q);
    text(v, at(r, b.y, 98, b.h), t->f.kind[0] && !can ? L"can't play" : W(q), 14, REGULAR, LEFT, fg(can ? 0.6f : 0.4f));
    if (mixed) { float w = fminf(190, (r - x) * 0.4f); r -= w + 14; text(v, at(r, b.y, w, b.h), W(t->album), 14, REGULAR, LEFT, fg(0.6f)); }
    if (mixed && t->artist[0]) {
        text(v, at(x, b.y + b.h / 2 - 20, r - x - 14, 20), W(t->title), 14, now ? SEMIBOLD : REGULAR, LEFT, fg(can ? 1 : 0.5f));
        text(v, at(x, b.y + b.h / 2, r - x - 14, 18), W(t->artist), 13, REGULAR, LEFT, fg(0.6f));
    } else text(v, at(x, b.y, r - x - 14, b.h), W(t->title), 14, now ? SEMIBOLD : REGULAR, LEFT, fg(can ? 1 : 0.5f));
}

static bool several_albums(void) { for (int i = 1; i < ntracks; i++) if (strcmp(tracks[i]->album, tracks[0]->album)) return true; return false; }
static float row_height(void) { return several_albums() ? 52 : 42; }

static void playlist(view *v, box b)
{
    if (!ntracks) {
        float y = b.y + (b.h - BELOW) / 2 - 90;
        if (loading) { text(v, at(0, y + 60, v->w, 30), L"Loading playlist\u2026", 16, REGULAR, CENTRE, fg(0.6f)); return; }
        icon(v, v->w / 2, y + 24, 0xEC4F, 44, fg(0.5f));
        text(v, at(0, y + 62, v->w, 34), L"Drop music here", 22, BOLD, CENTRE, fg(1));
        para(v, v->w / 2 - 260, y + 100, 520, L"FLAC, Apple Lossless, WAV or AIFF (DSF and DFF in beta): files or whole folders. Each track plays bit-perfect from RAM. MP3, AAC and WMA play too, decoded by Windows.", 14, REGULAR, CENTRE, 4, fg(0.6f));
        box a = at(v->w / 2 - 75, y + 176, 150, 34);
        spot_add(v, a, P_ADD, 1, ROLE_BUTTON, L"Add Music\u2026");
        round_box(v, a, 17, fg(is_hot(v, P_ADD, 1) ? 0.2f : 0.12f));
        text(v, a, L"Add Music\u2026", 14, SEMIBOLD, CENTRE, fg(1));
        return;
    }
    bool mixed = several_albums();
    float rh = row_height(), top = art ? 262 : 206;
    double sum = 0;
    tall = top + rh * (float)ntracks + 52 + BELOW;
    clip_push(v, b);
    scroll = fminf(fmaxf(scroll, 0), fmaxf(tall - b.h, 0));
    float y = b.y - scroll;
    if (y + top > b.y) header(v, y, tracks[now_row >= 0 ? now_row : 0]);
    y += top;
    int from = (int)fmaxf((b.y - y) / rh, 0);
    for (int i = from; i < ntracks && y + rh * (float)i < b.y + b.h; i++) row(v, i, at(28, y + rh * (float)i, v->w - 56, rh), mixed);
    for (int i = 0; i < ntracks; i++) sum += tracks[i]->seconds;
    text(v, at(28, y + rh * (float)ntracks + 10, v->w - 56, 30), F(L"%d song%ls, %d minutes", ntracks, ntracks == 1 ? L"" : L"s", (int)(sum / 60)), 14, REGULAR, LEFT, fg(0.6f));
    scroll_bar(v, at(v->w - 14, b.y, 14, b.h - BELOW), &scroll, tall - BELOW, P_SCROLL);
    clip_pop(v);
}

static void capsule(view *v)
{
    float w = fminf(v->w - 56, 860), x = (v->w - w) / 2, y = v->h_ - 82;
    box b = at(x, y, w, 66);
    shadow(v, b, 33, 16, 6, dark ? 0.4f : 0.2f);
    round_box(v, b, 33, solid(dark ? 0.1f : 0.12f));
    round_line(v, b, 33, 1, dark ? grey(1, 0.18f) : grey(1, 0.9f));
    spot_add(v, b, P_NOTHING, 1, ROLE_AREA, L"");
    float m = y + 33;
    x += 18;
    click_button(v, at(x, m - 17, 34, 34), P_PREV, 0, L"Previous"); icon(v, x + 17, m, 0xE892, 18, fg(1));
    click_button(v, at(x + 40, m - 20, 40, 40), P_PLAY, 0, playing && !paused ? L"Pause" : L"Play"); icon(v, x + 60, m, playing && !paused ? 0xE769 : 0xF5B0, 24, fg(1));
    click_button(v, at(x + 86, m - 17, 34, 34), P_NEXT, 0, L"Next"); icon(v, x + 103, m, 0xE893, 18, fg(1));
    x += 134;
    const song *s = now_row >= 0 ? tracks[now_row] : NULL;
    if (art) {
        spot *q = spot_add(v, at(x, m - 20, 40, 40), P_COVER, 0, ROLE_BUTTON, L"Small Player");
        wcscpy(q->tip, L"Small player");
        cover_box(v, s ? s->path : NULL, s ? s->changed : 0, at(x, m - 20, 40, 40));
        x += 58;
    }
    float r = b.x + b.w - 30;
    wchar_t a[16], z[16];
    mmss(shown_at(), a); mmss(duration, z);
    const wchar_t *t = F(L"%ls / %ls", a, z);
    float side = fminf(fmaxf(text_width(t, 12, REGULAR), text_width(now_quality, 12, REGULAR)) + 2, (r - x) * 0.55f);
    text(v, at(r - side, y + 8, side, 17), t, 12, REGULAR, RIGHT, fg(0.6f));
    text(v, at(r - side, y + 25, side, 17), now_quality, 12, REGULAR, RIGHT, fg(0.6f));
    text(v, at(x, y + 7, r - side - x - 12, 19), now_title, 14, SEMIBOLD, LEFT, fg(1));
    text(v, at(x, y + 25, r - side - x - 12, 18), now_more, 13, REGULAR, LEFT, fg(1));
    seek_line(v, at(x, y + 45, r - x, 14), P_SEEK);
}

static void segment(view *v, box b, int id, const wchar_t *name, bool on)
{
    spot_add(v, b, id, 0, ROLE_RADIO, name)->on = on;
    if (on) round_box(v, b, 14, dark ? grey(1, 0.24f) : grey(1, 1)); else if (is_hot(v, id, 0)) round_box(v, b, 14, fg(0.06f));
    text(v, b, name, 14, on ? SEMIBOLD : REGULAR, CENTRE, fg(1));
}
static float search_at;   /* where the search bubble hangs */
static float pill_right(void) { return V.w - 12 - (350 - 132) * panel_room(); }
static void bar(view *v)
{
    spot_add(v, at(0, 0, v->w, BAR), P_BAR, 0, ROLE_AREA, L"");
    round_box(v, at(16, 9, 170, 34), 17, fg(0.09f));
    segment(v, at(19, 12, 82, 28), P_LIST, L"Playlist", !browsing);
    segment(v, at(101, 12, 82, 28), P_LIBRARY, L"Library", browsing);
    if (browsing) covers_order(v, 198, 9);
    float x = pill_right() - 132 - 12;
    static const wchar_t *const NAMES[] = { L"More", L"Add files or folders", L"Search your music (Ctrl+F)" };
    int ids[] = { P_MORE, browsing ? P_FOLDERS : P_ADD, P_SEARCH };
    wchar_t codes[] = { 0xE712, browsing ? 0xE8B7 : 0xE710, 0xE721 };
    for (int i = 0; i < 3; i++) {
        x -= 38;
        click_button(v, at(x, 8, 36, 36), ids[i], 0, i == 1 && browsing ? L"Music folders" : NAMES[i]);
        icon(v, x + 18, 26, codes[i], 17, fg(1));
        if (i == 2) search_at = x + 18;
    }
    if (loading || (browsing && lib_doing)) text(v, at(x - 130, 8, 122, 36), loading ? L"Reading music\u2026" : L"", 13, REGULAR, RIGHT, fg(0.6f));
    if (panel_room() < 1) {
        box b = at(pill_right() - 132, 8, 132, 36);
        round_box(v, b, 18, fg(is_hot(v, P_PILL, 0) ? 0.16f : 0.09f));
        panel_pill(v, b, P_PILL, 14);
    }
}

static void caption(void)   /* the title bar in the window's colour: Windows 11; on 10 it is dark or light */
{
    static COLORREF was = CLR_INVALID;
    static int was_dark = -1;
    ink c = browsing ? covers_floor() : wash();
    COLORREF n = RGB((int)(c.r * 255 + 0.5f), (int)(c.g * 255 + 0.5f), (int)(c.b * 255 + 0.5f));
    if (was_dark != dark) { BOOL d = dark; DwmSetWindowAttribute(win, 20, &d, sizeof d); was_dark = dark; }   /* DWMWA_USE_IMMERSIVE_DARK_MODE */
    if (was != n) { DwmSetWindowAttribute(win, 35, &n, sizeof n); was = n; }   /* DWMWA_CAPTION_COLOR */
}

static void paint(void)
{
    view *v = &V;
    caption();
    if (!view_begin(v, browsing ? covers_floor() : wash())) return;
    box in = at(0, BAR, v->w, v->h_ - BAR);
    if (browsing) covers_draw(v, in, BELOW); else playlist(v, in);
    bar(v);
    capsule(v);
    if (tag_on && !panel_open && panel_room() <= 0) panel_tag(v, v->w - 12, BAR);
    if (panel_open || panel_room() > 0) panel_draw(v, at(v->w - 362, 8, 350, v->h_ - 8 - BELOW));
    if (finding) search_draw(v, fminf(search_at + 210, v->w - 12), BAR);
    view_end(v);
    access_focus(v);
}

/* ---- the notification area ---- */

static bool tray_wanted(void) { return !RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ, NULL, NULL, NULL); }
static void tray(DWORD msg, const wchar_t *tip, const wchar_t *info)
{
    NOTIFYICONDATAW n = { .cbSize = sizeof n, .hWnd = win, .uID = 1, .uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE, .uCallbackMessage = WM_APP_TRAY, .hIcon = icon_small };
    swprintf(n.szTip, N(n.szTip), L"%.127ls", tip ? tip : L"ETA Player");
    if (info) {
        n.uFlags |= NIF_INFO;
        n.dwInfoFlags = NIIF_INFO;
        wcscpy(n.szInfoTitle, L"Waiting to pair");
        swprintf(n.szInfo, N(n.szInfo), L"%.255ls", info);
    }
    Shell_NotifyIconW(msg, &n);
}
static void set_tray(bool on)
{
    if (on) {
        wchar_t exe[LONG_PATH], v[LONG_PATH + 16];
        GetModuleFileNameW(NULL, exe, N(exe));
        swprintf(v, N(v), L"\"%ls\" --tray", exe);
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, REG_SZ, v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t)));
        tray(NIM_ADD, NULL, NULL);
    } else { RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE); tray(NIM_DELETE, NULL, NULL); }
}
static void show(void)
{
    if (small_win) { SetForegroundWindow(small_win); return; }
    ShowWindow(win, IsIconic(win) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(win);
}

/* Inno Setup's uninstaller when ETA came from the installer, else the zip's uninstall.ps1 next to this exe. */
static void uninstall(void)
{
    if (MessageBoxW(win, L"This removes Speakers (ETA), ETA Direct, eta-send and its logon task, this PC's settings and ETA Player. "
                         L"The receiver keeps its own pairing list. Test signing stays on.\n\nUninstall ETA?",
                    L"Uninstall ETA", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
    wchar_t p[LONG_PATH], exe[LONG_PATH], args[LONG_PATH + 80];
    const wchar_t *pd = _wgetenv(L"ProgramData");
    swprintf(p, N(p), L"%ls\\ETA Setup\\unins000.exe", pd ? pd : L"C:\\ProgramData");
    INT_PTR r;
    if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) r = (INT_PTR)ShellExecuteW(win, L"open", p, L"/SILENT", NULL, SW_SHOWNORMAL);
    else {
        GetModuleFileNameW(NULL, exe, N(exe));
        wchar_t *e = wcsrchr(exe, '\\');
        if (e) *e = 0;
        swprintf(args, N(args), L"-NoProfile -ExecutionPolicy Bypass -File \"%ls\\uninstall.ps1\"", exe);
        r = (INT_PTR)ShellExecuteW(win, L"runas", L"powershell.exe", args, NULL, SW_SHOWNORMAL);
    }
    if (r > 32) DestroyWindow(win);   /* the uninstaller removes this exe too */
}

/* ---- what clicks do ---- */

static void more(void)
{
    bool kept = tray_wanted();
    const wchar_t *const t[] = { L"Stop", L"Show Album Art", L"Small Player\tCtrl+Shift+M", NULL, L"Keep in Notification Area (Start with Windows)", L"Check for Updates\u2026", L"Uninstall ETA\u2026", NULL, L"Exit" };
    const int ids[] = { playing ? 1 : 0, art ? -2 : 2, 3, 0, kept ? -4 : 4, 5, 6, 0, 7 };
    switch (menu(win, t, ids, N(ids))) {
    case 1: run("play stop"); break;
    case 2: art = !art; set_setting(L"art", art); redraw(); break;
    case 3: small_show(true); break;
    case 4: set_tray(!kept); break;
    case 5: update_check(); break;
    case 6: uninstall(); break;
    case 7: DestroyWindow(win); break;
    }
}
static void folders(void)
{
    const wchar_t *t[40] = { L"Add Folder\u2026", L"Look for Changed Files", L"Read Everything Again" };
    int n = lib ? lib->nfolders : 0, ids[40] = { 1, n ? 2 : 0, n ? 3 : 0 }, k = 3;
    if (n) { t[k] = NULL; ids[k++] = 0; t[k] = lib->nmissing ? L"Remove from Library (some can't be read now)" : L"Remove from Library"; ids[k++] = 0; }
    static wchar_t names[30][300];
    for (int i = 0; i < n && k < 40 && i < 30; i++) { t[k] = wide(lib->folders[i], names[i], 300); ids[k++] = 10 + i; }
    int r = menu(win, t, ids, k);
    if (r == 1) {
        char **p = NULL;
        int m = pick_paths(true, &p);
        for (int i = 0; i < m; i++) { library_add(p[i]); free(p[i]); }
        free(p);
    } else if (r == 2) library_look(LOOK_CHANGED);
    else if (r == 3) library_look(LOOK_EVERYTHING);
    else if (r >= 10 && lib && r - 10 < lib->nfolders) { char *f = _strdup(lib->folders[r - 10]); if (f) { library_remove(f); remove_rows(gone_folder, f); free(f); } }
}
static void add_menu(void)
{
    const wchar_t *const t[] = { L"Add Files\u2026\tCtrl+O", L"Add Folder\u2026" };
    int r = menu(win, t, (const int[]){ 1, 2 }, 2);
    if (r) add(r == 2);
}
static void pick_row(int i)
{
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if (i < 0 || i >= ntracks) return;
    if (shift && anchor_row >= 0) { int a = anchor_row < i ? anchor_row : i, z = anchor_row < i ? i : anchor_row; for (int k = 0; k < ntracks; k++) picked[k] = k >= a && k <= z; }
    else if (ctrl) { picked[i] = !picked[i]; anchor_row = i; }
    else { for (int k = 0; k < ntracks; k++) picked[k] = k == i; anchor_row = i; }
    redraw();
}
static void row_menu(int i)
{
    if (i < 0 || i >= ntracks) return;
    if (!picked[i]) { for (int k = 0; k < ntracks; k++) picked[k] = k == i; anchor_row = i; redraw(); }
    const wchar_t *const t[] = { L"Play", L"Remove from Playlist\tDel" };
    int r = menu(win, t, (const int[]){ 1, 2 }, 2);
    if (r == 1) play_row(i); else if (r == 2) remove_rows(gone_picked, NULL);
}

void press_id(view *v, int id, int arg, bool again)
{
    if (id >= ID_SMALL) { small_press(id); return; }
    if (id >= ID_PANEL) { panel_click(v, id, arg); return; }
    if (id >= ID_COVERS) { covers_click(v, id, arg, again); return; }
    switch (id) {
    case P_LIST: browse(false); break;
    case P_LIBRARY: browse(true); break;
    case P_SEARCH: search_open(!finding); break;
    case P_ADD: add_menu(); break;
    case P_FOLDERS: folders(); break;
    case P_MORE: more(); break;
    case P_PILL: panel_show(true); break;
    case P_PREV: run("play prev"); break;
    case P_PLAY: case P_TOP_PLAY: play_pause(); break;
    case P_NEXT: run("play next"); break;
    case P_COVER: small_show(true); break;
    case P_ROW: if (again) play_row(arg); break;
    case P_ROW_MORE: row_menu(arg); break;
    case P_ARTIST: if (ntracks) {
        const song *t = tracks[now_row >= 0 ? now_row : 0];
        bool one = true;
        for (int i = 0; one && i < ntracks; i++) one = strcmp(tracks[i]->album, t->album) || !strcmp(tracks[i]->artist, t->artist);
        show_artist(one ? t->artist : "Various Artists");
    }
    break;
    case P_TOP: case P_BAR: if (browsing || ntracks) to_covers(); break;
    }
}

static spot *find(view *v, int id, int arg) { for (int i = v->nspots; i-- > 0;) if (v->spots[i].id == id && v->spots[i].arg == arg) return &v->spots[i]; return NULL; }
static void drag(view *v, int phase, float x, float y)
{
    int id = v->down_id, arg = v->down_arg;
    spot *s = find(v, id, arg);
    if (id == P_SEEK && s) seek_drag(phase, s->b, x);
    else if (id == P_SCROLL && s) scroll_drag(s->b, &scroll, tall - BELOW, y);
    else if (id >= ID_COVERS && id < ID_PANEL) covers_drag(v, phase, id, arg, down_x, x, y, moved);
    else if (id >= ID_PANEL && id < ID_SMALL) panel_drag(v, phase, id, arg, x);
}
static void tip(const spot *s)
{
    static int was_id, was_arg;
    int id = s && s->tip[0] ? s->id : 0, arg = id ? s->arg : 0;
    if (id == was_id && arg == was_arg) return;
    was_id = id; was_arg = arg;
    TTTOOLINFOW t = { .cbSize = sizeof t, .hwnd = win, .uId = 1, .lpszText = (wchar_t *)(id ? s->tip : L"") };
    if (id) { float k = V.dpi / 96; t.rect = (RECT){ (LONG)(s->b.x * k), (LONG)(s->b.y * k), (LONG)((s->b.x + s->b.w) * k), (LONG)((s->b.y + s->b.h) * k) }; }
    SendMessageW(tips, TTM_POP, 0, 0);
    SendMessageW(tips, TTM_NEWTOOLRECTW, 0, (LPARAM)&t);
    SendMessageW(tips, TTM_UPDATETIPTEXTW, 0, (LPARAM)&t);
}

static void mouse(UINT msg, LPARAM lp)
{
    view *v = &V;
    if (v->dpi <= 0) return;
    float x = (float)(short)LOWORD(lp) * 96 / v->dpi, y = (float)(short)HIWORD(lp) * 96 / v->dpi;
    spot *s = spot_at(v, x, y);
    int id = s && !s->off ? s->id : 0, arg = id ? s->arg : 0;
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        twice = msg == WM_LBUTTONDBLCLK;
        v->ring = false;
        if (GetFocus() != win && !(finding && s && s->id >= ID_COVERS && s->id < ID_PANEL)) SetFocus(win);
        bool had = panel_open && !panel_holds(x, y) && id != P_PILL;   /* a click elsewhere closes it, and still does what it is for */
        if (had) panel_show(false);
        if (finding && !(s && s->id >= ID_COVERS && s->id < ID_PANEL) && id != P_SEARCH) search_open(false);
        down_x = x; down_y = y; moved = false;
        v->down_id = id; v->down_arg = arg;
        if (id) SetCapture(win);
        if (id == P_ROW) { if (!picked[arg] || GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_SHIFT) < 0) pick_row(arg); }
        else if (id) drag(v, PRESS, x, y);
        redraw();
        break;
    }
    case WM_RBUTTONUP:
        if (id == P_ROW || id == P_ROW_MORE) row_menu(arg);
        else if (id >= ID_PANEL && id < ID_SMALL) panel_drag(v, PRESS + 10, id, arg, x);   /* 10: the right button */
        break;
    case WM_MOUSEMOVE: {
        if (v->down_id) {
            if (fabsf(x - down_x) + fabsf(y - down_y) > 4) moved = true;
            drag(v, MOVE, x, y);
        }
        if (id != v->hot_id || arg != v->hot_arg) { v->hot_id = id; v->hot_arg = arg; redraw(); }
        bool on = s && s->id == P_PILL;
        if (on != over_pill) { over_pill = on; SetTimer(win, 2, on ? 250 : 80, NULL); }   /* a mouse only passing by shows nothing */
        tip(s);
        TrackMouseEvent(&(TRACKMOUSEEVENT){ sizeof(TRACKMOUSEEVENT), TME_LEAVE, win, 0 });
        break;
    }
    case WM_MOUSELEAVE:
        v->hot_id = 0;
        if (over_pill) { over_pill = false; SetTimer(win, 2, 80, NULL); }
        tip(NULL);
        redraw();
        break;
    case WM_LBUTTONUP: {
        int was = v->down_id, a = v->down_arg;
        if (!was) break;
        drag(v, RELEASE, x, y);
        v->down_id = 0;
        ReleaseCapture();
        bool slides = was == P_SEEK || was == P_SCROLL;
        if (id == was && arg == a && !slides) press_id(v, id, arg, twice);
        redraw();
        break;
    }
    }
}

/* ---- the keyboard ---- */

static bool stops(const spot *s) { return s->role != ROLE_AREA && s->role != ROLE_ROW && !s->off; }
bool tab_key(view *v, WPARAM key)
{
    if (key == VK_TAB) {
        int i = -1, step = GetKeyState(VK_SHIFT) < 0 ? -1 : 1;
        for (int k = 0; k < v->nspots; k++) if (v->spots[k].id == v->focus_id && v->spots[k].arg == v->focus_arg) i = k;
        if (i < 0 && step < 0) i = v->nspots;
        for (int n = 0; n < v->nspots; n++) {
            i = (i + step + v->nspots) % v->nspots;
            if (stops(&v->spots[i])) { v->focus_id = v->spots[i].id; v->focus_arg = v->spots[i].arg; v->ring = true; break; }
        }
        redraw();
        return true;
    }
    spot *s = v->ring && v->focus_id ? find(v, v->focus_id, v->focus_arg) : NULL;
    if (!s) return false;
    if (key == VK_ESCAPE) { v->ring = false; v->focus_id = 0; redraw(); return true; }
    if (s->role == ROLE_SLIDER) {
        int step = key == VK_RIGHT || key == VK_UP ? 1 : key == VK_LEFT || key == VK_DOWN ? -1 : 0;
        if (!step) return false;
        if (s->id == P_SEEK || s->id >= ID_SMALL) { if (playing && duration > 0) seek(fmin(fmax(shown_at() + 10 * step, 0), duration)); return true; }
        return panel_key(v, s->id, s->arg, step);
    }
    if (key == VK_RETURN || key == VK_SPACE) { press_id(v, s->id, s->arg, false); return true; }
    return false;
}

static void to_row(int i)
{
    if (!ntracks) return;
    i = i < 0 ? 0 : i >= ntracks ? ntracks - 1 : i;
    int anchor = anchor_row;
    pick_row(i);
    if (GetKeyState(VK_SHIFT) < 0 && anchor >= 0) anchor_row = anchor;
    float y = (art ? 262 : 206) + row_height() * (float)i, see = V.h_ - BAR - BELOW;
    if (y < scroll) scroll = y; else if (y + row_height() > scroll + see) scroll = y + row_height() - see;
    V.focus_id = P_ROW; V.focus_arg = i; V.ring = false;
}
static int key_row = 0;
static bool key(WPARAM k)
{
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if (ctrl && k == 'F') { search_open(true); return true; }
    if (ctrl && k == 'O') { add(false); return true; }
    if (ctrl && shift && k == 'M') { small_show(!small_win); return true; }
    if (k == VK_ESCAPE) {
        if (panel_popup()) return true;
        if (finding) { search_open(false); return true; }
        if (panel_open) { panel_show(false); return true; }
    }
    if (tab_key(&V, k)) return true;
    if (k == VK_SPACE) { play_pause(); return true; }
    if (browsing) return covers_key(k);
    int page = (int)((V.h_ - BAR - BELOW) / row_height());
    if (anchor_row < 0) key_row = -1;
    switch (k) {
    case VK_DOWN: to_row(key_row = key_row + 1 < ntracks ? key_row + 1 : ntracks - 1); return true;
    case VK_UP: to_row(key_row = key_row > 0 ? key_row - 1 : 0); return true;
    case VK_NEXT: to_row(key_row = key_row + page < ntracks ? key_row + page : ntracks - 1); return true;
    case VK_PRIOR: to_row(key_row = key_row > page ? key_row - page : 0); return true;
    case VK_HOME: to_row(key_row = 0); scroll = 0; return true;
    case VK_END: to_row(key_row = ntracks - 1); return true;
    case VK_RETURN: play_row(first_picked()); return true;
    case VK_DELETE: remove_rows(gone_picked, NULL); return true;
    case VK_APPS: row_menu(first_picked()); return true;
    case 'A': if (ctrl) { for (int i = 0; i < ntracks; i++) picked[i] = true; redraw(); return true; }
    }
    return false;
}

/* ---- the window ---- */

static void colours(void)
{
    DWORD light = 1, n = sizeof light;
    BOOL moves = TRUE;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &n);
    dark = !light;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0);
    still = !moves;
}

static void on_status(char *j)
{
    bool up = j && jbool(j, "ok");
    panel_status(j);
    on_player(up ? j : NULL);
    if (tray_wanted()) {
        static wchar_t said[600];
        const wchar_t *w = panel_waiting();
        if (w && !IsWindowVisible(win)) tray(NIM_MODIFY, said, w);
        if (wcscmp(said, panel_says())) { swprintf(said, N(said), L"%ls", panel_says()); tray(NIM_MODIFY, said, NULL); }
    }
    redraw();
}

static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == taskbar_created && taskbar_created) {   /* Explorer restarted: the tray icon is gone */
        if (tray_wanted()) tray(NIM_ADD, NULL, NULL);
        return 0;
    }
    switch (msg) {
    case WM_CREATE: win = V.h = h; DragAcceptFiles(h, TRUE); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT p;
        BeginPaint(h, &p);
        paint();
        EndPaint(h, &p);
        return 0;
    }
    case WM_SIZE: redraw(); return 0;
    case WM_GETMINMAXINFO: {
        int d = (int)GetDpiForWindow(h);
        if (d) ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){ MulDiv(1000, d, 96), MulDiv(600, d, 96) };
        return 0;
    }
    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        redraw();
        return 0;
    }
    case WM_SETTINGCHANGE: colours(); redraw(); break;
    case WM_TIMER:
        KillTimer(h, wp);
        if (wp == 1) { ticking = false; redraw(); }
        if (wp == 2) { tag_on = over_pill; redraw(); }
        if (wp == 3) covers_wheel(-1, -1, 0);   /* the wheel came to rest */
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_LBUTTONUP: case WM_MOUSEMOVE: case WM_MOUSELEAVE: case WM_RBUTTONUP: mouse(msg, lp); return 0;
    case WM_CAPTURECHANGED: if ((HWND)lp != h && V.down_id) { V.down_id = 0; holding = false; redraw(); } return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT p = { (short)LOWORD(lp), (short)HIWORD(lp) };
        ScreenToClient(h, &p);
        float x = (float)p.x * 96 / V.dpi, y = (float)p.y * 96 / V.dpi, d = (float)(short)HIWORD(wp) / WHEEL_DELTA;
        if (msg == WM_MOUSEHWHEEL) d = -d;
        if (panel_wheel(x, y, d)) return 0;
        if (browsing || finding) { if (covers_wheel(x, y, d) || browsing) return 0; }
        if (msg == WM_MOUSEWHEEL) { scroll -= d * 90; redraw(); }
        return 0;
    }
    case WM_KEYDOWN: if (key(wp)) return 0; break;
    case WM_COMMAND: if (HIWORD(wp) == EN_CHANGE && (HWND)lp == edit) search_text(); return 0;
    case WM_CTLCOLOREDIT: {
        static HBRUSH b;
        ink c = mix(solid(dark ? 0.1f : 0.12f), fg(1), 0.08f);
        COLORREF k = RGB((int)(c.r * 255 + 0.5f), (int)(c.g * 255 + 0.5f), (int)(c.b * 255 + 0.5f));
        if (b) DeleteObject(b);
        b = CreateSolidBrush(k);
        SetBkColor((HDC)wp, k);
        SetTextColor((HDC)wp, dark ? RGB(255, 255, 255) : RGB(13, 13, 13));
        return (LRESULT)b;
    }
    case WM_GETOBJECT: { LRESULT r = access_object(&V, wp, lp); if (r) return r; break; }
    case WM_APP_PRESS: { const spot *s = find(&V, (int)wp, (int)lp); press_id(&V, (int)wp, (int)lp, s && s->role == ROLE_ROW); return 0; }   /* a screen reader */
    case WM_APP_STATUS: on_status((char *)lp); free((char *)lp); return 0;
    case WM_APP_PEERS: panel_peers((char *)lp); free((char *)lp); redraw(); return 0;
    case WM_APP_ERROR: message((wchar_t *)lp); free((wchar_t *)lp); return 0;
    case WM_APP_COVER: redraw(); keys_tell(); return 0;
    case WM_APP_READ: read_here((added *)lp, wp); return 0;
    case WM_APP_ADDED: added_here((added *)lp); return 0;
    case WM_APP_SHELF: covers_news((news *)lp); redraw(); return 0;
    case WM_APP_DOING: covers_doing((wchar_t *)lp); redraw(); return 0;
    case WM_APP_RELEASE: update_answer(lp); redraw(); return 0;
    case WM_APP_NETS: panel_nets((char *)lp); redraw(); return 0;
    case WM_APP_KEY:   /* the media keys (system.c) */
        if (!playing) return 0;
        if (wp == 6) run("play next"); else if (wp == 7) run("play prev"); else if (wp == 2) run("play stop");
        else if (wp == 0 && paused) run("play resume"); else if (wp == 1 && !paused) run("play pause");
        else if (wp == 100) seek((double)lp / 1000);
        return 0;
    case WM_APP_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == NIN_BALLOONUSERCLICK) show();
        else if (LOWORD(lp) == WM_RBUTTONUP) {
            const wchar_t *const t[] = { L"Open ETA Player", playing && !paused ? L"Pause" : L"Play", L"Exit" };
            int r = menu(h, t, (const int[]){ 1, 2, 3 }, 3);
            if (r == 1) show(); else if (r == 2) play_pause(); else if (r == 3) DestroyWindow(h);
        }
        return 0;
    case WM_DROPFILES: dropped((HDROP)wp); redraw(); return 0;
    case WM_CLOSE:
        if (tray_wanted()) ShowWindow(h, SW_HIDE);   /* keeps running in the notification area */
        else DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        tray(NIM_DELETE, NULL, NULL);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int shown)
{
    (void)prev;
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc == 4 && !wcscmp(argv[1], L"--decode")) return decode_check(argv[2], argv[3]);   /* the check: eta-player --decode <music file> <out.wav> */
    bool tray_start = wcsstr(cmdline, L"--tray") != NULL;
    HWND other = FindWindowW(CLASS, NULL);
    if (other) {   /* one ETA Player: bring the running one forward */
        if (!tray_start) { ShowWindow(other, IsIconic(other) ? SW_RESTORE : SW_SHOW); SetForegroundWindow(other); }
        return 0;
    }
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    OleInitialize(NULL);
    InitCommonControlsEx(&(INITCOMMONCONTROLSEX){ sizeof(INITCOMMONCONTROLSEX), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES });
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    if (!draw_start()) { MessageBoxW(NULL, L"ETA Player can't draw: Direct2D didn't start.", L"ETA", MB_OK | MB_ICONERROR); return 1; }
    app_icon = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    icon_small = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    WNDCLASSEXW wc = { .cbSize = sizeof wc, .style = CS_DBLCLKS, .lpfnWndProc = proc, .hInstance = inst, .hIcon = app_icon, .hIconSm = icon_small, .hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW), .lpszClassName = CLASS };
    RegisterClassExW(&wc);
    colours();
    art = setting(L"art", 1);
    browsing = setting(L"library", 0);
    sort_by = (order)setting(L"order", BY_TEMPO);
    load();
    int d = (int)GetDpiForSystem();
    HWND h = CreateWindowExW(0, CLASS, L"ETA Player", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(1240, d, 96), MulDiv(800, d, 96), NULL, NULL, inst, NULL);
    if (!h) return 1;
    tips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, h, NULL, inst, NULL);
    SendMessageW(tips, TTM_ADDTOOLW, 0, (LPARAM)&(TTTOOLINFOW){ .cbSize = sizeof(TTTOOLINFOW), .uFlags = TTF_SUBCLASS, .hwnd = h, .uId = 1, .lpszText = (wchar_t *)L"" });
    SendMessageW(tips, TTM_SETMAXTIPWIDTH, 0, 320);
    covers_start(h, WM_APP_COVER);
    on_player(NULL);
    if (tray_wanted()) set_tray(true);   /* the tray icon, and the Run entry pointing at this copy */
    if (!tray_start || !tray_wanted()) ShowWindow(h, shown);
    decode_start();
    keys_start();
    library_start();
    poll_start();
    if (ntracks) { loading++; read_list(tracks, ntracks); }
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
