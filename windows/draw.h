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

#define N(a) (sizeof(a) / sizeof *(a))
typedef D2D1_COLOR_F ink;
typedef struct { float x, y, w, h; } box;
static inline box at(float x, float y, float w, float h) { return (box){ x, y, w, h }; }
static inline box inset(box b, float d) { return (box){ b.x + d, b.y + d, b.w - 2 * d, b.h - 2 * d }; }
static inline bool in_box(box b, float x, float y) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; }

enum { ROLE_BUTTON, ROLE_CHECK, ROLE_RADIO, ROLE_ROW, ROLE_SLIDER, ROLE_AREA };   /* AREA: takes the mouse only */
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
void ring(view *v, float x, float y, float r, float width, ink c);
void shadow(view *v, box b, float r, float size, float down, float dark);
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
picture *cover(const char *song, double changed, bool large, bool *none);
bool cover_hue(const char *song, double changed, double *hue);   /* false: not read yet; below 0: no colour; 2: no cover */
uint8_t *cover_file(const char *song, size_t *n);                /* the picture's file: free() it */
bool cover_look(const char *song, uint8_t px[24 * 24 * 4]);      /* shrunk, for look_of; for a thread */
void draw_picture(view *v, picture *p, box to, float alpha);     /* cut to a square */
void draw_strip(view *v, picture *p, box to, float left, float right, bool upside, float alpha);   /* a slice of it: left and right 0 to 1 */
void covers_start(HWND tell_wnd, UINT msg);
#endif
