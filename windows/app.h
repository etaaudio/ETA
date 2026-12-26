/* ETA Player for Windows: what its parts share. player.c has the window; send.c talks to eta-send; decode.c lets Windows decode; scan.c reads the library's
 * folders; covers.c shows them; panel.c is the receiver; small.c the small player; system.c the media keys and updates; access.c screen readers.
 * SPDX-License-Identifier: MIT */
#ifndef APP_H
#define APP_H
#include "draw.h"
#include "library.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <wchar.h>

enum { WM_APP_STATUS = WM_APP + 1, WM_APP_ERROR, WM_APP_TRAY, WM_APP_PEERS, WM_APP_COVER, WM_APP_READ, WM_APP_ADDED, WM_APP_SHELF, WM_APP_DOING, WM_APP_KEY, WM_APP_RELEASE, WM_APP_PRESS, WM_APP_NETS };
/* What can be clicked: each part has its own hundred. */
enum { ID_PLAYER = 1, ID_COVERS = 100, ID_PANEL = 200, ID_SMALL = 300 };
enum { PRESS, MOVE, RELEASE };

extern HWND win;
extern bool dark, still;   /* Windows' settings: dark mode, and no animations */
extern bool art;           /* show covers */

/* ---- player.c ---- */
extern song **tracks;      /* the playlist */
extern bool *picked;       /* its selected rows */
extern int ntracks, now_row;   /* the row that plays; -1: none */
extern bool playing, paused;   /* a song is loaded; and it waits */
extern double position, duration;
extern wchar_t now_title[300], now_more[600], now_quality[300];
extern HICON app_icon;
extern order sort_by;
extern bool browsing;      /* the library in place of the playlist */

double now_s(void);
ink fg(float a);           /* the text's colour: 1, 0.6 for what is less important */
ink wash(void);            /* the colour behind everything, on its way to the playing cover's */
ink solid(float up);       /* the same, a little towards the text's: for what floats over other things */
typedef struct { ink from, to; double since; bool set; } glide;
ink glide_to(glide *g, ink to, double wait, double takes);   /* a colour on its way to another one */
typedef struct { float from, to, at; double since; bool set; } glide_x;
float glide_place(glide_x *g, float to, double takes);
void redraw(void);
void go_on(void);          /* something still moves: another picture soon */
const wchar_t *W(const char *utf8);              /* good for the next 16 calls */
const wchar_t *F(const wchar_t *fmt, ...);
void mmss(double s, wchar_t *out);
bool click_button(view *v, box b, int id, int arg, const wchar_t *name);   /* a round place that lights up under the mouse; true while it does */
void cover_box(view *v, const char *song, double changed, box b);          /* or a note where there is no cover */
void switch_box(view *v, float x, float y, bool on);                       /* 34 x 20 */
void scroll_bar(view *v, box b, float *top, float all, int id);            /* limits *top; all: how tall everything is */
void scroll_drag(box b, float *top, float all, float y);
void play_pause(void);
void play_row(int row);
void play_album(const album *a, int from);
void add_songs(song *const *s, int n);
bool on_playlist(const song *s);
void show_artist(const char *name);
int  pick_paths(bool folders, char ***out);          /* asks the user */
void message(const wchar_t *text);
int  setting(const wchar_t *name, int otherwise);   /* kept in player.ini */
void set_setting(const wchar_t *name, int v);
void seek_line(view *v, box b, int id);
void seek_drag(int phase, box b, float x);
double shown_at(void);                               /* the position, or where the line is dragged to */

bool tab_key(view *v, WPARAM key);                   /* Tab and what it leads to */
void press_id(view *v, int id, int arg, bool twice); /* what a click there does: for the keyboard and screen readers */
int  menu(HWND h, const wchar_t *const *items, const int *ids, int n);   /* at the mouse; 0: none. An item NULL: a line; ids negative: ticked, 0: can't be chosen */

/* ---- send.c: eta-send's status socket ---- */
int ask(const char *cmd, char *out, size_t cap);
int ask_within(int ms, const char *cmd, char *out, size_t cap);
const char *jfind(const char *j, const char *key);
void jsub(const char *j, const char *key, char *out, size_t cap);
double jnum(const char *j, const char *key);         /* NAN: not there */
double jnum_or(const char *j, const char *key, double otherwise);
bool jbool(const char *j, const char *key);
const wchar_t *jstr(const char *j, const char *key, wchar_t *out, int cap);
char *jraw(const char *j, const char *key, char *out, size_t cap);
bool jnext(const char **p, const char *end, char *out, size_t cap);
bool jfind_obj(const char *arr, const char *key, const char *val, char *out, size_t cap);
void run(const char *fmt, ...);
void run_now(char *cmd);                             /* on this thread; cmd is freed */
void poll_start(void);

/* ---- decode.c ---- */
bool is_mf(const char *path);                        /* decoded by Windows */
bool is_music(const char *path);
bool lossy(const song *s);
bool playable(const song *s);
void decode_start(void);
void decode_want(const char *const *paths, int n);   /* keep these decoded and nothing else */
void play_files(const char *const *paths, int n, int start);
int  decode_check(const wchar_t *from, const wchar_t *to);
void listen_to(const char *path, double seconds, double *bpm, int *key);   /* 0 and NO_KEY: none found, or Windows can't read it */

/* ---- scan.c ---- */
song *read_song(const char *path, double changed);
double changed_at(const char *path);
typedef struct { shelf *s; char **folders; int nfolders, nmissing; } news;   /* WM_APP_SHELF: from the library's thread to the window */
void news_free(news *n);
typedef struct { song **s; int n; bool folders, files, dropped; int from; char **dirs; int ndirs; } added;   /* WM_APP_ADDED */
void added_free(added *a);
void add_paths(char **paths, int n, bool dropped);   /* files and folders, on a thread; takes them over */
void read_list(song *const *s, int n);               /* the saved playlist's tags, on a thread: WM_APP_READ, added with .from the first row */
void library_start(void);
enum { LOOK_CHANGED = 1, LOOK_EVERYTHING };
void library_add(const char *folder);
void library_remove(const char *folder);
void library_look(int what);
enum { ON_SCREEN, IN_QUEUE, NEAR_MOST = 12 };
void library_near(int which, const char *const *ids, int n);   /* these albums' keys are listened for first; while music plays only the queue's */

/* ---- covers.c ---- */
extern news *lib;
extern const wchar_t *lib_doing;
extern char query[400];
extern HWND edit;
extern bool finding;
void covers_news(news *n);
void covers_doing(wchar_t *text);
void covers_draw(view *v, box b, float below);       /* below: how much of its end the player covers */
bool covers_order(view *v, float x, float y);
void covers_click(view *v, int id, int arg, bool twice);
void covers_drag(view *v, int phase, int id, int arg, float x0, float x, float y, bool moved);
bool covers_wheel(float x, float y, float notches);
bool covers_key(WPARAM key);
void covers_open(const char *id);                    /* one album by itself; NULL: the covers */
bool covers_artist(const char *name);
void covers_sort(void);
ink covers_floor(void);
void search_open(bool on);
void search_draw(view *v, float right, float top);
void search_text(void);                              /* the text field changed */
LRESULT CALLBACK search_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp);

/* ---- panel.c ---- */
void panel_status(const char *j);                    /* NULL: eta-send isn't running */
void panel_peers(const char *p);
void panel_pill(view *v, box b, int id, float size);       /* the three icons with the lines between them */
void panel_tag(view *v, float right, float top);     /* what they stand for */
void panel_draw(view *v, box room);
void panel_show(bool on);
extern bool panel_open;
float panel_room(void);                              /* 0 closed, 1 open, and between while it moves */
bool panel_holds(float x, float y);
bool panel_popup(void);                              /* and closes it */
void panel_click(view *v, int id, int arg);
void panel_drag(view *v, int phase, int id, int arg, float x);
bool panel_wheel(float x, float y, float notches);
bool panel_key(view *v, int id, int arg, int step);
const wchar_t *panel_waiting(void);                  /* a computer that asks to pair, not told yet */
const wchar_t *panel_says(void);
void panel_nets(char *j);                            /* the network menu; j: eta-send's `interfaces` */
bool panel_updating(void);                           /* the receiver gets an update */
extern char status_j[16384];

/* ---- small.c ---- */
extern HWND small_win;
void small_show(bool on);
void small_redraw(void);
void small_press(int id);

/* ---- system.c ---- */
void keys_start(void);
void keys_tell(void);
void update_check(void);
void update_answer(LPARAM lp);
void rx_check(const char *system, const char *version);   /* a newer version of the receiver's system; panel.c shows what comes of it */
void rx_install(void);
bool rx_file(const char *path);                     /* a dropped update file; false: it isn't one */

/* ---- access.c ---- */
LRESULT access_object(view *v, WPARAM wp, LPARAM lp);
void access_focus(view *v);
#endif
