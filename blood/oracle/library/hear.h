/* The part of 2.8.1 that calculates, as Blood can call it. Included twice: P(tempo) is c_tempo with the system's cosines, logarithms and so on, and b_tempo with
 * Blood's in their place. SPDX-License-Identifier: MIT */
int P(starts)(const float *x, size_t n, float *out, size_t on) { (void)on; return eta_starts(x, (int)n, out); }
double P(tempo)(const float *x, size_t n) { return eta_tempo(x, (int)n); }
int P(key)(const float *x, size_t n) { return eta_key(x, (int)n); }
double P(hue)(const uint8_t *px, size_t n, int red) { return eta_hue(px, (int)(n / 4), red); }
void P(look)(const uint8_t *px, size_t n, int red, double *out, size_t on, uint8_t *small, size_t sn)
{
    eta_seen s;
    if (n < 24 * 24 * 4 || on < 2 || sn < sizeof s.small) abort();
    eta_look(px, red, &s);
    out[0] = s.hue; out[1] = s.light;
    memcpy(small, s.small, sizeof s.small);
}
int P(second)(const uint8_t *px, size_t n, int side, int row, int red, double *hue, size_t hn, float *out, size_t on) { (void)n; (void)hn; if (on < 3) abort(); return eta_glow_second(px, side, row, red, hue, out); }
/* colours: the second one, then what is behind */
void P(glow)(double hue, int second, const float *colours, size_t n, int dark, float *out, size_t on) { if (n < 6 || on < 3) abort(); eta_glow_colour(hue, second ? colours : NULL, colours + 3, dark != 0, out); }
