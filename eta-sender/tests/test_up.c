/* Lossy songs at a multiple of their rate: the filter (eta_up.h), and eta-send's player with it. sh tests/run.sh, on Linux. SPDX-License-Identifier: MIT */
#include "eta_up.h"
#include "player.h"
#include <assert.h>
#include <stdio.h>
#include <unistd.h>
#define PI 3.14159265358979323846

static int32_t get3(const uint8_t *b) { return (int32_t)((uint32_t)b[0] << 8 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 24) / 256; }
static void put3(uint8_t *b, double v) { int32_t y = (int32_t)lrint(v * 8388607); b[0] = (uint8_t)y; b[1] = (uint8_t)(y >> 8); b[2] = (uint8_t)(y >> 16); }

typedef struct { const uint8_t *b; uint32_t at, n; } mem;
static uint32_t more(void *with, uint8_t *out, uint32_t n)
{
    mem *m = with;
    if (n > m->n - m->at) n = m->n - m->at;
    memcpy(out, m->b + 6 * (size_t)m->at, 6 * (size_t)n);
    m->at += n;
    return n;
}
/* All of a song, in pieces of odd sizes. last: until its very end. */
static uint32_t all(eta_up *u, mem *m, uint8_t *out, bool last)
{
    uint32_t done = 0, k, n;
    for (k = 1;; k = k * 7 % 1531 + 1) {
        done += n = eta_up_read(u, more, m, out + 6 * (size_t)done, k, false);
        if (n < k) break;
    }
    for (; last; k = k * 7 % 1531 + 1) {
        done += n = eta_up_read(u, more, m, out + 6 * (size_t)done, k, true);
        if (n < k) break;
    }
    return done;
}
/* f in the left channel: how loud it is, and all else. */
static double tone(const uint8_t *b, uint32_t from, uint32_t to, double f, double *rest)
{
    double s = 0, c = 0, ss = 0, cc = 0, sc = 0, e = 0;
    for (uint32_t i = from; i < to; i++) { double y = get3(b + 6 * (size_t)i) / 8388608.0, p = sin(2 * PI * f * i), q = cos(2 * PI * f * i); s += y * p; c += y * q; ss += p * p; cc += q * q; sc += p * q; }
    double d = ss * cc - sc * sc, A = (s * cc - c * sc) / d, B = (c * ss - s * sc) / d;
    for (uint32_t i = from; i < to; i++) { double r = get3(b + 6 * (size_t)i) / 8388608.0 - A * sin(2 * PI * f * i) - B * cos(2 * PI * f * i); e += r * r; }
    *rest = sqrt(2 * e / (to - from));
    return hypot(A, B);
}
static double db(double x) { return 20 * log10(x + 1e-30); }

static void le(FILE *f, uint32_t v, int n) { for (int i = 0; i < n; i++) fputc((int)(v >> 8 * i & 255), f); }
static void wav(const char *p, uint32_t rate, const uint8_t *b, uint32_t frames, bool lossy)
{
    uint32_t size = frames * 6;
    FILE *f = fopen(p, "wb");
    fwrite("RIFF", 1, 4, f); le(f, 36 + size + (lossy ? 8 : 0), 4); fwrite("WAVEfmt ", 1, 8, f); le(f, 16, 4); le(f, 1, 2); le(f, 2, 2); le(f, rate, 4); le(f, rate * 6, 4); le(f, 6, 2); le(f, 24, 2);
    fwrite("data", 1, 4, f); le(f, size, 4); fwrite(b, 1, size, f);
    if (lossy) fwrite("lssy\0\0\0", 1, 8, f);
    fclose(f);
}
static void cmd(const char *c) { char r[400]; player_command(c, &(player_who){ 0 }, r, sizeof r); if (!strstr(r, "\"ok\":true")) { printf("%s: %s\n", c, r); abort(); } }
static bool want(eta_phys *p, uint32_t *r) { for (int t = 0; t < 500; t++) { if (player_want(p, r)) return true; char j[1000]; player_json(j, sizeof j); if (!strcmp(j, "null")) return false; usleep(5000); } return false; }

int main(void)
{
    enum { N = 30011, RATE = 44100 };
    static uint8_t in[N * 6], one[N * 24 + 6], two[N * 24 + 6];
    eta_up u = { 0 };

    /* the rate */
    eta_caps c = { 0 };
    assert(eta_up_rate(44100, &c) == 44100);   /* nothing known */
    const uint32_t has[] = { 44100, 48000, 88200, 96000, 176400, 192000, 384000 };
    for (size_t i = 0; i < sizeof has / sizeof *has; i++) c.e[c.n++] = (eta_cap_entry){ ETA_FMT_S24_3LE, has[i] };
    assert(eta_up_rate(44100, &c) == 176400 && eta_up_rate(48000, &c) == 192000 && eta_up_rate(32000, &c) == 96000 && eta_up_rate(22050, &c) == 88200 && eta_up_rate(96000, &c) == 384000);
    c.n = 4;
    assert(eta_up_rate(44100, &c) == 88200 && eta_up_rate(48000, &c) == 96000);
    c.n = 2;
    assert(eta_up_rate(44100, &c) == 44100);
    puts("ok   up: four times the rate, or the highest multiple the DAC takes");

    /* tones stay as they are, nothing else comes, and the song is exactly as long */
    for (uint32_t times = 2; times <= 4; times++) for (int k = 0; k < 3; k++) {
        const double F[] = { 100, 997, 19000 };
        double rest, worst;
        for (uint32_t i = 0; i < N; i++) { put3(in + 6 * i, 0.5 * sin(2 * PI * F[k] / RATE * i)); put3(in + 6 * i + 3, 0); }
        assert(eta_up_open(&u, times, true) && all(&u, &(mem){ in, 0, N }, one, true) == N * times);
        worst = fabs(db(tone(one, 4000, N * times - 4000, F[k] / RATE / times, &rest) / 0.5));
        assert(worst < 0.01 && db(rest / 0.5) < -110);
    }
    /* linear phase: a click is the same forwards and backwards */
    memset(in, 0, sizeof in);
    put3(in + 6 * 5000, 0.5);
    assert(eta_up_open(&u, 4, false) && all(&u, &(mem){ in, 0, N }, one, true) == N * 4);
    for (uint32_t i = 1; i < 340; i++) assert(abs(get3(one + 6 * (20000 + i)) - get3(one + 6 * (20000 - i))) <= 1);
    for (uint32_t i = 0; i < 19000; i++) assert(!get3(one + 6 * i));   /* silence stays silent */
    assert(get3(one + 6 * 20000) > 3800000 && abs(get3(one + 6 * 20001)) > 1000000);
    puts("ok   up: tones, length, linear phase");

    /* two songs, cut anywhere, are one without a gap; and a seek comes to the same sound */
    uint32_t x = 1;
    for (uint32_t i = 0; i < sizeof in; i++) { x = x * 1664525 + 1013904223; in[i] = (uint8_t)(x >> 24); if (i % 3 == 2) in[i] = (uint8_t)((int8_t)in[i] / 3); }
    assert(eta_up_open(&u, 4, false) && all(&u, &(mem){ in, 0, N }, one, true) == N * 4);
    const uint32_t CUT[] = { 1, 3, 90, 7000, N - 1 };
    for (size_t i = 0; i < sizeof CUT / sizeof *CUT; i++) {
        mem a = { in, 0, CUT[i] }, b = { in, CUT[i], N };
        eta_up_start(&u);
        uint32_t n = all(&u, &a, two, false);
        n += all(&u, &b, two + 6 * (size_t)n, true);
        assert(n == N * 4 && !memcmp(one, two, 6 * (size_t)n));
    }
    const uint32_t TO[] = { 0, 1, 7, 350, 40001, N * 4 - 3 };
    for (size_t i = 0; i < sizeof TO / sizeof *TO; i++) {
        mem a = { in, (uint32_t)eta_up_from(&u, TO[i]), N };
        eta_up_at(&u, TO[i], more, &a);
        uint32_t n = all(&u, &a, two, true);
        assert(n == N * 4 - TO[i] && !memcmp(one + 6 * (size_t)TO[i], two, 6 * (size_t)n));
    }
    for (uint32_t at = 0; at < 200; at += 11) {   /* a seek behind the end of a file that was cut off, or just before it */
        eta_up_at(&u, 40000 + at, more, &(mem){ in, N - at, N });
        uint32_t left = eta_up_rest(&u);
        assert(left <= 4 * at && all(&u, &(mem){ in, N, N }, two, true) == left);
    }
    for (uint32_t n = 0; n < 200; n += 11) { eta_up_start(&u); assert(all(&u, &(mem){ in, 0, n }, two, true) == 4 * n); }   /* shorter than the filter */
    eta_up_close(&u);
    puts("ok   up: song after song without a gap, seeking, very short songs");

    /* the player: two lossy ones that are one, a lossless one, the same lossy one alone */
    char dir[] = "/tmp/eta-up-XXXXXX", line[600], j[1000];
    assert(mkdtemp(dir) && !chdir(dir));
    wav("a.wav", RATE, in, 7000, true); wav("b.wav", RATE, in + 6 * 7000, N - 7000, true); wav("c.wav", RATE, in, N, false);
    player_init();
    eta_phys p;
    uint32_t r;
    for (int turn = 0; turn < 3; turn++) {   /* 0: four times. 1: a DAC that has only the song's rate. 2: four times, and the DAC goes away in the middle */
        uint32_t up = turn == 1 ? RATE : 4 * RATE, times = up / RATE, n = 0;
        player_dsd_changed();
        snprintf(line, sizeof line, "play files 0\t%s/a.wav\t%s/b.wav\t%s/c.wav", dir, dir, dir);
        cmd(line);
        assert(want(&p, &r) && p == ETA_PHYS_S24_3 && r == RATE && player_lossy() == RATE);
        player_up(RATE, up, false);
        assert(want(&p, &r) && r == up && !player_lossy());
        player_json(j, sizeof j);
        assert(strstr(j, times > 1 ? "\"bit_perfect\":false" : "\"bit_perfect\":true") && strstr(j, "\"duration_s\":0.2"));
        usleep(200000);   /* the next one is loaded */
        while (n < N * times) {
            if (turn == 2 && n == 40000) {
                assert(player_dsd_anew() && want(&p, &r) && r == RATE && player_lossy() == RATE);
                player_up(RATE, 4 * RATE, false);
                assert(want(&p, &r) && r == up);
            }
            uint32_t k = N * times - n < 997 ? N * times - n : turn == 2 && n < 40000 && n + 997 > 40000 ? 40000 - n : 997;
            assert(want(&p, &r) && r == up);
            uint32_t got = player_read(two, k);
            assert(got && !memcmp(two, (times > 1 ? one : in) + 6 * (size_t)n, 6 * (size_t)got));
            n += got;
        }
        if (times > 1) assert(!player_read(two, 997));   /* its end */
        n = 0;
        if (times == 1) { uint32_t got = player_read(two, 997); assert(!memcmp(two, in, 6 * (size_t)got)); n = got; }   /* the same format: at once */
        assert(want(&p, &r) && p == ETA_PHYS_S24_3 && r == RATE && !player_lossy());   /* the lossless one as it is */
        while (n < N) { uint32_t got = player_read(two, 997); assert((got || want(&p, &r)) && !memcmp(two, in + 6 * (size_t)n, 6 * (size_t)got)); n += got; }
        assert(!player_read(two, 997) && !want(&p, &r));
    }
    /* a seek */
    snprintf(line, sizeof line, "play files 1\t%s/c.wav\t%s/b.wav", dir, dir);
    cmd(line);
    assert(want(&p, &r) && r == 4 * RATE);   /* it was said before */
    cmd("play seek 0.25");
    assert(want(&p, &r) && player_read(two, 500) == 500 && !memcmp(two, one + 6 * (28000 + RATE), 6 * 500));
    cmd("play stop");
    snprintf(line, sizeof line, "rm -r %s", dir);
    assert(!system(line));
    puts("ok   up: in the player");
    return 0;
}
