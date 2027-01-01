/* An update file from the Mac to a receiver (SPEC 7.5), and a switch to the other system on its card: control.c and update.c themselves, on a pretend clock, against a pretend
 * receiver that keeps the rules, over a network that loses and repeats packets. make -C mac test-etad
 * SPDX-License-Identifier: MIT */
#include <SystemConfiguration/SystemConfiguration.h>
#include <stdlib.h>
static int quits;   /* etad would have ended here */
#define exit(x) (quits++)
#define etad_now_ns pretend_now_ns
#include "../mac/Daemon/control.c"
#undef exit
#include "sha-256.h"
#include <assert.h>
static uint64_t T = 1000000000000ull;
uint64_t pretend_now_ns(void) { return T; }
etad_t W;
_Atomic int sender_pace;
const uint8_t etad_broadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
static const uint8_t mac[6] = { 2, 0, 0, 0, 0, 1 };
static bool lost;   /* the adapter in use */
static bpf_if ifs[1] = { { .fd = 1, .name = "en3", .mtu = 1500, .ufd = -1 } };
static disc_rec none[DISC_MAX];
static uint8_t only[6];   /* the interface hears this one; 0: everyone */
int bpf_set_peer(bpf_if *t, const uint8_t m[6]) { (void)t; if (m) memcpy(only, m, 6); else memset(only, 0, 6); return 0; }
int bpf_recv(bpf_if *t, uint8_t *b, size_t n, uint8_t s[6]) { (void)t; (void)b; (void)n; (void)s; return lost ? -ENXIO : 0; }
static bool plugged;   /* a second adapter */
int iface_scan(iface_info *o, int max)
{
    (void)max;
    for (int i = 0; i < 1 + plugged; i++) { o[i] = (iface_info){ .link = true, .mtu = 1500 }; strcpy(o[i].name, i ? "en7" : "en3"); }
    return 1 + plugged;
}
void iface_refresh(const char *n, bool *l, uint32_t *m) { (void)n; *l = true; *m = 1500; }
int dnssd_start(dispatch_queue_t x) { (void)x; return 0; }
const disc_rec *dnssd_table(void) { return none; }
bool eui64_mac(const struct in6_addr *a, uint8_t m[6]) { (void)a; (void)m; return false; }
void stream_publish(const stream_params *p) { atomic_store(&W.started_epoch, p->epoch); }
static bool music, stopped;
volatile bool eta_dec_queue = true;
bool play_active(void) { return music; }
bool play_ready(void) { return music; }
bool play_paused(void) { return false; }
bool play_whole(void) { return false; }
void play_again(void) {}
void play_stop(void) { stopped = true; music = false; }
void play_pause(void) {}
void play_info(play_status *o) { memset(o, 0, sizeof *o); }

/* ---- the receiver ---- */
enum { GOOD, REVERTS, NO_DAC_THEN, NEVER_BACK, WRITTEN_LOST, KEPT_LOST, DIES, FORGETS, BAD_CARD, OLD_CARD, SLOW, STUCK };
enum { LEN = 200000 };
static struct {
    int how, step, keeps; bool on, playing, begun; uint16_t epoch, gen; char sys[16], ver[32]; bool dac;
    uint32_t place; uint64_t back, wrote, next; uint8_t hdr[ETA_UPD_HDR]; int pieces, ends;
    int nwb;   /* CAPS NO_WAY_BACK (0x32): 0 none, else that byte */
    const char *name; uint8_t id; const uint8_t *at;   /* DEVICE_ID, 16 times; its address */
    /* the other system on its card */
    const char *offers;   /* CAPS OTHER_SYSTEM (0x33) */
    enum { ODE_STARTS, BETA_RETURNS, NOTHING_RETURNS } then; const uint8_t *ode_at;
    int refuse; uint64_t refuse_until;
    bool silent, last_lost, near;   /* no answer; no "restarts"; somebody else's Pi with ODE is on */
    int asked, asked_playing; uint64_t ready, off;
} R;
static const uint8_t mac2[6] = { 2, 0, 0, 0, 0, 2 }, near_mac[6] = { 2, 0, 0, 0, 0, 3 };
static uint8_t file[ETA_UPD_HDR + LEN], got[LEN];
static struct { uint8_t b[600]; int n; uint64_t at; const uint8_t *from; } net[64];
static int nnet, loss, twice;
static bool chance(int percent) { return percent && random() % 100 < percent; }
static void out(int n, const uint8_t *b)
{
    for (int k = 0; k < (chance(twice) ? 2 : 1); k++) if (!chance(loss) && nnet < 64) { memcpy(net[nnet].b, b, (size_t)n); net[nnet].n = n; net[nnet].from = R.at; net[nnet++].at = T + 1 * MS + (uint64_t)k * MS; }
}
static void state(int st, int why)
{
    uint8_t b[64], r[2] = { (uint8_t)st, (uint8_t)why }, p[4];
    eta_ctrl_begin(b, sizeof b, ETA_T_UPDATE_STATE, R.epoch);
    eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_UPDATE_RESULT, r, 2);
    eta_put32(p, R.place);
    if (st == ETA_UPD_RECEIVING) eta_ctrl_add_tlv(b, sizeof b, ETA_TAG_UPDATE_PLACE, p, 4);
    out(eta_ctrl_finish(b), b);
}
static void caps_status(bool caps)
{
    uint8_t b[600], v = ETA_VERSION, st = R.playing ? ETA_ST_STREAMING : ETA_ST_IDLE, id[ETA_DEVID_LEN], f[5] = { ETA_FMT_S16_LE }, p[2], run = R.playing, z[24] = { 0 };
    memset(id, R.id, sizeof id);
    eta_put32(f + 1, 48000);
    eta_ctrl_begin(b, sizeof b, caps ? ETA_T_CAPS : ETA_T_STATUS, R.epoch);
#define TLV(t, x, n) eta_ctrl_add_tlv(b, sizeof b, t, x, n)
    TLV(ETA_TAG_STATE, &st, 1);
    if (caps) {
        char sys[64];
        eta_put16(p, 1500);
        TLV(ETA_TAG_VERSIONS, &v, 1); TLV(ETA_TAG_NAME, R.name, (uint8_t)strlen(R.name)); TLV(ETA_TAG_FORMATS, f, R.dac ? 5 : 0); TLV(ETA_TAG_MAX_PACKET, p, 2); TLV(ETA_TAG_DEVICE_ID, id, sizeof id);
        if (R.how != OLD_CARD) TLV(ETA_TAG_SYSTEM, sys, (uint8_t)snprintf(sys, sizeof sys, "%s %s", R.sys, R.ver));
        if (R.offers) TLV(0x33, R.offers, (uint8_t)strlen(R.offers));
        if (R.nwb) { uint8_t w = (uint8_t)R.nwb; TLV(0x32, &w, 1); }
    } else {
        TLV(ETA_TAG_OUTPUT_RUNNING, &run, 1);
        eta_put16(p, R.gen);
        if (R.playing) { TLV(ETA_TAG_GENERATION, p, 2); TLV(ETA_TAG_PLAYED_POS, z, 8); TLV(ETA_TAG_COUNTERS, z, 24); TLV(ETA_TAG_OUTPUT_DELAY, z, 4); TLV(ETA_TAG_RING_LEVEL, z, 4); }
    }
    out(eta_ctrl_finish(b), b);
}
static void becomes_ode(uint8_t id, const uint8_t *at, const char *name) { strcpy(R.sys, "ode-os"); strcpy(R.ver, "2.5.0"); R.id = id; R.at = at; R.name = name; R.offers = NULL; R.playing = false; }
static void restart(const char *v, bool dac) { snprintf(R.ver, sizeof R.ver, "%s", v); R.dac = dac; R.on = false; R.back = T + 20000 * MS; R.epoch += 7; R.begun = R.playing = false; }
int bpf_send(bpf_if *t, const uint8_t dst[6], const void *buf, size_t len)
{
    (void)t;
    const uint8_t *b = buf;
    bool all = !memcmp(dst, etad_broadcast, 6);
    if (R.near && all && b[3] == ETA_T_HELLO) {
        __typeof__(R) me = R;
        becomes_ode(0xe7, near_mac, "Kitchen");
        caps_status(true);
        R = me;
    }
    assert(memcmp(dst, near_mac, 6));   /* it isn't ours */
    if (!all && memcmp(dst, R.at, 6)) return 0;
    eta_ctrl_hdr h;
    eta_tlv_index x;
    if (!R.on || chance(loss) || eta_ctrl_hdr_read(b, len, &h) || eta_tlv_index_build(b, len, &x) < 0) return 0;
    if (h.type == ETA_T_HELLO) caps_status(true);
    if (h.type == ETA_T_CLOSE) R.playing = false;
    if (h.type == ETA_T_PROBE || h.type == ETA_T_OPEN) {
        uint8_t o[64], tag = h.type == ETA_T_OPEN ? ETA_TAG_GENERATION : ETA_TAG_PROBE_SIZE;
        if (h.type == ETA_T_OPEN) { assert(!R.begun); R.playing = true; R.gen = eta_get16(x.v[tag]); }   /* no music may be opened during an update */
        eta_ctrl_begin(o, sizeof o, h.type == ETA_T_OPEN ? ETA_T_OPEN_OK : ETA_T_PROBE_OK, R.epoch);
        eta_ctrl_add_tlv(o, sizeof o, tag, x.v[tag], 2);
        out(eta_ctrl_finish(o), o);
    }
    if (h.type != ETA_T_UPDATE) return 0;
    assert(len <= 1302 && R.how != OLD_CARD);
    if (R.how == DIES && R.pieces == 50) { R.on = false; R.back = ~0ull; return 0; }
    switch (x.v[ETA_TAG_UPDATE_STEP][0]) {
    case ETA_UPD_BEGIN:
        if (R.playing) { state(ETA_UPD_REFUSED, ETA_UPD_EBUSY); break; }
        if (memcmp(R.hdr, x.v[ETA_TAG_UPDATE_HEADER], ETA_UPD_HDR)) { memcpy(R.hdr, x.v[ETA_TAG_UPDATE_HEADER], ETA_UPD_HDR); R.place = 0; }
        R.begun = true;
        state(ETA_UPD_RECEIVING, 0);
        break;
    case ETA_UPD_PIECE: {
        uint8_t d[1300];
        int n = eta_tlv_join(b, len, ETA_TAG_UPDATE_DATA, d, sizeof d);
        if (R.how == FORGETS && R.pieces == 60) { R.begun = false; R.pieces++; }   /* its program restarted; it still has the pieces */
        if (!R.begun) { state(ETA_UPD_REFUSED, ETA_UPD_ENOTBEGUN); break; }
        bool takes = !(R.how == SLOW && T < R.next) && !(R.how == STUCK && R.place >= LEN / 2);   /* else it only says where it is */
        if (takes && R.how == SLOW) R.next = T + 4000 * MS;
        if (takes && n > 0 && eta_get32(x.v[ETA_TAG_UPDATE_PLACE]) == R.place && R.place + (uint32_t)n <= LEN) { memcpy(got + R.place, d, (size_t)n); R.place += (uint32_t)n; }
        R.pieces++;
        state(ETA_UPD_RECEIVING, 0);
        break;
    }
    case ETA_UPD_END:
        if (!R.begun || R.place != LEN) { state(R.begun ? ETA_UPD_RECEIVING : ETA_UPD_REFUSED, ETA_UPD_ENOTBEGUN); break; }
        if (!R.wrote) R.wrote = T + 5000 * MS;
        if (T < R.wrote) { state(ETA_UPD_WRITING, 0); break; }
        if (R.how == BAD_CARD) { state(ETA_UPD_REFUSED, ETA_UPD_EWRITE); break; }
        if (R.how != WRITTEN_LOST) state(ETA_UPD_WRITTEN, 0);
        if (R.how == NEVER_BACK) { R.on = false; R.back = ~0ull; }
        else restart(R.how == REVERTS ? "1.2.0" : "1.3.0-beta.1", R.how != NO_DAC_THEN);
        break;
    case ETA_UPD_KEEP:
        assert(!strcmp(R.ver, "1.3.0-beta.1") && R.dac && x.n[ETA_TAG_SYSTEM] == 20 && !memcmp(x.v[ETA_TAG_SYSTEM], "beta-os 1.3.0-beta.1", 20));
        R.keeps++;
        if (R.how == KEPT_LOST && R.keeps < 5) break;
        state(ETA_UPD_KEPT, 0);
        break;
    case 5:   /* start the other system */
        assert(R.offers && x.n[0x33] == strlen(R.offers) && !memcmp(x.v[0x33], R.offers, x.n[0x33]));   /* never what wasn't offered */
        R.asked++;
        R.asked_playing += R.playing;
        if (R.silent) break;
        if (R.playing) { state(ETA_UPD_REFUSED, ETA_UPD_EBUSY); break; }
        if (R.refuse && (!R.refuse_until || T < R.refuse_until)) { state(ETA_UPD_REFUSED, R.refuse); break; }
        if (!R.ready) R.ready = T + 2000 * MS;
        if (T < R.ready) { state(ETA_UPD_WRITING, 0); break; }
        if (!R.last_lost) state(ETA_UPD_WRITTEN, 0);
        if (!R.off) R.off = T + 3000 * MS;
    }
    return 0;
}
static void run(double s)
{
    for (int k = 0; k < (int)(s * 500); k++) {
        T += 2 * MS;
        if (!R.on && T >= R.back) R.on = true;
        if (R.off && T >= R.off) {
            char v[32];
            strcpy(v, R.ver);
            R.off = 0;
            R.offers = NULL;
            restart(v, true);
            if (R.then == NOTHING_RETURNS) R.back = ~0ull;
            if (R.then == ODE_STARTS) becomes_ode(0xd0, R.ode_at, "ODE");
        }
        for (int i = 0; i < nnet;) {
            if (net[i].at > T) { i++; continue; }
            uint8_t b[600]; int n = net[i].n; const uint8_t *src = net[i].from;
            memcpy(b, net[i].b, (size_t)n);
            net[i] = net[--nnet];
            static const uint8_t anyone[6];
            if (!memcmp(only, anyone, 6) || !memcmp(only, src, 6)) on_packet(0, b, n, src, T);
        }
        if (R.on && k % 50 == 0) caps_status(false);
        tick();
    }
}
static char dir[] = "/tmp/eta-update-XXXXXX";
static void begin(const char *what, int how)
{
    printf("     %s\n", what);
    memset(&c, 0, sizeof c);
    memset(g, 0, sizeof g);
    memset(&R, 0, sizeof R);
    memset(got, 0, sizeof got);
    free(upd.file);
    memset(&upd, 0, sizeof upd);
    memset(&osw, 0, sizeof osw);
    memset(only, 0, sizeof only);
    next_look = 0;
    atomic_store(&updating, false);
    ng = 1; nnet = 0; music = stopped = false;
    c.pinned = -1; c.mode_auto = true; c.state_dir = dir; c.ifs = ifs; c.nifs = 1; c.cycle_us = 500;
    eta_clock_init(&c.clk, 48000, 0, 0);
    R.how = how; R.on = R.dac = true; R.epoch = 100; R.name = "Beta-OS"; R.id = 0xb1; R.at = R.ode_at = mac;
    strcpy(R.sys, "beta-os"); strcpy(R.ver, "1.2.0");
    run(3);
    assert(c.st == READY);
}
static void make(const char *system, const char *version)
{
    eta_update u = { .length = LEN };
    strcpy(u.system, system); strcpy(u.board, "pi4"); strcpy(u.version, version);
    calc_sha_256(u.sha256, file + ETA_UPD_HDR, LEN);
    assert(!eta_update_write(file, &u));
}
static const char *send_file(size_t n)
{
    uint8_t *f = malloc(n);
    const char *err;
    memcpy(f, file, n);
    int r = control_update(f, n, NULL, &err);
    assert((r == 0) == !err);
    return err;
}
static const char *to_other(const char *system)
{
    const char *err;
    int r = control_switch(system, &err);
    assert((r == 0) == !err);
    return err;
}
static bool status_says(const char *x) { char *j = control_status_json(); bool r = j && strstr(j, x); free(j); return r; }
static void offers(const char *other) { R.offers = other; caps_status(true); run(.1); }
static bool plays_to(uint8_t id) { music = true; run(3); bool r = R.playing && R.id == id && c.pr.id[0] == id; music = false; run(1); return r; }
#define SWITCH(st, error) do { if (!status_says("\"switch\":{\"state\":\"" st "\",\"system\":\"ode-os\",\"error\":" error)) { char *j_ = control_status_json(); printf("FAIL line %d: %s\n", __LINE__, strstr(j_, "\"rx_other\"")); return 1; } } while (0)
#define SAYS(e, part) do { const char *e_ = (e); if (!e_ || !strstr(e_, part)) { printf("FAIL line %d: says \"%s\"\n", __LINE__, e_ ? e_ : "nothing"); return 1; } } while (0)
#define IS(what) do { if (upd.st != (what)) { printf("FAIL line %d: state %d (%s), place %u\n", __LINE__, upd.st, upd.error, upd.place); return 1; } } while (0)

static int switching(void)
{
    begin("the other system on its card: only a name counts, and only its latest CAPS", GOOD);
    assert(status_says("\"rx_other\":\"\",\"switch\":null"));
    offers("ode-os"); assert(status_says("\"rx_other\":\"ode-os\",\"switch\":null")); offers(NULL); assert(status_says("\"rx_other\":\"\""));
    offers("a23456789-12345"); assert(status_says("\"rx_other\":\"a23456789-12345\""));
    static const char *const bad[] = { "", "ODE-OS", "ode os", "ode_os", "ode-os\"", "a23456789-123456" };
    for (int i = 0; i < 6; i++) { offers("ode-os"); offers(bad[i]); assert(status_says("\"rx_other\":\"\"")); }
    begin("refused: none, or not that one; the receiver isn't asked", GOOD);
    SAYS(to_other("ode-os"), "doesn't have that system"); SAYS(to_other(""), "doesn't have that system");
    offers("ode-os"); SAYS(to_other("lyte-os"), "doesn't have that system"); run(2); assert(!R.asked && !control_updating() && status_says("\"switch\":null"));
    begin("refused while an update runs, and an update while it switches", GOOD);
    offers("ode-os"); assert(!send_file(sizeof file)); SAYS(to_other("ode-os"), "An update is already running"); run(40); IS(UPD_DONE); assert(!R.asked);
    make("beta-os", "1.3.1"); assert(!to_other("ode-os") && control_updating()); SAYS(send_file(sizeof file), "already starting its other system"); SAYS(to_other("ode-os"), "already starting its other system");
    make("beta-os", "1.3.0-beta.1");

    for (int k = 0; k < 4; k++) {
        static const char *const what[] = { "ODE comes up at the same address under another DEVICE_ID: music goes to it", "at another address, with autoswitch off",
                                            "somebody else's ODE was on all along: not that one", "over a network that loses 30% and repeats 10%" };
        begin(what[k], GOOD);
        if (k == 1) { no_switch = true; R.ode_at = mac2; bpf_set_peer(&ifs[0], hears()); }
        offers("ode-os"); R.near = k == 2;
        if (k == 3) loss = 30, twice = 10;
        assert(!to_other("ode-os")); SWITCH("asking", "null"); run(4); SWITCH("restarting", "null"); run(12); SWITCH("restarting", "null"); assert(control_updating() && c.pr.id[0] == 0xb1);
        run(12); loss = twice = 0; run(1); SWITCH("done", "null");
        assert(!control_updating() && c.st == READY && status_says("\"rx_system\":\"ode-os\",\"rx_version\":\"2.5.0\"") && status_says("\"rx_other\":\"\""));
        if (k == 1) assert(!memcmp(only, mac2, 6));
        assert(plays_to(0xd0)); no_switch = false;
    }
    begin("while music plays: it fades out, the stream closes, and only then the receiver is asked", GOOD);
    offers("ode-os"); music = true; run(2); assert(R.playing && !to_other("ode-os") && stopped);
    run(.1); assert(R.playing && c.sp.hold); run(.4); assert(!R.playing && R.asked && !R.asked_playing);
    music = true; run(10); assert(!R.playing); run(20); SWITCH("done", "null"); assert(R.playing && R.id == 0xd0); music = false; run(1);   /* somebody pressed play meanwhile */
    begin("its last answer gets lost", GOOD);
    offers("ode-os"); R.last_lost = true; assert(!to_other("ode-os")); run(14); SWITCH("restarting", "null"); run(14); SWITCH("done", "null"); assert(plays_to(0xd0));
    begin("no answer: given up after 10 s", GOOD);
    offers("ode-os"); R.silent = true; assert(!to_other("ode-os")); run(9.5); SWITCH("asking", "null"); run(1); SWITCH("failed", "\"The receiver doesn't answer."); assert(R.asked >= 45 && R.asked <= 51 && plays_to(0xb1));
    begin("βETA OS answers again: failed", GOOD);
    offers("ode-os"); R.then = BETA_RETURNS; assert(!to_other("ode-os")); run(20); SWITCH("restarting", "null"); run(8); SWITCH("failed", "\"ODE didn't start. βETA OS is running again.\""); assert(plays_to(0xb1));
    begin("nothing answers: given up after 5 minutes", GOOD);
    offers("ode-os"); R.then = NOTHING_RETURNS; R.near = true; assert(!to_other("ode-os")); run(300); SWITCH("restarting", "null"); run(5); SWITCH("failed", "\"ODE doesn't answer. Open its page:"); assert(c.pr.id[0] == 0xb1 && !control_updating());
    static const struct { int why; const char *says; } no[] = { { ETA_UPD_ESYSTEM, "\"error\":\"ODE isn't on the receiver's card any more." }, { ETA_UPD_ETRIAL, "\"error\":\"The receiver is still trying" }, { ETA_UPD_EWRITE, "\"error\":\"The receiver couldn't get ODE ready." } };
    for (int k = 0; k < 3; k++) {
        begin("the receiver refuses: asked once, and it says why", GOOD);
        offers("ode-os"); R.refuse = no[k].why; assert(!to_other("ode-os")); run(1); SWITCH("failed", "\""); assert(status_says(no[k].says) && R.asked == 1 && plays_to(0xb1));
    }
    begin("busy: asked every second, for 15 s", GOOD);
    offers("ode-os"); R.refuse = ETA_UPD_EBUSY; assert(!to_other("ode-os")); run(14); SWITCH("asking", "null"); assert(R.asked >= 13 && R.asked <= 15); run(3); SWITCH("failed", "\"The receiver is busy");
    begin("busy for 5 s", GOOD);
    offers("ode-os"); R.refuse = ETA_UPD_EBUSY; R.refuse_until = T + 5000 * MS; assert(!to_other("ode-os")); run(35); SWITCH("done", "null");
    return 0;
}

int main(void)
{
    freopen("/tmp/eta-test-update.log", "w", stderr);
    assert(mkdtemp(dir));
    W.shm = calloc(1, sizeof *W.shm);
    W.shm->ring_bytes = ETA_SHM_RING_BYTES; W.shm->phys = ETA_SHM_PHYS_S16; W.shm->rate = 48000; W.shm->bytes_per_frame = 4;
    q = dispatch_queue_create("test", DISPATCH_QUEUE_SERIAL);
    for (int i = 0; i < LEN; i++) file[ETA_UPD_HDR + i] = (uint8_t)random();
    make("beta-os", "1.3.0-beta.1");

    begin("an update, start to end; the status tells how far it is", GOOD);
    char *j = control_status_json();
    eta_update what;
    const char *no;
    uint8_t *f = malloc(sizeof file);
    memcpy(f, file, sizeof file);
    assert(!control_update(f, sizeof file, &what, &no) && !strcmp(what.version, "1.3.0-beta.1") && !control_updating());   /* only asking */
    assert(strstr(j, "\"rx_system\":\"beta-os\",\"rx_version\":\"1.2.0\",\"rx_no_way_back\":false,\"update\":null")); free(j);
    assert(!send_file(sizeof file)); assert(control_updating());
    SAYS(send_file(sizeof file), "already running");
    run(.1); IS(UPD_SENDING); j = control_status_json(); assert(strstr(j, "\"update\":{\"state\":\"sending\",\"system\":\"beta-os\",\"version\":\"1.3.0-beta.1\",\"percent\":")); free(j);
    run(2); IS(UPD_WRITING); assert(!memcmp(got, file + ETA_UPD_HDR, LEN)); assert(R.pieces == (LEN + 1274) / 1275);
    run(6); IS(UPD_RESTARTING); run(21); IS(UPD_DONE); assert(R.keeps == 1 && !control_updating() && c.st == READY && !strcmp(rx_version, "1.3.0-beta.1"));
    SAYS(send_file(sizeof file), "already has this version");
    printf("     the receiver says the other system's one start failed: the status tells the player\n");
    j = control_status_json(); assert(strstr(j, "\"rx_no_way_back\":false")); free(j);
    R.nwb = 1; caps_status(true); run(1); j = control_status_json(); assert(strstr(j, "\"rx_system\":\"beta-os\"") && strstr(j, "\"rx_no_way_back\":true")); free(j);
    R.nwb = 2; caps_status(true); run(1); j = control_status_json(); assert(strstr(j, "\"rx_no_way_back\":false")); free(j);   /* only 1 is yes */
    R.nwb = 1; caps_status(true); run(1); R.nwb = 0; caps_status(true); run(1); j = control_status_json(); assert(strstr(j, "\"rx_no_way_back\":false")); free(j);   /* every CAPS counts anew */


    begin("while music plays: it stops, the update goes, and music can play afterwards", GOOD);
    music = true; run(2); assert(R.playing); assert(!send_file(sizeof file)); assert(stopped);
    run(.1); assert(R.playing && c.sp.hold); run(.3); assert(!R.playing);   /* it fades out, then the stream closes */
    music = true;   /* somebody presses play meanwhile */
    run(40); IS(UPD_DONE); run(2); assert(R.playing); music = false; run(1);

    for (int l = 5; l <= 30; l += 25) {
        begin(l == 5 ? "a network that loses 5% and repeats 10%" : "a network that loses 30% and repeats 10%", GOOD);
        loss = l; twice = 10; assert(!send_file(sizeof file)); run(l == 5 ? 60 : 150); loss = twice = 0; run(30); IS(UPD_DONE); assert(!memcmp(got, file + ETA_UPD_HDR, LEN));
        assert(R.pieces < (l == 5 ? 210 : 450));   /* 174 and 320 on average: a repeated answer doesn't double what follows */
    }
    begin("its program restarts on the way: it goes on where it was", FORGETS);
    assert(!send_file(sizeof file)); run(40); IS(UPD_DONE); assert(R.pieces < 170 && !memcmp(got, file + ETA_UPD_HDR, LEN));
    begin("the answer \"written\" gets lost", WRITTEN_LOST);
    assert(!send_file(sizeof file)); run(60); IS(UPD_DONE);
    begin("the answer \"kept\" gets lost four times", KEPT_LOST);
    assert(!send_file(sizeof file)); run(60); IS(UPD_DONE); assert(R.keeps == 5);
    begin("the new version doesn't work: it comes back with the old one", REVERTS);
    assert(!send_file(sizeof file)); run(60); IS(UPD_FAILED); SAYS(upd.error, "went back to the old one"); assert(!R.keeps);
    begin("the new version finds no DAC: not kept", NO_DAC_THEN);
    assert(!send_file(sizeof file)); run(60); IS(UPD_RESTARTING); assert(!R.keeps); R.dac = true; caps_status(true); run(1); IS(UPD_DONE);
    begin("it still finds none", NO_DAC_THEN);
    assert(!send_file(sizeof file)); run(320); IS(UPD_FAILED); SAYS(upd.error, "found no DAC"); assert(!R.keeps);
    begin("it never comes back", NEVER_BACK);
    assert(!send_file(sizeof file)); run(320); IS(UPD_FAILED); SAYS(upd.error, "didn't come back"); assert(!control_updating());
    begin("the power goes while it is sent; the next try goes on from there", DIES);
    assert(!send_file(sizeof file)); run(12); IS(UPD_FAILED); SAYS(upd.error, "stopped answering");
    R.on = true; R.how = GOOD; run(3); assert(!send_file(sizeof file)); run(40); IS(UPD_DONE); assert(R.pieces < 160);
    begin("a receiver that takes a piece every 4 s: longer than 10 minutes, but it keeps going", SLOW);
    assert(!send_file(sizeof file)); run(400); IS(UPD_SENDING); run(200); IS(UPD_SENDING); run(100); IS(UPD_DONE); assert(!memcmp(got, file + ETA_UPD_HDR, LEN));
    begin("a receiver that answers but takes no more pieces: given up a minute later", STUCK);
    assert(!send_file(sizeof file)); run(30); IS(UPD_SENDING); run(40); IS(UPD_FAILED); SAYS(upd.error, "didn't get any further"); assert(!R.keeps);
    begin("the card can't be written", BAD_CARD);
    assert(!send_file(sizeof file)); run(20); IS(UPD_FAILED); SAYS(upd.error, "couldn't write its card");
    begin("a card from before updates", OLD_CARD);
    SAYS(send_file(sizeof file), "by hand once");

    begin("files that are refused before anything is sent", GOOD);
    SAYS(send_file(100), "isn't an update file"); SAYS(send_file(sizeof file - 1), "damaged or incomplete");
    file[5000] ^= 1; SAYS(send_file(sizeof file), "damaged or incomplete"); file[5000] ^= 1;
    make("lyte-os", "1.3.0"); SAYS(send_file(sizeof file), "another system");
    make("ode-os", "2.5.0"); SAYS(send_file(sizeof file), "This is an ODE update. Drop it on a Pi that runs ODE. To put ODE beside βETA OS, use the file ending in -with-ode.update.");
    make("beta-os", "1.1.9"); SAYS(send_file(sizeof file), "newer");
    file[0] = 'x'; SAYS(send_file(sizeof file), "isn't an update file");
    assert(!R.begun && !control_updating());
    begin("a βETA OS file on ODE", GOOD);
    strcpy(R.sys, "ode-os"); caps_status(true); run(1); make("beta-os", "1.3.0-beta.1"); SAYS(send_file(sizeof file), "This is a βETA OS update. Drop it on a Pi that runs βETA OS.");
    if (switching()) return 1;
    make("beta-os", "1.3.0-beta.1");   /* the last ones: from here on etad wants to start again */
    begin("an adapter is plugged in while it is sent: that waits until the new version is kept and the apps have read so", GOOD);
    assert(!quits && !send_file(sizeof file)); run(.1); IS(UPD_SENDING); plugged = true;
    run(8); IS(UPD_RESTARTING); assert(!quits); run(20); IS(UPD_DONE); assert(R.keeps == 1 && !quits); run(3); assert(!quits); run(6); assert(quits);
    begin("the same, and it never comes back: no longer than the update itself waits", NEVER_BACK);
    quits = 0; assert(!send_file(sizeof file)); run(300); assert(control_updating() && !quits); run(20); IS(UPD_FAILED); assert(quits);
    puts("     the adapter in use is pulled out meanwhile, with etad's own queue and timer");
    int p[2];
    etad_cfg cfg = { dir, "auto" };
    assert(!pipe(p) && write(p[1], "", 1) == 1);   /* something to read, so that it finds out */
    quits = 0; plugged = false; lost = true; ifs[0].fd = p[0]; upd.st = UPD_RESTARTING; upd.written = T;
    control_start(&cfg, ifs, 1); usleep(200000);
    dispatch_sync(q, ^{ assert(dead_if && !quits); upd.st = UPD_DONE; upd.written = 0; });
    for (int i = 0; i < 100 && !quits; i++) { dispatch_sync(q, ^{ T += 100 * MS; }); usleep(5000); }
    dispatch_sync(q, ^{ assert(quits); });
    puts("ok   updating the receiver: every case");
    return 0;
}
