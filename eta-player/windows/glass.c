/* What floats over the player as glass: the menus, and the window with crossfeed. SPDX-License-Identifier: MIT
 *
 * Each is a window of its own, so that Windows 11 blurs what is behind it. Older versions, and Windows without transparency, show it in one colour. */
#include "app.h"
#include <dwmapi.h>
#include <math.h>
#include <wchar.h>

static pane *front;   /* the one on top; under it, those it was opened from */

void pane_close(pane *p, int result) { if (!p->done) { p->result = result; p->done = true; } }   /* the first counts: losing the keyboard afterwards says 0 */
static float paint(pane *p)
{
    view *v = &p->v;
    if (!view_begin(v, p->floor ? solid(dark ? 0.08f : 0.1f) : p->blurs ? rgba(0, 0, 0, 0) : solid(0.12f))) return 0;
    if (!p->floor) glass_box(v, at(0, 0, v->w, v->h_), 8, fade(solid(dark ? 0.1f : 0.14f), p->blurs ? 0.5f : 1), dark, 1);
    float need = p->draw(p);
    view_end(v);
    access_focus(v);
    return need;
}
/* As tall as what is in it, and within the screen. */
static void place(pane *p, float need)
{
    MONITORINFO m = { .cbSize = sizeof m };
    RECT o;
    float k = p->v.dpi / 96;
    int w = (int)ceilf(p->w * k), h = (int)ceilf(need * k), x = p->at.x, y = p->at.y;
    GetMonitorInfoW(MonitorFromPoint(p->at, MONITOR_DEFAULTTONEAREST), &m);
    RECT r = m.rcWork;
    if (h > r.bottom - r.top) h = r.bottom - r.top;
    if (p->middle && p->tall > 0 && GetWindowRect(p->v.h, &o)) { x = o.left; y = o.top; }   /* what is at its top stays under the pointer */
    else if (p->middle && GetWindowRect(p->owner, &o)) { x = (o.left + o.right - w) / 2; y = (o.top + o.bottom - h) / 2; }
    else { if (x + w > r.right) x -= w; if (y + h > r.bottom) y = y - h >= r.top ? y - h : r.bottom - h; }
    x = x + w > r.right ? r.right - w : x; x = x < r.left ? r.left : x;
    y = y + h > r.bottom ? r.bottom - h : y; y = y < r.top ? r.top : y;
    SetWindowPos(p->v.h, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
    p->tall = need;
}
bool pane_open(void) { return front; }   /* a second click on a slow list, or something else meanwhile: no menu on top of it */
static bool is_pane(HWND h) { for (pane *p = front; p; p = p->under) if (p->v.h == h) return true; return false; }

static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    pane *p = (pane *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!p) return DefWindowProcW(h, msg, wp, lp);
    view *v = &p->v;
    float k = v->dpi > 0 ? 96 / v->dpi : 1, x = (float)(short)LOWORD(lp) * k, y = (float)(short)HIWORD(lp) * k;
    bool in = x >= 0 && y >= 0 && x < v->w && y < v->h_;
    spot *s;
    switch (msg) {
    case WM_NCCALCSIZE: if (wp) return 0; break;   /* the frame, which Windows blurs only with, is all covered */
    case WM_NCHITTEST: return HTCLIENT;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT q;
        BeginPaint(h, &q);
        float need = paint(p);
        EndPaint(h, &q);
        if (need > 0 && fabsf(need - p->tall) > 0.5f) { place(p, need); InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    case WM_TIMER: InvalidateRect(h, NULL, FALSE); return 0;   /* what eta-send says, and a knob on its way */
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) SetCapture(h);   /* a click beside it closes it, and does nothing else */
        else if (!is_pane((HWND)lp)) pane_close(p, 0);
        return 0;
    case WM_MOUSEMOVE: {
        s = in ? spot_at(v, x, y) : NULL;
        int id = s && !s->off ? s->id : 0, arg = id ? s->arg : 0;
        if (v->down_id && p->drag) { p->drag(p, v->down_id, x); InvalidateRect(h, NULL, FALSE); }
        if (id != v->hot_id || arg != v->hot_arg) { v->hot_id = id; v->hot_arg = arg; InvalidateRect(h, NULL, FALSE); }
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN:
        if (!in) { pane_close(p, 0); return 0; }
        s = spot_at(v, x, y);
        v->ring = false;
        v->down_id = s && !s->off ? s->id : 0; v->down_arg = v->down_id ? s->arg : 0;
        if (v->down_id && p->drag) p->drag(p, v->down_id, x);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_LBUTTONUP: case WM_RBUTTONUP: {
        int id = v->down_id, arg = v->down_arg;
        v->down_id = 0;
        s = in ? spot_at(v, x, y) : NULL;
        InvalidateRect(h, NULL, FALSE);
        if (id && s && s->id == id && s->arg == arg) p->press(p, id, arg);
        return 0;
    }
    case WM_MOUSEWHEEL: p->scroll -= (float)(short)HIWORD(wp) / WHEEL_DELTA * 64; InvalidateRect(h, NULL, FALSE); return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) pane_close(p, 0); else p->key(p, wp);
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_GETOBJECT: { LRESULT r = access_object(v, wp, lp); if (r) return r; break; }
    case WM_APP_PRESS: p->press(p, (int)wp, (int)lp); return 0;
    case WM_CLOSE: pane_close(p, 0); return 0;
    case WM_DESTROY: pane_close(p, 0); SetWindowLongPtrW(h, GWLP_USERDATA, 0); v->h = NULL; return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int pane_run(pane *p)   /* until something in it is chosen */
{
    static bool known;
    if (!known) {
        WNDCLASSEXW c = { .cbSize = sizeof c, .style = CS_DBLCLKS | CS_DROPSHADOW, .lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .hCursor = LoadCursorW(NULL, IDC_ARROW), .lpszClassName = L"EtaGlass" };
        known = RegisterClassExW(&c);
    }
    HWND was = GetForegroundWindow(), h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"EtaGlass", p->name, WS_POPUP | WS_THICKFRAME, p->at.x, p->at.y, 100, 100, p->owner, NULL, GetModuleHandleW(NULL), NULL);
    if (!h) return 0;
    BOOL d = dark;
    DWORD round_ = 2, acrylic = 3;   /* DWMWCP_ROUND, DWMSBT_TRANSIENTWINDOW */
    DwmSetWindowAttribute(h, 20, &d, sizeof d);
    DwmSetWindowAttribute(h, 33, &round_, sizeof round_);
    DWORD none = 0xFFFFFFFE; DwmSetWindowAttribute(h, 35, &none, sizeof none);   /* DWMWA_CAPTION_COLOR: no strip of the accent colour where a title would be */
    p->blurs = SUCCEEDED(DwmExtendFrameIntoClientArea(h, &(MARGINS){ -1, -1, -1, -1 })) && SUCCEEDED(DwmSetWindowAttribute(h, 38, &acrylic, sizeof acrylic));
    p->v = (view){ .h = h, .clear = p->blurs, .dpi = (float)GetDpiForWindow(h) };
    p->under = front;
    front = p;
    SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)p);
    SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    place(p, 100); p->tall = 0;   /* not its place yet */
    place(p, paint(p));   /* now it is known how tall */
    paint(p);
    ShowWindow(h, SW_SHOW);
    SetForegroundWindow(h);
    if (IsWindowVisible(p->owner)) SendMessageW(p->owner, WM_NCACTIVATE, TRUE, 0);   /* its title stays as it is, as with Windows' own menus */
    if (p->lives) SetTimer(h, 1, 30, NULL);
    MSG m;
    while (!p->done) {
        BOOL more = GetMessageW(&m, NULL, 0, 0);
        if (more <= 0) { if (!more) PostQuitMessage((int)m.wParam); break; }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    front = p->under;
    bool left = GetForegroundWindow() != h;   /* for another program */
    if (p->v.h) {
        ReleaseCapture();
        if (!left && IsWindow(was)) SetForegroundWindow(was);
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        DestroyWindow(h);
    }
    if (left && front) pane_close(front, 0);
    view_free(&p->v);
    free(p->v.spots);
    return p->result;
}

/* ---- menus ---- */

typedef struct { const wchar_t *const *items; const int *ids; int n; bool marks; } list;
enum { ROW = 32, LINE = 9, EDGE = 5 };
static bool can_choose(int id) { return id && id != HEADING; }
static float menu_draw(pane *p)
{
    const list *l = p->data;
    view *v = &p->v;
    float need = 2 * EDGE, in = v->w - 2 * EDGE;
    for (int i = 0; i < l->n; i++) need += l->items[i] ? ROW : LINE;
    p->scroll = fmaxf(fminf(p->scroll, need - v->h_), 0);
    float y = EDGE - p->scroll, left = l->marks ? 34 : 12;
    clip_push(v, at(0, 2, v->w, v->h_ - 4));
    for (int i = 0; i < l->n; i++) {
        if (!l->items[i]) { fill(v, at(EDGE + 8, y + 4, in - 16, 1), fg(0.14f)); y += LINE; continue; }
        const wchar_t *tab = wcschr(l->items[i], '\t');
        wchar_t name[300];
        lstrcpynW(name, l->items[i], tab ? (int)(tab - l->items[i]) + 1 : (int)N(name));
        box b = at(EDGE, y, in, ROW);
        bool can = can_choose(l->ids[i]), heads = l->ids[i] == HEADING;
        spot *s = spot_add(v, b, i + 1, 0, l->ids[i] < 0 ? ROLE_CHECK : ROLE_BUTTON, name);
        s->on = l->ids[i] < 0; s->off = !can;
        if (can && is_hot(v, i + 1, 0)) round_box(v, b, 6, fg(is_down(v, i + 1, 0) ? 0.2f : 0.13f));
        ink c = fg(can ? 1 : 0.42f);
        if (l->ids[i] < 0) icon(v, b.x + 17, y + ROW / 2, 0xE73E, 12, c);
        if (abs(l->ids[i]) == ID_TIDY) { ring(v, b.x + 17, y + ROW / 2, 7.5f, 1.2f, c); ring(v, b.x + 17, y + ROW / 2, 2.5f, 1.2f, c); }   /* its CD */
        text(v, at(b.x + left, y, in - left - 12, ROW), name, heads ? 13 : 14, heads ? SEMIBOLD : REGULAR, LEFT, c);
        if (tab) text(v, at(b.x + left, y, in - left - 12, ROW), tab + 1, 12, REGULAR, RIGHT, fg(0.55f));
        y += ROW;
    }
    clip_pop(v);
    return need;
}
static void menu_press(pane *p, int id, int arg)
{
    const list *l = p->data;
    (void)arg;
    if (id > 0 && id <= l->n && can_choose(l->ids[id - 1])) pane_close(p, abs(l->ids[id - 1]));
}
static void menu_key(pane *p, WPARAM k)
{
    const list *l = p->data;
    int i = p->v.hot_id - 1, step = k == VK_DOWN || k == VK_HOME || (k == VK_TAB && GetKeyState(VK_SHIFT) >= 0) ? 1 : k == VK_UP || k == VK_END || k == VK_TAB ? -1 : 0;
    if (k == VK_RETURN || k == VK_SPACE) { menu_press(p, i + 1, 0); return; }
    bool letter = (k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9');
    if (letter) step = 1;
    if (!step) return;
    if (k == VK_HOME || (i < 0 && step > 0)) i = -1;
    if (k == VK_END || (i < 0 && step < 0)) i = l->n;
    for (int c = 0; c < l->n; c++) {
        i = (i + step + l->n) % l->n;
        if (!l->items[i] || !can_choose(l->ids[i]) || (letter && towupper(l->items[i][0]) != (wint_t)k)) continue;
        p->v.hot_id = p->v.focus_id = i + 1; p->v.hot_arg = p->v.focus_arg = 0;
        float y = EDGE;
        for (int j = 0; j < i; j++) y += l->items[j] ? ROW : LINE;
        if (y - EDGE < p->scroll) p->scroll = y - EDGE; else if (y + ROW + EDGE > p->scroll + p->v.h_) p->scroll = y + ROW + EDGE - p->v.h_;
        return;
    }
}
int menu_at(HWND h, POINT at_, const wchar_t *const *items, const int *ids, int n)
{
    list l = { items, ids, n, false };
    float w = 0;
    for (int i = 0; i < n; i++) {
        if (!items[i]) continue;
        const wchar_t *tab = wcschr(items[i], '\t');
        l.marks |= ids[i] < 0 || ids[i] == ID_TIDY;
        w = fmaxf(w, text_width(items[i], 14, REGULAR) + (tab ? 24 : 0));
    }
    pane p = { .owner = h, .at = at_, .name = L"Menu", .w = fminf(fmaxf(w + (l.marks ? 34 : 12) + 14 + 2 * EDGE, 150), 560), .draw = menu_draw, .press = menu_press, .key = menu_key, .data = &l };
    return n ? pane_run(&p) : 0;
}
