/* See cd.h. SPDX-License-Identifier: MIT */
#include "cd.h"
#include <math.h>

/* As parts of the radius: a real one is 120 mm wide, with a hole of 15 and data from 46 on. */
static const float HOLE = 0.125f, RIDGE = 0.285f, METAL = 0.375f, DATA = 0.42f, END = 0.965f;

/* The colours of ETA Player's icon. */
static const float NAVY[] = { 0.115f, 0.098f, 0.29f }, VIOLET[] = { 0.40f, 0.314f, 0.90f }, LAVENDER[] = { 0.84f, 0.81f, 1 }, GOLD[] = { 0.95f, 0.776f, 0.353f }, ROSE[] = { 0.80f, 0.45f, 0.85f }, PLASTIC[] = { 0.93f, 0.91f, 1 };

static float clamp(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float mix(float a, float b, float t) { return a + (b - a) * t; }
static float step(float a, float b, float x) { x = clamp((x - a) / (b - a)); return x * x * (3 - 2 * x); }
static float lobe(float angle, float at, float sharp) { return powf(fabsf(cosf(angle - at)), sharp); }   /* light on both sides of the middle, as on a disc */
static float line(float r, float at, float wide) { float d = (r - at) / wide; return expf(-d * d); }

void cd_draw(uint8_t *px, int side, cd_layer which)
{
    float mid = (float)side / 2, R = mid * CD_PART, soft = 1 / R;   /* soft: a pixel, for smooth edges */
    for (int y = 0; y < side; y++) for (int x = 0; x < side; x++, px += 4) {
        float dx = ((float)x + 0.5f - mid) / R, dy = ((float)y + 0.5f - mid) / R, r = sqrtf(dx * dx + dy * dy), a = atan2f(dy, dx);
        float in = clamp((1 - r) / soft + 0.5f) * clamp((r - HOLE) / soft + 0.5f), c[3] = { 0, 0, 0 }, alpha = 0;
        if (which == CD_SHADOW) {   /* below it; none shows through the plastic */
            float s = sqrtf(dx * dx + (dy - 0.035f) * (dy - 0.035f));
            alpha = 0.34f * (1 - step(0.93f, 1.13f, s)) * step(METAL - soft, METAL + soft, r);
        } else if (which == CD_DISC) {
            float metal = step(METAL - soft, METAL + soft, r), data = step(DATA - 0.01f, DATA + 0.01f, r) * (1 - step(END - 0.006f, END + 0.006f, r));
            float broad = lobe(a, -0.9f, 3), peak = data * lobe(a, -0.9f, 26), thin = data * lobe(a, 0.42f - 0.25f * r, 30), flank = data * lobe(a, 0.8f - 0.25f * r, 22);
            for (int i = 0; i < 3; i++) {
                float v = mix(NAVY[i], VIOLET[i], 0.08f + 0.72f * broad);
                v = mix(v, LAVENDER[i], 0.62f * peak);
                v = mix(v, ROSE[i], 0.45f * flank);
                v = mix(v, GOLD[i], 0.8f * thin);
                c[i] = clamp(v - 0.06f * line(r, DATA, 0.006f) - 0.05f * line(r, END, 0.005f) + 0.07f * (1 - data) * metal);
            }
            float clear = 0.24f + 0.22f * line(r, RIDGE, 0.012f) + 0.2f * line(r, HOLE + 0.02f, 0.014f) + 0.12f * line(r, METAL - 0.015f, 0.012f);   /* the plastic in the middle */
            alpha = in * (clear + (1 - clear) * metal);
            for (int i = 0; i < 3; i++) c[i] = c[i] * metal + PLASTIC[i] * (1 - metal);
        } else {
            float top = clamp(0.5f - 0.5f * (dx * 0.35f + dy * 0.94f)), rim = line(r, 0.99f, 0.012f), hub = line(r, HOLE + 0.008f, 0.009f);
            float light = 0.20f * step(0.45f, 1, top) * step(METAL, METAL + 0.02f, r) + 0.75f * rim * step(0.5f, 0.95f, top) + 0.5f * hub * step(0.4f, 0.9f, 1 - top);
            float dark = 0.30f * rim * step(0.45f, 0.95f, 1 - top) + 0.28f * hub * top;
            alpha = in * clamp(light + dark);
            for (int i = 0; i < 3; i++) c[i] = light + dark > 0 ? light / (light + dark) : 0;
        }
        for (int i = 0; i < 3; i++) px[2 - i] = (uint8_t)(clamp(c[i]) * alpha * 255 + 0.5f);
        px[3] = (uint8_t)(alpha * 255 + 0.5f);
    }
}
