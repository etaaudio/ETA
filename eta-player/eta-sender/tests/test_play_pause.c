/* A pause in ETA Player (`eta play`): the music fades out instead of stopping dead, and goes on after a resume where it was
 * heard last. The real player and sender code, a sine in a WAV file, about 10 s. make -C mac test-etad
 * SPDX-License-Identifier: MIT */
#include "../mac/Daemon/etad.h"
static int at_start;   /* times the first song was shown at its start while the player looked up a place in it */
static int look_seek(dec *d, uint64_t f)
{
    play_status z;
    play_info(&z);
    at_start += z.active && !z.index && z.position_s < 1;
    return dec_seek(d, f);
}
#define dec_seek look_seek
static bool as_lossy;   /* the WAV files here pass for lossy songs */
static bool look_lossy(const dec *d) { return as_lossy || dec_lossy(d); }
#define dec_lossy look_lossy
#include "../mac/Daemon/source_test.c"
#include <assert.h>
#include <fcntl.h>
#include <math.h>
#include <stdlib.h>
#define RATE_ 44100
static float heard[RATE_ * 4];
static _Atomic uint32_t n_heard;
static uint32_t epoch;
int control_dsd_way(uint32_t w, uint32_t *p, uint32_t *r, bool *d) { (void)w; (void)p; (void)r; (void)d; return DSD_NATIVE; }
static int refuse;   /* so many times: another DAC now */
static uint32_t up_times = 1;   /* what the DAC takes of a lossy song's rate */
uint32_t control_up_rate(uint32_t r, bool *d) { *d = false; return r * up_times; }
bool control_takes(uint32_t p, uint32_t r) { (void)p; (void)r; return !(refuse && refuse--); }
void control_skips(uint32_t r, uint32_t d) { (void)r; (void)d; }
void control_wake(void) {}
static int woken;   /* times play was pressed: control.c ends standby then */
void control_play(void) { woken++; }
static int take(const uint8_t d[6], const void *b, size_t len)
{
    (void)d;
    const uint8_t *s = (const uint8_t *)b + ETA_AUDIO_HDR;
    uint32_t n = atomic_load(&n_heard);
    for (size_t i = 0; i < (len - ETA_AUDIO_HDR) / 8 && n < RATE_ * 4; i++) {
        int32_t l;
        memcpy(&l, s + i * 8, 4);
        heard[n++] = (float)(l / 2147483648.0);
    }
    atomic_store(&n_heard, n);
    return 0;
}

static void open_stream(void)
{
    uint32_t pay = 1500 - ETA_AUDIO_HDR;
    stream_params p = { .live = true, .epoch = ++epoch, .gen = 7, .rate = RATE_, .phys = ETA_SHM_PHYS_S16, .wire = ETA_FMT_S32_LE, .bpf_phys = 4,
                        .bpf_wire = 8, .ppc = eta_packets_per_cycle(RATE_, 8, (uint16_t)pay, 4000), .cap_frames = pay / 8, .cycle_us = 4000 };
    stream_publish(&p);
    atomic_store(&W.open_fmt, atomic_load(&W.shm->format_epoch));
    atomic_store(&W.shm->link_state, ETA_LINK_STREAMING);
}

static void cycles(int ms) { for (int i = 0; i < ms; i++) { sender_cycle(mach_absolute_time()); usleep(1000); } }

/* control.c's part, on a receiver that takes 20 ms to close and to open */
static void with_control(int ms)
{
    static int busy;
    static uint32_t fmt;
    for (int i = 0; i < ms; i++, cycles(1)) {
        bool want = play_active() && play_ready() && !play_paused();
        if (busy) { if (--busy == 0 && want) { fmt = atomic_load(&W.shm->format_epoch); open_stream(); } continue; }
        bool open = atomic_load(&W.shm->link_state) == ETA_LINK_STREAMING;
        if (open && (!want || (fmt && fmt != atomic_load(&W.shm->format_epoch)))) {
            W.sp.live = false;
            atomic_store(&W.shm->link_state, 0);
            uint32_t n = atomic_load(&n_heard);
            assert(!n || fabsf(heard[n - 1]) < 0.005f);
            busy = 20;
        } else if (!open && want) busy = 20;
        else if (!fmt) fmt = atomic_load(&W.shm->format_epoch);
    }
}

static float value(uint32_t i) { return (float)((int16_t)(16000 * sin(2 * M_PI * 200 * i / RATE_)) / 32768.0); }

/* Two lossy songs at four times their rate: one sound without a gap, also after a seek. No thread: fill() as the play thread calls it. */
static void lossy(void)
{
    enum { N = 9000, CUT = 4000, BIG = 4 * N };
    static uint8_t in[N * 6], want[BIG * 6 + 6], got[BIG * 6];
    static play_req r = { .file = true, .n = 2, .name = { "1", "2" } };
    for (uint32_t i = 0, x = 1; i < sizeof in; i++) { x = x * 1664525 + 1013904223; in[i] = i % 3 == 2 ? (uint8_t)((int8_t)(x >> 24) / 3) : (uint8_t)(x >> 24); }
    FILE *f[2];
    for (int k = 0; k < 2; k++) {
        uint32_t n = k ? N - CUT : CUT, h[11] = { 0x46464952, 36 + n * 6, 0x45564157, 0x20746d66, 16, 2u << 16 | 1, RATE_, RATE_ * 6, 24u << 16 | 6, 0x61746164, n * 6 };
        assert((f[k] = tmpfile()) && fwrite(h, 4, 11, f[k]) == 11 && fwrite(in + (k ? CUT * 6 : 0), 6, n, f[k]) == n && !fflush(f[k]));
        rewind(f[k]);
        r.fd[k] = fileno(f[k]);
    }
    as_lossy = true;
    up_times = 4;
    P.r = r;
    P.limit = P.total = P.last_pos = 0;
    P.idx = 0;
    atomic_store(&P.stop, false);
    dec *d;
    uint32_t ph, rate, o = 0;
    uint64_t n;
    const char *e;
    eta_up u = { 0 };
    assert(eta_up_open(&u, 4, false));
    for (int k = 0; k < 2; k++) {
        assert((d = dec_open(dup(r.fd[k]), &ph, &rate, &n, &e, NULL)) && ph == ETA_SHM_PHYS_S24_3 && n == (k ? N - CUT : CUT));
        o += eta_up_read(&u, up_more, d, want + 6 * (size_t)o, BIG - o + 1, k);
        dec_close(d);
    }
    assert(o == BIG);
    for (int turn = 0; turn < 2; turn++) {   /* from the start; from a place in the second song */
        uint32_t at = turn ? 4 * CUT + 1234 : 0, begin = at;
        assert(open_track(turn, turn ? 1234 : 0) && P.trate == 4 * RATE_ && P.tframes == 4 * (turn ? N - CUT : CUT));
        P.phys = P.tphys;
        P.rate = P.trate;
        publish_format();
        while (P.d) {
            uint32_t k = fill(at - begin, 700);
            for (uint32_t i = 0; i < k; i++) memcpy(got + 6 * (size_t)(at + i), W.shm->ring + (size_t)((at - begin + i) % W.shm->ring_frames) * 6, 6);
            at += k;
            if (!turn && P.d && P.idx == 1) assert(P.seg_pos0 == 4 * CUT && P.last_pos == 4 * CUT && P.tpos + 4 * CUT == at + P.lag);
        }
        assert(at == BIG && !memcmp(got + 6 * (size_t)begin, want + 6 * (size_t)begin, 6 * (size_t)(BIG - begin)));
    }
    eta_up_close(&u);
    eta_up_close(&P.up);
    for (int k = 0; k < 2; k++) fclose(f[k]);
    as_lossy = false;
    up_times = 1;
    puts("ok   lossy songs at four times their rate, one after the other without a gap");
}

int main(void)
{
    W.shm = calloc(1, sizeof *W.shm);
    W.shm->ring_bytes = ETA_SHM_RING_BYTES;
    W.send = take;
    FILE *f = tmpfile();
    uint32_t n = RATE_ * 40, h[11] = { 0x46464952, 36 + n * 4, 0x45564157, 0x20746d66, 16, 2u << 16 | 1, RATE_, RATE_ * 4, 16u << 16 | 4, 0x61746164, n * 4 };
    assert(f && fwrite(h, 4, 11, f) == 11);
    for (uint32_t i = 0; i < n; i++) { int16_t v[2] = { (int16_t)(16000 * sin(2 * M_PI * 200 * i / RATE_)), 0 }; v[1] = v[0]; fwrite(v, 2, 2, f); }
    fflush(f);
    rewind(f);
    static play_req r = { .file = true, .n = 1, .name = { "sine" } };
    r.fd[0] = dup(fileno(f));
    const char *err;
    assert(!play_start(&r, &err) && woken == 1);
    while (!play_ready()) usleep(1000);
    open_stream();
    uint32_t from = 0;
    for (int k = 0; k < 4; k++) {   /* four pauses, at different points of the wave */
        cycles(303 + 7 * k);
        play_pause();
        for (int i = 0; i < 500 && !play_paused(); i++) cycles(1);
        assert(play_paused());
        W.sp.live = false;   /* control closes the stream */
        atomic_store(&W.shm->link_state, 0);
        uint32_t got = atomic_load(&n_heard), quiet = 0;
        float most = 0;
        while (quiet < got && heard[got - 1 - quiet] == 0) quiet++;
        for (uint32_t i = 1; i < got; i++) most = fmaxf(most, fabsf(heard[i] - heard[i - 1]));
        assert(got > RATE_ / 5 && fabsf(heard[got - 1]) < 0.005f && most < 0.02f);   /* the wave's own steps: 0.014; a dead stop: up to 0.49 */
        assert(atomic_load(&W.shm->stream_base) == 0);   /* it began at the first frame, 5 ms after it was asked: nothing is cut off */
        assert(fabsf(heard[0] - value(from)) < 1e-4f && fabsf(heard[100] - value(from + 100)) < 1e-4f);
        assert(P.pos_base >= from + got - quiet && P.pos_base <= from + got);   /* it goes on right after the fade */
        from = (uint32_t)P.pos_base;
        atomic_store(&n_heard, 0);
        play_resume();
        while (play_paused()) usleep(1000);
        while (!atomic_load(&P.published)) usleep(1000);
        usleep(5000);
        open_stream();
    }
    /* Pause and play pressed quickly, also within the fade: the last press counts, and every stream ends faded */
    static const char *const press[] = { "pr", "tt", "ttt", "tttt", "prp", "prpr", "ppr", "prrp", "rpr", "rtt" };
    with_control(300);
    for (int t = 0; t < 40; t++) {
        const char *w = press[t % 10];
        int gap = (const int[]){ 0, 5, 12, 60 }[t / 10];   /* ms between two presses: at 60 the pause is reached and the stream closed */
        bool on = true;
        for (const char *k = w; *k; k++) {
            if (*k == 'p') { play_pause(); on = false; }
            else if (*k == 'r') { play_resume(); on = true; }
            else { play_toggle(); on = !on; }
            with_control(gap);
        }
        with_control(120);
        atomic_store(&n_heard, 0);
        with_control(50);
        play_status now;
        play_info(&now);
        if (now.paused == on || (atomic_load(&n_heard) > RATE_ / 50) != on || play_paused() == on) {
            printf("FAIL \"%s\", %d ms apart: should %s\n", w, gap, on ? "play" : "be paused");
            return 1;
        }
        if (!on) { play_resume(); with_control(120); }
    }
    int w0 = woken;
    play_pause(); assert(woken == w0);
    play_toggle(); assert(woken == w0 + 1);
    play_toggle(); assert(woken == w0 + 1);   /* pressed to pause */
    play_resume(); assert(woken == w0 + 2);
    play_seek(3); assert(woken == w0 + 3);   /* a jump plays too */
    puts("ok   pause and play pressed quickly, or while it fades: the last press counts");
    play_stop();
    for (int i = 0; i < 500 && play_active(); i++) cycles(1);
    assert(!play_active());
    /* Many quick clicks: the song that was chosen, and no file stays open */
    static play_req q = { .file = true, .n = 3, .start = 2, .name = { "one", "two", "three" } };
    play_status st;
    q.fd[0] = -1; q.fd[1] = dup(fileno(f)); q.fd[2] = dup(fileno(f));
    assert(!play_start(&q, &err));
    play_info(&st);
    assert(st.active && st.index == 2 && !strcmp(st.name, "three"));   /* also while it loads */
    while (!play_ready()) usleep(1000);
    play_info(&st);
    assert(st.index == 2 && !strcmp(st.name, "three"));
    play_stop();
    play_info(&st);
    assert(!st.active);   /* at once, not when everything is put away */
    for (int i = 0; i < 500 && play_active(); i++) cycles(1);
    assert(!play_active() && fcntl(q.fd[1], F_GETFD) < 0);
    q.fd[0] = dup(fileno(f)); q.fd[1] = dup(fileno(f)); q.fd[2] = -1;
    assert(play_start(&q, &err) && !play_active() && fcntl(q.fd[0], F_GETFD) < 0);   /* the chosen one can't be opened: no other in its place */
    q.fd[0] = dup(fileno(f)); q.fd[1] = dup(fileno(f)); q.fd[2] = dup(fileno(f));
    atomic_store(&P.active, true);   /* one that doesn't end */
    assert(play_start(&q, &err) && fcntl(q.fd[0], F_GETFD) < 0 && fcntl(q.fd[2], F_GETFD) < 0);
    atomic_store(&P.active, false);
    size_t size;
    assert(stopping() && !ram_load(fileno(f), &size, stopping));   /* loading ends with a stop */
    puts("ok   the song that was chosen plays, and Stop is at once");
    static play_req five = { .file = true, .n = 5, .name = { "1", "2", "3", "4", "5" } };
    for (int i = 0; i < 5; i++) five.fd[i] = dup(fileno(f));
    assert(!play_start(&five, &err));
    for (int k = 0; k < 2; k++) {   /* also while a song still loads */
        for (int i = 0; i < 3 - k; i++) play_skip(k ? -1 : 1);
        for (int i = 0; i < 1000 && (atomic_load(&P.skip) || !play_ready()); i++) usleep(1000);
        usleep(100000);
        play_info(&st);
        if (st.index != (k ? 1 : 3)) { printf("FAIL %s: song %d\n", k ? "Previous twice, from the fourth song" : "Next three times, from the first", st.index + 1); return 1; }
    }
    play_stop();
    for (int i = 0; i < 500 && play_active(); i++) usleep(1000);
    assert(!play_active());
    puts("ok   Next or Previous pressed several times: as many songs on or back");
    /* Paused just before the first of two songs ends, when the second is being read already: the place shown stays where it was
     * heard, and doesn't go by the start of the song. The same when it goes on with another DAC, which opens the song anew */
    static play_req two = { .file = true, .n = 2, .name = { "1", "2" } };
    for (int i = 0; i < 2; i++) two.fd[i] = dup(fileno(f));
    assert(!play_start(&two, &err));
    atomic_store(&n_heard, 0);
    with_control(100);
    play_seek(39.7);
    for (int i = 0; i < 2000 && P.idx != 1; i++) with_control(1);
    assert(P.idx == 1);
    at_start = 0;
    play_pause();
    for (int i = 0; i < 500 && !play_paused(); i++) with_control(1);
    play_info(&st);
    if (at_start || (!st.index && (st.position_s < 39.7 || st.position_s > 40))) { printf("FAIL paused at the end of a song: %d times at its start, then %.3f s\n", at_start, st.position_s); return 1; }
    double was = st.position_s;
    int song = st.index;
    refuse = 1;
    play_resume();
    for (int i = 0; i < 500 && refuse; i++) with_control(1);
    with_control(10);
    play_info(&st);
    if (at_start || refuse || (song == st.index && st.position_s < was)) { printf("FAIL on with another DAC: %d times at the song's start, %.3f s after %.3f s\n", at_start, st.position_s, was); return 1; }
    play_stop();
    for (int i = 0; i < 500 && play_active(); i++) usleep(1000);
    assert(!play_active());
    puts("ok   the place shown stays when a song is opened again");
    lossy();
    fclose(f);
    puts("ok   ETA Player's pause fades out, and the song goes on where it stopped");
    return 0;
}
