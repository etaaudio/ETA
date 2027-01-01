/* Mix: the page with ETA's list, what plays and what comes next, the moods, and the listener's own numbers on cards. And the rings, there and in the bar. As the Mac's MixPage.swift and MixCards.swift.
 * SPDX-License-Identifier: MIT */
#include "app.h"
#include "insights.h"
#include <time.h>

enum { M_ROW = ID_MIX, M_SCROLL, M_TOP, M_NOTHING, M_PLAY, M_ADD, M_ARTIST, M_RINGS, M_MOOD, M_NUMBERS, M_RESUME, M_BAR_RINGS };
enum { SIDE = 28, ROW = 52, CARDS = 270, GAP = 12, TALL = 640 };   /* TALL: the page has room for the cards */
static const wchar_t *const MOODS_SAY[MOODS] = { L"Calm", L"Balanced", L"Energetic", L"Shuffle library" }, *const MONTHS[] = { L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec" };
static float scroll, tall, rows_at;   /* the page's place and height, and where its songs begin */
static wchar_t told[300];             /* what became of a drop, for a moment */
static double told_until;

void mix_told(const wchar_t *what) { lstrcpynW(told, what, N(told)); told_until = now_s() + 8; SetTimer(win, 6, 8050, NULL); }
void mix_to_playing(void) { scroll = 0; }

/* ---- the rings ---- */

/* Their colour says whether Mix picked the song that plays. They turn against each other while a new list is made, at least once around. The same in both places. */
static void rings(view *v, float x, float y, float side, float width, ink c, float turn)
{
    enum { PARTS = 40 };
    float most = side / 2, radius[] = { most - 1, most / 2 - 0.5f }, from[] = { -20 - 360 * turn, 160 + 360 * turn };
    for (int k = 0; k < 2; k++) {
        D2D1_POINT_2F p[PARTS + 1];
        for (int i = 0; i <= PARTS; i++) { float a = (from[k] + 290 * (float)i / PARTS) * 0.01745329f; p[i] = (D2D1_POINT_2F){ x + radius[k] * cosf(a), y + radius[k] * sinf(a) }; }
        stroke(v, p, PARTS + 1, width, c);
    }
}
static void rings_mark(view *v, float x, float y, float side)
{
    static double from, until;
    double t = now_s();
    bool renews = list_renews(&mix_list), on = mix_picked();
    if (renews && !still) { if (from <= 0) from = t; until = from + 0.7 * ceil((t - from) / 0.7 + 1e-6); }
    if (from > 0 && t < until) go_on(); else from = 0;
    ink c = on ? dark ? rgba(0.36f, 0.62f, 1, 1) : rgba(0.05f, 0.35f, 0.88f, 1) : fg(1);
    rings(v, x, y, side, side / 12.5f, renews && still ? fade(c, 0.4f) : c, from > 0 ? (float)fmod((t - from) / 0.7, 1) : 0);
}
void mix_bar_rings(view *v, box b)
{
    click_button(v, b, M_BAR_RINGS, 0, F(L"Mix: %ls%ls", MOODS_SAY[mix_mood], list_renews(&mix_list) ? L", picking songs" : L""));
    lstrcpynW(v->spots[v->nspots - 1].tip, F(L"Mix: %ls. Click to choose what comes next", MOODS_SAY[mix_mood]), N(v->spots[0].tip));
    rings_mark(v, b.x + b.w / 2, b.y + b.h / 2, 20);
}

/* The menu of those in the bar. */
static float menu_draw(pane *p)
{
    view *v = &p->v;
    float y = 8, w = v->w - 16;
    text(v, at(16, y, w - 16, 26), L"Mix", 14, SEMIBOLD, LEFT, fg(1));
    if (mix_list.q.on) text(v, at(16, y, w - 16, 26), L"Picking songs\u2026", 12, REGULAR, RIGHT, fg(0.6f));
    y += 28;
    for (int m = 0; m < MOODS; m++) {
        if (m == SHUFFLE) { fill(v, at(16, y + 4, w - 16, 1), fg(0.14f)); y += 9; }
        box b = at(8, y, w, 30);
        spot *s = spot_add(v, b, m + 1, 0, ROLE_RADIO, MOODS_SAY[m]);
        s->on = m == (int)mix_mood;
        if (is_hot(v, m + 1, 0)) round_box(v, b, 6, fg(is_down(v, m + 1, 0) ? 0.2f : 0.13f));
        text(v, at(16, y, w - 40, 30), MOODS_SAY[m], 14, REGULAR, LEFT, fg(1));
        if (s->on) icon(v, b.x + w - 14, y + 15, 0xE73E, 12, fg(1));
        y += 30;
    }
    if (mix_note[0]) y += 6 + para(v, 16, y + 6, w - 16, mix_note, 12, REGULAR, LEFT, 5, fg(0.6f));
    return y + 8;
}
static void menu_press(pane *p, int id, int arg) { (void)arg; pane_close(p, id); }
static void menu_key(pane *p, WPARAM k)
{
    int i = p->v.hot_id, step = k == VK_DOWN || (k == VK_TAB && GetKeyState(VK_SHIFT) >= 0) ? 1 : k == VK_UP || k == VK_TAB ? -1 : 0;
    if ((k == VK_RETURN || k == VK_SPACE) && i) { pane_close(p, i); return; }
    if (step) p->v.hot_id = p->v.focus_id = !i ? (step > 0 ? 1 : MOODS) : (i - 1 + step + MOODS) % MOODS + 1;
}
static void bar_menu(void)
{
    POINT to = { 0, 0 };
    float k = main_view()->dpi / 96;
    for (int i = 0; i < main_view()->nspots; i++) { const spot *s = &main_view()->spots[i]; if (s->id == M_BAR_RINGS) to = (POINT){ (LONG)((s->b.x + s->b.w / 2 - 115) * k), (LONG)((s->b.y + s->b.h + 8) * k) }; }
    ClientToScreen(win, &to);
    pane p = { .owner = win, .at = to, .name = L"Mix", .w = 230, .draw = menu_draw, .press = menu_press, .key = menu_key, .lives = true };
    int r = pane_run(&p);
    if (r) mix_choose((mood)(r - 1));
}

/* ---- words ---- */

static const wchar_t *time_said(double s) { int m = (int)(s / 60); return m < 60 ? F(L"%d min", m) : F(L"%d h %d min", m / 60, m % 60); }
static const wchar_t *count_said(int n) { return n < 1000 ? F(L"%d", n) : n < 1000000 ? F(L"%d,%03d", n / 1000, n % 1000) : F(L"%d,%03d,%03d", n / 1000000, n / 1000 % 1000, n % 1000); }
static const wchar_t *day_said(double t)
{
    double now = unix_s();
    int ago = day_at(now) - day_at(t);
    if (ago <= 0) return L"last today";
    if (ago == 1) return L"last yesterday";
    time_t a = (time_t)t, b = (time_t)now;
    struct tm d, n;
    localtime_s(&d, &a); localtime_s(&n, &b);
    return d.tm_year == n.tm_year ? F(L"last %ls %d", MONTHS[d.tm_mon], d.tm_mday) : F(L"last %ls %d, %d", MONTHS[d.tm_mon], d.tm_mday, d.tm_year + 1900);
}

/* ---- the cards ---- */

static ink paper(bool night) { return night ? hsv(0.72, 0.45, 0.2) : dark ? grey(1, 0.09f) : rgba(1, 0.995f, 0.98f, 0.92f); }
static ink purple(void) { return hsv(0.72, 0.5, 0.86); }
static void big(view *v, box b, const wchar_t *s, float size, int align, ink c) { float w = text_width(s, size, BOLD); text(v, b, s, w > b.w ? fmaxf(size / 2, size * b.w / w) : size, BOLD, align, c); }
/* Says what is on it to a screen reader, too. */
static box card(view *v, box b, const wchar_t *title, bool night, const wchar_t *says)
{
    round_box(v, b, 20, paper(night));
    spot_add(v, b, M_NOTHING, 1, ROLE_AREA, F(L"%ls: %ls", title, says));
    text(v, at(b.x + 14, b.y + 12, b.w - 28, 20), title, 14, BOLD, LEFT, night ? grey(1, 1) : fg(1));
    return at(b.x + 14, b.y + 40, b.w - 28, b.h - 54);
}
static void streak_card(view *v, box b)
{
    const insights *n = &mix_numbers;
    int days = 0, of = 0;
    for (int w = 0; w < WEEKS; w++) for (int d = 0; d < n->weeks[w].n; d++) { of++; days += n->weeks[w].played[d]; }
    box in = card(v, b, L"Streak", false, F(L"%d day%ls in a row, longest %d. Music on %d of the last %d days", n->streak, n->streak == 1 ? L"" : L"s", n->longest, days, of));
    const wchar_t *s = F(L"%d", n->streak);
    float w = text_width(s, 36, BOLD);
    text(v, at(in.x, in.y, w + 4, 44), s, 36, BOLD, LEFT, fg(1));
    text(v, at(in.x + w + 8, in.y + 12, in.w - w - 8, 24), n->streak == 1 ? L"day in a row" : L"days in a row", 14, REGULAR, LEFT, fg(0.6f));
    text(v, at(in.x, in.y + 46, in.w, 18), F(L"Longest: %d day%ls", n->longest, n->longest == 1 ? L"" : L"s"), 12, REGULAR, LEFT, fg(0.6f));
    float cell = fminf(13, (in.w - 11 * 4) / WEEKS), step = cell + 4, top = in.y + in.h - 7 * cell - 6 * 3;
    for (int w_ = 0; w_ < WEEKS; w_++) {
        float x = in.x + step * (float)w_;
        if (w_ && n->weeks[w_].month != n->weeks[w_ - 1].month) text(v, at(x, top - 16, 40, 13), MONTHS[n->weeks[w_].month], 10, REGULAR, LEFT, fg(0.6f));   /* over the first week that begins in a month */
        for (int d = 0; d < n->weeks[w_].n; d++) {
            box q = at(x, top + (cell + 3) * (float)d, cell, cell);
            round_box(v, q, 3.5f, n->weeks[w_].played[d] ? purple() : fg(0.1f));
            if (w_ == WEEKS - 1 && d == n->weeks[w_].n - 1) round_line(v, q, 3.5f, 1.2f, fg(1));   /* today */
        }
    }
}
/* "3 today, 12 more than the 30 days before" */
static const wchar_t *compared(const wchar_t *today, bool any, double more, const wchar_t *much) { return !any ? today : more == 0 ? F(L"%ls, as many as before", today) : F(L"%ls, %ls %ls than the 30 days before", today, much, more > 0 ? L"more" : L"less"); }
static void number_card(view *v, box b, const wchar_t *title, const wchar_t *number, const wchar_t *below)
{
    box in = card(v, b, title, false, F(L"%ls. %ls", number, below));
    big(v, at(in.x, in.y - 4, in.w, 38), number, 30, LEFT, fg(1));
    float h = para(NULL, 0, 0, in.w, below, 12, REGULAR, LEFT, 2, fg(1));
    para(v, in.x, b.y + b.h - 12 - h, in.w, below, 12, REGULAR, LEFT, 2, fg(0.6f));
}
static void arc(view *v, float x, float y, float r, float part, ink c)   /* the upper half of a ring, from the left */
{
    enum { PARTS = 48 };
    D2D1_POINT_2F p[PARTS + 1];
    for (int i = 0; i <= PARTS; i++) { float a = 3.14159265f * (1 + part * (float)i / PARTS); p[i] = (D2D1_POINT_2F){ x + r * cosf(a), y + r * sinf(a) }; }
    stroke(v, p, PARTS + 1, 12, c);
}
static void gauge_card(view *v, box b)
{
    const insights *n = &mix_numbers;
    int g = insights_gauge(n), missing = ENOUGH_ENDS - n->ended;
    const wchar_t *below = g < 0 ? F(L"%d more song%ls from Mix, and you see how well it picks", missing, missing == 1 ? L"" : L"s") : F(L"%d of %d songs from Mix heard to the end", n->heard, n->ended), *says = g < 0 ? L"?" : F(L"%d%%", g);
    box in = card(v, b, L"Good picks", true, F(L"%ls. %ls", g < 0 ? L"Not known yet" : says, below));
    float r = fminf((in.w - 28) / 2, 76), x = in.x + in.w / 2, h = para(NULL, 0, 0, in.w, below, 12, REGULAR, LEFT, 3, fg(1)), y = in.y + (in.h - h - 14 + r) / 2;
    arc(v, x, y, r, 1, grey(1, 0.18f));
    if (g > 0) arc(v, x, y, r, (float)g / 100, purple());
    text(v, at(in.x, y - 38, in.w, 42), says, 34, BOLD, CENTRE, grey(1, 1));
    para(v, in.x, y + 16, in.w, below, 12, REGULAR, LEFT, 3, grey(1, 0.6f));
}
static ink share_ink(int i, share_kind kind)
{
    static const unsigned OF[] = { 0x0072B2, 0xE69F00, 0x009E73, 0xCC79A7, 0x56B4E9 };   /* told apart with any kind of colour blindness (Okabe and Ito's), and on both grounds. The names and numbers say the same */
    unsigned c = OF[i % (int)N(OF)];
    return kind == SHARE_GENRE ? rgba((float)(c >> 16) / 255, (float)(c >> 8 & 255) / 255, (float)(c & 255) / 255, 1) : grey(kind == SHARE_OTHER ? 0.6f : dark ? 0.4f : 0.78f, 1);
}
static void genres_card(view *v, box b)
{
    const insights *n = &mix_numbers;
    wchar_t says[150] = L"";
    for (int i = 0; i < n->nshares; i++) { size_t k = wcslen(says); swprintf(says + k, N(says) - k, L"%ls%.60ls %d%%", i ? L", " : L"", W(n->shares[i].name), n->shares[i].percent); }
    box in = card(v, b, L"Genres", false, n->nshares ? says : L"none yet");
    if (!n->nshares) { para(v, in.x, in.y, in.w, L"Play a few songs to see your genres.", 12, REGULAR, LEFT, 3, fg(0.6f)); return; }
    float x = in.x, room = in.w - 2 * (float)(n->nshares - 1), y = in.y + 26;
    for (int i = 0; i < n->nshares; i++) {
        float w = fmaxf(2, room * (float)n->shares[i].percent / 100);
        ink c = share_ink(i, n->shares[i].kind);
        bool first = !i, last = i == n->nshares - 1;
        if (w > 14) { round_box(v, at(x, in.y, w, 14), 7, c); if (!first) fill(v, at(x, in.y, 7, 14), c); if (!last) fill(v, at(x + w - 7, in.y, 7, 14), c); } else fill(v, at(x, in.y, w, 14), c);
        x += w + 2;
    }
    for (int i = 0; i < n->nshares; i++, y += 24) {
        round_box(v, at(in.x, y + 4, 12, 12), 3, share_ink(i, n->shares[i].kind));
        text(v, at(in.x + 20, y, in.w - 66, 20), W(n->shares[i].name), 13, REGULAR, LEFT, fg(1));
        text(v, at(in.x + in.w - 46, y, 46, 20), F(L"%d%%", n->shares[i].percent), 13, REGULAR, RIGHT, fg(0.6f));
    }
}
static void artists_card(view *v, box b)
{
    static const float WIDE[] = { 104, 76, 92, 60 };
    const insights *n = &mix_numbers;
    wchar_t says[150] = L"";
    for (int i = 0; i < n->nartists; i++) { size_t k = wcslen(says); swprintf(says + k, N(says) - k, L"%ls%.60ls %ls", i ? L", " : L"", W(n->artists[i].name), time_said(n->artists[i].seconds)); }
    box in = card(v, b, L"Top artists", false, n->nartists ? says : L"none yet");
    for (int i = 0; i < TOP_ARTISTS; i++) {
        float y = in.y + 38 * (float)i, x = in.x + 40;
        if (i >= n->nartists) {
            for (int k = 0; k < 16; k++) { float a = 0.3927f * (float)k; stroke(v, (D2D1_POINT_2F[]){ { in.x + 15 + 14.4f * cosf(a), y + 15 + 14.4f * sinf(a) }, { in.x + 15 + 14.4f * cosf(a + 0.2f), y + 15 + 14.4f * sinf(a + 0.2f) } }, 2, 1.2f, fg(0.25f)); }
            round_box(v, at(x, y + 10, fminf(WIDE[i], in.w - 40), 9), 4.5f, fg(0.1f));
            continue;
        }
        const top_artist *a = &n->artists[i];
        bool none = true;
        picture *p = art && a->picture ? cover(a->picture, a->dated, false, &none) : NULL;
        if (p) draw_round(v, p, in.x + 15, y + 15, 15);
        else { circle(v, in.x + 15, y + 15, 15, fade(purple(), 0.45f)); wchar_t c[2] = { (wchar_t)towupper(W(a->name)[0]), 0 }; text(v, at(in.x, y, 30, 30), c, 14, SEMIBOLD, CENTRE, fg(1)); }
        text(v, at(x, y - 1, in.w - 40, 18), W(a->name), 13, REGULAR, LEFT, fg(1));
        text(v, at(x, y + 16, in.w - 40, 15), time_said(a->seconds), 12, REGULAR, LEFT, fg(0.6f));
    }
    if (n->nartists < TOP_ARTISTS) para(v, in.x, in.y + 38 * TOP_ARTISTS + 2, in.w, L"Play a few more songs to see your top artists.", 12, REGULAR, LEFT, 2, fg(0.6f));
}
static void cards(view *v, float x, float y, float w)
{
    const insights *n = &mix_numbers;
    float rest = w - 4 * GAP - 236, part = rest / (176 + 184 + 206 + 206), c[] = { 236, 176 * part, 184 * part, 206 * part, 206 * part };
    streak_card(v, at(x, y, c[0], CARDS)); x += c[0] + GAP;
    double more = n->seconds - n->seconds_before;
    int songs = n->songs - n->songs_before;
    number_card(v, at(x, y, c[1], (CARDS - GAP) / 2), L"Songs", count_said(n->songs), compared(n->songs_today ? F(L"%d today", n->songs_today) : L"None yet today", n->songs_before >= 0, songs, count_said(abs(songs))));
    number_card(v, at(x, y + (CARDS + GAP) / 2, c[1], (CARDS - GAP) / 2), L"Time", time_said(n->seconds), compared(F(L"%ls today", time_said(n->seconds_today)), n->songs_before >= 0, more, time_said(fabs(more)))); x += c[1] + GAP;
    gauge_card(v, at(x, y, c[2], CARDS)); x += c[2] + GAP;
    genres_card(v, at(x, y, c[3], CARDS)); x += c[3] + GAP;
    artists_card(v, at(x, y, c[4], CARDS));
}
static float link(view *v, float x, float y, int id, const wchar_t *name)   /* words that can be clicked; returns where they end */
{
    float w = text_width(name, 13, REGULAR);
    spot_add(v, at(x - 4, y, w + 8, 20), id, 0, ROLE_BUTTON, name);
    text(v, at(x, y, w + 2, 20), name, 13, REGULAR, LEFT, fg(is_hot(v, id, 0) ? 1 : 0.75f));
    fill(v, at(x, y + 18, w, 1), fg(is_hot(v, id, 0) ? 0.6f : 0.25f));
    return x + w;
}
/* One line when there are no numbers, or no room for the cards: the songs stay in view. Returns how tall it is. */
static float numbers(view *v, float x, float y, float w, bool room)
{
    mix_count();
    if (heard_log.paused) {
        const wchar_t *s = L"The listening log is paused, so there are no numbers.";
        text(v, at(x, y, w, 20), s, 13, REGULAR, LEFT, fg(0.6f));
        link(v, x + text_width(s, 13, REGULAR) + 10, y, M_RESUME, L"Resume");
        return 20;
    }
    if (!mix_counted) {
        if (listening_speaks(&heard_log)) return 20;   /* they are being counted */
        text(v, at(x, y, w, 20), L"No numbers yet: the listening log is empty. Play a song, and it counts. The log stays on this PC.", 13, REGULAR, LEFT, fg(0.6f));
        return 20;
    }
    bool open = setting(L"mixCards", 1);
    const insights *n = &mix_numbers;
    const wchar_t *s = open && room ? L"Last 30 days" : F(L"Last 30 days: %ls song%ls, %ls", count_said(n->songs), n->songs == 1 ? L"" : L"s", time_said(n->seconds));
    text(v, at(x, y, w, 20), s, 13, SEMIBOLD, LEFT, fg(0.6f));
    if (room) link(v, x + text_width(s, 13, SEMIBOLD) + 10, y, M_NUMBERS, open ? L"Hide Numbers" : L"Show Numbers");
    if (!open || !room) return 20;
    cards(v, x, y + 30, w);
    return 30 + CARDS;
}

/* ---- the page ---- */

static const song *top_song(void) { int at_ = list_at(&mix_list); const song *s = shown_song(); return s ? s : mix_list.n ? mix_list.rows[at_ < 0 ? 0 : at_].s : NULL; }

static void play_button(view *v, box b)
{
    bool on = playing && !paused;
    spot_add(v, b, M_PLAY, 0, ROLE_BUTTON, on ? L"Pause" : L"Play");
    round_box(v, b, 18, fg(is_hot(v, M_PLAY, 0) ? 0.85f : 1));
    ink back = dark ? grey(0, 1) : grey(1, 1);
    icon(v, b.x + 36, b.y + 18, on ? 0xE769 : 0xF5B0, 15, back);
    text(v, at(b.x + 54, b.y, 70, 36), on ? L"Pause" : L"Play", 16, SEMIBOLD, LEFT, back);
}
static float header(view *v, float y, const song *t)   /* the album of the song that plays, large */
{
    float x = SIDE, h = 132, q = y;
    if (art) {
        shadow(v, at(x, y, h, h), 0, 10, 5, 0.35f);
        cover_box(v, t->path, t->changed, at(x, y, h, h));
        spot_add(v, at(x, y, h, h), M_NOTHING, 0, ROLE_AREA, L"");
        x += h + 24;
    }
    float w = v->w - x - SIDE;
    const wchar_t *name = W(t->title);
    spot_add(v, at(x, q, fminf(text_width(name, 26, BOLD), w), 34), M_NOTHING, 0, ROLE_AREA, L"");   /* a click beside these leads to the library, one on them doesn't */
    text(v, at(x, q, w, 34), name, 26, BOLD, LEFT, fg(1));
    q += 36;
    if (t->artist[0]) {
        const wchar_t *who = W(t->artist);
        spot *s = spot_add(v, at(x, q, fminf(text_width(who, 20, REGULAR), w), 26), M_ARTIST, 0, ROLE_BUTTON, who);
        wcscpy(s->tip, L"Show only this artist in the library");
        text(v, at(x, q, w, 26), who, 20, REGULAR, LEFT, fg(is_hot(v, M_ARTIST, 0) ? 0.7f : 1));
        q += 28;
    }
    if (t->album[0]) { text(v, at(x, q, w, 20), W(t->album), 14, REGULAR, LEFT, fg(0.6f)); q += 20; }
    q = fmaxf(q + 10, y + h - 38);
    play_button(v, at(x, q, 130, 36));
    box b = at(x + 142, q, 36, 36);
    round_box(v, b, 18, fg(0.12f));
    click_button(v, b, M_ADD, 0, L"Add Music");
    wcscpy(v->spots[v->nspots - 1].tip, L"Play songs, or add folders to your library");
    icon(v, b.x + 18, b.y + 18, 0xE710, 15, fg(1));
    return h;
}
static void moods(view *v, float y)   /* the rings, of which a double-click makes a new list, and the moods beside them */
{
    float x = SIDE;
    spot *s = spot_add(v, at(x, y, 40, 40), M_RINGS, 0, ROLE_BUTTON, L"Refresh Mix");
    wcscpy(s->tip, L"Double-click for a new Mix. The song that plays goes on");
    if (is_hot(v, M_RINGS, 0)) round_box(v, at(x, y, 40, 40), 20, fg(is_down(v, M_RINGS, 0) ? 0.2f : 0.11f));
    rings_mark(v, x + 20, y + 20, 28);
    x += 48;
    for (int m = 0; m < MOODS; m++) {
        bool on = m == (int)mix_mood;
        float w = text_width(MOODS_SAY[m], 14, on ? SEMIBOLD : REGULAR) + 28;
        box b = at(x, y + 5, w, 30);
        s = spot_add(v, b, M_MOOD, m, ROLE_RADIO, MOODS_SAY[m]);
        s->on = on;
        wcscpy(s->tip, m == SHUFFLE ? L"Any song of your library, at random" : L"Songs that go together, not at random. The one that plays goes on");
        round_box(v, b, 15, fg(on ? 0.2f : is_hot(v, M_MOOD, m) ? 0.12f : 0.07f));
        text(v, b, MOODS_SAY[m], 14, on ? SEMIBOLD : REGULAR, CENTRE, fg(1));
        x += w + 8;
    }
    if (mix_list.q.on) text(v, at(x + 6, y + 5, 160, 30), L"Picking songs\u2026", 13, REGULAR, LEFT, fg(0.6f));
}
static const wchar_t *why_said(unsigned why)
{
    static const wchar_t *const SAID[] = { L"Same genre", L"Near tempo", L"Tempo fits the mood" };
    static wchar_t w[100];
    w[0] = 0;
    for (int i = 0; i < 3; i++) if (why >> i & 1) { if (w[0]) wcscat(w, L", "); wcscat(w, SAID[i]); }
    return w;
}
static void row(view *v, int i, box b)
{
    const mix_row *r = &mix_list.rows[i];
    const song *t = r->s;
    bool now = r->id == playing_id(), can = playable(t), hot = is_hot(v, M_ROW, r->id);
    wchar_t len[16];
    char q[40];
    double last = 0;
    if (t->seconds > 0) mmss(t->seconds, len); else len[0] = 0;
    spot *s = spot_add(v, b, M_ROW, r->id, ROLE_ROW, F(L"%ls%ls%ls%ls", W(t->title), t->artist[0] ? L", " : L"", W(t->artist), now ? paused ? L", paused" : L", playing" : L""));
    if (!now) wcscpy(s->tip, L"Play this song. The list goes on from here");
    if (hot || (v->ring && v->focus_id == M_ROW && v->focus_arg == r->id)) round_box(v, at(b.x - 10, b.y + 1, b.w + 20, b.h - 2), 8, fg(is_down(v, M_ROW, r->id) ? 0.12f : 0.06f));
    fill(v, at(b.x + 40, b.y + b.h - 1, b.w - 40, 1), fg(0.08f));
    float x = b.x, e = b.x + b.w, m = b.y + b.h / 2;
    if (now) icon(v, x + 13, m, paused ? 0xE769 : 0xE767, 15, fg(1)); else if (r->from == FROM_MIX) rings(v, x + 13, m, 14, 1.2f, fg(0.6f), 0);   /* Mix picked this song */
    x += 40;
    if (art) { cover_box(v, t->path, t->changed, at(x, m - 20, 40, 40)); x += 54; }
    e -= 48; text(v, at(e, b.y, 48, b.h), len, 14, REGULAR, RIGHT, fg(0.6f));
    e -= 106; eta_sound_quality(t->f, q, sizeof q);
    text(v, at(e, b.y, 98, b.h), t->f.kind[0] && !can ? L"can't play" : W(q), 14, REGULAR, LEFT, fg(can ? 0.6f : 0.4f));
    if (listening_speaks(&heard_log)) {
        int n = listening_played(&heard_log, t, &last);
        e -= 164; text(v, at(e, b.y, 154, b.h), n ? F(L"%d play%ls, %ls", n, n == 1 ? L"" : L"s", day_said(last)) : L"No plays yet", 13, REGULAR, LEFT, fg(n ? 0.6f : 0.35f));
    }
    float w = fminf(190, (e - x) * 0.4f);
    e -= w + 14; text(v, at(e, b.y, w, b.h), W(t->album), 14, REGULAR, LEFT, fg(0.6f));
    const wchar_t *why = why_said(r->why), *more = F(L"%ls%ls%ls", W(t->artist), t->artist[0] && why[0] ? L" \u00b7 " : L"", why);
    if (more[0]) {
        text(v, at(x, m - 20, e - x - 14, 20), W(t->title), 14, now ? SEMIBOLD : REGULAR, LEFT, fg(can ? 1 : 0.5f));
        text(v, at(x, m, e - x - 14, 18), more, 13, REGULAR, LEFT, fg(0.6f));
    } else text(v, at(x, b.y, e - x - 14, b.h), W(t->title), 14, now ? SEMIBOLD : REGULAR, LEFT, fg(can ? 1 : 0.5f));
}

static void nothing(view *v, box b)   /* no songs */
{
    bool empty = !lib || !lib->nfolders;
    float y = b.y + (b.h - 98) / 2 - 90;
    if (!empty && (mix_list.q.on || lib_doing)) { text(v, at(0, y + 60, v->w, 30), lib_doing ? lib_doing : L"Picking songs\u2026", 16, REGULAR, CENTRE, fg(0.6f)); return; }
    icon(v, v->w / 2, y + 24, 0xEC4F, 44, fg(0.5f));
    text(v, at(0, y + 62, v->w, 34), empty ? L"Add your music" : L"No songs to choose from", 22, BOLD, CENTRE, fg(1));
    const wchar_t *more = empty ? L"Mix picks songs from your library that go together. It is still empty: add your music folder, or drop it here.\nETA Player plays FLAC, Apple Lossless, WAV, AIFF, MP3, AAC and WMA. DSF and DFF are in beta."
                                : mix_note[0] ? mix_note : L"Mix found no songs in your library.";
    float h = para(v, v->w / 2 - 300, y + 100, 600, more, 14, REGULAR, CENTRE, 5, fg(0.6f));
    box a = at(v->w / 2 - 75, y + 118 + h, 150, 34);
    spot_add(v, a, M_ADD, 0, ROLE_BUTTON, L"Add Music\u2026");
    round_box(v, a, 17, fg(is_hot(v, M_ADD, 0) ? 0.2f : 0.12f));
    text(v, a, L"Add Music\u2026", 14, SEMIBOLD, CENTRE, fg(1));
}

void mix_page(view *v, box b, float below)
{
    const mixlist *l = &mix_list;
    const song *top = top_song();
    if (!top) { nothing(v, b); return; }
    int first = list_at(l) < 0 ? 0 : list_at(l);   /* the song that plays, on its way or last, then what comes */
    clip_push(v, b);
    scroll = fminf(fmaxf(scroll, 0), fmaxf(tall - b.h, 0));
    float y = b.y - scroll + 16;
    spot_add(v, at(0, b.y - scroll, v->w, rows_at), M_TOP, 0, ROLE_AREA, L"");
    y += header(v, y, top) + 14;
    moods(v, y);
    y += 40 + 12;
    const wchar_t *says = now_s() < told_until ? told : mix_note;
    if (says[0]) y += para(v, SIDE, y, v->w - 2 * SIDE, says, 13, REGULAR, LEFT, 3, fg(0.6f)) + 12;
    y += numbers(v, SIDE, y, v->w - 2 * SIDE - 8, b.h >= TALL) + 14;
    rows_at = y - (b.y - scroll);
    tall = rows_at + ROW * (float)(l->n - first) + 24 + below;
    int from = first + (int)fmaxf((b.y - y) / ROW, 0);
    for (int i = from; i < l->n && y + ROW * (float)(i - first) < b.y + b.h; i++) row(v, i, at(SIDE, y + ROW * (float)(i - first), v->w - 2 * SIDE, ROW));
    scroll_bar(v, at(v->w - 14, b.y, 14, b.h - below), &scroll, tall - below, M_SCROLL);
    clip_pop(v);
}

/* ---- what clicks and keys do ---- */

void mix_press(int id, int arg, bool again)
{
    switch (id) {
    case M_ROW: if (!again) { play_row(list_row(&mix_list, arg)); scroll = 0; } break;   /* the page begins with it now: the second click of a double-click is on another song */
    case M_TOP: to_covers(); break;
    case M_PLAY: play_pause(); break;
    case M_ADD: add_menu(); break;
    case M_ARTIST: { const song *t = top_song(); if (t) show_artist(t->artist); break; }
    case M_RINGS: if (again || main_view()->ring) mix_refresh(); break;   /* from the keyboard one press is enough */
    case M_MOOD: mix_choose((mood)arg); break;
    case M_NUMBERS: set_setting(L"mixCards", !setting(L"mixCards", 1)); break;
    case M_RESUME: log_pause(false); break;
    case M_BAR_RINGS: bar_menu(); break;
    }
    redraw();
}
bool mix_twice(int id) { return id == M_RINGS; }   /* for a screen reader, too, one press is enough */
void mix_drag(int id, box b, float y) { if (id == M_SCROLL) scroll_drag(b, &scroll, tall - 98, y); }
bool mix_slides(int id) { return id == M_SCROLL; }
void mix_wheel(float notches) { scroll -= notches * 90; redraw(); }
bool mix_key(WPARAM k, float see)   /* up and down through the songs; Enter plays one (tab_key) */
{
    view *v = main_view();
    int first = list_at(&mix_list) < 0 ? 0 : list_at(&mix_list), last = mix_list.n - 1, at_ = v->ring && v->focus_id == M_ROW ? list_row(&mix_list, v->focus_arg) : -1, page = (int)(see / ROW) - 1;
    if (last < first) return false;
    switch (k) {
    case VK_DOWN: at_ = at_ < 0 ? first : at_ + 1; break;
    case VK_UP: at_ = at_ < 0 ? first : at_ - 1; break;
    case VK_NEXT: at_ = at_ < 0 ? first : at_ + page; break;
    case VK_PRIOR: at_ -= page; break;
    case VK_HOME: at_ = first; scroll = 0; break;
    case VK_END: at_ = last; break;
    default: return false;
    }
    at_ = at_ < first ? first : at_ > last ? last : at_;
    v->focus_id = M_ROW; v->focus_arg = mix_list.rows[at_].id; v->ring = true;
    float y = rows_at + ROW * (float)(at_ - first);
    if (at_ != first && y < scroll) scroll = y; else if (y + ROW > scroll + see) scroll = y + ROW - see;
    redraw();
    return true;
}
