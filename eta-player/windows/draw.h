/* Drawing for ETA Player: Direct2D and DirectWrite in one place, and the spots of a window that can be clicked. SPDX-License-Identifier: MIT
 *
 * A window is drawn anew as a whole. What can be clicked is told while it is drawn (spot), so what shows and what reacts can't differ; the same list
 * serves the keyboard (Tab) and screen readers (access.c). All sizes are in units of 1/96 inch. */
#ifndef DRAW_H
#define DRAW_H
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define COBJMACROS
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <d2d1.h>
#include <dwrite.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "library.h"

#define N(a) (sizeof(a) / sizeof *(a))
typedef D2D1_COLOR_F ink;
typedef struct { float x, y, w, h; } box;
static inline box at(float x, float y, float w, float h) { return (box){ x, y, w, h }; }
static inline box inset(box b, float d) { return (box){ b.x + d, b.y + d, b.w - 2 * d, b.h - 2 * d }; }
static inline bool in_box(box b, float x, float y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }

enum { ROLE_BUTTON, ROLE_CHECK, ROLE_RADIO, ROLE_ROW, ROLE_SLIDER, ROLE_TEXT, ROLE_AREA };   /* TEXT: only for screen readers. AREA: takes the mouse only */
typedef struct { box b; int id, arg, role; bool on, off, group; wchar_t name[160], tip[160]; } spot;   /* id, arg: what click() is told; on: ticked; off: can't be used */

typedef struct {
    HWND h;
    ID2D1HwndRenderTarget *hwnd;
    ID2D1RenderTarget *t;
    ID2D1SolidColorBrush *b;
    float w, h_, dpi;
    spot *spots;
    int nspots, cap;
    int hot_id, hot_arg, down_id, down_arg, focus_id, focus_arg;   /* under the mouse, pressed, and with the keyboard */
    bool ring;             /* the keyboard was used: show where it is */
    bool clear;            /* what is behind the window shows through it */
    unsigned target;       /* another number for each render target: pictures belong to one */
    box clip[8];
    int nclip;
} view;

bool draw_start(void);                       /* once */
bool view_begin(view *v, ink back);          /* false: nothing to draw on now */
void view_end(view *v);
void view_free(view *v);
spot *spot_add(view *v, box b, int id, int arg, int role, const wchar_t *name);
spot *spot_at(view *v, float x, float y);    /* the topmost one */
bool is_hot(const view *v, int id, int arg);
bool is_down(const view *v, int id, int arg);

static inline ink rgba(float r, float g, float b, float a) { return (ink){ r, g, b, a }; }
static inline ink grey(float l, float a) { return (ink){ l, l, l, a }; }
static inline ink fade(ink c, float a) { c.a *= a; return c; }
ink hsv(double h, double s, double v);
ink mix(ink a, ink b, float t);

void fill(view *v, box b, ink c);
void round_box(view *v, box b, float r, ink c);
void round_line(view *v, box b, float r, float width, ink c);
void round_down(view *v, box b, float r, ink top, ink bottom);        /* a colour that changes from top to bottom */
void round_across(view *v, box b, float r, const D2D1_GRADIENT_STOP *s, int n);   /* and from left to right */
void circle(view *v, float x, float y, float r, ink c);
void wheel(view *v, float x, float y, float r);                       /* all the colours, white in the middle; from the top clockwise as in covers.c */
void ring(view *v, float x, float y, float r, float width, ink c);
void shadow(view *v, box b, float r, float size, float down, float dark);
void glass_box(view *v, box b, float r, ink c, bool dark, float a);   /* c with light on its edges; flat in the middle, for a text field. a: how much of it is there */
void shape(view *v, const D2D1_POINT_2F *p, int n, float y0, float y1, ink top, ink bottom, ink edge_top, ink edge_bottom);   /* n corners, its colours from y0 down to y1 */
void stroke(view *v, const D2D1_POINT_2F *p, int n, float width, ink c);   /* a line through n points, with round ends */
void glass_line(view *v, const D2D1_POINT_2F *p, int n, float width, ink c, float light);   /* the same of glass; light: how wide the light on its edges is, 1 is little */
void glow(view *v, float x, float y, float rx, float ry, const D2D1_GRADIENT_STOP *s, int n);   /* a round place whose colour changes from its middle outwards */
void edge_light(view *v, box b, float r, float a);                    /* light on the edge of glass: bright at the upper left, and again a little at the lower right */
void clip_push(view *v, box b);
void clip_pop(view *v);

enum { LEFT, CENTRE, RIGHT };
enum { REGULAR = 400, MEDIUM = 500, SEMIBOLD = 600, BOLD = 700 };
/* One line, cut with "..." where it doesn't fit; in the middle of b's height. Returns its width. */
float text(view *v, box b, const wchar_t *s, float size, int weight, int align, ink c);
float text_width(const wchar_t *s, float size, int weight);
/* Several lines; returns their height. v NULL: only measured. */
float para(view *v, float x, float y, float w, const wchar_t *s, float size, int weight, int align, int most_lines, ink c);
void icon(view *v, float x, float y, wchar_t code, float size, ink c);   /* its middle; of Windows' own icon font */

/* Pictures: read on threads of their own, wanted by the song's path. NULL: not there yet, or none (*none tells). WM_APP_COVER is posted when one arrives. */
typedef struct picture picture;
double now_s(void);
picture *cover(const char *song, double changed, bool large, bool *none);
picture *cover_in_row(const char *song, double changed, bool large, double *came);   /* for the row of covers: only of this size, and when it came. One that left the row before its turn isn't read */
void row_drawn(void);                                            /* what the row didn't ask for since the last time has left it */
bool cover_hue(const char *song, double changed, double *hue);   /* false: not read yet; below 0: no colour; 2: no cover */
bool cover_is(const char *song, double changed, uint64_t *of);   /* which one it is: the sum of its file, or 0 for none; false: not read yet */
bool cover_second(const char *song, double changed, double *main, float c[3], bool *two);   /* its other colour (eta_glow_second), if there is one, from the small picture. Looks at every pixel of it: once will do. main: its hue, or 2; false: not read yet */
uint8_t *cover_file(const char *song, size_t *n);                /* the picture's file: free() it */
uint8_t *cover_inside(const char *song, size_t *n);              /* the one in the song itself, as it is: free() it */
bool cover_only_inside(const char *song);                        /* a JPEG or PNG in it, none beside it, and no other album in its folder: for a thread */
bool cover_copy(const char *song);                               /* then that one, as it is, as cover.jpg or cover.png beside it: for a thread */
void covers_shared(map folders);                                 /* those with several albums (shelf_shared): cover.jpg or cover.png there goes before the pictures in the songs only if it was chosen in Album Art. Takes them over */
bool cover_alone(const char *song);                              /* its folder isn't one of them */
extern const wchar_t *const COVER_FILES[5];                      /* cover.jpg and so on, beside the songs */
#define NO_COVER_FILES 125911584000000000u                       /* `beside`: this and the dates of the COVER_FILES in the song's folder, all added up; 0: not known */
bool cover_look(const char *song, double changed, uint64_t beside, uint8_t px[24 * 24 * 4]);   /* shrunk, for look_of, and its sample is kept; for a thread */
/* Samples: the covers of the library's albums, kept in %LOCALAPPDATA%\ETA\Covers, so that they show at once and while a NAS is off: all of them small, and large those seen last. */
bool sample_there(const char *song, double changed, uint64_t beside);   /* made with these files beside it; or none are kept here: nothing to make */
void samples_tidy(const shelf *s);                               /* removes those of songs that aren't in it */
void cover_changed(const char *folder, const shelf *s);          /* the album in it has another cover now: read anew when it is wanted, and the samples of its songs in s go. NULL: any may have */
void cover_gone(const char *song, double changed);               /* its sample goes */
bool cover_is(const char *song, double changed, uint64_t *of);   /* which one it is: the sum of its file, or 0 for none; false: not read yet */
picture *picture_read(const uint8_t *file, size_t n, int side, int *w, int *h);   /* one that is no song's: for a thread. w, h: the file's own size; NULL: it can't be opened, or is too large */
void picture_free(picture *p);
bool picture_look(const uint8_t *file, size_t n, uint8_t px[24 * 24 * 4]);   /* shrunk, for eta_look; for a thread */
void picture_fit(const picture *p, float *w, float *h);          /* half of its width and height, the larger one 0.5 */
void draw_picture(view *v, picture *p, box to, float alpha);     /* cut to a square */
void draw_round(view *v, picture *p, float x, float y, float r);   /* cut to a circle */
/* A square that leans back: its left and right edge, the middle of its height, and how high each edge is. */
typedef struct { float left, right, y, hl, hr; } lean;
lean leaning_box(float x, float y, float size, float tilt, float w, float h);   /* its middle at x, y; tilt: how far it is turned; w, h: half of its width and height, for a size of 1 */
void lean_fill(view *v, lean l, ink c);
void lean_floor(view *v, lean l, float down, float h, ink top, ink bottom);   /* what is `down` below it and h high, from one colour to another */
#define GLOW_ROOM 0.15f                                               /* on each side, for a square of 1 */
void lean_glow(view *v, lean l, bool turned, ink c);                  /* a blurred square; l: with that room around it. turned: as far as covers turn, always the same */
void draw_lean(view *v, picture *p, lean l, float down, float refl, float alpha);   /* refl above 0: that much of it upside down, `down` below it */
bool on_hard_disk(const char *path);                             /* it reads files one at a time faster than several at once. false: an SSD, a network folder, or it doesn't say */
void draw_lean_whole(view *v, picture *p, lean l);                    /* not cut to a square: for a lean of picture_fit */
void covers_start(HWND tell_wnd, UINT msg);
#endif
