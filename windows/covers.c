/* The library: a row of covers to flick through, the slab of glass that is all of it, an album by itself, and the search bubble (the Mac's eta-library).
 * SPDX-License-Identifier: MIT */
#include "app.h"
#include <commctrl.h>

enum { C_ORDER = ID_COVERS, C_COVER, C_FLOW, C_ARTIST, C_STRIP, C_CLEAR, C_SONG, C_PLAY, C_BACK, C_KEEP, C_SCROLL, C_ADD, C_QUERY,
       B_NOTHING, B_BOX, B_CLEAR, B_HINT, B_HIT, B_PLUS, B_SCROLL };

news *lib;
const wchar_t *lib_doing;
char query[400];
HWND edit;
bool finding;

static album **row;      /* what the search finds, in order; album structs are lib's */
static int nrow, *shown, nshown;   /* shown: of the row the chosen stretch, or all of it */
static int lo = -1, hi;            /* the stretch */
static strip slab;
static double where, from, since = -9, target;   /* 2.5: between the third and the fourth cover */
static double drag_from, roll = -1;              /* roll: where the bubble is held on the slab */
static char middle_id[2300], open_id[2300], ask_id[2300];
static int song_pick = -1;
static float songs_at, page_at, page_tall, songs_tall;
static box strip_box, flow_box, songs_box, page_box;
static int gripped;      /* 1 the bubble, 2 beside it */
static double mark = -1;
static float side_now = 300;

static int find(const char *id) { return lib && id[0] ? shelf_find(lib->s, id) : -1; }
static int middle(void) { int i = (int)floor(where + 0.5); return i < 0 ? 0 : i >= nshown ? nshown - 1 : i; }
static const album *here(void) { return nshown ? row[shown[middle()]] : NULL; }
static const album *opened(void) { int i = find(open_id); return i < 0 ? NULL : &lib->s->a[i]; }
static void remember(void) { const album *a = here(); if (a) snprintf(middle_id, sizeof middle_id, "%s", a->id); }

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

static void narrow(void)
{
    free(shown);
    shown = calloc((size_t)nrow + 1, sizeof *shown);
    nshown = 0;
    for (int i = 0; shown && i < nrow; i++) if (lo < 0 || (i >= lo && i <= hi)) shown[nshown++] = i;
    where = target = 0; since = -9;
    for (int i = 0; i < nshown; i++) if (!strcmp(row[shown[i]]->id, middle_id)) where = target = i;   /* not found in this search: the first, and back to it afterwards */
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
    lo = -1;
    narrow();
    song_pick = -1;
    redraw();
}
static void hints_make(void);
void covers_news(news *n)
{
    news *old = lib;
    lib = n;
    int m = find(middle_id), o = find(open_id);   /* where you are stays, even if that album has just become part of another */
    if (m >= 0) snprintf(middle_id, sizeof middle_id, "%s", lib->s->a[m].id);
    if (o >= 0) snprintf(open_id, sizeof open_id, "%s", lib->s->a[o].id); else open_id[0] = 0;
    covers_sort();   /* before the old one goes: row points into it */
    news_free(old);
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
    else { snprintf(open_id, sizeof open_id, "%s", lib->s->a[i].id); strcpy(middle_id, open_id); narrow(); }
    page_at = 0; song_pick = -1;
    redraw();
}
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
    open_id[0] = 0;
    covers_sort();
    hints_make();
    return true;
}

/* The colour of the cover you stopped at, so that nothing flashes while you scroll. */
static look ground = { -1, 0.5, false };
ink covers_floor(void)
{
    static glide g;
    static char id[2300];
    static double at_since;
    const album *a = opened() ? opened() : here();
    if (a && strcmp(a->id, id)) { snprintf(id, sizeof id, "%s", a->id); at_since = now_s(); }
    if (a && (now_s() - at_since >= 0.3 || !g.set)) ground = a->l; else if (a) go_on();
    double h = ground.known ? ground.hue : -1;
    return glide_to(&g, hsv(h < 0 ? 0 : h, h < 0 ? 0 : dark ? 0.75 : 0.34, dark ? h < 0 ? 0.16 : 0.26 : 0.92), 0, 0.8);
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

static const wchar_t *const ORDERS[] = { L"Color", L"Tempo", L"Genre", L"Format" };
static float orders_x, order_held = -1;
bool covers_order(view *v, float x, float y)
{
    static glide_x gx, gw;
    enum { W_ = 68 };
    orders_x = x + 3;
    round_box(v, at(x, y, 4 * W_ + 6, 34), 17, fg(0.09f));
    bool both = sort_by == BY_BOTH && order_held < 0;
    float w = glide_place(&gw, both ? 2 * W_ : W_, 0.3), kx = glide_place(&gx, both ? 0 : (float)sort_by * W_, 0.3);
    if (order_held >= 0) { kx = fminf(fmaxf(order_held - orders_x - W_ / 2, 0), 3 * W_); gx.at = gx.from = gx.to = kx; }
    round_box(v, at(orders_x + kx, y + 3, w, 28), 14, dark ? grey(1, 0.24f) : grey(1, 1));
    for (int i = 0; i < 4; i++) {
        bool on = (int)sort_by == i || (sort_by == BY_BOTH && i < 2);
        spot *s = spot_add(v, at(orders_x + (float)i * W_, y + 3, W_, 28), C_ORDER, i, ROLE_RADIO, F(L"Sort by %ls", ORDERS[i]));
        s->on = on;
        if (i < 2) wcscpy(s->tip, L"Double-click to sort by color and tempo");
        text(v, s->b, ORDERS[i], 14, on ? SEMIBOLD : REGULAR, CENTRE, fg(1));
    }
    return true;
}
static void set_order(int o) { sort_by = (order)o; set_setting(L"order", o); remember(); covers_sort(); }

/* ---- the row of covers ---- */

static void plain_cover(view *v, const album *a, box b, float squeeze)   /* one without a picture: its name */
{
    fill(v, b, grey(0.24f, 1));
    if (b.w < 80 || squeeze < 0.9f) { icon(v, b.x + b.w / 2, b.y + b.h / 2, 0xEC4F, fminf(b.w, b.h) * 0.36f, grey(1, 0.7f)); return; }
    float h = para(NULL, 0, 0, b.w * 0.84f, W(a->title), b.h * 0.08f, SEMIBOLD, CENTRE, 3, fg(1));
    para(v, b.x + b.w * 0.08f, b.y + (b.h - h - b.h * 0.08f) / 2, b.w * 0.84f, W(a->title), b.h * 0.08f, SEMIBOLD, CENTRE, 3, grey(1, 1));
    para(v, b.x + b.w * 0.08f, b.y + (b.h + h) / 2 - b.h * 0.02f, b.w * 0.84f, W(a->artist), b.h * 0.055f, REGULAR, CENTRE, 2, grey(1, 0.7f));
}

/* One cover, `d` places from the middle, leaning away: upright slices, each a little shorter than the one before. */
static void cover_at(view *v, const album *a, int k, double d, float side, float mx, float my, ink floor_)
{
    float c = (float)fmin(fmax(d, -1), 1), size = side * (1 - 0.16f * fabsf(c)), x = mx + side * (c * 0.68f + ((float)d - c) * 0.24f);
    float tilt = still ? 0 : c * 62 * 3.14159265f / 180, cs = cosf(tilt), sn = sinf(tilt), deep = 0.45f;
    const song *s = a->songs[0];
    bool none;
    picture *p = cover(s->path, s->changed, fabs(d) < 2.5, &none);
    if (!p && fabs(d) < 2.5) p = cover(s->path, s->changed, false, &none);
    int n = fabsf(tilt) < 0.01f ? 1 : 36;
    float left = 1e9f, right = -1e9f, refl = size * 0.22f;
    float px[37], ph[37];
    for (int i = 0; i <= n; i++) {
        float u = (float)i / (float)n - 0.5f, z = 1 / (1 - deep * u * sn);   /* the edge towards the middle is the far one */
        px[i] = x + u * cs * size * z; ph[i] = size * z;
        left = fminf(left, px[i]); right = fmaxf(right, px[i]);
    }
    for (int i = 0; i < n; i++) {
        float h = (ph[i] + ph[i + 1]) / 2, y = my - h / 2, w = px[i + 1] - px[i];
        box b = at(px[i], y, w + (n > 1 ? 0.6f : 0), h);
        float ry = my + h / 2 + 2;
        if (p) {
            draw_strip(v, p, b, (float)i / (float)n, (float)(i + 1) / (float)n, false, 1);
        } else if (n == 1) plain_cover(v, a, b, 1); else fill(v, b, grey(0.24f, 1));
        box r = at(px[i], ry, w + (n > 1 ? 0.6f : 0), refl);
        fill(v, at(r.x, ry - 2, r.w, refl + 2), floor_);
        if (p) { clip_push(v, r); draw_strip(v, p, at(px[i], ry, r.w, h), (float)i / (float)n, (float)(i + 1) / (float)n, true, 0.28f); clip_pop(v); }
        round_down(v, r, 0, fade(floor_, 0.2f), floor_);
        if (fabsf(c) > 0.01f) fill(v, b, grey(0, 0.35f * fabsf(c)));   /* the light is on the middle one */
    }
    if (!p && n > 1) icon(v, (left + right) / 2, my, 0xEC4F, size * 0.2f, grey(1, 0.5f));
    spot *q = spot_add(v, at(left, my - size / 2, right - left, size), C_COVER, k, ROLE_AREA, F(L"%ls, %ls", W(a->title), W(a->artist)));
    if (fabs(d) < 0.5) { q->role = ROLE_BUTTON; swprintf(q->name, N(q->name), L"%.70ls, %.50ls, %d of %d", W(a->title), W(a->artist), k + 1, nshown); }
}

/* Genre, tempo, the cover's colour and year. */
static const wchar_t *facts(const album *a, wchar_t *out, size_t cap)
{
    wchar_t t[120];
    out[0] = 0;
#define ADD(...) do { swprintf(t, N(t), __VA_ARGS__); if (t[0]) swprintf(out + wcslen(out), cap - wcslen(out), L"%ls%ls", out[0] ? L" \u00b7 " : L"", t); } while (0)
    if (a->genre[0] || sort_by == BY_GENRE) ADD(L"%ls", a->genre[0] ? W(a->genre) : L"No genre");
    if (a->bpm > 0) ADD(L"%ls%d BPM", a->heard ? L"\u2248 " : L"", (int)(a->bpm + 0.5)); else ADD(L"No tempo");
    if (a->l.known) ADD(L"%ls", W(look_name(a->l)));
    if (a->year) ADD(L"%d", a->year);
#undef ADD
    return out;
}
static void facts_line(view *v, const album *a, box b, float size, int weight, int align)
{
    /* By tempo its key, then its sample rate and its cover, each with its colour. */
    struct { bool drop; ink c; wchar_t t[300]; } p[3];
    int n = 0;
    char k[4];
    const float *rate = sound_tint(a->section);
    if (sort_by == BY_TEMPO && a->key >= 0) { p[n].drop = true; p[n].c = tinted(key_tint(a->key)); swprintf(p[n++].t, 300, L"\u2248 %ls \u00b7", W(key_name(a->key, k))); }
    if (rate || sort_by == BY_FORMAT) {   /* by format all of it */
        p[n].drop = rate; if (rate) p[n].c = tinted(rate);
        bool kind = sort_by == BY_FORMAT && a->kind[0] && strcmp(a->section, "Other");
        swprintf(p[n++].t, 300, L"%ls%ls%ls \u00b7", W(sort_by != BY_FORMAT ? a->section : a->format[0] ? a->format : "No format"), kind ? L" \u00b7 " : L"", kind ? W(a->kind) : L"");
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
static int shelf_at(int k) { if (slab.nshelves > 1) for (int i = 0; i < slab.nshelves; i++) if (k >= slab.from[i] && k < slab.from[i + 1]) return i; return -1; }   /* the genre, format or 10 BPM that album is in */
static float knob_a, knob_z;
static void strip_draw(view *v, box b)
{
    enum { END = 12, S_ = 160 };
    strip_box = b;
    spot *sp = spot_add(v, b, C_STRIP, 0, ROLE_SLIDER, L"All albums");
    if (here()) swprintf(sp->name, N(sp->name), L"All albums: %d of %d", middle() + 1, nshown);
    box r = at(b.x, b.y + 5, b.w, 22);
    float room = b.w - 2 * END, mid = b.y + 16;
    /* Each album has the same share: by format in the colour of its sample rate, by tempo in that of its key, by colour and genre in that of its cover; by both, the main colour around each place. */
    static double hue[S_], clear[S_];
    bool keyed = false, each = sort_by == BY_COLOUR || sort_by == BY_GENRE, grey_ = true;
    for (int i = 0; i < nrow; i++) { keyed |= sort_by == BY_TEMPO && row[i]->key >= 0; grey_ &= !row[i]->l.known || row[i]->l.hue < 0; }
    if ((sort_by == BY_TEMPO && !keyed) || (sort_by == BY_BOTH && grey_)) each = true;   /* until the first key is heard; and when all are black, white or grey */
    if (sort_by == BY_BOTH && !each) strip_hues(&slab, row, S_, hue, clear);
    double a = -1, z = 2;
    int shelf_ = nshown ? shelf_at(shown[middle()]) : -1;
    int ml = lo, mh = hi;
    if (mark >= 0) { double e = roll >= 0 ? roll : mark; ml = (int)floor(strip_place(&slab, fmin(mark, e)) + 0.5); mh = (int)floor(strip_place(&slab, fmax(mark, e)) + 0.5); }
    if (ml >= 0) { a = strip_x(ml) - 0.5 / S_; z = strip_x(mh) + 0.5 / S_; }
    else if (shelf_ >= 0) { a = (double)slab.from[shelf_] / nrow; z = (double)slab.from[shelf_ + 1] / nrow; }
    D2D1_GRADIENT_STOP st[S_];
    int ns = each && nrow <= S_ ? nrow : S_;
    for (int i = 0; i < ns; i++) {
        double x = (i + 0.5) / ns, dim = x >= a && x <= z ? 1 : slab.nshelves ? 0.6 : 0.4, strong = 0.96;
        const album *m = row[ns == nrow ? i : strip_album(&slab, x)];
        ink c;
        if (each) c = glass(m->l);
        else if (sort_by == BY_BOTH) { c = glass((look){ hue[i], 0.6, true }); strong = 0.9 * clear[i] + 0.06; }
        else { const float *q = keyed ? m->key < 0 ? NULL : key_tint(m->key) : sound_tint(m->section); c = q ? tinted(q) : grey(0.45f, 1); }
        st[i] = (D2D1_GRADIENT_STOP){ (float)((END + x * room) / b.w), fade(c, (float)(strong * dim)) };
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
#define EDGE(k) ((k) <= 0 ? b.x : (k) >= slab.nshelves ? b.x + b.w : b.x + END + (float)slab.from[k] / (float)nrow * room)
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
        char n[200];
        const wchar_t *t = W(shelf_name(sort_by, m, n, sizeof n));
        float w = text_width(t, 13, SEMIBOLD) + 22, q = fminf(fmaxf(x, b.x + w / 2), b.x + b.w - w / 2);
        round_box(v, at(q - w / 2, mid + 18, w, 24), 12, solid(0.2f));
        text(v, at(q - w / 2, mid + 18, w, 24), t, 13, SEMIBOLD, CENTRE, fg(1));
    }
}

/* ---- songs ---- */

enum { HEAD = 34, HEAD_SMALL = 28 };   /* above each version, where the same songs are there in several formats */
static float heads(const album *a, int i, float tall) { int n = 0; if (a->nversions > 1) while (n < a->nversions && a->versions[n] <= i) n++; return tall * (float)n; }
static void head(view *v, const album *a, int i, float x, float y, float w, float tall)   /* over song i, if a version begins there */
{
    char l[60];
    bool starts = false;
    for (int k = 0; k < a->nversions; k++) starts |= a->versions[k] == i;
    if (a->nversions < 2 || !starts) return;
    sound f = a->songs[i]->f;
    sound_label(f, l, sizeof l);
    text(v, at(x, y - tall, w, tall), F(L"%ls%ls%ls", W(l), f.bits == 1 || !f.kind[0] ? L"" : L" \u00b7 ", f.bits == 1 ? L"" : W(f.kind)), 13, SEMIBOLD, LEFT, fg(0.6f));
}

static void song_row(view *v, const album *a, int i, box b, const search *s, bool any)
{
    const song *g = a->songs[i];
    bool fits = !any || search_fits(s, a, i), now = now_row >= 0 && !strcmp(tracks[now_row]->path, g->path);
    float f = fits ? 1 : 0.4f, r = b.x + b.w;
    wchar_t len[16] = L"";
    if (g->seconds > 0) mmss(g->seconds, len);
    spot_add(v, b, C_SONG, i, ROLE_ROW, F(L"%ls, %ls", W(g->title), W(g->artist)))->on = song_pick == i;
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

static void page(view *v, const album *a, box b, float below)
{
    search s = search_parse(query);
    bool any = some_fit(&s, a);
    page_box = b;
    page_tall = 262 + 42 * (float)a->n + heads(a, a->n, HEAD) + 52 + below;
    page_at = fminf(fmaxf(page_at, 0), fmaxf(page_tall - b.h, 0));
    clip_push(v, b);
    spot_add(v, b, C_BACK, 0, ROLE_AREA, L"");   /* a click beside the songs goes back to the covers */
    float y = b.y - page_at, x = 28 + 262, w = b.w - x - 28;
    if (y + 262 > b.y) {
        shadow(v, at(28, y + 16, 230, 230), 0, 14, 8, 0.35f);
        cover_box(v, a->songs[0]->path, a->songs[0]->changed, at(28, y + 16, 230, 230));
        spot_add(v, at(28, y + 16, 230, 230), C_KEEP, 0, ROLE_AREA, L"");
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

static void empty(view *v, box b, float below)
{
    float y = b.y + (b.h - below) / 2 - 80;
    bool none = lib && !lib->nfolders;
    if (!lib || (!none && !query[0] && lib_doing)) { text(v, at(0, y + 40, b.w, 30), lib_doing ? lib_doing : L"", 16, REGULAR, CENTRE, fg(0.6f)); return; }
    icon(v, b.w / 2, y + 20, query[0] && !none ? 0xE721 : 0xE93C, 42, fg(0.5f));
    text(v, at(0, y + 56, b.w, 34), none ? L"No music yet" : query[0] ? F(L"No results for \u201c%ls\u201d", W(query)) : L"No music found", 22, BOLD, CENTRE, fg(1));
    text(v, at(0, y + 92, b.w, 22), none ? L"Add the folder your music is in, on this PC or on a NAS." : query[0] ? L"Check the spelling or try something else." : L"The library reads FLAC, Apple Lossless, WAV, AIFF, DSF, DFF, MP3, AAC and WMA files.", 14, REGULAR, CENTRE, fg(0.6f));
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
    float songs = fminf(fmaxf((b.h - below) * 0.26f, 72), 190), flow = b.h - below - songs - 8 - 78 - 48;
    flow_box = at(0, b.y, b.w, flow);
    side_now = fminf(flow / 1.3f, b.w * 0.4f);
    ink fl = covers_floor();
    clip_push(v, flow_box);
    spot_add(v, flow_box, C_FLOW, 0, ROLE_AREA, L"");
    float my = b.y + flow / 2 - side_now * 0.1f;
    int z = (int)where + 11 < nshown ? (int)where + 11 : nshown, f = (int)where - 9 > 0 ? (int)where - 9 : 0, m = middle();
    for (int d = 12; d >= 0; d--)   /* the far ones first */
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            int i = m + sgn * d;
            if ((d || sgn > 0) && i >= f && i < z) cover_at(v, row[shown[i]], i, i - where, side_now, b.w / 2, my, fl);
        }
    clip_pop(v);
    float y = b.y + flow;
    text(v, at(28, y, b.w - 56, 30), W(a->title), 21, BOLD, CENTRE, fg(1));
    artist_name(v, a, at(28, y + 29, b.w - 56, 24), 17, CENTRE);
    facts_line(v, a, at(28, y + 54, b.w - 56, 20), 13, REGULAR, CENTRE);
    if (lo >= 0) {
        const wchar_t *t = F(L"%d of %d albums", nshown, nrow);
        float w = text_width(t, 13, REGULAR);
        text(v, at(28, y + 54, w + 4, 20), t, 13, REGULAR, LEFT, fg(0.6f));
        click_button(v, at(34 + w, y + 52, 24, 24), C_CLEAR, 0, L"Show all albums");
        icon(v, 46 + w, y + 64, 0xE711, 9, fg(0.7f));
    }
    y += 78 + 8;
    box st = at(28, y, b.w - 56, 34);
    y += 40;
    songs_box = at(0, y, b.w, songs);
    songs_tall = 30 * (float)a->n + heads(a, a->n, HEAD_SMALL) + 8;
    songs_at = fminf(fmaxf(songs_at, 0), fmaxf(songs_tall - songs, 0));
    clip_push(v, songs_box);
    search s = search_parse(query);
    bool any = some_fit(&s, a);
    for (int i = 0; i < a->n; i++) { float ry = y + 30 * (float)i + heads(a, i, HEAD_SMALL) - songs_at; head(v, a, i, 42, ry, b.w - 84, HEAD_SMALL); if (ry + 30 > y && ry < y + songs) song_row(v, a, i, at(42, ry, b.w - 84, 30), &s, any); }
    scroll_bar(v, at(b.w - 14, y, 14, songs), &songs_at, songs_tall, C_SCROLL);
    clip_pop(v);
    strip_draw(v, st);
    if (query[0] || lib_doing) {   /* what is searched for, and what the library does */
        const wchar_t *q = NULL;
        if (query[0]) { char c[400]; size_t k = 0; for (const char *p = query; *p; p++) if (!(*p == '=' && p > query + 1 && p[-1] == '"' && p[-2] == ':')) c[k++] = *p; c[k] = 0; q = W(c); }
        float w = 12 + (q ? fminf(text_width(q, 14, REGULAR), 260) + 60 : 0) + (lib_doing ? text_width(lib_doing, 13, REGULAR) + 14 : 0), x = 28 + 6;
        round_box(v, at(28, b.y + 4, w, 36), 18, solid(0.1f));
        if (q) {
            float qw = fminf(text_width(q, 14, REGULAR), 260);
            icon(v, x + 14, b.y + 22, 0xE721, 14, fg(1));
            text(v, at(x + 28, b.y + 4, qw + 2, 36), q, 14, REGULAR, LEFT, fg(1));
            click_button(v, at(x + 32 + qw, b.y + 10, 24, 24), C_QUERY, 0, L"Clear Search");
            icon(v, x + 44 + qw, b.y + 22, 0xE711, 10, fg(0.7f));
            x += qw + 60;
        }
        if (lib_doing) text(v, at(x + 6, b.y + 4, w, 36), lib_doing, 13, REGULAR, LEFT, fg(0.6f));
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
static WNDPROC edit_was;

static void hints_make(void)
{
    if (!finding || !lib) { nhits = nhints = 0; return; }
    search s = search_parse(query);
    nhints = search_hints(query, lib->s, sort_by, hints, N(hints));
    npicks = 0;
    for (int i = 0; i < nhints; i++) npicks += !hints[i].note[0];
    free(found); free(hits);
    found = NULL; hits = NULL; nhits = 0;
    int n = s.n ? search_row(&s, lib->s, BY_GENRE, &found) : 0, k = 0;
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
    if (msg == WM_KEYDOWN && wp == VK_RETURN) { if (npicks) set_query(hints[0].query); else if (nhits) { char id[2300]; snprintf(id, sizeof id, "%s", hits[0].a->id); search_open(false); covers_open(id); if (!browsing) press_id(NULL, ID_PLAYER + 1, 0, false); covers_open(id); } return 0; }
    if (msg == WM_KEYDOWN && wp == VK_BACK && boxed && !GetWindowTextLengthW(h)) { char b[8][120]; unbox(boxes_of(b) - 1); return 0; }
    if (msg == WM_CHAR && (wp == VK_RETURN || wp == VK_ESCAPE || wp == VK_TAB)) return 0;   /* no beep */
    return CallWindowProcW(edit_was, h, msg, wp, lp);
}
void search_open(bool on)
{
    if (on == finding) { if (on) SetFocus(edit); return; }
    finding = on;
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
    bool one = h->n == 1 && a->n > 1, there = true;
    for (int j = 0; there && j < a->n; j++) { search s = search_parse(query); if (search_fits(&s, a, j)) there = on_playlist(a->songs[j]); }
    const wchar_t *name = W(one ? a->songs[h->one]->title : a->title);
    const wchar_t *more = one ? F(L"%ls \u00b7 %ls", W(a->songs[h->one]->artist), W(a->title)) : h->n < a->n ? F(L"%ls \u00b7 %d of %d songs", W(a->artist), h->n, a->n) : F(L"%ls \u00b7 %d song%ls", W(a->artist), a->n, a->n == 1 ? L"" : L"s");
    wcscpy(spot_add(v, at(b.x, b.y, b.w - 44, b.h), B_HIT, i, ROLE_BUTTON, F(L"%ls, %ls", name, more))->tip, L"Show in the Library");
    if (is_hot(v, B_HIT, i)) round_box(v, at(b.x, b.y, b.w - 44, b.h), 8, fg(0.07f));
    cover_box(v, a->songs[0]->path, a->songs[0]->changed, at(b.x + 4, b.y + 5, 40, 40));
    text(v, at(b.x + 56, b.y + 5, b.w - 104, 20), name, 14, REGULAR, LEFT, fg(1));
    text(v, at(b.x + 56, b.y + 25, b.w - 104, 18), more, 13, REGULAR, LEFT, fg(0.6f));
    box p = at(b.x + b.w - 38, b.y + 10, 30, 30);
    if (there) { icon(v, p.x + 15, p.y + 15, 0xE73E, 13, fg(0.6f)); return; }
    round_box(v, p, 15, fg(0.1f));
    click_button(v, p, B_PLUS, i, L"Add to the playlist");
    icon(v, p.x + 15, p.y + 15, 0xE710, 13, fg(1));
}

static float bubble_rows(view *v, float x, float y, float w, bool draw)
{
    static const wchar_t ICONS[] = { 0xE790, 0xE8D6, 0xE787, 0xE916, 0xE720, 0xE9D9, 0xE77B, 0xE93C, 0xEC4F };
    box c = bub_list;
#define SEEN(tall_) (draw && y + (tall_) > c.y && y < c.y + c.h)
    for (int i = 0; i < nhints; i++) {
        const hint *h = &hints[i];
        float th = h->note[0] ? 50 : 36;
        if (SEEN(th)) {
            box b = at(x, y, w, th);
            spot_add(v, b, B_HINT, i, ROLE_BUTTON, F(L"%ls. %ls", W(h->label), W(h->note)));
            if (is_hot(v, B_HINT, i)) round_box(v, b, 8, fg(0.08f));
            if (h->l.known) { ink k = h->l.hue < 0 ? grey((float)h->l.light, 1) : hsv(h->l.hue, 0.7, 0.85); circle(v, x + 23, y + th / 2, 8, k); ring(v, x + 23, y + th / 2, 8, 1, fg(0.25f)); }
            else icon(v, x + 23, y + th / 2, ICONS[h->field >= 0 && h->field < (int)N(ICONS) ? h->field : 0], 17, fg(0.6f));
            text(v, at(x + 50, y + (h->note[0] ? 6 : 0), w - 150, h->note[0] ? 20 : th), W(h->label), 14, h->note[0] ? SEMIBOLD : REGULAR, LEFT, fg(1));
            if (h->note[0]) text(v, at(x + 50, y + 26, w - 60, 18), W(h->note), 13, REGULAR, LEFT, fg(0.6f));
            if (h->count) text(v, at(x + w - 110, y, 100, th), F(h->count == 1 ? L"1 album" : L"%d albums", h->count), 14, REGULAR, RIGHT, fg(0.6f));
        }
        y += th;
    }
    if (npicks) return y;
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

void search_draw(view *v, float right, float top)
{
    float w = 420, x = fmaxf(right - w, 8), y = top + 4, most = fminf(v->h_ - y - 110, 460);
    bub_list = at(x + 12, y + 68, w - 24, 1e5f);
    bub_tall = bubble_rows(v, x + 12, 0, w - 24, false);
    const wchar_t *say = bub_tall > 0 ? NULL : lib && !lib->nfolders ? L"Add your music folder in the Library first." : query[0] ? L"Nothing found" : NULL;
    float lh = fminf(bub_tall, most), h = 72 + (lh > 0 ? lh + 12 : say ? 34 : 0);
    box b = at(x, y, w, h);
    bub_box = b;
    shadow(v, b, 18, 16, 6, 0.4f);
    round_box(v, b, 18, solid(dark ? 0.1f : 0.12f));
    if (nhints && hints[0].l.known) round_box(v, b, 18, fade(hints[0].l.hue < 0 ? grey((float)hints[0].l.light, 1) : hsv(hints[0].l.hue, 0.7, 0.85), 0.25f));
    round_line(v, b, 18, 1, grey(1, dark ? 0.16f : 0.6f));
    spot_add(v, b, B_NOTHING, 0, ROLE_AREA, L"");
    box f = at(x + 16, y + 16, w - 32, 40);
    round_box(v, f, 20, mix(solid(dark ? 0.1f : 0.12f), fg(1), 0.08f));
    icon(v, f.x + 22, f.y + 20, 0xE721, 17, fg(1));
    float fx = f.x + 42;
    char bx[8][120];
    int n = boxes_of(bx);
    for (int i = 0; i < n; i++) {
        float bw = fminf(text_width(W(bx[i]), 14, REGULAR), 130) + 16;
        if (fx + bw > f.x + f.w - 90) { if (i < n - 1) continue; bw = fmaxf(f.x + f.w - 90 - fx, 40); }
        wcscpy(spot_add(v, at(fx, f.y + 7, bw, 26), B_BOX, i, ROLE_BUTTON, F(L"Remove %ls", W(bx[i])))->tip, L"Remove");
        round_box(v, at(fx, f.y + 7, bw, 26), 7, fg(is_hot(v, B_BOX, i) ? 0.24f : 0.14f));
        text(v, at(fx + 8, f.y + 7, bw - 14, 26), W(bx[i]), 14, REGULAR, LEFT, fg(1));
        fx += bw + 6;
    }
    float fr = f.x + f.w - 14;
    if (query[0]) { fr -= 24; click_button(v, at(fr, f.y + 8, 24, 24), B_CLEAR, 0, L"Clear Search"); icon(v, fr + 12, f.y + 20, 0xE711, 11, fg(0.7f)); fr -= 4; }
    float k = v->dpi / 96;
    static HFONT font;
    static float font_k;
    if (font_k != k) {
        if (font) DeleteObject(font);
        font = CreateFontW(-(int)(16 * k + 0.5f), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        font_k = k;
        SendMessageW(edit, WM_SETFONT, (WPARAM)font, FALSE);
    }
    SendMessageW(edit, EM_SETCUEBANNER, TRUE, (LPARAM)(n ? L"" : L"Songs, artists, colors\u2026"));
    RECT was, want = { (LONG)(fx * k), (LONG)((f.y + 9) * k), (LONG)(fr * k), (LONG)((f.y + 32) * k) };
    GetWindowRect(edit, &was);
    MapWindowPoints(NULL, win, (POINT *)&was, 2);
    if (memcmp(&was, &want, sizeof was)) SetWindowPos(edit, HWND_TOP, want.left, want.top, want.right - want.left, want.bottom - want.top, SWP_NOACTIVATE);
    if (say) text(v, at(x + 26, y + 64, w - 40, 26), say, 14, REGULAR, LEFT, fg(0.6f));
    if (lh <= 0) return;
    bub_list = at(x + 12, y + 68, w - 24, lh);
    clip_push(v, bub_list);
    bub_at = fminf(fmaxf(bub_at, 0), bub_tall - lh);
    bubble_rows(v, x + 12, bub_list.y - bub_at, w - 24, true);
    clip_pop(v);
    scroll_bar(v, at(x + w - 13, bub_list.y, 12, lh), &bub_at, bub_tall, B_SCROLL);
}

/* ---- clicks ---- */

static void to_library(const char *id_) { char id[2300]; snprintf(id, sizeof id, "%s", id_); search_open(false); if (!browsing) press_id(NULL, ID_PLAYER + 1, 0, false); covers_open(id); }
void covers_click(view *v, int id, int arg, bool twice)
{
    (void)v;
    const album *o = opened(), *a = o ? o : here();
    switch (id) {
    case C_ORDER: set_order(twice && arg < 2 ? BY_BOTH : arg); break;
    case C_COVER: if (twice) break; if (arg == middle()) covers_open(row[shown[arg]]->id); else go(arg, true); break;
    case C_ARTIST: if (a) { char n[400]; snprintf(n, sizeof n, "%s", a->artist); covers_artist(n); } break;
    case C_CLEAR: remember(); lo = -1; narrow(); break;
    case C_SONG: if (a && arg < a->n) { if (twice) play_album(a, arg); song_pick = arg; } break;
    case C_PLAY: if (a) play_album(a, 0); break;
    case C_BACK: if (!twice) covers_open(NULL); break;
    case C_ADD: { char **p = NULL; int n = pick_paths(true, &p); for (int i = 0; i < n; i++) { library_add(p[i]); free(p[i]); } free(p); break; }
    case C_QUERY: set_query(""); break;
    case B_BOX: unbox(arg); break;
    case B_CLEAR: set_query(""); break;
    case B_HINT: if (arg < nhints) { char q[420]; strcpy(q, hints[arg].query); set_query(q); } break;
    case B_HIT: if (arg < nhits) to_library(hits[arg].a->id); break;
    case B_PLUS: if (arg < nhits) {
        search s = search_parse(query);
        const album *h = hits[arg].a;
        for (int i = 0; i < h->n; i++) if (search_fits(&s, h, i) && !on_playlist(h->songs[i])) add_songs(&h->songs[i], 1);
        break;
    }
    }
    redraw();
}

static void follow(double x)   /* to where the bubble is held, between two covers too */
{
    double p = strip_place(&slab, x);
    if (lo < 0) { go(p, false); return; }
    int i = (int)floor(p + 0.5) - lo;
    go(i, false);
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
        if (phase == RELEASE && order_held >= 0) { int o = (int)((order_held - orders_x) / 68); order_held = -1; o = o < 0 ? 0 : o > 3 ? 3 : o; if (o != arg) set_order(o); }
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
    if (id == B_SCROLL) scroll_drag(bub_list, &bub_at, bub_tall, y);
}

bool covers_wheel(float x, float y, float n)
{
    static double w;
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
    if (n == floorf(n)) { go(floor((since > 0 ? target : where) + 0.5) - n, true); return true; }   /* a wheel with notches; two fingers move it freely */
    w = where - n * 1.7;
    go(w, false);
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
        float y = 262 + 42 * (float)song_pick + heads(o, song_pick, HEAD), see = page_box.h - 98;
        if (y < page_at) page_at = song_pick ? y : 0; else if (y + 42 > page_at + see) page_at = y + 42 - see;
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
