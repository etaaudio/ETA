/* ETA Player for Windows: Mix, the library and the player, bit-perfect. SPDX-License-Identifier: MIT
 *
 * It looks and works like the Mac's (mac/App): the playing album on its cover's colour, the library as a row of covers, the player floating below and
 * the receiver at the right. It drives eta-send's own file player over the local status socket (eta-protocol/docs/status-socket.md): every track plays from
 * eta-send's memory straight to the network, so Windows' mixer and volume are never in the way. This file has the window and the player; what plays next is in mix_list (mix.h). */
#include "app.h"
#include "modes.h"
#include <commctrl.h>
#include <dwmapi.h>
#include <time.h>

#define CLASS L"ETAPlayer"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VALUE L"ETA Player"
enum { P_MIX = ID_PLAYER, P_LIBRARY, P_SEARCH, P_SOUND, P_MORE, P_PILL, P_PREV, P_PLAY, P_NEXT, P_COVER, P_SEEK, P_NOTHING, P_BAR, P_ALBUM, P_STOP };
enum { BAR = 52, BELOW = 98 };   /* the bar's height, and the player's with the space around it */

HWND win;
bool dark, still, art = true, browsing, playing, paused;
mixlist mix_list = { .can = playable };
const song *now_song;
song *last_song;
listening heard_log;
double position, duration;
wchar_t now_title[300], now_more[600], now_quality[300];
order sort_by = BY_TEMPO;
HICON app_icon;

static view V;
static HWND tips;
static HICON icon_small;
static UINT taskbar_created;
static int now_id;       /* the row of mix_list that plays; 0: none, or a song that isn't in it */
static int wanted;       /* the row that Play means, when that isn't the last song: one that didn't start */
static bool due;         /* the next song is to play as soon as Mix has chosen one */
static int silent;       /* so many songs in a row never made a sound */
static LONG turn;        /* of the newest song that was asked for */
static int going;        /* and its row */
static LONG seen;        /* what eta-send had carried out when it was asked for the status that is looked at */
static int lost;         /* so many songs in a row had no file */
static struct { int from; double at; } stepped = { 0, -9 };   /* Next went to eta-send: from this place in its queue, and when. A status from before doesn't count */
static double stopped_at = -9, stop_until;
static bool awaited;   /* a song was asked for, and no status since says what became of it */
static bool ours, heard;   /* what plays is from the queue that eta-send got from here; and it is paused or has sound: another computer may have taken the receiver, and then the player still says that it plays */
static struct { char *path; double at, saved; } place;   /* the last song that played, how far it was, and how far on the disk: Play goes on there */
static int loading;
static double held = -1, held_until;   /* where the line is dragged to */
static bool holding, ticking, over_pill, tag_on;
static float down_x, down_y;
static bool moved;
bool twice;

/* ---- small things ---- */

double now_s(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)f.QuadPart;
}
double unix_s(void) { FILETIME t; GetSystemTimeAsFileTime(&t); return (double)((ULONGLONG)t.dwHighDateTime << 32 | t.dwLowDateTime) / 1e7 - 11644473600.0; }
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
void setting_words(const wchar_t *name, wchar_t *out, int cap) { GetPrivateProfileStringW(L"player", name, L"", out, (DWORD)cap, settings_file()); }
void set_setting_words(const wchar_t *name, const wchar_t *v) { WritePrivateProfileStringW(L"player", name, v, settings_file()); }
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
static double hue = 0.72;
ink wash(void)
{
    static glide g;
    double found = 0.72;
    if (!now_song || !art || cover_hue(now_song->path, now_song->changed, &found)) hue = found > 1 ? 0.72 : found;   /* not read yet: the colour stays */
    return glide_to(&g, hsv(hue < 0 ? 0 : hue, hue < 0 ? 0 : dark ? 0.75 : 0.34, dark ? 0.31 : 0.92), 0, 1);
}
ink calm(float turn)
{
    static glide g[3];
    double h = hue + turn / 360;
    wash();   /* finds the hue */
    return glide_to(&g[turn > 0 ? 1 : turn < 0 ? 2 : 0], hsv(hue < 0 ? 0 : h - floor(h), hue < 0 ? 0 : dark ? 0.65 : 0.75, dark ? 0.88 : 0.55), 0, 1);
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
    POINT p;
    GetCursorPos(&p);
    if (h == win && V.ring && V.focus_id)   /* opened with the keyboard: at what has it */
        for (int i = 0; i < V.nspots; i++) if (V.spots[i].id == V.focus_id && V.spots[i].arg == V.focus_arg) {
            box b = V.spots[i].b;
            p = (POINT){ (LONG)(b.x * V.dpi / 96), (LONG)((b.y + b.h) * V.dpi / 96) };
            ClientToScreen(win, &p);
        }
    return menu_at(h, p, items, ids, n);
}
void message(const wchar_t *text) { MessageBoxW(win, text, L"ETA", MB_OK | MB_ICONWARNING); }

/* ---- the list ---- */

/* %LOCALAPPDATA%\ETA\mix.txt. playlist.txt beside it is the playlist of 2.8 and before: it stays, unread, for whoever goes back to that. */
void list_changed(void)
{
    wchar_t p[LONG_PATH], q[LONG_PATH];
    FILE *f = _wfopen(app_file(L"mix.new", q), L"wb");
    redraw();
    if (!f) return;
    bool ok = list_save(&mix_list, f);
    if (!fclose(f) && ok) MoveFileExW(q, app_file(L"mix.txt", p), MOVEFILE_REPLACE_EXISTING);
}
static void list_open_saved(void)
{
    wchar_t p[LONG_PATH];
    FILE *f = _wfopen(app_file(L"mix.txt", p), L"rb");
    if (f) { list_load(&mix_list, f); fclose(f); }
}
static song *unread(const char *path)   /* until its tags are read: what its name says */
{
    tags t;
    memset(&t, 0, sizeof t);
    eta_tags_from_name(path, &t);
    song *s = song_new(path, 0, &t, false);
    eta_tags_free(&t);
    return s;
}
static void keep_last(song *s) { if (s != last_song) { song_drop(last_song); last_song = song_ref(s); } }
const song *shown_song(void) { return playing ? now_song : last_song; }
int playing_id(void) { return awaited || on_its_way() ? mix_list.now : now_id; }   /* the one that was asked for shows at once */
bool mix_picked(void) { int i = list_row(&mix_list, playing_id()); return i >= 0 && mix_list.rows[i].from == FROM_MIX; }
view *main_view(void) { return &V; }

static void save_place(void)   /* %LOCALAPPDATA%\ETA\last.txt: seconds, a tab and the path, UTF-8. player.ini would lose names in other alphabets */
{
    wchar_t p[LONG_PATH], q[LONG_PATH];
    FILE *f = place.path ? _wfopen(app_file(L"last.new", q), L"wb") : NULL;
    if (!f) return;
    bool ok = fprintf(f, "%.1f\t%s\r\n", place.at, place.path) > 0;
    if (!fclose(f) && ok) MoveFileExW(q, app_file(L"last.txt", p), MOVEFILE_REPLACE_EXISTING);
    place.saved = place.at;
}
static void load_place(void)   /* and the song itself, as the list has it, or read anew */
{
    wchar_t p[LONG_PATH];
    char l[3 * LONG_PATH + 40], *t;
    FILE *f = _wfopen(app_file(L"last.txt", p), L"rb");
    if (!f) return;
    if (fgets(l, sizeof l, f) && (t = strchr(l, '\t'))) {
        t[strcspn(t, "\r\n")] = 0;
        place.path = _strdup(t + 1); place.at = place.saved = strtod(l, NULL);
        int at_ = list_at(&mix_list);
        for (int i = at_; i >= 0 && i >= at_ - 1 && !last_song; i--) if (!strcmp(mix_list.rows[i].s->path, t + 1)) { keep_last(mix_list.rows[i].s); mix_list.now = mix_list.rows[i].id; }   /* the one before: it ended before the next song had begun */
        if (!last_song) last_song = unread(t + 1);   /* its tags come once the window is there */
    }
    fclose(f);
}
static void keep_place(const char *path, double at_)
{
    bool same = place.path && !strcmp(place.path, path);
    if (!same) { free(place.path); place.path = _strdup(path); }
    place.at = place_keep(same, place.at, at_);
    if (place_due(same, place.at, place.saved)) save_place();
}
static void on_player(const char *j);
static void pause_song(bool on, const char *cmd);

static void near_queue(void)   /* what plays and what comes next: their keys are heard while music plays */
{
    static char id[NEAR_MOST][2300];
    const char *p[NEAR_MOST];
    int n = 0;
    for (int i = list_at(&mix_list); i >= 0 && i < mix_list.n && n < NEAR_MOST; i++) {
        album_id(mix_list.rows[i].s, id[n], sizeof id[n]);
        if (!n || strcmp(id[n], id[n - 1])) { p[n] = id[n]; n++; }
    }
    library_near(IN_QUEUE, p, n);
}
static void decode_near(int row)   /* the song before, this one and the next three stay decoded */
{
    const char *p[5];
    int n = 0;
    for (int i = row > 0 ? row - 1 : 0; i < mix_list.n && n < 5; i++) if (playable(mix_list.rows[i].s)) p[n++] = mix_list.rows[i].s->path;
    decode_want(p, n);
}

static bool passing;   /* if the file of the song on its way is gone, the next one plays */
/* Gives eta-send this row, with what list_batch says. */
static void go(int row, double from, bool passes)
{
    static const char *p[200];
    int rows[200], start = 0, id = mix_list.rows[row].id;
    wanted = id; due = false;   /* Play means it, also after the warning */
    list_plays(&mix_list, id);
    list_changed();
    if (!out_may_start()) return;
    row = list_row(&mix_list, id);
    int n = list_batch(&mix_list, row, rows, &start);
    for (int i = 0; i < n; i++) p[i] = mix_list.rows[rows[i]].s->path;
    list_gave(&mix_list, rows, n);
    awaited = true; stopped_at = -9;   /* until it plays: a second click on Play means the same song */
    decode_near(row);
    going = id; passing = passes; stepped.at = -9;
    turn = play_files(p, n, start, from);
    near_queue();
}
static void say_why_not(const song *s)   /* it can't be played */
{
    wchar_t f[80];
    char l[60];
    eta_sound_label(s->f, l, sizeof l);
    message(F(L"%ls: %ls", W(s->title), s->f.channels && s->f.channels != 2 ? L"not stereo" : wide(l[0] ? l : "can't be read", f, N(f))));
}
void play_row(int row)
{
    if (row < 0 || row >= mix_list.n) return;
    const song *s = mix_list.rows[row].s;
    int id = mix_list.rows[row].id;
    if (on_its_way() && id == mix_list.now) { if (on_hold(false)) pause_song(false, "play resume"); return; }   /* it is on its way */
    if (id == now_id && playing && !awaited && ours && heard) { due = false; if (paused) run("play resume"); return; }   /* it plays already. Previous starts it again */
    if (!playable(s)) { say_why_not(s); return; }
    go(row, place.path && !strcmp(place.path, s->path) ? place.at : 0, false);
    mix_more();
}
void play_songs(song *const *s, int n, int from, source kind)
{
    if (from < 0 || from >= n) return;
    int at_ = list_stands(&mix_list, s, n);
    if (at_ >= 0) { play_row(at_ + from); return; }
    if (!playable(s[from])) { say_why_not(s[from]); return; }
    int row = list_choose(&mix_list, s, n, from, kind);
    list_changed();
    play_row(row);
}
/* An album from the library, in the format that song is in. */
void play_album(const album *a, int song_)
{
    int from, to;
    album_version(a, song_, &from, &to);
    play_songs(a->songs + from, to - from, song_ - from, FROM_ALBUM);
}

/* The list's next song. */
typedef enum { ENDED, SKIPPED, NEITHER } leaving;   /* the one before was heard to its end; Next was pressed; something else */
static void next_song(leaving how)
{
    if (how == SKIPPED && due) return;   /* it was pressed before */
    int at_ = list_at(&mix_list), r = list_following(&mix_list);
    bool chosen = at_ >= 0 && mix_list.rows[at_].from == FROM_MIX && how != NEITHER, skipped = how == SKIPPED && (awaited || on_its_way() || outcome_skips(position, duration));
    double played = awaited || on_its_way() ? 0 : position;
    song *s = chosen ? song_ref(mix_list.rows[at_].s) : NULL;
    mood by = chosen ? mix_list.rows[at_].by : SHUFFLE;
    if (r >= 0) go(r, 0, true); else due = true;   /* what plays goes on until there is one */
    if (chosen) { mix_left(s, by, skipped, played); song_drop(s); } else mix_more();
}
void songs_came(void)
{
    if (!due) return;
    due = false;
    int r = list_following(&mix_list);
    if (r >= 0) go(r, 0, true);
}
/* Only Next is a skip. If eta-send has the next song, it goes on to it without a gap; that shows at once, so that another Next goes on from there. */
void play_next(void)
{
    bool coming = awaited || on_its_way();
    int i = 0;
    if (coming || (playing && now_id && now_id == mix_list.now && !list_led(&mix_list))) { next_song(SKIPPED); return; }
    run_move("play next");
    while (i < mix_list.ngiven && mix_list.given[i] != now_id) i++;
    if (!playing || !now_id || i + 1 >= mix_list.ngiven) return;
    stepped.from = i; stepped.at = now_s();
    now_id = mix_list.given[i + 1];
    list_plays(&mix_list, now_id);
    keep_last(mix_list.rows[list_row(&mix_list, now_id)].s);
    now_song = last_song;
    position = 0;
    list_changed();
}
void play_prev(void) { stepped.at = -9; run_move("play prev"); }
/* The song never made a sound: eta-send passed over it, as over any that can't be played there. So does the list, if it was Mix's choice, but not for ever. */
static void skip_silent(void)
{
    int at_ = list_at(&mix_list);
    if (at_ < 0 || mix_list.rows[at_].from != FROM_MIX || silent >= 5 || list_following(&mix_list) < 0) return;
    silent++;
    next_song(NEITHER);
}
static bool is_going(const mix_row *r, const void *arg) { (void)arg; return r->id == going; }
static void gone(LONG n, int what)   /* the file of the song on its way isn't there */
{
    if (!still_so(n)) return;
    bool held = on_hold(false);
    int row = list_row(&mix_list, going);
    awaited = false; mix_list.ngiven = 0;
    if (row < 0) return;
    if (!passing || what == DRIVE_AWAY || ++lost > 5) {   /* Mix keeps its songs: the drive may come back */
        lost = 0; wanted = going;
        on_player(NULL);
        message(F(L"%ls can't be reached. Connect the disk it is on, then press Play again.", W(mix_list.rows[row].s->title)));
        return;
    }
    list_plays(&mix_list, going);   /* a late status may have gone back to the song before */
    list_lose(&mix_list, is_going, NULL);
    list_changed();
    next_song(NEITHER);
    if (held && on_its_way()) { hold_song(true); paused = true; }   /* Pause was for whatever comes */
}
static bool in_folder_(const mix_row *r, const void *arg) { return path_inside(r->s->path, arg); }

/* The Stop button is there while a song is loaded, playing or paused, or on its way. It also stays between two queues: the bar must not jump. */
static void stop_stays(double s) { stop_until = now_s() + s; SetTimer(win, 4, (UINT)(1000 * s) + 50, NULL); }
bool can_stop(void) { return playing || awaited || due || now_s() < stop_until; }
static bool stopping(void) { return now_s() - stopped_at < 5; }   /* the next status may still say that it plays */
void stop_music(void)
{
    if (!can_stop()) return;   /* it ended while the button was held down */
    if (awaited || on_its_way()) wanted = mix_list.now; else wanted = 0;   /* the song that was about to play, or the last one */
    awaited = due = false;
    mix_list.ngiven = 0;
    stopped_at = now_s(); stop_until = 0;
    run("play stop");
    save_place();
    on_player(NULL);   /* at once, not with the next status: a click on Pause would play */
    redraw();
}
const wchar_t *stop_name(void)   /* a receiver is free already when a song is paused, and this PC's sound may take it when it stops */
{
    if (!out_here) return L"Stop";
    return F(L"Stop and release %.120ls", out_name[0] && wcscmp(out_name, L"The output") ? out_name : L"the device");
}
static void pause_song(bool on, const char *cmd)
{
    if (!on_its_way()) { run("%s", cmd); return; }
    paused = on;
    hold_song(on);
    keys_tell();
    redraw();
}
void play_pause(void)
{
    if (playing) { pause_song(!paused, "play toggle"); return; }
    int r = list_row(&mix_list, wanted);
    if (r < 0 && last_song) {
        r = list_at(&mix_list);
        if (r < 0 || strcmp(mix_list.rows[r].s->path, last_song->path)) { r = list_choose(&mix_list, &last_song, 1, 0, PICKED); list_changed(); }   /* of an earlier version, say */
    }
    if (r < 0) r = list_following(&mix_list);
    if (r >= 0) play_row(r); else { due = true; mix_more(); }
}
void show_artist(const char *name) { if (covers_artist(name)) { browsing = true; set_setting(L"library", 1); redraw(); } }
static void browse(bool on) { browsing = on; set_setting(L"library", on); V.focus_id = 0; search_open(false); redraw(); }
/* To where the song in the play bar came from: its album, or Mix. */
static void to_origin(void)
{
    const song *s = shown_song();
    int i = list_row(&mix_list, playing ? now_id : mix_list.now);
    if (!s) return;
    if ((i < 0 || strcmp(mix_list.rows[i].s->path, s->path) || mix_list.rows[i].from == FROM_ALBUM) && covers_has_playing()) { browse(true); covers_show_playing(); }
    else { browse(false); mix_to_playing(); }
}
void to_covers(void) { int id = V.ring ? V.focus_id : 0; covers_open(NULL); browse(true); V.focus_id = id; }   /* the keyboard stays where it is in the bar */

static void added_here(added *a)   /* songs play right away, and folders join the library, where Mix can choose from them later. Mix stays as it is */
{
    loading--;
    if (a->ndirs) {
        const char *name = strrchr(a->dirs[0], '\\');
        for (int i = 0; i < a->ndirs; i++) library_add(a->dirs[i]);
        mix_told(a->ndirs == 1 ? F(L"%.150ls joins your library. ETA can choose from it once it is read.", W(name && name[1] ? name + 1 : a->dirs[0])) : F(L"%d folders join your library. ETA can choose from them once they are read.", a->ndirs));
    } else if (!a->n) message(a->folders ? L"ETA Player found no music it can play in this folder." : L"ETA Player can't play this file.");
    if (a->n) play_songs(a->s, a->n, 0, PICKED);
    added_free(a);
    redraw();
}
static void read_here(song *s)   /* the last song's tags */
{
    if (last_song && !strcmp(last_song->path, s->path) && !now_song) { keep_last(s); if (!playing && !awaited) on_player(NULL); }
    song_drop(s);
    redraw();
}

int pick_paths(int what, char ***out)
{
    bool folders = what == PICK_FOLDERS || what == PICK_TIDY;
    IFileOpenDialog *d;
    IShellItemArray *all = NULL;
    DWORD n = 0, o = 0;
    int got = 0;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d))) return 0;
    IFileOpenDialog_GetOptions(d, &o);
    IFileOpenDialog_SetOptions(d, o | (what >= PICK_PICTURE ? 0 : FOS_ALLOWMULTISELECT) | FOS_FORCEFILESYSTEM | (folders ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    if (what == PICK_PICTURE) IFileOpenDialog_SetFileTypes(d, 1, (&(COMDLG_FILTERSPEC){ L"Pictures", L"*.jpg;*.jpeg;*.png" }));
    else if (!folders) IFileOpenDialog_SetFileTypes(d, 2, ((COMDLG_FILTERSPEC[]){ { L"Music", L"*.flac;*.wav;*.wave;*.aif;*.aiff;*.aifc;*.dsf;*.dff;*.m4a;*.mp3;*.aac;*.wma" }, { L"All files", L"*.*" } }));
    IFileOpenDialog_SetTitle(d, folders ? L"Add a folder of music" : what == PICK_PICTURE ? L"Choose a cover" : L"Add music");
    if (SUCCEEDED(IFileOpenDialog_Show(d, what >= PICK_PICTURE ? tidy_win : win)) && SUCCEEDED(IFileOpenDialog_GetResults(d, &all)) && SUCCEEDED(IShellItemArray_GetCount(all, &n)) && n && (*out = calloc(n, sizeof(char *))))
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
    if (n) { loading++; add_paths(p, n); redraw(); } else free(p);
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
    if (k) { loading++; add_paths(p, k); } else free(p);
}

/* ---- what plays ---- */

static void on_player(const char *j)
{
    static double was_at, was_long;
    static int was_index = -1, was_id;
    static bool was_playing, was_there;
    static skip skipped;
    char pl[2048], t[600], k[40];
    wchar_t w[300];
    jsub(j, "player", pl, sizeof pl);
    if (j && (on_its_way() || (awaited && seen < turn))) {   /* of the song before, whose queue is gone: only how far it is. When it ends, nothing comes next but what was asked for */
        if (playing && pl[0] == '{') { position = jnum_or(pl, "position_s", 0); paused = on_hold(!strcmp(jraw(pl, "state", k, sizeof k), "paused")); }
        return;
    }
    if (j && now_s() - stepped.at < 2 && pl[0] == '{' && (int)jnum_or(pl, "index", -1) == stepped.from) return;   /* from before Next */
    bool waited = awaited;
    awaited = false;
    playing = pl[0] == '{' && !stopping();
    int idx = playing ? (int)jnum_or(pl, "index", -1) : -1, row = -1, id = idx >= 0 && idx < mix_list.ngiven ? mix_list.given[idx] : 0;   /* 0-based on Linux and Windows */
    jraw(pl, "track", t, sizeof t);
    row = list_row(&mix_list, id);
    ours = id && (row < 0 || !t[0] || plays_as(mix_list.rows[row].s->path, t));
    if (playing && !ours) {   /* it played on while ETA Player was closed, or another program such as eta-tui plays: by the file's name */
        int many = 0;   /* 01.flac may be in several albums: then it isn't known */
        row = -1;
        for (int i = 0; t[0] && i < mix_list.n; i++) if (plays_as(mix_list.rows[i].s->path, t) && (!many || strcmp(mix_list.rows[i].s->path, mix_list.rows[row].s->path))) { row = i; many++; }
        if (many > 1) row = -1;
    }
    jraw(pl, "state", k, sizeof k);
    bool pausing = !strcmp(k, "pausing");   /* the receiver doesn't answer, and plays the songs it has stored */
    paused = pausing || !strcmp(k, "paused");
    bool runs = playing && !paused && strcmp(k, "loading");
    heard = paused || out_here || !strcmp(jraw(j, "state", t, sizeof t), "STREAMING");
    now_id = row >= 0 ? mix_list.rows[row].id : 0;
    if (row >= 0) {
        keep_last(mix_list.rows[row].s);
        if (now_id != mix_list.now) { list_plays(&mix_list, now_id); list_changed(); }
        if (now_id != was_id && ours) { decode_near(list_row(&mix_list, now_id)); near_queue(); }   /* decoded songs: what is kept moves along */
        was_id = now_id;
    }
    now_song = row >= 0 ? last_song : NULL;
    if (j && !playing && was_there && queue_over(was_playing, 0, was_at, was_long)) { place.at = 0; save_place(); }   /* it played to its end, in any queue: 0. Before the next row starts, which may be the same file */
    const song *s = playing ? now_song : last_song;   /* while nothing plays the last song shows, and where it goes on */
    position = playing ? jnum_or(pl, "position_s", 0) : s && s->seconds > 0 ? place_start(place.at, s->seconds) : 0;   /* at launch its length isn't read yet */
    if (now_song && strcmp(k, "loading")) keep_place(now_song->path, position);
    if (runs && position > 0) { wanted = 0; silent = lost = 0; }   /* a song that fails before is the one that Play means, still */
    duration = playing ? jnum_or(pl, "duration_s", 0) : s ? s->seconds : 0;
    if (held >= 0 && !holding && now_s() > held_until) held = -1;
    if (s) wide(s->title, now_title, N(now_title)); else if (playing) jstr(pl, "track", now_title, N(now_title)); else wcscpy(now_title, L"Not Playing");
    now_more[0] = 0;
    if (s) swprintf(now_more, N(now_more), L"%ls%ls%ls", W(s->artist), s->artist[0] && s->album[0] ? L" \u2014 " : L"", W(s->album));
    double dsd = jnum_or(pl, "dsd_rate", 0), rate = jnum_or(pl, "rate", 0);
    now_quality[0] = 0;
    if (skip_shows(&skipped, utf8(jstr(pl, "error", w, N(w)), t, sizeof t), idx)) swprintf(now_quality, N(now_quality), L"%ls", w);
    else if (!playing && s) wcscpy(now_quality, L"Stopped");
    else if (pausing) wcscpy(now_quality, L"Pausing\u2026");
    else if (!strcmp(k, "loading")) wcscpy(now_quality, L"Loading\u2026");
    else if (jnum_or(pl, "to_rate", 0) > 0) {
        int loud = (int)jnum_or(pl, "loud", 100);
        bool cross = jbool(pl, "crossfeed"), filter = jbool(pl, "filter");
        const wchar_t *from = s && lossy(s) ? F(L"%hs \u00b7 ", s->f.kind) : L"", *v = loud < 100 ? F(L"Volume %d %% \u00b7 ", loud) : L"", *c = cross ? L"Crossfeed \u00b7 " : L"", *e = filter ? L"ETA Filter \u00b7 " : L"";
        if (jnum_or(pl, "to_dsd", 0) > 0) swprintf(now_quality, N(now_quality), L"%ls%ls%ls%lsConverted to DSD%d \u00b7 DoP", from, v, c, e, (int)jnum_or(pl, "to_dsd", 0));
        else swprintf(now_quality, N(now_quality), L"%ls%ls%ls%ls%ls to %d-bit / %g kHz", from, v, c, e, (loud < 100 || cross || filter || (out_here && s && lossy(s))) && jnum_or(pl, "to_rate", 0) == rate && strcmp(jraw(j, "dither", k, sizeof k), "off") ? L"Dithered" : L"Converted",
                 (int)jnum_or(pl, "to_bits", 0), jnum_or(pl, "to_rate", 0) / 1000);
    }
    else if (s && lossy(s)) swprintf(now_quality, N(now_quality), L"%hs, decoded by Windows: not bit-perfect \u00b7 %g kHz", s->f.kind, rate / 1000);
    else if (dsd > 0 && !jbool(pl, "bit_perfect")) swprintf(now_quality, N(now_quality), L"DSD%g \u00b7 Converted to PCM, %d-bit / %g kHz", dsd / 44100, atoi(jraw(pl, "format", k, sizeof k) + strcspn(k, "0123456789")), rate / 1000);   /* for a DAC that takes no such DSD */
    else if (dsd > 0) swprintf(now_quality, N(now_quality), L"Bit-perfect \u00b7 DSD%g \u00b7 %ls", dsd / 44100, jbool(pl, "dop") ? L"DoP" : L"native DSD");
    else if (playing && rate > 0) swprintf(now_quality, N(now_quality), L"Bit-perfect \u00b7 %d-bit / %g kHz", atoi(jraw(pl, "format", k, sizeof k) + strcspn(k, "0123456789")), rate / 1000);
    /* eta-send has only songs that can't change any more. When they are over, the list's next one starts. */
    bool over = j && !playing && was_index >= 0 && queue_over(was_playing, was_index, was_at, was_long), mute = j && !playing && !over && ((waited && turn_ok(turn)) || (was_index >= 0 && was_at <= 0 && was_there));
    bool last = ours && idx == mix_list.ngiven - 1;
    poll_often(runs && last && duration > 0 && duration - position < 2);
    if (runs && heard && s && position > 0) listening_hear(&heard_log, s, position, duration, unix_s()); else listening_rest(&heard_log);   /* at 0 nothing was heard yet: a song that goes on where it was is there until it has been wound */
    was_at = position; was_long = duration; was_index = ours ? idx : -1; was_playing = runs; was_there = playing && !paused;
    if (j && !playing && !over && !stopping() && now_s() - stepped.at < 3) { stepped.at = -9; next_song(NEITHER); }   /* the queue was over already when Next came */
    else if (over) { next_song(ENDED); stop_stays(3); } else if (mute && !stopping()) skip_silent();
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
void seek_free(void) { holding = false; held = -1; redraw(); }
void seek_drag(int phase, box b, float x)
{
    if (!playing || duration <= 0) { seek_free(); return; }   /* the song ended meanwhile */
    held = fmin(fmax((x - b.x) / b.w, 0), 1) * duration;
    holding = phase != RELEASE;
    if (!holding) seek(held);
    redraw();
}

/* ---- drawing ---- */

static void capsule(view *v)   /* it grows to the right when Stop comes, and is in the middle then: the other buttons stay where they are */
{
    static glide_x grown;
    float g = 40 * glide_place(&grown, can_stop(), 0.25), w = fminf(v->w - 56, 860 + g), x = (v->w - fminf(v->w - 56, 900)) / 2, y = v->h_ - 82;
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
    if (g > 6) {
        if (can_stop()) click_button(v, at(x + 126, m - 17, g - 6, 34), P_STOP, 0, stop_name());
        icon(v, x + 123 + g / 2, m, 0xE71A, 16, fg(g / 40));
    }
    x += 134 + g;
    const song *s = shown_song();
    if (art) {
        spot *q = spot_add(v, at(x, m - 20, 40, 40), P_COVER, 0, ROLE_BUTTON, L"Small Player");
        wcscpy(q->tip, L"Click for the small player. Double-click for where this song plays from");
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
    if (covers_has_playing()) {
        float tw = fminf(fmaxf(text_width(now_title, 14, SEMIBOLD), text_width(now_more, 13, REGULAR)), r - side - x - 12);
        spot *q = spot_add(v, at(x - 6, y + 5, tw + 12, 40), P_ALBUM, 0, ROLE_BUTTON, L"Show the album that plays");
        wcscpy(q->tip, q->name);
        if (is_hot(v, P_ALBUM, 0)) round_box(v, q->b, 8, fg(is_down(v, P_ALBUM, 0) ? 0.2f : 0.11f));
    }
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
/* DSP's icon around x and y: one period of a sine wave, smooth while anything is on, else in steps, as a DAC holds each sample.
   The Mac's SmoothSine and SteppedSine (mac/App/Crossfeed.swift). */
static void dsp_sine(view *v, float x, float y, bool smooth, float thick, ink c)
{
    enum { STEPS = 8, SMOOTH = 32 };
    const float w = 22, h = 15;
    D2D1_POINT_2F p[SMOOTH + 1];   /* also holds the 2 * STEPS corners */
    int n = 0;
    if (smooth)
        for (int i = 0; i <= SMOOTH; i++)
            p[n++] = (D2D1_POINT_2F){ x - w / 2 + w * (float)i / SMOOTH, y - h / 2 * sinf(6.2831853f * (float)i / SMOOTH) };
    else
        for (int i = 0; i < STEPS; i++) {
            float at_y = y - h / 2 * sinf(6.2831853f * ((float)i + 0.5f) / STEPS);   /* each step holds the wave's middle */
            p[n++] = (D2D1_POINT_2F){ x - w / 2 + w * (float)i / STEPS, at_y };
            p[n++] = (D2D1_POINT_2F){ x - w / 2 + w * (float)(i + 1) / STEPS, at_y };
        }
    stroke(v, p, n, thick, c);
}
static float search_right;   /* where the search's glass ends, and the results below it */
enum { PILL = 132 };
static float pill_right(void) { return V.w - 12 - (350 - PILL) * panel_room(); }
static void bar(view *v)
{
    spot_add(v, at(0, 0, v->w, BAR), P_BAR, 0, ROLE_AREA, L"");
    round_box(v, at(16, 9, 170, 34), 17, fg(0.09f));
    segment(v, at(19, 12, 82, 28), P_MIX, L"Mix", !browsing);
    segment(v, at(101, 12, 82, 28), P_LIBRARY, browsing && covers_album() ? L"Album" : L"Library", browsing);
    float x = pill_right() - PILL - 12;
    float ends = x;
    int ids[] = { P_MORE, P_SOUND, ID_MIX };   /* ID_MIX: the rings, in every mode */
    float places[3];
    for (int i = 0; i < 3; i++) places[i] = x -= 38;
    search_right = x - 2;
    float edge = fminf(198 + ORDERS_WIDE, x - 46), l = search_place(search_right, edge);
    round_box(v, at(l, 8, ends - l, 36), 18, fg(0.09f));   /* one glass for all of them; the open field grows in it */
    for (int i = 0; i < 3; i++) {
        box b = at(places[i], 8, 36, 36);
        if (ids[i] == P_SOUND) {
            bool on = sound_on();
            click_button(v, b, P_SOUND, 0, on ? L"DSP. The sound modes are on" : L"DSP");
            wcscpy(v->spots[v->nspots - 1].tip, F(L"Click for DSP: crossfeed, dither and more. Double-click to turn %ls", on ? L"every effect off" : L"crossfeed and what you chose before on"));
            dsp_sine(v, b.x + 18, 26, on, on ? 2 : 1.6f, on ? rgba(1, 0.42f, 0.341f, 1) : fg(sound_can() ? 1 : 0.4f));
        } else if (ids[i] == ID_MIX) mix_bar_rings(v, b);
        else {
            click_button(v, b, P_MORE, 0, browsing ? L"More: music folders and settings" : L"More");
            icon(v, b.x + 18, 26, 0xE712, 17, fg(1));
        }
    }
    if (l >= edge) covers_order(v, 198, 9, x - 46);   /* the open field needs its place in a narrow window */
    if (loading && l - 100 >= edge) text(v, at(l - 130, 8, 122, 36), L"Reading music\u2026", 13, REGULAR, RIGHT, fg(0.6f));
    search_draw(v, search_right, 8, P_SEARCH);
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
    if (browsing) covers_draw(v, in, BELOW); else mix_page(v, in, BELOW);
    bar(v);
    capsule(v);
    if (tag_on && !panel_open && panel_room() <= 0) panel_tag(v, v->w - 12, BAR);
    if (panel_open || panel_room() > 0) panel_draw(v, at(v->w - 362, 8, 350, v->h_ - 8 - BELOW));
    results_draw(v, search_right, BAR);
    view_end(v);
    row_drawn();
    access_focus(v);
}

/* ---- the notification area ---- */

static bool tray_wanted(void) { return !RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ, NULL, NULL, NULL); }
static bool tray_there(void) { return tray_wanted() || setting(L"tray", 1); }   /* tray_wanted: also while the window is closed, and from the start of Windows on */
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
    } else { RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE); if (!tray_there()) tray(NIM_DELETE, NULL, NULL); }
}
static void show_tray(bool on)   /* without the icon nothing can keep running behind it */
{
    set_setting(L"tray", on);
    if (on) tray(NIM_ADD, NULL, NULL); else if (tray_wanted()) set_tray(false); else tray(NIM_DELETE, NULL, NULL);
}
const song *asked_song(void) { int i = awaited || on_its_way() ? list_row(&mix_list, playing_id()) : -1; return i < 0 ? shown_song() : mix_list.rows[i].s; }
int up_next(const song **out, int most)
{
    int n = 0;
    for (int i = playing || awaited ? list_row(&mix_list, playing_id()) : -1; i >= 0 && n < most && ++i < mix_list.n;) if (playable(mix_list.rows[i].s)) out[n++] = mix_list.rows[i].s;
    return n;
}
bool log_numbers(const song *s, int *plays, double *today)
{
    if (heard_log.paused || !heard_log.n) return false;
    time_t now = time(NULL), from, to;
    struct tm d = *localtime(&now);
    d.tm_hour = d.tm_min = d.tm_sec = 0; d.tm_isdst = -1; from = mktime(&d);
    d.tm_mday++; d.tm_isdst = -1; to = mktime(&d);
    *plays = listening_played(&heard_log, s, NULL);
    *today = 0;
    for (int i = 0; i < heard_log.n; i++) if (heard_log.plays[i].start >= (double)from && heard_log.plays[i].start < (double)to) *today += heard_log.plays[i].seconds;
    return true;
}
static void show(void)
{
    if (small_win) { SetForegroundWindow(small_win); return; }
    ShowWindow(win, IsIconic(win) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(win);
}

static void leave(void) { if (tidy_close()) DestroyWindow(win); }

/* Inno Setup's uninstaller when ETA came from the installer, else the zip's uninstall.ps1 next to this exe. */
static void uninstall(void)
{
    if (MessageBoxW(win, F(L"This removes %lsETA Player, ETA Direct, eta-send, the task that starts it, and this PC's settings. "
                           L"Your receiver keeps its list of paired computers.%ls\n\nUninstall ETA?", has_driver() ? L"Speakers (ETA), " : L"", has_driver() ? L" Test signing stays on." : L""),
                    L"Uninstall ETA", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK || !tidy_close()) return;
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

static void crossfeed(void) { sound_show(V.w - 12 - PILL - 12, BAR, V.h_ - BAR - BELOW); }   /* below the buttons, where they are once the receiver is closed */
static void log_open(void)   /* %LOCALAPPDATA%\ETA\listening.jsonl */
{
    wchar_t w[LONG_PATH];
    char p[3 * LONG_PATH];
    listening_open(&heard_log, utf8(app_file(L"listening.jsonl", w), p, sizeof p), setting(L"listeningLogPaused", 0));
}
void log_pause(bool on) { listening_pause(&heard_log, on); set_setting(L"listeningLogPaused", on); redraw(); }
static void log_clear(void)
{
    if (MessageBoxW(win, L"This deletes the list of songs you played, which is only on this PC. Your music stays as it is.\n\nClear the listening log?", L"Listening Log", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
    if (!listening_clear(&heard_log)) message(L"The listening log couldn't be deleted.");
}
/* The three dots, as on the Mac: over the library they start with its folders. What the Mac has in its menu bar comes last. */
static void more(void)
{
    enum { ADD = 1, CHANGED, AGAIN, MUSIC, REFRESH, ORIGIN, ART, SMALL, FEED, LOG_PAUSE, LOG_CLEAR, SHOW, KEEP, UPDATES, UNINSTALL, EXIT, FOLDER = 30, MOST = 30, AWAY = 10 };
    static wchar_t doing[200], away[AWAY][300], names[MOST][300];   /* copies: the library goes on while the menu is open */
    const wchar_t *t[80];
    int ids[80], k = 0, n = lib ? lib->nfolders : 0, gone = lib ? lib->nmissing : 0;
    bool kept = tray_wanted();
    #define PUT(name, id) (t[k] = (name), ids[k++] = (id))
    if (browsing) {
        if (lib_doing) { lstrcpynW(doing, lib_doing, N(doing)); PUT(doing, 0); PUT(NULL, 0); }
        if (gone) {
            PUT(L"Can't Be Read Now", HEADING);
            for (int i = 0; i < gone && i < AWAY; i++) {   /* the first ones are enough */
                if (i == AWAY - 1 && gone > AWAY) swprintf(away[i], N(away[i]), L"%d more", gone - i); else wide(lib->missing[i], away[i], N(away[i]));
                PUT(away[i], 0);
            }
            PUT(NULL, 0);
        }
        PUT(L"Add Folder\u2026", ADD); PUT(L"Look for Changed Files", n ? CHANGED : 0); PUT(L"Read Everything Again", n ? AGAIN : 0); PUT(NULL, 0);
        if (n) {
            PUT(L"Remove from Library", HEADING);
            for (int i = 0; i < n && i < MOST; i++) PUT(wide(lib->folders[i], names[i], N(names[i])), FOLDER + i);
            PUT(NULL, 0);
        }
        if (tidy_there()) { PUT(L"Tidy Up Library (Beta)\u2026", ID_TIDY); PUT(NULL, 0); }
    }
    PUT(L"Add Music\u2026", MUSIC); PUT(L"Refresh Mix", list_renews(&mix_list) || !mix_list.n ? 0 : REFRESH); PUT(L"Go to Where This Plays From", shown_song() ? ORIGIN : 0); PUT(NULL, 0);
    PUT(L"Show Album Art", art ? -ART : ART); PUT(L"Small Player\tCtrl+Shift+M", SMALL); PUT(L"DSP\u2026", FEED); PUT(NULL, 0);
    PUT(L"Listening Log", HEADING); PUT(L"Pause", heard_log.paused ? -LOG_PAUSE : LOG_PAUSE); PUT(L"Clear\u2026", LOG_CLEAR); PUT(NULL, 0);
    PUT(L"Show in Notification Area", tray_there() ? -SHOW : SHOW); PUT(L"Keep in Notification Area (Start with Windows)", kept ? -KEEP : KEEP); PUT(L"Check for Updates\u2026", UPDATES); PUT(L"Uninstall ETA\u2026", UNINSTALL); PUT(NULL, 0); PUT(L"Exit", EXIT);
    #undef PUT
    POINT to = { (LONG)((pill_right() - PILL - 12 - 38) * V.dpi / 96), (LONG)(BAR * V.dpi / 96) };   /* below its button */
    ClientToScreen(win, &to);
    int r = menu_at(win, to, t, ids, k);
    switch (r) {
    case ADD: {
        char **p = NULL;
        int m = pick_paths(true, &p);
        for (int i = 0; i < m; i++) { library_add(p[i]); free(p[i]); }
        free(p);
        break;
    }
    case CHANGED: library_look(LOOK_CHANGED); break;
    case AGAIN: library_look(LOOK_EVERYTHING); break;
    case ID_TIDY: tidy_show(); break;
    case MUSIC: add_menu(); break;
    case REFRESH: mix_refresh(); break;
    case ORIGIN: to_origin(); break;
    case ART: art = !art; set_setting(L"art", art); redraw(); break;
    case SMALL: small_show(true); break;
    case FEED: crossfeed(); break;
    case LOG_PAUSE: log_pause(!heard_log.paused); break;
    case LOG_CLEAR: log_clear(); break;
    case SHOW: show_tray(!tray_there()); break;
    case KEEP: set_tray(!kept); break;
    case UPDATES: update_check(); break;
    case UNINSTALL: uninstall(); break;
    case EXIT: leave(); break;
    default: if (r >= FOLDER && lib && r - FOLDER < lib->nfolders) { char *f = _strdup(lib->folders[r - FOLDER]); if (f) { library_remove(f); if (list_lose(&mix_list, in_folder_, f)) list_changed(); free(f); } }
    }
}
void add_menu(void)
{
    const wchar_t *const t[] = { L"Add Files\u2026\tCtrl+O", L"Add Folder\u2026" };
    int r = menu(win, t, (const int[]){ 1, 2 }, 2);
    if (r) add(r == 2);
}
void press_id(view *v, int id, int arg, bool again)
{
    if (id >= ID_MIX) { mix_press(id, arg, again); return; }
    if (id >= ID_TIDY) { tidy_press(id, arg); return; }
    if (id >= ID_SMALL) { small_press(id); return; }
    if (id >= ID_PANEL) { panel_click(v, id, arg); return; }
    if (id >= ID_COVERS) { covers_click(v, id, arg, again); return; }
    switch (id) {
    case P_MIX: browse(false); break;
    case P_LIBRARY: if (browsing && !again && covers_album()) covers_open(NULL); browse(true); break;   /* on "Album": the covers. The second click of a double-click from Mix closes nothing */
    case P_SEARCH: search_open(!finding); break;
    case P_SOUND:   /* the window waits a moment for the second click, so that a double-click doesn't make it flash */
        if (again) { KillTimer(win, 5); sound_switch(); } else if (V.ring) crossfeed(); else SetTimer(win, 5, 250, NULL);
        break;
    case P_MORE: more(); break;
    case P_PILL: panel_show(true); break;
    case P_PREV: play_prev(); break;
    case P_PLAY: play_pause(); break;
    case P_NEXT: play_next(); break;
    case P_STOP: stop_music(); break;
    case P_COVER:   /* waits for the second click, as DSP does */
        if (again) { KillTimer(win, 7); to_origin(); } else if (V.ring) small_show(true); else SetTimer(win, 7, 250, NULL);
        break;
    case P_ALBUM: if (covers_has_playing()) { browse(true); covers_show_playing(); if (V.ring) { V.focus_id = P_ALBUM; V.focus_arg = 0; } } break;   /* the keyboard stays there: another Enter would play the album from its start */
    case P_BAR: to_covers(); break;
    }
}

static spot *find(view *v, int id, int arg) { for (int i = v->nspots; i-- > 0;) if (v->spots[i].id == id && v->spots[i].arg == arg) return &v->spots[i]; return NULL; }
static void drag(view *v, int phase, float x, float y)
{
    int id = v->down_id, arg = v->down_arg;
    spot *s = find(v, id, arg);
    if (id == P_SEEK && s) seek_drag(phase, s->b, x);
    else if (id >= ID_MIX && s) mix_drag(id, s->b, y);
    else if (id >= ID_COVERS && id < ID_PANEL) covers_drag(v, phase, id, arg, down_x, x, y, moved);
    else if (id >= ID_PANEL && id < ID_SMALL) panel_drag(v, phase, id, arg, x);
}
static void tip(const spot *s)
{
    static int was_id, was_arg;
    static wchar_t said[N(s->tip)];
    int id = s && s->tip[0] ? s->id : 0, arg = id ? s->arg : 0;
    if (id == was_id && arg == was_arg && !wcscmp(said, id ? s->tip : L"")) return;   /* Play turns into Pause at the same place */
    was_id = id; was_arg = arg; wcscpy(said, id ? s->tip : L"");
    TTTOOLINFOW t = { .cbSize = sizeof t, .hwnd = win, .uId = 1, .lpszText = (wchar_t *)(id ? s->tip : L"") };
    if (id) { float k = V.dpi / 96; t.rect = (RECT){ (LONG)(s->b.x * k), (LONG)(s->b.y * k), (LONG)((s->b.x + s->b.w) * k), (LONG)((s->b.y + s->b.h) * k) }; }
    SendMessageW(tips, TTM_POP, 0, 0);
    SendMessageW(tips, TTM_NEWTOOLRECTW, 0, (LPARAM)&t);
    SendMessageW(tips, TTM_UPDATETIPTEXTW, 0, (LPARAM)&t);
}

static bool on_bar(int id) { return id == P_STOP || id == P_COVER || id == P_ALBUM || id == P_SEEK; }   /* what moves there */
static void mouse(UINT msg, LPARAM lp)
{
    view *v = &V;
    if (v->dpi <= 0) return;
    float x = (float)(short)LOWORD(lp) * 96 / v->dpi, y = (float)(short)HIWORD(lp) * 96 / v->dpi;
    spot *s = spot_at(v, x, y);
    int id = s && !s->off ? s->id : 0, arg = id ? s->arg : 0;
    static bool shut;   /* this click closed the search's results: it doesn't leave the search as well */
    switch (msg) {
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        static int first;
        twice = msg == WM_LBUTTONDBLCLK;
        if (!twice) first = id; else if (id != first && (on_bar(id) || id >= ID_MIX)) id = 0;   /* it came under the mouse after the first click: the cover, after Stop, or the top of Mix, after a song */
        if (covers_twice(twice)) id = 0;
        if (twice && id == P_SOUND) KillTimer(win, 5);
        if (twice && id == P_COVER) KillTimer(win, 7);   /* also when the second click is held longer than the wait */
        v->ring = false;
        bool in_search = finding && s && search_holds(s->id);
        if (GetFocus() != win && !in_search) SetFocus(win);
        bool had = panel_open && !panel_holds(x, y) && id != P_PILL && id != P_SOUND;   /* a click elsewhere closes it, and still does what it is for. The headphones would move away from a double-click */
        if (had) panel_show(false);
        shut = finding && !in_search && id != P_SEARCH;
        if (shut) search_open(false);   /* so does the search, also on the covers and beside them */
        down_x = x; down_y = y; moved = false;
        v->down_id = id; v->down_arg = arg;
        if (id) SetCapture(win);
        if (id) drag(v, PRESS, x, y);
        redraw();
        break;
    }
    case WM_RBUTTONUP:
        if (id >= ID_PANEL && id < ID_SMALL) panel_drag(v, PRESS + 10, id, arg, x);   /* 10: the right button */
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
        bool click = v->down_id == was;   /* the covers say when it was a drag */
        v->down_id = 0;
        ReleaseCapture();
        bool slides = was == P_SEEK || mix_slides(was);
        if (click && id == was && arg == a && !slides && !(shut && covers_beside(id)) && (twice || !covers_only_twice(id))) press_id(v, id, arg, twice);
        redraw();
        break;
    }
    }
}

/* ---- the keyboard ---- */

static bool stops(const spot *s) { return s->role != ROLE_AREA && s->role != ROLE_TEXT && s->role != ROLE_ROW && !s->off; }
bool tab_key(view *v, WPARAM key)
{
    if (key == VK_TAB) {
        int i = -1, step = GetKeyState(VK_SHIFT) < 0 ? -1 : 1;
        for (int k = 0; k < v->nspots; k++) if (v->spots[k].id == v->focus_id && v->spots[k].arg == v->focus_arg) i = k;
        if (i < 0 && v->focus_id == P_STOP) for (int k = 0; k < v->nspots; k++) if (v->spots[k].id == P_NEXT) i = k + (step < 0);   /* it went: on from where it was */
        if (i < 0 && step < 0) i = v->nspots;
        for (int n = 0; n < v->nspots; n++) {
            i = (i + step + v->nspots) % v->nspots;
            if (stops(&v->spots[i])) { v->focus_id = v->spots[i].id; v->focus_arg = v->spots[i].arg; v->ring = true; break; }
        }
        redraw();
        return true;
    }
    spot *s = v->ring && v->focus_id ? find(v, v->focus_id, v->focus_arg) : NULL;
    if (!s) return v->ring && v->focus_id && (v->focus_id < ID_COVERS || v->focus_id >= ID_PANEL) && key == VK_RETURN;   /* it went: another Enter plays nothing. For the covers Enter means the one in front */
    if (key == VK_ESCAPE) { v->ring = false; v->focus_id = 0; redraw(); return true; }
    int step = key == VK_RIGHT || key == VK_UP ? 1 : key == VK_LEFT || key == VK_DOWN ? -1 : 0;
    if (s->role == ROLE_RADIO && (key == VK_LEFT || key == VK_RIGHT) && covers_turn(v, s->id, step)) return true;
    if (s->role == ROLE_SLIDER) {
        if (!step) return false;
        if (s->id == P_SEEK || s->id >= ID_SMALL) { if (playing && duration > 0) seek(fmin(fmax(shown_at() + 10 * step, 0), duration)); return true; }
        return covers_turn(v, s->id, step) || panel_key(v, s->id, s->arg, step);
    }
    if (key == VK_RETURN || key == VK_SPACE) { press_id(v, s->id, s->arg, false); return true; }
    return false;
}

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
    return mix_key(k, V.h_ - BAR - BELOW);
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
    if (!out_here) on_player(up ? j : NULL);
    if (tray_there()) {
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
        if (tray_there()) tray(NIM_ADD, NULL, NULL);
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
        if (d) ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){ MulDiv(1040, d, 96), MulDiv(600, d, 96) };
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
        if (wp == 5 && !pane_open()) crossfeed();
        if (wp == 3) covers_wheel(-1, -1, 0);   /* the wheel came to rest */
        if (wp == 4) redraw();   /* Stop may go */
        if (wp == 6) redraw();   /* what became of a drop was said long enough */
        if (wp == 7 && !pane_open()) small_show(true);
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_LBUTTONUP: case WM_MOUSEMOVE: case WM_MOUSELEAVE: case WM_RBUTTONUP: mouse(msg, lp); return 0;
    case WM_CAPTURECHANGED: if ((HWND)lp != h && V.down_id) { V.down_id = 0; covers_lost(); seek_free(); } return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        POINT p = { (short)LOWORD(lp), (short)HIWORD(lp) };
        ScreenToClient(h, &p);
        float x = (float)p.x * 96 / V.dpi, y = (float)p.y * 96 / V.dpi, d = (float)(short)HIWORD(wp) / WHEEL_DELTA;
        if (msg == WM_MOUSEHWHEEL) d = -d;
        if (panel_wheel(x, y, d)) return 0;
        if (browsing || finding) { if (covers_wheel(x, y, d) || browsing) return 0; }
        if (msg == WM_MOUSEWHEEL) mix_wheel(d);
        return 0;
    }
    case WM_KEYDOWN:
        if ((wp == VK_RETURN || wp == VK_SPACE) && lp & 1 << 30) return 0;   /* held down: Stop, and then Play */
        if (key(wp)) return 0;
        break;
    case WM_COMMAND: if (HIWORD(wp) == EN_CHANGE && (HWND)lp == edit) search_text(); return 0;
    case WM_CTLCOLOREDIT: {
        static HBRUSH b;
        ink c = search_ink();
        COLORREF k = RGB((int)(c.r * 255 + 0.5f), (int)(c.g * 255 + 0.5f), (int)(c.b * 255 + 0.5f));
        if (b) DeleteObject(b);
        b = CreateSolidBrush(k);
        SetBkColor((HDC)wp, k);
        SetTextColor((HDC)wp, dark ? RGB(255, 255, 255) : RGB(13, 13, 13));
        return (LRESULT)b;
    }
    case WM_GETOBJECT: { LRESULT r = access_object(&V, wp, lp); if (r) return r; break; }
    case WM_APP_PRESS: { const spot *s = find(&V, (int)wp, (int)lp); press_id(&V, (int)wp, (int)lp, (s && s->role == ROLE_ROW && wp < ID_MIX) || mix_twice((int)wp)); return 0; }   /* a screen reader */
    case WM_APP_STATUS: seen = (LONG)wp; on_status((char *)lp); free((char *)lp); return 0;
    case WM_APP_PEERS: panel_peers((char *)lp); free((char *)lp); redraw(); return 0;
    case WM_APP_ERROR: message((wchar_t *)lp); free((wchar_t *)lp); return 0;
    case WM_APP_COVER: redraw(); if (tidy_win) InvalidateRect(tidy_win, NULL, FALSE); keys_tell(); return 0;
    case WM_APP_READ: read_here((song *)lp); return 0;
    case WM_APP_ADDED: added_here((added *)lp); return 0;
    case WM_APP_SHELF: covers_news((news *)lp); mix_library_came(); redraw(); return 0;
    case WM_APP_DOING: covers_doing((wchar_t *)lp); redraw(); return 0;
    case WM_APP_MIX: mix_came((void *)lp); redraw(); return 0;
    case WM_APP_NUMBERS: mix_numbers_came((void *)lp); redraw(); return 0;
    case WM_APP_GONE: gone((LONG)wp, (int)lp); redraw(); return 0;
    case WM_APP_RELEASE: update_answer(lp); redraw(); return 0;
    case WM_APP_OUTS: if (!pane_open()) panel_outs((outs *)lp); free((outs *)lp); redraw(); return 0;
    case WM_APP_RATES: if (!pane_open()) panel_rates((unsigned)wp); redraw(); return 0;
    case WM_APP_HERE:
        if (lp && (!*(char *)lp || (out_here && still_so((LONG)(DWORD)wp)))) {   /* it may have changed since, also to another output here; "": another one was chosen */
            static double told;
            wchar_t t[600];
            double at_ = jnum_or((char *)lp, "trouble_at", 0);
            seen = (LONG)(wp >> 32);
            if (!*(char *)lp) due = false;   /* nothing starts by itself on another output, which may be much louder */
            on_player(*(char *)lp ? (char *)lp : NULL);
            panel_here((char *)lp);
            redraw();
            if (!playing && at_ > 0 && at_ != told) { told = at_; message(jstr((char *)lp, "trouble", t, N(t))); }
        }
        free((char *)lp);
        return 0;
    case WM_APP_NETS: if (pane_open()) free((char *)lp); else panel_nets((char *)lp); redraw(); return 0;
    case WM_APP_KEY:   /* the media keys (system.c) */
        if (!playing && !(wp == 2 && can_stop())) return 0;
        if (wp == 6) play_next(); else if (wp == 7) play_prev(); else if (wp == 2) stop_music();
        else if (wp == 0 && paused) pause_song(false, "play resume"); else if (wp == 1 && !paused) pause_song(true, "play pause");
        else if (wp == 100) seek((double)lp / 1000);
        return 0;
    case WM_APP_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP && !small_win && window_seen()) ShowWindow(h, SW_MINIMIZE);
        else if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == NIN_BALLOONUSERCLICK) show();
        else if (LOWORD(lp) == WM_RBUTTONUP) { int r = tray_panel(); if (r == TRAY_OPEN) show(); else if (r == TRAY_EXIT) leave(); }
        return 0;
    case WM_DROPFILES: dropped((HDROP)wp); redraw(); return 0;
    case WM_CLOSE:
        if (tray_wanted()) ShowWindow(h, SW_HIDE);   /* keeps running in the notification area */
        else leave();
        return 0;
    case WM_DESTROY:
        save_place();
        listening_rest(&heard_log);
        if (!out_here) stop_now();   /* eta-send would play on; out_close ends this PC's own sound */
        tidy_end();
        out_close();
        library_end();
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
    if (argv && argc == 3 && !wcscmp(argv[1], L"--play-here")) return out_process(argv[2]);
    bool tray_start = wcsstr(cmdline, L"--tray") != NULL;
    HWND other = FindWindowW(CLASS, NULL);
    if (other) {   /* one ETA Player: bring the running one forward */
        DWORD of;
        GetWindowThreadProcessId(other, &of);
        if (!tray_start) { AllowSetForegroundWindow(of); PostMessageW(other, WM_APP_TRAY, 0, NIN_BALLOONUSERCLICK); }   /* as a click on what its icon says: that only ever shows it, and knows of the small player */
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
    editions = setting(L"editions", 1);
    sort_by = (order)setting(L"order", BY_TEMPO);
    if (sort_by < BY_COLOUR || sort_by > BY_DATE) sort_by = BY_TEMPO;
    half = sort_by == BY_KEY || (sort_by != BY_TEMPO && setting(L"half", BY_TEMPO) == BY_KEY) ? BY_KEY : BY_TEMPO;
    log_open();
    list_open_saved();
    load_place();
    if (last_song && library_kept()) browsing = true;   /* as on the Mac: it opens with the covers, at the last song's album */
    mix_start();
    out_start();
    int d = (int)GetDpiForSystem();
    HWND h = CreateWindowExW(0, CLASS, L"ETA Player", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, MulDiv(1240, d, 96), MulDiv(800, d, 96), NULL, NULL, inst, NULL);
    if (!h) return 1;
    tips = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, 0, 0, 0, 0, h, NULL, inst, NULL);
    SendMessageW(tips, TTM_ADDTOOLW, 0, (LPARAM)&(TTTOOLINFOW){ .cbSize = sizeof(TTTOOLINFOW), .uFlags = TTF_SUBCLASS, .hwnd = h, .uId = 1, .lpszText = (wchar_t *)L"" });
    SendMessageW(tips, TTM_SETMAXTIPWIDTH, 0, 320);
    covers_start(h, WM_APP_COVER);
    on_player(NULL);
    if (tray_wanted()) set_tray(true); else if (tray_there()) tray(NIM_ADD, NULL, NULL);   /* the icon, and the Run entry pointing at this copy */
    if (!tray_start || !tray_wanted()) ShowWindow(h, shown);
    decode_start();
    keys_start();
    library_start(editions);
    poll_start();
    if (last_song && !last_song->changed) read_later(last_song->path);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
