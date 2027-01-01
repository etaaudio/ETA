/* The converter for outputs that can't take a song, windows/convert.h: what it asks for, that tones stay as they are and no others come, and the dither.
 * SPDX-License-Identifier: MIT */
#include "../windows/convert.h"
#include "../windows/lossy.h"
#include <assert.h>
#include <stdio.h>
#define PI 3.14159265358979323846

static void put(uint8_t *b, eta_phys p, double v) { int n = (int)frame_bytes(p) / 2; int32_t y = (int32_t)lrint(v * (n == 2 ? 32768.0 : n == 3 ? 8388608.0 : 2147483648.0)); for (int k = 0; k < n; k++) b[k] = (uint8_t)((uint32_t)y >> 8 * k); }
static double value(const uint8_t *b, eta_phys q) { int n = (int)frame_bytes(q) / 2; uint32_t u = 0; for (int k = 0; k < n; k++) u |= (uint32_t)b[k] << (32 - 8 * n + 8 * k); return (int32_t)u / 2147483648.0; }

static double volume = 1;
/* A tone (left: f, right: silence or the same) through it, in pieces of odd sizes. */
static double *tone(eta_phys p, uint32_t in, eta_phys q, uint32_t out, double f, double level, uint32_t n)
{
    conv c;
    assert(conv_open(&c, p, in, q, out));
    double *y = malloc(n * sizeof *y);
    uint8_t *o = malloc(CONV_PIECE * 8);
    uint64_t from = 0;
    for (uint32_t at = 0, k = 1; at < n; k = k * 7 % 509 + 1) {
        uint32_t m = k < n - at ? k : n - at, need = conv_need(&c, m), b = frame_bytes(p) / 2;
        for (uint32_t i = 0; i < need; i++, from++) { put(c.raw + 2 * b * i, p, level * sin(2 * PI * f * (double)from / in)); put(c.raw + 2 * b * i + b, p, 0); }
        conv_run(&c, c.raw, need, o, m, volume);
        for (uint32_t i = 0; i < m; i++) y[at + i] = value(o + i * frame_bytes(q), q);
        at += m;
    }
    conv_close(&c);
    free(o);
    return y;
}
/* How loud f is in y, its start put aside; *rest: all else. */
static double loud(const double *y, uint32_t n, double f, uint32_t rate, double *rest)
{
    double s = 0, c = 0, e = 0, ss = 0, cc = 0, sc = 0;
    for (uint32_t i = n / 4; i < n; i++) { double a = sin(2 * PI * f * i / rate), b = cos(2 * PI * f * i / rate); s += y[i] * a; c += y[i] * b; ss += a * a; cc += b * b; sc += a * b; }
    double d = ss * cc - sc * sc, A = (s * cc - c * sc) / d, B = (c * ss - s * sc) / d;
    for (uint32_t i = n / 4; i < n; i++) { double r = y[i] - A * sin(2 * PI * f * i / rate) - B * cos(2 * PI * f * i / rate); e += r * r; }
    if (rest) *rest = sqrt(2 * e / (n - n / 4));
    return hypot(A, B);
}
static double db(double x) { return 20 * log10(x + 1e-30); }

static uint32_t best(uint32_t song, const uint32_t *has, bool deep, bool from_lossy, eta_phys *q)   /* what an output with these rates gets */
{
    uint32_t r;
    for (int i = 0; conv_try(song, from_lossy, i, q, &r); i++) for (const uint32_t *h = has; *h; h++) if (*h == r && (deep || *q == ETA_PHYS_S16)) return r;
    return 0;
}

/* The ETA Filter add-on, through the converter */
static double *filtered(eta_phys p, uint32_t rate, const double *x, uint32_t n, bool on)   /* x through the converter at its own rate, into 24 bits */
{
    conv c;
    uint8_t o[CONV_PIECE * 6];
    double *y = malloc(n * sizeof *y);
    uint32_t b = frame_bytes(p) / 2;
    assert(conv_open(&c, p, rate, ETA_PHYS_S24_3, rate));
    c.filter.on = on;
    for (uint32_t at = 0; at < n; at += CONV_PIECE) {
        uint32_t m = n - at < CONV_PIECE ? n - at : CONV_PIECE;
        for (uint32_t i = 0; i < 2 * m; i++) {
            if (p == ETA_PHYS_S24_4) { put(c.raw + 4 * i, ETA_PHYS_S24_3, x[at + i / 2]); c.raw[4 * i + 3] = c.raw[4 * i + 2] & 0x80 ? 255 : 0; }
            else put(c.raw + b * i, p, x[at + i / 2]);
        }
        conv_run(&c, c.raw, conv_need(&c, m), o, m, 1);
        for (uint32_t i = 0; i < m; i++) { y[at + i] = value(o + 6 * i, ETA_PHYS_S24_3); assert(on == false || fabs(y[at + i] - value(o + 6 * i + 3, ETA_PHYS_S24_3)) < 5e-7); }   /* both sides, but for the dither */
    }
    conv_close(&c);
    return y;
}
/* The ETA Filter add-on, through the loader (windows/eta_filter_load.h). The processing is in the private add-on, and so are the tests of it.
 * Here: without the add-on nothing of the filter runs; one that isn't right isn't loaded; and with one that is, the filter runs, is switched without clicks, and never clips.
 * tests/eta_filter.sh gives ETA_FILTER_TEST_ADDON: a folder with an add-on, ETA_FILTER_TEST_SIGNER: the SHA-256 fingerprint (hex) of the certificate to trust, else ETA's,
 * and ETA_FILTER_TEST_BAD: what the loader has to say to it, if it must not be loaded. ETA_FILTER_TEST_FROM: only which one of the players' own two folders
 * is taken: a part of the path of the library that has to be loaded, or empty: none. */
static void versions_test(void)
{
    static const char *const UP[] = { "0.0.9", "0.1.0-1", "0.1.0-alpha", "0.1.0-beta", "0.1.0-beta.1", "0.1.0-beta.2", "0.1.0-beta.10", "0.1.0-rc.1", "0.1.0", "0.1.1", "0.2.0-beta.1", "0.10.0", "1.0.0" };
    static const char *const NOT[] = { "", "1", "1.2", "1.2.", "1.2.3.4", "v1.2.3", "1.2.3-", "1.2.3-a.", "1.2.3-a b", "1.2.3-a-b", "1.2.3 ", "1.2.x", "beta" };
    for (int i = 0; i < (int)(sizeof UP / sizeof *UP); i++) {
        assert(version_ok(UP[i]));
        for (int k = 0; k < (int)(sizeof UP / sizeof *UP); k++) { int c = version_cmp(UP[i], UP[k]); assert(i < k ? c < 0 : i > k ? c > 0 : !c); }
    }
    for (size_t i = 0; i < sizeof NOT / sizeof *NOT; i++) assert(!version_ok(NOT[i]));
    assert(!version_cmp("0.01.0", "0.1.0"));
    puts("ok   add-ons: which version is the older one");
}
#if defined _WIN32 || defined __APPLE__
static addon_signer signer(const char *hex)
{
    addon_signer by = { { 0 }, NULL };
    for (int i = 0; hex && i < 32; i++) { unsigned v; assert(sscanf(hex + 2 * i, "%2x", &v) == 1); by.sha256[i] = (uint8_t)v; }
    return by;
}
static int which_test(const char *from, const char *want)
{
    addon_signer by = signer(getenv("ETA_FILTER_TEST_SIGNER"));
    char at[3 * 1024] = "none";
    const char *bad = eta_filter_load(NULL, &by);
    if (!bad) {
#ifdef _WIN32
        wchar_t w[1024];
        assert(GetModuleFileNameW(FILTER_LIB.lib, w, 1024));
        utf8(w, at, sizeof at);
#else
        Dl_info i;
        void *f;
        memcpy(&f, &FILTER_LIB.api, sizeof f);
        assert(dladdr(f, &i));
        snprintf(at, sizeof at, "%s", i.dli_fname);
#endif
    }
    printf("loaded: %s. %s\n", at, bad ? bad : "");
    return !(*from ? !bad && strstr(at, from) && !filter_runs(FILTER_AUTO) && !filter_runs(FILTER_OFF) && filter_runs(FILTER_ON) :   /* whichever it is: off until it is switched on */
              bad && want && strstr(bad, want) && !eta_filter_installed());
}
#endif
static void eta_filter_loaded_test(void);
static void eta_filter_test(void)
{
    const double most = 8388607 / 8388608.0;
    enum { N = 44100 };
    static double noise[N];
    uint32_t r = 1, other = 0;
    for (int i = 0; i < N; i++) noise[i] = (double)((int32_t)((r = r * 1664525 + 1013904223) >> 8) - 8388608) / 8388608;

    /* a lossy song at its own rate gets dither, a lossless one stays as it was */
    double *y = filtered(ETA_PHYS_S24_3, N, noise, N, false);
    for (int i = 0; i < N; i++) assert(y[i] == noise[i]);
    free(y);
    y = filtered(ETA_PHYS_S24_4, N, noise, N, false);
    for (int i = 0; i < N; i++) { if (i && noise[i] < most) assert(fabs(y[i] - noise[i]) < 1.5 / 8388608); other += y[i] != noise[i]; }
    assert(other > N / 10);
    free(y);
    puts("ok   lossy songs at their own rate get dither; lossless ones stay as they were");

    assert(!filter_runs(FILTER_AUTO) && !filter_runs(FILTER_ON));
    y = filtered(ETA_PHYS_S24_3, N, noise, N, true);
    for (int i = 0; i < N; i++) assert(y[i] == noise[i]);   /* asked for, but not installed: as it was */
    free(y);
    puts("ok   ETA Filter: not installed, nothing of it runs and the sound stays as it was");

    const char *dir = getenv("ETA_FILTER_TEST_ADDON"), *hex = getenv("ETA_FILTER_TEST_SIGNER"), *want = getenv("ETA_FILTER_TEST_BAD");
    if (!dir) return;
#if defined _WIN32 || defined __APPLE__
    addon_signer by = signer(hex);
    const char *bad = eta_filter_load(dir, hex ? &by : NULL);
    if (bad) printf("     %s: %s\n", dir, bad);
    fflush(stdout);   /* an assertion that fails would lose it on Windows */
    assert(want ? bad && strstr(bad, want) && !eta_filter_installed() && !filter_runs(FILTER_ON) : !bad && eta_filter_installed());
    if (!bad) eta_filter_loaded_test();
#else
    (void)hex; (void)want; (void)eta_filter_loaded_test;   /* no add-ons here */
#endif
}
static void eta_filter_loaded_test(void)
{
    assert(!filter_runs(FILTER_AUTO) && filter_runs(FILTER_ON) && !filter_runs(FILTER_OFF));
    puts("ok   ETA Filter: there, and off until the user switches it on");
    const double most = 8388607 / 8388608.0;
    static const uint32_t RATES[] = { 44100, 48000, 96000, 192000, 384000 };
    for (size_t k = 0; k < sizeof RATES / sizeof *RATES; k++) {
        uint32_t rate = RATES[k], n = 2 * rate;
        double *x = malloc(n * sizeof *x), top = 0, low = 0;
        for (uint32_t t = 0; t < n; t++) x[t] = most * sin(2 * PI * 30 * t / rate);
        double *y = filtered(ETA_PHYS_S24_3, rate, x, n, true);
        for (uint32_t t = rate / 2; t < n; t++) top = fmax(top, fabs(y[t]));
        free(y);
        for (uint32_t t = 0; t < n; t++) x[t] = (t / (rate / 60) % 2 ? most : -most);   /* a square wave: steep edges */
        y = filtered(ETA_PHYS_S24_3, rate, x, n, true);
        for (uint32_t t = 0; t < n; t++) low = fmax(low, fabs(y[t]));
        free(y); free(x);
        printf("     ETA Filter, %6u Hz: full-scale 30 Hz peaks at %.2f dB, a full-scale square wave at %.2f dB\n", rate, db(top), db(low));
        assert(top < most && low < most && top > 0.5);
    }
    puts("ok   ETA Filter: loaded from the add-on, and full-scale sound doesn't clip");

    conv c;
    uint8_t o[CONV_PIECE * 6];
    assert(conv_open(&c, ETA_PHYS_S24_3, 48000, ETA_PHYS_S24_3, 48000));
    double was = 0, jump = 0, top = 0, top_on = 0;
    for (int turn = 0; turn < 30; turn++) {
        c.filter.on = turn >= 5 && turn < 15;
        for (uint32_t i = 0; i < CONV_PIECE; i++) { double v = 0.5 * sin(2 * PI * 30 * (turn * CONV_PIECE + i) / 48000.0); put(c.raw + 6 * i, ETA_PHYS_S24_3, v); put(c.raw + 6 * i + 3, ETA_PHYS_S24_3, v); }
        conv_run(&c, c.raw, conv_need(&c, CONV_PIECE), o, CONV_PIECE, 1);
        for (uint32_t i = 0; i < CONV_PIECE; i++) { double now = value(o + 6 * i, ETA_PHYS_S24_3); if (turn || i) jump = fmax(jump, fabs(now - was)); was = now; top = fmax(top, fabs(now)); if (turn >= 8 && turn < 15) top_on = fmax(top_on, fabs(now)); }
    }
    conv_close(&c);
    printf("     ETA Filter: largest step %.4f, peak %.3f, peak while on %.3f\n", jump, top, top_on);
    assert(jump < 0.01 && top_on > 0.2 && top_on < 0.45);   /* quieter, which makes room for the bass */
    puts("ok   ETA Filter: no click when it is switched, and off again every sample as it was");
}

int main(void)
{
#if defined _WIN32 || defined __APPLE__
    if (getenv("ETA_FILTER_TEST_FROM")) return which_test(getenv("ETA_FILTER_TEST_FROM"), getenv("ETA_FILTER_TEST_BAD"));
#endif
    versions_test();
    eta_filter_test();
    eta_phys q;
    const uint32_t both[] = { 44100, 48000, 0 }, usb[] = { 44100, 48000, 88200, 96000, 0 }, tv[] = { 48000, 96000, 192000, 0 }, old[] = { 8000, 0 };
    assert(best(96000, both, true, false, &q) == 48000 && q == ETA_PHYS_S24_3 && best(96000, both, false, false, &q) == 48000 && q == ETA_PHYS_S16);
    assert(best(88200, both, true, false, &q) == 44100 && best(192000, usb, true, false, &q) == 96000 && best(176400, usb, true, false, &q) == 88200 && best(352800, both, true, false, &q) == 44100);
    assert(best(44100, tv, true, false, &q) == 48000 && best(88200, tv, true, false, &q) == 96000 && best(176400, tv, true, false, &q) == 192000 && best(22050, both, true, false, &q) == 44100);
    assert(best(44100, both, false, false, &q) == 44100 && q == ETA_PHYS_S16 && !best(44100, old, true, false, &q));
    const uint32_t gaps[] = { 44100, 48000, 96000, 0 }, wide[] = { 44100, 88200, 192000, 0 }, only48[] = { 48000, 96000, 0 };   /* above the output's highest: down, in its own kind */
    assert(best(176400, gaps, true, false, &q) == 44100 && best(352800, wide, true, false, &q) == 88200 && best(384000, wide, true, false, &q) == 192000 && best(192000, gaps, true, false, &q) == 96000);
    assert(best(705600, gaps, false, false, &q) == 44100 && q == ETA_PHYS_S16 && best(176400, only48, true, false, &q) == 96000);   /* the other kind if it has nothing else */

    /* a lossy song: four times its rate, or the highest multiple below; else like any other. A lossless one never */
    const uint32_t all[] = { 32000, 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000, 705600, 768000, 0 };
    assert(best(44100, all, true, true, &q) == 176400 && q == ETA_PHYS_S24_3 && best(48000, all, true, true, &q) == 192000 && best(32000, all, true, true, &q) == 96000 && best(22050, all, true, true, &q) == 88200);
    assert(best(44100, usb, true, true, &q) == 88200 && best(48000, usb, true, true, &q) == 96000 && best(44100, both, true, true, &q) == 44100 && best(44100, tv, true, true, &q) == 48000 && best(96000, all, true, true, &q) == 384000);
    assert(best(44100, all, true, false, &q) == 44100 && best(48000, all, true, false, &q) == 48000);
    {
        eta_phys lq; uint32_t lr; bool ld;
        assert(conv_try_as(64, 44100, true, 0, &lq, &lr, &ld) && ld && conv_try_as(0, 44100, true, 0, &lq, &lr, &ld) && !ld && lr == 176400);   /* DSD if the user chose that */
    }
    puts("ok   convert: lossy songs at four times their rate, lossless ones at their own");

    /* one click in the middle of silence, in the format lossy songs come in: what comes out is the same forwards and backwards (linear phase), and as much on each of the four places */
    for (int k = 0; k < 2; k++) {
        enum { N = 4096, AT = 500 };
        uint32_t in = k ? 48000 : 44100, from = 0, mid = 0;
        static double y[N];
        double top = 0, odd = 0, before = 0, sum[4] = { 0 };
        conv c;
        assert(conv_open(&c, ETA_PHYS_S24_4, in, ETA_PHYS_S24_3, 4 * in) && c.l == 4 && c.m == 1 && !c.whole);
        for (uint32_t at = 0; at < N; at += CONV_PIECE) {
            uint8_t o[CONV_PIECE * 6];
            uint32_t need = conv_need(&c, CONV_PIECE);
            memset(c.raw, 0, 8 * (size_t)need);
            for (uint32_t i = 0; i < need; i++, from++) if (from == AT) c.raw[8 * i + 2] = 0x40;   /* half of full scale */
            conv_run(&c, c.raw, need, o, CONV_PIECE, 1);
            for (uint32_t i = 0; i < CONV_PIECE; i++) y[at + i] = value(o + 6 * i, ETA_PHYS_S24_3);
        }
        for (uint32_t i = 0; i < N; i++) { if (fabs(y[i]) > top) { top = fabs(y[i]); mid = i; } sum[i % 4] += y[i]; }
        for (uint32_t i = 1; i < 400; i++) { odd = fmax(odd, fabs(y[mid + i] - y[mid - i])); before = fmax(before, i > 20 ? fabs(y[mid - i]) : 0); }
        assert(mid == 4 * AT && odd <= 4.0 / 8388608 && before > 0.001);   /* the dither differs by up to two steps on each side */
        for (int e = 0; e < 4; e++) assert(fabs(sum[e] - 0.5) < 0.0002);
        conv_close(&c);
    }
    puts("ok   convert: four times the rate with linear phase");

    /* lossy.h: the mark, the decoders, and 24 bits from 3 bytes into 4 */
    {
        uint8_t w[60] = "RIFF", b[16] = { 1, 2, 0x83, 4, 5, 6, 7, 8, 9, 10, 11, 0xFC };
        const uint8_t to[16] = { 1, 2, 0x83, 0xFF, 4, 5, 6, 0, 7, 8, 9, 0, 10, 11, 0xFC, 0xFF };
        int some[40];
        assert(!lossy_marked(w, sizeof w));
        memcpy(w + 52, LOSSY_MARK, 8);
        assert(lossy_marked(w, sizeof w) && !lossy_marked(w, 50) && !lossy_marked(w + 1, 59));
        lossy_widen(b, 2);
        assert(!memcmp(b, to, 16));
        assert(!lossy_is(&some[0]) && !lossy_is(NULL) && lossy_add(&some[0]) && lossy_add(&some[1]) && lossy_is(&some[0]));
        lossy_gone(&some[0]); lossy_gone(NULL);
        assert(!lossy_is(&some[0]) && lossy_is(&some[1]));
        for (int i = 2; i < 33; i++) assert(lossy_add(&some[i]));
        assert(!lossy_add(&some[33]) && !lossy_is(&some[33]));   /* no room: it plays like any other */
    }
    puts("ok   lossy: marked, kept apart, and every bit kept");

    const uint32_t R[][2] = { { 44100, 48000 }, { 48000, 44100 }, { 96000, 48000 }, { 192000, 44100 }, { 44100, 192000 }, { 384000, 44100 }, { 22050, 48000 }, { 44100, 176400 }, { 48000, 192000 } };
    for (size_t i = 0; i < sizeof R / sizeof *R; i++) {
        uint32_t in = R[i][0], out = R[i][1], n = out / 4, low = in < out ? in : out;
        double worst = 0, hum = 0, rest, top = 0.45 * low;
        const double F[] = { 100, 997, top / 2, top };
        for (int k = 0; k < 4; k++) {
            double *y = tone(ETA_PHYS_S24_3, in, ETA_PHYS_S24_3, out, F[k], 0.5, n), d = fabs(db(loud(y, n, F[k], out, &rest) / 0.5));
            if (d > worst) worst = d;
            if (rest > hum) hum = rest;
            free(y);
        }
        double back = -999;
        if (out < in) {   /* what the new rate can't hold must be gone, not come back lower */
            double f = out * 0.52, *y = tone(ETA_PHYS_S24_3, in, ETA_PHYS_S24_3, out, f, 0.5, n), e = 0;
            for (uint32_t k = n / 4; k < n; k++) e += y[k] * y[k];
            back = db(sqrt(2 * e / (n - n / 4)) / 0.5);
            free(y);
            assert(back < -110);
        }
        printf("     %6u -> %6u: level within %.4f dB, everything else %.0f dB, above the new rate %.0f dB\n", in, out, worst, db(hum / 0.5), back);
        assert(worst < 0.01 && db(hum / 0.5) < -110);
    }
    puts("ok   convert: tones stay as they are, and no others come");

    /* 24 to 16 bits: a tone smaller than one step of 16 bits is still there, and no overtones */
    double level = 0.6 / 32768, rest;
    uint32_t n = 441000;
    double *y = tone(ETA_PHYS_S24_3, 44100, ETA_PHYS_S16, 44100, 1000, level, n), third = loud(y, n, 3000, 44100, NULL);
    double l = loud(y, n, 1000, 44100, &rest);
    printf("     a tone of 0.6 steps: %.2f dB off, its third overtone %.0f dB, noise %.0f dB of full scale\n", db(l / level), db(third / level), db(rest));
    assert(fabs(db(l / level)) < 0.3 && db(third / level) < -35 && db(rest) > -97 && db(rest) < -91);
    free(y);
    y = tone(ETA_PHYS_S16, 44100, ETA_PHYS_S16, 48000, 0, 0.5, 9000);   /* a tone of 0 Hz is silence */
    for (uint32_t i = 1100; i < 9000; i++) assert(y[i] == 0);
    free(y);
    y = tone(ETA_PHYS_S32, 48000, ETA_PHYS_S24_3, 48000, 440, 0.9999999, 48000);   /* the loudest doesn't turn over */
    double *z = tone(ETA_PHYS_S16, 44100, ETA_PHYS_S16, 48000, 440, 0.99996, 48000);
    for (uint32_t i = 200; i < 48000; i++) assert(fabs(y[i] - 0.9999999 * sin(2 * PI * 440 * i / 48000)) < 1e-6 && fabs(z[i] - 0.99996 * sin(2 * PI * 440 * i / 48000)) < 1e-3);
    free(y); free(z);
    /* the volume: how much, no overtones with 16 bits, every sample whole at 100 %, and no jump on the way */
    assert(conv_gain(100) == 1 && conv_gain(0) == 0 && fabs(db(conv_gain(50)) + 30) < 1e-9);
    volume = conv_gain(40);
    y = tone(ETA_PHYS_S16, 44100, ETA_PHYS_S16, 44100, 1000, 0.01, n);
    l = loud(y, n, 1000, 44100, &rest);
    printf("     volume 40: %.2f dB, its third overtone %.0f dB\n", db(l / 0.01), db(loud(y, n, 3000, 44100, NULL) / l));
    assert(fabs(db(l / 0.01) + 36) < 0.1 && db(loud(y, n, 3000, 44100, NULL) / l) < -35);
    free(y);
    volume = 0;
    y = tone(ETA_PHYS_S24_3, 44100, ETA_PHYS_S16, 44100, 1000, 0.5, 9000);
    for (uint32_t i = 1100; i < 9000; i++) assert(y[i] == 0);
    free(y);
    volume = 1;
    const eta_phys P[][2] = { { ETA_PHYS_S16, ETA_PHYS_S24_3 }, { ETA_PHYS_S16, ETA_PHYS_S16 }, { ETA_PHYS_S24_3, ETA_PHYS_S24_3 } };
    conv c;
    for (int i = 0; i < 3; i++) {
        uint32_t f = frame_bytes(P[i][0]);
        uint8_t in[CONV_PIECE * 6], out[CONV_PIECE * 6];
        for (uint32_t k = 0; k < sizeof in; k++) in[k] = (uint8_t)(k * 167 + (k >> 5));
        assert(conv_open(&c, P[i][0], 96000, P[i][1], 96000) && conv_need(&c, CONV_PIECE) == CONV_PIECE);
        for (int turn = 0; turn < 12; turn++) conv_run(&c, in, CONV_PIECE, out, CONV_PIECE, turn < 6 ? 0.1 : 1);   /* turned down, and up again */
        for (uint32_t k = 0; k < 2 * CONV_PIECE; k++) assert(value(in + k * f / 2, P[i][0]) == value(out + k * frame_bytes(P[i][1]) / 2, P[i][1]));
        conv_close(&c);
    }
    uint8_t flat[CONV_PIECE * 6], out[CONV_PIECE * 6];
    for (uint32_t k = 0; k < 2 * CONV_PIECE; k++) put(flat + 3 * k, ETA_PHYS_S24_3, 0.5);
    assert(conv_open(&c, ETA_PHYS_S24_3, 48000, ETA_PHYS_S24_3, 48000));
    conv_run(&c, flat, CONV_PIECE, out, CONV_PIECE, 1);
    double was = 0.5, most = 0;
    for (int turn = 0; turn < 3; turn++) { conv_run(&c, flat, CONV_PIECE, out, CONV_PIECE, 0); for (uint32_t k = 0; k < CONV_PIECE; k++) { double now = value(out + 6 * k, ETA_PHYS_S24_3); if (fabs(now - was) > most) most = fabs(now - was); was = now; } }
    assert(most < 0.001 && was == 0);
    conv_close(&c);
    uint8_t dop[] = { 1, 2, 3, 4, 5, 6, 1, 2, 0xFA, 1, 2, 9, 1, 2, 0x05, 3, 4, 0x05, 5, 6, 0xFA, 7, 8, 0xFA, 5, 6, 0x05, 7, 8, 0x05 };
    assert(conv_before_dop(dop, 5) == 2 && conv_before_dop(dop, 2) == 2 && conv_before_dop(dop + 12, 3) == 0);
    puts("ok   convert: the volume, and at 100 % every sample as it was");
    assert(!conv_open(&c, ETA_PHYS_DSD32, 88200, ETA_PHYS_S24_3, 44100) && !conv_open(&c, ETA_PHYS_S16, 44101, ETA_PHYS_S24_3, 768000));
    /* DSD as asked for, in the song's kind first; the next lower; then PCM */
    bool dsd;
    uint32_t r;
    assert(conv_try_as(128, 96000, false, 0, &q, &r, &dsd) && dsd && r == 384000 && conv_try_as(128, 96000, false, 1, &q, &r, &dsd) && r == 352800 && conv_try_as(128, 44100, false, 2, &q, &r, &dsd) && dsd && r == 176400);
    assert(conv_try_as(64, 44100, false, 2, &q, &r, &dsd) && !dsd && r == 44100 && conv_try_as(0, 44100, false, 0, &q, &r, &dsd) && !dsd && conv_try_as(96000, 44100, false, 0, &q, &r, &dsd) && !dsd);
    assert(dsd_pcm(88200) == 88200 && dsd_pcm(96000) == 96000 && dsd_pcm(352800) == 88200 && !dsd_pcm(44100));   /* and a DSD song as PCM */
    assert(conv_dsd_name(176400) == 64 && conv_dsd_name(192000) == 64 && conv_dsd_name(705600) == 256);

    /* the bits hold the tone at half of DSD's range, as on an SACD, and little else up to 20 kHz */
    for (int kind = 0; kind < 2; kind++) {
        conv d;
        enum { RATE = 176400, SEC = RATE / 4 };
        static uint8_t o[CONV_PIECE * 6];
        double f[4] = { 1000, 7000, 12000, 19000 }, sum[4][2] = { { 0 } }, t0 = 0;
        uint64_t from = 0, n = 0;
        uint8_t last = 0;
        assert(conv_open(&d, ETA_PHYS_S24_3, 44100, ETA_PHYS_S24_3, RATE));
        conv_to_dsd(&d, kind);
        for (uint32_t at = 0; at < 5120 + SEC; at += CONV_PIECE) {
            uint32_t need = conv_need(&d, CONV_PIECE);
            for (uint32_t i = 0; i < need; i++, from++) for (int e = 0; e < 2; e++) put(d.raw + 6 * i + 3 * e, ETA_PHYS_S24_3, 0.5 * sin(2 * PI * 1000 * (double)from / 44100));
            conv_run(&d, d.raw, need, o, CONV_PIECE, 1);
            for (uint32_t i = 0; i < CONV_PIECE; i++) {
                assert(o[6 * i + 2] == o[6 * i + 5] && (!last || o[6 * i + 2] == (uint8_t)~last));
                last = o[6 * i + 2];
                if (at + i < 5120 || n >= (uint64_t)SEC * 16) continue;
                for (int b = 15; b >= 0; b--, n++) {
                    double y = (o[6 * i + b / 8] >> b % 8 & 1) ? 1 : -1, w = 1 - cos(2 * PI * (double)n / (SEC * 16));
                    t0 = (double)n / (RATE * 16.0);
                    for (int k = 0; k < 4; k++) { sum[k][0] += w * y * cos(2 * PI * f[k] * t0); sum[k][1] += w * y * sin(2 * PI * f[k] * t0); }
                }
            }
        }
        double have[4];
        for (int k = 0; k < 4; k++) have[k] = db(2 * hypot(sum[k][0], sum[k][1]) / (double)n / 0.5);   /* 0 dB: half of the range */
        printf("     DSD64, order %d: 1 kHz at %.2f dB; %.0f dB at 7, %.0f at 12, %.0f at 19 kHz\n", kind ? 7 : 5, have[0], have[1], have[2], have[3]);
        assert(fabs(have[0] + 6.02) < 0.05 && have[1] < -110 && have[3] < -90 && !d.sdm[0].resets && !d.sdm[1].resets);
        conv_close(&d);
    }

    /* crossfeed: as much as asked, on the other side; softer in the highs and later; off, every sample as it was */
    for (int turn = 0; turn < 4; turn++) {
        static const eta_feed F[4] = { { 6, 700, 280 }, { 6, 700, 280 }, { 0, 0, 0 }, { 0, 0, 0 } };
        double f = turn == 1 ? 7000 : 100;
        enum { N = 48128 };
        static double y[2][N];
        uint8_t o[CONV_PIECE * 6];
        conv d;
        assert(conv_open(&d, ETA_PHYS_S24_3, 48000, ETA_PHYS_S24_3, 48000));
        d.cross.on = turn < 3; d.cross.feed = F[turn];
        for (uint32_t at = 0; at < N; at += CONV_PIECE) {
            for (uint32_t i = 0; i < CONV_PIECE; i++) { put(d.raw + 6 * i, ETA_PHYS_S24_3, 0.5 * sin(2 * PI * f * (at + i) / 48000)); put(d.raw + 6 * i + 3, ETA_PHYS_S24_3, 0); }
            conv_run(&d, d.raw, conv_need(&d, CONV_PIECE), o, CONV_PIECE, 1);
            if (turn == 3) assert(!memcmp(o, d.raw, sizeof o));
            for (uint32_t i = 0; i < CONV_PIECE; i++) for (int e = 0; e < 2; e++) y[e][at + i] = value(o + 6 * i + 3 * e, ETA_PHYS_S24_3);
        }
        double l = db(loud(y[0], N, f, 48000, NULL) / 0.5), other = db(loud(y[1], N, f, 48000, NULL) / 0.5);
        if (turn < 3) printf("     crossfeed %g dB, %g Hz: %.2f and %.2f dB\n", F[turn].db, f, l, other);
        if (turn == 0) assert(fabs(other - l + 6) < 0.15);
        if (turn == 1) assert(other - l < -25);
        if (turn == 2) assert(fabs(l + 6.02) < 0.01 && fabs(other + 6.02) < 0.01);
        if (turn == 3) { d.cross.on = true; d.cross.feed = F[0]; double most = 0, was = 0;   /* switched on in the middle: no click */
            for (uint32_t at = 0; at < 8; at++) {
                for (uint32_t i = 0; i < CONV_PIECE; i++) for (int e = 0; e < 2; e++) put(d.raw + 6 * i + 3 * e, ETA_PHYS_S24_3, e ? 0 : 0.5);
                conv_run(&d, d.raw, conv_need(&d, CONV_PIECE), o, CONV_PIECE, 1);
                for (uint32_t i = 0; i < CONV_PIECE; i++) { double now = value(o + 6 * i + 3, ETA_PHYS_S24_3); most = fmax(most, fabs(now - was)); was = now; }
            }
            assert(most < 0.002 && was > 0.1); }
        conv_close(&d);
    }

    /* a sender's crossfeed (eta_shape) is this one, sample by sample */
    static const eta_phys Q[2][2] = { { ETA_PHYS_S16, ETA_PHYS_S24_3 }, { ETA_PHYS_S24_3, ETA_PHYS_S24_3 } };
    for (int i = 0; i < 2; i++) {
        conv c;
        static eta_shape s;
        static uint8_t in[CONV_PIECE * 6], a[CONV_PIECE * 6], b[CONV_PIECE * 6];
        eta_feed f = { 4.5, 700, 280 };
        uint32_t w = frame_bytes(Q[i][0]) / 2, r = 1;
        assert(conv_open(&c, Q[i][0], 96000, Q[i][1], 96000));
        memset(&s, 0, sizeof s);
        for (int turn = 0; turn < 30; turn++) {
            c.cross.on = s.cross.on = turn % 10 < 7;   /* on from the start; off and on again */
            c.cross.feed = s.cross.feed = f;
            for (uint32_t k = 0; k < 2 * CONV_PIECE; k++) put(in + k * w, Q[i][0], turn > 12 && turn < 16 ? 0 : (double)((r = r * 1664525 + 1013904223) >> 8) / 8388608 - 1);
            conv_run(&c, in, CONV_PIECE, a, CONV_PIECE, 1);
            assert(!eta_shape_run(&s, Q[i][0], ETA_FMT_S24_3LE, 96000, in, b, CONV_PIECE) && !memcmp(a, b, sizeof a));
        }
        conv_close(&c);
    }

    puts("ok   convert: fewer bits with dither, silence stays silent, and the loudest stays whole");
}
