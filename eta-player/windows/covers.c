/* The library: a row of covers to flick through, the slab of glass that is all of it, an album by itself, and the search bubble (the Mac's eta-library).
 * SPDX-License-Identifier: MIT */
#include "app.h"
#include <commctrl.h>

enum { C_ORDER = ID_COVERS, C_COVER, C_FLOW, C_ARTIST, C_STRIP, C_CLEAR, C_SONG, C_PLAY, C_BACK, C_KEEP, C_SCROLL, C_ADD, C_QUERY, C_EDITIONS,
       B_NOTHING, B_BOX, B_CLEAR, B_HINT, B_HIT, B_PLUS, B_SCROLL, B_WHEEL, B_PLAIN, B_KEEP, B_ALL, C_NAME, C_BESIDE, C_PICTURES, C_ODD, C_ODD_CLOSE };

news *lib;
const wchar_t *lib_doing;
char query[400];
HWND edit;
bool finding;

static album **row;      /* what the search finds, in order; album structs are lib's */
static int nrow, *shown, nshown;   /* shown: of the row the chosen stretch, or all of it */
static int lo = -1, hi;            /* the stretch: its first and its last; -1: none. After news others can stand between them */
static strip slab;
static double where, from, since = -9, target;   /* 2.5: between the third and the fourth cover */
static double drag_from, roll = -1;              /* roll: where the bubble is held on the slab */
static char middle_id[2300], open_id[2300], ask_id[2300], clicked[2300];   /* clicked: the cover of the last click, for a second one */
static int song_pick = -1;
static struct { const album *of; wchar_t says[120], closed[30]; char folder[1100]; } odd;   /* the open album's track numbers look wrong: worked out once, and again after news. says L"": nothing */
static bool bring;       /* once the album is drawn: scroll to the song that plays */
static int plays_a = -1, plays_s;         /* the album and song that play, for plays_path */
static char *plays_path, *plays_title;
static double plays_long;
static float songs_at, page_at, page_tall, songs_tall;
static box strip_box, flow_box, songs_box, page_box;
static int gripped;      /* 1 the bubble, 2 beside it */
static double mark = -1;
static float side_now = 300;
static float field_x = 1e9f;    /* where the search's results over the covers begin; far off: none are open */
/* The orders whose sections have their names along the bar. */
static bool named(void) { return sort_by == BY_GENRE || sort_by == BY_BOTH || sort_by == BY_FORMAT || sort_by == BY_ARTIST || sort_by == BY_DATE; }
static bool titled(void) { return named() || sort_by == BY_TEMPO || sort_by == BY_KEY; }   /* what the album is sorted by stands large above the covers: by tempo and by key the album's own */
enum { CELLS = 200 };   /* no bar has room for more names */
static struct { int section; float w[2]; } names[CELLS + 1];   /* the sections that may show theirs, how wide each is, and in bold; 0: not measured yet. The last place is for the one you are in */
static int nnames;
static int *spelt;       /* by genre: for each section an album that writes its name as most do */
static void spelt_pick(void)
{
    free(spelt);
    spelt = (sort_by == BY_GENRE || sort_by == BY_BOTH) && slab.nshelves ? calloc((size_t)slab.nshelves, sizeof *spelt) : NULL;
    for (int i = 0; spelt && i < slab.nshelves; i++) {
        struct { int first, many; } w[32];   /* more spellings of one name than that don't count */
        int n = 0, best = 0;
        for (int k = slab.from[i]; k < slab.from[i + 1]; k++) {
            int j = 0;
            while (j < n && strcmp(row[w[j].first]->genre, row[k]->genre)) j++;
            if (j < n) w[j].many++; else if (n < (int)N(w)) { w[n].first = k; w[n++].many = 1; }
        }
        for (int j = 1; j < n; j++) if (w[j].many > w[best].many) best = j;
        spelt[i] = w[best].first;
    }
}
static void names_pick(void)
{
    nnames = 0;
    names[CELLS].section = -1;
    if (!named()) return;
    for (int i = 0, was = -1; i < slab.nshelves; i++) {   /* with very many the longest that begins in each part of the bar */
        int cell = slab.nshelves <= CELLS ? i : (int)((double)slab.from[i] / nrow * CELLS);
        if (cell != was) nnames++;
        else if (slab.from[i + 1] - slab.from[i] <= slab.from[names[nnames - 1].section + 1] - slab.from[names[nnames - 1].section]) continue;
        names[nnames - 1].section = i; names[nnames - 1].w[0] = names[nnames - 1].w[1] = 0;
        was = cell;
    }
}

static int find(const char *id) { return lib && id[0] ? shelf_find(lib->s, id) : -1; }
static int middle(void) { int i = (int)floor(where + 0.5); return i < 0 ? 0 : i >= nshown ? nshown - 1 : i; }
static const album *here(void) { return nshown ? row[shown[middle()]] : NULL; }
static const album *opened(void) { int i = find(open_id); return i < 0 ? NULL : &lib->s->a[i]; }
static void remember(void) { const album *a = here(); if (a) snprintf(middle_id, sizeof middle_id, "%s", a->id); }

/* The album of the song that plays, found by its file, so that albums made of several folders work too. Looked up again only for another song or library. */
static const album *playing_album(void)
{
    const song *t = shown_song();
    if (!lib || !t) return NULL;
    const char *p = t->path;
    if (!plays_path || strcmp(plays_path, p) || strcmp(plays_title, t->title) || plays_long != t->seconds) {   /* the title and the length: its tags may be read later */
        free(plays_path); plays_path = _strdup(p); free(plays_title); plays_title = _strdup(t->title); plays_long = t->seconds;
        plays_a = shelf_song(lib->s, t, &plays_s);
    }
    return plays_a < 0 ? NULL : &lib->s->a[plays_a];
}
bool covers_has_playing(void) { return playing_album() != NULL; }

static void go(double to, bool glides)
{
    to = to < 0 ? 0 : to > nshown - 1 ? nshown - 1 : to;
    if (nshown < 1) to = 0;
    from = where; target = to; since = now_s();
    if (!glides || still) { where = from = target; since = -9; }
    song_pick = -1; songs_at = 0;
    int i = (int)floor(to + 0.5);
    if (i >= 0 && i < nshown) snprintf(middle_id, sizeof middle_id, "%s", row[shown[i]]->id);
    redraw();
}
static void glide_row(void)
{
    double t = (now_s() - since) / 0.45;
    if (t >= 1) { where = target; return; }
    where = from + (target - from) * (1 - pow(1 - t, 3));
    go_on();
}

static void place(void)
{
    where = target = 0; since = -9;
    for (int i = 0; i < nshown; i++) if (!strcmp(row[shown[i]]->id, middle_id)) where = target = i;   /* not found in this search: the first, and back to it afterwards */
}
static void narrow(void)
{
    free(shown);
    shown = calloc((size_t)nrow + 1, sizeof *shown);
    nshown = 0;
    for (int i = 0; shown && i < nrow; i++) if (lo < 0 || (i >= lo && i <= hi)) shown[nshown++] = i;
    place();
}
void covers_sort(void)
{
    search s = search_parse(query);
    free(row);
    row = NULL;
    nrow = lib ? search_row(&s, lib->s, sort_by, &row) : 0;
    strip_free(&slab);
    memset(&slab, 0, sizeof slab);
    if (nrow) slab = strip_make(row, nrow, sort_by);
    names_pick();
    spelt_pick();
    lo = -1;
    narrow();
    song_pick = -1;
    redraw();
}
static void hints_make(void);
void covers_news(news *n)   /* every few seconds while music is read or listened to. The chosen stretch and the picked song stay, and a row in the hand or on its way goes on */
{
    news *old = lib;
    const album *a = opened() ? opened() : here();
    const char *pick = a && song_pick >= 0 && song_pick < a->n ? a->songs[song_pick]->path : NULL;
    album **was = row;
    int *some = lo >= 0 ? shown : NULL, nsome = nshown, i = (int)floor(target + 0.5);
    double w = where, f = from, t = target, s = since;
    bool there = i < nshown && !strcmp(row[shown[i]]->id, middle_id);
    row = NULL;
    if (some) shown = NULL;
    lib = n;
    odd.of = NULL;
    free(plays_path); plays_path = NULL;
    if (!old) {   /* the player opens: at the album of the last song */
        int k;
        const song *last = last_song;
        const int at_ = last ? shelf_song(lib->s, last, &k) : -1;
        if (at_ >= 0) snprintf(middle_id, sizeof middle_id, "%s", lib->s->a[at_].id);
    }
    int m = find(middle_id), o = find(open_id);   /* where you are stays, even if that album has just become part of another */
    if (m >= 0) snprintf(middle_id, sizeof middle_id, "%s", lib->s->a[m].id);
    if (o >= 0) snprintf(open_id, sizeof open_id, "%s", lib->s->a[o].id); else open_id[0] = 0;
    covers_sort();
    int *same = some ? row_same(was, some, nsome, lib->s, row, nrow, &nsome) : NULL;
    if (same && nsome) { free(shown); shown = same; nshown = nsome; lo = same[0]; hi = same[nsome - 1]; place(); } else free(same);
    if (there && nshown && !strcmp(row[shown[(int)target]]->id, middle_id)) {
        double by = target - i, last = nshown - 1;
        where = fmin(fmax(w + by, 0), last); from = fmin(fmax(f + by, 0), last); target = fmin(fmax(t + by, 0), last); since = s; drag_from += by;
    }
    a = opened() ? opened() : here();
    for (int k = 0; pick && a && k < a->n; k++) if (!strcmp(a->songs[k]->path, pick)) song_pick = k;
    free(some); free(was);
    news_free(old);   /* the old row and its songs were in it */
    if ((m = find(ask_id)) >= 0) covers_open(lib->s->a[m].id);
    hints_make();
}
void covers_doing(wchar_t *t) { static wchar_t *was; free(was); was = t; lib_doing = t && t[0] ? t : NULL; }
void covers_open(const char *id)
{
    int i = id ? find(id) : -1;
    ask_id[0] = 0;
    if (!id) open_id[0] = 0;
    else if (i < 0) snprintf(ask_id, sizeof ask_id, "%s", id);   /* just added: once it is read */
    else { snprintf(open_id, sizeof open_id, "%s", lib->s->a[i].id); strcpy(middle_id, open_id); place(); }
    page_at = 0; song_pick = -1; bring = false;
    redraw();
}
bool covers_album(void) { return opened() != NULL; }
bool covers_artist(const char *name)
{
    char q[400];
    if (!lib || strchr(name, '"')) return false;
    snprintf(q, sizeof q, "artist:\"=%s\"", name);
    search s = search_parse(q);
    album **r = NULL;
    int n = search_row(&s, lib->s, sort_by, &r);
    free(r);
    if (!n) return false;
    snprintf(query, sizeof query, "%s", q);
    open_id[0] = ask_id[0] = 0;
    covers_sort();
    hints_make();
    return true;
}

/* The colour of the cover you stopped at, so that nothing flashes while you scroll. */
static look ground = { -1, 0.5, false };
static ink floor_of(look l)
{
    double h = l.known ? l.hue : -1;
    return hsv(h < 0 ? 0 : h, h < 0 ? 0 : dark ? 0.75 : 0.34, dark ? h < 0 ? 0.16 : 0.26 : 0.92);
}
ink covers_floor(void)
{
    static glide g;
    static char id[2300];
    static double at_since;
    const album *a = opened() ? opened() : here();
    if (a && strcmp(a->id, id)) { snprintf(id, sizeof id, "%s", a->id); at_since = now_s(); }
    if (a && (now_s() - at_since >= 0.3 || !g.set)) ground = a->l; else if (a) go_on();
    return glide_to(&g, floor_of(ground), 0, 0.8);
}

/* A colour as Windows would name it: clear steps round the wheel, not a rainbow. */
static ink glass(look l)
{
    static const struct { double at; float d[3], b[3]; } K[] = { { 0, { 1, .27f, .23f }, { 1, .23f, .19f } }, { 30, { 1, .62f, .04f }, { 1, .58f, 0 } }, { 55, { 1, .84f, .04f }, { 1, .8f, 0 } }, { 120, { .19f, .82f, .35f }, { .2f, .78f, .35f } },
        { 160, { .39f, .9f, .89f }, { 0, .78f, .75f } }, { 180, { .25f, .78f, .88f }, { .19f, .69f, .78f } }, { 195, { .39f, .82f, 1 }, { .2f, .68f, .9f } }, { 215, { .04f, .52f, 1 }, { 0, .48f, 1 } },
        { 245, { .37f, .36f, .9f }, { .35f, .34f, .84f } }, { 275, { .75f, .35f, .95f }, { .69f, .32f, .87f } }, { 325, { 1, .22f, .37f }, { 1, .18f, .33f } }, { 360, { 1, .27f, .23f }, { 1, .23f, .19f } } };
    if (!l.known || l.hue < 0) return grey((float)(0.08 + 0.92 * (l.known ? l.light : 0.5)), 1);
    size_t i = 1;
    while (i + 1 < N(K) && K[i].at < l.hue * 360) i++;
    float t = (float)((l.hue * 360 - K[i - 1].at) / (K[i].at - K[i - 1].at));
    const float *a = dark ? K[i - 1].d : K[i - 1].b, *b = dark ? K[i].d : K[i].b;
    return rgba(a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, 1);
}
static ink tinted(const float *c) { return rgba(c[0], c[1], c[2], 1); }
static void drop(view *v, ink c, float x, float y, float r)
{
    circle(v, x, y + 1, r + 1, fade(c, 0.35f));
    circle(v, x, y, r, c);
    round_down(v, at(x - r, y - r, 2 * r, 2 * r), r, grey(1, 0.3f), grey(1, 0.05f));
    ring(v, x, y, r, 1, grey(1, 0.6f));
}

/* ---- the orders ---- */

static const wchar_t *const ORDERS[] = { L"Color", L"Tempo", L"Genre", L"Format", L"Artist", L"Decade" };
static const order FIELDS_[] = { BY_COLOUR, BY_TEMPO, BY_GENRE, BY_FORMAT, BY_ARTIST, BY_DATE };
enum { TEMPO_ = 1, GENRE_, FORMAT_, LAST_ = 5 };   /* places on the switch */
static int field_of(order o) { for (int i = 0; i <= LAST_; i++) if (FIELDS_[i] == o) return i; return o == BY_KEY ? TEMPO_ : GENRE_; }
static float orders_x, W_ = 60, order_held = -1;   /* W_: how wide each is */
order half = BY_TEMPO;
bool editions = true;
static void editions_button(view *v, float x, float y)   /* one round button beside the orders, as high: lit when all editions of an album are one */
{
    spot *s = spot_add(v, at(x, y, 34, 34), C_EDITIONS, 0, ROLE_CHECK, L"Editions as one album");
    s->on = editions;
    wcscpy(s->tip, editions ? L"All editions of an album are one. Click to show each by itself" : L"Each edition is an album by itself. Click to show them as one");
    round_box(v, s->b, 17, fg(0.09f));
    if (editions) round_box(v, at(x + 3, y + 3, 28, 28), 14, dark ? grey(1, 0.24f) : grey(1, 1)); else if (is_hot(v, C_EDITIONS, 0)) round_box(v, at(x + 3, y + 3, 28, 28), 14, fg(0.06f));
    icon(v, x + 17, y + 17, 0xE81E, 15, fg(editions ? 1 : 0.6f));   /* layers */
}
static bool away(void) { return !browsing || opened(); }   /* the covers don't show: a click on an order leads to them, and Tempo doesn't change to key */
void covers_order(view *v, float x, float y, float right)
{
    static glide_x gx, gw;
    right -= ORDERS_WIDE - (N(ORDERS) * 60 + 6);   /* the button's */
    W_ = fminf(60, (right - x - 6) / N(ORDERS));
    orders_x = x + 3;
    if (sort_by == BY_TEMPO || sort_by == BY_KEY) half = sort_by;
    round_box(v, at(x, y, N(ORDERS) * W_ + 6, 34), 17, fg(0.09f));
    bool both = sort_by == BY_BOTH && order_held < 0;
    float w = glide_place(&gw, both ? 2 * W_ : W_, 0.3), kx = glide_place(&gx, (float)field_of(sort_by) * W_, 0.3);
    if (order_held >= 0) { kx = fminf(fmaxf(order_held - orders_x - W_ / 2, 0), LAST_ * W_); gx.at = gx.from = gx.to = kx; }
    round_box(v, at(orders_x + kx, y + 3, w, 28), 14, dark ? grey(1, 0.24f) : grey(1, 1));
    float size = 14;
    for (int i = 0; i <= LAST_; i++) while (size > 11 && text_width(ORDERS[i], size, SEMIBOLD) > W_ - 3) size -= 0.5f;   /* a narrow window */
    for (int i = 0; i <= LAST_; i++) {
        bool on = i == field_of(sort_by) || (sort_by == BY_BOTH && i == FORMAT_);
        const wchar_t *name = i == TEMPO_ && half == BY_KEY ? L"Key" : ORDERS[i];
        spot *s = spot_add(v, at(orders_x + (float)i * W_, y + 3, W_, 28), C_ORDER, i, ROLE_RADIO, F(L"Sort by %ls", name));
        s->on = on;
        if (i == GENRE_ || i == FORMAT_) wcscpy(s->tip, L"Double-click to sort by genre and format");
        else if (i == TEMPO_ && on && !away()) wcscpy(s->tip, half == BY_KEY ? L"Click for tempo" : L"Click for key");
        text(v, s->b, name, size, on ? SEMIBOLD : REGULAR, CENTRE, fg(1));
    }
    editions_button(v, x + N(ORDERS) * W_ + 6 + 8, y);
}
static void set_order(int o)
{
    if (o == BY_TEMPO) o = half;
    sort_by = (order)o; set_setting(L"order", o); set_setting(L"half", half);
    remember(); covers_sort();
    if (away()) to_covers();
}

/* ---- the row of covers ---- */

static void plain_cover(view *v, const album *a, box b, float squeeze)   /* one without a picture: its name */
{
    fill(v, b, grey(0.24f, 1));
    if (b.w < 80 || squeeze < 0.9f) { icon(v, b.x + b.w / 2, b.y + b.h / 2, 0xEC4F, fminf(b.w, b.h) * 0.36f, grey(1, 0.7f)); return; }
    float h = para(NULL, 0, 0, b.w * 0.84f, W(a->title), b.h * 0.08f, SEMIBOLD, CENTRE, 3, fg(1));
    para(v, b.x + b.w * 0.08f, b.y + (b.h - h - b.h * 0.08f) / 2, b.w * 0.84f, W(a->title), b.h * 0.08f, SEMIBOLD, CENTRE, 3, grey(1, 1));
    para(v, b.x + b.w * 0.08f, b.y + (b.h + h) / 2 - b.h * 0.02f, b.w * 0.84f, W(a->artist), b.h * 0.055f, REGULAR, CENTRE, 2, grey(1, 0.7f));
}

/* The glow of the album that plays, soft: its cover's other colour. Chosen once for as long as the album plays with this cover, and comes up gently if its cover has yet to be read. */
static ink shine(const album *a)
{
    static char id[2300];
    static double changed, main, since;
    static float second[3];
    static bool two, is, anew;   /* anew: the same album with another cover. The library's hue may still be the old one's */
    static uint64_t of;
    static glide g;
    uint64_t now = 0;
    if (strcmp(id, a->id) || changed != a->dated) { anew = !strcmp(id, a->id); snprintf(id, sizeof id, "%s", a->id); changed = a->dated; is = g.set = false; since = 0; }
    if (is && cover_is(a->face, a->dated, &now) && now != of) { is = false; anew = true; }
    if (!is) {
        main = a->l.known && !anew ? a->l.hue : 2;
        is = cover_second(a->face, a->dated, &main, second, &two);
        if (!is) { since = now_s(); return grey(0, 0); }
        cover_is(a->face, a->dated, &of);
    }
    ink f = floor_of(ground);
    float c[3], back[3] = { f.r, f.g, f.b }, there = still ? 1 : (float)fmin((now_s() - since) / 0.25, 1);
    if (there < 1) go_on();
    eta_glow_colour(main, two ? second : NULL, back, dark, c);
    return fade(glide_to(&g, rgba(c[0], c[1], c[2], 1), 0, 0.8), 0.6f * there);   /* on its way together with the background */
}

/* A square of `size` in the middle of x, y, turned; half 0.5: the square itself, more or less: one around it or in it, turned with it. */
static lean leaning(float x, float y, float size, float tilt, float half) { return leaning_box(x, y, size, tilt, half, half); }

/* While the row moves fast, faster than its pictures come: the small ones of the next picture are asked for in time. */
static bool rushing;
static double ahead;   /* how many covers the row moves from one picture to the next */
static void watch_pace(void)
{
    static double was, at_, until;
    double t = now_s(), by = where - was;
    if (by != 0 && t - at_ < 0.3 && fabs(by) > 15 * (t - at_)) { ahead = by; until = t + 0.15; }
    was = where; at_ = t;
    rushing = t < until;
}
static void ask_ahead(void)
{
    int m = (int)floor(where + ahead + 0.5);
    for (int d = 10; d >= 0; d--) for (int i = m - d; i <= m + d; i += d ? 2 * d : 1) if (i >= 0 && i < nshown) cover_in_row(row[shown[i]]->face, row[shown[i]]->dated, false, NULL);
    go_on();
}

/* The five in the middle are sharp once the row stands still for a moment; the others stay small pictures, which are softer as they are stretched, as on the Mac. */
static double sharp_since(void)   /* 0: they aren't */
{
    static double was = -1, rested;
    double t = now_s();
    bool on = fabs(where - floor(where + 0.5)) < 0.01;
    if (where != was || !on) rested = t;
    was = where;
    if (on && t - rested < 0.1) go_on();
    return on && t - rested >= 0.1 ? rested + 0.1 : 0;
}

/* One cover, `d` places from the middle, leaning away, and its reflection. */
static void cover_at(view *v, const album *a, int k, double d, float side, float mx, float my, ink floor_, double sharp)
{
    float c = (float)fmin(fmax(d, -1), 1), size = side * (1 - 0.16f * fabsf(c)), x = mx + side * (c * 0.68f + ((float)d - c) * 0.24f);
    float tilt = still ? 0 : c * 62 * 3.14159265f / 180, refl = size * 0.22f;
    double came = 0;
    picture *p = cover_in_row(a->face, a->dated, false, NULL), *big = sharp > 0 && fabs(d) < 2.5 ? cover_in_row(a->face, a->dated, true, &came) : NULL;
    float clear = !big ? 0 : still || !p ? 1 : (float)fmin((now_s() - fmax(sharp, came)) / 0.15, 1);
    if (big && clear < 1) go_on();
    if (!p) p = big;
    bool plays = a == playing_album();
    lean l = leaning(x, my, size, tilt, 0.5f);
    float left = l.left, right = l.right;
    bool turned = !still && fabsf(c) >= 1;
    if (!plays) lean_glow(v, leaning(x, my + 0.02f * size, size, tilt, 0.5f + GLOW_ROOM), turned, grey(0, dark ? 0.6f : 0.45f));   /* its shadow, on the covers behind and the background; the one that plays glows instead */
    /* The floor hides the covers behind; the reflection on it fades out. */
    lean_floor(v, l, 0, 2 + refl, floor_, floor_);
    if (p) draw_lean(v, p, l, 2, refl, 0.28f);
    lean_floor(v, l, 2, refl, fade(floor_, 0.2f), floor_);
    if (plays) lean_glow(v, leaning(x, my, size, tilt, 0.5f + GLOW_ROOM), turned, shine(a));
    if (p) { if (clear < 1) draw_lean(v, p, l, 0, 0, 1); if (big) draw_lean(v, big, l, 0, 0, clear); }
    else if (fabsf(tilt) < 0.01f) plain_cover(v, a, at(left, my - size / 2, right - left, size), 1);
    else lean_fill(v, l, grey(0.24f, 1));
    if (!plays && fabsf(c) > 0.01f) lean_fill(v, l, grey(0, 0.35f * fabsf(c)));   /* the light is on the middle one, and on the one that plays */
    if (!p && fabsf(tilt) >= 0.01f) icon(v, (left + right) / 2, my, 0xEC4F, size * 0.2f, grey(1, 0.5f));
    spot *q = spot_add(v, at(left, my - size / 2, right - left, size), C_COVER, k, ROLE_AREA, F(L"%ls, %ls", W(a->title), W(a->artist)));
    if (fabs(d) < 0.5) { q->role = ROLE_BUTTON; swprintf(q->name, N(q->name), L"%.70ls, %.50ls, %d of %d%ls", W(a->title), W(a->artist), k + 1, nshown, !plays ? L"" : paused ? L", paused" : L", playing"); }
}

/* Genre, tempo, the cover's colour and year. */
static const wchar_t *facts(const album *a, wchar_t *out, size_t cap)
{
    wchar_t t[120];
    out[0] = 0;
#define ADD(...) do { swprintf(t, N(t), __VA_ARGS__); if (t[0]) swprintf(out + wcslen(out), cap - wcslen(out), L"%ls%ls", out[0] ? L" \u00b7 " : L"", t); } while (0)
    if (a->genre[0] || sort_by == BY_GENRE || sort_by == BY_BOTH) ADD(L"%ls", a->genre[0] ? W(a->genre) : L"No genre");
    if (a->bpm > 0) ADD(L"%ls%d BPM", a->heard ? L"\u2248 " : L"", (int)(a->bpm + 0.5)); else ADD(L"No tempo");
    if (a->l.known) ADD(L"%ls", W(look_name(a->l)));
    if (sort_by == BY_DATE && a->year) { char d[24]; eta_date_name(a->year, a->day, d); ADD(L"%ls", W(d)); }
    else if (sort_by == BY_DATE) ADD(L"No date");
    else if (a->year) ADD(L"%d", a->year);
#undef ADD
    return out;
}
static void facts_line(view *v, const album *a, box b, float size, int weight, int align)
{
    /* By tempo and by key its key, then its sample rate and its cover, each with its colour. */
    struct { bool drop; ink c; wchar_t t[300]; } p[3];
    int n = 0;
    char k[4];
    bool rated = sort_by == BY_FORMAT || sort_by == BY_BOTH;
    const float *rate = eta_sound_tint(a->section);
    if ((sort_by == BY_TEMPO || sort_by == BY_KEY) && a->key >= 0) { p[n].drop = true; p[n].c = tinted(eta_key_tint(a->key)); swprintf(p[n++].t, 300, L"\u2248 %ls \u00b7", W(eta_key_name(a->key, k))); }
    if (rate || rated) {   /* by format all of it */
        p[n].drop = rate; if (rate) p[n].c = tinted(rate);
        bool kind = rated && a->kind[0] && strcmp(a->section, a->kind);
        swprintf(p[n++].t, 300, L"%ls%ls%ls \u00b7", W(!rated ? a->section : a->format[0] ? a->format : "No format"), kind ? L" \u00b7 " : L"", kind ? W(a->kind) : L"");
    }
    p[n].drop = a->l.known && a->l.hue >= 0; p[n].c = glass(a->l); facts(a, p[n++].t, 300);
    float w = -6;
    for (int i = 0; i < n; i++) w += (p[i].drop ? 18 : 0) + text_width(p[i].t, size, weight) + 6;
    float x = align == CENTRE && w < b.w ? b.x + (b.w - w) / 2 : b.x, end = b.x + b.w;
    for (int i = 0; i < n && x < end - 20; i++) {
        if (p[i].drop) { drop(v, p[i].c, x + 6, b.y + b.h / 2, 5.5f); x += 18; }
        w = text_width(p[i].t, size, weight);
        text(v, at(x, b.y, fminf(w + 4, end - x), b.h), p[i].t, size, weight, LEFT, fg(0.6f));
        x += w + 6;
    }
}
static void artist_name(view *v, const album *a, box b, float size, int align)
{
    float w = fminf(text_width(W(a->artist), size, REGULAR) + 4, b.w);
    box s = at(align == CENTRE ? b.x + (b.w - w) / 2 : b.x, b.y, w, b.h);
    wcscpy(spot_add(v, s, C_ARTIST, 0, ROLE_BUTTON, W(a->artist))->tip, L"Show only this artist");
    text(v, b, W(a->artist), size, REGULAR, align, fg(is_hot(v, C_ARTIST, 0) ? 0.7f : 1));
}

/* ---- the slab ---- */

static double strip_x(int k) { return k >= 0 && k < slab.n ? slab.at[k] : 0; }
static int shelf_at(int k) { if (slab.nshelves > 1) for (int i = 0; i < slab.nshelves; i++) if (k >= slab.from[i] && k < slab.from[i + 1]) return i; return -1; }   /* the genre, format, key or 10 BPM that album is in */
static int section_of(int k) { int i = 0; while (i + 1 < slab.nshelves && slab.from[i + 1] <= k) i++; return i; }
/* The name of the section that album is in, as most of its albums write it: "Hip-Hop" and "hip hop" are one. */
static const wchar_t *section_name(int k, order o)
{
    char n[600];
    album a = *row[k];
    if (spelt) a.genre = row[spelt[section_of(k)]]->genre;
    return W(shelf_name(o, &a, n, sizeof n));
}
static void title_draw(view *v, box b, float shows)   /* the section you are in, or the album's tempo or key, large, beside what floats there */
{
    static wchar_t t[700];
    const album *a = here();
    char k[4];
    if (named()) swprintf(t, N(t), L"%ls", section_name(shown[middle()], sort_by));   /* by colour the last one, while it goes */
    else if (sort_by == BY_KEY) swprintf(t, N(t), L"%ls", a->key < 0 ? L"No key" : W(eta_key_name(a->key, k)));
    else if (sort_by == BY_TEMPO) { if (a->bpm > 0) swprintf(t, N(t), L"%d BPM", (int)(a->bpm + 0.5)); else wcscpy(t, L"No tempo"); }
    float l = b.x + (lib_doing ? text_width(lib_doing, 13, REGULAR) + 46 : 0), r = fminf(b.x + b.w, field_x - 16);
    float w = fminf(text_width(t, 28, SEMIBOLD) + 4, r - l);
    if (w > 0) text(v, at(fmaxf(fminf(b.x + (b.w - w) / 2, r - w), l), b.y, w, b.h), t, 28, SEMIBOLD, CENTRE, fg(shows));
}
enum { END = 12 };   /* of the bar, on each side, without an album */
static double section_x(int s, float w) { return s <= 0 ? 0 : s >= slab.nshelves ? w : END + (double)slab.from[s] / nrow * (w - 2 * END); }   /* where it begins on a bar that is so wide */
static void names_draw(view *v, box b, float shows)
{
    static eta_label l[CELLS + 1];
    int in = nshown ? section_of(shown[middle()]) : -1, n = nnames, at_ = -1;
    for (int i = 0; i < n; i++) if (names[i].section == in) at_ = i;
    if (at_ < 0 && in >= 0) {
        if (names[CELLS].section != in) { names[CELLS].section = in; names[CELLS].w[0] = names[CELLS].w[1] = 0; }
        names[at_ = n++] = names[CELLS];
    }
#define NAME_(i) section_name(slab.from[names[i].section], sort_by == BY_BOTH ? BY_GENRE : sort_by)
    for (int i = 0; i < n; i++) {
        int s = names[i].section, bold = i == at_;
        if (!names[i].w[bold]) names[i].w[bold] = ceilf(text_width(NAME_(i), 14, bold ? BOLD : REGULAR)) + 2;
        l[i] = (eta_label){ .start = section_x(s, b.w), .end = section_x(s + 1, b.w), .width = names[i].w[bold] };
    }
    eta_labels(l, n, b.w, at_);
    for (int i = 0; i < n; i++) if (l[i].shown > 0) {
        int s = names[i].section, many = slab.from[s + 1] - slab.from[s];
        const wchar_t *t = NAME_(i);
        spot *q = spot_add(v, at(b.x + (float)l[i].x, b.y, (float)l[i].shown, b.h), C_NAME, s, ROLE_RADIO, F(L"%.120ls, %d album%ls", t, many, many == 1 ? L"" : L"s"));
        q->on = i == at_;
        wcscpy(q->tip, q->name);
        text(v, q->b, t, 14, i == at_ ? BOLD : REGULAR, LEFT, fg(shows * (i == at_ || is_hot(v, C_NAME, s) ? 1 : 0.7f)));
    }
#undef NAME_
}
static float knob_a, knob_z;
static void strip_draw(view *v, box b, float below)   /* below: how much room the names have */
{
    enum { S_ = 160 };
    strip_box = b;
    spot *sp = spot_add(v, b, C_STRIP, 0, ROLE_SLIDER, L"All albums");
    if (here()) swprintf(sp->name, N(sp->name), L"All albums: %d of %d%ls%.100ls", middle() + 1, nshown, slab.nshelves ? L", " : L"", slab.nshelves ? section_name(shown[middle()], sort_by) : L"");
    box r = at(b.x, b.y + 5, b.w, 22);
    float room = b.w - 2 * END, mid = b.y + 16;
    /* Each album has the same share: by format, also within genres, in the colour of its sample rate, by tempo and by key in that of its key, by colour and genre in that of its cover. */
    bool keyed = false, heard = sort_by == BY_TEMPO || sort_by == BY_KEY, each = sort_by == BY_COLOUR || sort_by == BY_GENRE || sort_by >= BY_ARTIST;
    for (int i = 0; i < nrow && heard; i++) keyed |= row[i]->key >= 0;
    if (heard && !keyed) each = true;   /* until the first key is heard */
    double a = -1, z = 2;
    int shelf_ = nshown ? shelf_at(shown[middle()]) : -1;
    int ml = lo, mh = hi;
    if (mark >= 0) { double e = roll >= 0 ? roll : mark; ml = (int)floor(strip_place(&slab, fmin(mark, e)) + 0.5); mh = (int)floor(strip_place(&slab, fmax(mark, e)) + 0.5); }
    if (ml >= 0) { a = strip_x(ml) - 0.5 / S_; z = strip_x(mh) + 0.5 / S_; }
    else if (shelf_ >= 0) { a = (double)slab.from[shelf_] / nrow; z = (double)slab.from[shelf_ + 1] / nrow; }
    D2D1_GRADIENT_STOP st[S_];
    int ns = each && nrow <= S_ ? nrow : S_;
    for (int i = 0; i < ns; i++) {
        double x = (i + 0.5) / ns, dim = x >= a && x <= z ? 1 : slab.nshelves ? 0.6 : 0.4;
        const album *m = row[ns == nrow ? i : strip_album(&slab, x)];
        ink c;
        if (each) c = glass(m->l);
        else { const float *q = keyed ? m->key < 0 ? NULL : eta_key_tint(m->key) : eta_sound_tint(m->section); c = q ? tinted(q) : grey(0.45f, 1); }
        st[i] = (D2D1_GRADIENT_STOP){ (float)((END + x * room) / b.w), fade(c, (float)(0.96 * dim)) };
    }
    round_across(v, at(r.x + 3, r.y + 5, r.w - 6, r.h), 9, (D2D1_GRADIENT_STOP[]){ { 0, grey(0, 0.12f) }, { 1, grey(0, 0.12f) } }, 2);
    round_box(v, r, 8, grey(1, 0.08f));
    round_across(v, r, 8, st, ns);
    round_down(v, at(r.x, r.y, r.w, 11), 8, grey(1, 0.28f), grey(1, 0.04f));
    round_line(v, r, 8, 1, grey(1, dark ? 0.3f : 0.7f));

    double at_ = roll >= 0 ? roll : nshown ? strip_x(shown[middle()]) : 0;
    if (roll < 0 && nshown > 1 && lo < 0 && since > 0) { int i = (int)floor(where), k = i + 1 < nshown ? i + 1 : i; if (i >= 0) at_ = strip_x(shown[i]) + (strip_x(shown[k]) - strip_x(shown[i])) * (where - i); }
    float x = b.x + END + (float)at_ * room, ka = x - 14, kz = x + 14;
    static glide_x ga, gz;
    if (ml >= 0) { ka = fminf(b.x + END + (float)strip_x(ml) * room, x) - 14; kz = fmaxf(b.x + END + (float)strip_x(mh) * room, x) + 14; }
    else if ((shelf_ = shelf_at(strip_album(&slab, at_))) >= 0) {
        /* As long as the one it is in; a small one is round. In the hand it reaches into the next one before the drop is there, whichever way it goes, and then draws its other end after it. */
#define EDGE(k) (b.x + (float)section_x(k, b.w))
        float e = EDGE(shelf_), f = EDGE(shelf_ + 1), part = fminf(fmaxf((x - e) / (f - e), 0), 1);
        if (gripped) {
            float to_a = EDGE(shelf_ - 1), to_z = EDGE(shelf_ + 2);
            ka = e - (e - to_a) * fmaxf(1 - part / 0.35f, 0); kz = f + (to_z - f) * fmaxf(1 - (1 - part) / 0.35f, 0);
        } else { ka = e; kz = f; }
#undef EDGE
        ka = fminf(ka, x - 14); kz = fmaxf(kz, x + 14);
    }
    if (gripped) { ga.at = ga.from = ga.to = ka; gz.at = gz.from = gz.to = kz; ga.set = gz.set = true; } else { ka = glide_place(&ga, ka, 0.2); kz = glide_place(&gz, kz, 0.2); }
    knob_a = ka; knob_z = kz;
    box k = at(ka, mid - 14, kz - ka, 28);
    shadow(v, k, 14, 3, 1.5f, 0.3f);
    round_box(v, k, 14, grey(1, kz - ka > 40 ? 0.08f : 0.2f));
    round_line(v, k, 14, 1.5f, grey(1, 0.8f));
    const album *m = here();
    if (m) drop(v, glass(sort_by == BY_COLOUR ? m->l : ground), x, mid, gripped ? 8 : 7);
    if (gripped && m && slab.nshelves) {   /* the name of the section you are over */
        const wchar_t *t = section_name(shown[middle()], sort_by);
        float w = fminf(text_width(t, 13, SEMIBOLD) + 22, b.w), top = mid + 18 + below, q = fminf(fmaxf(x, b.x + w / 2), b.x + b.w - w / 2);
        round_box(v, at(q - w / 2, top, w, 24), 12, solid(0.2f));
        text(v, at(q - w / 2 + 8, top, w - 16, 24), t, 13, SEMIBOLD, CENTRE, fg(1));
    }
}

/* ---- songs ---- */

enum { HEAD = 34, HEAD_SMALL = 28 };   /* above each version, where the same songs are there in several formats, or several editions */
static float heads(const album *a, int i, float tall) { int n = 0; if (a->nversions > 1) while (n < a->nversions && a->versions[n] <= i) n++; return tall * (float)n; }
static void head(view *v, const album *a, int i, float x, float y, float w, float tall)   /* over song i, if a version begins there */
{
    char l[1200];
    bool starts = false;
    for (int k = 0; k < a->nversions; k++) starts |= a->versions[k] == i;
    if (a->nversions < 2 || !starts) return;
    text(v, at(x, y - tall, w, tall), W(album_heading(a, i, l, sizeof l)), 13, SEMIBOLD, LEFT, fg(0.6f));
}

static void song_row(view *v, const album *a, int i, box b, const search *s, bool any)
{
    const song *g = a->songs[i];
    bool fits = !any || search_fits(s, a, i), now = a == playing_album() && i == plays_s;
    float f = fits ? 1 : 0.4f, r = b.x + b.w;
    wchar_t len[16] = L"";
    if (g->seconds > 0) mmss(g->seconds, len);
    spot *q = spot_add(v, b, C_SONG, i, ROLE_ROW, F(L"%ls%ls%ls", W(g->title), g->artist[0] ? L", " : L"", W(g->artist)));
    q->on = song_pick == i;
    if (now) { size_t n = wcslen(q->name), most = N(q->name) - N(L", playing"); wcscpy(q->name + (n < most ? n : most), paused ? L", paused" : L", playing"); }   /* a long name makes room for it */
    bool hot = is_hot(v, C_SONG, i);
    if (hot || song_pick == i) round_box(v, at(b.x - 14, b.y + 1, b.w + 28, b.h - 2), 8, fg(song_pick == i ? 0.16f : 0.06f)); else if (i) fill(v, at(b.x + 40, b.y, b.w - 40, 1), fg(0.08f));
    if (now) icon(v, b.x + 13, b.y + b.h / 2, paused ? 0xE769 : 0xE767, 15, fg(1)); else text(v, at(b.x - 6, b.y, 32, b.h), F(L"%d", g->track ? g->track : i + 1), 14, REGULAR, RIGHT, fg(0.6f * f));
    text(v, at(r - 52, b.y, 52, b.h), len, 14, REGULAR, RIGHT, fg(0.6f * f));
    if (g->bpm > 0) text(v, at(r - 150, b.y, 88, b.h), F(L"%ls%d BPM", g->heard ? L"\u2248 " : L"", (int)(g->bpm + 0.5)), 14, REGULAR, RIGHT, fg(0.6f * f));
    r -= 164;
    if (strcmp(g->artist, a->artist)) { r -= 220; text(v, at(r, b.y, 206, b.h), W(g->artist), 14, REGULAR, LEFT, fg(0.6f * f)); }
    text(v, at(b.x + 40, b.y, r - b.x - 50, b.h), W(g->title), 14, now ? SEMIBOLD : REGULAR, LEFT, fg(f));
}
static bool some_fit(const search *s, const album *a) { if (s->n) for (int i = 0; i < a->n; i++) if (search_fits(s, a, i)) return true; return false; }

static void reach(const album *a, int i, float see)   /* scrolls to song i, only as far as it takes */
{
    float y = 262 + 42 * (float)i + heads(a, i, HEAD);
    if (y < page_at) page_at = i ? y : 0; else if (y + 42 > page_at + see) page_at = y + 42 - see;
}
static box cover_shown;   /* on the album's page */
static bool odd_shows(const album *a)
{
    if (!tidy_rest()) return false;
    if (odd.of != a) {
        uint64_t mark = 0;
        odd.of = a; odd.says[0] = 0;
        if (album_singles(a)) {   /* some of its songs may have an album. For the whole music folder, as that is where the albums are */
            for (int i = 0; i < lib->nfolders; i++) if (path_inside(a->songs[0]->path, lib->folders[i])) { snprintf(odd.folder, sizeof odd.folder, "%s", lib->folders[i]); wcscpy(odd.says, L"Some of these songs may belong to an album."); break; }
            swprintf(odd.closed, N(odd.closed), L"odd %016llx", (unsigned long long)album_mark(a));
            if (setting(odd.closed, 0)) odd.says[0] = 0;
            return odd.says[0];
        }
        eta_odd o = album_odd(a, odd.folder, sizeof odd.folder, &mark);
        swprintf(odd.closed, N(odd.closed), L"odd %016llx", (unsigned long long)mark);
        if (o.kind == ETA_ODD_NOT || setting(odd.closed, 0)) return false;
        if (o.kind == ETA_ODD_HIGH) swprintf(odd.says, N(odd.says), L"The track numbers look wrong: they go up to %d.", o.number);
        else swprintf(odd.says, N(odd.says), L"The track numbers look wrong: %d songs have number %d.", o.songs, o.number);
    }
    return odd.says[0];
}
static void page(view *v, const album *a, box b, float below)
{
    search s = search_parse(query);
    bool any = some_fit(&s, a);
    page_box = b;
    page_tall = 262 + 42 * (float)a->n + heads(a, a->n, HEAD) + 52 + below;
    if (bring && a == playing_album()) reach(a, plays_s, b.h - below);
    bring = false;
    page_at = fminf(fmaxf(page_at, 0), fmaxf(page_tall - b.h, 0));
    clip_push(v, b);
    spot_add(v, b, C_BACK, 0, ROLE_AREA, L"");   /* a click beside the songs goes back to the covers */
    float y = b.y - page_at, x = 28 + 262, w = b.w - x - 28;
    if (y + 262 > b.y) {
        shadow(v, at(28, y + 16, 230, 230), 0, 14, 8, 0.35f);
        cover_box(v, a->face, a->dated, at(28, y + 16, 230, 230));
        cover_shown = at(28, y + 16, 230, 230);
        wcscpy(spot_add(v, cover_shown, C_PICTURES, 0, ROLE_BUTTON, L"Cover: show all its pictures")->tip, L"Double-click to see all its pictures");
        const wchar_t *t = W(a->title);
        float th = para(NULL, 0, 0, w, t, 28, BOLD, LEFT, 2, fg(1)), q = y + (262 - th - 4 - 34 - 42 - 36) / 2;
        para(v, x, q, w, t, 28, BOLD, LEFT, 2, fg(1));
        q += th + 4;
        artist_name(v, a, at(x, q, w, 32), 22, LEFT);
        q += 34;
        facts_line(v, a, at(x, q, w, 20), 13, SEMIBOLD, LEFT);
        q += 42;
        box p = at(x, q, 130, 36);
        spot_add(v, p, C_PLAY, 0, ROLE_BUTTON, L"Play");
        round_box(v, p, 18, fg(is_hot(v, C_PLAY, 0) ? 0.85f : 1));
        icon(v, p.x + 38, p.y + 18, 0xF5B0, 15, dark ? grey(0, 1) : grey(1, 1));
        text(v, at(p.x + 56, p.y, 60, 36), L"Play", 16, SEMIBOLD, LEFT, dark ? grey(0, 1) : grey(1, 1));
        if (odd_shows(a) && w > 130 + 12 + 126 + 30) {   /* beside Play */
            box o = at(x + 142, q + 3, 126, 30), z = at(x + 274, q + 6, 24, 24);
            spot_add(v, o, C_ODD, 0, ROLE_BUTTON, F(L"To Be Sorted. %ls", odd.says));
            round_box(v, o, 15, fg(is_hot(v, C_ODD, 0) ? 0.2f : 0.12f));
            text(v, o, L"To Be Sorted\u2026", 13, SEMIBOLD, CENTRE, fg(1));
            click_button(v, z, C_ODD_CLOSE, 0, L"Don't show this again for this album");
            icon(v, z.x + 12, z.y + 12, 0xE711, 9, fg(0.7f));
            if (w > 460) para(v, x + 306, q + 18 - para(NULL, 0, 0, w - 306, odd.says, 12, REGULAR, LEFT, 2, fg(1)) / 2, w - 306, odd.says, 12, REGULAR, LEFT, 2, fg(0.7f));
        }
        box c = at(b.w - 52, y + 12, 32, 32);
        round_box(v, c, 16, fg(0.1f));
        click_button(v, c, C_BACK, 1, L"Back to the covers (Esc)");
        icon(v, c.x + 16, c.y + 16, 0xE711, 12, fg(1));
    }
    y += 262;
    double sum = 0;
    for (int i = 0; i < a->n; i++) {
        float ry = y + 42 * (float)i + heads(a, i, HEAD);
        sum += a->songs[i]->seconds;
        head(v, a, i, 28, ry, b.w - 56, HEAD);
        if (ry + 42 > b.y && ry < b.y + b.h) song_row(v, a, i, at(28, ry, b.w - 56, 42), &s, any);
    }
    text(v, at(28, y + 42 * (float)a->n + heads(a, a->n, HEAD) + 10, b.w - 56, 30), F(L"%d song%ls, %d minutes", a->n, a->n == 1 ? L"" : L"s", (int)(sum / 60)), 14, REGULAR, LEFT, fg(0.6f));
    scroll_bar(v, at(b.w - 14, b.y, 14, b.h - below), &page_at, page_tall - below, C_SCROLL);
    clip_pop(v);
}

static const wchar_t *plain_query(void)   /* without the = of artist:"=Name" */
{
    char q[400];
    int k = 0;
    for (int i = 0; query[i]; i++) if (!(query[i] == '=' && i > 1 && query[i - 1] == '"' && query[i - 2] == ':')) q[k++] = query[i];
    q[k] = 0;
    return W(q);
}
static void empty(view *v, box b, float below)
{
    float y = b.y + (b.h - below) / 2 - 80;
    bool none = lib && !lib->nfolders;
    if (!lib || (!none && !query[0] && lib_doing)) { text(v, at(0, y + 40, b.w, 30), lib_doing ? lib_doing : L"", 16, REGULAR, CENTRE, fg(0.6f)); return; }
    icon(v, b.w / 2, y + 20, 0xE93C, 42, fg(0.5f));
    text(v, at(0, y + 56, b.w, 34), none ? L"No music yet" : query[0] ? F(L"No results for \u201c%ls\u201d", plain_query()) : L"No music found", 22, BOLD, CENTRE, fg(1));
    text(v, at(0, y + 92, b.w, 22), none ? L"Add the folder your music is in, on this PC or on a NAS." : query[0] ? L"Check the spelling or try something else." : L"The library can show FLAC, Apple Lossless, WAV, AIFF, DSF, DFF, MP3, AAC and WMA files.", 14, REGULAR, CENTRE, fg(0.6f));
    if (query[0] && !none) spot_add(v, at(0, b.y, b.w, b.h - below), C_BESIDE, 0, ROLE_AREA, L"");
    if (none || query[0]) {
        box a = at(b.w / 2 - 75, y + 130, 150, 34);
        spot_add(v, a, none ? C_ADD : C_QUERY, 0, ROLE_BUTTON, none ? L"Add Folder\u2026" : L"Clear Search");
        round_box(v, a, 17, fg(is_hot(v, none ? C_ADD : C_QUERY, 0) ? 0.2f : 0.12f));
        text(v, a, none ? L"Add Folder\u2026" : L"Clear Search", 14, SEMIBOLD, CENTRE, fg(1));
    }
}

void covers_draw(view *v, box b, float below)
{
    glide_row();
    static glide_x titled_, named_;
    float shows = glide_place(&titled_, titled(), 0.3), top = 38 * shows, names_ = glide_place(&named_, named(), 0.3), tags_ = 18 * names_;
    static char near_id[2300];
    const album *o = opened();
    if (nshown && where == target && strcmp(near_id, here()->id)) {   /* the covers on screen, from the middle out */
        const char *ids[NEAR_MOST];
        int n = 0, m = middle();
        for (int d = 0; d < NEAR_MOST && n < NEAR_MOST; d++) { int i = d & 1 ? m + (d + 1) / 2 : m - d / 2; if (i >= 0 && i < nshown) ids[n++] = row[shown[i]]->id; }
        library_near(ON_SCREEN, ids, n);
        strcpy(near_id, here()->id);
    }
    if (o) { page(v, o, b, below); return; }
    const album *a = here();
    if (!a) { empty(v, b, below); return; }
    float songs = fminf(fmaxf((b.h - below) * 0.26f, 72), 190);
    songs = fmaxf(songs - tags_, 72);   /* the names take theirs from the songs, what is above the covers from those */
    float flow = b.h - below - songs - 8 - 56 - 48 - top - tags_;
    flow_box = at(0, b.y, b.w, top + flow);
    side_now = fminf(flow / 1.3f, b.w * 0.4f);
    ink fl = covers_floor();
    clip_push(v, at(0, 0, b.w, b.y + top + flow));   /* the glow may reach under the bar */
    spot_add(v, flow_box, C_FLOW, 0, ROLE_AREA, L"");
    float my = b.y + top + flow / 2 - side_now * 0.1f;
    int z = (int)where + 11 < nshown ? (int)where + 11 : nshown, f = (int)where - 9 > 0 ? (int)where - 9 : 0, m = middle();
    watch_pace();
    double sharp = sharp_since();
    for (int d = 12; d >= 0; d--)   /* the far ones first */
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            int i = m + sgn * d;
            if ((d || sgn > 0) && i >= f && i < z) cover_at(v, row[shown[i]], i, i - where, side_now, b.w / 2, my, fl, sharp);
        }
    if (rushing) ask_ahead();
    clip_pop(v);
    if (top > 0) title_draw(v, at(28, b.y, b.w - 56, top), shows);
    float y = b.y + top + flow;
    spot_add(v, at(0, y, b.w, 56), C_BESIDE, 0, ROLE_AREA, L"");
    if (a == playing_album()) {   /* the icon stands before the title, which stays in the middle as long as there is room for both */
        const wchar_t *t = W(a->title);
        float x = fmaxf((b.w - text_width(t, 21, BOLD)) / 2, 56);
        icon(v, x - 18, y + 16, paused ? 0xE769 : 0xE767, 17, fg(1));
        text(v, at(x, y, b.w - 28 - x, 30), t, 21, BOLD, LEFT, fg(1));
    } else text(v, at(28, y, b.w - 56, 30), W(a->title), 21, BOLD, CENTRE, fg(1));
    float beside = 28;   /* what stands to the left of the artist */
    if (lo >= 0) {
        const wchar_t *t = F(L"%d of %d albums", nshown, nrow);
        float w = text_width(t, 13, REGULAR);
        text(v, at(28, y + 31, w + 4, 20), t, 13, REGULAR, LEFT, fg(0.6f));
        click_button(v, at(34 + w, y + 29, 24, 24), C_CLEAR, 0, L"Show all albums");
        icon(v, 46 + w, y + 41, 0xE711, 9, fg(0.7f));
        beside = w + 70;
    }
    artist_name(v, a, at(beside, y + 29, b.w - 2 * beside, 24), 17, CENTRE);
    y += 56 + 8;
    box st = at(28, y, b.w - 56, 34);
    y += 40 + tags_;
    songs_box = at(0, y, b.w, songs);
    songs_tall = 30 * (float)a->n + heads(a, a->n, HEAD_SMALL) + 8;
    songs_at = fminf(fmaxf(songs_at, 0), fmaxf(songs_tall - songs, 0));
    clip_push(v, songs_box);
    search s = search_parse(query);
    bool any = some_fit(&s, a);
    for (int i = 0; i < a->n; i++) { float ry = y + 30 * (float)i + heads(a, i, HEAD_SMALL) - songs_at; head(v, a, i, 42, ry, b.w - 84, HEAD_SMALL); if (ry + 30 > y && ry < y + songs) song_row(v, a, i, at(42, ry, b.w - 84, 30), &s, any); }
    scroll_bar(v, at(b.w - 14, y, 14, songs), &songs_at, songs_tall, C_SCROLL);
    clip_pop(v);
    if (named()) names_draw(v, at(st.x, st.y + 32, st.w, 20), names_);
    strip_draw(v, st, tags_);
    if (lib_doing) {
        float w = text_width(lib_doing, 13, REGULAR) + 30;
        round_box(v, at(28, b.y + 4, w, 36), 18, solid(0.1f));
        text(v, at(43, b.y + 4, w, 36), lib_doing, 13, REGULAR, LEFT, fg(0.6f));
    }
}

/* ---- the search bubble ---- */

static hint hints[60];
static int nhints, npicks;
static album **found;
typedef struct { const album *a; int n, one, kind; } hit;   /* n: songs that fit; one: the first of them; kind 0 by colour, 1 album, 2 song */
static hit *hits;
static int nhits, boxed;
static float bub_at, bub_tall;
static box bub_box, bub_list;
static bool setting_text;
static double hangs_since = -9;   /* the results, below the glass */
static WNDPROC edit_was;

/* "color:" with nothing after it shows a wheel: what is found follows the drop on it. The colour is in the search once it is kept. */
static const struct { const char *name; float at; } SPOTS[] = { { "Green", 20 }, { "Cyan", 52 }, { "Blue", 88 }, { "Purple", 132 }, { "Pink", 166 }, { "Red", 205 }, { "Orange", 262 }, { "Yellow", 312 } };   /* from the top, clockwise */
static bool wheeled;
static char hue[16];
static int hue_at = -1;       /* in hints */
static float spin, far_out;   /* where the drop is: degrees, and 0 in the middle to 1 at the edge */
static box wheel_box;
static const char *asked(void) { return hue_at >= 0 ? hints[hue_at].query : query; }
static int off;                /* how many letters were wrong in what was found: its songs fit only with as many */
static search search_asked(void) { search s = search_parse(asked()); s.typos = off; return s; }
static ink look_ink(look l) { return l.hue < 0 ? grey((float)l.light, 1) : hsv(l.hue, 0.7, 0.85); }
static int hint_of(const char *name) { for (int i = 0; i < nhints; i++) if (!strcmp(hints[i].label, name)) return i; return -1; }

static void hints_make(void)
{
    if (!finding || !lib) { nhits = nhints = 0; return; }
    nhints = search_hints(query, lib->s, sort_by, hints, N(hints));
    bool was = wheeled;
    wheeled = nhints && !query[boxed] && ((boxed >= 6 && !_strnicmp(query + boxed - 6, "color:", 6)) || (boxed >= 7 && !_strnicmp(query + boxed - 7, "colour:", 7)));
    if (!wheeled || !was) { hue[0] = 0; far_out = 0; }
    hue_at = hue[0] ? hint_of(hue) : -1;
    search s = search_parse(asked());
    npicks = 0;
    for (int i = 0; i < nhints; i++) npicks += !hints[i].note[0];
    free(found); free(hits);
    found = NULL; hits = NULL; nhits = 0;
    int n = s.n ? search_row(&s, lib->s, BY_GENRE, &found) : 0, k = 0;
    off = s.typos;
    if (n && (hits = calloc((size_t)n, sizeof *hits)))
        for (int kind = 0; kind < 3; kind++)
            for (int i = 0; i < n; i++) {
                hit h = { found[i], 0, 0, 0 };
                for (int j = h.a->n; j-- > 0;) if (search_fits(&s, h.a, j)) { h.n++; h.one = j; }
                h.kind = search_colour(&s, h.a) ? 0 : h.n > 1 || h.a->n == 1 ? 1 : 2;
                if (h.kind == kind) hits[k++] = h;
            }
    nhits = k;
    bub_at = 0;
}
static void hue_set(const char *name, bool rest)   /* rest: the drop goes to the colour's own place; those without one are in the middle */
{
    if (rest) { far_out = 0; for (size_t i = 0; i < N(SPOTS); i++) if (!strcmp(SPOTS[i].name, name)) { spin = SPOTS[i].at; far_out = 0.78f; } }
    if (strcmp(hue, name)) { snprintf(hue, sizeof hue, "%s", name); hints_make(); }
    redraw();
}
static void wheel_drag(float x, float y)
{
    float r = wheel_box.w / 2, dx = x - wheel_box.x - r, dy = y - wheel_box.y - r, near_ = 999;
    const char *name = NULL;
    float a = (float)(atan2(dx, -dy) * 57.29577951308232);
    if (a < 0) a += 360;
    for (size_t i = 0; i < N(SPOTS); i++) {
        float d = fabsf(SPOTS[i].at - a);
        if (d > 180) d = 360 - d;
        if (d < near_ && hint_of(SPOTS[i].name) >= 0) { near_ = d; name = SPOTS[i].name; }
    }
    if (!name) return;
    spin = a; far_out = fminf(sqrtf(dx * dx + dy * dy) / r, 0.9f);
    hue_set(name, false);
}
bool covers_turn(view *v, int id, int step)
{
    if (id == C_ORDER) { int i = v->focus_arg + step; if (i >= 0 && i <= LAST_) { v->focus_arg = i; set_order(FIELDS_[i]); } return true; }
    if (id != B_WHEEL) return false;
    int n = (int)N(SPOTS), at_ = step > 0 ? -1 : n;
    for (int i = 0; i < n; i++) if (!strcmp(SPOTS[i].name, hue)) at_ = i;
    for (int k = 0; k < n; k++) { at_ = (at_ + step + n) % n; if (hint_of(SPOTS[at_].name) >= 0) { hue_set(SPOTS[at_].name, true); break; } }
    return true;
}
static void place_edit(void) { boxed = search_boxes(query); }
static void put_text(void)   /* the field holds what follows the boxes */
{
    wchar_t w[400];
    setting_text = true;
    SetWindowTextW(edit, wide(query + boxed, w, N(w)));
    SendMessageW(edit, EM_SETSEL, 400, 400);
    setting_text = false;
}
static void set_query(const char *q)
{
    char t[400];
    snprintf(t, sizeof t, "%s", q);
    strcpy(query, t);
    place_edit();
    if (edit) { put_text(); if (finding) SetFocus(edit); }
    ask_id[0] = 0;   /* you went on: an album still to be read doesn't open by itself any more */
    remember();
    covers_sort();
    hints_make();
}
void search_text(void)
{
    wchar_t w[300];
    char u[900];
    if (setting_text) return;
    GetWindowTextW(edit, w, N(w));
    utf8(w, u, sizeof u);
    int was = boxed;
    snprintf(query + boxed, sizeof query - (size_t)boxed, "%s", u);
    place_edit();
    if (boxed != was) put_text();   /* a filter was finished: it is a box now */
    ask_id[0] = 0;
    remember();
    covers_sort();
    hints_make();
}
static void unbox(int at_)   /* takes a box away */
{
    char q[400] = "";
    int n = 0, start = 0;
    bool quoted = false;
    for (int i = 0; i < boxed; i++) {
        if (query[i] == '"') quoted = !quoted;
        if (i + 1 < boxed && (query[i] != ' ' || quoted)) continue;
        if (n++ != at_) { char t[400]; snprintf(t, sizeof t, "%.*s", i + 1 - start, query + start); strcat(q, t); }
        start = i + 1;
    }
    strcat(q, query + boxed);
    set_query(q);
}
static int boxes_of(char out[8][120])
{
    int n = 0, start = 0;
    bool quoted = false;
    for (int i = 0; i < boxed && n < 8; i++) {
        if (query[i] == '"') quoted = !quoted;
        if (i + 1 < boxed && (query[i] != ' ' || quoted)) continue;
        int k = 0;
        for (int j = start; j <= i && k < 119; j++) if (!(query[j] == '=' && j > start + 1 && query[j - 1] == '"' && query[j - 2] == ':')) out[n][k++] = query[j];
        while (k && out[n][k - 1] == ' ') k--;
        out[n++][k] = 0;
        start = i + 1;
    }
    return n;
}

LRESULT CALLBACK search_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) { search_open(false); return 0; }
    if (msg == WM_KEYDOWN && wp == VK_TAB) { SetFocus(win); return SendMessageW(win, msg, wp, lp); }
    if (msg == WM_KEYDOWN && wp == VK_RETURN) { if (wheeled) { if (hue_at >= 0) set_query(hints[hue_at].query); } else if (npicks) set_query(hints[0].query); else if (nhits) { char id[2300]; snprintf(id, sizeof id, "%s", hits[0].a->id); search_open(false); covers_open(id); if (!browsing) press_id(NULL, ID_PLAYER + 1, 0, false); covers_open(id); } return 0; }
    if (msg == WM_KEYDOWN && wp == VK_BACK && boxed && !GetWindowTextLengthW(h)) { char b[8][120]; unbox(boxes_of(b) - 1); return 0; }
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) return 0;   /* no beep */
    return CallWindowProcW(edit_was, h, msg, wp, lp);
}
bool covers_beside(int id) { return id == C_FLOW || id == C_BESIDE; }
static bool leaving(const view *v) { return !finding && query[0] && covers_beside(v->hot_id); }   /* the mouse is where a click leaves the search: its cross lights up */
bool search_holds(int id) { return id >= B_NOTHING && id <= B_ALL; }
void search_open(bool on)
{
    if (on == finding) { if (on) SetFocus(edit); return; }
    finding = on;
    if (on) hangs_since = now_s();
    if (on && !edit) {
        edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, win, NULL, GetModuleHandleW(NULL), NULL);
        edit_was = (WNDPROC)SetWindowLongPtrW(edit, GWLP_WNDPROC, (LONG_PTR)search_proc);
        SendMessageW(edit, EM_SETLIMITTEXT, 250, 0);
    }
    if (on) { place_edit(); put_text(); hints_make(); redraw(); UpdateWindow(win); ShowWindow(edit, SW_SHOW); SetFocus(edit); }
    else { ShowWindow(edit, SW_HIDE); SetFocus(win); }
    redraw();
}

static void find_row(view *v, int i, box b)
{
    const hit *h = &hits[i];
    const album *a = h->a;
    bool one = h->n == 1 && a->n > 1;
    const wchar_t *name = W(one ? a->songs[h->one]->title : a->title);
    const wchar_t *more = one ? F(L"%ls \u00b7 %ls", W(a->songs[h->one]->artist), W(a->title)) : h->n < a->n ? F(L"%ls \u00b7 %d of %d songs", W(a->artist), h->n, a->n) : F(L"%ls \u00b7 %d song%ls", W(a->artist), a->n, a->n == 1 ? L"" : L"s");
    wcscpy(spot_add(v, at(b.x, b.y, b.w - 44, b.h), B_HIT, i, ROLE_BUTTON, F(L"%ls, %ls", name, more))->tip, L"Show in the Library");
    if (is_hot(v, B_HIT, i)) round_box(v, at(b.x, b.y, b.w - 44, b.h), 8, fg(0.07f));
    cover_box(v, a->face, a->dated, at(b.x + 4, b.y + 5, 40, 40));
    text(v, at(b.x + 56, b.y + 5, b.w - 104, 20), name, 14, REGULAR, LEFT, fg(1));
    text(v, at(b.x + 56, b.y + 25, b.w - 104, 18), more, 13, REGULAR, LEFT, fg(0.6f));
    box p = at(b.x + b.w - 38, b.y + 10, 30, 30);
    round_box(v, p, 15, fg(0.1f));
    click_button(v, p, B_PLUS, i, L"Play");
    icon(v, p.x + 16, p.y + 15, 0xF5B0, 13, fg(1));
}

static float bubble_rows(view *v, float x, float y, float w, bool draw)
{
    static const wchar_t ICONS[] = { 0xE790, 0xE8D6, 0xE787, 0xE916, 0xE720, 0xE9D9, 0xE77B, 0xE93C, 0xEC4F };
    box c = bub_list;
#define SEEN(tall_) (draw && y + (tall_) > c.y && y < c.y + c.h)
    for (int i = 0; i < nhints && !wheeled; i++) {
        const hint *h = &hints[i];
        float th = h->note[0] ? 50 : 36;
        if (SEEN(th)) {
            box b = at(x, y, w, th);
            spot_add(v, b, B_HINT, i, ROLE_BUTTON, F(L"%ls. %ls", W(h->label), W(h->note)));
            if (is_hot(v, B_HINT, i)) round_box(v, b, 8, fg(0.08f));
            const float *rate = h->field == F_FORMAT && h->count ? eta_sound_tint(h->label) : NULL;   /* the colour of a sample rate, as over the covers */
            if (h->l.known || rate) { circle(v, x + 23, y + th / 2, 8, rate ? tinted(rate) : look_ink(h->l)); ring(v, x + 23, y + th / 2, 8, 1, fg(0.25f)); }
            else icon(v, x + 23, y + th / 2, ICONS[h->field >= 0 && h->field < (int)N(ICONS) ? h->field : 0], 17, fg(0.6f));
            text(v, at(x + 50, y + (h->note[0] ? 6 : 0), w - 150, h->note[0] ? 20 : th), W(h->label), 14, h->note[0] ? SEMIBOLD : REGULAR, LEFT, fg(1));
            if (h->note[0]) text(v, at(x + 50, y + 26, w - 60, 18), W(h->note), 13, REGULAR, LEFT, fg(0.6f));
            if (h->count) text(v, at(x + w - 110, y, 100, th), F(h->count == 1 ? L"1 album" : L"%d albums", h->count), 14, REGULAR, RIGHT, fg(0.6f));
        }
        y += th;
    }
    if (npicks && hue_at < 0) return y;
    for (int i = 0; i < nhits; i++) {
        if (!i || hits[i].kind != hits[i - 1].kind) {
            if (SEEN(30)) text(v, at(x + 4, y + 8, w, 20), hits[i].kind == 0 ? F(L"%ls covers", W(look_name(hits[i].a->l))) : hits[i].kind == 1 ? L"Albums" : L"Songs", 13, SEMIBOLD, LEFT, fg(0.6f));
            y += 32;
        }
        if (SEEN(50)) find_row(v, i, at(x, y, w, 50));
        y += 50;
    }
#undef SEEN
    return y;
}

static void bead(view *v, float x, float y, float r, look l) { circle(v, x, y, r, look_ink(l)); round_down(v, at(x - r, y - r, 2 * r, 2 * r), r, grey(1, 0.35f), grey(1, 0)); ring(v, x, y, r, 1, grey(0.55f, 0.6f)); }
static void wheel_draw(view *v, float x, float y, float w)
{
    static const char *const PLAIN[] = { "White", "Grey", "Black" };
    float r = 118, cx = x + w / 2, cy = y + r, a = spin * 0.01745329f;
    const wchar_t *says = hue_at < 0 ? L"Any color" : F(L"%ls, %d cover%ls", W(hue), hints[hue_at].count, hints[hue_at].count == 1 ? L"" : L"s");
    wheel_box = at(cx - r, y, 2 * r, 2 * r);
    shadow(v, wheel_box, r, 13, 6, 0.28f);
    wheel(v, cx, cy, r);
    spot_add(v, wheel_box, B_WHEEL, 0, ROLE_SLIDER, F(L"Cover color: %ls", says));
    float kx = cx + sinf(a) * r * far_out, ky = cy - cosf(a) * r * far_out;
    circle(v, kx, ky + 1.5f, 18, grey(0, 0.12f));
    circle(v, kx, ky, 17, grey(1, 0.16f));
    round_down(v, at(kx - 11, ky - 13, 16, 13), 6.5f, grey(1, 0.5f), grey(1, 0.02f));
    ring(v, kx, ky, 17, 1.5f, grey(1, 0.85f));
    y += 2 * r + 12;
    int n = 0;
    for (size_t i = 0; i < N(PLAIN); i++) n += hint_of(PLAIN[i]) >= 0;
    if (n) round_box(v, at(x, y, 12 + 40 * (float)n, 40), 20, fg(0.08f));
    float px = x + 26;
    for (size_t i = 0; i < N(PLAIN); i++) {
        int h = hint_of(PLAIN[i]);
        if (h < 0) continue;
        spot *s = spot_add(v, at(px - 20, y, 40, 40), B_PLAIN, h, ROLE_RADIO, F(L"%ls, %d albums", W(PLAIN[i]), hints[h].count));
        s->on = h == hue_at;
        wcscpy(s->tip, W(PLAIN[i]));
        bead(v, px, y + 20, 12, hints[h].l);
        if (s->on) ring(v, px, y + 20, 16, 2, fg(1));
        px += 40;
    }
    float tw = text_width(says, 14, SEMIBOLD), dot = hue_at < 0 ? 0 : 23;
    box b = at(x + w - tw - dot - 33, y, tw + dot + 33, 40);
    round_box(v, b, 20, fg(hue_at >= 0 && is_hot(v, B_KEEP, 0) ? 0.16f : 0.08f));
    spot *s = spot_add(v, b, B_KEEP, 0, ROLE_BUTTON, says);
    s->off = hue_at < 0;
    wcscpy(s->tip, L"Keep this color and add another search word");
    if (hue_at >= 0) bead(v, b.x + 23, y + 20, 7, hints[hue_at].l);
    text(v, at(b.x + 16 + dot, y, tw + 4, 40), says, 14, SEMIBOLD, LEFT, fg(hue_at < 0 ? 0.5f : 1));
}
static const hint *box_hue(const char *b)   /* "color:blue": its name and colour */
{
    static const float HUES[] = { 4, 6, 7.5f, 9, 10.5f, 0, 1, 2 };   /* as SPOTS, in twelfths of the wheel */
    static const struct { const char *name; float light; } PLAIN[] = { { "White", 0.95f }, { "Grey", 0.5f }, { "Black", 0.05f } };
    static hint h;
    const char *c = strchr(b, ':');
    if (!c || (_strnicmp(b, "color:", 6) && _strnicmp(b, "colour:", 7))) return NULL;
    for (size_t i = 0; i < N(SPOTS); i++) if (!_stricmp(c + 1, SPOTS[i].name)) { h.l = (look){ .known = true, .hue = HUES[i] / 12, .light = 0.5 }; strcpy(h.label, SPOTS[i].name); return &h; }
    for (size_t i = 0; i < N(PLAIN); i++) if (!_stricmp(c + 1, PLAIN[i].name)) { h.l = (look){ .known = true, .hue = -1, .light = PLAIN[i].light }; strcpy(h.label, PLAIN[i].name); return &h; }
    return NULL;
}
static void foot_draw(view *v, float x, float y, float w)   /* how much was found, and all of it to play */
{
    int n = 0, m = 0;
    for (int i = 0; i < nhits; i++) if (hits[i].kind == 2) m++; else n++;
    const wchar_t *a = n ? F(n == 1 ? L"1 album" : L"%d albums", n) : L"", *s = m ? F(m == 1 ? L"1 song" : L"%d songs", m) : L"";
    fill(v, at(x, y, w, 1), fg(0.12f));
    text(v, at(x + 10, y + 6, w - 120, 36), F(L"%ls%ls%ls", a, n && m ? L", " : L"", s), 13, REGULAR, LEFT, fg(0.6f));
    const wchar_t *say = L"Play All";
    box b = at(x + w - 96, y + 8, 96, 32);
    spot_add(v, b, B_ALL, 0, ROLE_BUTTON, say);
    if (is_hot(v, B_ALL, 0)) round_box(v, b, 8, fg(0.08f));
    text(v, at(b.x, b.y, b.w - 10, b.h), say, 14, SEMIBOLD, RIGHT, fg(1));
}

/* The search is one piece of glass in the bar. Without a search it is only the icon; else it grows out of it to the left, as wide as what is searched for, or into the whole field
 * while the results hang below it. Its right end stays where it is. */
enum { GLASS = 36, FIELD = 420, CLOSED = 300 };   /* its height, which is also the icon's width; the field's width; the most without the results */
static float glass_w = GLASS, glass_to = GLASS;   /* how wide it is, and will be */
static double grows_since = -9;
static bool grows(void) { return fabsf(glass_w - glass_to) > 0.5f; }
static float eased(double since_) { float t = still ? 1 : (float)fmin((now_s() - since_) / 0.28, 1); return t * t * (3 - 2 * t); }   /* as the receiver's settings */
ink search_ink(void) { ink floor_ = browsing ? covers_floor() : wash(); return mix(floor_, grey(1, 1), dark ? 0.15f : 0.6f); }   /* opaque: the text field in it has the same */
static float box_width(const char *b) { const hint *c = box_hue(b); return fminf(text_width(W(c ? c->label : b), 14, REGULAR), 130) + 16 + (c ? 18 : 0); }

static void edit_place(view *v, box b)
{
    static HFONT font;
    static float font_k;
    static ink had;
    float k = v->dpi / 96;
    ink c = search_ink();
    if (font_k != k) {
        if (font) DeleteObject(font);
        font = CreateFontW(-(int)(16 * k + 0.5f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        font_k = k;
        SendMessageW(edit, WM_SETFONT, (WPARAM)font, FALSE);
    }
    RECT was, want = { (LONG)(b.x * k), (LONG)(b.y * k), (LONG)((b.x + b.w) * k), (LONG)((b.y + b.h) * k) };
    GetWindowRect(edit, &was);
    MapWindowPoints(NULL, win, (POINT *)&was, 2);
    if (memcmp(&was, &want, sizeof was)) SetWindowPos(edit, HWND_TOP, want.left, want.top, want.right - want.left, want.bottom - want.top, SWP_NOACTIVATE);
    if (memcmp(&had, &c, sizeof c)) { had = c; InvalidateRect(edit, NULL, TRUE); }   /* the glass changes its colour with the music */
}

float search_place(float right, float edge)   /* edge: what stands to the left of it ends there; only the open field may cover that */
{
    static char had[400];
    static bool was_open, was_there, set;
    static float from;
    bool there = finding || (browsing && query[0]);
    if (!finding) place_edit();
    float to = GLASS;
    if (finding) to = fmaxf(fminf(FIELD, right - 198), GLASS);   /* 198: the switch between Mix and library stays */
    else if (there) {
        char bx[8][120];
        int n = boxes_of(bx);
        to = 76;
        for (int i = 0; i < n; i++) to += box_width(bx[i]) + 6;
        if (query[boxed]) to += text_width(W(query + boxed), 16, REGULAR) + 4;
        to = fminf(fminf(to, CLOSED), right - edge - 8);
        if (to < 110) to = GLASS;   /* no room: the icon, marked */
    }
    if (set && (was_open != finding || was_there != there || (there && strcmp(had, query)))) { from = glass_w; grows_since = now_s(); }
    if (!set) { from = to; set = true; }
    was_open = finding; was_there = there;
    snprintf(had, sizeof had, "%s", query);
    float k = eased(grows_since);
    glass_to = to;
    glass_w = from + (to - from) * k;
    if (k < 1) go_on();
    return right - glass_w;
}

void search_draw(view *v, float right, float top, int id)
{
    box f = at(right - glass_w, top, glass_w, GLASS);
    bool any = query[0] && (finding || browsing), wide_ = glass_to > GLASS;
    float out = fminf((glass_w - GLASS) / 60, 1);   /* 0: only the icon */
    if (!any && !finding && out <= 0) { click_button(v, f, id, 0, L"Search your music (Ctrl+F)"); icon(v, f.x + 18, f.y + 18, 0xE721, 17, fg(1)); return; }
    glass_box(v, f, 18, search_ink(), dark, any ? 1 : finding ? fmaxf(out, 0.4f) : out);
    if (finding) spot_add(v, f, B_NOTHING, 0, ROLE_AREA, L"");
    spot *s = spot_add(v, finding ? at(f.x, f.y, GLASS, GLASS) : f, id, 0, ROLE_BUTTON, any ? F(L"Search: %ls", plain_query()) : L"Search your music (Ctrl+F)");
    wcscpy(s->tip, finding ? L"Close the results (Esc)" : any ? L"Show the results (Ctrl+F)" : s->name);
    if (!finding && is_hot(v, id, 0)) round_box(v, f, 18, fg(0.06f));
    icon(v, f.x + 18, f.y + 18, 0xE721, 17, fg(1));
    if (any && !wide_ && !grows()) circle(v, f.x + 27, f.y + 9, 4, rgba(0.35f, 0.65f, 1, 1));
    /* What is in it has its place at once, as if the glass were all there, and shows as far as the glass goes. */
    float fx = f.x + 38, fr = right - 12, all = f.x + fmaxf(glass_to, glass_w);
    if (any && glass_w > 100) {
        fr -= 24;
        click_button(v, at(fr, f.y + 6, 24, 24), B_CLEAR, 0, L"Clear Search");
        icon(v, fr + 12, f.y + 18, 0xE711, 11, fg((leaving(v) ? 1 : 0.7f) * out));
        fr -= 4;
    }
    if (fr <= fx) { if (finding) edit_place(v, at(-3000, f.y, FIELD, 23)); return; }
    clip_push(v, at(fx, f.y, fr - fx, GLASS));
    char bx[8][120];
    int n = any ? boxes_of(bx) : 0;
    float last = all - (finding ? 90 : 40);   /* the filters end there: room to type, or only for the cross */
    for (int i = 0; i < n; i++) {
        const hint *c = box_hue(bx[i]);
        float dot = c ? 18 : 0, bw = box_width(bx[i]);
        float ends = last - (i < n - 1 ? 28 : 0);
        if (fx + bw > ends && i) { fx += text(v, at(fx, f.y, 40, GLASS), F(L"+%d", n - i), 14, REGULAR, LEFT, fg(0.7f)) + 6; break; }   /* the others: only how many */
        bw = fminf(bw, ends - fx);
        if (bw < 30) break;
        box b = at(fx, f.y + 5, bw, 26);
        if (finding) wcscpy(spot_add(v, b, B_BOX, i, ROLE_BUTTON, F(L"Remove %ls", W(bx[i])))->tip, L"Remove");   /* closed, a click anywhere but on the cross opens the results */
        round_box(v, b, 13, fg(finding && is_hot(v, B_BOX, i) ? 0.24f : 0.12f));
        if (c) circle(v, fx + 14, f.y + 18, 6, look_ink(c->l));
        text(v, at(fx + 8 + dot, b.y, bw - 14 - dot, 26), W(c ? c->label : bx[i]), 14, REGULAR, LEFT, fg(1));
        fx += bw + 6;
    }
    const wchar_t *cue = n ? L"" : L"Songs, artists, colors\u2026";
    float end = all - 12 - (any ? 28 : 0);
    bool typed = finding && !grows();
    const wchar_t *rest = query[0] ? W(query + boxed) : finding ? cue : L"";
    if (rest[0] && end - fx < 40 && text_width(rest, 16, REGULAR) > end - fx) rest = L"\u2026";
    if (!typed) text(v, at(fx, f.y, end - fx, GLASS), rest, 16, REGULAR, LEFT, fg(query[0] ? 1 : 0.5f));
    clip_pop(v);
    if (!finding) return;
    SendMessageW(edit, EM_SETCUEBANNER, TRUE, (LPARAM)cue);
    edit_place(v, at(typed ? fx : -3000, f.y + 7, fmaxf(end - fx, 20), 23));   /* it has the keyboard from the start, and comes into view when the glass is there */
}

void results_draw(view *v, float right, float top)
{
    float w = FIELD, x = fmaxf(right - w, 8), y = top + 4, wh = wheeled ? 304 : 0, foot = nhits && (!npicks || hue_at >= 0) ? 44 : 0;
    float begins = finding ? x : 1e9f;
    if (begins != field_x) { field_x = begins; go_on(); }
    bub_box = at(0, 0, 0, 0);
    if (!finding) return;
    float most = fmaxf(fminf(v->h_ - y - 70 - wh - foot, wheeled ? 240 : 500), 80);
    bub_list = at(x + 12, y + 12 + wh, w - 24, 1e5f);
    bub_tall = bubble_rows(v, x + 12, 0, w - 24, false);
    const wchar_t *say = bub_tall > 0 || wheeled ? NULL : lib && !lib->nfolders ? L"First, add your music folder in the Library." : query[0] ? L"Nothing found" : NULL;
    float lh = fminf(bub_tall, most), h = 12 + wh + (lh > 0 ? lh + 12 : say ? 34 : 0) + foot;
    if (h <= 12) return;
    box b = at(x, y, w, h);
    float hangs = eased(hangs_since);
    if (hangs < 1) { b.h *= hangs; go_on(); }   /* it comes down from the glass */
    if (b.h < 1) return;
    bub_box = b;
    shadow(v, b, 18, 16, 6, 0.4f);
    round_box(v, b, 18, solid(dark ? 0.1f : 0.12f));
    if (nhints && hints[0].l.known) round_box(v, b, 18, fade(look_ink(hints[hue_at < 0 ? 0 : hue_at].l), 0.25f));
    round_line(v, b, 18, 1, grey(1, dark ? 0.16f : 0.6f));
    spot_add(v, b, B_NOTHING, 0, ROLE_AREA, L"");
    clip_push(v, b);
    if (say) text(v, at(x + 26, y + 10, w - 40, 26), say, 14, REGULAR, LEFT, fg(0.6f));
    if (wheeled) wheel_draw(v, x + 16, y + 16, w - 32);
    if (foot) foot_draw(v, x + 16, y + h - foot, w - 32);
    if (lh > 0) {
        bub_list = at(x + 12, y + 12 + wh, w - 24, lh);
        clip_push(v, bub_list);
        bub_at = fminf(fmaxf(bub_at, 0), bub_tall - lh);
        bubble_rows(v, x + 12, bub_list.y - bub_at, w - 24, true);
        clip_pop(v);
        scroll_bar(v, at(x + w - 13, bub_list.y, 12, lh), &bub_at, bub_tall, B_SCROLL);
    }
    clip_pop(v);
}

/* ---- clicks ---- */

void covers_show_playing(void)
{
    const album *a = playing_album();
    if (!a) return;
    char id[2300];
    bool there = a == opened();
    float at_ = page_at;
    int pick = song_pick;
    snprintf(id, sizeof id, "%s", a->id);
    if (lo >= 0) { lo = -1; narrow(); }   /* a stretch or a search could hide it once you go back */
    if (query[0]) set_query("");
    covers_open(id);
    if (there) { page_at = at_; song_pick = pick; }
    bring = true;
}
static void to_library(const char *id_) { char id[2300]; snprintf(id, sizeof id, "%s", id_); search_open(false); if (!browsing) press_id(NULL, ID_PLAYER + 1, 0, false); covers_open(id); }
bool covers_only_twice(int id) { return id == C_PICTURES; }
bool covers_twice(bool second)   /* by the second click the album is open, or its cover on the way to the middle */
{
    int i = second ? find(clicked) : -1;
    clicked[0] = 0;
    if (i >= 0) play_album(&lib->s->a[i], 0);
    return i >= 0;
}
static void play_hits(int from, int to)   /* the songs that fit, of these albums: nothing can be added to Mix */
{
    search s = search_asked();
    int n = 0, most = 0;
    for (int i = from; i < to; i++) most += hits[i].a->n;
    song **all = malloc(((size_t)most + 1) * sizeof *all);
    map seen = { 0 };   /* an album and one of its songs may both be found */
    if (!all) return;
    for (int i = from; i < to; i++) for (int j = 0; j < hits[i].a->n; j++) {
        song *g = hits[i].a->songs[j];
        if (search_fits(&s, hits[i].a, j) && !map_at(&seen, g->path, false)) { map_at(&seen, g->path, true); all[n++] = g; }
    }
    search_open(false);
    play_songs(all, n, 0, PICKED);
    free(all); map_free(&seen);
}
void covers_click(view *v, int id, int arg, bool twice)
{
    (void)v;
    const album *o = opened(), *a = o ? o : here();
    switch (id) {
    case C_ORDER:
        if (twice && arg != GENRE_ && arg != FORMAT_) break;   /* its first click did it */
        if (arg == TEMPO_ && !away() && (sort_by == BY_TEMPO || sort_by == BY_KEY)) half = half == BY_KEY ? BY_TEMPO : BY_KEY;
        set_order(twice ? BY_BOTH : FIELDS_[arg]);
        break;
    case C_EDITIONS: editions = !editions; set_setting(L"editions", editions); library_editions(editions); break;   /* where you are stays: covers_news */
    case C_NAME: {   /* to its first album; if only a stretch shows that it isn't in, all of them again */
        if (twice || arg >= slab.nshelves) break;
        int k = slab.from[arg];
        if (lo >= 0 && shown[row_near(shown, nshown, k)] != k) { remember(); lo = -1; narrow(); }
        go(row_near(shown, nshown, k), true);
        break;
    }
    case C_COVER: if (twice) break; snprintf(clicked, sizeof clicked, "%s", row[shown[arg]]->id); if (arg == middle()) covers_open(row[shown[arg]]->id); else go(arg, true); break;
    case C_ARTIST: if (a) { char n[400]; snprintf(n, sizeof n, "%s", a->artist); covers_artist(n); } break;
    case C_CLEAR: remember(); lo = -1; narrow(); break;
    case C_SONG: if (a && arg < a->n) { if (twice) play_album(a, arg); song_pick = arg; } break;
    case C_PLAY: if (a) play_album(a, 0); break;
    case C_PICTURES: if (o) {
        float k = v ? v->dpi / 96 : 1;
        POINT p = { (LONG)((cover_shown.x + cover_shown.w + 12) * k), (LONG)(cover_shown.y * k) };
        ClientToScreen(win, &p);
        pictures_show(o, p);
    }
    break;
    case C_BACK: if (!twice) covers_open(NULL); break;
    case C_ODD: if (!twice && odd.says[0]) tidy_show_rest(odd.folder); break;
    case C_ODD_CLOSE: if (odd.says[0]) { set_setting(odd.closed, 1); odd.says[0] = 0; } break;
    case C_ADD: { char **p = NULL; int n = pick_paths(true, &p); for (int i = 0; i < n; i++) { library_add(p[i]); free(p[i]); } free(p); break; }
    case C_QUERY: set_query(""); break;
    case C_FLOW: case C_BESIDE: if (!twice && query[0]) set_query(""); break;
    case B_BOX: unbox(arg); break;
    case B_CLEAR: set_query(""); break;
    case B_HINT: if (arg < nhints) { char q[420]; strcpy(q, hints[arg].query); set_query(q); } break;
    case B_PLAIN: if (arg < nhints) { char q[16]; snprintf(q, sizeof q, "%.15s", hints[arg].label); hue_set(q, true); } break;
    case B_KEEP: if (hue_at >= 0) set_query(hints[hue_at].query); break;
    case B_ALL: play_hits(0, nhits); break;
    case B_HIT: if (arg < nhits) to_library(hits[arg].a->id); break;
    case B_PLUS: if (arg < nhits) play_hits(arg, arg + 1); break;
    }
    redraw();
}

static void follow(double x)   /* to where the bubble is held, between two covers too */
{
    double p = strip_place(&slab, x);
    go(lo < 0 ? p : row_near(shown, nshown, (int)floor(p + 0.5)), false);
}
void covers_drag(view *v, int phase, int id, int arg, float x0, float x, float y, bool moved)
{
    (void)arg;
    if (id == C_FLOW || id == C_COVER) {
        static double last_t;
        static float last_x, speed;
        if (phase == PRESS) { drag_from = where; last_x = x; last_t = now_s(); speed = 0; target = where; since = -9; }
        if (phase == MOVE && moved) {
            double t = now_s();
            if (t > last_t + 0.004) { speed = 0.6f * speed + 0.4f * (x - last_x) / (float)(t - last_t); last_x = x; last_t = t; }
            go(drag_from - (x - x0) / (side_now * 0.3), false);
        }
        if (phase == RELEASE && moved) { if (now_s() - last_t > 0.08) speed = 0; go(floor(where - speed * 0.2 / (side_now * 0.3) + 0.5), true); v->down_id = C_KEEP; }   /* it rolls on a little; and it was no click */
    }
    if (id == C_ORDER) {
        if (phase == MOVE && moved) order_held = x;
        if (phase == RELEASE && order_held >= 0) { int o = (int)((order_held - orders_x) / W_); order_held = -1; o = o < 0 ? 0 : o > LAST_ ? LAST_ : o; if (o != arg) set_order(FIELDS_[o]); }
        redraw();
    }
    if (id == C_STRIP && slab.n) {
        double p = fmin(fmax((x - strip_box.x - 12) / (strip_box.w - 24), 0), 1), p0 = fmin(fmax((x0 - strip_box.x - 12) / (strip_box.w - 24), 0), 1);
        if (phase == PRESS) gripped = x >= knob_a - 2 && x <= knob_z + 2 ? 1 : 2;
        if (phase == MOVE && (moved || gripped == 1) && x != x0) {
            roll = p;
            if (gripped == 2 && lo < 0) mark = p0;
            follow(p);
        }
        if (phase == RELEASE) {
            bool was = mark >= 0;
            mark = -1; roll = -1;
            if (gripped == 2 && moved && was) {   /* only this stretch */
                int a = (int)floor(strip_place(&slab, fmin(p, p0)) + 0.5), z = (int)floor(strip_place(&slab, fmax(p, p0)) + 0.5);
                remember();
                if (z > a) { lo = a; hi = z; }
                narrow();
            } else if (gripped == 2 && moved) { remember(); lo = -1; narrow(); }   /* drawn beside it again: all */
            else if (gripped == 2 || !moved) { if (fabsf(x - x0) < 5) follow(p); }
            gripped = 0;
            go(floor(where + 0.5), true);
        }
        redraw();
    }
    if (id == C_SCROLL) { if (opened()) scroll_drag(at(0, page_box.y, 14, page_box.h - 98), &page_at, page_tall - 98, y); else scroll_drag(songs_box, &songs_at, songs_tall, y); }
    if (id == B_WHEEL) { if (phase != RELEASE) wheel_drag(x, y); else if (hue[0]) hue_set(hue, true); }
    if (id == B_SCROLL) scroll_drag(bub_list, &bub_at, bub_tall, y);
}

void covers_lost(void)   /* the mouse was taken away before the button came up: nothing is held any more */
{
    gripped = 0; mark = roll = -1; order_held = -1;
    if (nshown && since < 0 && where != floor(where)) go(floor(where + 0.5), true);
}

bool covers_wheel(float x, float y, float n)
{
    static eta_momentum far_;   /* faster after 20 albums */
    if (x < 0) {   /* it came to rest, on a cover */
        roll = -1;
        if (nshown) go(floor(where + 0.5), true);
        return true;
    }
    if (finding && in_box(bub_box, x, y)) { bub_at -= n * 60; redraw(); return true; }
    if (!browsing) return false;
    if (opened()) { page_at -= n * 90; redraw(); return true; }
    if (!nshown) return true;
    if (in_box(songs_box, x, y) && songs_tall > songs_box.h) { songs_at -= n * 60; redraw(); return true; }
    if (in_box(strip_box, x, y)) {   /* over the slab the bubble moves */
        double at_ = roll >= 0 ? roll : strip_x(shown[middle()]);
        roll = fmin(fmax(at_ - n * 0.012, strip_x(shown[0])), strip_x(shown[nshown - 1]));
        follow(roll);
        SetTimer(win, 3, 120, NULL);
        return true;
    }
    if (n == floorf(n)) { go(floor((since > 0 ? target : where) - eta_scroll(&far_, n, now_s()) + 0.5), true); return true; }   /* a wheel with notches; two fingers move it freely */
    go(where - eta_scroll(&far_, n * 1.7, now_s()), false);
    SetTimer(win, 3, 120, NULL);
    return true;
}

bool covers_key(WPARAM k)
{
    const album *o = opened();
    double t = since > 0 ? target : where;
    if (o) {
        if (k == VK_ESCAPE || k == VK_BACK) { covers_open(NULL); return true; }
        int was = song_pick;
        if (k == VK_DOWN) song_pick = was + 1 < o->n ? was + 1 : o->n - 1;
        else if (k == VK_UP) song_pick = was > 0 ? was - 1 : 0;
        else if (k == VK_RETURN) { play_album(o, was < 0 ? 0 : was); return true; }
        else if (k == VK_NEXT || k == VK_PRIOR) { page_at += (k == VK_NEXT ? 1 : -1) * (page_box.h - 140); redraw(); return true; }
        else return false;
        reach(o, song_pick, page_box.h - 98);
        redraw();
        return true;
    }
    switch (k) {
    case VK_LEFT: go(floor(t + 0.5) - 1, true); return true;
    case VK_RIGHT: go(floor(t + 0.5) + 1, true); return true;
    case VK_PRIOR: go(floor(t + 0.5) - 8, true); return true;
    case VK_NEXT: go(floor(t + 0.5) + 8, true); return true;
    case VK_HOME: go(0, true); return true;
    case VK_END: go(nshown - 1, true); return true;
    case VK_RETURN: if (here()) covers_open(here()->id); return true;
    case VK_ESCAPE: if (query[0]) set_query(""); else if (lo >= 0) { remember(); lo = -1; narrow(); redraw(); } return true;
    }
    return false;
}
