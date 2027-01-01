/* Songs sent ahead (SPEC 10.4), the Mac's side: the real player, control.c and ahead.c, and a receiver in memory that stores what
 * comes, plays it in real time and writes down every frame it played. The right channel numbers the frames, so nothing can be
 * missing, twice or silent unnoticed. Each scene is a process of its own, all at once: about 15 s. A scene that fails
 * while this Mac kept the test waiting is tried again, alone, up to 8 times; one that crashes or that a sanitizer stops is not. make -C mac test-etad;
 * by hand: test_ahead_mac <scene> (its log on stderr). SPDX-License-Identifier: MIT */
#include "etad.h"
#include "eta_ahead.h"
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#define MS 1000000ull
#define SIZE (4u << 20)   /* frames of memory */
#define SONG 1000000      /* song s, frame f: the number s * SONG + f + 1 */
#undef assert
static volatile int late;   /* ms this Mac kept a thread waiting beyond its sleep, the most so far */
#define assert(x) do { if (!(x)) { printf("line %d: %s (held up %d ms at most)\n", __LINE__, #x, late); exit(late > 20 ? 2 : 1); } } while (0)
const uint8_t etad_broadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static const uint8_t mac[6] = { 2, 0, 0, 0, 0, 1 };
static bpf_if ifs[1] = { { .name = "en3", .mtu = 1500, .ufd = -1 } };
static int far;
static disc_rec none[DISC_MAX];
int bpf_set_peer(bpf_if *t, const uint8_t m[6]) { (void)t; (void)m; return 0; }
int bpf_recv(bpf_if *t, uint8_t *b, size_t n, uint8_t s[6]) { ssize_t r = recv(t->fd, b, n, MSG_DONTWAIT); memcpy(s, mac, 6); return r > 0 ? (int)r : 0; }
int iface_scan(iface_info *o, int max) { (void)max; o[0] = (iface_info){ .link = true, .mtu = 1500 }; strcpy(o[0].name, "en3"); return 1; }
void iface_refresh(const char *n, bool *l, uint32_t *m) { (void)n; *l = true; *m = 1500; }
int dnssd_start(dispatch_queue_t x) { (void)x; return 0; }
const disc_rec *dnssd_table(void) { return none; }
bool eui64_mac(const struct in6_addr *a, uint8_t m[6]) { (void)a; (void)m; return false; }

static void ms(int n)
{
    uint64_t t = etad_now_ns();
    usleep((useconds_t)n * 1000);
    int l = (int)((etad_now_ns() - t) / MS) - n;
    if (l > late) late = l;
}

/* The first process watches this Mac while the scenes run, with a thread for each core: a scene's own threads miss a stop of the core that the player is on. */
static void *watch(void *x) { for (;;) ms(2); return x; }

/* ---- the receiver ---- */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static struct {
    uint16_t epoch, gen, old_gen;
    bool open, ahead, told, run, other;   /* other: another sender plays */
    uint32_t rate, grant;
    uint64_t t_run, at_run, audio, dry, old_at;
    eta_ahead song;
} r = { .epoch = 77 };
static int32_t *mem;
static bool away;                 /* nothing gets through, either way */
static int loss;                  /* packets in 100 */
static uint32_t memory = 3000000; /* frames it can store */
static bool dsd_dac;              /* its DAC takes DSD64 of 48 kHz's kind */
static bool cannot;               /* a receiver without all this */
static int opens, closes, aheads;
static uint32_t newest;           /* packets that reached past the grant */
/* what it played: runs of numbers that follow each other */
static struct { int32_t from, to; uint64_t t0, t1; } heard[1000000];
static int nh;

static void play(uint64_t now)
{
    if (!r.open) return;
    uint64_t have = eta_ahead_arrived_to(&r.song);
    if (!r.run) {
        uint64_t start = r.ahead ? r.rate / 2 : r.rate / 50;
        if (have - r.song.base >= start || (have > r.song.base && now - r.audio > 500 * MS)) { r.run = true; r.t_run = now; r.at_run = r.song.base; }
        else if (now - r.audio > 2000 * MS && now - r.dry > 2000 * MS) { r.open = false; r.told = r.ahead; r.old_gen = r.gen; r.old_at = r.song.base; }
        return;
    }
    uint64_t to = r.at_run + (now - r.t_run) * r.rate / 1000000000ull;
    bool dry = to >= have;
    if (dry) to = have;
    for (uint64_t p = r.song.base; p < to; p++) {
        int32_t v = mem[p % SIZE];
        if (!nh || heard[nh - 1].to != v) { assert(nh < 1000000); heard[nh].from = v; heard[nh++].t0 = now; }
        heard[nh - 1].to = v + 1;
        heard[nh - 1].t1 = now;
    }
    eta_ahead_pass(&r.song, to);
    if (dry) { r.run = false; r.dry = now; }
}

static uint8_t b[ETA_MAX_PACKET];
static void out(void) { if (!away) send(far, b, (size_t)eta_ctrl_finish(b), 0); }
#define T(tag, x, n) eta_ctrl_add_tlv(b, sizeof b, tag, x, n)
static void say(int type, uint16_t v)
{
    uint8_t p[2], ver = ETA_VERSION, st = r.open || r.other ? ETA_ST_STREAMING : ETA_ST_IDLE, id[ETA_DEVID_LEN], q[8];
    memset(id, 0xa1, sizeof id);
    eta_put16(p, v);
    eta_ctrl_begin(b, sizeof b, (uint8_t)type, r.epoch);
    if (type == ETA_T_CAPS) {
        uint8_t f[15], bu[8], mp[2];
        f[10] = ETA_FMT_DSD_U32_BE; eta_put32(f + 11, 96000);
        f[0] = f[5] = ETA_FMT_S32_LE; eta_put32(f + 1, 96000); eta_put32(f + 6, 48000);
        eta_put32(bu, 20000); eta_put32(bu + 4, 1000); eta_put16(mp, 1500);
        T(ETA_TAG_VERSIONS, &ver, 1); T(ETA_TAG_NAME, "Pretend", 7); T(ETA_TAG_FORMATS, f, dsd_dac ? 15 : 10); T(ETA_TAG_BUFFER_US, bu, 8);
        T(ETA_TAG_MAX_PACKET, mp, 2); T(ETA_TAG_STATE, &st, 1); T(ETA_TAG_DEVICE_ID, id, sizeof id);
        eta_put64(q, (uint64_t)memory * 8);
        if (!cannot) T(ETA_TAG_AHEAD_BYTES, q, 8);
    } else if (type == ETA_T_STATUS) {
        uint8_t run = r.other || (r.open && r.run), z[24] = { 0 };
        T(ETA_TAG_STATE, &st, 1); T(ETA_TAG_OUTPUT_RUNNING, &run, 1);
        if (r.open || r.other) {
            eta_put16(p, r.other ? 9999 : r.gen); T(ETA_TAG_GENERATION, p, 2);
            eta_put64(q, r.other ? 0 : r.song.base); T(ETA_TAG_PLAYED_POS, q, 8);
            T(ETA_TAG_COUNTERS, z, 24); T(ETA_TAG_OUTPUT_DELAY, z, 4);
            eta_put32(q, (uint32_t)(r.song.hi - r.song.base)); T(ETA_TAG_RING_LEVEL, q, 4);
            if (r.ahead && !r.other) { eta_put64(q, eta_ahead_arrived_to(&r.song)); T(ETA_TAG_ARRIVED_TO, q, 8); }
        } else if (r.told) {
            eta_put16(p, r.old_gen); T(ETA_TAG_GENERATION, p, 2);
            eta_put64(q, r.old_at); T(ETA_TAG_PLAYED_POS, q, 8);
        }
    } else T(type == ETA_T_PROBE_OK ? ETA_TAG_PROBE_SIZE : type == ETA_T_ERROR ? ETA_TAG_ERROR_CODE : ETA_TAG_GENERATION, p, 2);
    if (type == ETA_T_OPEN_OK && r.ahead) { eta_put32(q, r.grant); T(ETA_TAG_AHEAD_FRAMES, q, 4); }
    out();
    if (type == ETA_T_STATUS && r.open && r.ahead && r.song.n) {
        eta_ctrl_begin(b, sizeof b, ETA_T_NACK, r.epoch);
        eta_put16(p, r.gen); T(ETA_TAG_GENERATION, p, 2);
        eta_ahead_nack(&r.song, b, sizeof b);
        out();
    }
}

int bpf_send(bpf_if *t, const uint8_t dst[6], const void *buf, size_t len)
{
    (void)t; (void)dst;
    const uint8_t *k = buf;
    uint64_t now = etad_now_ns();
    if (away) return 0;
    pthread_mutex_lock(&mu);
    play(now);
    if (k[3] == ETA_T_AUDIO) {
        eta_audio_hdr h;
        assert(!eta_audio_hdr_read(k, len, &h));
        if (r.open && h.generation == r.gen && h.frames && !(loss && (int)(arc4random() % 100) < loss)) {
            r.audio = now;
            if (r.ahead && h.pos + h.frames > r.song.base + r.grant) newest++;
            else if (eta_ahead_add(&r.song, h.pos, h.pos + h.frames) > 0)
                for (int i = 0; i < h.frames; i++) mem[(h.pos + (uint64_t)i) % SIZE] = (int32_t)eta_get32(k + ETA_AUDIO_HDR + i * 8 + 4) >> 8;
        }
        pthread_mutex_unlock(&mu);
        return 0;
    }
    size_t off = ETA_CTRL_HDR; uint8_t tag, n; const uint8_t *v; uint16_t gen = 0, size = 0; uint32_t rate = 0, ahead = 0; bool take = false;
    while (eta_ctrl_next_tlv(k, ETA_CTRL_HDR + eta_get16(k + 6), &off, &tag, &v, &n) > 0) {
        if (tag == ETA_TAG_GENERATION) gen = eta_get16(v);
        if (tag == ETA_TAG_PROBE_SIZE) size = eta_get16(v);
        if (tag == ETA_TAG_RATE) rate = eta_get32(v);
        if (tag == ETA_TAG_AHEAD_FRAMES) ahead = eta_get32(v);
        if (tag == ETA_TAG_TAKEOVER) take = true;
    }
    if (k[3] == ETA_T_HELLO) say(ETA_T_CAPS, 0);
    if (k[3] == ETA_T_PROBE) say(ETA_T_PROBE_OK, size);
    if (k[3] == ETA_T_OPEN && r.other && !take) say(ETA_T_ERROR, ETA_ERR_BUSY);
    else if (k[3] == ETA_T_OPEN) {
        if (r.other) assert(!"took the receiver back from another sender");
        if (!r.open || r.gen != gen) {
            r.open = true; r.told = r.run = false; r.gen = gen; r.rate = rate; r.audio = r.dry = now;
            r.ahead = ahead && !cannot; r.grant = ahead < memory ? ahead : memory;
            eta_ahead_reset(&r.song);
            opens++; aheads += r.ahead;
        }
        say(ETA_T_OPEN_OK, gen);
    }
    if (k[3] == ETA_T_CLOSE) {
        if (r.open && r.gen == gen) { r.open = false; r.told = false; r.old_gen = gen; r.old_at = r.song.base; closes++; say(ETA_T_STATUS, 0); r.told = r.ahead; }   /* as Lyte OS: where it stopped comes only after the fade */
        else say(ETA_T_STATUS, 0);
    }
    pthread_mutex_unlock(&mu);
    return 0;
}
static void *clock_loop(void *x)
{
    (void)x;
    for (int i = 0;; i++) { ms(5); pthread_mutex_lock(&mu); play(etad_now_ns()); if (i % 20 == 0) say(ETA_T_STATUS, 0); pthread_mutex_unlock(&mu); }
    return NULL;
}

/* ---- the scenes ---- */
static int file(int s, uint32_t rate, uint32_t n)
{
    uint32_t h[11] = { 0x46464952, 36 + n * 6, 0x45564157, 0x20746d66, 16, 2u << 16 | 1, rate, rate * 6, 24u << 16 | 6, 0x61746164, n * 6 };
    FILE *f = tmpfile();
    fwrite(h, 4, 11, f);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = (uint32_t)s * SONG + i + 1;
        uint8_t k[6] = { 1, 2, 3, (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16) };
        fwrite(k, 1, 6, f);
    }
    fflush(f); lseek(fileno(f), 0, SEEK_SET);
    return dup(fileno(f));
}
static int dsf(uint32_t fs, uint32_t blocks)   /* silence, as DSD has it; at 48 kHz's DSD64 a block is 1024 frames of 96 kHz */
{
    uint8_t h[92] = "DSD ", b2[8192];
    uint64_t v[] = { 4, 28, 8, 32, 52, 8, 40, 1, 4, 48, 2, 4, 52, 2, 4, 56, fs, 4, 60, 1, 4, 64, blocks * 32768ull, 8, 72, 4096, 4, 84, 12 + blocks * 8192ull, 8 };
    memcpy(h + 28, "fmt ", 4); memcpy(h + 80, "data", 4);
    for (size_t i = 0; i < sizeof v / sizeof *v; i += 3) for (uint64_t k = 0; k < v[i + 2]; k++) h[v[i] + k] = (uint8_t)(v[i + 1] >> 8 * k);
    memset(b2, 0x69, sizeof b2);
    FILE *f = tmpfile();
    fwrite(h, 1, 92, f);
    while (blocks--) fwrite(b2, 1, sizeof b2, f);
    fflush(f); lseek(fileno(f), 0, SEEK_SET);
    return dup(fileno(f));
}
static void start(int n, const uint32_t rate[], const uint32_t frames[])
{
    static play_req q;
    const char *err;
    memset(&q, 0, sizeof q);
    q.file = true; q.n = n;
    for (int i = 0; i < n; i++) { q.fd[i] = file(i, rate[i], frames[i]); snprintf(q.name[i], sizeof q.name[i], "song %d", i); }
    assert(!play_start(&q, &err));
}
static bool begun(void) { pthread_mutex_lock(&mu); bool x = r.open && r.run; pthread_mutex_unlock(&mu); return x; }
#define UNTIL(x, most) do { int w_ = 0; while (!(x) && w_ < (most)) { ms(5); w_ += 5; } assert(x); } while (0)
static void end(void) { play_stop(); UNTIL(!play_active(), 2000); }
static void show(void) { for (int i = 0; i < nh; i++) fprintf(stderr, "heard %d..%d from %.3f to %.3f s\n", heard[i].from, heard[i].to, (heard[i].t0 - heard[0].t0) / 1e9, (heard[i].t1 - heard[0].t0) / 1e9); }
static play_status info(void) { play_status o; play_info(&o); return o; }
static char *json(void) { static char *j; free(j); j = control_status_json(); assert(j); return j; }
/* All of these songs, each frame once, in order */
static void whole(int n, const uint32_t frames[])
{
    int k = 0;
    show();
    for (int s = 0; s < n; s++) {
        int32_t at = s * SONG + 1, to = at + (int32_t)frames[s];
        for (; k < nh && at < to; k++) { assert(heard[k].from == at); at = heard[k].to; }
        assert(at == to);
    }
    assert(k == nh);
}
#define HZ 96000u
static const uint32_t one[8] = { HZ, HZ, HZ, HZ, HZ, HZ, HZ, HZ };

static void songs(void)   /* three in one stream, 5 packets in 100 lost */
{
    uint32_t len[3] = { HZ * 2, HZ * 3 / 2, HZ * 2 };
    loss = 5;
    start(3, one, len);
    UNTIL(begun(), 1000);
    while (play_active()) {   /* the name and the time are those of what is heard */
        ms(20);
        play_status o = info();
        pthread_mutex_lock(&mu); int32_t v = nh ? heard[nh - 1].to - 1 : 1; bool open = r.open; pthread_mutex_unlock(&mu);
        double at = v % SONG / (double)HZ, off = o.position_s - at;
        if (o.active && open && at > 0.2 && at < 1.3) { assert(o.index == v / SONG); assert(off > -0.15 && off < 0.15); }
    }
    assert(opens == 1 && aheads == 1 && !newest);
    for (int i = 1; i < nh; i++) assert(heard[i].t0 - heard[i - 1].t1 < 40 * MS);   /* no gap between them */
    whole(3, len);
    UNTIL(closes == 1, 500);
}
static void break_(void)   /* the network goes away for less than what is stored, twice */
{
    uint32_t len[1] = { HZ * 8 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    for (int i = 0; i < 2; i++) { ms(1200); away = true; ms(2200); assert(strstr(json(), "\"state\":\"STREAMING\"")); assert(strtod(strstr(json(), "\"stored_s\":") + 11, NULL) > 0.5); away = false; }
    UNTIL(!play_active(), 9000);
    assert(opens == 1 && nh == 1);
    whole(1, len);
}
static void dry(void)   /* for longer: the music stops, and goes on where it stopped */
{
    uint32_t len[1] = { HZ * 5 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    ms(300); away = true; ms(6500); away = false;
    UNTIL(!play_active(), 9000);
    assert(opens == 2 && aheads == 2);
    whole(1, len);
}
static void ended(void)   /* the song ends while it is away: it isn't played again */
{
    uint32_t len[1] = { HZ * 3 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    ms(900); away = true; ms(5500); away = false;
    UNTIL(!play_active(), 3000);
    assert(opens == 1);
    whole(1, len);
}
static void buttons(void)   /* pause and go on at random moments; then next, back and a jump */
{
    uint32_t len[3] = { HZ * 4, HZ * 4, HZ * 9 };
    loss = 2;
    start(3, one, len);
    for (int i = 0; i < 10; i++) {
        ms(100 + (int)arc4random_uniform(400));
        play_pause();
        ms(300); pthread_mutex_lock(&mu); int n = nh; int32_t to = nh ? heard[nh - 1].to : 0; pthread_mutex_unlock(&mu);
        ms((int)arc4random_uniform(100)); pthread_mutex_lock(&mu); assert(n == nh && (!nh || to == heard[nh - 1].to)); pthread_mutex_unlock(&mu);   /* it stopped */
        assert(info().paused && !info().pausing);
        play_resume();
    }
    show();
    for (int i = 1; i < nh; i++) assert(heard[i].from == heard[i - 1].to);
    int song = info().index, n;
    loss = 0;
    ms(300); play_skip(1); ms(500);   /* heard within half a second */
    assert(info().index == song + 1 && heard[nh - 1].from == (song + 1) * SONG + 1);
    play_skip(-1); ms(500);   /* less than 3 s in: the one before */
    assert(info().index == song && heard[nh - 1].from == song * SONG + 1);
    play_seek(2); ms(500);
    show();
    assert(heard[nh - 1].from == song * SONG + (int)HZ * 2 + 1);
    for (int i = 0; i < 20; i++) { ms((int)arc4random_uniform(60)); play_toggle(); if (i % 5 == 0) play_seek(i * 0.1); }   /* wildly */
    play_resume(); play_skip(1); ms(900); n = nh;
    show();
    assert(info().index == song + 1 && heard[n - 1].from == (song + 1) * SONG + 1);
    end();
    UNTIL(!r.open, 500);
}
static void slow_next(void)   /* the song that was chosen takes long to open: what was heard last stays shown, not one that is only stored */
{
    static play_req q;
    const char *err;
    int e[2];
    assert(!pipe(e));
    q = (play_req){ .file = true, .n = 3, .start = 1, .fd = { e[0], file(1, HZ, HZ * 4), file(2, HZ, HZ * 2) }, .name = { "slow", "heard", "stored" } };
    assert(!play_start(&q, &err));
    UNTIL(begun(), 1000);
    ms(1500); double was = info().position_s; play_skip(-1); ms(200);
    play_status o = info();
    assert(was > 0.2 && o.index == 1 && !strcmp(o.name, "heard") && o.duration_s == 4 && o.position_s >= was && o.position_s < was + 0.5);
    assert(write(e[1], (uint8_t[16]){ "ETALIVE1\x00\x77\x01\0\x18\1" }, 16) == 16);   /* there it is */
    UNTIL(!info().index, 1000);
    end();
    close(e[1]);
}
static void away_pause(void)   /* pause without a network: it plays on, and stops when it hears of it */
{
    uint32_t len[1] = { HZ * 9 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    ms(1200); away = true; ms(300); play_pause(); ms(1500);
    assert(info().pausing && strstr(json(), "\"state\":\"pausing\""));
    assert(r.open && nh == 1);
    away = false; ms(1600);
    assert(!r.open && !info().pausing && info().paused);
    double at = info().position_s, was = (heard[nh - 1].to - 1) / (double)HZ;
    assert(at - was < 0.02 && at - was > -0.02);
    play_resume(); ms(900);
    assert(nh == 1 || heard[1].from == heard[0].to);
    assert(opens == 2);
    end();
}
static void restart(void)   /* the receiver starts anew: its memory is gone */
{
    uint32_t len[1] = { HZ * 6 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    ms(1000);
    pthread_mutex_lock(&mu); uint32_t was = r.rate; memset(&r, 0, sizeof r); r.epoch = 78; r.rate = was; pthread_mutex_unlock(&mu);
    UNTIL(!play_active(), 9000);
    show();
    assert(nh <= 2 && opens == 2 && heard[nh - 1].from <= heard[0].to && (nh == 1 || heard[0].to - heard[1].from < (int)HZ / 5) && heard[nh - 1].to == (int)len[0] + 1);
}
static void taken(void)   /* another Mac takes it while we don't hear each other; we go on when that one stops */
{
    uint32_t len[1] = { HZ * 6 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    ms(1000); away = true; ms(700);
    pthread_mutex_lock(&mu); r.open = r.told = false; r.other = true; pthread_mutex_unlock(&mu);
    away = false; ms(3000);
    assert(opens == 1 && strstr(json(), "another sender"));
    pthread_mutex_lock(&mu); r.other = false; pthread_mutex_unlock(&mu);
    UNTIL(opens == 2, 2500);
    UNTIL(!play_active(), 9000);
    show();
    assert(heard[nh - 1].to == (int)len[0] + 1 && heard[1].from <= heard[0].to);
}
static void unpaired(void)   /* the receiver doesn't play on what it has stored; here it pairs again by itself, and the song goes on */
{
    uint32_t len[1] = { HZ * 5 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    ms(1000); assert(!control_pair_reset() && closes == 1);
    UNTIL(!play_active(), 9000);
    show();
    assert(opens == 2 && heard[nh - 1].to == (int)len[0] + 1 && (nh == 1 || (heard[1].from <= heard[0].to && heard[0].to - heard[1].from < (int)HZ / 5)));
}
static void standby(void)   /* while a song plays: it is paused, and the next press plays on from there */
{
    const char *err;
    uint32_t len[1] = { HZ * 9 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    ms(1000); assert(!control_set_sender_mode("standby", &err)); ms(600);
    assert(!r.open && play_active() && info().paused && opens == 1);
    play_toggle(); UNTIL(begun(), 1500); ms(300);
    show();
    assert(control_sender_mode() == SENDER_NORMAL && !info().paused && (nh == 1 || heard[1].from == heard[0].to));
    end();
}
static void formats(void)   /* another rate: another stream, once the first has been played */
{
    uint32_t len[3] = { HZ * 3 / 2, 48000 * 2, HZ }, rate[3] = { HZ, 48000, HZ };
    start(3, rate, len);
    UNTIL(!play_active(), 12000);
    assert(opens == 3 && aheads == 3);
    whole(3, len);
}
static void small(void)   /* a song larger than the memory */
{
    uint32_t len[1] = { HZ * 9 };
    memory = HZ * 3; loss = 3;
    start(1, one, len);
    UNTIL(!play_active(), 13000);
    assert(opens == 1 && nh == 1 && !newest);
    whole(1, len);
}
static void setting(void)   /* off and on in the middle of a song; and a receiver that can't */
{
    uint32_t len[1] = { HZ * 6 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    ms(700); assert(!control_set_ahead(false)); ms(1200);
    assert(opens == 2 && aheads == 1 && !r.ahead && begun());
    assert(!control_set_ahead(true)); ms(1200);
    show();
    assert(opens == 3 && aheads == 2 && r.ahead);
    for (int i = 1; i < nh; i++) assert(abs(heard[i].from - heard[i - 1].to) < (int)HZ / 25);   /* the old way, a stop loses its 20 ms */
    end();
    UNTIL(!r.open, 1500);
    assert(strstr(json(), "\"ahead\":true,\"ahead_can\":true,\"ahead_why\":null"));
    cannot = true; pthread_mutex_lock(&mu); r.epoch++; pthread_mutex_unlock(&mu); ms(1500);
    assert(strstr(json(), "\"ahead_can\":false,\"ahead_why\":\"the receiver can't store songs\""));
    nh = 0;
    start(1, one, len);
    UNTIL(begun(), 1000);
    assert(!r.ahead);
    end();
}

static void skips(void)   /* the ordinary way: a quick receiver opens the next stream within 1 ms, and up to 1.2.5 every seventh skip was 2 s of silence */
{
    uint32_t len[8] = { HZ * 2, HZ * 2, HZ * 2, HZ * 2, HZ * 2, HZ * 2, HZ * 2, HZ * 2 };   /* no more: the numbers have 24 bits */
    cannot = true;
    start(8, one, len);
    UNTIL(begun(), 1000);
    for (int i = 0, song = 0; i < 28; i++) {   /* to the last and back, twice */
        int dir = i / 7 % 2 ? -1 : 1;
        ms(100 + (int)arc4random_uniform(150));
        play_skip(dir);
        song += dir;
        UNTIL(heard[nh - 1].from == song * SONG + 1, 600);
    }
    end();
}

static void files(int n, const int fd[])
{
    static play_req q;
    const char *err;
    memset(&q, 0, sizeof q);
    q.file = true; q.n = n;
    for (int i = 0; i < n; i++) { q.fd[i] = fd[i]; snprintf(q.name[i], sizeof q.name[i], "file %d", i); }
    assert(!play_start(&q, &err));
}
static void no_dsd(void)   /* DSD to a DAC without it: as PCM, in the stream of the songs around it. What can't be played at all is skipped and said, and nothing waits */
{
    const char *err;
    assert(!control_set_album_queue(false) && strstr(json(), "\"album_queue\":false") && !control_set_album_queue(true) && strstr(json(), "\"album_queue\":true"));
    assert(control_set_dither("maybe", &err) && strstr(json(), "\"dither\":\"auto\""));
    files(5, (int[]){ file(0, HZ, HZ), dsf(3072000, 94), dsf(2822400, 90), file(2, 192000, 192000), file(3, HZ, HZ) });
    UNTIL(info().index == 1, 4000);
    play_status p = info();
    assert(p.dsd_rate == 3072000 && !p.dop && !p.exact && p.phys == ETA_SHM_PHYS_S24_3 && p.rate == HZ);
    UNTIL(!play_active(), 9000);
    assert(opens == 1 && heard[0].from == 1 && heard[0].to == HZ + 1 && heard[nh - 1].from == 3 * SONG + 1 && heard[nh - 1].to == 3 * SONG + HZ + 1);
    int32_t least = 9, most = -9; uint32_t n = 0;
    for (int i = 1; i < nh - 1; i++) for (int32_t v = heard[i].from; v < heard[i].to; v++, n++) { if (v < least) least = v; if (v > most) most = v; }
    assert(n == 94 * 1024 && least >= -4 && most <= 4 && most - least >= 2);   /* the dither, and nothing else */
    assert(strstr(json(), "Skipped a song: the DAC can't play 192 kHz"));
    assert(!control_set_dither("off", &err) && !control_set_dsd(DSD_NATIVE));
    nh = 0;
    files(2, (int[]){ dsf(3072000, 47), dsf(2822400, 9) });
    UNTIL(!play_active(), 5000);
    least = 9; most = -9;
    for (int i = 0; i < nh; i++) { if (heard[i].from < least) least = heard[i].from; if (heard[i].to - 1 > most) most = heard[i].to - 1; }
    assert(opens == 2 && nh && most - least <= 1 && strstr(json(), "can't play DSD64") && strstr(json(), "\"dither\":\"off\""));   /* bypassed */
}
static void other_dac(void)   /* DSD as it is, until another DAC is there that doesn't take it: goes on as PCM, where it was */
{
    dsd_dac = true; pthread_mutex_lock(&mu); r.epoch++; pthread_mutex_unlock(&mu); ms(1500);
    files(1, (int[]){ dsf(3072000, 376) });   /* 4 s */
    UNTIL(begun(), 1500);
    assert(info().phys == ETA_SHM_PHYS_DSD32 && info().exact);
    ms(1500);
    dsd_dac = false; pthread_mutex_lock(&mu); uint16_t e = r.epoch; memset(&r, 0, sizeof r); r.epoch = (uint16_t)(e + 1); pthread_mutex_unlock(&mu);
    UNTIL(info().phys == ETA_SHM_PHYS_S24_3 && begun(), 4000);
    play_status p = info();
    assert(!p.exact && p.dsd_rate == 3072000 && p.position_s > 0.8 && p.position_s < 3);
    UNTIL(!play_active(), 6000);
}

static void feed_(void)   /* crossfeed while a song is stored in the receiver: sent again from what is heard, once, though a slider moved */
{
    const char *err;
    uint32_t len[1] = { HZ * 5 };
    start(1, one, len);
    UNTIL(begun(), 1000);
    ms(1000);
    assert(control_set_feed("loud", &err) && strstr(json(), "\"crossfeed\":\"off\"") && strstr(json(), "\"bit_perfect\":true"));
    assert(!control_set_feed("6 700 280", &err)); ms(50); assert(!control_set_feed("3 700 280", &err)); ms(50); assert(!control_set_feed("0 0 0", &err));   /* mono: half of each side */
    ms(600);
    assert(opens == 2 && strstr(json(), "\"crossfeed\":\"0 0 0\"") && !strstr(json(), "\"bit_perfect\":true") && strstr(json(), "\"crossfeed\":true,\"to_rate\":"));
    UNTIL(!play_active(), 9000);
    int32_t was = heard[0].to, first = 2 * heard[1].from - 0x030201, last = 2 * heard[nh - 1].to - 0x030201;
    assert(opens == 2 && heard[0].from == 1 && nh > 1000 && abs(first - was) < (int)HZ / 5 && abs(last - (int32_t)len[0]) < 9);
}
/* A radio station: frames as they come, numbered as a song's; hush: nothing comes */
static int air = -1;
static volatile bool hush, cut;   /* cut: etad has closed its end */
static volatile int sent;
static void *station(void *x)
{
    (void)x;
    signal(SIGPIPE, SIG_IGN);
    uint8_t h[16] = "ETALIVE1\x00\x77\x01\0\x18\1";   /* 96 kHz, 24 bits, exact */
    if (write(air, h, 16) != 16) return NULL;
    static uint8_t p[HZ * 6];
    uint64_t due = etad_now_ns();
    for (int n = (int)HZ;; n = (int)HZ / 50) {   /* a second at once, then as it plays: by the clock, for sleeps are late, and one after the other they'd leave it dry */
        for (int i = 0; i < n; i++) { uint32_t v = (uint32_t)++sent; uint8_t *k = p + i * 6; k[0] = 1; k[1] = 2; k[2] = 3; k[3] = (uint8_t)v; k[4] = (uint8_t)(v >> 8); k[5] = (uint8_t)(v >> 16); }
        for (int at = 0; at < n * 6;) { ssize_t k = write(air, p + at, (size_t)(n * 6 - at)); if (k <= 0) { cut = true; return NULL; } at += (int)k; }
        due += 20 * MS;
        while (etad_now_ns() < due) usleep(1000);
        while (hush) { usleep(1000); due = etad_now_ns(); }
    }
}
static void radio(void)   /* never sent ahead; every frame once; silence in a gap; Stop closes the pipe; then a song as always */
{
    int e[2], done = 0;
    pthread_t t;
    assert(!pipe(e));
    air = e[1];
    pthread_create(&t, NULL, station, NULL);
    files(1, e);
    UNTIL(begun(), 1500);
    assert(info().active && info().exact && info().duration_s == 0 && strstr(json(), "\"live\":true"));
    ms(2000);
    hush = true; ms(2500); assert(play_active() && r.open); hush = false;   /* longer than what is stored */
    ms(2000);
    pthread_mutex_lock(&mu);
    int at = 0, gaps = 0, bad = 0;
    for (int i = 0; i < nh; i++) {
        if (heard[i].to == 1) { gaps += at > 0 && heard[i - 1].to != 1; continue; }
        if (heard[i].from != at + 1 && (at || heard[i].from)) fprintf(stderr, "at %.3f s: %d came after %d\n", (heard[i].t0 - heard[0].t0) / 1e9, heard[i].from, at), bad++;
        at = heard[i].to - 1;   /* the first run may begin with the silence, a 0 */
    }
    done = sent;
    pthread_mutex_unlock(&mu);
    fprintf(stderr, "heard %d of %d frames, %d gaps, %d streams\n", at, done, gaps, opens);
    assert(!bad && gaps == 1 && aheads == 0 && opens == 1 && at > 3 * (int)HZ && done - at < 2 * (int)HZ);
    play_pause(); ms(500); play_resume(); ms(1000);   /* the app stops it instead; another one's Pause mustn't hurt */
    assert(play_active() && heard[nh - 1].to > at);
    end();
    UNTIL(cut, 1000);
    ms(300); nh = 0;
    uint32_t len[1] = { HZ };
    start(1, one, len);
    UNTIL(begun(), 1500);
    UNTIL(!play_active(), 4000);
    assert(aheads == 1);
    whole(1, len);
}
static void no_radio(void)   /* one that isn't there yet, one that went, and one that comes late */
{
    char f[] = "/tmp/ahead-pipe-XXXXXX", p[40];
    assert(mkdtemp(f)); snprintf(p, sizeof p, "%s/p", f);
    int e[2], in;
    pthread_t t;
    assert(!pipe(e)); files(1, e); ms(300); assert(play_active());
    play_stop(); UNTIL(!play_active(), 300); close(e[1]);   /* Stop is at once */
    assert(!pipe(e)); files(1, e); ms(300); assert(play_active());
    close(e[1]); UNTIL(!play_active(), 300);   /* it goes without a sound */
    assert(!mkfifo(p, 0600)); in = open(p, O_RDONLY | O_NONBLOCK); close(open(p, O_WRONLY)); unlink(p);
    files(1, &in); UNTIL(!play_active(), 300);   /* it went before we looked */
    assert(!mkfifo(p, 0600)); in = open(p, O_RDONLY | O_NONBLOCK);
    files(1, &in); ms(1000); assert(play_active());
    air = open(p, O_WRONLY); unlink(p); rmdir(f); pthread_create(&t, NULL, station, NULL);
    UNTIL(begun(), 1500); end();
}
static void other_dac_live(void) { cannot = true; other_dac(); }

static const struct { const char *name; void (*f)(void); } scene[] = {
    { "three songs, 5% lost", songs }, { "breaks shorter than what is stored", break_ }, { "a break that is longer", dry }, { "the end during a break", ended },
    { "pause, next, back, jump", buttons }, { "the next one takes long to open", slow_next }, { "a pause during a break", away_pause }, { "the receiver restarts", restart }, { "another sender takes it", taken },
    { "unpaired", unpaired }, { "standby, and play pressed", standby },
    { "songs in other formats", formats }, { "a song larger than the memory", small }, { "switched off and on; an older receiver", setting }, { "28 skips, not sent ahead", skips },
    { "DSD to a DAC without it", no_dsd }, { "another DAC, without DSD", other_dac }, { "the same, not sent ahead", other_dac_live },
    { "crossfeed, set while a song plays", feed_ }, { "a radio station, which isn't", radio }, { "a station that doesn't come, or late", no_radio } };
#define N (int)(sizeof scene / sizeof *scene)

static bool busy(int st) { return WIFEXITED(st) && (WEXITSTATUS(st) == 2 || (WEXITSTATUS(st) == 1 && late > 5)); }
static pid_t run(const char *me, int i)
{
    pid_t p = fork();
    if (!p) { char t[8]; snprintf(t, sizeof t, "%d", i); if (!getenv("AHEAD_LOG")) freopen("/dev/null", "w", stderr); execl(me, me, t, NULL); _exit(1); }
    return p;
}

int main(int argc, char **argv)
{
    pid_t p[N];
    int bad = 0, k = argc > 1 ? atoi(argv[1]) : -1;
    if (k < 0) {
        setenv("ASAN_OPTIONS", "abort_on_error=0:exitcode=86", 0); setenv("UBSAN_OPTIONS", "exitcode=86", 0);   /* 1 and 2 are a scene's own */
        for (long i = sysconf(_SC_NPROCESSORS_ONLN); i > 0; i--) { pthread_t t; assert(!pthread_create(&t, NULL, watch, NULL)); }
        for (int i = 0; i < N; i++) p[i] = run(argv[0], i);
        for (int i = 0; i < N; i++) {
            int st; waitpid(p[i], &st, 0);
            for (int n = 0; n < 8 && busy(st); n++) { printf("again, this Mac was busy, up to %d ms: %s\n", late, scene[i].name); fflush(stdout); late = 0; waitpid(run(argv[0], i), &st, 0); }
            printf("%s songs sent ahead: %s\n", st ? "FAULT" : "ok  ", scene[i].name); bad |= st;
        }
        return !!bad;
    }
    mem = malloc(SIZE * sizeof *mem);
    W.shm = calloc(1, sizeof *W.shm); W.shm->ring_bytes = ETA_SHM_RING_BYTES;
    int fds[2], big = 1 << 20; assert(!socketpair(AF_UNIX, SOCK_DGRAM, 0, fds));
    for (int i = 0; i < 2; i++) { setsockopt(fds[i], SOL_SOCKET, SO_RCVBUF, &big, sizeof big); setsockopt(fds[i], SOL_SOCKET, SO_SNDBUF, &big, sizeof big); }
    ifs[0].fd = fds[0]; far = fds[1];
    char dir[] = "/tmp/ahead-XXXXXX", f[80]; assert(mkdtemp(dir));
    snprintf(f, sizeof f, "%s/ahead", dir); FILE *o = fopen(f, "w"); fputs("on\n", o); fclose(o);
    etad_cfg cfg = { dir, "auto" };
    control_start(&cfg, ifs, 1); sender_start();
    pthread_t t; pthread_create(&t, NULL, clock_loop, NULL);
    ms(1200);
    scene[k].f();
    snprintf(f, sizeof f, "rm -rf %s", dir); system(f);
    return 0;
}
