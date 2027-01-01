/* This Mac's own outputs, mac/App/Output.c, without a device and without a sound: every sample of a song reaches the device's buffer, and what goes wrong is said.
 * Run by mac/App/build.mk (test-app). SPDX-License-Identifier: MIT */
#include "../mac/App/Output.c"
#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>

static void le(FILE *f, uint64_t v, int n) { for (int i = 0; i < n; i++) fputc((int)(v >> 8 * i & 255), f); }
static uint8_t *song(const char *path, uint32_t rate, uint32_t bytes, uint32_t frames)
{
    uint32_t size = frames * 2 * bytes, x = 1;
    uint8_t *pcm = malloc(size);
    for (uint32_t i = 0; i < size; i++) { x = x * 1664525 + 1013904223; pcm[i] = (uint8_t)(x >> 24); }
    pcm[0] |= 1;
    FILE *f = fopen(path, "wb");
    fwrite("RIFF", 1, 4, f); le(f, 36 + size, 4); fwrite("WAVEfmt ", 1, 8, f); le(f, 16, 4); le(f, 1, 2); le(f, 2, 2); le(f, rate, 4);
    le(f, rate * 2 * bytes, 4); le(f, 2 * bytes, 2); le(f, 8 * bytes, 2); fwrite("data", 1, 4, f); le(f, size, 4); fwrite(pcm, 1, size, f);
    fclose(f);
    return pcm;
}
static void start(const char *path)
{
    char cmd[600], r[200];
    snprintf(cmd, sizeof cmd, "play files 0\t%s", path);
    command(cmd, r, sizeof r);
    assert(strstr(r, "\"ok\":true"));
    eta_phys p; uint32_t rate;
    int t = 0;
    while (!player_want(&p, &rate)) { rest(10); assert(++t < 500); }
    begin(p, rate);
    assert(ring_open());
}
/* The song as a device with this kind of sample gets it, back in its own bytes. */
static void same(const char *path, const uint8_t *pcm, uint32_t frames, eta_phys p, uint32_t rate, long type, uint32_t size, uint32_t channels)
{
    start(path);
    assert(S.p == p && S.rate == rate);
    uint32_t b = frame_bytes(p) / 2, stride = size * channels, at = 0;
    uint8_t *buf = malloc(512 * stride);
    bool on = false;
    for (int k = 0; !over() && k < 1000000; k++) {
        while (feed()) {}
        memset(buf, 0, 512 * stride);
        uint32_t n = take(type, buf, stride, size, 512);
        for (uint32_t i = 0; i < n; i++) {
            uint8_t got[8];
            for (uint32_t c = 0; c < 2; c++) {
                const uint8_t *s = buf + i * stride + c * size;
                int32_t v = 0;
                if (type == A_FLOAT) { float f; memcpy(&f, s, 4); v = (int32_t)(f * 8388608.0f) * 256; }
                else for (uint32_t z = 0; z < size; z++) v = (int32_t)((uint32_t)v | (uint32_t)s[z] << (32 - 8 * size + 8 * z));
                for (uint32_t z = 0; z < b; z++) got[c * b + z] = (uint8_t)((uint32_t)v >> (32 - 8 * b + 8 * z));
            }
            static const uint8_t none[8];
            if (!on && !memcmp(got, none, 2 * b)) continue;
            on = true;
            if (at < frames) assert(!memcmp(got, pcm + (size_t)at * 2 * b, 2 * b)); else assert(!memcmp(got, none, 2 * b));
            at++;
        }
        for (uint32_t i = 0; i < n; i++) for (uint32_t z = 2 * size; z < stride; z++) assert(!buf[i * stride + z]);   /* the device's other channels */
    }
    assert(at >= frames && out_exact);
    free(buf); free(R.b);
}

/* A song's first sound as an output with only the song's own rate gets it, in 24 bits: with Convert When Needed (Dither: Automatic), and this switch of the ETA Filter. */
enum { HEARD = 30000 };
static void heard(const char *path, bool dithers, int want, int32_t *to, bool lossy, bool runs)
{
    char r[200];
    start(path);
    convert = dithers; filter = want;
    assert((S.p == ETA_PHYS_S24_4) == lossy && altered(S.p) == (dithers && ((lossy && !undithered) || (want == FILTER_ON && eta_filter_installed()))));   /* a switch left on without the add-on changes nothing */
    if (dithers) { free(R.b); assert(begin_as(S.p, S.rate, ETA_PHYS_S24_3, S.rate, false) && ring_open()); }
    shows();
    assert((strstr(with_form("{}"), "\"filter\":true") != NULL) == runs);
    uint32_t at = 0, lead = S.rate / 5;
    for (int k = 0; at < lead + HEARD; k++) {
        int32_t x[1024];
        assert(k < 1000000);
        while (feed()) {}
        for (uint32_t i = 0, n = take(A_32, (uint8_t *)x, 8, 4, 512); i < n; i++, at++) if (at >= lead && at < lead + HEARD) to[at - lead] = x[2 * i] >> 8;
    }
    assert(!over());
    if (dithers && lossy) { undithered = !undithered; assert(over()); undithered = !undithered; assert(!over()); }   /* nor does this */
    if (!dithers && lossy) { convert = true; assert(over()); }   /* turned on in the middle, it doesn't wait for the next song */
    conv_close(&C); free(R.b);
    convert = false; filter = FILTER_AUTO; to_rate = 0;
    command("play stop", r, sizeof r);
}
static void automatic(const char *what, const char *path, bool lossy)
{
    static int32_t plain[HEARD], off[HEARD], own[HEARD], on[HEARD];
    char full[PATH_MAX];
    assert(realpath(path, full));
    heard(full, false, FILTER_AUTO, plain, lossy, false);   /* Dither: Off */
    heard(full, false, FILTER_ON, own, lossy, false);       /* and the filter needs the converter */
    assert(!memcmp(plain, own, sizeof plain));
    undithered = true;   /* the DSP switch is off: the converter runs, and gives every sample as it is */
    heard(full, true, FILTER_AUTO, own, lossy, false);
    undithered = false;
    assert(!memcmp(plain, own, sizeof plain));
    heard(full, true, FILTER_OFF, off, lossy, false);
    heard(full, true, FILTER_AUTO, own, lossy, false);   /* never touched: off, for a lossy song too */
    heard(full, true, FILTER_ON, on, lossy, eta_filter_installed());
    double e[3] = { 0 };
    uint32_t dither = 0;
    for (int i = 0; i < HEARD; i++) {
        assert(abs(off[i] - plain[i]) <= (lossy ? 1 : 0));
        dither += off[i] != plain[i];
        e[0] += (double)plain[i] * plain[i]; e[1] += (double)own[i] * own[i]; e[2] += (double)on[i] * on[i];
    }
    assert(e[0] > 0 && (dither > 0) == lossy);
    assert(!memcmp(own, off, sizeof own));
    if (!eta_filter_installed()) assert(!memcmp(on, off, sizeof on));   /* not installed: plain dither */
    if (eta_filter_installed()) assert(e[2] < e[0]);   /* quieter, which makes room for the bass */
    printf("ok   output: %s: %s\n", what, lossy ? "dither by itself, none with Dither off, and the ETA Filter only once it is switched on" : "every sample as it is, until the ETA Filter is switched on");
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--play-here")) return out_process(argv[2]);
    const char *addon = getenv("ETA_FILTER_TEST_ADDON"), *hex = getenv("ETA_FILTER_TEST_SIGNER");   /* tests/eta_filter.sh: all of this again with an add-on */
    addon_signer by = { { 0 }, NULL };
    for (int i = 0; addon && hex && i < 32; i++) { unsigned v; assert(sscanf(hex + 2 * i, "%2x", &v) == 1); by.sha256[i] = (uint8_t)v; }
    assert(!addon || !eta_filter_load(addon, hex ? &by : NULL));
    char dir[] = "/tmp/eta-output-XXXXXX", a[80], b[80], c[80], cmd[1200], text[4000];
    assert(mkdtemp(dir));
    snprintf(a, sizeof a, "%s/a.wav", dir); snprintf(b, sizeof b, "%s/b.wav", dir); snprintf(c, sizeof c, "%s/b.m4a", dir);
    uint8_t *cd = song(a, 44100, 2, 50000), *hd = song(b, 96000, 3, 150001);
    player_init();
    same(a, cd, 50000, ETA_PHYS_S16, 44100, A_16, 2, 2);
    same(a, cd, 50000, ETA_PHYS_S16, 44100, A_FLOAT, 4, 2);
    same(b, hd, 150001, ETA_PHYS_S24_3, 96000, A_24, 3, 2);
    same(b, hd, 150001, ETA_PHYS_S24_3, 96000, A_32, 4, 8);
    same(b, hd, 150001, ETA_PHYS_S24_3, 96000, A_FLOAT, 4, 2);
    puts("ok   output: every sample of WAV, in each form a device takes");
    snprintf(cmd, sizeof cmd, "afconvert -f m4af -d alac %s %s", b, c);
    assert(!system(cmd));
    same(c, hd, 150001, ETA_PHYS_S24_3, 96000, A_32, 4, 2);
    puts("ok   output: and of ALAC");
    snprintf(cmd, sizeof cmd, "afconvert -f m4af -d aac %s %s", a, c);
    assert(!system(cmd));
    start(c);
    assert(S.p == ETA_PHYS_S24_4 && S.rate == 44100);   /* lossy.h */
    for (int i = 0; i < 40; i++) { while (feed()) {} uint8_t x[4096]; while (take(A_32, x, 8, 4, 512)) {} }
    assert(!out_exact);
    puts("ok   output: AAC plays, and isn't called bit-perfect");
    assert(realpath("../tests/tagged.wma", text));   /* run in mac/ */
    start(text);
    assert(S.p == ETA_PHYS_S24_4 && S.rate == 44100);
    for (int i = 0; i < 40; i++) { while (feed()) {} uint8_t x[4096]; while (take(A_32, x, 8, 4, 512)) {} }
    assert(!out_exact);
    puts("ok   output: WMA too");
    command("play stop", text, sizeof text); free(R.b);
    automatic("MP3", "../tests/lossy/tone.mp3", true);
    automatic("AAC", "../tests/lossy/tone-aac.m4a", true);
    automatic("WMA", "../tests/tagged.wma", true);
    automatic("ALAC", "../tests/lossy/tone-alac.m4a", false);
    automatic("WAV", a, false);
    snprintf(c, sizeof c, "%s/a.flac", dir);
    snprintf(cmd, sizeof cmd, "afconvert -f flac -d flac %s %s", a, c);
    assert(!system(cmd));
    automatic("FLAC", c, false);

    /* a radio station: a file that names a pipe (RadioPlay.swift) */
    char pipe_[80], tick[80];
    snprintf(pipe_, sizeof pipe_, "%s/pipe", dir); snprintf(tick, sizeof tick, "%s/Jazz 88", dir);
    FILE *tf = fopen(tick, "wb"); fprintf(tf, "ETA-LIVE\n%s", pipe_); fclose(tf);
    assert(!mkfifo(pipe_, 0600));
    pid_t air = fork();
    if (!air) { int w = open(pipe_, O_WRONLY); if (write(w, "ETALIVE1\x44\xac\0\0\x10\1\0\0", 16) != 16 || write(w, cd, 200000) != 200000) _exit(1); pause(); _exit(0); }
    start(tick);
    assert(S.p == ETA_PHYS_S16 && S.rate == 44100);
    static uint8_t heard[200000], quiet[2048];
    uint32_t n = 0, zero = 0, from = 0;
    while (from < 49999 && !memcmp(cd + 4 * from, quiet, 4)) from++;
    for (int k = 0; k < 2000 && n < 50000 - from; k++) {
        uint8_t x[2048];
        while (feed()) {}
        uint32_t m = take(A_16, x, 4, 2, 512), i = 0;
        if (!n) while (i < m && !memcmp(x + 4 * i, quiet, 4)) i++, zero++;
        if (m - i > 50000 - from - n) m = i + 50000 - from - n;
        memcpy(heard + 4 * n, x + 4 * i, 4 * (m - i)); n += m - i;
        usleep(1000);
    }
    assert(n == 50000 - from && !memcmp(heard, cd + 4 * from, 4 * n));
    for (int k = 0; k < 40; k++) { while (feed()) {} uint8_t x[2048]; take(A_16, x, 4, 2, 512); if (k > 20) assert(!memcmp(x, quiet, 2048)); }
    assert(!over() && out_exact);
    char pj[4096];
    player_json(pj, sizeof pj);
    assert(strstr(pj, "\"track\":\"Jazz 88\"") && strstr(pj, "\"duration_s\":0.0"));
    command("play stop", pj, sizeof pj); kill(air, SIGKILL); waitpid(air, NULL, 0); free(R.b);
    puts("ok   output: a radio station through a pipe, and silence while nothing comes");

    /* one that is stopped before its sound comes: ETA Player takes its pipe away, or closes it unused. The next song doesn't wait for it */
    for (int opened = 0; opened < 2; opened++) {
        if (opened) assert(!mkfifo(pipe_, 0600));
        snprintf(cmd, sizeof cmd, "play files 0\t%s", tick);
        command(cmd, pj, sizeof pj);
        int w = -1;
        for (int t = 0; opened && w < 0; t++) { w = open(pipe_, O_WRONLY | O_NONBLOCK); rest(10); assert(t < 500); }
        rest(100);
        unlink(pipe_);
        if (opened) close(w);
        uint64_t since = now_ms();
        start(a);
        assert(now_ms() - since < 2000);
        command("play stop", pj, sizeof pj); free(R.b);
    }
    puts("ok   output: a station that never came doesn't hold up the next song");

    /* what a device can't take: all of the song in another rate and with fewer bits, then silence */
    start(b);
    free(R.b);
    assert(begin_as(ETA_PHYS_S24_3, 96000, ETA_PHYS_S16, 44100, false) && ring_open());
    convert = true;
    uint32_t first = 0, last = 0, all = 0;
    for (int k = 0; !over() && k < 1000000; k++) {
        uint8_t x[2048];
        while (feed()) {}
        for (uint32_t i = 0, n = take(A_16, x, 4, 2, 512); i < n; i++, all++) if (x[4 * i] || x[4 * i + 1]) { if (!first) first = all; last = all; }
    }
    assert(last - first > 150001 * 147 / 320 - 20 && last - first < 150001 * 147 / 320 + 1200);   /* the dither goes on for 1000 frames */
    convert = false;
    assert(over());
    conv_close(&C);
    free(R.b);
    puts("ok   output: a song in another rate, whole");

    /* with Convert When Needed: at full volume every sample of a song the device takes, turned down not, and never at full volume by itself */
    char r[8000];
    convert = true;
    start(a);
    free(R.b);
    assert(begin_as(ETA_PHYS_S16, 44100, ETA_PHYS_S24_3, 44100, false) && ring_open());
    shows();
    assert(!changed());
    uint32_t at = 0;
    for (int k = 0; !over() && k < 1000000; k++) {
        uint8_t x[1536];
        while (feed()) {}
        for (uint32_t i = 0, n = take(A_24, x, 6, 3, 256); i < n; i++) {
            if (!at && !x[6 * i + 1] && !x[6 * i + 2] && !x[6 * i + 4] && !x[6 * i + 5]) continue;
            if (at < 50000) assert(!x[6 * i] && !x[6 * i + 3] && !memcmp(x + 6 * i + 1, cd + 4 * at, 2) && !memcmp(x + 6 * i + 4, cd + 4 * at + 2, 2));
            at++;
        }
    }
    assert(at >= 50000);
    loud = 40;
    assert(changed());
    conv_close(&C);
    S.silent = 0; S.other = false;
    assert(over());   /* a stream without the volume ends */
    free(R.b);
    convert = false; loud = 100; to_rate = 0;
    command("play stop", r, sizeof r);
    puts("ok   output: at full volume the converter keeps every sample");

    /* DSD, with crossfeed: DoP from the first frame to the last, whose markers never miss a turn */
    convert = true; only = 64; fed = true; cross = (eta_feed){ 6, 700, 280 };
    start(a);
    assert(begin_as(ETA_PHYS_S16, 44100, ETA_PHYS_S24_3, 176400, true) && ring_open());
    shows();
    assert(changed() && to_dsd == 64 && altered(S.p));
    uint8_t was = 0;
    for (int k = 0; !over() && k < 1000000; k++) {
        uint8_t x[1536];
        while (feed()) {}
        for (uint32_t i = 0, n = take(A_24, x, 6, 3, 256); i < n; i++) {
            assert((x[6 * i + 2] == 0x05 || x[6 * i + 2] == 0xFA) && x[6 * i + 5] == x[6 * i + 2] && (!was || x[6 * i + 2] == (uint8_t)~was));
            was = x[6 * i + 2];
        }
    }
    assert(was);
    S.silent = 0; S.other = false;
    assert(!over());
    modulator = BAE_SDM_PRECISION;
    assert(over());   /* the other modulator starts anew */
    conv_close(&C); free(R.b);
    convert = fed = false; only = 0; modulator = 0; to_rate = 0;
    command("play stop", r, sizeof r);
    puts("ok   output: a song as DSD, as DoP without a gap");

    /* DSD for a device without DoP, such as a Mac's own speakers: as PCM, and that in a rate it has. Silence stays silence, and a full tone's level is kept */
    snprintf(cmd, sizeof cmd, "%s/d.dsf", dir);
    enum { DSD_BLOCKS = 60 };
    FILE *df = fopen(cmd, "wb");
    fwrite("DSD ", 1, 4, df); le(df, 28, 8); le(df, 92 + DSD_BLOCKS * 8192, 8); le(df, 0, 8);
    fwrite("fmt ", 1, 4, df); le(df, 52, 8); le(df, 1, 4); le(df, 0, 4); le(df, 2, 4); le(df, 2, 4); le(df, 2822400, 4); le(df, 1, 4); le(df, DSD_BLOCKS * 32768, 8); le(df, 4096, 4); le(df, 0, 4);
    fwrite("data", 1, 4, df); le(df, 12 + DSD_BLOCKS * 8192, 8);
    for (int i = 0; i < DSD_BLOCKS * 8192; i++) fputc(i / 4096 % 2 ? 0x69 : 0x77, df);   /* left: a steady half, right: silence */
    fclose(df);
    convert = true;
    assert(!goes_dop(176400));   /* nobody chose it */
    only = 64; assert(goes_dop(176400)); only = 0;
    by_dop = true; no_dop = 176400;
    assert(!goes_dop(176400) && !goes_dop(352800) && dsd_pcm(88200) == 88200 && dsd_pcm(96000) == 96000 && dsd_pcm(176400) == 88200 && !dsd_pcm(44100));
    no_dop = 0;
    assert(goes_dop(176400));
    loud = 50; assert(!goes_dop(176400)); loud = 100;
    only = 48000; assert(!goes_dop(176400)); convert = false; assert(goes_dop(176400)); by_dop = false; assert(!goes_dop(176400)); convert = true; only = 0;
    start(cmd);
    free(R.b);
    player_dop();
    assert(is_dop() && player_dsd_anew());   /* refused */
    eta_phys dp; uint32_t dr;
    for (int t = 0; !player_want(&dp, &dr); t++) { rest(10); assert(t < 500); }
    assert(dp == ETA_PHYS_DSD32 && dr == 88200 && player_pcm(ETA_PHYS_S24_3, dsd_pcm(dr), true) && player_want(&dp, &dr) && dp == ETA_PHYS_S24_3 && dr == 88200 && !is_dop());
    assert(begin_as(dp, dr, ETA_PHYS_S24_3, 48000, false) && ring_open());
    uint32_t loud_ones = 0;
    for (int k = 0; !over() && k < 1000000; k++) {
        float x[1024];
        while (feed()) {}
        for (uint32_t i = 0, n = take(A_FLOAT, (uint8_t *)x, 8, 4, 512); i < n; i++) { loud_ones += fabsf(x[2 * i] - 0.5f) < 0.001f; assert(fabsf(x[2 * i + 1]) < 0.0001f); }
    }
    assert(loud_ones > DSD_BLOCKS * 32768 / 2822400.0 * 48000 - 200);   /* all of it, but for the filter's ends */
    conv_close(&C); free(R.b);
    convert = false;
    command("play stop", r, sizeof r);
    puts("ok   output: DSD as PCM in a rate the device has");

    /* a device that is only to get 48 kHz: what plays ends, and no other rate is asked for */
    assert(!barred(44100));
    start(a);
    assert(!over());
    only = 48000;
    assert(over() && barred(44100) && barred(96000) && !barred(48000));
    only = 0;
    free(R.b);
    command("play stop", r, sizeof r);
    puts("ok   output: 48 kHz only");

    /* Stop: the stream ends once its rest is heard, a pause's only after 5 s */
    start(a);
    S.tail = R.frames;
    command("play pause", r, sizeof r);
    for (int k = 0; k < 4; k++) { while (feed()) {} R.out = R.in; }
    assert(S.silent > S.tail && !over());
    command("play stop", r, sizeof r);
    freed = true;
    assert(over());
    S.silent = 0;
    assert(!over());
    freed = false;
    free(R.b);
    puts("ok   output: Stop frees the device sooner than a pause");

    /* the whole second process, on a device that isn't there */
    snprintf(cmd, sizeof cmd,   /* each command waits for the answer before it, as in the window: a slow Mac needs seconds to start the process, and it takes one command at a time */
             "F='%s/said'; : > \"$F\"; got() { i=0; while [ $(wc -l < \"$F\") -lt $1 ] && [ $i -lt 300 ]; do sleep 0.1; i=$((i + 1)); done; }; "
             "{ printf 'play filter loud\\n'; got 1; printf 'play filter off\\n'; got 2; printf 'play files 0\\t%s\\n'; got 3; sleep 2; printf 'status\\n'; got 4; } | '%s' --play-here no-such-device >> \"$F\"", dir, a, argv[0]);
    assert(!system(cmd));
    snprintf(cmd, sizeof cmd, "%s/said", dir);
    FILE *f = fopen(cmd, "r");
    text[fread(text, 1, sizeof text - 1, f)] = 0;
    fclose(f);
    printf("%s", text);
    assert(!strncmp(text, "{\"ok\":false,\"error\":\"filter: auto, on or off\"}\n{\"ok\":true}\n", 59));
    assert(strstr(text, "{\"ok\":true,\"count\":1}\n") && strstr(text, "The output isn't connected.") && strstr(text, "\"stuck\":false") && strstr(text, "\"player\":null}\n"));
    puts("ok   output: the second process answers, says what is wrong, and ends with its input");
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    return system(cmd);
}
