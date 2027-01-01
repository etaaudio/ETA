/* ETA Player for Windows: what its parts share. player.c has the window; send.c talks to eta-send; decode.c lets Windows decode; scan.c reads the library's
 * folders; covers.c shows them; panel.c is the receiver; output.c plays on
 * this PC's own outputs; small.c the small player; system.c the media keys and updates; access.c screen readers.
 * SPDX-License-Identifier: MIT */
#ifndef APP_H
#define APP_H
#include "draw.h"
#include "json.h"
#include "library.h"
#include "listening.h"
#include "mix.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <wchar.h>

enum { WM_APP_STATUS = WM_APP + 1, WM_APP_ERROR, WM_APP_TRAY, WM_APP_PEERS, WM_APP_COVER, WM_APP_READ, WM_APP_ADDED, WM_APP_SHELF, WM_APP_DOING, WM_APP_KEY, WM_APP_RELEASE, WM_APP_PRESS, WM_APP_NETS, WM_APP_OUTS, WM_APP_HERE, WM_APP_RATES, WM_APP_MIX, WM_APP_NUMBERS, WM_APP_GONE };
/* What can be clicked: each part has its own hundred. */
enum { ID_PLAYER = 1, ID_COVERS = 100, ID_PANEL = 200, ID_SMALL = 300, ID_TIDY = 400, ID_MIX = 500 };
enum { PRESS, MOVE, RELEASE };

extern HWND win;
extern bool dark, still;   /* Windows' settings: dark mode, and no animations */
extern bool art;           /* show covers */

/* ---- player.c ---- */
extern mixlist mix_list;   /* Mix's songs, and what the listener chose */
extern const song *now_song;   /* the one that plays; NULL: none, or one that isn't known */
extern song *last_song;    /* the same, and the last one while none plays */
extern listening heard_log;    /* the listening log */
extern bool playing, paused;   /* a song is loaded; and it waits */
extern double position, duration;
extern wchar_t now_title[300], now_more[600], now_quality[300];
extern HICON app_icon;
extern order sort_by;
extern order half;                                   /* tempo or key: what Tempo stands for; another click on it changes it */
extern bool browsing;      /* the library in place of Mix */
extern bool twice;         /* the mouse button that is down, or just was: the second click of a double-click */

ink fg(float a);           /* the text's colour: 1, 0.6 for what is less important */
ink calm(float turn);      /* the playing cover's colour, for what is set or shown in it; turn: that many degrees further round the colour wheel */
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
void stop_music(void);
bool can_stop(void);
const wchar_t *stop_name(void);
void play_row(int row);                              /* of mix_list */
void play_songs(song *const *s, int n, int from, source kind);   /* what the listener chose: it plays whole and in order, then Mix goes on */
void play_album(const album *a, int from);
void play_next(void);
void play_prev(void);
void songs_came(void);                               /* Mix has chosen songs, or found none */
void list_changed(void);                             /* it is saved, and what plays is looked for in it */
int  playing_id(void);                               /* the row's id; 0: none */
const song *shown_song(void);                        /* what the player shows: the song that plays, or played last; NULL: none, or one that isn't known */
void to_covers(void);                                /* from Mix or an open album */
void add_menu(void);
void log_pause(bool on);
double unix_s(void);
view *main_view(void);
void show_artist(const char *name);
enum { PICK_MUSIC, PICK_FOLDERS, PICK_PICTURE, PICK_TIDY };   /* the last two are for the Tidy Up window */
int  pick_paths(int what, char ***out);              /* asks the user */
void message(const wchar_t *text);
int  setting(const wchar_t *name, int otherwise);   /* kept in player.ini */
void set_setting(const wchar_t *name, int v);
void setting_words(const wchar_t *name, wchar_t *out, int cap);   /* L"": none */
void set_setting_words(const wchar_t *name, const wchar_t *v);
void seek_line(view *v, box b, int id);
void seek_drag(int phase, box b, float x);
void seek_free(void);                               /* the line is let go, and stays with the song */
double shown_at(void);                               /* the position, or where the line is dragged to */

bool tab_key(view *v, WPARAM key);                   /* Tab and what it leads to */
void press_id(view *v, int id, int arg, bool twice); /* what a click there does: for the keyboard and screen readers */
int  menu(HWND h, const wchar_t *const *items, const int *ids, int n);   /* at the mouse; 0: none. An item NULL: a line; ids negative: ticked, 0: can't be chosen, HEADING: names what follows */
enum { HEADING = 9999 };

/* ---- tray.c, and what of player.c its panel shows ---- */
bool window_seen(void);                              /* some of the large window shows on the screen */
enum { TRAY_NOTHING, TRAY_OPEN, TRAY_EXIT };
int tray_panel(void);                                /* at the mouse, until the user closes it: which of them was pressed */
const song *asked_song(void);                        /* the song that was asked for, also while it is on its way; else shown_song */
int up_next(const song **out, int most);             /* those that follow the one that plays */
bool log_numbers(const song *s, int *plays, double *today);   /* from the listening log: how often it was played, and how many seconds of all songs today; false: the log is paused or empty */

/* ---- pictures.c ---- */
void pictures_show(const album *a, POINT beside);    /* all of the album's, until the user closes them; beside: on the screen */

/* ---- send.c: eta-send's status socket ---- */
int ask(const char *cmd, char *out, size_t cap);
int ask_within(int ms, const char *cmd, char *out, size_t cap);
void jsub(const char *j, const char *key, char *out, size_t cap);
const wchar_t *jstr(const char *j, const char *key, wchar_t *out, int cap);
char *jraw(const char *j, const char *key, char *out, size_t cap);
bool jfind_obj(const char *arr, const char *key, const char *val, char *out, size_t cap);
void run(const char *fmt, ...);
void run_next(const char *fmt, ...);                 /* the same, after the one before it: for DSP, where the last click counts */
LONG turn_take(void);                               /* a number for a play or a stop, on the window's thread */
void run_turn(char *cmd, LONG n, double from);      /* on this thread, when it is its turn, or not at all; cmd is freed. from: where the song starts, in seconds */
void turn_done(LONG n);
bool on_its_way(void);                              /* the newest play or stop isn't carried out yet */
bool outdated(void);                                /* the one that this thread carries out isn't the newest */
bool still_so(LONG n);                              /* no play, stop or other output was asked for since n */
void run_move(const char *cmd);                      /* Next and Previous */
bool turn_ok(LONG n);                               /* it was carried out, and nothing went wrong */
void poll_often(bool on);                           /* a song is about to end: the next one is to follow at once */
void hold_song(bool on);                             /* the song on its way waits, paused, or plays after all: the last press counts */
bool on_hold(bool otherwise);                        /* which of them was pressed; otherwise: neither */
void stop_now(void);                                /* `play stop` on this thread, after what is being carried out: for when ETA Player exits */
bool run_now(char *cmd);                             /* on this thread; cmd is freed. False: it failed */
void poll_start(void);

/* ---- output.c ---- */
typedef struct { int n; struct { wchar_t id[200], name[200]; bool can; } d[40]; } outs;   /* can: false for an ASIO driver with 32 bits */
extern bool out_here;                                /* the music goes to this PC's output out_id, not to a receiver */
extern wchar_t out_id[200], out_name[200];
void out_start(void);
void out_choose(const wchar_t *id);                  /* NULL: a receiver */
int out_rate(void);                                  /* the user's sample rate for the output now chosen; 0: the song's own */
int out_rate_own(void);                              /* the same without the 48 kHz a screen starts with */
void out_set_rate(int r);                           /* -1: as when the output was new */
bool out_off(void);                                 /* the DSP switch is off, for the output or for receivers: until something is turned on again, a lossy song plays as it is */
void out_set_off(bool off);
bool out_dop(void);                                 /* DSD songs go to it as DoP, because the user says that it knows DoP; else as PCM. Not for ASIO */
void out_set_dop(bool on);
void out_set_convert(bool on);                       /* Convert When Needed */
bool out_may_start(void);                            /* false: the user was warned of full volume instead, and the next Play plays */
int out_feed(void);                                  /* its crossfeed, as in BAE: 1 low, 2 medium, 3 strong, 5 custom, 6 resistor; below 0: off, and which it was */
void out_set_feed(int f);
int out_feed_value(int i);                           /* 0: tenths of a dB below the direct sound, 1: Hz, 2: microseconds; 3, 4: the resistor and the source, powers of ten in ohms */
void out_set_feed_value(int i, int v);               /* 0 to 2 make it custom */
double out_feed_below(void);                         /* dB, the resistor's too */
const char *out_feed_words(void);                    /* the command for it */
int out_filter(void);                                /* its ETA Filter: FILTER_AUTO, FILTER_ON or FILTER_OFF (filter.h) */
void out_set_filter(int f);
bool out_filter_there(int said);                     /* whether its add-on is installed (eta_filter_there) */
void out_rates(void);                                /* WM_APP_RATES brings those it has, as bits of convert.h's CONV_RATE */
void panel_rates(unsigned has);
void out_list(void);                                 /* WM_APP_OUTS brings the outs */
int  out_ask(int ms, const char *cmd, char *out, size_t cap);   /* as ask_within, for `play ...` and `status` */
void out_close(void);
int  out_process(const wchar_t *id);                 /* what eta-player --play-here does */
bool out_is_asio(const wchar_t *id);

/* ---- decode.c ---- */
bool is_mf(const char *path);                        /* decoded by Windows */
bool is_music(const char *path);
bool lossy(const song *s);
bool playable(const song *s);
void decode_start(void);
bool plays_as(const char *path, const char *name);   /* name: the "track" of eta-send's status */
void decode_want(const char *const *paths, int n);   /* keep these decoded and nothing else */
LONG play_files(const char *const *paths, int n, int start, double from);
enum { FILE_GONE = 1, DRIVE_AWAY };   /* from: so many seconds into that one. if its file is gone, WM_APP_GONE says so, with the turn and a FILE_..., and nothing starts. Returns its turn */
int  decode_check(const wchar_t *from, const wchar_t *to);
bool ask_windows(const char *path, tags *t);         /* format, length and missing tags of a file only Windows can read; on any thread but the window's */
void listen_to(const char *path, double seconds, double *bpm, int *key);   /* 0 and NO_KEY: none found, or Windows can't read it */

/* ---- scan.c ---- */
song *read_song(const char *path, double changed);
double changed_at(const char *path);
typedef struct { shelf *s; char **folders, **missing; int nfolders, nmissing; song **each; int neach; } news;   /* missing: what can't be read now. each: keep_folders */   /* WM_APP_SHELF: from the library's thread to the window */
void news_free(news *n);
typedef struct { song **s; int n; bool folders; char **dirs; int ndirs; } added;   /* WM_APP_ADDED: the songs, whether there were folders, and those that have music */
void added_free(added *a);
void add_paths(char **paths, int n);                 /* files and folders, on a thread; takes them over */
void read_later(const char *path);                   /* a song's tags, on a thread: WM_APP_READ, a song */
void library_start(bool editions);
bool library_kept(void);   /* there are folders in it, before it starts */
void library_editions(bool one);   /* all editions of an album as one, or each by itself */
void library_end(void);
enum { LOOK_CHANGED = 1, LOOK_EVERYTHING };
void library_add(const char *folder);
void library_remove(const char *folder);
void library_look(int what);
void library_cover(const char *folder);              /* the album in it has another cover or other tags: it is read again, also if every date is as before */
void library_undone(const char *folder);             /* the same for all that is inside */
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
enum { ORDERS_WIDE = 408 };   /* the orders, 6 of 60 and 6 around them, and the button for editions, 8 beside them and 34 wide */
extern bool editions;      /* all editions of an album are one */
void covers_order(view *v, float x, float y, float right);   /* the switch for the order and the button for editions, in the bar */
void covers_click(view *v, int id, int arg, bool twice);
bool covers_beside(int id);                          /* empty space around the covers: a click there leaves the search */
bool covers_only_twice(int id);                      /* a click there does nothing with the mouse, a double-click what the keyboard and screen readers do with one press */
bool covers_twice(bool second);                      /* the mouse goes down: the second click of a double-click on a cover plays its album; true: it did */
void covers_drag(view *v, int phase, int id, int arg, float x0, float x, float y, bool moved);
void covers_lost(void);                              /* the mouse was taken away in the middle of a drag */
bool covers_wheel(float x, float y, float notches);
bool covers_key(WPARAM key);
bool covers_turn(view *v, int id, int step);         /* the arrow keys on the colour wheel and the switch for the order; false: it is neither */
void covers_open(const char *id);                    /* one album by itself; NULL: the covers */
bool covers_album(void);                             /* is one open? */
bool covers_artist(const char *name);
bool covers_has_playing(void);                       /* is the song that plays in the library? */
void covers_show_playing(void);                      /* its album by itself, with the song in view */
void covers_sort(void);
ink covers_floor(void);
void search_open(bool on);
bool search_holds(int id);                           /* a part of the open search: a click on anything else closes it */
float search_place(float right, float edge);        /* how far its glass goes to the left now; edge: what stands there ends there */
void search_draw(view *v, float right, float top, int id);   /* that glass, or only its icon */
void results_draw(view *v, float right, float top);  /* what hangs below it while it is open */
ink search_ink(void);                               /* the glass, behind the text field */
void search_text(void);                              /* the text field changed */
LRESULT CALLBACK search_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp);

/* ---- panel.c ---- */
void panel_status(const char *j);                    /* NULL: eta-send isn't running */
void panel_peers(const char *p);
void panel_pill(view *v, box b, int id, float size);       /* the three icons with the lines between them */
void panel_tag(view *v, float right, float top);     /* what they stand for */
void panel_draw(view *v, box room);
bool sound_can(void);                                /* a receiver needs an eta-send that has crossfeed */
bool sound_on(void);                                 /* anything that changes the sound, chosen or by itself */
void sound_switch(void);
void sound_show(float right, float top, float room);   /* the glass window with every effect and crossfeed: its upper right corner in the window, and how much height there is */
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
void panel_outs(const outs *o);                      /* the menu of outputs */
void panel_here(const char *j);                      /* what plays on this PC (out_ask's `status`) */
void panel_nets(char *j);                            /* the network menu; j: eta-send's `interfaces` */
bool panel_switching(void);                          /* the receiver switches to ODE, or was just asked to */
bool panel_updating(void);                           /* the receiver gets an update, or is about to, or it switches to ODE */
extern char status_j[16384];

/* ---- suggest.c ---- */
extern mood mix_mood;
extern wchar_t mix_note[200];
void mix_start(void);
void mix_choose(mood m);
void mix_refresh(void);
void mix_more(void);
void mix_left(const song *s, mood by, bool skipped, double played);
void mix_library_came(void);                         /* another shelf: songs of a folder that was removed go, and more may come */
void mix_came(void *job);                            /* WM_APP_MIX */
extern bool mix_counted;                             /* mix_numbers (insights.h) are there */
void mix_count(void);
void mix_numbers_came(void *job);                    /* WM_APP_NUMBERS */

/* ---- mixpage.c ---- */
void mix_page(view *v, box b, float below);
void mix_bar_rings(view *v, box b);
bool mix_picked(void);                               /* Mix picked the song that plays */
void mix_told(const wchar_t *what);
void mix_to_playing(void);
void mix_press(int id, int arg, bool again);
bool mix_twice(int id);
bool mix_slides(int id);
void mix_drag(int id, box b, float y);
void mix_wheel(float notches);
bool mix_key(WPARAM k, float see);

/* ---- small.c ---- */
extern HWND small_win;
void small_show(bool on);
void small_redraw(void);
void small_press(int id);

/* ---- tidy.c ---- */
extern HWND tidy_win;
bool tidy_there(void);                               /* is ETA Meta installed? */
bool tidy_online(void);                              /* and can it ask Discogs and MusicBrainz? Its ordinary build can't: then nothing of that shows, and no such order is sent */
void tidy_show(void);
bool tidy_rest(void);                                /* does it know To Be Sorted? Looked up on a thread the first time: false until then */
void tidy_show_rest(const char *in);                 /* the window with this folder and only that step, unless it is at work; the user still has to press Start */
void tidy_end(void);                                 /* closes the window, and stops what it does */
bool tidy_close(void);                               /* the same, but asks first while files are changed; false: they go on */
void tidy_press(int id, int arg);

/* ---- system.c ---- */
void keys_start(void);
void keys_tell(void);
void keys_again(void);                               /* the playing song has another cover */
bool has_driver(void);
void update_check(void);
void update_answer(LPARAM lp);
void rx_check(const char *system, const char *version);   /* a newer version of the receiver's system; panel.c shows what comes of it */
void rx_install(void);
void rx_switch(void);                               /* "Switch to ODE", once the user has agreed */
bool rx_file(const char *path);                     /* a dropped update file; false: it isn't one */

/* ---- access.c ---- */
LRESULT access_object(view *v, WPARAM wp, LPARAM lp);
void access_focus(view *v);
/* ---- stage.c ---- */
void stage_draw(view *v, box b, double db, double hz, double us, bool on, ink calm);   /* b: twice as wide as high; calm: the colour of the sound */
void resistor_draw(view *v, box b, double below, bool on, ink calm);
typedef enum { G_OFF, G_LOW, G_MEDIUM, G_STRONG, G_CUSTOM = 5, G_RESISTOR, G_AMOUNT, G_CUTOFF, G_DELAY, G_SOURCE } glyph;   /* the modes as out_feed has them */
void glyph_draw(view *v, float x, float y, float w, glyph kind, ink c);   /* in the middle of it */

/* ---- glass.c ---- */
typedef struct pane pane;
struct pane {
    HWND owner;
    POINT at;                                        /* its corner, on the screen; or in the */
    bool floor;                                      /* on the window's colour: nothing shines through */
    bool middle, lives;                              /* middle of its owner; lives: drawn again and again */
    const wchar_t *name;
    float w, scroll, tall;
    float (*draw)(pane *p);                          /* returns how tall it is */
    void (*press)(pane *p, int id, int arg);
    void (*drag)(pane *p, int id, float x);          /* while the button is down; NULL: nothing slides */
    void (*key)(pane *p, WPARAM key);
    void *data;
    view v;
    bool blurs, done;
    int result;
    pane *under;
};
int  pane_run(pane *p);                              /* until pane_close, whose result it returns; 0: a click beside it, or Esc */
void pane_close(pane *p, int result);
int  menu_at(HWND h, POINT p, const wchar_t *const *items, const int *ids, int n);
bool pane_open(void);

#endif
