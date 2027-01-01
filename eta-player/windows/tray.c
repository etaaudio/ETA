/* ETA Player's icon in the notification area, as the Mac has it in the menu bar: a click minimizes the window or shows it again, a right-click opens a panel with what plays, its buttons and
 * what comes next. player.c has the icon itself. SPDX-License-Identifier: MIT */
#include "app.h"

/* Some of the window shows, also beside another program's: then a click minimizes it, and the music plays on. */
bool window_seen(void)
{
    enum { ACROSS = 12 };
    RECT r;
    if (!IsWindowVisible(win) || IsIconic(win) || !GetWindowRect(win, &r)) return false;
    for (int i = 0; i < ACROSS * ACROSS; i++) {
        POINT p = { r.left + (r.right - r.left) * (2 * (i % ACROSS) + 1) / (2 * ACROSS), r.top + (r.bottom - r.top) * (2 * (i / ACROSS) + 1) / (2 * ACROSS) };
        HWND h = WindowFromPoint(p);
        if (h && GetAncestor(h, GA_ROOT) == win) return true;
    }
    return false;
}

enum { P_PLAY = 1, P_STOP, P_OPEN, P_EXIT, P_TEXT, NEXT = 3, WIDE = 320, EDGE = 16 };
static void two_lines(view *v, box b, const song *s, const wchar_t *title, float size, const wchar_t *before)   /* before: for screen readers */
{
    const wchar_t *by = s ? W(s->artist) : L"";
    spot_add(v, b, P_TEXT, (int)b.y, ROLE_TEXT, F(L"%ls%.70ls%ls%.60ls", before, title, by[0] ? L", " : L"", by));
    text(v, at(b.x, by[0] ? b.y : b.y + 9, b.w, 18), title, size, SEMIBOLD, LEFT, fg(1));
    if (by[0]) text(v, at(b.x, b.y + 18, b.w, 18), by, size, REGULAR, LEFT, fg(0.6f));
}
static void line(view *v, float y) { fill(v, at(EDGE, y, v->w - 2 * EDGE, 1), fg(0.14f)); }
static void round_key(view *v, float x, float y, int id, const wchar_t *name, wchar_t code, float size, bool can)
{
    box b = at(x - 17, y - 17, 34, 34);
    if (can) click_button(v, b, id, 0, name); else spot_add(v, b, id, 0, ROLE_BUTTON, name)->off = true;
    icon(v, x, y, code, size, fg(can ? 1 : 0.35f));
}
static float row(view *v, float y, int id, const wchar_t *name)
{
    box b = at(6, y, v->w - 12, 32);
    spot_add(v, b, id, 0, ROLE_BUTTON, name);
    if (is_hot(v, id, 0)) round_box(v, b, 6, fg(is_down(v, id, 0) ? 0.2f : 0.13f));
    text(v, at(EDGE, y, v->w - 2 * EDGE, 32), name, 14, REGULAR, LEFT, fg(1));
    return y + 32;
}
static float panel(pane *p)
{
    view *v = &p->v;
    const song *s = asked_song(), *next[NEXT];
    const int n = up_next(next, NEXT);
    int plays;
    double today;
    float x = EDGE, y = EDGE, keys = v->w - EDGE - 72;
    if (art) { cover_box(v, s ? s->path : NULL, s ? s->changed : 0, at(x, y, 56, 56)); x += 68; }
    two_lines(v, at(x, y + 10, keys - 8 - x, 36), s, s ? W(s->title) : now_title, 14, L"");
    round_key(v, keys + 17, y + 28, P_PLAY, playing && !paused ? L"Pause" : L"Play", playing && !paused ? 0xF8AE : 0xF5B0, 22, playing || s || mix_list.n);
    round_key(v, keys + 55, y + 28, P_STOP, stop_name(), 0xE71A, 15, can_stop());
    y += 56 + 12;
    if (n) {
        line(v, y);
        text(v, at(EDGE, y + 10, v->w - 2 * EDGE, 16), L"Up Next", 12, SEMIBOLD, LEFT, fg(0.6f));
        y += 34;
        for (int i = 0; i < n; i++, y += 42) {
            if (art) cover_box(v, next[i]->path, next[i]->changed, at(EDGE, y + 3, 30, 30));
            two_lines(v, at(art ? EDGE + 40 : EDGE, y, v->w - 2 * EDGE - (art ? 40 : 0), 36), next[i], W(next[i]->title), 13, L"Next: ");
        }
        y += 4;
    }
    if (s && log_numbers(s, &plays, &today)) {   /* nothing while the listening log is paused or empty */
        int m = (int)(today / 60);
        line(v, y);
        spot_add(v, at(EDGE, y + 8, v->w - 2 * EDGE, 18), P_TEXT, 1, ROLE_TEXT, F(L"Played %d time%ls. Today: %d minutes", plays, plays == 1 ? L"" : L"s", m));
        text(v, at(EDGE, y + 8, v->w - 2 * EDGE, 18), F(L"Played %d time%ls", plays, plays == 1 ? L"" : L"s"), 12, REGULAR, LEFT, fg(0.6f));
        text(v, at(EDGE, y + 8, v->w - 2 * EDGE, 18), m < 60 ? F(L"Today %d min", m) : F(L"Today %d h %d min", m / 60, m % 60), 12, REGULAR, RIGHT, fg(0.6f));
        y += 34;
    }
    line(v, y);
    y = row(v, y + 6, P_OPEN, L"Open ETA Player");
    return row(v, y, P_EXIT, L"Exit") + 6;
}
static void pressed(pane *p, int id, int arg)
{
    (void)arg;
    if (id == P_PLAY) play_pause(); else if (id == P_STOP) stop_music(); else pane_close(p, id);
}
static void keyed(pane *p, WPARAM k) { if (k == VK_SPACE && !p->v.ring) play_pause(); else tab_key(&p->v, k); }

int tray_panel(void)
{
    static ULONGLONG closed;
    pane p = { .name = L"ETA Player", .w = WIDE, .lives = true, .draw = panel, .press = pressed, .key = keyed };
    if (pane_open() || GetTickCount64() - closed < 300) return TRAY_NOTHING;   /* the press of this very click closed it */
    GetCursorPos(&p.at);
    int r = pane_run(&p);
    closed = GetTickCount64();
    return r == P_OPEN ? TRAY_OPEN : r == P_EXIT ? TRAY_EXIT : TRAY_NOTHING;
}
