/* What a song and its cover are like, worked out from their samples and pixels: format, tempo, key, colour. Part of LibraryCore.c.
 * SPDX-License-Identifier: MIT */
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define MANY(a) (sizeof(a) / sizeof *(a))

/* ---- formats ---- */

static void khz(int rate, char *out, size_t cap) { int n = (rate + 50) / 100; if (n % 10) snprintf(out, cap, "%d.%d kHz", n / 10, n % 10); else snprintf(out, cap, "%d kHz", n / 10); }
void eta_sound_label(eta_sound f, char *out, size_t cap)
{
    char k[24];
    khz(f.rate, k, sizeof k);
    if (f.bits == 1) {
        if (f.rate <= 0) snprintf(out, cap, "DSD"); else if (f.rate % 2822400 == 0) snprintf(out, cap, "DSD%d", f.rate / 44100); else snprintf(out, cap, "DSD %.3f MHz", f.rate / 1e6);
    } else if (!f.kind[0] || f.rate <= 0) out[0] = 0;
    else if (f.bits > 0) snprintf(out, cap, "%s / %d-bit", k, f.bits);
    else snprintf(out, cap, "%s %s", f.kind, k);
}
void eta_sound_section(eta_sound f, char *out, size_t cap)
{
    if (f.bits == 1) eta_sound_label(f, out, cap); else if (!f.kind[0] || f.rate <= 0) out[0] = 0; else if (!f.bits) snprintf(out, cap, "%s", f.kind); else khz(f.rate, out, cap);
}
void eta_sound_quality(eta_sound f, char *out, size_t cap)
{
    if (f.bits == 1) { eta_sound_label(f, out, cap); return; }
    snprintf(out, cap, "%s", !f.kind[0] || f.rate <= 0 ? "" : !f.bits ? "Other" : f.rate > 48000 || f.bits > 16 ? "Hi-Res" : f.bits == 16 && f.rate >= 44100 ? "CD" : "Other");
}
static const char *const KINDS[] = { "DSF", "DFF", "FLAC", "ALAC", "WAV", "AIFF", "CAF" };
double eta_sound_worth(eta_sound f)
{
    size_t i = 0;
    if (!f.bits) {   /* type by type, as they stand in sections: AAC, MP3 */
        double n = 0;
        const char *k = f.kind;
        for (int c = 0; c < 3 && f.kind[0]; c++) { n = n * 128 + 127 - (*k & 127); if (*k) k++; }
        return n * 4e6 + (f.rate > 0 && f.rate < 4000000 ? f.rate : 0);
    }
    while (i < MANY(KINDS) && strcmp(KINDS[i], f.kind)) i++;
    return (f.bits == 1 ? 2e13 : f.bits > 0 ? 1e13 : 0) + f.rate * 1e4 + (double)(MANY(KINDS) - i) * 100 + f.bits;
}
const float *eta_sound_tint(const char *n)
{
    static const struct { const char *name; float c[3]; } T[] = { { "44.1 kHz", { .90f, .28f, .21f } }, { "48 kHz", { .93f, .61f, .22f } }, { "88.2 kHz", { .92f, .86f, .27f } }, { "96 kHz", { .46f, .75f, .32f } },
        { "176.4 kHz", { .45f, .78f, .82f } }, { "192 kHz", { .29f, .45f, .76f } }, { "352.8 kHz", { .72f, .31f, .65f } }, { "384 kHz", { .52f, .41f, .73f } }, { "705.6 kHz", { .80f, .68f, .79f } }, { "768 kHz", { .80f, .68f, .79f } } };
    static const float DSD[] = { .86f, .87f, .87f };
    if (!strncmp(n, "DSD", 3)) return DSD;
    for (size_t i = 0; i < MANY(T); i++) if (!strcmp(T[i].name, n)) return T[i].c;
    return NULL;
}
static void bare(const char *s, char *out, size_t cap) { size_t n = 0; for (; *s && n + 1 < cap; s++) if (isalnum((unsigned char)*s) || (*s & 0x80)) out[n++] = (char)tolower((unsigned char)*s); out[n] = 0; }
/* The number in "44.1", "44.1k", "44.1 kHz", or in "44." while it is typed. False: something else, such as "3gp" */
static bool rated(const char *v, char out[8])
{
    size_t n = strspn(v, "0123456789.");
    const char *k = v + n;
    if (!digit(*v) || n > 7) return false;
    memcpy(out, v, n); out[n] = 0;
    if (out[n - 1] == '.') out[n - 1] = 0;
    while (*k == ' ') k++;
    for (const char *u = "khz"; *k && *u && tolower((unsigned char)*k) == *u; u++) k++;
    return !*k;
}
void eta_sound_rate(eta_sound f, char *out, size_t cap) { if (f.bits == 1 || !f.kind[0] || f.rate <= 0) out[0] = 0; else khz(f.rate, out, cap); }
bool eta_sound_fits(eta_sound f, const char *v)
{
    char q[40], b[40], w[100], r[8];
    if (rated(v, r)) {   /* a rate is exact: 48 isn't 384. Without its fraction too, as people say it: 44, 88, 176 */
        size_t n = strlen(r);
        eta_sound_rate(f, q, sizeof q);
        if (q[0] && (fabs(atof(r) * 1000 - f.rate) < 1 || (!strncmp(q, r, n) && (q[n] == ' ' || q[n] == '.')))) return true;
    }
    bare(v, w, sizeof w);
    eta_sound_quality(f, q, sizeof q); bare(q, b, sizeof b);
    if (!strncmp(b, w, strlen(w))) return true;
    bare(f.kind, b, sizeof b);
    return !strncmp(b, w, strlen(w));
}

bool eta_sound_suggests(const char *name, const char *typed)
{
    char a[40], b[100], r[8];
    if (digit(*name) && *typed) return rated(typed, r) && !strncmp(name, r, strlen(r));
    bare(name, a, sizeof a); bare(typed, b, sizeof b);
    return !strncmp(a, b, strlen(b));
}
bool eta_sound_typed(const char *w)
{
    static const char *const SHORT[] = { "cd", "44", "48", "88", "96" };
    for (size_t i = 0; i < MANY(SHORT); i++) if (!strcmp(SHORT[i], w)) return true;
    return strlen(w) >= 3;
}

double eta_sound_rank(const char *n)   /* what format: lists, high to low */
{
    if (digit(*n) && strstr(n, " kHz")) return 2 - atof(n) / 1e7;   /* rates after CD */
    static const char *const R[] = { "Hi-Res", "CD", "FLAC", "ALAC", "WAV", "AIFF", "CAF" };
    for (size_t i = 0; i < MANY(R); i++) if (!strcmp(R[i], n)) return (double)i;
    return strncmp(n, "DSD", 3) ? INFINITY : -(atof(n + 3) > 0 ? atof(n + 3) : 1);
}

/* ---- keys as DJs number them ---- */

const char *eta_key_name(int k, char *out) { int p = eta_key_place(k); snprintf(out, 4, "%u%c", (unsigned)(p / 2 + 1) % 100, p & 1 ? 'B' : 'A'); return out; }
const float *eta_key_tint(int k)
{
    static const float C[2][12][3] = {
        { { .71f, 1, .88f }, { .77f, 1, .74f }, { .82f, .97f, .66f }, { .88f, .89f, .65f }, { .96f, .77f, .67f }, { .99f, .69f, .72f }, { .96f, .68f, .80f }, { .89f, .68f, .91f }, { .82f, .69f, .98f }, { .76f, .77f, .99f }, { .71f, .90f, .99f }, { .69f, .99f, .98f } },
        { { .55f, 1, .82f }, { .63f, 1, .61f }, { .71f, .96f, .46f }, { .82f, .81f, .45f }, { .94f, .63f, .47f }, { .99f, .50f, .55f }, { .94f, .49f, .69f }, { .82f, .49f, .86f }, { .70f, .50f, .99f }, { .63f, .62f, 1 }, { .55f, .83f, .99f }, { .50f, .99f, .97f } } };
    int p = eta_key_place(k);
    return C[p & 1][p / 2];
}

/* ---- the cover ---- */

double eta_hue(const uint8_t *px, int n, int red)
{
    double weight[12] = { 0 }, hue[12] = { 0 };   /* twelve hues that start half a step early, so that red isn't split at zero */
    for (int k = 0; k < n; k++, px += 4) {
        double r = px[red] / 255.0, g = px[1] / 255.0, b = px[2 - red] / 255.0, top = fmax(r, fmax(g, b)), span = top - fmin(r, fmin(g, b));
        if (span <= 0.12) continue;
        double h = top == r ? (g - b) / span : top == g ? 2 + (b - r) / span : 4 + (r - g) / span, v = span * span / top;   /* the vivid parts decide: a red car, not its brown seats */
        h = fmod(h / 6 + 1 + 1.0 / 24, 1);
        weight[(int)(h * 12) % 12] += v; hue[(int)(h * 12) % 12] += h * v;
    }
    int i = 0;
    for (int k = 1; k < 12; k++) if (weight[k] > weight[i]) i = k;
    return weight[i] > 0 ? fmod(hue[i] / weight[i] - 1.0 / 24 + 1, 1) : -1;
}
void eta_look(const uint8_t *px, int red, eta_seen *out)
{
    enum { WIDE = 24, ROW = WIDE * 4 };
    double light = 0;
    int coloured = 0;
    for (int k = 0; k < WIDE * WIDE; k++) {
        const uint8_t *p = px + 4 * k;
        int hi = p[0] > p[1] ? p[0] : p[1], lo = p[0] < p[1] ? p[0] : p[1];
        if (p[2] > hi) hi = p[2];
        if (p[2] < lo) lo = p[2];
        light += (0.3 * p[red] + 0.59 * p[1] + 0.11 * p[2 - red]) / 255;
        coloured += hi - lo > 30;
    }
    out->hue = coloured * 6 < WIDE * WIDE ? -1 : eta_hue(px, WIDE * WIDE, red);   /* a white cover with a little gold text stands with the white ones */
    out->light = light / (WIDE * WIDE);
    for (int i = 0; i < 12 * 12; i++) for (int c = 0; c < 3; c++) {   /* the mean of 2 x 2 */
        const uint8_t *p = px + i / 12 * 2 * ROW + i % 12 * 8 + (c == 1 ? 1 : c ? 2 - red : red);
        out->small[3 * i + c] = (uint8_t)((p[0] + p[4] + p[ROW] + p[ROW + 4]) / 4);
    }
}

/* ---- tempo and key, from mono sound at 22050 Hz ---- */

enum { SPAN = 1024, HOP = 256, KEY_SPAN = 8192, KEY_HOP = 4096 };

/* tw: for each step of the transform the cosines of its angles, and `size` further on their sines: side by side, so that the compiler does several at once. */
static void fft(float *restrict re, float *restrict im, int size, const float *restrict tw)
{
    for (int i = 1, j = 0; i < size; i++) {
        int b = size >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j ^= b;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int h = 1; h < size; h *= 2) {
        const float *c = tw + h, *s = tw + size + h;
        for (int i = 0; i < size; i += 2 * h) {
            float *a = re + i, *b = a + h, *p = im + i, *q = p + h;
            for (int k = 0; k < h; k++) {
                float x = b[k] * c[k] + q[k] * s[k], y = q[k] * c[k] - b[k] * s[k];
                b[k] = a[k] - x; q[k] = p[k] - y; a[k] += x; p[k] += y;
            }
        }
    }
}

/* How loud pitches `from` to `from + wide` are in each frame. Two frames at a time, one as the real and one as the imaginary part. */
static bool spectra(const float *x, int size, int hop, int frames, int from, int wide, float *out)
{
    float *tw = malloc((size_t)size * 5 * sizeof *tw), *window = tw + 2 * size, *re = window + size, *im = re + size;
    if (!tw) return false;
    for (int h = 1; h < size; h *= 2) for (int k = 0; k < h; k++) { tw[h + k] = (float)cos(M_PI * k / h); tw[size + h + k] = (float)sin(M_PI * k / h); }
    for (int i = 0; i < size; i++) window[i] = (float)(0.5 - 0.5 * cos(2 * M_PI * i / size));
    for (int f = 0; f < frames; f += 2, out += 2 * wide) {
        const float *a = x + (size_t)f * (size_t)hop, *b = a + hop;
        bool two = f + 1 < frames;
        for (int i = 0; i < size; i++) { re[i] = a[i] * window[i]; im[i] = two ? b[i] * window[i] : 0; }
        fft(re, im, size, tw);
        for (int i = 0; i < wide; i++) {
            int k = from + i, l = (size - k) % size;
            float ar = re[k] + re[l], ai = im[k] - im[l], br = im[k] + im[l], bi = re[l] - re[k];
            out[i] = 0.5f * sqrtf(ar * ar + ai * ai);
            if (two) out[wide + i] = 0.5f * sqrtf(br * br + bi * bi);
        }
    }
    free(tw);
    return true;
}

int eta_frames(int n) { return n < SPAN ? 0 : (n - SPAN) / HOP; }

bool eta_starts(const float *x, int n, float *starts)
{
    enum { WIDE = SPAN / 2, SOME = 64 };   /* 64 frames at a time: they stay in the processor's cache */
    int frames = eta_frames(n);
    float peak = 0, last[WIDE] = { 0 }, *y = malloc(((SOME + 4) * HOP) * sizeof *y), *m = malloc((SOME + 1) * WIDE * sizeof *m);
    bool ok = y && m;
    for (int i = 0; i < n; i++) peak = fmaxf(peak, fabsf(x[i]));
    if (peak <= 1e-4f) ok = false;   /* silence */
    for (int f = 0; ok && f < frames; f += SOME) {
        int many = frames - f < SOME ? frames - f : SOME, len = (many - 1) * HOP + SPAN;
        for (int i = 0; i < len; i++) y[i] = x[(size_t)f * HOP + (size_t)i] / peak;   /* a quiet recording counts like a loud one */
        ok = spectra(y, SPAN, HOP, many, 0, WIDE, m);
        for (int k = 0; ok && k < many; k++) {
            float sum = 0;
            for (int i = 0; i < WIDE; i++) { float l = logf(1 + m[k * WIDE + i]), d = l - last[i]; sum += d > 0 ? d : 0; last[i] = l; }
            starts[f + k] = f + k ? sum : 0;
        }
    }
    free(y); free(m);
    return ok;
}

double eta_tempo(const float *in, int frames)
{
    if (frames <= 500) return 0;
    float *starts = malloc((size_t)frames * sizeof *starts);
    double fps = 22050.0 / HOP, best = 0, bpm = 0, mean = 0, same[400];
    int most_lag = (int)(4 * fps) + 2;
    if (!starts) return 0;
    for (int f = 0; f < frames; f++) mean += in[f] / frames;
    for (int f = 0; f < frames; f++) starts[f] = (float)(in[f] - mean);
    for (int lag = 0; lag <= most_lag; lag++) {
        double d = 0;
        for (int f = 0; f + lag < frames; f++) d += (double)starts[f] * starts[f + lag];
        same[lag] = d / (frames - lag);
    }
    free(starts);
    if (same[0] <= 45) return 0;   /* measured: a steady tone up to 23 (macOS's reader adds a little noise, another each time), the softest song 98 */
    for (double b = 60; b <= 200; b += 0.5) {   /* the beat is the distance at which the starts of the notes repeat best */
        double sum = 0;
        for (int k = 1; k <= 4; k++) { double l = fps * 60 / b * k, d = l - floor(l); sum += (same[(int)l] * (1 - d) + same[(int)l + 1] * d) / 4; }
        double e = log2(b / 120) / 0.8, score = sum * exp(-0.5 * e * e);   /* of a tempo, its half and its double: the one nearest to 120 */
        if (score > best) best = score, bpm = b;
    }
    return best > 0.08 * same[0] ? bpm : 0;
}

/* Which of the twelve notes sound how much, low and high apart, compared with what each key has.
 * Measured on 300 songs put together from Apple Loops whose key is known, from packs it wasn't fitted on: 65% right, 70% the right Camelot number.
 * ponytail: always its best guess, one key for the whole song; leave out the unsure ones if they ever annoy. */
int eta_key(const float *x, int n)
{
    /* From C on, for C major and C minor: below 52 (E3), then above. */
    static const double FITS[2][24] = {
        { 5.75, 1.04, -1.18, 0.48, -0.11, -0.87, 2.01, 1.27, -0.03, 1.34, -1.58, -3.35, 21.77, -20.63, -4.23, -22.01, 26.40, -11.02, -1.02, 25.80, -7.58, -14.43, 4.28, 1.99 },
        { 8.79, -3.94, -2.78, -1.89, -0.60, -3.77, 1.10, 1.86, -1.49, 0.39, -1.58, -0.84, 17.54, -13.01, 5.50, 15.48, -4.17, -7.30, -6.01, 17.46, -8.74, -21.64, 9.82, -4.25 } }, BIAS[] = { -1.475, 1.475 };
    const double step = 22050.0 / KEY_SPAN;
    const int low = (int)(50 / step), high = (int)(2100 / step), wide = high - low + 3, frames = (n - KEY_SPAN) / KEY_HOP;
    float peak = 0;
    for (int i = 0; i < n; i++) peak = fmaxf(peak, fabsf(x[i]));
    if (frames <= 20 || peak <= 1e-4f) return -1;
    float *m = malloc((size_t)(frames + 1) * (size_t)wide * sizeof *m);
    double top = 0, tx = 0, ty = 0, notes[2][12] = { { 0 } }, had[24];
    if (!m || !spectra(x, KEY_SPAN, KEY_HOP, frames, low - 1, wide, m)) { free(m); return -1; }   /* how loud each pitch from one below `low` to one above `high` is */
    for (int i = 0; i < frames * wide; i++) top = fmax(top, m[i]);
    double tuning = 0;
    for (int pass = 0; pass < 2; pass++) {   /* first how far from 440 Hz its A is, then the notes */
        for (int f = 0; f < frames; f++) {
            double now[2][12] = { 0 };
            for (int i = 1; i < wide - 1; i++) {
                double a = m[f * wide + i - 1], b = m[f * wide + i], c = m[f * wide + i + 1];
                if (b <= 0.004 * top || b <= a || b < c) continue;
                double pitch = 69 + 12 * log2((i + low - 1 + 0.5 * (a - c) / (a - 2 * b + c)) * step / 440), loud = sqrt(b);   /* between two bins, as MIDI counts */
                if (!pass) { tx += loud * cos(2 * M_PI * pitch); ty += loud * sin(2 * M_PI * pitch); continue; }
                double note = round(pitch - tuning), off = cos(M_PI * (pitch - tuning - note));
                now[note >= 52][((int)note % 12 + 12) % 12] += loud * off * off;
            }
            for (int b = 0; b < 2; b++) { double t = 0; for (int i = 0; i < 12; i++) t += now[b][i]; if (t > 0) for (int i = 0; i < 12; i++) notes[b][i] += now[b][i] / sqrt(t); }   /* a loud moment counts for less than it is loud */
        }
        if (!pass) tuning = atan2(ty, tx) / (2 * M_PI);
    }
    free(m);
    double sum = 0, best = -INFINITY;
    for (int b = 0; b < 2; b++) { double t = 0; for (int i = 0; i < 12; i++) t += notes[b][i]; sum += t; for (int i = 0; i < 12; i++) had[12 * b + i] = sqrt(notes[b][i] / fmax(t, 1e-9)); }
    if (sum <= 0) return -1;
    int key = -1;
    for (int k = 0; k < 24; k++) {
        double s = BIAS[k / 12];
        for (int i = 0; i < 24; i++) s += FITS[k / 12][i] * had[i / 12 * 12 + (i + k) % 12];
        if (s > best) best = s, key = k;
    }
    return key;
}

/* ---- the glow around the cover that plays ---- */

enum { GLOW_SIDE = 24 };
bool eta_glow_second(const uint8_t *px, int side, int row, int red, double *main, float *out)
{
    enum { BINS = 36 };
    double w[BINS] = { 0 }, sum[BINS][3] = { { 0 } }, vivid[12] = { 0 }, turn[12] = { 0 }, best = 0, step = (double)side / GLOW_SIDE;
    int at = -1, coloured = 0, n = GLOW_SIDE * GLOW_SIDE;
    for (int y = 0; y < GLOW_SIDE; y++) for (int x = 0; x < GLOW_SIDE; x++) {
        double c[3] = { 0 }, top = y * step, left = x * step;
        for (int j = (int)top; j < side && j < top + step - 1e-6; j++) for (int i = (int)left; i < side && i < left + step - 1e-6; i++) {   /* each pixel as far as it lies in this one */
            double part = (fmin(j + 1, top + step) - fmax(j, top)) * (fmin(i + 1, left + step) - fmax(i, left)) / (step * step);
            const uint8_t *q = px + j * row + 4 * i;
            c[0] += part * q[red]; c[1] += part * q[1]; c[2] += part * q[2 - red];
        }
        for (int i = 0; i < 3; i++) c[i] = floor(c[i] + 0.5) / 255;
        double hi = fmax(c[0], fmax(c[1], c[2])), span = hi - fmin(c[0], fmin(c[1], c[2]));
        coloured += span > 30.5 / 255;
        if (span <= 0.12) continue;
        double h = (hi == c[0] ? fmod((c[1] - c[2]) / span + 6, 6) : hi == c[1] ? (c[2] - c[0]) / span + 2 : (c[0] - c[1]) / span + 4) / 6, l = fmod(h + 1.0 / 24, 1);
        vivid[(int)(l * 12) % 12] += span * span / hi; turn[(int)(l * 12) % 12] += l * span * span / hi;
        if (span < 0.2) continue;   /* grey, or as good as that */
        int k = (int)(h * BINS) % BINS;
        w[k] += span;
        for (int i = 0; i < 3; i++) sum[k][i] += span * c[i];
    }
    if (*main > 1) {   /* as eta_look does */
        int k = 0;
        for (int i = 1; i < 12; i++) if (vivid[i] > vivid[k]) k = i;
        *main = coloured * 6 < n || vivid[k] <= 0 ? -1 : fmod(turn[k] / vivid[k] - 1.0 / 24 + 1, 1);
    }
    for (int k = 0; k < BINS; k++) {
        double far_ = fabs((k + 0.5) / BINS - *main), all = w[(k + BINS - 1) % BINS] + w[k] + w[(k + 1) % BINS];
        if (*main >= 0 && fmin(far_, 1 - far_) < 1 / 6.0) continue;
        if (all > best) { best = all; at = k; }
    }
    if (at < 0 || best / n < 0.006) return false;   /* 1.5 % of the cover in a colour of 0.4 */
    double m[3] = { 0 };
    for (int d = -1; d < 2; d++) for (int i = 0; i < 3; i++) m[i] += sum[(at + d + BINS) % BINS][i];
    double hi = fmax(m[0], fmax(m[1], m[2])), lo = fmin(m[0], fmin(m[1], m[2])), s = fmax((hi - lo) / hi, 0.65), v = fmax(hi / best, 0.8);
    for (int i = 0; i < 3; i++) out[i] = (float)(v * (1 - s * (hi - m[i]) / (hi - lo)));
    return true;
}

static float glow_light(const float c[3]) { return 0.2126f * powf(c[0], 2.2f) + 0.7152f * powf(c[1], 2.2f) + 0.0722f * powf(c[2], 2.2f); }
static void glow_mix(float c[3], const float to[3], float t) { for (int i = 0; i < 3; i++) c[i] += (to[i] - c[i]) * t; }
/* 0 to 1: how nearly c has the hue of what is behind it: from 60 degrees apart to 37. A background with hardly any colour has no hue. */
static float glow_alike(const float c[3], const float back[3])
{
    float m = (c[0] + c[1] + c[2]) / 3, n = (back[0] + back[1] + back[2]) / 3, cc = 1e-9f, bb = 1e-9f, cb = 0;
    for (int i = 0; i < 3; i++) { cc += (c[i] - m) * (c[i] - m); bb += (back[i] - n) * (back[i] - n); cb += (c[i] - m) * (back[i] - n); }
    return fmaxf(0, fminf((cb / sqrtf(cc * bb) - 0.5f) / 0.3f, 1)) * fminf(sqrtf(bb) / 0.1f, 1);
}
/* The other colour (NULL: none), else the inverse of the main hue (below 0: none), else white in dark and black in light mode; then a contrast of 3 to the background. */
void eta_glow_colour(double main, const float *second, const float *back, bool dark, float *out)
{
    const float end[3] = { dark, dark, dark };
    float c[3] = { end[0], end[1], end[2] };
    if (main >= 0) {
        for (int i = 0; i < 3; i++) { float k = fmodf(5 - 2 * (float)i + 6 * (float)main, 6); c[i] = 0.15f + 0.595f * fmaxf(0, fminf(fminf(k, 4 - k), 1)); }
        glow_mix(c, end, glow_alike(c, back));
    }
    if (second) {
        float s[3] = { second[0], second[1], second[2] };
        glow_mix(s, c, glow_alike(second, back));
        for (int i = 0; i < 3; i++) c[i] = s[i];
    }
    float l = glow_light(back) + 0.05f, least = dark ? l * 3 : l / 3, low = 0, high = 1;
    for (int i = 0; i < 16; i++) {   /* the least that will do */
        float t = i ? (low + high) / 2 : 0, m[3] = { c[0], c[1], c[2] };
        glow_mix(m, end, t);
        if (dark ? glow_light(m) + 0.05f >= least : glow_light(m) + 0.05f <= least) { high = t; if (!i) break; } else low = t;
    }
    glow_mix(c, end, high);
    for (int i = 0; i < 3; i++) out[i] = c[i];
}
