/* Crossfeed's drawings, from mac/App/Crossfeed.swift, which leads; that has them from BAE Sender (app/BAEPlayer.swift).
 * SPDX-License-Identifier: MPL-2.0
 *
 * All are pieces of coloured glass, in a room of 300 x 150. */
#include "app.h"
#include <math.h>

typedef struct { D2D1_POINT_2F p[33]; int n; float w; ink c; } piece;
typedef struct { piece all[20]; int n; } pieces;

static piece *put(pieces *s, float w, ink c) { piece *p = &s->all[s->n++]; p->n = 0; p->w = w; p->c = c; return p; }
static void to(piece *p, double x, double y) { p->p[p->n++] = (D2D1_POINT_2F){ (float)x, (float)y }; }
static void bar(pieces *s, double x, double y, double w, double h, ink c)   /* around x and y, its ends round */
{
    double thick = fmin(w, h), dx = fmax((w - thick) / 2, 0.01), dy = (h - thick) / 2;
    piece *p = put(s, (float)thick, c);
    to(p, x - dx, y - dy); to(p, x + dx, y + dy);
}
static void liquid(view *v, box b, pieces *s)
{
    enum { LAYERS = 16 };
    float k = b.w / 300, size = dark ? 17 : 6, down = dark ? 0 : 3, much = dark ? 0.3f : 0.2f;
    for (int i = 0; i < s->n; i++) for (int j = 0; j < s->all[i].n; j++) { D2D1_POINT_2F *p = &s->all[i].p[j]; p->x = b.x + p->x * k; p->y = b.y + p->y * k; }
    for (int i = 0; i < s->n; i++) {   /* the glow around them; in the light it is the shadow of coloured glass */
        piece q = s->all[i];
        for (int j = 0; j < q.n; j++) q.p[j].y += down;
        for (int l = 0; l < LAYERS; l++) stroke(v, q.p, q.n, q.w * k + 2 * size * (1 - (float)l / LAYERS), fade(q.c, much * 2 * (float)(l + 1) / (LAYERS * (LAYERS + 1))));
    }
    for (int i = 0; i < s->n; i++) glass_line(v, s->all[i].p, s->all[i].n, s->all[i].w * k, fade(s->all[i].c, dark ? 0.8f : 0.7f), k);
}

/* Where the sound sits: you at the front, the speakers, and the sound in layers behind them. Delay sets the width (through a 630 us head), amount and cutoff
 * how many layers: two for low, four for medium, six for strong. */
void stage_draw(view *v, box b, double db, double hz, double us, bool on, ink calm)
{
    const double RAD = 3.14159265358979 / 180;
    double e = pow(fmin(1, pow(10, -db / 20) / 0.6), 0.7), angle = asin(fmin(1, us / 630)) / RAD, sin_a = sin(fmax(angle, 6) * RAD), half = 132 * sin_a;
    double rows = fmax(1, 6 * pow(e, 2.7) * (0.6 + 0.4 * fmin(1, 700 / fmax(hz, 1)))), bow = 20 * pow(sin_a, 1.3), step = 15;   /* the last row fades in */
    double front = 122 - fmax(0, 122 - 18 - step * (rows - 1) - bow - 9) / 2;   /* a shallow stage is in the middle of its room */
    ink soft = fg(0.7f), tone = on ? calm : soft;
    pieces s = { .n = 0 };
    bar(&s, 150, front + 19, 13, 13, soft);   /* you */
    for (int side = -1; side <= 1; side += 2)
        bar(&s, 150 + side * half, front, 20, 10, us > 630 && on ? dark ? rgba(1, 0.62f, 0.04f, 1) : rgba(0.75f, 0.4f, 0, 1) : fg(on ? 0.85f : 0.5f));
    for (int r = 0; r < 6; r++) {
        double t = r / 5.0, seen = fmin(1, (rows - r - 0.3) / 0.7), wide_ = fmin(144, half * (1 + 0.15 * t)), y = front - 18 - step * r;
        if (seen <= 0) break;
        piece *p = put(&s, 8, fade(tone, (float)((1 - 0.65 * t) * seen)));
        for (int i = 0; i <= 32; i++) { double x = i / 16.0 - 1; to(p, 150 + wide_ * x, y - bow * (1 - x * x)); }
    }
    liquid(v, b, &s);
}

/* The sound of one side, the resistor it has to go through, and what is left of it on the other side. */
void resistor_draw(view *v, box b, double below, bool on, ink calm)
{
    static const double SOUND[] = { 0.5, 0.8, 0.6, 1, 0.7, 0.9, 0.6 };
    double y = 65, left = pow(10, -below / 40);   /* half as tall at -12 dB; nothing but dots: silence */
    float k = b.w / 300;
    ink soft = fg(0.7f), tone = on ? calm : soft;
    pieces s = { .n = 0 };
    for (int i = 0; i < (int)N(SOUND); i++) {
        bar(&s, 12 + i * 12, y, 7, 70 * SOUND[i], tone);
        bar(&s, 216 + i * 12, y, 7, fmax(7, 70 * SOUND[i] * left), fade(tone, (float)(0.35 + 0.65 * left)));
    }
    piece *p = put(&s, 5, fg(on ? 0.85f : 0.5f));
    to(p, 98, y); to(p, 112, y);
    for (int i = 0; i < 6; i++) to(p, 118 + i * 11, y + (i % 2 ? 14 : -14));
    to(p, 179, y); to(p, 200, y); to(p, 192, y - 8); to(p, 200, y); to(p, 192, y + 8);
    liquid(v, b, &s);
    const wchar_t *const T[] = { L"One side", L"Resistor", below < 0.05 ? L"Other side 0 dB" : F(L"Other side \u2212%d dB", (int)lround(below)) };
    static const float AT[] = { 48, 148, 246 };
    for (int i = 0; i < 3; i++) text(v, at(b.x + (AT[i] - 54) * k, b.y + (float)(y + 40) * k, 108 * k, 20 * k), T[i], 12, REGULAR, CENTRE, soft);
}

/* Arrows from both sides, and the sound where they meet: the more crossfeed, the more of it. A crossed circle for Off, sliders for Custom and a resistor, and the
 * same hand for the sliders' icons. Around x and y, in a room of 44 x 28. */
void glyph_draw(view *v, float x, float y, float w, glyph kind, ink c)
{
    float k = w / 44, thick = fmaxf(2, 1.4f / k) * k;
#define AT(a, b) { x + ((a) - 22) * k, y + ((b) - 14) * k }
#define LINE(...) do { D2D1_POINT_2F l_[] = { __VA_ARGS__ }; stroke(v, l_, (int)N(l_), thick, c); } while (0)
#define BAR(a, b, w_, h_) round_box(v, at(x + ((a) - 22) * k, y + ((b) - 14) * k, (w_) * k, (h_) * k), 99, c)
    if (kind >= G_LOW && kind <= G_STRONG) {
        int n = 2 * (kind - G_LOW) + 1;
        float half = (float)(n - 1) / 2;
        for (int i = 0; i < n; i++) { float off = (float)i - half, tall = 10 + 6 * half - 5 * fabsf(off); BAR(20.5f + off * 5, 14 - tall / 2, 3, tall); }
        for (int side = -1; side <= 1; side += 2) {
            float tip = 22 + (float)side * (half * 5 + 6), back = tip + (float)side * 3.6f;
            LINE(AT(22 + (float)side * 20, 14), AT(tip, 14)); LINE(AT(back, 10.4f), AT(tip, 14), AT(back, 17.6f));
        }
    } else if (kind == G_OFF) {
        ring(v, x, y, 9.5f * k + thick / 2, thick, c); LINE(AT(15.3f, 7.3f), AT(28.7f, 20.7f));
    } else if (kind == G_CUSTOM) {
        static const float KNOBS_AT[] = { 28, 15, 24 };
        for (int i = 0; i < 3; i++) { float a = KNOBS_AT[i], h = 5 + 9 * (float)i; LINE(AT(8, h), AT(a - 5, h)); LINE(AT(a + 5, h), AT(36, h)); BAR(a - 2, h - 4, 4, 8); }
    } else if (kind == G_AMOUNT || kind == G_CUTOFF) {
        static const float TALL[2][4] = { { 6, 11, 16, 22 }, { 22, 22, 14, 6 } };
        for (int i = 0; i < 4; i++) { float h = TALL[kind == G_CUTOFF][i]; BAR(9 + (float)i * 7.5f, 25 - h, 4, h); }
    } else if (kind == G_DELAY) {   /* here at once, there later */
        BAR(6, 3, 4, 22); BAR(34, 3, 4, 22);
        for (int i = 0; i < 3; i++) BAR(14.3f + (float)i * 6, 12.3f, 3.4f, 3.4f);
    } else if (kind == G_SOURCE) {
        BAR(5, 3, 4, 22); BAR(12, 8, 4, 12); LINE(AT(22, 14), AT(39, 14)); LINE(AT(33, 8), AT(39, 14), AT(33, 20));
    } else LINE(AT(4, 14), AT(9, 14), AT(12, 8.5f), AT(17, 19.5f), AT(22, 8.5f), AT(27, 19.5f), AT(32, 8.5f), AT(35, 14), AT(40, 14));
#undef AT
#undef LINE
#undef BAR
}
