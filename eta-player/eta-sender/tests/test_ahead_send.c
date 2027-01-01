/* linux/eta-send/main.c, player.c and updates.c themselves (Linux and Windows), against a pretend receiver that stores songs
 * (SPEC 10.4), takes updates (SPEC 7.5) and can start the other system on its card, over a network that loses packets, on a pretend clock. Every frame of the files
 * holds its own number, so what the DAC plays shows any frame lost, doubled or changed. Also: which network interface.
 * sh tests/run.sh, on Linux. SPDX-License-Identifier: MIT */
#define main eta_send_main
#include "../linux/eta-send/main.c"
#undef main
#include "sha-256.h"
#include <assert.h>
#include <math.h>
#include <sys/syscall.h>
#include <sys/wait.h>

#define RATE 44100u
static uint64_t T = 1000000000000ull;
static const uint8_t RX[6] = { 2, 0, 0, 0, 0, 9 }, NEAR[6] = { 2, 0, 0, 0, 0, 7 };   /* NEAR: somebody else's Pi, which runs ODE */
static char dir[] = "/tmp/eta-ahead-XXXXXX";

/* ---- the receiver ---- */
#define PLAYED_MAX (120 * 48000)
static uint32_t *played;   /* each frame's number, as the DAC got it */
static uint32_t nplayed, starts[64], nstarts;   /* starts: where in it each stream begins */
static struct {
    bool on, link, streaming, ahead, running, closed_known;
    uint16_t epoch, gen;
    uint64_t store, at, last, status, back, grant;
    double due;
    uint32_t rate;
    eta_ahead a;
    uint32_t *ring;
    int opens, aheads, takeovers;
    char ver[32];
    bool begun, kept, reverts;
    uint32_t place;
    uint64_t wrote;
    const char *there, *too;   /* the interface it is on; another one it is on as well */
    int nwb;   /* CAPS NO_WAY_BACK (0x32) */
    const char *sys, *name;
    uint8_t id;   /* its DEVICE_ID, 16 times */
} R = { .on = true, .link = true, .epoch = 9, .store = 1ull << 30, .ver = "1.2.4", .there = "eth0", .sys = "beta-os", .name = "Shelf", .id = 0xb1 };
/* The other system on its card. Each case begins with a new one: nothing is left of the case before, or of an update. */
static struct {
    const char *offers;   /* CAPS OTHER_SYSTEM (0x33) */
    enum { ODE_STARTS, BETA_RETURNS, NOTHING_RETURNS } then;
    int refuse;           /* with this reason */
    bool silent, last_lost, near;   /* no answer; no "restarts"; NEAR is on */
    int deaf;             /* so many CLOSEs get lost */
    int asked, asked_playing;       /* how often; and while it still played */
    uint64_t ready, off;
} O;
static int loss;
static bool mute;   /* no OPEN is answered */
static struct { uint8_t b[2000]; int n, via; uint64_t at; const uint8_t *from; } net[256];
static const uint8_t *from = RX;
static int nnet, via;   /* via: the socket it heard last, which it answers */
enum { LEN = 60000, RING = 60 * 48000 };
static uint8_t file[ETA_UPD_HDR + LEN], got[LEN];

static bool lost(void) { return !R.link || (loss && random() % 100 < loss); }
static void out(uint8_t *b)
{
    int n = eta_ctrl_finish(b);
    if (lost()) return;
    if (nnet == 256) memmove(net, net + 1, (size_t)--nnet * sizeof net[0]);   /* nobody listens there any more */
    memcpy(net[nnet].b, b, (size_t)n);
    net[nnet].n = n;
    net[nnet].via = via;
    net[nnet].from = from;
    net[nnet++].at = T + MS;
}
static void tell(bool caps)
{
    uint8_t b[1500], v = ETA_VERSION, id[ETA_DEVID_LEN], f[10] = { ETA_FMT_S16_LE }, x[24] = { 0 }, st = R.streaming ? ETA_ST_STREAMING : ETA_ST_IDLE, run = R.running;
    char sys[64];
    memset(id, R.id, sizeof id);
    eta_put32(f + 1, RATE);
    f[5] = ETA_FMT_S16_LE;
    eta_put32(f + 6, 48000);
    eta_ctrl_begin(b, sizeof b, caps ? ETA_T_CAPS : ETA_T_STATUS, R.epoch);
#define TLV(t, p, n) assert(eta_ctrl_add_tlv(b, sizeof b, t, p, n) >= 0)
    TLV(ETA_TAG_STATE, &st, 1);
    if (caps) {
        eta_put16(x, 1500);
        TLV(ETA_TAG_VERSIONS, &v, 1); TLV(ETA_TAG_NAME, R.name, (uint8_t)strlen(R.name)); TLV(ETA_TAG_FORMATS, f, 10); TLV(ETA_TAG_MAX_PACKET, x, 2); TLV(ETA_TAG_DEVICE_ID, id, sizeof id);
        TLV(ETA_TAG_SYSTEM, sys, (uint8_t)snprintf(sys, sizeof sys, "%s %s", R.sys, R.ver));
        if (O.offers) TLV(0x33, O.offers, (uint8_t)strlen(O.offers));
        if (R.nwb) { uint8_t w = 1; TLV(0x32, &w, 1); }
        eta_put64(x, R.store);
        if (R.store) TLV(ETA_TAG_AHEAD_BYTES, x, 8);
    } else {
        TLV(ETA_TAG_OUTPUT_RUNNING, &run, 1);
        if (R.streaming || R.closed_known) {
            eta_put16(x, R.gen); TLV(ETA_TAG_GENERATION, x, 2);
            eta_put64(x, R.at); TLV(ETA_TAG_PLAYED_POS, x, 8);
        }
        if (R.streaming) {
            memset(x, 0, sizeof x);
            TLV(ETA_TAG_COUNTERS, x, 24); TLV(ETA_TAG_OUTPUT_DELAY, x, 4); TLV(ETA_TAG_RING_LEVEL, x, 4);
            eta_put64(x, eta_ahead_arrived_to(&R.a));
            if (R.ahead) TLV(ETA_TAG_ARRIVED_TO, x, 8);
        }
    }
    out(b);
    if (!caps && R.streaming && R.ahead && R.a.n) {
        eta_ctrl_begin(b, sizeof b, ETA_T_NACK, R.epoch);
        eta_put16(x, R.gen); TLV(ETA_TAG_GENERATION, x, 2);
        assert(!eta_ahead_nack(&R.a, b, sizeof b));
        out(b);
    }
}
static void update_state(int st, int why)
{
    uint8_t b[64], r[2] = { (uint8_t)st, (uint8_t)why }, p[4];
    eta_ctrl_begin(b, sizeof b, ETA_T_UPDATE_STATE, R.epoch);
    TLV(ETA_TAG_UPDATE_RESULT, r, 2);
    eta_put32(p, R.place);
    if (st == ETA_UPD_RECEIVING) TLV(ETA_TAG_UPDATE_PLACE, p, 4);
    out(b);
}
static void take_update(const uint8_t *b, size_t len, const eta_tlv_index *x)
{
    uint8_t d[1500];
    int n;
    switch (x->v[ETA_TAG_UPDATE_STEP][0]) {
    case ETA_UPD_BEGIN:
        if (R.streaming) { update_state(ETA_UPD_REFUSED, ETA_UPD_EBUSY); break; }
        R.begun = true;
        update_state(ETA_UPD_RECEIVING, 0);
        break;
    case ETA_UPD_PIECE:
        n = eta_tlv_join(b, len, ETA_TAG_UPDATE_DATA, d, sizeof d);
        assert(R.begun && n > 0);
        if (eta_get32(x->v[ETA_TAG_UPDATE_PLACE]) == R.place && R.place + (uint32_t)n <= LEN) { memcpy(got + R.place, d, (size_t)n); R.place += (uint32_t)n; }
        update_state(ETA_UPD_RECEIVING, 0);
        break;
    case ETA_UPD_END:
        if (!R.wrote) R.wrote = T + 3000 * MS;
        if (T < R.wrote) { update_state(ETA_UPD_WRITING, 0); break; }
        update_state(ETA_UPD_WRITTEN, 0);
        if (!R.reverts) strcpy(R.ver, "1.3.0");
        R.on = false;
        R.back = T + 20000 * MS;
        R.epoch += 7;
        break;
    case ETA_UPD_KEEP:
        assert(!strcmp(R.ver, "1.3.0"));
        R.kept = true;
        update_state(ETA_UPD_KEPT, 0);
        break;
    case 5:   /* start the other system */
        assert(O.offers && x->n[0x33] == strlen(O.offers) && !memcmp(x->v[0x33], O.offers, x->n[0x33]));   /* never what wasn't offered */
        O.asked++;
        O.asked_playing += R.streaming;
        if (O.silent) break;
        if (R.streaming || O.refuse) { update_state(ETA_UPD_REFUSED, R.streaming ? ETA_UPD_EBUSY : O.refuse); break; }
        if (!O.ready) O.ready = T + 2000 * MS;
        if (T < O.ready) { update_state(ETA_UPD_WRITING, 0); break; }
        if (!O.last_lost) update_state(ETA_UPD_WRITTEN, 0);
        if (!O.off) O.off = T + 3000 * MS;
    }
}
static void becomes(const char *sys, const char *ver, const char *name, uint8_t id) { R.sys = sys; strcpy(R.ver, ver); R.name = name; R.id = id; }
static void near_answers(void)
{
    __typeof__(R) me = R;
    __typeof__(O) my = O;
    becomes("ode-os", "2.4.0", "Kitchen", 0xe7);
    R.epoch = 77; R.streaming = false; O.offers = NULL; from = NEAR;
    tell(true);
    R = me; O = my; from = RX;
}
static void arrives(const uint8_t *b, size_t len)
{
    eta_ctrl_hdr h;
    eta_tlv_index x;
    uint8_t o[64], p[4];
    if (O.near && b[3] == ETA_T_HELLO) near_answers();
    if (!R.on || lost()) return;
    if (b[3] == ETA_T_AUDIO) {
        eta_audio_hdr a;
        assert(!eta_audio_hdr_read(b, len, &a));
        if (!R.streaming || a.generation != R.gen || a.pos + a.frames > R.at + (R.ahead ? R.grant : RING)) { assert(!R.streaming || a.generation != R.gen); return; }
        if (R.ahead && eta_ahead_add(&R.a, a.pos, a.pos + a.frames) <= 0) return;
        for (uint32_t i = 0; i < a.frames; i++) R.ring[(a.pos + i) % RING] = eta_get32(b + ETA_AUDIO_HDR + 4 * i);
        if (!R.ahead && a.pos + a.frames > R.a.hi) R.a.hi = a.pos + a.frames;
        return;
    }
    if (eta_ctrl_hdr_read(b, len, &h) || eta_tlv_index_build(b, len, &x) < 0) return;
    switch (h.type) {
    case ETA_T_HELLO: tell(true); break;
    case ETA_T_CLOSE:
        if (O.deaf && O.deaf--) break;
        if (R.streaming && eta_get16(x.v[ETA_TAG_GENERATION]) == R.gen) { R.streaming = R.running = false; R.closed_known = true; }
        tell(false);
        break;
    case ETA_T_PROBE:
        eta_ctrl_begin(o, sizeof o, ETA_T_PROBE_OK, R.epoch);
        eta_ctrl_add_tlv(o, sizeof o, ETA_TAG_PROBE_SIZE, x.v[ETA_TAG_PROBE_SIZE], 2);
        out(o);
        break;
    case ETA_T_OPEN:
        assert(!R.begun);
        if (!R.streaming || eta_get16(x.v[ETA_TAG_GENERATION]) != R.gen) {
            R.gen = eta_get16(x.v[ETA_TAG_GENERATION]);
            R.rate = eta_get32(x.v[ETA_TAG_RATE]);
            R.streaming = true;
            R.running = false;
            R.at = 0;
            R.due = 0;
            R.last = T;
            eta_ahead_reset(&R.a);
            R.ahead = R.store && x.v[ETA_TAG_AHEAD_FRAMES] && x.n[ETA_TAG_AHEAD_FRAMES] == 4;
            R.grant = RING;
            if (nstarts < 64) starts[nstarts++] = nplayed;
            R.opens++;
            R.aheads += R.ahead;
        }
        if (mute) break;
        eta_ctrl_begin(o, sizeof o, ETA_T_OPEN_OK, R.epoch);
        eta_ctrl_add_tlv(o, sizeof o, ETA_TAG_GENERATION, x.v[ETA_TAG_GENERATION], 2);
        eta_put32(p, (uint32_t)R.grant);
        if (R.ahead) eta_ctrl_add_tlv(o, sizeof o, ETA_TAG_AHEAD_FRAMES, p, 4);
        out(o);
        break;
    case ETA_T_UPDATE: take_update(b, len, &x);
    }
}
static void receiver(void)
{
    if (O.off && T >= O.off) {
        O.off = 0;
        O.offers = NULL;
        R.on = false;
        R.back = O.then == NOTHING_RETURNS ? 0 : T + 20000 * MS;
        R.epoch += 7;
        if (O.then == ODE_STARTS) becomes("ode-os", "2.5.0", "ODE", 0xd0);   /* the same computer: the same address */
    }
    if (!R.on && R.back && T >= R.back) { R.on = true; R.back = 0; R.begun = false; R.status = T; tell(false); }
    if (!R.on) return;
    if (R.streaming) {
        uint64_t to = R.ahead ? eta_ahead_arrived_to(&R.a) : R.a.hi;
        if (!R.running && to > R.rate / 20) R.running = true;
        if (R.running) R.due += (double)(T - R.last) * R.rate / 1e9;
        for (; R.due >= 1; R.due--) {
            if (R.at >= to) { R.due = 0; break; }
            assert(nplayed < PLAYED_MAX);
            played[nplayed++] = R.ring[R.at++ % RING];
        }
        if (R.ahead) eta_ahead_pass(&R.a, R.at);
    }
    R.last = T;
    if (T >= R.status) { tell(false); R.status = T + 100 * MS; }
}

/* ---- what main.c asks for ---- */
static char ifname[80] = "eth0";
static struct { const char *name; bool wifi, link, usual; } ifs[3] = { { "eth0", false, true, false }, { "eth1", false, false, false }, { "wlan0", true, true, false } };
static bool open_fails;
static const char *pulled = "";   /* its adapter is out */
int net_raw_open(net_tx *n, const char *i)
{
    if (open_fails || !strcmp(i, pulled)) return -1;
    n->kind = NET_RAW;
    n->mtu = n->max_packet = 1500;
    n->fd = i[0] == 'w' ? 102 : i[3] == '1' ? 101 : 100;
    int k = 0;
    for (int j = 0; j < nnet; j++) if (net[j].via != n->fd) net[k++] = net[j];   /* a new socket: what came to an old one is gone */
    nnet = k;
    snprintf(ifname, sizeof ifname, "%s", i);
    return 0;
}
static const char *if_of(const net_tx *n) { return n->fd == 102 ? "wlan0" : n->fd == 101 ? "eth1" : "eth0"; }
static bool at_it(const net_tx *n) { return !strcmp(if_of(n), R.there) || (R.too && !strcmp(if_of(n), R.too)); }
int net_raw_send(net_tx *n, const uint8_t d[6], const void *b, size_t len) { if (!memcmp(d, NEAR, 6)) { puts("FAIL something was sent to somebody else's receiver"); exit(1); } if (at_it(n)) { via = n->fd; arrives(b, len); } return 0; }
int net_raw_recv(net_tx *n, uint8_t *b, size_t c, uint8_t m[6])
{
    if (!strcmp(if_of(n), pulled)) return -ENETDOWN;
    if (!at_it(n)) return 0;
    for (int i = 0; i < nnet; i++) {
        if (net[i].at > T || net[i].via != n->fd) continue;
        int len = net[i].n;
        assert((size_t)len <= c);
        memcpy(b, net[i].b, (size_t)len);
        memcpy(m, net[i].from, 6);
        memmove(&net[i], &net[i + 1], (size_t)(--nnet - i) * sizeof net[0]);
        return len;
    }
    return 0;
}
int net_udp_open(net_tx *n, const char *i) { (void)n; (void)i; return -1; }
int net_udp_send(net_tx *n, const net_addr *d, const void *b, size_t len) { (void)n; (void)d; (void)b; (void)len; return 0; }
int net_udp_recv(net_tx *n, uint8_t *b, size_t c, net_addr *a) { (void)n; (void)b; (void)c; (void)a; return 0; }
void net_udp_close(net_tx *n) { n->fd = -1; }
bool net_wifi(const char *i) { return i[0] == 'w'; }
int net_list(net_if *o, int cap)
{
    assert(cap >= 3);
    memset(o, 0, 3 * sizeof *o);
    for (int i = 0; i < 3; i++) { strcpy(o[i].name, ifs[i].name); o[i].wifi = ifs[i].wifi; o[i].link = ifs[i].link && strcmp(ifs[i].name, pulled); o[i].usual = ifs[i].usual; }
    return 3;
}
int drv_open(void) { return 0; }
drv_format drv_get_format(void) { return (drv_format){ 0 }; }
eta_shape *drv_shape;
void drv_read(eta_format w, uint8_t *o, uint32_t f, uint32_t owed) { (void)w; (void)o; (void)f; (void)owed; }
void drv_set_ppb(int64_t p) { (void)p; }
drv_stats drv_get_stats(void) { return (drv_stats){ 0 }; }
static char shown_status[16384], if_mode[80], if_used[80];
static int ahead_req = -1, mode_req = -1;
static char if_req[80], group_req[80];
const char *status_default_path(void) { return ""; }
static bool begins;   /* main() itself, as far as the status socket */
int status_start(const char *p) { (void)p; if (begins) _exit(0); return 0; }
void status_publish(const char *a, const char *b, const char *i) { (void)b; (void)i; snprintf(shown_status, sizeof shown_status, "%s", a); }
bool status_take_unpair(void) { return false; }
uint32_t status_take_cycle(void) { return 0; }
static int dsd_req = -1, dither_req = -1;
int status_take_dsd(void) { int v = dsd_req; dsd_req = -1; return v; }
static char feed_req[40];
bool status_take_feed(char *o, size_t n) { bool any = feed_req[0]; if (any) snprintf(o, n, "%s", feed_req); feed_req[0] = 0; return any; }
int status_take_dither(void) { int v = dither_req; dither_req = -1; return v; }
uint32_t status_take_rx_buffer(void) { return 0; }
int status_take_rx_block(void) { return -1; }
int status_take_mode(void) { int v = mode_req; mode_req = -1; return v; }
int status_take_autoswitch(void) { return -1; }
int status_take_ahead(void) { int v = ahead_req; ahead_req = -1; return v; }
bool status_take_interface(char *o, size_t n) { bool any = if_req[0]; if (any) snprintf(o, n, "%s", if_req); if_req[0] = 0; return any; }
void status_interface(const char *m, const char *n) { snprintf(if_mode, sizeof if_mode, "%s", m); snprintf(if_used, sizeof if_used, "%s", n); }
bool status_take_rx_pair(char o[2 * ETA_DEVID_LEN + 1]) { (void)o; return false; }
bool status_take_rx_output(char *o, size_t n) { (void)o; (void)n; return false; }
bool status_take_group(char *o, size_t n) { bool any = group_req[0]; if (any) snprintf(o, n, "%s", group_req); group_req[0] = 0; return any; }

static _Atomic bool slow;   /* a slow drive: 64 kB every 2 ms */
static _Atomic size_t nread;
ssize_t read(int fd, void *b, size_t n)
{
    if (slow) { usleep(2000); if (n > 65536) n = 65536; }
    ssize_t r = syscall(SYS_read, fd, b, n);
    if (r > 0) nread += (size_t)r;
    return r;
}

/* ---- driving it ---- */
static bool loading(void) { eta_phys p; uint32_t r; char j[1200]; if (player_want(&p, &r)) return false; player_json(j, sizeof j); return strstr(j, "\"loading\""); }
static void run(double sec)
{
    static bool was;
    for (int k = 0; k < (int)(sec * 500); k++) {   /* 2 ms: a stream sent ahead has its round every other time, and before the timers when a command has just come or it has just begun */
        T += 2 * MS;
        uint8_t b[2000];
        net_addr a;
        int n;
        if (songs_streaming()) { if (!(k & 1) || !was) songs_send(T); }
        else if (s.streaming) send_cycle(T);
        was = songs_streaming();
        n = 0;
        while (s.net.fd >= 0 && (n = net_tx_recv(&s.net, b, sizeof b, &a)) > 0) on_packet(b, n, &a, T);
        if (n < 0) interface_gone(T);
        timers(T);
        receiver();
        for (int w = 0; w < 1000 && loading(); w++) usleep(1000);   /* the loader is a real thread: this clock waits for it */
    }
}
static double shown_pos(void) { const char *p = strstr(shown_status, "\"position_s\":"); return p ? atof(p + 13) : -1; }
static int track(void) { const char *p = strstr(shown_status, "\"index\":"); return p ? atoi(p + 8) : -1; }
static bool says(const char *x) { return strstr(shown_status, x); }
static void cmd(const char *c) { player_who w = { 0 }; char o[300]; player_command(c, &w, o, sizeof o); if (!strstr(o, "\"ok\":true")) { printf("%s: %s\n", c, o); abort(); } usleep(50000); }
static void ask(const char *c) { player_who w = { 0 }; char o[300]; player_command(c, &w, o, sizeof o); assert(strstr(o, "\"ok\":true")); }   /* at once: nothing has been loaded since */
static void song(int first, const char *a, const char *b)   /* the same with `play files` */
{
    char c[300];
    snprintf(c, sizeof c, "play files %d\t%s%s%s", first, a, b ? "\t" : "", b ? b : "");
    ask(c);
}
static void must(bool ok, const char *what) { if (!ok) { printf("FAIL %s\n%s\nplayed %u, streams %d\n", what, shown_status, nplayed, R.opens); exit(1); } printf("     %s\n", what); }
static void standby(void) { mode_req = MODE_STANDBY; run(2); assert(s.mode == MODE_STANDBY && !R.streaming); }
/* A frame's number: which file, and where in it */
static uint32_t num(int f, uint32_t i) { return ((uint32_t)f + 1) << 26 | i; }
static bool counts(uint32_t from, uint32_t to)   /* played[from..to] is one unbroken run */
{
    for (uint32_t i = from + 1; i < to; i++) if (played[i] != played[i - 1] + 1) { printf("     at %u: %08x after %08x\n", i, played[i], played[i - 1]); return false; }
    return to > from;
}
static bool near_last(uint32_t i) { return abs((int)(played[starts[i]] - played[starts[i] - 1])) < (int)RATE / 100; }   /* stream i goes on within 10 ms of the last: nobody said where the DAC stopped */
static char files[5][64];
static void wav(int f, uint32_t rate, uint32_t frames)
{
    uint8_t h[44] = "RIFF\0\0\0\0WAVEfmt ", v[4];
    snprintf(files[f], sizeof files[f], "%s/%d.wav", dir, f);
    FILE *o = fopen(files[f], "wb");
    eta_put32(h + 4, 36 + frames * 4); eta_put32(h + 16, 16); eta_put16(h + 20, 1); eta_put16(h + 22, 2); eta_put32(h + 24, rate);
    eta_put32(h + 28, rate * 4); eta_put16(h + 32, 4); eta_put16(h + 34, 16); memcpy(h + 36, "data", 4); eta_put32(h + 40, frames * 4);
    fwrite(h, 1, 44, o);
    for (uint32_t i = 0; i < frames; i++) { eta_put32(v, num(f, i)); fwrite(v, 1, 4, o); }
    fclose(o);
}
static void dsf(int f, uint32_t fs, uint32_t blocks)   /* silence, as DSD has it; at 48 kHz's DSD64 a block is 512 frames of 48 kHz */
{
    uint8_t h[92] = "DSD ", b[8192];
    uint64_t v[] = { 4, 28, 8, 32, 52, 8, 40, 1, 4, 48, 2, 4, 52, 2, 4, 56, fs, 4, 60, 1, 4, 64, blocks * 32768ull, 8, 72, 4096, 4, 84, 12 + blocks * 8192ull, 8 };
    memcpy(h + 28, "fmt ", 4); memcpy(h + 80, "data", 4);
    for (size_t i = 0; i < sizeof v / sizeof *v; i += 3) for (uint64_t k = 0; k < v[i + 2]; k++) h[v[i] + k] = (uint8_t)(v[i + 1] >> 8 * k);
    memset(b, 0x69, sizeof b);
    snprintf(files[f], sizeof files[f], "%s/%d.dsf", dir, f);
    FILE *o = fopen(files[f], "wb");
    fwrite(h, 1, 92, o);
    while (blocks--) fwrite(b, 1, sizeof b, o);
    fclose(o);
}
static void play(int a, int b)
{
    char c[200];
    int n = snprintf(c, sizeof c, "play files 0\t%s", files[a]);
    if (b >= 0) snprintf(c + n, sizeof c - (size_t)n, "\t%s", files[b]);
    nplayed = nstarts = 0;
    R.opens = R.aheads = 0;
    cmd(c);
}
static uint8_t *update_file(void)
{
    uint8_t *f = malloc(sizeof file);
    memcpy(f, file, sizeof file);
    return f;
}
static void ask_update(void)
{
    char p[80], c[120], o[300];
    player_who w = { 0 };
    snprintf(p, sizeof p, "%s/x.update", dir);
    FILE *f = fopen(p, "wb");
    uint8_t *b = update_file();
    fwrite(b, 1, sizeof file, f);
    fclose(f);
    free(b);
    snprintf(c, sizeof c, "rx update-check %s", p);
    updates_command(c, &w, o, sizeof o);
    assert(strstr(o, "\"version\":\"1.3.0\""));
    snprintf(c, sizeof c, "rx update %s", p);
    updates_command(c, &w, o, sizeof o);
    if (!strstr(o, "\"ok\":true")) { puts(o); abort(); }
    updates_command(c, &w, o, sizeof o);
    assert(strstr(o, "already running") && updates_running());
}

static const char *ask_switch(const char *to)
{
    static char o[300];
    char c[80];
    player_who w = { 0 };
    snprintf(c, sizeof c, "rx switch %s", to);
    updates_command(c, &w, o, sizeof o);
    return o;
}
static void offers(const char *other) { memset(&O, 0, sizeof O); O.offers = other; tell(true); run(1); }   /* a new case */
static bool switch_is(const char *state, const char *error)
{
    char x[300];
    snprintf(x, sizeof x, "\"switch\":{\"state\":\"%s\",\"system\":\"ode-os\",\"error\":%s", state, error);
    return says(x);
}
static void back_to_beta(void)
{
    R.on = false; R.epoch++; run(3);
    R.on = true; becomes("beta-os", "1.2.4", "Shelf", 0xb1); run(12);
    assert(answers(&g[0]) && says("\"receiver\":\"Shelf\""));
    memset(s.gone, 0, sizeof s.gone);   /* ODE is off: asking for it every 5 s would go on in the tests that follow */
}

static void switching(void)
{
    puts("the other system on the card");
    offers(NULL);
    must(says("\"rx_other\":\"\",\"switch\":null") && strstr(ask_switch("ode-os"), "doesn't have that system"), "none: the status says so, and a switch is refused");
    static const char *const bad[] = { "", "ODE-OS", "ode os", "ode_os", "ode-os\"", "a23456789-123456" };
    for (int i = 0; i < 6; i++) { offers(bad[i]); assert(says("\"rx_other\":\"\"") && strstr(ask_switch(bad[i]), "\"ok\":false")); run(1); assert(!O.asked); }
    offers("a23456789-12345"); must(says("\"rx_other\":\"a23456789-12345\""), "1 to 15 of a-z, 0-9 and - are a name, anything else is none");
    offers("ode-os"); must(says("\"rx_other\":\"ode-os\",\"switch\":null"), "ODE: the status says so");
    must(strstr(ask_switch("lyte-os"), "doesn't have that system") && strstr(ask_switch(""), "\"ok\":false"), "another name is refused");
    run(1); assert(!O.asked);

    static const struct { int why; const char *says; } no[] = { { ETA_UPD_ESYSTEM, "\"ODE isn't on the receiver's card any more." }, { ETA_UPD_ETRIAL, "\"The receiver is still trying its last update." }, { ETA_UPD_EWRITE, "\"The receiver couldn't get ODE ready." } };
    for (int i = 0; i < 3; i++) {
        offers("ode-os"); O.refuse = no[i].why; assert(strstr(ask_switch("ode-os"), "\"ok\":true")); run(1);
        must(O.asked == 1 && switch_is("failed", no[i].says) && !updates_running(), no[i].says);
    }
    offers("ode-os"); O.refuse = ETA_UPD_EBUSY; ask_switch("ode-os"); run(10);
    must(switch_is("asking", "null") && O.asked >= 8 && O.asked <= 11, "busy: asked again every second");
    must(strstr(ask_switch("ode-os"), "already starting its other system"), "a second switch meanwhile is refused");
    run(7); must(switch_is("failed", "\"The receiver is busy") && O.asked <= 17, "given up after 15 s");
    offers("ode-os"); O.silent = true; ask_switch("ode-os"); run(9);
    must(switch_is("asking", "null") && O.asked >= 40 && O.asked <= 46, "no answer: asked again every 200 ms");
    run(2); must(switch_is("failed", "\"The receiver doesn't answer."), "given up after 10 s");

    for (int k = 0; k < 4; k++) {
        ahead_req = k & 1; offers("ode-os"); O.then = BETA_RETURNS; O.deaf = k < 2 ? 0 : 8;
        play(1, -1); run(2); assert(R.streaming && R.ahead == (k & 1));
        ask_switch("ode-os"); run(3);
        must(!R.streaming && says("\"player\":null") && O.asked && !O.asked_playing, k < 2 ? "while music plays: it stops first" : "and when the first 8 CLOSEs get lost");
        run(4); must(switch_is("restarting", "null"), "the receiver restarts");
        run(25); must(switch_is("failed", "\"ODE didn't start. βETA OS is running again.\"") && says("\"rx_system\":\"beta-os\""), "βETA OS comes back: failed");
        play(0, -1); run(2); must(R.streaming, "music plays again"); cmd("play stop"); run(1);
    }

    for (int k = 0; k < 3; k++) {
        static const char *const what[] = { "ODE comes up under another DEVICE_ID: done, and music goes to it", "the same, and somebody else's ODE was on all along: not that one", "the same, and the last answer is lost" };
        offers("ode-os"); O.near = k == 1; O.last_lost = k == 2; ask_switch("ode-os"); run(k == 2 ? 14 : 4);
        assert(switch_is("restarting", "null") && updates_running()); run(8); assert(switch_is("restarting", "null") && says("\"receiver\":\"Shelf\"")); run(k == 2 ? 6 : 14);
        assert(switch_is("done", "null") && !updates_running() && says("\"receiver\":\"ODE\"") && says("\"rx_system\":\"ode-os\",\"rx_version\":\"2.5.0\"") && says("\"rx_other\":\"\""));
        play(0, -1); run(3); must(R.streaming && R.id == 0xd0 && nplayed, what[k]); cmd("play stop"); run(1);
        back_to_beta();
    }
    offers("ode-os"); O.then = NOTHING_RETURNS; ask_switch("ode-os"); run(300);
    must(switch_is("restarting", "null"), "nothing comes back: it waits");
    run(6); must(switch_is("failed", "\"ODE doesn't answer. Open its page:") && !updates_running(), "for 5 minutes");
    back_to_beta(); offers(NULL);
}

int main(void)
{
    if (!mkdtemp(dir)) return 1;
    char d[80];
    snprintf(d, sizeof d, "%s/eta", dir);
    mkdir(d, 0700);
    setenv("XDG_STATE_HOME", dir, 1);
    snprintf(d, sizeof d, "%s/log", dir);
    if (!freopen(d, "w", stderr)) return 1;
    played = malloc(PLAYED_MAX * sizeof *played);
    R.ring = calloc(RING, 4);
    wav(0, RATE, 6 * RATE);
    wav(1, RATE, 40 * RATE);
    wav(2, 48000, 5 * 48000);
    cfg.player_only = true;
    cfg.iface = iface_given = "eth0";
    cfg.fmt = ETA_FMT_S16_LE;
    cfg.rate = RATE;
    cfg.cycle_us = cfg.cycle_set = 2000;
    s.bpf = 4;
    s.epoch = 7;
    s.next_gen = 100;
    s.leader = s.on_wifi = -1;
    assert(!net_tx_open(&s.net, "eth0", NET_RAW));

    puts("it starts");
    fflush(stdout);
    int how = 1;
    if (!fork()) { char *a[] = { "eta-send", "--iface", "eth0", "--driver", NULL }; alarm(5); begins = true; eta_send_main(4, a); _exit(1); }
    must(wait(&how) > 0 && !how, "eta-tui can connect before any app has played to the device");

    player_init();
    updates_init();
    run(2);

    puts("songs sent ahead");
    ahead_req = 1; run(.5);
    must(says("\"ahead\":true,\"ahead_can\":true,\"ahead_why\":null"), "it can, and says so");
    play(0, 1); run(4);
    must(R.aheads == 1 && says("\"state\":\"playing\"") && track() == 0 && shown_pos() < 4.5 && songs_stored_s(&s.songs, T) > 7, "the second song is stored while the first is heard");
    run(5);
    must(track() == 1 && counts(0, 6 * RATE) && counts(6 * RATE, nplayed) && played[0] == num(0, 0) && played[6 * RATE] == num(1, 0), "one song follows the other without a gap");
    cmd("play pause"); run(1);
    uint32_t at = nplayed;
    double pos = shown_pos();
    must(!R.streaming && says("\"state\":\"paused\"") && track() == 1 && fabs(pos - (at - 6.0 * RATE) / RATE) < .06, "pause: it stops, and shows where");
    run(2); must(nplayed == at && shown_pos() == pos, "it stays there");
    cmd("play resume"); run(2);
    must(nplayed > at && counts(6 * RATE, nplayed), "it goes on at the very next frame");
    loss = 20; run(5); loss = 0;
    must(counts(6 * RATE, nplayed), "a network that loses every fifth packet isn't heard");
    at = nplayed;
    R.link = false; run(6);
    must(nplayed - at > 5 * RATE && R.opens == 2 && shown_pos() > 12, "nor six seconds without a network");
    cmd("play pause"); run(2);
    must(says("\"state\":\"pausing\"") && R.streaming, "paused meanwhile: it says that the receiver doesn't know yet");
    R.link = true; run(2);
    must(!R.streaming && says("\"state\":\"paused\"") && counts(6 * RATE, nplayed), "it hears of it once the network is back");
    cmd("play resume"); run(2);
    must(counts(6 * RATE, nplayed) && shown_pos() > 14, "and goes on where the DAC stopped");
    cmd("play seek 30"); run(2);
    must(played[starts[nstarts - 1]] == num(1, 30 * RATE) && counts(starts[nstarts - 1], nplayed) && shown_pos() >= 30, "seek");
    cmd("play prev"); run(1);
    cmd("play prev"); run(2);
    must(track() == 0 && played[starts[nstarts - 1]] == num(0, 0), "back to the song before");
    cmd("play next"); run(1);
    must(track() == 1 && played[starts[nstarts - 1]] == num(1, 0), "and to the next");
    at = nplayed;
    ahead_req = 0; run(2);
    must(!R.ahead && R.streaming && shown_pos() > 1 && played[starts[nstarts - 1]] == played[starts[nstarts - 1] - 1] + 1 && !s.songs.ring, "turned off: it goes on live, at the next frame");
    ahead_req = 1; run(2);
    must(R.ahead && counts(starts[nstarts - 1], nplayed), "and on again");
    R.streaming = R.running = false; R.closed_known = false; R.epoch++; R.store = 0; run(3);
    must(R.streaming && !R.ahead && says("the receiver can't store songs"), "a receiver that can't store: it plays live");
    R.store = 1ull << 30; cmd("play stop"); run(2);
    must(!R.streaming && says("\"player\":null"), "stop");
    R.epoch++; run(1);
    play(0, 2); run(9);
    must(R.opens == 2 && R.rate == 48000 && counts(0, 6 * RATE) && starts[1] == 6 * RATE && played[6 * RATE] == num(2, 0), "a song at another rate waits until the first has been heard");
    run(6);
    must(says("\"player\":null") && !R.streaming && nplayed == 6 * RATE + 5 * 48000 && counts(6 * RATE, nplayed), "the end: every frame was heard");

    play(0, -1); run(3.5);
    must(R.ahead && s.songs.end == 6 * RATE && s.songs.t.arrived == 6 * RATE, "one song, stored completely");
    cmd("play prev"); run(1);
    must(R.opens == 2 && played[starts[1]] == num(0, 0) && counts(starts[1], nplayed), "from its start again: the first moment isn't cut off");
    run(2.5); cmd("play seek 1"); run(1);
    must(R.opens == 3 && played[starts[2]] == num(0, RATE) && counts(starts[2], nplayed), "nor after a seek");

    cmd("play stop"); run(1);
    mute = true; play(1, -1); run(.1);
    must(g[0].st == OPENING && s.ahead_ask, "a stream of stored songs is being opened");
    ahead_req = 0; run(.05);
    must(!s.ahead && g[0].st == OPENING, "turned off meanwhile...");
    mute = false; run(3);
    must(R.streaming && !R.ahead && counts(starts[nstarts - 1], nplayed) && played[0] == num(1, 0) && !s.songs.ring, "...it plays live");
    cmd("play stop"); run(1);
    ahead_req = 1; mute = true; play(1, -1); run(.1);
    ahead_req = 0; run(3);   /* that OPEN fails */
    mute = false; run(8);
    must(R.streaming && !R.ahead && !s.songs.ring, "and when that one couldn't be opened");
    ahead_req = 1; cmd("play stop"); run(1);

    play(1, -1); run(3);
    strcpy(group_req, "Shelf,Attic"); run(8);   /* nobody is called Attic: the group plays without it */
    must(ng == 2 && R.streaming && !R.ahead && R.opens == 2 && nplayed - starts[1] > 2 * RATE && counts(starts[1], nplayed) && near_last(1), "a group is chosen: it plays live, and goes on where it was");
    strcpy(group_req, "Shelf"); run(4);
    must(ng == 1 && R.streaming && R.opens == 2 && counts(starts[1], nplayed), "one receiver again: it plays on");
    cmd("play stop"); run(1);

    puts("standby, chosen while a song plays");
    for (int ahead = 0; ahead < 2; ahead++) {
        ahead_req = ahead; run(1);
        play(0, 1); run(2); assert(R.streaming && R.ahead == ahead);
        cmd("play next"); run(1);
        standby(); run(3);
        must(s.mode == MODE_STANDBY && !R.streaming, ahead ? "songs sent ahead: the song stays silent, though next was pressed before" : "live: the song stays silent, though next was pressed before");
        cmd("play seek 9"); run(1);
        must(s.mode == MODE_STANDBY && !R.streaming, "a seek isn't pressing play");
        cmd("play prev"); run(2);
        must(s.mode == MODE_NORMAL && R.streaming && track() == 1 && played[starts[nstarts - 1]] == num(1, 0), "previous, 9 s into a song: it plays from its start");
        cmd("play prev"); run(1);
        must(track() == 0, "the song before");
        standby(); cmd("play next"); run(2);
        must(s.mode == MODE_NORMAL && R.streaming && track() == 1 && played[starts[nstarts - 1]] == num(1, 0), "next: the next song plays");
        standby(); cmd("play resume"); run(2);
        must(s.mode == MODE_NORMAL && R.streaming, "resume: it plays on");
        standby(); cmd("play pause"); run(1); assert(s.mode == MODE_STANDBY);
        cmd("play toggle"); run(2);
        must(s.mode == MODE_NORMAL && R.streaming, "paused, then play: it plays on");
        standby(); cmd("play next"); run(2);
        must(s.mode == MODE_STANDBY && says("\"player\":null"), "next after the last song: nothing to play, so it stays in standby");
        play(0, -1); run(2);
        must(s.mode == MODE_NORMAL && R.streaming, "a new song plays");
        play(0, 1); run(4); standby(); run(3);
        must(s.mode == MODE_STANDBY && R.opens == 1 && track() == 0, ahead ? "the next song is being decoded already: silent, and it stays with the one that was heard" : "4 s into a song: silent");
        cmd("play resume"); run(1);
        must(s.mode == MODE_NORMAL && track() == 0 && counts(ahead ? 0 : starts[1], nplayed), "resume: it plays on there");
        cmd("play pause"); run(1); standby(); cmd("play seek 1"); run(2);
        must(s.mode == MODE_STANDBY && !R.streaming && fabs(shown_pos() - 1) < .01, "a seek in a paused song isn't pressing play either");
        cmd("play resume"); run(1);
        must(played[starts[nstarts - 1]] == num(0, RATE), "resume: it plays from there");
        ask("play stop"); run(1);
        song(0, files[1], NULL); timers(T += 2 * MS); mode_req = MODE_STANDBY; timers(T += 2 * MS); run(2);
        must(s.mode == MODE_STANDBY && !R.streaming, "chosen while a song loads: silent once it is there");
        ask("play stop"); mode_req = MODE_NORMAL; run(1);
    }

    puts("a seek is for the song it was asked in");
    snprintf(d, sizeof d, "%s/bad.wav", dir);
    fclose(fopen(d, "wb"));
    for (int k = 0; k < 3; k++) {   /* asked while the song loads */
        ahead_req = k & 1; run(1);
        nplayed = nstarts = 0;
        song(k == 1, k == 2 ? d : files[0], files[1]); ask("play seek 3");
        if (k < 2) ask(k ? "play prev" : "play next");
        run(1);
        must(played[0] == (k == 1 ? num(0, 0) : num(1, 0)), k == 0 ? "then next: the next song plays from its start" : k == 1 ? "then previous: the same" : "that file can't be read: the same");
        ask("play stop"); run(1);
    }
    song(0, files[1], NULL); ask("play seek 3"); nplayed = nstarts = 0; run(1);
    must(played[0] == num(1, 3 * RATE), "the song itself: it starts there");

    puts("live, and a new song comes between two cycles");
    for (int k = 2; k >= 0; k -= 2) {   /* another rate; the same */
        ahead_req = 0; run(.5); play(1, -1); run(1);
        song(0, files[k], NULL); usleep(50000); run(1);
        bool in = false;
        for (uint32_t i = 0; i < starts[1]; i++) in |= played[i] >> 26 != 2;
        must(nstarts == 2 && !in && played[starts[1]] == num(k, 0), k ? "nothing of it is heard at the old rate, and it begins at its start" : "at the same rate too");
    }
    cmd("play stop"); run(1);

    puts("an update to the receiver");
    eta_update u = { 0 };
    for (int i = 0; i < LEN; i++) file[ETA_UPD_HDR + i] = (uint8_t)random();
    strcpy(u.system, "beta-os"); strcpy(u.board, "pi4"); strcpy(u.version, "1.3.0");
    u.length = LEN;
    calc_sha_256(u.sha256, file + ETA_UPD_HDR, LEN);
    assert(!eta_update_write(file, &u));
    play(1, -1); run(2);
    must(says("\"rx_system\":\"beta-os\",\"rx_version\":\"1.2.4\",\"rx_no_way_back\":false,\"update\":null"), "which version it runs, and that there is a way back");
    R.nwb = 1; tell(true); run(2); must(says("\"rx_no_way_back\":true"), "the other system's one start failed: the status says there is no way back");
    R.nwb = 0; tell(true); run(2); must(says("\"rx_no_way_back\":false"), "and not any more once its CAPS leave that out");
    loss = 10;
    ask_update(); run(6);
    must(!R.streaming && says("\"update\":{\"state\":\"") && says("\"player\":null") && !memcmp(got, file + ETA_UPD_HDR, LEN), "the music stops, and the file arrives whole over a bad network");
    run(10); must(says("\"state\":\"restarting\""), "it restarts, and nobody takes its place");
    run(20); must(says("\"state\":\"done\"") && R.kept && says("\"rx_version\":\"1.3.0\"") && !updates_running(), "the new version is kept");
    loss = 0;
    strcpy(R.ver, "1.2.4"); R.epoch++; R.place = 0; R.wrote = 0; R.reverts = true; run(2);
    ask_update(); run(40);
    must(says("\"state\":\"failed\"") && says("went back to the old one") && !updates_running(), "one that doesn't work is reported");
    play(0, -1); run(2); must(R.streaming, "and music plays again");
    cmd("play stop"); run(1);

    switching();

    puts("a slow drive");   /* file 1 is 7 MB, file 0 is 1 MB */
    slow = true;
    size_t before = nread; play(1, -1); play(0, -1); run(1);
    must(R.streaming && played[0] == num(0, 0) && nread - before < 4 << 20, "another song is chosen while one loads: it doesn't wait for that one");
    before = nread; play(1, 0); ask("play next"); run(1);
    must(R.streaming && track() == 1 && played[0] == num(0, 0) && nread - before < 4 << 20, "the same with next");
    ask("play prev"); run(1);
    must(R.streaming && track() == 0 && played[starts[nstarts - 1]] == num(1, 0) && !says("skipped"), "and back: that one is loaded after all");
    slow = false; cmd("play stop"); run(1);

    puts("which network");
    strcpy(if_req, "wlan0"); run(1);
    must(!strcmp(cfg.iface, "wlan0") && !strcmp(if_mode, "wlan0") && !answers(&g[0]), "another one, at once");
    R.there = "wlan0"; run(3);
    must(answers(&g[0]) && s.wifi, "the receiver is found there");
    char c[80];
    cfg.iface = "eth0"; must(saved_interface(c) && !strcmp(c, "wlan0"), "it is kept...");
    cfg.iface = "eth1"; must(!saved_interface(c) || strcmp(c, "wlan0"), "...until ETA is set up for another");
    cfg.iface = "auto"; must(saved_interface(c) && !strcmp(c, "wlan0"), "set up for automatic, a choice of the user's stays");
    must(first_interface(c) && !strcmp(c, "eth0"), "automatic begins with a cable");
    ifs[2].usual = true; must(first_interface(c) && !strcmp(c, "wlan0"), "or with what the system uses");
    ifs[2].link = false; must(first_interface(c) && !strcmp(c, "eth0"), "if that is connected");
    ifs[0].link = false; must(first_interface(c) && !strcmp(c, "eth0"), "nothing is connected yet: it starts all the same");
    ifs[2].usual = false; ifs[0].link = ifs[2].link = true;
    cfg.iface = "wlan0";
    strcpy(if_req, "auto"); run(15);
    must(!strcmp(cfg.iface, "wlan0") && !strcmp(if_mode, "auto") && says("\"interface_mode\":\"auto\""), "automatic: it stays where the receiver answers");
    ahead_req = 0; play(1, -1); run(3);
    R.there = "eth0"; run(20);
    must(!strcmp(cfg.iface, "eth0") && R.streaming && !s.wifi, "the receiver moves to the cable: the music follows");
    cmd("play stop"); ahead_req = 1; run(1);
    play(1, -1); run(2);
    must(R.ahead && R.streaming, "songs sent ahead there");
    R.there = "wlan0"; ifs[0].link = false; run(1.5);
    must(!strcmp(cfg.iface, "eth0"), "the cable is pulled: it stays while the receiver plays what it has stored");
    run(30);
    must(!strcmp(cfg.iface, "wlan0") && R.streaming && R.ahead && R.opens == 2, "then the music follows to Wi-Fi");
    must(counts(0, nplayed), "from the frame after the last one heard");
    cmd("play stop"); ahead_req = 0; run(1);
    ifs[0].link = true; R.there = "eth0"; run(20);
    play(1, -1); run(3);
    must(!strcmp(cfg.iface, "eth0") && R.streaming, "back on the cable");
    ifs[1].link = true; R.there = "eth1"; run(25);
    must(!strcmp(cfg.iface, "eth1") && R.streaming, "to another one");
    cmd("play stop"); run(1);
    R.there = "wlan0"; ifs[0].link = ifs[1].link = false; run(12);
    must(!strcmp(cfg.iface, "wlan0") && answers(&g[0]), "no cable: Wi-Fi");
    ifs[0].link = true; run(15);
    must(!strcmp(cfg.iface, "wlan0"), "a cable without the receiver: it stays on Wi-Fi");
    R.too = "eth0"; play(1, -1); run(15);
    must(!strcmp(cfg.iface, "wlan0"), "the receiver is on the cable too: not while music plays");
    cmd("play stop"); run(15);
    must(!strcmp(cfg.iface, "eth0") && answers(&g[0]), "then it goes back to the cable");
    strcpy(if_req, "wlan0"); run(2);
    open_fails = true; strcpy(if_req, "eth0"); run(1);
    must(!strcmp(cfg.iface, "wlan0") && says("can't use the network interface eth0") && answers(&g[0]), "one that can't be opened changes nothing");

    open_fails = false; R.there = "eth0"; R.too = NULL; ifs[2].link = false;
    strcpy(if_req, "auto"); run(20); play(1, -1); run(3);
    must(!strcmp(cfg.iface, "eth0") && R.streaming, "music plays over the only one there is");
    pulled = "eth0"; run(2);
    must(says("\"state\":\"DISCOVERING\"") && says("the network interface eth0 is gone") && says("\"interface_mode\":\"auto\""), "its adapter is pulled: the status says so");
    must(!strcmp(if_mode, "auto") && !if_used[0], "and none is listed as in use");
    strcpy(if_req, "eth0"); mode_req = MODE_PRIORITY; run(1);
    must(says("can't use the network interface eth0") && says("\"interface_mode\":\"auto\"") && s.mode == MODE_PRIORITY, "and commands still work");
    pulled = ""; run(3);
    must(!strcmp(cfg.iface, "eth0") && !strcmp(if_used, "eth0") && R.streaming && !says("last_error") && says("\"state\":\"STREAMING\""), "it is back: the music goes on");
    pulled = "eth0"; run(1); ifs[2].link = true; R.there = "wlan0"; run(4);
    must(!strcmp(cfg.iface, "wlan0") && R.streaming, "or another one is there: it goes on over that");
    pulled = ""; mode_req = MODE_NORMAL; cmd("play stop"); run(1);

    puts("DSD, and a DAC that takes none: made into PCM");
    dsf(3, 3072000, 188); dsf(4, 3072000, 188);   /* 2 s each */
    for (int ahead = 0; ahead < 2; ahead++) for (int off = 0; off < 2; off++) {
        ahead_req = ahead; dither_req = off ? 2 : 0; run(1);
        play(3, 4); run(1.5);
        must(R.streaming && R.ahead == ahead && R.rate == 48000 && says("\"dsd_rate\":3072000,\"dop\":false") && !says("\"bit_perfect\":true"), "it plays at a rate the DAC takes, and isn't called bit-perfect");
        run(5);
        uint32_t loud = 0, most = 0;
        for (uint32_t i = 0; i < nplayed; i++) for (int c = 0; c < 2; c++) { uint32_t x = (uint32_t)abs((int16_t)(played[i] >> 16 * c)); loud += x > 0; if (x > most) most = x; }
        must(R.opens == 1 && nplayed <= 2 * 188 * 512 && nplayed >= 2 * 188 * 512 - (ahead ? 0 : 48000 * 6 / 100) && !R.streaming, "two songs, no gap, every frame");
        must(off ? !loud : loud > nplayed / 8 && most <= 1, off ? "dither off: silence is silence" : "dither: the last bit moves, and nothing else");
    }

    puts("crossfeed");
    ahead_req = 1; play(1, -1); run(2);
    must(R.opens == 1 && says("\"crossfeed\":\"off\"") && says("\"bit_perfect\":true") && counts(0, nplayed), "off: every sample as it is");
    strcpy(feed_req, "6 700 280"); run(.1); strcpy(feed_req, "0 0 0"); run(2);   /* mono: both sides the same, but for the dither */
    must(R.opens == 2 && says("\"crossfeed\":\"0 0 0\"") && says("\"bit_perfect\":false,\"crossfeed\":true,\"to_rate\":44100,\"to_bits\":16") && !says("\"bit_perfect\":true"), "set while a stored song plays: sent again, once");
    bool same = nplayed > starts[1] + RATE;
    for (uint32_t i = starts[1]; i < nplayed; i++) same = same && abs((int16_t)played[i] - (int16_t)(played[i] >> 16)) <= 3;
    must(same, "and heard");
    strcpy(feed_req, "off"); run(2);
    must(R.opens == 3 && counts(starts[2], nplayed), "off again: every sample as it is");
    ahead_req = 0; run(1); strcpy(feed_req, "0 0 0"); run(1);
    must(R.opens == 4 && !R.ahead, "live: at once, in the same stream");
    cmd("play stop"); run(1);
    puts("ok   test_ahead_send");
    char rm[64];
    snprintf(rm, sizeof rm, "rm -rf %s", dir);
    return system(rm) != 0;
}
