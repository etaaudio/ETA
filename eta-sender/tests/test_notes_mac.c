/* What the Mac sends for ETA Player, packet by packet: the real player, control.c and sending thread, and a receiver in memory
 * that keeps every packet. Five notes at 192 kHz, whose right channel numbers the frames, with pauses at random moments: every
 * stream must begin at its first frame, where the last one's fade began or ended, with nothing missing, silent or out of order.
 * It takes about 15 s. make -C mac test-etad. By hand: test_notes_mac <log> <send cycle, us> <0: a pause after each note, 1: at
 * random, 2: at random, over two songs> prints every stream in mode 0.
 * SPDX-License-Identifier: MIT */
#include "etad.h"
#include "eta_proto.h"
#include <assert.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#define RATE 192000u
const uint8_t etad_broadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static const uint8_t mac[6] = { 2, 0, 0, 0, 0, 1 };
static bpf_if ifs[1] = { { .name = "en3", .mtu = 1500, .ufd = -1 } };
static int far;
static disc_rec none[DISC_MAX];
int bpf_set_peer(bpf_if *t, const uint8_t m[6]) { (void)t; (void)m; return 0; }
int bpf_recv(bpf_if *t, uint8_t *b, size_t n, uint8_t s[6]) { ssize_t r = recv(t->fd, b, n, MSG_DONTWAIT); memcpy(s, mac, 6); return r > 0 ? (int)r : 0; }
static _Atomic bool slow;   /* the list of adapters takes long, on the queue that hears the receiver */
int iface_scan(iface_info *o, int max) { (void)max; if (slow) usleep(33000); o[0] = (iface_info){ .link = true, .mtu = 1500 }; strcpy(o[0].name, "en3"); return 1; }
void iface_refresh(const char *n, bool *l, uint32_t *m) { (void)n; *l = true; *m = 1500; }
int dnssd_start(dispatch_queue_t x) { (void)x; return 0; }
const disc_rec *dnssd_table(void) { return none; }
bool eui64_mac(const struct in6_addr *a, uint8_t m[6]) { (void)a; (void)m; return false; }
/* what it got */
typedef struct { uint64_t t; uint16_t gen, n; uint32_t seq; uint64_t pos; uint32_t at; } pk;
static pk *K; static _Atomic uint32_t nk; static uint8_t *A; static uint32_t na;
typedef struct { uint64_t t; char what[24]; uint16_t gen; } ev;
static ev E[4000]; static _Atomic int ne;
static uint64_t t0; static int late;
static void note(const char *w, uint16_t g) { int i = atomic_fetch_add(&ne, 1); if (i < 4000) { E[i].t = etad_now_ns(); E[i].gen = g; strlcpy(E[i].what, w, 24); } }
/* the receiver */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static struct { bool open; uint16_t gen; uint64_t hi, t_run; bool run; int idle, dry; } rx;
static bool deaf;   /* a dropout: nothing it says arrives */
static void say(int type, uint16_t v)
{
    if (deaf) return;
    uint8_t b[600], p[2], ver = ETA_VERSION, st, id[ETA_DEVID_LEN];
    memset(id, 0xa1, sizeof id);
    eta_put16(p, v);
    eta_ctrl_begin(b, sizeof b, (uint8_t)type, 77);
#define T(tag, x, n) eta_ctrl_add_tlv(b, sizeof b, tag, x, n)
    st = rx.open ? ETA_ST_STREAMING : ETA_ST_IDLE;
    if (type == ETA_T_CAPS) {
        uint8_t f[10], bu[8], mp[2];
        f[0] = ETA_FMT_S32_LE; eta_put32(f + 1, RATE);
        eta_put32(bu, 20000); eta_put32(bu + 4, 1000); eta_put16(mp, 1500);
        T(ETA_TAG_VERSIONS, &ver, 1); T(ETA_TAG_NAME, "Pretend", 7); T(ETA_TAG_FORMATS, f, 5); T(ETA_TAG_BUFFER_US, bu, 8);
        T(ETA_TAG_MAX_PACKET, mp, 2); T(ETA_TAG_STATE, &st, 1); T(ETA_TAG_DEVICE_ID, id, sizeof id);
    } else if (type == ETA_T_STATUS) {
        uint8_t run = rx.open && rx.run, z[24] = { 0 }, pl[8], q[4];
        T(ETA_TAG_STATE, &st, 1); T(ETA_TAG_OUTPUT_RUNNING, &run, 1);
        if (rx.open) {
            uint64_t played = rx.run ? (etad_now_ns() - rx.t_run) * RATE / 1000000000ull : 0;
            if (played > rx.hi) { rx.dry++; played = rx.hi; rx.t_run = etad_now_ns() - played * 1000000000ull / RATE; }
            eta_put64(pl, played); eta_put32(q, (uint32_t)(rx.hi - played)); eta_put16(p, rx.gen);
            T(ETA_TAG_GENERATION, p, 2); T(ETA_TAG_PLAYED_POS, pl, 8); T(ETA_TAG_COUNTERS, z, 24); T(ETA_TAG_OUTPUT_DELAY, z, 4); T(ETA_TAG_RING_LEVEL, q, 4);
        }
    } else T(type == ETA_T_PROBE_OK ? ETA_TAG_PROBE_SIZE : ETA_TAG_GENERATION, p, 2);
    send(far, b, (size_t)eta_ctrl_finish(b), 0);
}
int bpf_send(bpf_if *t, const uint8_t dst[6], const void *buf, size_t len)
{
    (void)t; (void)dst;
    const uint8_t *b = buf;
    if (b[3] == ETA_T_AUDIO) {
        eta_audio_hdr h;
        assert(!eta_audio_hdr_read(b, len, &h));
        uint32_t i = atomic_load(&nk);
        size_t n = len - ETA_AUDIO_HDR;
        assert(i < 4000000 && na + n < 400u << 20);
        K[i] = (pk){ etad_now_ns(), h.generation, h.frames, h.seq, h.pos, na };
        memcpy(A + na, b + ETA_AUDIO_HDR, n); na += n;
        atomic_store(&nk, i + 1);
        pthread_mutex_lock(&mu);
        if (rx.open && h.generation == rx.gen) {
            if (rx.run && h.frames && (etad_now_ns() - rx.t_run) * RATE / 1000000000ull > rx.hi) late++;   /* it ran dry with more to come */
            rx.hi = h.pos + h.frames;
            if (!rx.run && rx.hi >= RATE / 50) { rx.run = true; rx.t_run = etad_now_ns(); }
        } else note("AUDIO, NOT OPEN", h.generation);
        pthread_mutex_unlock(&mu);
        return 0;
    }
    size_t off = ETA_CTRL_HDR; uint8_t tag, n; const uint8_t *v; uint16_t gen = 0, size = 0;
    while (eta_ctrl_next_tlv(b, ETA_CTRL_HDR + eta_get16(b + 6), &off, &tag, &v, &n) > 0) {
        if (tag == ETA_TAG_GENERATION) gen = eta_get16(v);
        if (tag == ETA_TAG_PROBE_SIZE) size = eta_get16(v);
    }
    pthread_mutex_lock(&mu);
    if (b[3] == ETA_T_HELLO) say(ETA_T_CAPS, 0);
    if (b[3] == ETA_T_PROBE) say(ETA_T_PROBE_OK, size);
    if (b[3] == ETA_T_OPEN) { note("OPEN", gen); if (!rx.open || rx.gen != gen) { int d = rx.dry; memset(&rx, 0, sizeof rx); rx.dry = d; rx.open = true; rx.gen = gen; } say(ETA_T_OPEN_OK, gen); }
    if (b[3] == ETA_T_CLOSE) { note("CLOSE", gen); if (rx.gen == gen) rx.open = false; say(ETA_T_STATUS, 0); }
    pthread_mutex_unlock(&mu);
    return 0;
}
static void *status_loop(void *x) { (void)x; for (;;) { usleep(20000); pthread_mutex_lock(&mu); say(ETA_T_STATUS, 0); pthread_mutex_unlock(&mu); } return NULL; }

static int32_t s24(const uint8_t *p) { return (int32_t)((uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24) >> 8; }
static uint32_t bad; static double most_lead;
static uint32_t report(uint32_t from, uint32_t total, bool print)   /* streams from packet `from` on */
{
    uint32_t end = atomic_load(&nk);
    uint32_t expect = 0; bool first = true;
    for (uint32_t i = from; i < end;) {
        uint32_t j = i; uint64_t pos = K[i].pos; uint32_t frames = 0; bool order = K[i].pos == 0 && K[i].seq == 0;
        while (j < end && K[j].gen == K[i].gen) { order &= K[j].pos == pos && K[j].seq == j - i; pos += K[j].n; frames += K[j].n; j++; }
        const uint8_t *a = A + K[i].at;   /* contiguous: packets are stored one after the other */
        uint32_t lead = 0; while (lead < frames && s24(a + lead * 8 + 4) == 0) lead++;
        uint32_t idx = lead < frames ? (uint32_t)s24(a + lead * 8 + 4) - 1 : 0, ex = 0;
        while (lead + ex < frames && (uint32_t)s24(a + (lead + ex) * 8 + 4) == idx + ex + 1) ex++;
        uint32_t f = 0, wrong = 0; double worst = 0;   /* fade: the marks go on, scaled down */
        while (lead + ex + f < frames) { double g = (double)s24(a + (lead + ex + f) * 8 + 4) / (idx + ex + f + 1); if (g > 1 || (f && g > worst + 1e-3)) wrong++; worst = g; if (s24(a + (lead + ex + f) * 8 + 4) == 0) break; f++; }
        uint32_t tail = frames - lead - ex - f, noise = 0;
        for (uint32_t k = lead + ex + f; k < frames; k++) noise += s24(a + k * 8 + 4) != 0;
        long hole = first ? (long)idx : (long)idx - (long)expect;
        uint64_t big = 0; for (uint32_t k = i + 1; k < j; k++) if (K[k].t - K[k - 1].t > big) big = K[k].t - K[k - 1].t;
        bool ok = order && !lead && !wrong && !noise && hole <= 1 && hole >= -(long)(RATE / 1000) * 2;
        if (print || !ok) printf("%s stream %u: %7.1f ms, begins at file %8.2f ms (%+ld frames against the last), silent start %u, exact %8.2f ms, fade %5.2f ms, zeros after %u, positions %s, longest wait %.1f ms\n",
            ok ? "  ok " : "FAULT", K[i].gen, (K[i].t - t0) / 1e6, idx * 1000.0 / RATE, hole, lead, ex * 1000.0 / RATE, f * 1000.0 / RATE, tail, order ? "right" : "WRONG", big / 1e6);
        bad += !ok;
        expect = idx + ex + f; first = false; { uint32_t q = i; while (q < j && K[q].t - K[i].t < 5000000) q++; double lead_ms = (K[q - 1].pos + K[q - 1].n) * 1000.0 / RATE - (K[q - 1].t - K[i].t) / 1e6; if (lead_ms > most_lead) most_lead = lead_ms; } i = j;
    }
    long left = (long)total - (long)expect;
    if (left > 1 || left < -1) { bad++; printf("FAULT the end: %ld frames of the file never came\n", left); }
    return end;
}
static void ms(int n) { usleep((useconds_t)n * 1000); }
/* wait, and watch the position shown: it goes on with the time or stands still, and never jumps */
static double shown; static uint64_t shown_at; static int jumps, shown_song;
static void watch(int msec)
{
    for (uint64_t end = etad_now_ns() + (uint64_t)msec * 1000000; etad_now_ns() < end; ms(5)) {
        play_status z; play_info(&z);
        uint64_t now = etad_now_ns();
        if (!z.active) return;
        double d = z.position_s - shown;
        if (shown_at && z.index == shown_song && (d < -0.1 || d > (double)(now - shown_at) / 1e9 + 0.1)) { if (jumps++ < 5) printf("FAIL the position jumps from %.3f to %.3f s\n", shown, z.position_s); }
        shown = z.position_s; shown_at = now; shown_song = z.index;
    }
}

int main(int argc, char **argv)
{
    static char *def[] = { "", "/tmp/eta-test-notes.log", "500", "2" };
    bool by_hand = argc == 4;
    if (!by_hand) argv = def;
    freopen(argv[1], "w", stderr);
    K = calloc(4000000, sizeof *K); A = malloc(400u << 20);
    W.shm = calloc(1, sizeof *W.shm); W.shm->ring_bytes = ETA_SHM_RING_BYTES;
    int fds[2], big = 1 << 20; assert(!socketpair(AF_UNIX, SOCK_DGRAM, 0, fds));
    for (int i = 0; i < 2; i++) { setsockopt(fds[i], SOL_SOCKET, SO_RCVBUF, &big, sizeof big); setsockopt(fds[i], SOL_SOCKET, SO_SNDBUF, &big, sizeof big); }
    ifs[0].fd = fds[0]; far = fds[1];
    char dir[] = "/tmp/rec-XXXXXX", cy[64]; assert(mkdtemp(dir));
    snprintf(cy, sizeof cy, "%s/cycle_us", dir); FILE *cf = fopen(cy, "w"); fprintf(cf, "%s\n", argv[2]); fclose(cf);
    etad_cfg cfg = { dir, "auto" };
    control_start(&cfg, ifs, 1); sender_start();
    pthread_t p; pthread_create(&p, NULL, status_loop, NULL);
    /* 5 rising notes, 0.5 s + 0.1 s of zeros each; the right channel numbers the frames from 1 */
    uint32_t n = RATE * 3, h[11] = { 0x46464952, 36 + n * 6, 0x45564157, 0x20746d66, 16, 2u << 16 | 1, RATE, RATE * 6, 24u << 16 | 6, 0x61746164, n * 6 };
    FILE *f = tmpfile(); fwrite(h, 4, 11, f);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = i / (RATE * 3 / 5), in = i % (RATE * 3 / 5);
        int32_t l = in < RATE / 2 ? (int32_t)(2e6 * sin(2 * M_PI * (400 + 100 * k) * in / RATE)) : 0, r = (int32_t)i + 1;
        uint8_t b[6] = { (uint8_t)l, (uint8_t)(l >> 8), (uint8_t)(l >> 16), (uint8_t)r, (uint8_t)(r >> 8), (uint8_t)(r >> 16) };
        fwrite(b, 1, 6, f);
    }
    fflush(f);
    /* mode 2: the same as two songs that run into each other */
    FILE *two[2]; uint32_t cut = n / 2;
    for (int t = 0; t < 2; t++) {
        uint32_t m = t ? n - cut : cut; h[1] = 36 + m * 6; h[10] = m * 6;
        uint8_t *d = malloc(m * 6); fseek(f, 44 + (t ? cut * 6 : 0), SEEK_SET); assert(fread(d, 6, m, f) == m);
        two[t] = tmpfile(); fwrite(h, 4, 11, two[t]); fwrite(d, 6, m, two[t]); fflush(two[t]); free(d);
    }
    ms(1500); t0 = etad_now_ns();
    static play_req r = { .file = true, .n = 1, .name = { "notes" } }; const char *err;
    int mode = atoi(argv[3]);
    uint32_t from = 0;
    srandom((unsigned)mode);
    for (int rep = 0; rep < (mode && by_hand ? 6 : 2); rep++) {
        int gap = rep ? 1000 : 100;
        lseek(fileno(f), 0, SEEK_SET);
        if (mode == 2) { r.n = 2; strcpy(r.name[1], "notes 2"); for (int t = 0; t < 2; t++) { lseek(fileno(two[t]), 0, SEEK_SET); r.fd[t] = dup(fileno(two[t])); } }
        else r.fd[0] = dup(fileno(f));
        assert(!play_start(&r, &err));
        int k = 0; shown_at = 0;
        if (!mode) printf("--- a pause after each note, %d ms long, cycle %s us\n", gap, argv[2]);
        while (play_active() && k < 60) {
            if (mode) { play_status z; play_info(&z); double left = z.duration_s - z.position_s;   /* every third pause falls in a song's last 50 ms */
                if (k % 3 == 2 && left > 0.06 && left < 1) watch((int)(left * 1000) - (int)(random() % 45)); else watch(20 + (int)(random() % 400)); } else watch(600);
            if (!play_active()) break;
            play_pause(); note("pause", 0);
            watch(mode ? (int)(random() % 3 ? random() % 60 : random() % 600) : gap);
            play_resume(); note("resume", 0); k++;
        }
        for (int i = 0; i < 600 && play_active(); i++) ms(10);
        ms(60);
        from = report(from, n, !mode);
    }
    if (!mode) for (int i = 0; i < ne && i < 4000; i++) printf("%9.1f ms %s %u\n", (E[i].t - t0) / 1e6, E[i].what, E[i].gen);
    /* A dropout in a song: the receiver still holds our stream, so a new one opens at once, not after the 1.5 s that protect
     * another sender's music. It begins at position 0 and keeps the time: a receiver drops what is far ahead, and stays silent.
     * The second time the ring is shorter than what has played, as after 5 s of a 192 kHz song: the start is no longer in it. */
    for (int t = 0; t < 2; t++) {
        W.shm->ring_bytes = t ? RATE * 6 / 2 : ETA_SHM_RING_BYTES;
        lseek(fileno(f), 0, SEEK_SET); r.n = 1; r.fd[0] = dup(fileno(f));
        assert(!play_start(&r, &err));
        ms(300);
        pthread_mutex_lock(&mu); deaf = true; pthread_mutex_unlock(&mu);
        ms(650);
        pthread_mutex_lock(&mu); deaf = false; bool held = rx.open; uint16_t was = rx.gen; pthread_mutex_unlock(&mu);
        int back = 0; while (back < 1500 && rx.gen == was) { ms(5); back += 5; }
        if (!held || back > 200) { bad++; printf("FAULT after a dropout: a new stream after %d ms (held %d)\n", back, held); }
        else printf("ok   after a dropout: a new stream after %d ms\n", back);
        ms(400);
        uint32_t end = atomic_load(&nk), a = end;
        while (a && K[a - 1].gen == rx.gen) a--;
        double ahead = 0;
        for (uint32_t k = a; k < end; k++) ahead = fmax(ahead, (K[k].pos + K[k].n) * 1000.0 / RATE - (K[k].t - K[a].t) / 1e6);
        if (a == end || rx.gen == was || K[a].pos || ahead > 60) { bad++; printf("FAULT the new stream begins at %.1f ms and gets %.1f ms ahead of the time\n", a < end ? K[a].pos * 1000.0 / RATE : -1, ahead); }
        else printf("ok   the new stream begins at 0 and keeps the time: at most %.1f ms ahead\n", ahead);
        char *js = control_status_json(), *lv = js ? strstr(js, "\"level_ms\":") : NULL;   /* what the clock follows: wrong, it drives the speed to its limit */
        double level = lv ? atof(lv + 11) : -1;
        if (level < 1 || level > 60) { bad++; printf("FAULT the clock takes the receiver's level for %.1f ms\n", level); }
        else printf("ok   the clock sees the receiver's level: %.1f ms\n", level);
        free(js);
        play_stop();
        for (int i = 0; i < 600 && play_active(); i++) ms(10);
    }
    /* The control queue held up for 33 ms, as every 2 s until 1.1.13: the STATUS packets that waited say too little was played.
     * The clock mustn't believe them: with a buffer of 2 to 4 ms it slowed the music down until the receiver ran dry. */
    lseek(fileno(f), 0, SEEK_SET); r.n = 1; r.fd[0] = dup(fileno(f));
    assert(!play_start(&r, &err));
    ms(400); slow = true;
    double lo = 1e9, hi = 0;
    for (uint64_t end = etad_now_ns() + 2200000000ull; etad_now_ns() < end; ms(10)) {   /* longer than the 2 s between two looks */
        char *js = control_status_json(), *lv = js ? strstr(js, "\"level_ms\":") : NULL;
        double level = lv ? atof(lv + 11) : -1;
        lo = fmin(lo, level); hi = fmax(hi, level); free(js);
    }
    slow = false; play_stop();
    for (int i = 0; i < 600 && play_active(); i++) ms(10);
    if (lo < 1 || hi - lo > 1) { bad++; printf("FAULT with the queue held up the clock sees %.1f to %.1f ms\n", lo, hi); }
    else printf("ok   with the queue held up the clock still sees %.1f to %.1f ms\n", lo, hi);
    int stray = 0; for (int i = 0; i < ne && i < 4000; i++) stray += E[i].what[0] == 'A';
    printf("RESULT %u faults; %u packets, %d after CLOSE; late cycles %llu, underruns %llu, gaps %llu, receiver dry %d (%d times with music still to come); sent ahead of time in the first 5 ms: at most %.1f ms\n", bad, nk, stray, (unsigned long long)W.late_cycles, (unsigned long long)W.underruns, (unsigned long long)W.gaps, rx.dry, late, most_lead);
    char rm[64]; const char *left[] = { "cycle_us", "peer", "caps", "clock", "known", "device_id" }; for (int i = 0; i < 6; i++) { snprintf(rm, sizeof rm, "%s/%s", dir, left[i]); unlink(rm); } rmdir(dir);
    if (!bad && !jumps) puts("ok   ETA Player's pauses, resumes and song changes: every frame of the music is sent");
    return bad || jumps;
}
