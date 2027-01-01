/* The small player: a little window over the other programs, in place of the large one. SPDX-License-Identifier: MIT */
#include "app.h"
#include <dwmapi.h>

enum { S_FOLD = ID_SMALL, S_CLOSE, S_BACK, S_PREV, S_PLAY, S_NEXT, S_SEEK, S_STOP };
HWND small_win;
static view S;
static bool folded, over;

static SIZE size_(void) { UINT d = GetDpiForWindow(small_win); return (SIZE){ MulDiv(folded ? 220 : 260, (int)d, 96), MulDiv(folded ? 220 : 392, (int)d, 96) }; }

static void names(view *v, float x, float y, float w)
{
    text(v, at(x, y, w, 19), now_title, 14, SEMIBOLD, CENTRE, fg(1));
    text(v, at(x, y + 19, w, 18), now_more, 13, REGULAR, CENTRE, fg(0.75f));
}
static void keys(view *v, float x, float y, float size, float gap)   /* around x, y */
{
    bool runs = playing && !paused;
    float d = size + gap + size * 0.25f, r = size * 0.95f;
    click_button(v, at(x - d - r, y - r, 2 * r, 2 * r), S_PREV, 0, L"Previous"); icon(v, x - d, y, 0xE892, size, fg(1));
    click_button(v, at(x - r * 1.15f, y - r * 1.15f, 2.3f * r, 2.3f * r), S_PLAY, 0, runs ? L"Pause" : L"Play"); icon(v, x, y, runs ? 0xE769 : 0xF5B0, size * 1.35f, fg(1));
    click_button(v, at(x + d - r, y - r, 2 * r, 2 * r), S_NEXT, 0, L"Next"); icon(v, x + d, y, 0xE893, size, fg(1));
}
static void paint(void)
{
    view *v = &S;
    const song *s = now_song;
    if (!view_begin(v, wash())) return;
    float side = v->w;
    bool was = dark, seen = over || v->ring;
    wchar_t a[16], z[16];
    cover_box(v, art && s ? s->path : NULL, s ? s->changed : 0, at(0, 0, side, side));
    if (folded && seen) {
        fill(v, at(0, 0, side, side), grey(0, 0.55f));
        dark = true;   /* white on the darkened cover */
        keys(v, side / 2, side / 2, 22, 26);
        panel_pill(v, at(side / 2 - 50, 7, 100, 20), S_BACK, 10);
        names(v, 13, side - 58, side - 26);
        seek_line(v, at(13, side - 18, side - 26, 14), S_SEEK);
        dark = was;
    }
    if (!folded) {
        float y = side + 11;
        names(v, 18, y, side - 36);
        seek_line(v, at(18, y + 43, side - 36, 14), S_SEEK);
        mmss(shown_at(), a); mmss(duration, z);
        text(v, at(18, y + 56, 60, 18), a, 11, REGULAR, LEFT, fg(0.6f));
        text(v, at(side - 78, y + 56, 60, 18), z, 11, REGULAR, RIGHT, fg(0.6f));
        panel_pill(v, at(side / 2 - 50, y + 55, 100, 20), S_BACK, 10);
        keys(v, side / 2, y + 98, 18, 30);
        if (can_stop()) { click_button(v, at(side - 41, y + 84, 28, 28), S_STOP, 0, stop_name()); icon(v, side - 27, y + 98, 0xE71A, 13, fg(1)); }   /* not on the bare cover: no room */
    }
    if (seen) {
        const struct { float x; int id; wchar_t code; const wchar_t *name; } B[] = {
            { side - 28, S_CLOSE, 0xE711, L"Back to the large player" }, { side - 52, S_FOLD, folded ? 0xE70D : 0xE70E, folded ? L"Show the player below the cover" : L"Only the cover" } };
        for (size_t i = 0; i < N(B); i++) {
            circle(v, B[i].x + 10, 18, 10, grey(0, is_hot(v, B[i].id, 0) ? 0.7f : 0.45f));
            lstrcpynW(spot_add(v, at(B[i].x, 8, 20, 20), B[i].id, 0, ROLE_BUTTON, B[i].name)->tip, B[i].name, 160);
            icon(v, B[i].x + 10, 18.5f, B[i].code, 9, grey(1, 1));
        }
    }
    view_end(v);
    access_focus(v);
}
void small_redraw(void) { if (small_win) InvalidateRect(small_win, NULL, FALSE); }

void small_press(int id)
{
    switch (id) {
    case S_FOLD: {
        folded = !folded;
        set_setting(L"smallFolded", folded);
        SIZE s = size_();
        SetWindowPos(small_win, NULL, 0, 0, s.cx, s.cy, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);   /* the upper left corner stays */
        break;
    }
    case S_CLOSE: case S_BACK: PostMessageW(small_win, WM_CLOSE, 0, 0); break;
    case S_PREV: play_prev(); break;
    case S_PLAY: play_pause(); break;
    case S_NEXT: play_next(); break;
    case S_STOP: stop_music(); break;
    }
    small_redraw();
}

static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    float k = S.dpi > 0 ? 96 / S.dpi : 1, x = (float)(short)LOWORD(lp) * k, y = (float)(short)HIWORD(lp) * k;
    spot *s;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT p; BeginPaint(h, &p); paint(); EndPaint(h, &p); return 0; }
    case WM_DPICHANGED: { const RECT *r = (const RECT *)lp; SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_MOUSEMOVE: {
        TRACKMOUSEEVENT t = { sizeof t, TME_LEAVE, h, 0 };
        TrackMouseEvent(&t);
        s = spot_at(&S, x, y);
        int id = s ? s->id : 0;
        if (S.down_id == S_SEEK) { for (int i = 0; i < S.nspots; i++) if (S.spots[i].id == S_SEEK) { seek_drag(MOVE, S.spots[i].b, x); break; } }
        if (!over || id != S.hot_id) { over = true; S.hot_id = id; S.hot_arg = 0; small_redraw(); }
        return 0;
    }
    case WM_MOUSELEAVE: over = false; S.hot_id = 0; small_redraw(); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        S.ring = false;
        s = spot_at(&S, x, y);
        if (!s) { ReleaseCapture(); SendMessageW(h, WM_NCLBUTTONDOWN, HTCAPTION, 0); return 0; }   /* anywhere else the window moves with it */
        S.down_id = s->off ? 0 : s->id; S.down_arg = 0;
        SetCapture(h);
        if (S.down_id == S_SEEK) seek_drag(PRESS, s->b, x);
        small_redraw();
        return 0;
    case WM_LBUTTONUP: {
        int was = S.down_id;
        S.down_id = 0;
        ReleaseCapture();
        s = spot_at(&S, x, y);
        if (was == S_SEEK) { int i = S.nspots; while (i-- && S.spots[i].id != S_SEEK) {} if (i >= 0) seek_drag(RELEASE, S.spots[i].b, x); else seek_free(); }   /* folded meanwhile, it isn't always there */
        else if (was && s && s->id == was) small_press(was);
        small_redraw();
        return 0;
    }
    case WM_CAPTURECHANGED: if (S.down_id) { S.down_id = 0; seek_free(); } return 0;
    case WM_KEYDOWN:
        if ((wp == VK_RETURN || wp == VK_SPACE) && lp & 1 << 30) return 0;
        if (wp == 'M' && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) < 0) { small_show(false); return 0; }
        if (tab_key(&S, wp)) { small_redraw(); return 0; }
        if (wp == VK_SPACE) { play_pause(); return 0; }
        break;
    case WM_GETOBJECT: { LRESULT r = access_object(&S, wp, lp); if (r) return r; break; }
    case WM_APP_PRESS: small_press((int)wp); return 0;
    case WM_CLOSE: small_show(false); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void small_show(bool on)
{
    if (on == !!small_win) return;
    ReleaseCapture();   /* with the keys, while the position line is held */
    if (!on) {   /* the large window is there again */
        RECT r;
        GetWindowRect(small_win, &r);
        if (!IsIconic(small_win)) { set_setting(L"smallX", r.left); set_setting(L"smallY", r.top); }
        HWND h = small_win;
        small_win = NULL;
        ShowWindow(win, IsIconic(win) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(win);
        DestroyWindow(h);
        view_free(&S);
        memset(&S, 0, sizeof S);
        return;
    }
    static bool known;
    if (!known) {
        WNDCLASSEXW c = { .cbSize = sizeof c, .style = CS_DBLCLKS | CS_DROPSHADOW, .lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .hIcon = app_icon, .hCursor = LoadCursorW(NULL, IDC_ARROW), .lpszClassName = L"EtaSmallPlayer" };
        known = RegisterClassExW(&c);
    }
    folded = setting(L"smallFolded", 0);
    over = false;
    POINT p = { setting(L"smallX", INT_MIN), setting(L"smallY", INT_MIN) };
    small_win = CreateWindowExW(WS_EX_TOPMOST | WS_EX_APPWINDOW, L"EtaSmallPlayer", L"ETA Player", WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU, p.x == INT_MIN ? 0 : p.x, p.y == INT_MIN ? 0 : p.y, 260, 392, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (!small_win) return;
    S.h = small_win;
    DWORD round_ = 2;
    DwmSetWindowAttribute(small_win, 33, &round_, sizeof round_);   /* Windows 11's round corners */
    SIZE s = size_();
    RECT r = { p.x, p.y, p.x + s.cx, p.y + s.cy };
    MONITORINFO m = { .cbSize = sizeof m };
    bool there = p.x != INT_MIN && MonitorFromRect(&r, MONITOR_DEFAULTTONULL);
    GetMonitorInfoW(there ? MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST) : MonitorFromWindow(win, MONITOR_DEFAULTTONEAREST), &m);
    RECT w = m.rcWork;
    if (!there || r.left < w.left || r.top < w.top || r.right > w.right || r.bottom > w.bottom) { p.x = (w.left + w.right - s.cx) / 2; p.y = (w.top + w.bottom - s.cy) / 2; }   /* that display is gone */
    SetWindowPos(small_win, HWND_TOPMOST, p.x, p.y, s.cx, s.cy, 0);
    ShowWindow(small_win, SW_SHOW);
    SetForegroundWindow(small_win);
    ShowWindow(win, SW_HIDE);
}
