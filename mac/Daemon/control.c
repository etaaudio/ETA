/* Design item 39: the sender state machine (SPEC 12.1; Technical Plan ->
 * Connection states). SPDX-License-Identifier: MIT
 *
 * Runs on one serial dispatch queue: packets arrive through BPF read sources,
 * a 2 ms timer runs retries and "conditions, not events" (IO running, format
 * changes), and XPC requests hop onto the same queue. Based on the tested
 * state machine in linux/eta-send/main.c. */
#include "etad.h"
#include <SystemConfiguration/SystemConfiguration.h>
#include "eta_clock.h"
#include "eta_conf.h"
#include "eta_timeline.h"
#include "eta_tuning.h"
#include <dispatch/dispatch.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define MS 1000000ull
enum st { DISCOVERING, READY, PROBING, OPENING, STREAMING, CLOSING, FAULT };
static const char *const stname[] = { "DISCOVERING", "READY", "PROBING", "OPENING", "STREAMING", "CLOSING", "FAULT" };

static dispatch_queue_t q;
static struct {
    enum st st;
    const char *state_dir;
    bpf_if *ifs;
    int nifs;
    _Atomic int pinned;               /* interface the peer answered on; -1 until then */
    uint16_t epoch, next_gen;
    bool have_peer_epoch;
    pair_rec pr;                      /* the paired receiver (SPEC 11.1): its DEVICE_ID, last MAC and interface */
    uint8_t devid[ETA_DEVID_LEN];     /* ours, sent in every HELLO */
    uint16_t peer_epoch;
    eta_caps caps;
    char dac_name[64], rx_name[64];
    uint32_t caps_max_packet, max_packet, probe_size;   /* max_packet 0 = not agreed */
    int tries;
    uint64_t timer, next_hello, last_status, stream_start, join_at;   /* join_at: our OPEN_OK */
    uint64_t busy_until;   /* BUSY: another sender has the receiver; open again after this */
    uint64_t last_sound, sound_pos;   /* SPEC 1.7: when the ring last had a non-zero sample; scanned up to here */
    uint64_t sound_since;             /* start of the current run of sound (gaps under 300 ms don't break it) */
    uint64_t want_at;                 /* last tick the stream was wanted: a stop shorter than ETA_IO_HOLD_NS keeps it */
    bool yielded;                     /* TAKEN_OVER: no TAKEOVER until our audio starts anew */
    bool status_armed, noted_unsupported;
    stream_params sp;
    uint32_t stream_fmt_epoch;
    eta_format refused_fmt;
    uint32_t buffer_us, buffer_min_us;   /* the receiver's buffer level, CAPS BUFFER_MS or BUFFER_US (SPEC 1.4, 1.12), and its smallest */
    struct { char id[65], name[41]; bool cur, leader; } rx_out[8];   /* its playback devices, CAPS OUTPUTS (SPEC 1.5; leader: 1.10) */
    int n_rx_out;
    struct { char id[2 * ETA_DEVID_LEN + 1], name[41]; } rx_wait[4];   /* senders waiting to pair, CAPS WAITING (revision 1.8) */
    int n_rx_wait;
    uint32_t cycle_us;                /* the send cycle setting (SPEC 1.6), default 500 */
    bool cycle_fallback;              /* the receiver refused it (older than 1.6): 500 until the setting changes */
    uint32_t refused_rate;
    eta_clock clk;
    int64_t saved_ppb;
    double saved_integral;
    uint32_t rx_underruns_seen;
    uint64_t snd_underruns_seen;
    struct { bool have; uint8_t state, running; uint64_t played; uint32_t delay, ring, counters[6]; uint16_t arr[4], wr[4]; } rx;
    uint64_t dropped;
    bool mode_auto;                   /* auto: wired first, Wi-Fi if no wired path answers; else mode_name only */
    char mode_name[16];
    char last_error[192];             /* shown in status until the next CAPS from the peer */
    peer_list seen;                   /* receivers heard recently, any interface */
    bool failover;                    /* SPEC 11.2: off unless the user turns it on */
    int dsd_mode;                     /* DSD files: DSD_AUTO (native if the receiver lists it, else DoP), DSD_NATIVE, DSD_DOP */
    unsigned fo_round;                /* T_HELLO rounds in FAULT: which other path to try */
    unsigned disc_rounds;             /* HELLO rounds since DISCOVERING began */
    bool mac_on_ok[ETAD_MAX_IF];      /* the paired receiver's MAC on each interface, from CAPS this run */
    uint8_t mac_on[ETAD_MAX_IF][6];
} c = { .pinned = -1, .mode_auto = true };

/* ---- revision 1.9: a group of receivers (SPEC 11.4; docs/designs/multi_receiver.md) ----
 * Member 0 is the session above (c): its pairing, paths and failover. Members 1.. are plainer
 * sessions on whichever interface they answer on, matched by DEVICE_ID, else MAC. The group
 * shares one stream format, one cycle (sender.c) and one clock, which follows the leader. */
#define MAX_MEMBERS ETAD_MAX_MEMBERS
typedef struct {
    char sel[65];                 /* NAME or DEVICE_ID hex (8+ digits); "" = whoever answers first */
    bool have_lag;                /* STATUS SYNC_LAG (SPEC 10.3), every member, 0 included */
    int32_t lag_ns;
    uint32_t slips;
    uint64_t lag_at;
    /* members 1..: the session (member 0's is in c) */
    enum st st;
    bool paired, has_id, have_peer_epoch, status_armed, yielded;
    uint8_t mac[6], id[ETA_DEVID_LEN];
    int ifi;
    uint16_t peer_epoch, gen;
    uint32_t caps_max_packet, max_packet, probe_size, ppc, cap_frames, buffer_us, buffer_min_us;
    int tries;
    uint64_t timer, next_hello, last_status, busy_until, join_at;
    eta_caps caps;
    char rx_name[64], dac_name[64], last_error[96];
    uint8_t rstate;
    bool running;
    uint32_t counters[6], underruns_seen;
} member;
static member g[MAX_MEMBERS];
static int ng = 1;
static struct { int leader; uint64_t first_ok, next_sync, next_hello; } grp = { .leader = -1 };

static uint8_t cbuf[ETA_MAX_PACKET];
#define ADD(tag, p, n) eta_ctrl_add_tlv(cbuf, sizeof cbuf, (tag), (p), (n))

static void go(enum st n)
{
    if (n != c.st) fprintf(stderr, "etad: %s -> %s\n", stname[c.st], stname[n]);
    int pin = atomic_load(&c.pinned);
    if (pin >= 0 && c.pr.paired && (n == FAULT) != (c.st == FAULT)) {
        /* In FAULT the pinned interface hears anyone, so the receiver can answer from a new
         * MAC there (SPEC 11.1); the software check below still ignores strangers. */
        bpf_set_peer(&c.ifs[pin], n == FAULT || ng > 1 ? NULL : c.pr.mac);   /* a group hears every member */
    }
    if (n == FAULT && c.st != FAULT) c.fo_round = 0;
    if (n == DISCOVERING && c.st != DISCOVERING) c.disc_rounds = 0;
    c.st = n;
    static const uint32_t link[] = { ETA_LINK_DISCOVERING, ETA_LINK_READY, ETA_LINK_READY, ETA_LINK_READY,
                                     ETA_LINK_STREAMING, ETA_LINK_READY, ETA_LINK_FAULT };
    atomic_store_explicit(&W.shm->link_state, link[n], memory_order_release);
}

static int send_pinned(const uint8_t dst[6], const void *buf, size_t len)
{
    int i = atomic_load_explicit(&c.pinned, memory_order_acquire);
    return i < 0 ? -ENETDOWN : bpf_send(&c.ifs[i], dst, buf, len);
}

static void send_ctrl(const uint8_t dst[6])
{
    int r = send_pinned(dst, cbuf, (size_t)eta_ctrl_finish(cbuf));
    if (r < 0) fprintf(stderr, "etad: send failed: %s\n", strerror(-r));
}

static void path(char *out, size_t cap, const char *name) { snprintf(out, cap, "%s/%s", c.state_dir, name); }
static bool plain_name(const char *n);

/* Interfaces HELLO goes out on, and CAPS is accepted from, while nothing is pinned. */
static bool has_link(int i)
{
    bool link;
    uint32_t mtu;
    iface_refresh(c.ifs[i].name, &link, &mtu);
    return link;
}

/* A wired interface with a link: automatic tries these first. */
static bool wired_link(void)
{
    for (int i = 0; i < c.nifs; i++)
        if (c.ifs[i].fd >= 0 && !c.ifs[i].wifi && has_link(i)) return true;
    return false;
}

#define WIRED_ROUNDS 3   /* HELLO rounds wired interfaces get to answer before automatic also tries Wi-Fi */

static bool candidate(int i)
{
    if (c.ifs[i].fd < 0) return false;
    if (!c.mode_auto) return !strcmp(c.ifs[i].name, c.mode_name);
    if (!has_link(i)) return false;
    /* automatic: wired preferred; Wi-Fi (experimental in v1) once no wired path answered */
    return !c.ifs[i].wifi || c.disc_rounds >= WIRED_ROUNDS || !wired_link();
}

/* Automatic and on Wi-Fi: look for the receiver on a wired link, playing or not, so it
 * moves back to the cable (SPEC 11.2, returning; wired preferred). */
static bool upgrade_wanted(void)
{
    int pin = atomic_load(&c.pinned);
    return c.mode_auto && (c.st == READY || c.st == STREAMING) && pin >= 0 && c.ifs[pin].wifi && c.pr.paired && c.pr.has_id;
}

static void set_error(const char *fmt, const uint8_t mac[6])
{
    char m[18] = "";
    if (mac) snprintf(m, sizeof m, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    snprintf(c.last_error, sizeof c.last_error, fmt, m);
}

/* ---- clock state per DAC (design: Saved offset) ---- */

typedef struct { int64_t ppb; double integral; } clock_file;

static void clock_path(char *out, size_t cap)
{
    char n[80] = "clock-";
    size_t k = strlen(n);
    for (const char *s = c.dac_name[0] ? c.dac_name : c.rx_name; *s && k < sizeof n - 1; s++)
        n[k++] = (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') ? *s : '_';
    n[k] = 0;
    path(out, cap, n);
}

static void clock_load(void)
{
    char p[512];
    clock_file f;
    clock_path(p, sizeof p);
    /* ponytail: real DAC clocks sit within about ±100 ppm; a saved offset past ±200 ppm was measured
     * over a bad link, and starting from it drains or floods the receiver's buffer until it gives up. */
    if (eta_state_load(p, &f, sizeof f) == (ssize_t)sizeof f) {
        if (llabs(f.ppb) > 200000) {
            fprintf(stderr, "etad: ignored saved clock offset %+.1f ppm for this DAC: out of range\n", f.ppb / 1000.0);
        } else {
            c.saved_ppb = f.ppb;
            c.saved_integral = f.integral;
            fprintf(stderr, "etad: restored clock offset %+.1f ppm for this DAC\n", f.ppb / 1000.0);
        }
    }
    atomic_store_explicit(&W.shm->rate_offset_ppb, c.saved_ppb, memory_order_release);   /* restored before streaming */
}

static void clock_save(bool to_disk)
{
    eta_clock_save(&c.clk, &c.saved_ppb, &c.saved_integral);
    if (!to_disk) return;
    char p[512];
    clock_file f = { c.saved_ppb, c.saved_integral };
    clock_path(p, sizeof p);
    if (eta_state_save(p, &f, sizeof f)) fprintf(stderr, "etad: could not save %s\n", p);
}

/* ---- sends ---- */

static void save_pair(void)
{
    uint8_t b[PAIR_FILE_LEN];
    char p[512];
    path(p, sizeof p, "peer");
    if (eta_state_save(p, b, pair_encode(&c.pr, b))) fprintf(stderr, "etad: could not save pairing\n");
}

static bool same_id(const uint8_t *devid) { return devid && c.pr.paired && c.pr.has_id && !memcmp(devid, c.pr.id, ETA_DEVID_LEN); }

/* A DNS-SD announcement of the paired receiver on interface ifi (SPEC 2.6). */
static const disc_rec *announced_on(int ifi)
{
    const disc_rec *d = dnssd_table();
    for (int i = 0; i < DISC_MAX; i++)
        if (d[i].used && d[i].have_id && d[i].raw && same_id(d[i].id) && !strcmp(d[i].ifname, c.ifs[ifi].name)) return &d[i];
    return NULL;
}

/* The paired receiver's MAC on interface ifi, if known: the stored one where it was last
 * reached, one heard in a CAPS with its DEVICE_ID this run, or one read from an announced
 * EUI-64 link-local address. */
static bool peer_mac_on(int ifi, uint8_t mac[6])
{
    if (!c.pr.paired) return false;
    if (ifi == atomic_load(&c.pinned) || (c.pr.ifname[0] && !strcmp(c.pr.ifname, c.ifs[ifi].name))) {
        memcpy(mac, c.pr.mac, 6);
        return true;
    }
    if (c.mac_on_ok[ifi]) {
        memcpy(mac, c.mac_on[ifi], 6);
        return true;
    }
    const disc_rec *d = announced_on(ifi);
    return d && d->have_addr && eui64_mac(&d->addr, mac);
}

/* Paths to the paired receiver (SPEC 11.2) as interface indices; *cur: the pinned one's
 * position, or -1. A path is an interface: raw or UDP there follows from
 * how the receiver answers (is_udp). */
static int current_paths(int *out, int *cur)
{
    path_in in[ETAD_MAX_IF];
    int only = -1, pin = atomic_load(&c.pinned);
    for (int i = 0; i < c.nifs; i++) {
        in[i].usable = c.ifs[i].fd >= 0;
        in[i].wifi = c.ifs[i].wifi;
        uint32_t mtu;
        iface_refresh(c.ifs[i].name, &in[i].link, &mtu);
        in[i].known = c.mac_on_ok[i] || announced_on(i) || (c.pr.ifname[0] && !strcmp(c.pr.ifname, c.ifs[i].name));
        if (!c.mode_auto && !strcmp(c.ifs[i].name, c.mode_name)) only = i;
    }
    int n = c.pr.paired ? paths_order(in, c.nifs, pin, c.mode_auto ? -1 : only, out) : 0;
    if (!c.mode_auto && only < 0 && pin < 0) n = 0;
    *cur = -1;
    for (int i = 0; i < n; i++)
        if (out[i] == pin) *cur = i;
    return n;
}

/* SPEC 11.2: only in FAULT, only when the user turned it on and didn't pin an interface,
 * and only for a receiver with a DEVICE_ID (without one a CAPS from elsewhere can't be told apart). */
static bool failover_active(void)
{
    return c.failover && c.mode_auto && c.st == FAULT && c.pr.paired && c.pr.has_id;
}

/* In DISCOVERING every candidate interface hears HELLO at once, so the receiver may
 * answer on several. Give the interface it was last reached on the first round, so
 * a restart doesn't move it just because another interface answered a moment sooner. */
static bool move_ok(int ifi)
{
    if (atomic_load(&c.pinned) >= 0 || c.st != DISCOVERING) return true;
    for (int i = 0; i < c.nifs; i++)
        if (i != ifi && c.pr.ifname[0] && !strcmp(c.ifs[i].name, c.pr.ifname) && candidate(i)) return c.disc_rounds >= 2;
    return true;
}

static bool is_path(int ifi)
{
    int p[ETAD_MAX_IF], cur, n = current_paths(p, &cur);
    for (int i = 0; i < n; i++)
        if (p[i] == ifi) return true;
    return false;
}

/* The name the receiver lists this Mac by (HELLO's NAME): "ETA on <Computer Name>", the Mac's own name
 * from System Settings > General > Sharing rather than its network hostname, so a receiver's pairing
 * list reads well and tells this sender from others on the same Mac (eta-bae's is "BAE on ...").
 * Cut at a character boundary to the 63 bytes the receiver keeps. */
static void sender_name(char *out, size_t cap)
{
    char host[256] = "";
    CFStringRef cn = SCDynamicStoreCopyComputerName(NULL, NULL);
    if (!cn || !CFStringGetCString(cn, host, sizeof host, kCFStringEncodingUTF8)) gethostname(host, sizeof host - 1);
    if (cn) CFRelease(cn);
    size_t n = (size_t)snprintf(out, cap, "ETA on %s", host[0] ? host : "Mac");
    if (n >= cap) n = cap - 1;
    while (n > 0 && ((unsigned char)out[n] & 0xC0) == 0x80) n--;   /* not inside a UTF-8 character */
    out[n] = 0;
}

static void send_upgrade_hello(void);

/* HELLO in cbuf; returns its length */
static int hello_msg(void)
{
    char name[64];
    sender_name(name, sizeof name);
    uint8_t v = ETA_VERSION;
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_HELLO, c.epoch);
    ADD(ETA_TAG_VERSIONS, &v, 1);
    ADD(ETA_TAG_NAME, name, (uint8_t)strlen(name));
    ADD(ETA_TAG_DEVICE_ID, c.devid, ETA_DEVID_LEN);   /* revision 1.3: every HELLO (SPEC 11.1) */
    static uint8_t host[ETA_DEVID_LEN];
    static int have_host = -1;
    if (have_host < 0) have_host = eta_host_id(host) == 0;
    if (have_host) ADD(ETA_TAG_HOST_ID, host, ETA_DEVID_LEN);   /* revision 1.8: other senders on this Mac pair by themselves */
    return eta_ctrl_finish(cbuf);
}

static void send_hello(void)
{
    int len = hello_msg();
    int pin = atomic_load(&c.pinned);
    uint8_t m[6];
    if (c.pr.paired && pin >= 0) {   /* paired (FAULT, a receiver restart, `pair <id>`): unicast, so no other receiver pairs with us */
        bpf_send(&c.ifs[pin], c.pr.mac, cbuf, (size_t)len);
        if (failover_active()) {   /* SPEC 11.2: and the next other path, round-robin */
            int p[ETAD_MAX_IF], cur, n = current_paths(p, &cur);
            int k = failover_pick(n, cur, c.fo_round++);
            if (k >= 0) {
                int ifi = p[k];
                bool known = peer_mac_on(ifi, m);   /* no MAC known there (only announced): broadcast on that interface */
                bpf_send(&c.ifs[ifi], known ? m : etad_broadcast, cbuf, (size_t)len);
                fprintf(stderr, "etad: failover: trying %s\n", c.ifs[ifi].name);
            }
        }
        return;
    }
    c.disc_rounds++;
    for (int i = 0; i < c.nifs; i++) {   /* DISCOVERING: broadcast on every candidate interface (SPEC 2.2) */
        if (pin >= 0 ? i != pin : !candidate(i)) continue;
        if (peer_mac_on(i, m)) bpf_send(&c.ifs[i], m, cbuf, (size_t)len);   /* SPEC 2.6: known addresses of the paired receiver too */
        bpf_send(&c.ifs[i], etad_broadcast, cbuf, (size_t)len);
    }
}

/* HELLO on each wired interface with a link, unicast where the receiver's MAC there is known. */
static void send_upgrade_hello(void)
{
    char name[64];
    sender_name(name, sizeof name);
    uint8_t v = ETA_VERSION, m[6];
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_HELLO, c.epoch);
    ADD(ETA_TAG_VERSIONS, &v, 1);
    ADD(ETA_TAG_NAME, name, (uint8_t)strlen(name));
    ADD(ETA_TAG_DEVICE_ID, c.devid, ETA_DEVID_LEN);
    int len = eta_ctrl_finish(cbuf);
    for (int i = 0; i < c.nifs; i++)
        if (c.ifs[i].fd >= 0 && !c.ifs[i].wifi && has_link(i))
            bpf_send(&c.ifs[i], peer_mac_on(i, m) ? m : etad_broadcast, cbuf, (size_t)len);
}

static void probe_msg(uint32_t size)
{
    uint8_t v[2], pad[255] = { 0 };
    eta_put16(v, (uint16_t)size);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_PROBE, c.epoch);
    ADD(ETA_TAG_PROBE_SIZE, v, 2);
    uint32_t left = size - ETA_CTRL_HDR - 4;
    while (left) {   /* each PAD costs 2 + n bytes; never leave 1, which nothing can fill */
        uint32_t n = left - 2 > 255 ? 255 : left - 2;
        if (left - (n + 2) == 1) n--;
        ADD(ETA_TAG_PAD, pad, (uint8_t)n);
        left -= n + 2;
    }
}

static void send_probe(uint64_t now)
{
    probe_msg(c.probe_size);
    send_ctrl(c.pr.mac);
    c.timer = now + 200 * MS;
}

static void open_msg(uint16_t gen, uint32_t max_packet, uint32_t ppc_, bool yielded)
{
    uint8_t g[2], f = (uint8_t)c.sp.wire, r[4], mp[2], ppc = (uint8_t)ppc_, cy[2];
    eta_put16(g, gen); eta_put32(r, c.sp.rate); eta_put16(mp, (uint16_t)max_packet); eta_put16(cy, (uint16_t)c.sp.cycle_us);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_OPEN, c.epoch);
    ADD(ETA_TAG_GENERATION, g, 2);
    ADD(ETA_TAG_FORMAT, &f, 1);
    ADD(ETA_TAG_RATE, r, 4);
    ADD(ETA_TAG_MAX_PACKET, mp, 2);
    ADD(ETA_TAG_PACKETS_PER_CYCLE, &ppc, 1);
    ADD(ETA_TAG_CYCLE_US, cy, 2);
    if (!yielded) ADD(ETA_TAG_TAKEOVER, NULL, 0);   /* new audio wins the receiver (SPEC 1.7) */
}

static void send_open(uint64_t now)
{
    open_msg(c.sp.gen, c.max_packet, c.sp.ppc, c.yielded);
    send_ctrl(c.pr.mac);
    c.timer = now + 200 * MS;
}

static void close_msg(uint16_t gen)
{
    uint8_t g[2];
    eta_put16(g, gen);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_CLOSE, c.epoch);
    ADD(ETA_TAG_GENERATION, g, 2);
}

static void send_close(uint64_t now)
{
    close_msg(c.sp.gen);
    send_ctrl(c.pr.mac);
    c.timer = now + 200 * MS;
}

/* Revision 1.9 (SPEC 10.3): a follower holds the leader's lag. */
static void sync_msg(uint16_t gen, int32_t target_ns)
{
    uint8_t g[2], t[4];
    eta_put16(g, gen);
    eta_put32(t, (uint32_t)target_ns);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_SYNC, c.epoch);
    ADD(ETA_TAG_GENERATION, g, 2);
    ADD(ETA_TAG_TARGET_LAG, t, 4);
}

/* ---- group members 1.. (revision 1.9): their messages ---- */

static const char *mname(const member *m) { return m->rx_name[0] ? m->rx_name : m->sel[0] ? m->sel : "?"; }

static void mgo(member *m, enum st n)
{
    if (n != m->st) fprintf(stderr, "etad [%s]: %s -> %s\n", mname(m), stname[m->st], stname[n]);
    m->st = n;
}

static void send_m(const member *m)
{
    int len = eta_ctrl_finish(cbuf);
    if (m->ifi < 0 || m->ifi >= c.nifs) return;
    int r = bpf_send(&c.ifs[m->ifi], m->mac, cbuf, (size_t)len);
    if (r < 0) fprintf(stderr, "etad [%s]: send failed: %s\n", mname(m), strerror(-r));
}

static void send_mprobe(member *m, uint64_t now) { probe_msg(m->probe_size); send_m(m); m->timer = now + 200 * MS; }
static void send_mopen(member *m, uint64_t now) { open_msg(m->gen, m->max_packet, m->ppc, m->yielded); send_m(m); m->timer = now + 200 * MS; }
static void send_mclose(member *m, uint64_t now) { close_msg(m->gen); send_m(m); m->timer = now + 200 * MS; }
static void send_mhello(member *m) { hello_msg(); send_m(m); }

/* ---- stream ---- */

/* The plug-in's IO counts as running only while its per-cycle heartbeat moves:
 * a plug-in host killed mid-IO (e.g. by a coreaudiod restart) leaves io_running
 * set forever, and a stream opened on it would never get a timeline. */
static bool plugin_io_running(void)
{
    static _Atomic uint64_t last_hb, last_change;   /* called from the control and XPC queues */
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t now = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    uint64_t hb = atomic_load_explicit(&W.shm->plugin_heartbeat, memory_order_relaxed);
    if (hb != last_hb) { last_hb = hb; last_change = now; }
    return atomic_load_explicit(&W.shm->io_running, memory_order_acquire) && now - last_change < 200000000ull;
}

/* `sender priority|normal|standby`. Priority: always ready, every tick 2 ms and the sender thread every cycle.
 * Normal: with no stream opening, playing or closing, tick every 50 ms and the sender thread every 20 ms; new
 * sound waits that long. Standby: no stream at all. Saved: a restart keeps the mode. */
static void publish_caps(void);
const char *const sender_modes[3] = { "priority", "normal", "standby" };
static _Atomic int smode = SENDER_NORMAL;
static dispatch_source_t ticker;   /* tick() (packets have their own read sources) */
static uint64_t tick_ms;   /* 2, 50 with no stream in normal, 250 with none in standby */

static void set_tick(uint64_t ms)
{
    tick_ms = ms;
    if (ticker) dispatch_source_set_timer(ticker, DISPATCH_TIME_NOW, ms * NSEC_PER_MSEC, ms > 2 ? ms * NSEC_PER_MSEC / 5 : 500 * NSEC_PER_USEC);
}

int control_sender_mode(void) { return atomic_load(&smode); }

int control_set_sender_mode(const char *name, const char **err)
{
    int m = -1;
    for (int i = 0; i < 3; i++) if (!strcmp(name, sender_modes[i])) m = i;
    if (m < 0) { *err = "sender takes priority, normal or standby"; return -1; }
    int was = atomic_exchange(&smode, m);
    if (was != m) fprintf(stderr, "etad: sender %s\n", name);
    if ((was == SENDER_STANDBY) != (m == SENDER_STANDBY)) dispatch_async(q, ^{ if (c.caps.n || ng > 1) publish_caps(); });   /* "ETA (standby)" */
    atomic_store(&sender_pace, m);
    if (was == m) return 0;
    __block int r;
    dispatch_sync(q, ^{
        char p[512];
        path(p, sizeof p, "sender_mode");
        r = eta_state_save(p, name, strlen(name));
    });
    if (r) *err = "could not save the sender mode";
    return r;
}

static bool wants_stream(void)
{
    if (atomic_load(&smode) == SENDER_STANDBY) return false;
    /* eta play paused: close the stream, reopen on resume. Before its first format is published (the file
     * still loading into RAM) nothing opens: the device's old format would open a stream for nothing. */
    if (play_active()) return play_ready() && !play_paused();
    return plugin_io_running() && !atomic_load_explicit(&W.shm->source_override, memory_order_acquire);
}

#define SILENCE_RELEASE_NS (5000 * MS)   /* SPEC 11: only digital silence this long: give the receiver back */
#define QUIET_ANEW_NS      (2000 * MS)   /* sound after this much silence is new audio (TAKEOVER again) */
#define TAKEOVER_SOUND_NS  (1500 * MS)   /* take a playing receiver only for this much sound: not a notification ping */

static void heard(uint64_t now)
{
    if (!c.last_sound || now - c.last_sound > 300 * MS) c.sound_since = now;
    c.last_sound = now;
}

/* Note any sound written to the ring since the last look (every tick, 2 ms). The writer
 * publishes write_pos after the frames; we look at most half a ring back, which it can't
 * be overwriting yet. eta play counts as sound: it's someone pressing play. */
static void listen_ring(uint64_t now)
{
    if (play_active()) { heard(now); return; }
    eta_shm *m = W.shm;
    uint64_t wp = atomic_load_explicit(&m->write_pos, memory_order_acquire);
    uint32_t rf = m->ring_frames, bpf = m->bytes_per_frame;
    if (!rf || !bpf || (uint64_t)rf * bpf > ETA_SHM_RING_BYTES) return;
    uint64_t from = c.sound_pos;
    if (from > wp || wp - from > rf / 2) from = wp - (wp < rf / 2 ? wp : rf / 2);
    for (uint64_t f = from; f < wp; f++) {
        const uint8_t *p = m->ring + (size_t)(f % rf) * bpf;
        for (uint32_t i = 0; i < bpf; i++) if (p[i]) { heard(now); c.sound_pos = wp; return; }
    }
    c.sound_pos = wp;
}

/* The plug-in's (or eta play's) current format, read consistently. */
static uint32_t shm_format(uint32_t *phys, uint32_t *rate, uint32_t *bpf)
{
    uint32_t e1, e2;
    do {
        e1 = atomic_load_explicit(&W.shm->format_epoch, memory_order_acquire);
        *phys = W.shm->phys;
        *rate = W.shm->rate;
        *bpf = W.shm->bytes_per_frame;
        e2 = atomic_load_explicit(&W.shm->format_epoch, memory_order_acquire);
    } while (e1 != e2);
    return e1;
}

/* ---- the group (revision 1.9, SPEC 11.4) ---- */

static enum st mstate(int i) { return i == 0 ? c.st : g[i].st; }
/* Member i plays in the stream (or, before the group starts, has answered OPEN) */
static bool in_stream(int i) { return i == 0 ? c.st == STREAMING && !c.sp.out0 : g[i].st == STREAMING; }

/* The clock follows the first member in the user's order that streams (SPEC 11.4). */
static int pick_leader(void)
{
    for (int i = 0; i < ng; i++) if (in_stream(i)) return i;
    return -1;
}

/* SPEC 10.2, 11.4: the leader holds the largest buffer level any member asked for. */
static uint32_t group_buffer_us(void)
{
    if (ng == 1) return c.buffer_us ? c.buffer_us : ETA_TARGET_MS * 1000;
    uint32_t us = c.pr.paired && c.buffer_us ? c.buffer_us : 0;
    for (int i = 1; i < ng; i++)
        if (g[i].paired && g[i].buffer_us > us) us = g[i].buffer_us;
    return us ? us : ETA_TARGET_MS * 1000;
}

/* The smallest level the receiver, or every member, can do (revision 1.12). */
static uint32_t group_min_us(void)
{
    uint32_t us = c.pr.paired ? c.buffer_min_us : 0;
    for (int i = 1; i < ng; i++) if (g[i].paired && g[i].buffer_min_us > us) us = g[i].buffer_min_us;
    return us ? us : ETA_BUFFER_MIN_MS * 1000;
}

/* The formats every member with a DAC lists: a group plays one stream format. Alone: the receiver's. */
static const eta_caps *group_caps(void)
{
    static eta_caps gc;
    if (ng == 1) return &c.caps;
    bool first = true;
    gc.n = 0;
    for (int i = 0; i < ng; i++) {
        const eta_caps *k = i == 0 ? &c.caps : &g[i].caps;
        if (!(i == 0 ? c.pr.paired : g[i].paired) || !k->n) continue;
        if (first) { gc = *k; first = false; continue; }
        uint32_t n = 0;
        for (uint32_t a = 0; a < gc.n; a++)
            for (uint32_t b = 0; b < k->n; b++)
                if (gc.e[a].format == k->e[b].format && gc.e[a].rate == k->e[b].rate) { gc.e[n++] = gc.e[a]; break; }
        gc.n = n;
    }
    return &gc;
}

static bool lists(const eta_caps *k, eta_format f, uint32_t rate)
{
    for (uint32_t i = 0; i < k->n; i++) if (k->e[i].format == f && k->e[i].rate == rate) return true;
    return false;
}

/* The stream to the sender thread, with every member's part */
static void group_publish(void)
{
    c.sp.n_more = (uint8_t)(ng - 1);
    for (int i = 1; i < ng; i++) {
        const member *m = &g[i];
        c.sp.more[i - 1] = (member_params){ m->st == STREAMING, (int8_t)m->ifi, m->gen, { 0 }, m->ppc, m->cap_frames };
        memcpy(c.sp.more[i - 1].peer, m->mac, 6);
    }
    stream_publish(&c.sp);
}

static void stop_stream(uint64_t now, bool close)
{
    if (c.sp.live) {
        c.sp.live = false;
        stream_publish(&c.sp);
        /* a group's clock is saved for the first receiver's DAC only while that DAC led it */
        /* not over Wi-Fi: late packets there make the buffer look emptier than it is, skewing the offset */
        int pin = atomic_load(&c.pinned);
        bool wired = pin >= 0 && !c.ifs[pin].wifi;
        bool settled = wired && c.clk.running && now - c.stream_start > 60000 * MS && (ng == 1 || grp.leader == 0);
        clock_save(settled);
    }
    grp.first_ok = 0;
    grp.leader = -1;
    if (ng > 1) {   /* a group: every member leaves the stream; close: each one streaming or opening gets CLOSE */
        c.sp.out0 = true;
        for (int i = 1; i < ng; i++) {
            member *m = &g[i];
            if (m->st != STREAMING && !(close && m->st == OPENING)) continue;
            if (!close) { mgo(m, READY); continue; }
            m->tries = 1;
            mgo(m, CLOSING);
            send_mclose(m, now);
        }
        if (c.st != STREAMING && c.st != OPENING) return;
    }
    if (close) {
        c.tries = 1;
        go(CLOSING);
        send_close(now);
    }
}

/* A member left the stream: the others play on (SPEC 11.4), the clock follows the next leader. */
static void group_left(uint64_t now)
{
    if (!c.sp.live) return;
    int l = pick_leader();
    if (l < 0) { stop_stream(now, false); return; }   /* nobody left to play to */
    if (l != grp.leader) {
        fprintf(stderr, "etad: %s now leads the group's clock\n", l == 0 ? (c.rx_name[0] ? c.rx_name : "the first receiver") : mname(&g[l]));
        grp.leader = l;
        eta_clock_set_target_us(&c.clk, group_buffer_us());
    }
    group_publish();
}

/* The first receiver leaves the stream (an error, a lost link, a restart). Alone, the stream ends. */
static void leave(uint64_t now)
{
    if (ng == 1) { stop_stream(now, false); return; }
    c.sp.out0 = true;
    group_left(now);
}

static void mleave(member *m, uint64_t now, enum st next)
{
    bool was = m->st == STREAMING;
    mgo(m, next);
    if (was) group_left(now);
}

static void start_probe(uint64_t now)
{
    int pin = atomic_load(&c.pinned);
    uint32_t sz = c.ifs[pin].mtu - (is_udp(c.pr.mac) ? 48 : 0);   /* IPv6 and UDP headers (SPEC 2.5) */
    if (c.caps_max_packet < sz) sz = c.caps_max_packet;
    if (sz > ETA_MAX_PACKET) sz = ETA_MAX_PACKET;
    if (sz < ETA_MIN_PACKET) sz = ETA_MIN_PACKET;   /* the peer's MAX_PACKET is input: 24 would divide by zero */
    c.probe_size = sz;
    c.tries = 1;
    go(PROBING);
    send_probe(now);
}

/* Revision 1.9: a group's stream format holds while any other member streams or opens. */
static bool group_formed(int self)
{
    if (ng == 1) return false;
    if (c.sp.live) return true;
    for (int i = 0; i < ng; i++)
        if (i != self && (mstate(i) == OPENING || mstate(i) == STREAMING)) return true;
    return false;
}

/* The stream format for the device's current format (the group's formats), into c.sp. False if the wire can't carry it. */
static bool choose_format(void)
{
    uint32_t phys, rate, bpf;
    uint32_t e = shm_format(&phys, &rate, &bpf);
    /* Shared memory is input: the frame size must be the format's (sender.c copies by it). */
    uint32_t want = phys == ETA_SHM_PHYS_S16 ? 4 : phys == ETA_SHM_PHYS_S24_3 ? 6 : phys <= ETA_SHM_PHYS_DSD32 ? 8 : 0;
    if (!want || bpf != want) rate = 0;
    eta_format w = rate ? eta_choose_wire(phys_of(phys), rate, group_caps()) : 0;
    if (!w || (w == c.refused_fmt && rate == c.refused_rate)) {
        if (!c.noted_unsupported)
            fprintf(stderr, "etad: the receiver%s can't carry device format %u at %u Hz without loss; not streaming\n", ng > 1 ? "s" : "", phys, rate);
        c.noted_unsupported = true;
        return false;
    }
    c.noted_unsupported = false;
    c.sp.rate = rate;
    c.sp.phys = phys;
    c.sp.wire = w;
    c.sp.bpf_phys = (uint16_t)bpf;
    c.sp.bpf_wire = eta_bytes_per_frame(w);
    c.sp.cycle_us = c.cycle_fallback || !eta_cycle_ok(c.cycle_us) ? ETA_CYCLE_US : c.cycle_us;
    c.stream_fmt_epoch = e;
    return true;
}

/* OPEN at the current device format (a group: at the group's). Returns false if the wire can't carry it. */
static bool start_open(uint64_t now)
{
    if (group_formed(0)) {
        if (!lists(&c.caps, c.sp.wire, c.sp.rate)) {   /* it sits this stream out */
            snprintf(c.last_error, sizeof c.last_error, "the receiver doesn't list the group's format (0x%02x at %u Hz)", c.sp.wire, c.sp.rate);
            return false;
        }
    } else if (!choose_format()) {
        return false;
    }
    uint32_t payload = c.max_packet - ETA_AUDIO_HDR;
    uint16_t gen = c.next_gen++;
    uint32_t ppc = eta_packets_per_cycle(c.sp.rate, c.sp.bpf_wire, (uint16_t)payload, c.sp.cycle_us);
    if (ppc < 1 || ppc > 255) { fprintf(stderr, "etad: rate too high for max_packet %u\n", c.max_packet); return false; }
    c.sp.gen = gen;
    memcpy(c.sp.peer, c.pr.mac, 6);
    c.sp.ppc = ppc;
    c.sp.cap_frames = payload / c.sp.bpf_wire;
    if (ng > 1) c.sp.out0 = true;   /* in the group's stream from its OPEN_OK */
    c.tries = 1;
    go(OPENING);
    send_open(now);
    return true;
}

static void begin_streaming(uint64_t now)
{
    c.join_at = now;
    if (ng > 1) {   /* revision 1.9: the group starts once every member answered (tick), or this one joins it now */
        c.yielded = false;
        c.rx_underruns_seen = 0;
        c.last_error[0] = 0;
        g[0].have_lag = false;
        fprintf(stderr, "etad: streaming generation %u: wire 0x%02x at %u Hz, %u packets/cycle, max_packet %u%s\n",
                c.sp.gen, c.sp.wire, c.sp.rate, c.sp.ppc, c.max_packet, c.sp.live ? ", joining the group" : "");
        go(STREAMING);
        c.sp.out0 = false;
        if (c.sp.live) group_publish();
        else if (!grp.first_ok) grp.first_ok = now;
        return;
    }
    eta_clock_init(&c.clk, c.sp.rate, c.saved_ppb, c.saved_integral);
    eta_clock_set_target_us(&c.clk, c.buffer_us ? c.buffer_us : ETA_TARGET_MS * 1000);   /* SPEC 10.2: the receiver's level */
    c.yielded = false;   /* we hold the receiver again */
    c.sp.live = true;
    c.sp.hold = false;
    c.sp.epoch++;
    stream_publish(&c.sp);
    c.stream_start = now;
    c.rx_underruns_seen = 0;
    c.snd_underruns_seen = atomic_load(&W.underruns);
    fprintf(stderr, "etad: streaming generation %u: wire 0x%02x at %u Hz, %u packets/cycle, max_packet %u\n",
            c.sp.gen, c.sp.wire, c.sp.rate, c.sp.ppc, c.max_packet);
    c.last_error[0] = 0;   /* e.g. a BUSY wait is over */
    go(STREAMING);
}

/* ---- control packets in ---- */

static bool new_epoch(uint16_t epoch)
{
    bool changed = c.have_peer_epoch && epoch != c.peer_epoch;
    c.have_peer_epoch = true;
    c.peer_epoch = epoch;
    if (changed) {
        fprintf(stderr, "etad: receiver restarted (new epoch)\n");
        c.max_packet = 0;
    }
    return changed;
}

static void save_caps_cache(void)
{
    uint8_t b[64 + 64 + 4 + ETA_CAPS_MAX * 5] = { 0 };
    memcpy(b, c.dac_name, 64);
    memcpy(b + 64, c.rx_name, 64);
    eta_put32(b + 128, c.caps.n);
    for (uint32_t i = 0; i < c.caps.n; i++) {
        b[132 + i * 5] = c.caps.e[i].format;
        eta_put32(b + 132 + i * 5 + 1, c.caps.e[i].rate);
    }
    char p[512];
    path(p, sizeof p, "caps");
    eta_state_save(p, b, 132 + c.caps.n * 5);
}

static void publish_caps(void)
{
    eta_shm_format f[ETA_SHM_FORMATS];
    uint32_t n = caps_advertise(group_caps(), f, ETA_SHM_FORMATS);   /* a group: what every member takes */
    /* The output's name in Sound settings: just "ETA". The DAC and receiver are in eta status and eta-tui;
     * putting them in the name made it change with the DAC and crowd the menu. Standby says so there. */
    const char *name = atomic_load(&smode) == SENDER_STANDBY ? "ETA (standby)" : "ETA";
    caps_publish(W.shm, f, n, name);
    fprintf(stderr, "etad: device \"%s\": %u formats\n", name, n);
}

static void load_caps_cache(void)
{
    uint8_t b[64 + 64 + 4 + ETA_CAPS_MAX * 5];
    char p[512];
    path(p, sizeof p, "caps");
    ssize_t n = eta_state_load(p, b, sizeof b);
    if (n < 132) return;
    memcpy(c.dac_name, b, 63);
    memcpy(c.rx_name, b + 64, 63);
    uint32_t k = eta_get32(b + 128);
    if (k > ETA_CAPS_MAX || 132 + k * 5 > (uint32_t)n) return;
    c.caps.n = k;
    for (uint32_t i = 0; i < k; i++) c.caps.e[i] = (eta_cap_entry){ b[132 + i * 5], eta_get32(b + 132 + i * 5 + 1) };
    publish_caps();   /* the device appears at boot, before the receiver answers */
    clock_load();
}

static const uint8_t *caps_devid(const eta_tlv_index *t)
{
    return t->v[ETA_TAG_DEVICE_ID] && t->n[ETA_TAG_DEVICE_ID] == ETA_DEVID_LEN ? t->v[ETA_TAG_DEVICE_ID] : NULL;
}

/* Revision 1.9: does a receiver answer a group selector: its NAME, or its DEVICE_ID hex (8 digits at least)? "" = any. */
static bool sel_is(const char *sel, const char *name, const uint8_t *id)
{
    if (!sel[0]) return true;
    if (name && !strcmp(sel, name)) return true;
    size_t k = strlen(sel);
    if (!id || k < 8 || k > 2 * ETA_DEVID_LEN) return false;
    char hex[2 * ETA_DEVID_LEN + 1];
    eta_devid_hex(id, hex);
    for (size_t i = 0; i < k; i++) if (tolower((unsigned char)sel[i]) != hex[i]) return false;
    return true;
}

static bool zero6(const uint8_t m[6]) { static const uint8_t z[6]; return !memcmp(m, z, 6); }

static bool caps_sel(const char *sel, const eta_tlv_index *t)
{
    char nm[64] = { 0 };
    if (t->v[ETA_TAG_NAME]) memcpy(nm, t->v[ETA_TAG_NAME], t->n[ETA_TAG_NAME] < 63 ? t->n[ETA_TAG_NAME] : 63);
    return sel_is(sel, nm, caps_devid(t));
}

/* SPEC 11.1: the paired receiver answered from another MAC or interface. It is the same
 * receiver: send there from now on. The old stream is gone (the receiver ends it when it
 * hears us on the new path); READY opens a new one with a new generation. */
static void move_peer(int ifi, const uint8_t src[6], uint64_t now)
{
    int pin = atomic_load(&c.pinned);
    char was[18], id[2 * ETA_DEVID_LEN + 1];
    snprintf(was, sizeof was, "%02x:%02x:%02x:%02x:%02x:%02x", c.pr.mac[0], c.pr.mac[1], c.pr.mac[2], c.pr.mac[3], c.pr.mac[4], c.pr.mac[5]);
    eta_devid_hex(c.pr.id, id);
    if (c.st == STREAMING) leave(now);
    if (pin >= 0) bpf_set_peer(&c.ifs[pin], NULL);
    memcpy(c.pr.mac, src, 6);
    strlcpy(c.pr.ifname, c.ifs[ifi].name, sizeof c.pr.ifname);
    c.pr.binding = is_udp(src) ? BIND_UDP : BIND_RAW;
    save_pair();
    atomic_store_explicit(&c.pinned, ifi, memory_order_release);
    bpf_set_peer(&c.ifs[ifi], ng > 1 ? NULL : src);
    c.max_packet = 0;   /* a new link (or a new adapter at the receiver): PROBE again */
    c.status_armed = false;
    c.rx.have = false;
    fprintf(stderr, "etad: receiver %s moved: %s on %s -> %02x:%02x:%02x:%02x:%02x:%02x on %s\n", id, was,
            pin >= 0 ? c.ifs[pin].name : "?", src[0], src[1], src[2], src[3], src[4], src[5], c.ifs[ifi].name);
}

static void on_caps(const uint8_t *b, size_t len, const eta_tlv_index *t, int ifi, const uint8_t src[6], uint64_t now)
{
    uint8_t vers[256], fm[ETA_CAPS_MAX * 5];
    int nv = eta_tlv_join(b, len, ETA_TAG_VERSIONS, vers, sizeof vers);
    int nf = eta_tlv_join(b, len, ETA_TAG_FORMATS, fm, sizeof fm);
    if (nv <= 0 || !memchr(vers, ETA_VERSION, (size_t)nv) || nf < 0) return;
    const uint8_t *devid = caps_devid(t);
    bool moved = false;
    if (!c.pr.paired && !caps_sel(g[0].sel, t)) return;   /* revision 1.9: `group` names the first receiver */
    if (!c.pr.paired) {   /* SPEC 11: pair on the first CAPS; store its DEVICE_ID (11.1) */
        memset(&c.pr, 0, sizeof c.pr);
        c.pr.paired = true;
        memcpy(c.pr.mac, src, 6);
        c.pr.binding = is_udp(src) ? BIND_UDP : BIND_RAW;
        if (devid) { c.pr.has_id = true; memcpy(c.pr.id, devid, ETA_DEVID_LEN); }
        strlcpy(c.pr.ifname, c.ifs[ifi].name, sizeof c.pr.ifname);
        save_pair();
    } else {
        int m = pair_match(&c.pr, src, c.ifs[ifi].name, devid);
        if (m == PM_STRANGER) return;   /* on_packet filtered these; never pair over a stranger */
        if (m == PM_MOVE) {
            if (!move_ok(ifi)) return;
            move_peer(ifi, src, now);
            moved = true;
        } else if ((devid && !c.pr.has_id) || strcmp(c.pr.ifname, c.ifs[ifi].name)) {
            /* a receiver that now sends DEVICE_ID, or a revision 1.2 pair file: learn and keep it */
            if (devid && !c.pr.has_id) { c.pr.has_id = true; memcpy(c.pr.id, devid, ETA_DEVID_LEN); }
            strlcpy(c.pr.ifname, c.ifs[ifi].name, sizeof c.pr.ifname);
            save_pair();
        }
    }
    if (atomic_load(&c.pinned) < 0) {   /* SPEC 2.2: from now on, only this interface (the others stay open for switching) */
        atomic_store_explicit(&c.pinned, ifi, memory_order_release);
        bpf_set_peer(&c.ifs[ifi], ng > 1 ? NULL : c.pr.mac);
        fprintf(stderr, "etad: paired with %02x:%02x:%02x:%02x:%02x:%02x on %s\n", src[0], src[1], src[2], src[3], src[4], src[5],
                c.ifs[ifi].name);
    }
    bool restarted = new_epoch(eta_get16(b + 4));
    c.last_error[0] = 0;
    c.caps_max_packet = eta_get16(t->v[ETA_TAG_MAX_PACKET]);
    /* SPEC 1.5: the receiver's devices, for `rx output` and eta-tui's o */
    uint8_t ob[1024];
    int ol = eta_tlv_join(b, len, ETA_TAG_OUTPUTS, ob, sizeof ob);
    c.n_rx_out = 0;
    for (int i = 0; ol > 0 && i + 3 <= ol && c.n_rx_out < 8;) {
        int il = ob[i + 1];
        if (i + 2 + il + 1 > ol) break;
        int nl = ob[i + 2 + il];
        if (i + 3 + il + nl > ol || il > 64 || nl > 40) break;
        c.rx_out[c.n_rx_out].cur = ob[i] & 1;
        c.rx_out[c.n_rx_out].leader = ob[i] & 2;   /* revision 1.10: the DAC the others are held to */
        memcpy(c.rx_out[c.n_rx_out].id, ob + i + 2, (size_t)il);
        c.rx_out[c.n_rx_out].id[il] = 0;
        memcpy(c.rx_out[c.n_rx_out].name, ob + i + 3 + il, (size_t)nl);
        c.rx_out[c.n_rx_out].name[nl] = 0;
        c.n_rx_out++;
        i += 3 + il + nl;
    }
    /* Revision 1.8: senders waiting to pair, for ETA Player's Allow (`rx pair <id>`) */
    int wl = eta_tlv_join(b, len, ETA_TAG_WAITING, ob, sizeof ob);
    c.n_rx_wait = 0;
    for (int i = 0; wl > 0 && i + ETA_DEVID_LEN + 1 <= wl && c.n_rx_wait < 4;) {
        int nl = ob[i + ETA_DEVID_LEN];
        if (nl > 40 || i + ETA_DEVID_LEN + 1 + nl > wl) break;
        eta_devid_hex(ob + i, c.rx_wait[c.n_rx_wait].id);
        memcpy(c.rx_wait[c.n_rx_wait].name, ob + i + ETA_DEVID_LEN + 1, (size_t)nl);
        c.rx_wait[c.n_rx_wait].name[nl] = 0;
        c.n_rx_wait++;
        i += ETA_DEVID_LEN + 1 + nl;
    }
    /* SPEC 1.4: the level to aim for; the Core Audio device reports it as latency */
    uint32_t bm = eta_buffer_caps(t->v[ETA_TAG_BUFFER_MS], t->n[ETA_TAG_BUFFER_MS], t->v[ETA_TAG_BUFFER_US], t->n[ETA_TAG_BUFFER_US], &c.buffer_min_us);
    if (bm != c.buffer_us) {
        c.buffer_us = bm;
        uint32_t gb = ng > 1 ? group_buffer_us() : bm;   /* a group: the largest level any member asked for (SPEC 11.4) */
        eta_clock_set_target_us(&c.clk, gb);
        if (W.shm) atomic_store_explicit(&W.shm->buffer_ms, (gb + 999) / 1000, memory_order_release);
        fprintf(stderr, "etad: receiver buffer %g ms\n", bm / 1000.0);
    }
    eta_caps nc = { 0 };
    for (int i = 0; i + 5 <= nf && nc.n < ETA_CAPS_MAX; i += 5) nc.e[nc.n++] = (eta_cap_entry){ fm[i], eta_get32(fm + i + 1) };
    char dac[64] = { 0 }, rx[64] = { 0 };
    if (t->v[ETA_TAG_DAC_NAME]) memcpy(dac, t->v[ETA_TAG_DAC_NAME], t->n[ETA_TAG_DAC_NAME] < 63 ? t->n[ETA_TAG_DAC_NAME] : 63);
    memcpy(rx, t->v[ETA_TAG_NAME], t->n[ETA_TAG_NAME] < 63 ? t->n[ETA_TAG_NAME] : 63);
    bool changed = memcmp(&nc, &c.caps, sizeof nc) || strcmp(dac, c.dac_name) || strcmp(rx, c.rx_name);
    bool new_dac = strcmp(dac, c.dac_name) != 0;
    c.caps = nc;
    strcpy(c.dac_name, dac);
    strcpy(c.rx_name, rx);
    c.refused_fmt = 0;
    if (changed) {
        publish_caps();
        save_caps_cache();
        if (new_dac) clock_load();
    }
    if (!c.caps.n) fprintf(stderr, "etad: receiver has no DAC\n");
    c.last_status = now;   /* CAPS re-arms T_STATUS like STATUS */
    bool lost = c.st == STREAMING && (!c.caps.n || (ng > 1 ? !lists(&c.caps, c.sp.wire, c.sp.rate)
                                                           : !eta_choose_wire(phys_of(c.sp.phys), c.sp.rate, &c.caps)));
    if (restarted) send_hello();   /* a restarted receiver relearns our name and HOST_ID (revision 1.8) only from HELLO */
    if (restarted || lost || moved) {
        if (c.st == STREAMING) leave(now);
        go(READY);
    } else if (c.st == DISCOVERING || c.st == FAULT) {
        go(READY);
    }
}

/* The position sent, evened out over the cycle for the clock (eta_clock_sent). */
static uint64_t sent_smooth(uint64_t now)
{
    uint64_t pos = atomic_load_explicit(&W.sent_wire_pos, memory_order_acquire);
    return eta_clock_sent(&c.clk, pos, atomic_load_explicit(&W.sent_ns, memory_order_relaxed), now, c.sp.cycle_us);
}

static void on_status(const eta_tlv_index *t, uint16_t epoch, uint64_t now)
{
#define HAS(tag, len) (t->v[tag] && t->n[tag] == (len))
    if (!HAS(ETA_TAG_STATE, 1) || !HAS(ETA_TAG_OUTPUT_RUNNING, 1)) { c.dropped++; return; }
    uint8_t state = t->v[ETA_TAG_STATE][0];
    bool streaming = state == ETA_ST_STREAMING;
    if (streaming && !(HAS(ETA_TAG_GENERATION, 2) && HAS(ETA_TAG_PLAYED_POS, 8) && HAS(ETA_TAG_COUNTERS, 24) &&
                       HAS(ETA_TAG_OUTPUT_DELAY, 4) && HAS(ETA_TAG_RING_LEVEL, 4))) { c.dropped++; return; }
    c.rx.have = true;
    c.rx.state = state;
    c.rx.running = t->v[ETA_TAG_OUTPUT_RUNNING][0];
    if (streaming) {
        c.rx.played = eta_get64(t->v[ETA_TAG_PLAYED_POS]);
        c.rx.delay = eta_get32(t->v[ETA_TAG_OUTPUT_DELAY]);
        c.rx.ring = eta_get32(t->v[ETA_TAG_RING_LEVEL]);
        for (int i = 0; i < 6; i++) c.rx.counters[i] = eta_get32(t->v[ETA_TAG_COUNTERS] + 4 * i);
        if (HAS(ETA_TAG_ARRIVAL_SUMMARY, 8)) for (int i = 0; i < 4; i++) c.rx.arr[i] = eta_get16(t->v[ETA_TAG_ARRIVAL_SUMMARY] + 2 * i);
        if (HAS(ETA_TAG_WRITE_SUMMARY, 8)) for (int i = 0; i < 4; i++) c.rx.wr[i] = eta_get16(t->v[ETA_TAG_WRITE_SUMMARY] + 2 * i);
    }
    c.status_armed = true;
    c.last_status = now;
    if (new_epoch(epoch) && c.st != DISCOVERING) {
        /* The receiver restarted: its DAC (name, formats) may have changed too, and
         * STATUS doesn't say. Re-learn it from CAPS before opening again. */
        if (c.st == STREAMING) leave(now);
        go(DISCOVERING);
        send_hello();
        return;
    }
    if (c.st == FAULT) { go(READY); return; }
    /* closed once it isn't playing our stream: another sender may have taken it at once (SPEC 12.1) */
    if (c.st == CLOSING && (!streaming || eta_get16(t->v[ETA_TAG_GENERATION]) != c.sp.gen)) { go(READY); return; }
    if (c.st == STREAMING && state == ETA_ST_IDLE && (ng == 1 || c.sp.live) && now - c.join_at > 300 * MS) {
        /* the receiver ended our stream (T_IDLE, a move, a restart we missed): open a new one (SPEC 12.1) */
        fprintf(stderr, "etad: receiver is IDLE but we are streaming; opening a new stream\n");
        leave(now);
        go(READY);
        return;
    }
    if (c.st != STREAMING || !streaming || eta_get16(t->v[ETA_TAG_GENERATION]) != c.sp.gen) return;
    if (atomic_load_explicit(&W.started_epoch, memory_order_acquire) != c.sp.epoch) return;   /* sender hasn't begun */
    g[0].have_lag = HAS(ETA_TAG_SYNC_LAG, 8);   /* revision 1.9 (SPEC 10.3) */
    if (g[0].have_lag) {
        g[0].lag_ns = (int32_t)eta_get32(t->v[ETA_TAG_SYNC_LAG]);
        g[0].slips = eta_get32(t->v[ETA_TAG_SYNC_LAG] + 4);
        g[0].lag_at = now;
    }
    uint64_t base = 0;   /* a group: the clock follows the leader's DAC only, at its own positions (SPEC 11.4) */
    if (ng > 1) {
        if (!c.sp.live || grp.leader != 0 || atomic_load_explicit(&W.joined[0], memory_order_acquire) != c.sp.gen + 1u) return;
        base = atomic_load_explicit(&W.base[0], memory_order_relaxed);
    }
    if (c.rx.counters[3] != c.rx_underruns_seen) {   /* receiver underrun: pause integration */
        c.rx_underruns_seen = c.rx.counters[3];
        eta_clock_underrun(&c.clk);
    }
    int64_t ppb = eta_clock_on_status(&c.clk, sent_smooth(now) - base, c.rx.played,
                                      c.rx.running, now);
    atomic_store_explicit(&W.shm->rate_offset_ppb, ppb, memory_order_release);
#undef HAS
}

static void on_error(const eta_tlv_index *t, const uint8_t src[6], uint64_t now)
{
    if (!t->v[ETA_TAG_ERROR_CODE] || t->n[ETA_TAG_ERROR_CODE] != 2) { c.dropped++; return; }
    uint16_t code = eta_get16(t->v[ETA_TAG_ERROR_CODE]);
    fprintf(stderr, "etad: receiver %02x:%02x:%02x:%02x:%02x:%02x ERROR 0x%04x %.*s\n", src[0], src[1], src[2], src[3], src[4], src[5],
            code, t->v[ETA_TAG_ERROR_TEXT] ? t->n[ETA_TAG_ERROR_TEXT] : 0, (const char *)t->v[ETA_TAG_ERROR_TEXT]);
    switch (code) {
    case ETA_ERR_UNSUPPORTED_VERSION:   /* keep discovering: another receiver may answer; the log says why */
        set_error("receiver %s has no protocol version in common with this Mac", src);
        break;
    case ETA_ERR_NOT_PAIRED:
        set_error("receiver %s does not know this Mac yet: pair it from the receiver (eta-tui there, key p)", src);
        break;
    case ETA_ERR_UNSUPPORTED_FORMAT:   /* SPEC 9.1: don't retry the same pair until a new CAPS */
        c.refused_fmt = c.sp.wire;
        c.refused_rate = c.sp.rate;
        if (c.st == STREAMING) leave(now);
        go(READY);
        break;
    case ETA_ERR_BAD_SETTING:   /* SPEC 7.4: our SET was refused; nothing changed */
        set_error("receiver %s refused the setting", src);
        break;
    case ETA_ERR_BUSY:   /* another paired sender is playing: wait, then try again */
        if (c.st != OPENING) break;   /* only ever a reply to OPEN */
        set_error("receiver %s is playing from another sender; waiting", src);
        c.busy_until = now + 1000 * MS;
        if (c.st == STREAMING) leave(now);
        go(READY);
        break;
    case ETA_ERR_TAKEN_OVER:   /* SPEC 1.7: another sender's new audio has the receiver */
        if (c.st != STREAMING && c.st != OPENING) break;
        set_error("another sender took over receiver %s; this Mac resumes when it stops", src);
        if (c.st == STREAMING) leave(now);
        c.yielded = true;
        c.busy_until = now + 1000 * MS;
        go(READY);
        break;
    case ETA_ERR_NO_DAC:
        c.caps.n = 0;
        if (c.st == STREAMING) leave(now);
        go(READY);
        break;
    case ETA_ERR_BAD_PACKET_SIZE:
        if (c.sp.cycle_us != ETA_CYCLE_US && !c.cycle_fallback) {   /* SPEC 9.1: a receiver before 1.6 takes only 500 us */
            c.cycle_fallback = true;
            fprintf(stderr, "etad: the receiver refused a %u us cycle (older than revision 1.6?): using 500\n", c.sp.cycle_us);
        }
        c.max_packet = 0;
        if (c.st == STREAMING) leave(now);
        go(READY);
        break;
    default:
        if (c.st == STREAMING) leave(now);
        go(FAULT);
    }
}

/* Receivers for `peers`: CAPS (paired or available), ERROR NOT_PAIRED (refused), STATUS from the peer.
 * Also remembers the paired receiver's MAC on each interface it answers on (paths, SPEC 11.2). */
static void note_seen(int ifi, const uint8_t *b, int len, const uint8_t src[6], uint64_t now)
{
    eta_ctrl_hdr h;
    eta_tlv_index t;
    if (b[3] != ETA_T_CAPS && b[3] != ETA_T_ERROR && b[3] != ETA_T_STATUS) return;
    if (eta_ctrl_hdr_read(b, (size_t)len, &h) || eta_tlv_index_build(b, (size_t)len, &t) < 0) return;
    bool peer = c.pr.paired && !memcmp(src, c.pr.mac, 6);
    if (h.type == ETA_T_CAPS) {
        const uint8_t *devid = caps_devid(&t);
        bool ours = c.pr.paired && (devid && c.pr.has_id ? same_id(devid) : peer);
        char nm[64] = { 0 }, dac[64] = { 0 };
        if (t.v[ETA_TAG_NAME]) memcpy(nm, t.v[ETA_TAG_NAME], t.n[ETA_TAG_NAME] < 63 ? t.n[ETA_TAG_NAME] : 63);
        if (t.v[ETA_TAG_DAC_NAME]) memcpy(dac, t.v[ETA_TAG_DAC_NAME], t.n[ETA_TAG_DAC_NAME] < 63 ? t.n[ETA_TAG_DAC_NAME] : 63);
        peers_note(&c.seen, src, devid, ours ? PEER_PAIRED : PEER_AVAILABLE, nm, dac, ifi, now);
        if (ours && !(is_udp(src) && c.mac_on_ok[ifi] && !is_udp(c.mac_on[ifi]))) {   /* raw is preferred */
            memcpy(c.mac_on[ifi], src, 6);
            c.mac_on_ok[ifi] = true;
        }
    } else if (h.type == ETA_T_ERROR) {
        if (t.v[ETA_TAG_ERROR_CODE] && t.n[ETA_TAG_ERROR_CODE] == 2 && eta_get16(t.v[ETA_TAG_ERROR_CODE]) == ETA_ERR_NOT_PAIRED)
            peers_note(&c.seen, src, NULL, PEER_REFUSED, NULL, NULL, ifi, now);
    } else if (peer) {   /* STATUS keeps the paired receiver fresh */
        peers_note(&c.seen, src, c.pr.has_id ? c.pr.id : NULL, PEER_PAIRED, NULL, NULL, ifi, now);
    }
}

/* ---- group members 1.. (revision 1.9): their sessions (SPEC 12.1, as above, plainer) ---- */

static int midx(const member *m) { return (int)(m - g); }

static void mprobe(member *m, uint64_t now)
{
    uint32_t sz = c.ifs[m->ifi].mtu - (is_udp(m->mac) ? 48 : 0);
    if (m->caps_max_packet < sz) sz = m->caps_max_packet;
    if (sz > ETA_MAX_PACKET) sz = ETA_MAX_PACKET;
    if (sz < ETA_MIN_PACKET) sz = ETA_MIN_PACKET;   /* the peer's MAX_PACKET is input, as in start_probe */
    m->probe_size = sz;
    m->tries = 1;
    mgo(m, PROBING);
    send_mprobe(m, now);
}

/* OPEN in the group's format (chosen now if nobody else streams or opens). */
static bool mopen(member *m, uint64_t now)
{
    if (group_formed(midx(m))) {
        if (!lists(&m->caps, c.sp.wire, c.sp.rate)) {   /* it sits this stream out */
            snprintf(m->last_error, sizeof m->last_error, "doesn't list the group's format (0x%02x at %u Hz)", c.sp.wire, c.sp.rate);
            return false;
        }
    } else if (!choose_format()) {
        return false;
    }
    uint32_t payload = m->max_packet - ETA_AUDIO_HDR;
    uint32_t ppc = eta_packets_per_cycle(c.sp.rate, c.sp.bpf_wire, (uint16_t)payload, c.sp.cycle_us);
    if (ppc < 1 || ppc > 255) { snprintf(m->last_error, sizeof m->last_error, "rate too high for max_packet %u", m->max_packet); return false; }
    m->gen = c.next_gen++;
    m->ppc = ppc;
    m->cap_frames = payload / c.sp.bpf_wire;
    m->tries = 1;
    mgo(m, OPENING);
    send_mopen(m, now);
    return true;
}

/* OPEN_OK: it joins at the group's present (SPEC 11.4: the sender thread sets its base) */
static void mstreams(member *m, uint64_t now)
{
    m->underruns_seen = 0;
    m->yielded = false;
    m->have_lag = false;
    m->join_at = now;
    m->last_error[0] = 0;
    fprintf(stderr, "etad [%s]: streaming generation %u: %u packets/cycle, max_packet %u%s\n", mname(m), m->gen, m->ppc, m->max_packet,
            c.sp.live ? ", joining the group" : "");
    mgo(m, STREAMING);
    if (c.sp.live) group_publish();
    else if (!grp.first_ok) grp.first_ok = now;
}

/* SPEC 11.1: it answered from another MAC or interface: send there; a new stream, probed again. */
static void move_member(member *m, int ifi, const uint8_t src[6], uint64_t now)
{
    fprintf(stderr, "etad [%s]: moved to %02x:%02x:%02x:%02x:%02x:%02x on %s\n", mname(m), src[0], src[1], src[2], src[3], src[4], src[5],
            c.ifs[ifi].name);
    if (m->st == STREAMING) mleave(m, now, READY);
    memcpy(m->mac, src, 6);
    m->ifi = ifi;
    m->max_packet = 0;
    m->status_armed = false;
}

static bool mnew_epoch(member *m, uint16_t epoch)
{
    bool changed = m->have_peer_epoch && epoch != m->peer_epoch;
    m->have_peer_epoch = true;
    m->peer_epoch = epoch;
    if (changed) {
        fprintf(stderr, "etad [%s]: receiver restarted (new epoch)\n", mname(m));
        m->max_packet = 0;
    }
    return changed;
}

static void mcaps(member *m, const uint8_t *b, size_t len, const eta_tlv_index *t, uint16_t epoch, uint64_t now)
{
    uint8_t vers[256], fm[ETA_CAPS_MAX * 5];
    int nv = eta_tlv_join(b, len, ETA_TAG_VERSIONS, vers, sizeof vers);
    int nf = eta_tlv_join(b, len, ETA_TAG_FORMATS, fm, sizeof fm);
    if (nv <= 0 || !memchr(vers, ETA_VERSION, (size_t)nv) || nf < 0) return;
    const uint8_t *devid = caps_devid(t);
    if (devid && !m->has_id) { m->has_id = true; memcpy(m->id, devid, ETA_DEVID_LEN); }
    bool restarted = mnew_epoch(m, epoch);
    memset(m->rx_name, 0, sizeof m->rx_name);
    memset(m->dac_name, 0, sizeof m->dac_name);
    memcpy(m->rx_name, t->v[ETA_TAG_NAME], t->n[ETA_TAG_NAME] < 63 ? t->n[ETA_TAG_NAME] : 63);
    if (t->v[ETA_TAG_DAC_NAME]) memcpy(m->dac_name, t->v[ETA_TAG_DAC_NAME], t->n[ETA_TAG_DAC_NAME] < 63 ? t->n[ETA_TAG_DAC_NAME] : 63);
    m->last_error[0] = 0;
    m->caps_max_packet = eta_get16(t->v[ETA_TAG_MAX_PACKET]);
    m->buffer_us = eta_buffer_caps(t->v[ETA_TAG_BUFFER_MS], t->n[ETA_TAG_BUFFER_MS], t->v[ETA_TAG_BUFFER_US], t->n[ETA_TAG_BUFFER_US], &m->buffer_min_us);
    eta_caps nc = { 0 };
    for (int i = 0; i + 5 <= nf && nc.n < ETA_CAPS_MAX; i += 5) nc.e[nc.n++] = (eta_cap_entry){ fm[i], eta_get32(fm + i + 1) };
    bool changed = memcmp(&nc, &m->caps, sizeof nc) != 0;
    m->caps = nc;
    if (changed) publish_caps();   /* the Mac's device offers what every member takes */
    eta_clock_set_target_us(&c.clk, group_buffer_us());   /* SPEC 10.2, 11.4: the largest level asked */
    if (W.shm) atomic_store_explicit(&W.shm->buffer_ms, (group_buffer_us() + 999) / 1000, memory_order_release);
    if (!m->caps.n) snprintf(m->last_error, sizeof m->last_error, "receiver has no DAC");
    m->last_status = now;   /* CAPS re-arms T_STATUS like STATUS */
    bool lost = m->st == STREAMING && !lists(&m->caps, c.sp.wire, c.sp.rate);
    if (restarted) send_mhello(m);   /* a restarted receiver relearns our name and HOST_ID only from HELLO */
    if (restarted || lost) {
        if (m->st == STREAMING) mleave(m, now, READY);
        else mgo(m, READY);
    } else if (m->st == DISCOVERING || m->st == FAULT) {
        mgo(m, READY);
    }
}

static void mstatus(member *m, const eta_tlv_index *t, uint16_t epoch, uint64_t now)
{
#define HAS(tag, len) (t->v[tag] && t->n[tag] == (len))
    if (!HAS(ETA_TAG_STATE, 1) || !HAS(ETA_TAG_OUTPUT_RUNNING, 1)) { c.dropped++; return; }
    uint8_t state = t->v[ETA_TAG_STATE][0];
    bool streaming = state == ETA_ST_STREAMING;
    if (streaming && !(HAS(ETA_TAG_GENERATION, 2) && HAS(ETA_TAG_PLAYED_POS, 8) && HAS(ETA_TAG_COUNTERS, 24) &&
                       HAS(ETA_TAG_OUTPUT_DELAY, 4) && HAS(ETA_TAG_RING_LEVEL, 4))) { c.dropped++; return; }
    m->rstate = state;
    m->running = t->v[ETA_TAG_OUTPUT_RUNNING][0];
    m->status_armed = true;
    m->last_status = now;
    if (mnew_epoch(m, epoch) && m->st != DISCOVERING && m->st != CLOSING) {   /* re-learn its DAC from CAPS */
        if (m->st == STREAMING) mleave(m, now, DISCOVERING);
        else mgo(m, DISCOVERING);
        send_mhello(m);
        return;
    }
    if (m->st == FAULT) { mgo(m, READY); return; }
    uint16_t gen = streaming ? eta_get16(t->v[ETA_TAG_GENERATION]) : 0;
    if (m->st == CLOSING && (!streaming || gen != m->gen)) { mgo(m, READY); return; }
    if (m->st == STREAMING && state == ETA_ST_IDLE && c.sp.live && now - m->join_at > 300 * MS) {
        fprintf(stderr, "etad [%s]: receiver is IDLE but we are streaming; opening a new stream\n", mname(m));
        mleave(m, now, READY);
        return;
    }
    if (m->st != STREAMING || !streaming || gen != m->gen) return;
    for (int i = 0; i < 6; i++) m->counters[i] = eta_get32(t->v[ETA_TAG_COUNTERS] + 4 * i);
    m->have_lag = HAS(ETA_TAG_SYNC_LAG, 8);   /* SPEC 10.3 */
    if (m->have_lag) {
        m->lag_ns = (int32_t)eta_get32(t->v[ETA_TAG_SYNC_LAG]);
        m->slips = eta_get32(t->v[ETA_TAG_SYNC_LAG] + 4);
        m->lag_at = now;
    }
    int i = midx(m);   /* the clock follows the leader's DAC only, at its own positions (SPEC 11.4) */
    if (!c.sp.live || grp.leader != i || atomic_load_explicit(&W.started_epoch, memory_order_acquire) != c.sp.epoch ||
        atomic_load_explicit(&W.joined[i], memory_order_acquire) != m->gen + 1u) return;
    uint64_t base = atomic_load_explicit(&W.base[i], memory_order_relaxed);
    if (m->counters[3] != m->underruns_seen) {   /* receiver underrun: pause integration */
        m->underruns_seen = m->counters[3];
        eta_clock_underrun(&c.clk);
    }
    int64_t ppb = eta_clock_on_status(&c.clk, sent_smooth(now) - base,
                                      eta_get64(t->v[ETA_TAG_PLAYED_POS]), m->running, now);
    atomic_store_explicit(&W.shm->rate_offset_ppb, ppb, memory_order_release);
#undef HAS
}

static void merror(member *m, const eta_tlv_index *t, uint64_t now)
{
    if (!t->v[ETA_TAG_ERROR_CODE] || t->n[ETA_TAG_ERROR_CODE] != 2) { c.dropped++; return; }
    uint16_t code = eta_get16(t->v[ETA_TAG_ERROR_CODE]);
    fprintf(stderr, "etad [%s]: receiver ERROR 0x%04x %.*s\n", mname(m), code, t->v[ETA_TAG_ERROR_TEXT] ? t->n[ETA_TAG_ERROR_TEXT] : 0,
            (const char *)t->v[ETA_TAG_ERROR_TEXT]);
    enum st next = READY;
    switch (code) {
    case ETA_ERR_UNSUPPORTED_VERSION:
        snprintf(m->last_error, sizeof m->last_error, "no protocol version in common with this Mac");
        return;
    case ETA_ERR_NOT_PAIRED:   /* found again once it is paired from the receiver */
        snprintf(m->last_error, sizeof m->last_error, "does not know this Mac yet: pair it from the receiver");
        next = DISCOVERING;
        m->paired = false;
        m->has_id = false;
        break;
    case ETA_ERR_BAD_SETTING:
        snprintf(m->last_error, sizeof m->last_error, "refused the setting");
        return;
    case ETA_ERR_UNSUPPORTED_FORMAT:   /* SPEC 9.1: not the same again at once */
        snprintf(m->last_error, sizeof m->last_error, "refused the group's format");
        m->busy_until = now + 5000 * MS;
        break;
    case ETA_ERR_BUSY:
        if (m->st != OPENING) return;   /* only ever a reply to OPEN */
        snprintf(m->last_error, sizeof m->last_error, "playing from another sender; waiting");
        m->busy_until = now + 1000 * MS;
        break;
    case ETA_ERR_TAKEN_OVER:   /* SPEC 1.7 */
        if (m->st != STREAMING && m->st != OPENING) return;
        snprintf(m->last_error, sizeof m->last_error, "another sender took over; this Mac resumes when it stops");
        m->yielded = true;
        m->busy_until = now + 1000 * MS;
        break;
    case ETA_ERR_NO_DAC:
        m->caps.n = 0;
        break;
    case ETA_ERR_BAD_PACKET_SIZE:   /* SPEC 9.1: probe again; one before 1.6 takes only the 500 us cycle, fixed for the group */
        if (c.sp.cycle_us != ETA_CYCLE_US) {
            snprintf(m->last_error, sizeof m->last_error, "needs the 500 us cycle (older than revision 1.6)");
            m->busy_until = now + 5000 * MS;
        }
        m->max_packet = 0;
        break;
    default:
        next = FAULT;
    }
    if (m->st == STREAMING) mleave(m, now, next);
    else mgo(m, next);
}

/* Revision 1.9: the member (1..) a packet is from, matched by DEVICE_ID, else MAC; 0 = none of them.
 * An unclaimed member takes a CAPS that answers its selector, unless it is the first receiver's. */
static int member_of(int ifi, const eta_ctrl_hdr *h, const eta_tlv_index *t, const uint8_t src[6], uint64_t now)
{
    const uint8_t *devid = h->type == ETA_T_CAPS ? caps_devid(t) : NULL;
    for (int i = 1; i < ng; i++) {
        member *m = &g[i];
        if (!m->paired) continue;
        if (devid && m->has_id) {
            if (memcmp(devid, m->id, ETA_DEVID_LEN)) continue;
            if (is_udp(src) && !is_udp(m->mac) && ifi == m->ifi && m->st != DISCOVERING && m->st != FAULT) return i;   /* answered both ways: raw stays */
            if (memcmp(src, m->mac, 6) || ifi != m->ifi) move_member(m, ifi, src, now);
            return i;
        }
        if (!memcmp(src, m->mac, 6)) return i;
    }
    if (h->type != ETA_T_CAPS || !t->v[ETA_TAG_NAME]) return 0;
    int pin = atomic_load(&c.pinned);
    if (ifi != pin && !candidate(ifi)) return 0;
    if (c.pr.paired ? (devid && c.pr.has_id ? same_id(devid) : !memcmp(src, c.pr.mac, 6)) : caps_sel(g[0].sel, t)) return 0;
    for (int i = 1; i < ng; i++) {
        member *m = &g[i];
        if (m->paired || !caps_sel(m->sel, t)) continue;
        m->paired = true;
        memcpy(m->mac, src, 6);
        m->ifi = ifi;
        m->has_id = devid != NULL;
        if (devid) memcpy(m->id, devid, ETA_DEVID_LEN);
        m->have_peer_epoch = false;
        m->max_packet = 0;
        fprintf(stderr, "etad: group member %s is %02x:%02x:%02x:%02x:%02x:%02x on %s\n", m->sel[0] ? m->sel : "(any)", src[0], src[1], src[2],
                src[3], src[4], src[5], c.ifs[ifi].name);
        return i;
    }
    return 0;
}

static void member_packet(member *m, const uint8_t *b, int len, const eta_ctrl_hdr *h, const eta_tlv_index *t, uint64_t now)
{
    switch (h->type) {
    case ETA_T_CAPS:
        if (t->v[ETA_TAG_VERSIONS] && t->v[ETA_TAG_NAME] && t->v[ETA_TAG_FORMATS] && t->v[ETA_TAG_MAX_PACKET] &&
            t->n[ETA_TAG_MAX_PACKET] == 2 && t->v[ETA_TAG_STATE] && t->n[ETA_TAG_STATE] == 1)
            mcaps(m, b, (size_t)len, t, h->epoch, now);
        else c.dropped++;
        break;
    case ETA_T_STATUS:
        mstatus(m, t, h->epoch, now);
        break;
    case ETA_T_PROBE_OK:
        if (m->st == PROBING && t->v[ETA_TAG_PROBE_SIZE] && t->n[ETA_TAG_PROBE_SIZE] == 2 &&
            eta_get16(t->v[ETA_TAG_PROBE_SIZE]) == m->probe_size) {
            m->max_packet = m->probe_size;
            if (!mopen(m, now)) mgo(m, READY);
        }
        break;
    case ETA_T_OPEN_OK:
        if (m->st == OPENING && t->v[ETA_TAG_GENERATION] && t->n[ETA_TAG_GENERATION] == 2 &&
            eta_get16(t->v[ETA_TAG_GENERATION]) == m->gen) mstreams(m, now);
        break;
    case ETA_T_ERROR:
        merror(m, t, now);
        break;
    default:
        c.dropped++;
    }
}

static void on_packet(int ifi, const uint8_t *b, int len, const uint8_t src[6], uint64_t now)
{
    eta_ctrl_hdr h;
    eta_tlv_index t;
    if (len < 4 || b[0] != ETA_MAGIC0 || b[1] != ETA_MAGIC1) return;
    note_seen(ifi, b, len, src, now);   /* every interface, before the path filter */
    if (ng > 1 && !eta_ctrl_hdr_read(b, (size_t)len, &h) && eta_tlv_index_build(b, (size_t)len, &t) >= 0) {
        int k = member_of(ifi, &h, &t, src, now);   /* revision 1.9: another group member's */
        if (k) { member_packet(&g[k], b, len, &h, &t, now); return; }
    }
    int pinned = atomic_load(&c.pinned);
    bool on_path = pinned >= 0 ? ifi == pinned : candidate(ifi);
    /* only the chosen path; CAPS from another path in FAULT with failover, or from a wired one while we look to
     * return to the cable (SPEC 11.2); on_caps moves only for the paired DEVICE_ID */
    if (!on_path && !(b[3] == ETA_T_CAPS && ((failover_active() && is_path(ifi)) || (upgrade_wanted() && !c.ifs[ifi].wifi)))) return;
    if (c.pr.paired && (memcmp(src, c.pr.mac, 6) || !on_path)) {   /* SPEC 11: after pairing, only the peer (ERROR NOT_PAIRED is logged) */
        bool parsed = !eta_ctrl_hdr_read(b, (size_t)len, &h) && eta_tlv_index_build(b, (size_t)len, &t) >= 0;
        if (parsed && b[3] == ETA_T_ERROR) {
            if (on_path && ng == 1) on_error(&t, src, now);   /* a group: not the first receiver's */
            return;
        }
        if (!parsed || b[3] != ETA_T_CAPS) return;
        /* SPEC 11.1: a CAPS with the paired DEVICE_ID is the paired receiver, moved */
        int m = pair_match(&c.pr, src, c.ifs[ifi].name, caps_devid(&t));
        if (m == PM_MOVE && !move_ok(ifi)) return;
        if (m == PM_MOVE && is_udp(src) && !is_udp(c.pr.mac) && ifi == pinned && c.st != FAULT) return;   /* answered both ways: raw stays (SPEC 11.2) */
        if (!on_path && m != PM_MOVE) return;   /* another path answers only to move there */
        if (m == PM_STRANGER) {
            if (on_path && ng == 1)   /* e.g. a revision 1.2 receiver on another interface: its MAC differs */
                set_error("receiver %s answered, but this Mac is paired with another receiver: pair with it from peers", src);
            return;
        }
    }
    if (eta_ctrl_hdr_read(b, (size_t)len, &h) || eta_tlv_index_build(b, (size_t)len, &t) < 0) { c.dropped++; return; }
    switch (h.type) {
    case ETA_T_CAPS:
        if (t.v[ETA_TAG_VERSIONS] && t.v[ETA_TAG_NAME] && t.v[ETA_TAG_FORMATS] && t.v[ETA_TAG_MAX_PACKET] &&
            t.n[ETA_TAG_MAX_PACKET] == 2 && t.v[ETA_TAG_STATE] && t.n[ETA_TAG_STATE] == 1)
            on_caps(b, (size_t)len, &t, ifi, src, now);
        else c.dropped++;
        break;
    case ETA_T_STATUS:
        if (atomic_load(&c.pinned) >= 0) on_status(&t, h.epoch, now);
        break;
    case ETA_T_PROBE_OK:
        if (c.st == PROBING && t.v[ETA_TAG_PROBE_SIZE] && t.n[ETA_TAG_PROBE_SIZE] == 2 &&
            eta_get16(t.v[ETA_TAG_PROBE_SIZE]) == c.probe_size) {
            c.max_packet = c.probe_size;
            if (!start_open(now)) go(READY);
        }
        break;
    case ETA_T_OPEN_OK:
        if (c.st == OPENING && t.v[ETA_TAG_GENERATION] && t.n[ETA_TAG_GENERATION] == 2 &&
            eta_get16(t.v[ETA_TAG_GENERATION]) == c.sp.gen) begin_streaming(now);
        break;
    case ETA_T_ERROR:
        on_error(&t, src, now);
        break;
    default:
        c.dropped++;
    }
}

/* ---- timers and conditions, every 2 ms ---- */

/* Adapters are opened as root at startup, before etad drops to _eta, so one plugged in
 * later, or unplugged and plugged back (same name, but the open handle is dead), needs a
 * restart; launchd's KeepAlive brings etad back within a second. The list is checked every
 * 2 s. The restart waits for a quiet moment, except that a wired adapter arriving while we
 * stream over Wi-Fi in automatic is worth a short break (wired preferred). */
static void adapters_changed(uint64_t now)
{
    static uint64_t next;
    static bool gone[ETAD_MAX_IF];
    static char pending[96];
    static bool wired_new;
    if (now < next) return;
    next = now + 2000 * MS;
    iface_info f[ETAD_MAX_IF];
    int n = iface_scan(f, ETAD_MAX_IF);
    for (int i = 0; i < n; i++) {
        int k = -1;
        for (int j = 0; j < c.nifs; j++) if (!strcmp(c.ifs[j].name, f[i].name)) k = j;
        if (k < 0 || gone[k]) {   /* new, or back after being unplugged */
            if (!pending[0]) snprintf(pending, sizeof pending, "adapter %s %s", f[i].name, k < 0 ? "plugged in" : "plugged back in");
            if (!f[i].wifi && f[i].link) wired_new = true;
        }
    }
    for (int k = 0; k < c.nifs; k++) {
        bool there = false;
        for (int i = 0; i < n; i++) there |= !strcmp(c.ifs[k].name, f[i].name);
        if (!there && !gone[k]) { gone[k] = true; if (!pending[0]) snprintf(pending, sizeof pending, "adapter %s removed", c.ifs[k].name); }
    }
    if (!pending[0]) return;
    int pin = atomic_load(&c.pinned);
    bool busy = c.st == STREAMING || c.st == OPENING || c.st == PROBING || c.st == CLOSING;
    bool on_wifi = c.mode_auto && pin >= 0 && c.ifs[pin].wifi;
    if (busy && !(on_wifi && wired_new)) return;   /* keep playing; restart at the next quiet moment */
    fprintf(stderr, "etad: %s; restarting to use the adapters as they are now\n", pending);
    exit(0);
}

#define GROUP_WAIT_NS (300 * MS)   /* SPEC 11.4: the cycle waits this long for every member's OPEN_OK */

/* A member's retries and timeouts; open: there is sound to play (the same rule as the first receiver's) */
static void member_tick(member *m, uint64_t now, bool open)
{
    switch (m->st) {
    case FAULT:
        if (m->paired && now >= m->next_hello) {
            send_mhello(m);
            m->next_hello = now + 1000 * MS;
        }
        break;
    case READY:
        if (!open || !m->caps.n || now < m->busy_until) break;
        if (m->status_armed && m->rstate == ETA_ST_STREAMING && now - c.sound_since < TAKEOVER_SOUND_NS) break;
        if (!m->max_packet) mprobe(m, now);
        else mopen(m, now);
        break;
    case PROBING:
        if (now < m->timer) break;
        if (m->tries < 3) { m->tries++; send_mprobe(m, now); break; }
        fprintf(stderr, "etad [%s]: no PROBE_OK at %u bytes\n", mname(m), m->probe_size);
        m->max_packet = m->probe_size < 1500 ? m->probe_size : 1500;   /* UDP: 1452 at most */
        if (!mopen(m, now)) mgo(m, READY);
        break;
    case OPENING:
        if (now < m->timer) break;
        if (m->tries < 5) { m->tries++; send_mopen(m, now); break; }
        fprintf(stderr, "etad [%s]: no OPEN_OK after 5 tries\n", mname(m));
        mgo(m, FAULT);
        break;
    case CLOSING:
        if (now < m->timer) break;
        if (++m->tries > 25) {
            fprintf(stderr, "etad [%s]: never reported IDLE after CLOSE\n", mname(m));
            mgo(m, FAULT);
            break;
        }
        send_mclose(m, now);
        break;
    default:
        break;
    }
    bool live = m->st == READY || m->st == PROBING || m->st == OPENING || m->st == STREAMING || m->st == CLOSING;
    if (live && m->status_armed && now - m->last_status > ETA_STATUS_TIMEOUT_NS) {
        fprintf(stderr, "etad [%s]: no STATUS for 500 ms\n", mname(m));
        mleave(m, now, FAULT);
        m->next_hello = now;
    }
}

/* Revision 1.9 (SPEC 11.4): the group's stream, its other members and SYNC. Alone, tick() does it all. */
static void group_tick(uint64_t now, bool want, bool sound)
{
    if (c.sp.live) {
        uint32_t phys, rate, bpf;
        if (!want) {   /* IO stopped: CLOSE */
            stop_stream(now, true);
        } else if (!c.last_sound || now - c.last_sound > SILENCE_RELEASE_NS) {   /* SPEC 11: an idle Mac lets go */
            fprintf(stderr, "etad: only silence for 5 s; giving the receivers back until sound returns\n");
            stop_stream(now, true);
        } else if (shm_format(&phys, &rate, &bpf) != c.stream_fmt_epoch) {   /* format change: the members open again */
            stop_stream(now, true);
        } else {
            atomic_store_explicit(&W.shm->rate_offset_ppb, eta_clock_tick(&c.clk, now), memory_order_release);
            uint64_t u = atomic_load(&W.underruns);
            if (u != c.snd_underruns_seen) {   /* sender underrun: same pause as the receiver's */
                c.snd_underruns_seen = u;
                eta_clock_underrun(&c.clk);
            }
        }
    } else {
        bool waiting = false, starting = false;
        for (int i = 0; i < ng; i++) {
            waiting |= in_stream(i);   /* answered OPEN; the group hasn't started yet */
            starting |= mstate(i) == PROBING || mstate(i) == OPENING;
        }
        /* the cycle starts once every member asked has answered OPEN, or after GROUP_WAIT_NS */
        if (waiting && !want) {
            stop_stream(now, true);
        } else if (waiting && (!starting || now - grp.first_ok > GROUP_WAIT_NS)) {
            eta_clock_init(&c.clk, c.sp.rate, c.saved_ppb, c.saved_integral);
            eta_clock_set_target_us(&c.clk, group_buffer_us());
            c.sp.live = true;
            c.sp.epoch++;
            c.stream_start = now;
            c.snd_underruns_seen = atomic_load(&W.underruns);
            grp.first_ok = 0;
            grp.leader = pick_leader();
            group_publish();
            fprintf(stderr, "etad: group streaming: wire 0x%02x at %u Hz; %s leads the clock\n", c.sp.wire, c.sp.rate,
                    grp.leader == 0 ? (c.rx_name[0] ? c.rx_name : "the first receiver") : mname(&g[grp.leader]));
        }
    }
    bool disc = false;
    for (int i = 1; i < ng; i++) disc |= g[i].st == DISCOVERING;
    if (disc && now >= grp.next_hello) {   /* one broadcast HELLO for every member still looking (SPEC 2.2) */
        int len = hello_msg(), pin = atomic_load(&c.pinned);
        for (int i = 0; i < c.nifs; i++)
            if (pin >= 0 ? i == pin : candidate(i)) bpf_send(&c.ifs[i], etad_broadcast, cbuf, (size_t)len);
        grp.next_hello = now + 1000 * MS;
    }
    for (int i = 1; i < ng; i++) member_tick(&g[i], now, want && sound);
    /* SPEC 10.3: every 100 ms, each follower gets the leader's lag to hold, while it is fresh */
    if (c.sp.live && now >= grp.next_sync) {
        grp.next_sync = now + 100 * MS;
        int l = grp.leader;
        if (l >= 0 && g[l].have_lag && now - g[l].lag_at < 500 * MS)
            for (int i = 0; i < ng; i++) {
                if (i == l || !in_stream(i)) continue;
                if (i == 0) { sync_msg(c.sp.gen, g[l].lag_ns); send_ctrl(c.pr.mac); }
                else { sync_msg(g[i].gen, g[l].lag_ns); send_m(&g[i]); }
            }
    }
}

static void tick(void)
{
    uint64_t now = etad_now_ns();
    adapters_changed(now);
    bool want = wants_stream();
    /* The plug-in's IO stopped a moment ago (Chrome between videos): one receiver alone keeps its
     * stream, silent, for ETA_IO_HOLD_NS. Closing and reopening restarts the receiver's DAC: a glitch. */
    bool held = !want && atomic_load(&smode) != SENDER_STANDBY && c.st == STREAMING && ng == 1 && !play_active() && now - c.want_at < ETA_IO_HOLD_NS;
    if (want) { c.want_at = now; listen_ring(now); }
    else if (!held) { c.last_sound = 0; c.yielded = false; }   /* IO stopped: the next start is new audio */
    if (c.yielded && (!c.last_sound || now - c.last_sound > QUIET_ANEW_NS)) c.yielded = false;
    for (int i = 1; i < ng; i++)
        if (!c.last_sound || now - c.last_sound > QUIET_ANEW_NS) g[i].yielded = false;
    bool sound = c.last_sound && now - c.last_sound < 200 * MS;
    if (ng > 1) group_tick(now, want, sound);
    switch (c.st) {
    case DISCOVERING:
    case FAULT:
        if (c.st == FAULT && c.mode_auto) {   /* automatic: a path whose link is gone (cable or adapter unplugged) is dead, look again */
            int pin = atomic_load(&c.pinned);
            if (pin >= 0 && (c.ifs[pin].fd < 0 || !has_link(pin))) {
                fprintf(stderr, "etad: %s lost its link; looking for the receiver on the other networks\n", c.ifs[pin].name);
                bpf_set_peer(&c.ifs[pin], NULL);
                atomic_store_explicit(&c.pinned, -1, memory_order_release);
                go(DISCOVERING);
                c.next_hello = 0;
            }
        }
        if (now >= c.next_hello) {
            send_hello();
            c.next_hello = now + 1000 * MS;
        }
        break;
    case READY:
        if (upgrade_wanted() && now >= c.next_hello) {
            send_upgrade_hello();
            c.next_hello = now + 2000 * MS;
        }
        if (!want || !sound || !c.caps.n || now < c.busy_until) break;   /* open only for sound (SPEC 11) */
        /* the receiver plays from another sender: a short sound (a notification) mustn't cut it off */
        if (c.rx.have && c.rx.state == ETA_ST_STREAMING && now - c.sound_since < TAKEOVER_SOUND_NS) break;
        if (!c.max_packet) start_probe(now);
        else start_open(now);
        break;
    case PROBING:
        if (now < c.timer) break;
        if (c.tries < 3) { c.tries++; send_probe(now); break; }
        fprintf(stderr, "etad: no PROBE_OK at %u bytes\n", c.probe_size);
        c.max_packet = c.probe_size < 1500 ? c.probe_size : 1500;
        if (!start_open(now)) go(READY);
        break;
    case OPENING:
        if (now < c.timer) break;
        if (c.tries < 5) { c.tries++; send_open(now); break; }
        fprintf(stderr, "etad: no OPEN_OK after 5 tries\n");
        go(FAULT);
        break;
    case STREAMING: {
        uint32_t phys, rate, bpf;
        if (upgrade_wanted() && now >= c.next_hello) {   /* on Wi-Fi: is the cable back? */
            send_upgrade_hello();
            c.next_hello = now + 2000 * MS;
        }
        if (ng > 1) break;   /* a group: group_tick() looks after the stream */
        if (held != c.sp.hold) {   /* the sender sends silence while held, the ring again once IO is back */
            c.sp.hold = held;
            stream_publish(&c.sp);
        }
        if (!want && !held) {   /* IO stopped for good: CLOSE */
            stop_stream(now, true);
        } else if (!c.last_sound || now - c.last_sound > SILENCE_RELEASE_NS) {   /* SPEC 11: an idle Mac lets go */
            fprintf(stderr, "etad: only silence for 5 s; giving the receiver back until sound returns\n");
            stop_stream(now, true);
        } else if (shm_format(&phys, &rate, &bpf) != c.stream_fmt_epoch) {   /* format change: new generation */
            stop_stream(now, true);
            if (!start_open(now)) go(READY);
        } else {
            atomic_store_explicit(&W.shm->rate_offset_ppb, eta_clock_tick(&c.clk, now), memory_order_release);
            uint64_t u = atomic_load(&W.underruns);
            if (u != c.snd_underruns_seen) {   /* sender underrun: same pause as the receiver's */
                c.snd_underruns_seen = u;
                eta_clock_underrun(&c.clk);
            }
        }
        break;
    }
    case CLOSING:
        if (now < c.timer) break;
        c.tries++;
        send_close(now);
        break;
    }
    bool live = c.st == READY || c.st == PROBING || c.st == OPENING || c.st == STREAMING || c.st == CLOSING;
    if (live && c.status_armed && now - c.last_status > ETA_STATUS_TIMEOUT_NS) {
        fprintf(stderr, "etad: no STATUS for 500 ms\n");
        if (c.st == STREAMING) leave(now);
        go(FAULT);
    }
}

void control_wake(void) { dispatch_async(q, ^{ tick(); }); }

static int send_on(int ifi, const uint8_t dst[6], const void *buf, size_t len)
{
    return ifi < 0 || ifi >= c.nifs ? -ENETDOWN : bpf_send(&c.ifs[ifi], dst, buf, len);
}

static void apply_group(char sel[][65], int k, uint64_t now);
static int parse_group(const char *list, char sel[][65]);

void control_start(const etad_cfg *cfg, bpf_if *ifs, int nifs)
{
    q = dispatch_queue_create("com.etaaudio.etad.control", DISPATCH_QUEUE_SERIAL);
    c.state_dir = cfg->state_dir;
    c.ifs = ifs;
    c.nifs = nifs;
    arc4random_buf(&c.epoch, sizeof c.epoch);
    arc4random_buf(&c.next_gen, sizeof c.next_gen);
    W.send = send_pinned;
    W.send_on = send_on;
    char p[512];
    path(p, sizeof p, "device_id");
    if (eta_device_id(p, c.devid)) {   /* still send one: a fresh ID per run beats none, and the log says why */
        fprintf(stderr, "etad: could not save %s; using a temporary DEVICE_ID\n", p);
        arc4random_buf(c.devid, sizeof c.devid);
    }
    char hex[2 * ETA_DEVID_LEN + 1];
    eta_devid_hex(c.devid, hex);
    fprintf(stderr, "etad: device id %s\n", hex);
    path(p, sizeof p, "peer");
    uint8_t pb[PAIR_FILE_LEN + 1];
    ssize_t pn = eta_state_load(p, pb, sizeof pb);
    if (pn > 0 && pair_decode(pb, pn, &c.pr)) {
        if (c.pr.has_id) eta_devid_hex(c.pr.id, hex);
        else strcpy(hex, "(no DEVICE_ID yet)");
        fprintf(stderr, "etad: paired with %02x:%02x:%02x:%02x:%02x:%02x %s%s%s (saved)\n", c.pr.mac[0], c.pr.mac[1], c.pr.mac[2], c.pr.mac[3],
                c.pr.mac[4], c.pr.mac[5], hex, c.pr.ifname[0] ? " on " : "", c.pr.ifname);
    } else if (pn > 0) {
        fprintf(stderr, "etad: %s unreadable; unpaired\n", p);
    }
    char cy[16] = { 0 };   /* SPEC 1.6: the send cycle, set with `eta cycle` */
    path(p, sizeof p, "cycle_us");
    c.cycle_us = eta_state_load(p, cy, sizeof cy - 1) > 0 ? (uint32_t)strtoul(cy, NULL, 10) : ETA_CYCLE_US;
    if (!eta_cycle_ok(c.cycle_us)) c.cycle_us = ETA_CYCLE_US;
    fprintf(stderr, "etad: send cycle %u us\n", c.cycle_us);
    char sm[16] = { 0 };
    path(p, sizeof p, "sender_mode");
    if (eta_state_load(p, sm, sizeof sm - 1) > 0)
        for (int i = 0; i < 3; i++) if (!strcmp(sm, sender_modes[i])) atomic_store(&smode, i), atomic_store(&sender_pace, i);
    fprintf(stderr, "etad: sender %s\n", sender_modes[atomic_load(&smode)]);
    char fo[8] = { 0 };
    path(p, sizeof p, "failover");
    c.failover = eta_state_load(p, fo, sizeof fo - 1) > 0 && !strncmp(fo, "on", 2);
    fprintf(stderr, "etad: failover %s\n", c.failover ? "on" : "off");
    char dm[16] = { 0 };
    path(p, sizeof p, "dsd");
    c.dsd_mode = eta_state_load(p, dm, sizeof dm - 1) > 0 ? dsd_parse(dm) : DSD_AUTO;
    if (c.dsd_mode < 0) c.dsd_mode = DSD_AUTO;
    fprintf(stderr, "etad: dsd %s\n", dsd_names[c.dsd_mode]);
    /* Path: state/interface (set at run time) overrides the config. */
    char sel[32] = { 0 };
    path(p, sizeof p, "interface");
    ssize_t k = eta_state_load(p, sel, sizeof sel - 1);
    const char *want = k > 0 ? (sel[strcspn(sel, "\r\n")] = 0, sel) : cfg->interface;
    c.mode_auto = !want || !*want || !strcmp(want, "auto") || !plain_name(want);
    if (!c.mode_auto) strlcpy(c.mode_name, want, sizeof c.mode_name);
    fprintf(stderr, "etad: path: %s\n", c.mode_auto ? "auto (wired first, then Wi-Fi)" : c.mode_name);
    load_caps_cache();
    char gl[MAX_MEMBERS * 66] = { 0 }, gs[MAX_MEMBERS][65];   /* revision 1.9: `group`, last time */
    path(p, sizeof p, "group");
    if (eta_state_load(p, gl, sizeof gl - 1) > 0) {
        gl[strcspn(gl, "\r\n")] = 0;
        int n = parse_group(gl, gs);
        if (n >= 0) apply_group(gs, n, etad_now_ns());
        else fprintf(stderr, "etad: ignoring the saved group in %s\n", p);
    }
    go(DISCOVERING);
    for (int k = 0; k < 2 * nifs; k++) {   /* raw, then UDP: bpf_recv reads both */
        int ifi = k / 2, fd = k % 2 ? ifs[ifi].ufd : ifs[ifi].fd;
        if (fd < 0) continue;
        dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)fd, 0, q);
        dispatch_source_set_event_handler(s, ^{
            static uint8_t buf[ETA_MAX_PACKET + 64];
            uint8_t src[6];
            int r;
            if (c.ifs[ifi].fd < 0) { dispatch_source_cancel(s); return; }
            while ((r = bpf_recv(&c.ifs[ifi], buf, sizeof buf, src)) > 0) on_packet(ifi, buf, r, src, etad_now_ns());
            if (r < 0) {   /* design: exit on interface loss; launchd restarts etad */
                fprintf(stderr, "etad: %s: %s; exiting so launchd restarts us\n", c.ifs[ifi].name, strerror(-r));
                exit(1);
            }
        });
        dispatch_resume(s);
    }
    if (dnssd_start(q)) fprintf(stderr, "etad: DNS-SD browsing unavailable (mDNSResponder not running?)\n");
    ticker = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, q);
    set_tick(2);
    dispatch_source_set_event_handler(ticker, ^{
        tick();
        bool busy = c.sp.live || grp.first_ok;   /* a stream or a group starting */
        for (int i = 0; i < ng; i++) {
            enum st st = mstate(i);
            busy |= st == PROBING || st == OPENING || st == STREAMING || st == CLOSING;
        }
        int m = atomic_load(&smode);
        uint64_t ms = m == SENDER_PRIORITY || busy ? 2 : m == SENDER_STANDBY ? 250 : 50;
        if (ms != tick_ms) set_tick(ms);
    });
    dispatch_resume(ticker);
}

void control_stop_and_exit(void)
{
    dispatch_sync(q, ^{
        uint64_t now = etad_now_ns();
        for (int i = 1; i < ng; i++)   /* revision 1.9: the other group members too */
            if (g[i].st == STREAMING || g[i].st == OPENING) send_mclose(&g[i], now);
        if (c.st == STREAMING || c.st == OPENING) {
            bool live = c.sp.live;
            stop_stream(now, false);
            send_close(now);
            if (!live) clock_save(false);
        }
        /* nothing more to disk: a settled stream saved itself when it stopped, and an unsettled one must not */
        fprintf(stderr, "etad: stopped\n");
        exit(0);
    });
}

static int unpair_now(uint64_t now)
{
    int r = 0;
    char p[512];
    path(p, sizeof p, "peer");
    if (unlink(p) && errno != ENOENT) r = -errno;
    if (c.st == STREAMING) stop_stream(now, false);
    memset(&c.pr, 0, sizeof c.pr);
    memset(c.mac_on_ok, 0, sizeof c.mac_on_ok);
    c.have_peer_epoch = false;
    c.max_packet = 0;
    c.status_armed = false;
    c.last_error[0] = 0;
    int pin = atomic_load(&c.pinned);
    if (pin >= 0) bpf_set_peer(&c.ifs[pin], NULL);
    atomic_store_explicit(&c.pinned, -1, memory_order_release);   /* rediscover on the chosen path */
    c.next_hello = 0;
    go(DISCOVERING);
    fprintf(stderr, "etad: pairing cleared\n");
    return r;
}

int control_pair_reset(void)
{
    __block int r = 0;
    dispatch_sync(q, ^{
        uint64_t now = etad_now_ns();
        stop_stream(now, false);
        r = unpair_now(now);
        for (int i = 1; i < ng; i++) {   /* revision 1.9: the other members are found again too */
            g[i].paired = g[i].has_id = false;
            mgo(&g[i], DISCOVERING);
        }
    });
    return r;
}

char *control_peers_json(void)
{
    __block char *out = NULL;
    dispatch_sync(q, ^{
        uint64_t now = etad_now_ns();
        peers_age(&c.seen, now);
        peer_list l = c.seen;
        /* receivers only announced by DNS-SD (SPEC 2.6): listed, never paired from */
        const disc_rec *d = dnssd_table();
        static const uint8_t none[6];
        for (int i = 0; i < DISC_MAX; i++) {
            if (!d[i].used || !d[i].have_id) continue;
            bool heard = false;
            for (int k = 0; k < l.n; k++)
                if (l.e[k].has_id && !memcmp(l.e[k].devid, d[i].id, ETA_DEVID_LEN)) heard = true;
            if (heard) continue;
            int ifi = -1;
            for (int k = 0; k < c.nifs; k++)
                if (!strcmp(c.ifs[k].name, d[i].ifname)) ifi = k;
            peers_note(&l, none, d[i].id, PEER_DISCOVERED, d[i].name, "", ifi, d[i].last_ns);
        }
        const peer_seen *me = NULL;
        for (int k = 0; k < l.n && c.pr.paired; k++)
            if (c.pr.has_id ? l.e[k].has_id && !memcmp(l.e[k].devid, c.pr.id, ETA_DEVID_LEN) : !memcmp(l.e[k].mac, c.pr.mac, 6)) me = &l.e[k];
        out = json_peers(&l, c.pr.paired ? &c.pr : NULL, me && me->name[0] ? me->name : c.rx_name, now);
        /* revision 1.9: "group", the paired members in order (`seen` lists every receiver heard, members too) */
        size_t n = out ? strlen(out) : 0;
        if (n < 3 || strcmp(out + n - 2, "}\n")) return;
        size_t cap = n + 64 + (size_t)ng * 300;
        char *o = realloc(out, cap);
        if (!o) return;
        out = o;
        n -= 2;
        n += (size_t)snprintf(out + n, cap - n, ",\"group\":[");
        for (int i = 0, k = 0; i < ng; i++) {
            bool paired = i ? g[i].paired : c.pr.paired, has_id = i ? g[i].has_id : c.pr.has_id;
            const uint8_t *mac = i ? g[i].mac : c.pr.mac;
            if (!paired) continue;
            char id[2 * ETA_DEVID_LEN + 1], jn[160];
            if (has_id) eta_devid_hex(i ? g[i].id : c.pr.id, id);
            else snprintf(id, sizeof id, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
            if (json_str(jn, sizeof jn, i ? g[i].rx_name : (me && me->name[0] ? me->name : c.rx_name), true) < 0) strcpy(jn, "\"\"");
            n += (size_t)snprintf(out + n, cap - n, "%s{\"id\":\"%s\",\"name\":%s}", k++ ? "," : "", id, jn);
        }
        snprintf(out + n, cap - n, "]}\n");
    });
    return out;
}

static void pair_with(const peer_seen *d, const char *id, uint64_t now);

/* Pair with a receiver from `peers`: it becomes the peer, its interface is pinned, and
 * discovery starts over there with a unicast HELLO so its next CAPS brings us to READY. */
int control_pair(const char *id, const char **err)
{
    __block int r = 0;
    __block const char *e = NULL;
    dispatch_sync(q, ^{
        uint64_t now = etad_now_ns();
        peers_age(&c.seen, now);
        const peer_seen *d = peers_find(&c.seen, id);
        if (!d) {
            const disc_rec *t = dnssd_table();
            for (int i = 0; i < DISC_MAX; i++) {
                char h[2 * ETA_DEVID_LEN + 1];
                if (!t[i].used || !t[i].have_id) continue;
                eta_devid_hex(t[i].id, h);
                if (!strcmp(h, id)) { e = "only announced (DNS-SD), not heard yet: pairing needs its CAPS (SPEC 11); try interface auto"; r = -1; return; }
            }
        }
        if (!d || d->ifi < 0 || d->ifi >= c.nifs || c.ifs[d->ifi].fd < 0) { e = "unknown device"; r = -1; return; }
        pair_with(d, id, now);
    });
    if (err) *err = e;
    return r;
}

/* Pair with a receiver heard (from `peers` or `group`) */
static void pair_with(const peer_seen *d, const char *id, uint64_t now)
{
    uint8_t mac[6], devid[ETA_DEVID_LEN];
    bool has_id = d->has_id;
    int ifi = d->ifi;
    memcpy(mac, d->mac, 6);
    memcpy(devid, d->devid, ETA_DEVID_LEN);
    if (c.st == STREAMING || c.st == OPENING || c.st == CLOSING) {   /* best effort: tell the old peer */
        leave(now);
        if (c.pr.paired) send_close(now);
    }
    int pin = atomic_load(&c.pinned);
    if (pin >= 0) bpf_set_peer(&c.ifs[pin], NULL);
    memset(&c.pr, 0, sizeof c.pr);
    memset(c.mac_on_ok, 0, sizeof c.mac_on_ok);
    memcpy(c.pr.mac, mac, 6);
    c.pr.binding = is_udp(mac) ? BIND_UDP : BIND_RAW;
    c.pr.paired = true;
    c.pr.has_id = has_id;
    memcpy(c.pr.id, devid, ETA_DEVID_LEN);
    strlcpy(c.pr.ifname, c.ifs[ifi].name, sizeof c.pr.ifname);
    save_pair();
    atomic_store_explicit(&c.pinned, ifi, memory_order_release);
    bpf_set_peer(&c.ifs[ifi], ng > 1 ? NULL : c.pr.mac);
    c.max_packet = 0;
    c.have_peer_epoch = false;
    c.status_armed = false;
    c.rx.have = false;
    c.last_error[0] = 0;
    go(DISCOVERING);
    send_hello();
    c.next_hello = now + 1000 * MS;
    fprintf(stderr, "etad: paired with %s on %s (from peers)\n", id, c.ifs[ifi].name);
}

/* ---- revision 1.9: the group (docs/status-socket.md: group) ---- */

/* "a, b,c" -> selectors; at most MAX_MEMBERS, each under 65 bytes. 0 = one receiver as before; -1: too many or too long. */
static int parse_group(const char *list, char sel[][65])
{
    int k = 0;
    for (const char *p = list; *p;) {
        const char *e = strchr(p, ',');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        while (len && *p == ' ') { p++; len--; }
        while (len && p[len - 1] == ' ') len--;
        if (len) {
            if (k == MAX_MEMBERS || len >= 65) return -1;
            for (size_t i = 0; i < len; i++) if ((unsigned char)p[i] < 0x20 || p[i] == '"' || p[i] == '\\') return -1;
            memcpy(sel[k], p, len);
            sel[k++][len] = 0;
        }
        if (!e) break;
        p = e + 1;
    }
    return k;
}

/* The receivers to play to, the first leading the clock (SPEC 11.4). The first is the paired receiver: if it
 * doesn't answer the first selector, pair with one heard that does, else unpair and pair with the first that
 * answers. A member already in the group keeps its session. */
static void apply_group(char sel[][65], int k, uint64_t now)
{
    if (!k) { sel[0][0] = 0; k = 1; }
    bool same = k == ng;
    for (int i = 0; same && i < k; i++) same = !strcmp(sel[i], g[i].sel);
    if (same) return;
    bool busy = c.sp.live || c.st == STREAMING || c.st == OPENING;
    for (int i = 1; i < ng; i++) busy |= g[i].st == STREAMING || g[i].st == OPENING;
    if (busy) stop_stream(now, true);   /* the members open again together */
    member old[MAX_MEMBERS];
    bool kept[MAX_MEMBERS] = { false };
    memcpy(old, g, sizeof old);
    for (int i = 1; i < k; i++) {
        int j = 1;
        while (j < ng && (kept[j] || strcmp(old[j].sel, sel[i]))) j++;
        if (j < ng) { g[i] = old[j]; kept[j] = true; continue; }
        memset(&g[i], 0, sizeof g[i]);
        strlcpy(g[i].sel, sel[i], sizeof g[i].sel);
        g[i].st = DISCOVERING;
        g[i].ifi = -1;
    }
    for (int j = 1; j < ng; j++)   /* leaving: one more CLOSE, then forgotten */
        if (!kept[j] && old[j].st == CLOSING) send_mclose(&old[j], now);
    memset(&g[0], 0, sizeof g[0]);
    strlcpy(g[0].sel, sel[0], sizeof g[0].sel);
    ng = k;
    grp.leader = -1;
    grp.first_ok = 0;
    c.sp.out0 = false;
    c.sp.n_more = 0;
    if (sel[0][0] && c.pr.paired && !sel_is(sel[0], c.rx_name, c.pr.has_id ? c.pr.id : NULL)) {
        peers_age(&c.seen, now);
        const peer_seen *d = NULL;
        for (int i = 0; i < c.seen.n && !d; i++) {
            const peer_seen *e = &c.seen.e[i];
            if (e->status != PEER_REFUSED && e->ifi >= 0 && e->ifi < c.nifs && c.ifs[e->ifi].fd >= 0 && !zero6(e->mac) &&
                sel_is(sel[0], e->name, e->has_id ? e->devid : NULL)) d = e;
        }
        if (d) { char id[sizeof d->id]; strlcpy(id, d->id, sizeof id); pair_with(d, id, now); }
        else unpair_now(now);
    }
    int pin = atomic_load(&c.pinned);   /* a group hears every member on the pinned interface */
    if (pin >= 0 && c.pr.paired && c.st != FAULT) bpf_set_peer(&c.ifs[pin], ng > 1 ? NULL : c.pr.mac);
    if (c.caps.n || ng > 1) publish_caps();
    eta_clock_set_target_us(&c.clk, group_buffer_us());
    if (W.shm) atomic_store_explicit(&W.shm->buffer_ms, (group_buffer_us() + 999) / 1000, memory_order_release);
    fprintf(stderr, "etad: %s", ng > 1 ? "group:" : "one receiver");
    for (int i = 0; i < ng; i++) fprintf(stderr, "%s %s", i ? "," : "", g[i].sel);
    fprintf(stderr, "\n");
}

int control_set_group(const char *list, const char **err)
{
    __block struct { char s[MAX_MEMBERS][65]; } sel;   /* a block can't take an array, a struct it can */
    int k = parse_group(list, sel.s);
    if (k < 0) { *err = "group: at most 8 receivers, each a NAME or DEVICE_ID under 65 bytes"; return -1; }
    __block int r = 0;
    dispatch_sync(q, ^{
        char v[MAX_MEMBERS * 66 + 2] = "", p[512];
        for (int i = 0; i < k; i++) { if (i) strlcat(v, ",", sizeof v); strlcat(v, sel.s[i], sizeof v); }
        strlcat(v, "\n", sizeof v);
        path(p, sizeof p, "group");
        r = eta_state_save(p, v, strlen(v));
        if (r) fprintf(stderr, "etad: could not save the group\n");
        apply_group(sel.s, k, etad_now_ns());
    });
    *err = r ? "could not save the group" : NULL;
    return r;
}

/* ---- path selection (docs/status-socket.md: interfaces, interface, failover) ---- */

/* SPEC 11.2: failover works within `interface auto`; a pinned interface is the only path. */
int control_rx_set(uint32_t buffer_us, const char *output_id, const char **err)
{
    __block int r = 0;
    __block const char *e = NULL;
    dispatch_sync(q, ^{
        if (!c.pr.paired || atomic_load(&c.pinned) < 0) { e = "no receiver connected"; r = -1; return; }
        if (buffer_us && buffer_us < c.buffer_min_us) { e = "smaller than this receiver can do (buffer_min_ms)"; r = -1; return; }
        if (buffer_us && buffer_us < 2 * c.cycle_us) { e = "that buffer needs a send cycle of half its size or less"; r = -1; return; }
        /* revision 1.10: up to 4 ids, space-separated, the first leading; one OUTPUT_ID TLV each, in order */
        char ids[4][65];
        int n = 0;
        for (const char *s = output_id; s && *s;) {
            s += strspn(s, " ");
            size_t l = strcspn(s, " ");
            if (!l) break;
            if (n == 4 || l > 64) { e = "rx output: 1 to 4 ids of up to 64 bytes"; r = -1; return; }
            memcpy(ids[n], s, l);
            ids[n++][l] = 0;
            s += l;
        }
        if (output_id && !n) { e = "bad output id"; r = -1; return; }
        uint8_t bv[4], tag, bn = (uint8_t)eta_buffer_set(buffer_us, bv, &tag);
        eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_SET, c.epoch);
        if (buffer_us) ADD(tag, bv, bn);
        for (int i = 0; i < n; i++) ADD(ETA_TAG_OUTPUT_ID, ids[i], (uint8_t)strlen(ids[i]));
        send_ctrl(c.pr.mac);   /* the reply is a CAPS with the new settings, or ERROR BAD_SETTING */
        fprintf(stderr, "etad: asked the receiver for%s%s%s\n", buffer_us ? " a new buffer level" : "",
                buffer_us && output_id ? " and" : "", !output_id ? "" : n > 1 ? " several outputs" : " another output");
    });
    *err = e;
    return r;
}

/* Revision 1.8: let a waiting sender pair with our receiver (SET PAIR_ID; the reply is CAPS, or ERROR BAD_SETTING). */
int control_rx_pair(const char *hex, const char **err)
{
    __block int r = 0;
    __block const char *e = NULL;
    dispatch_sync(q, ^{
        uint8_t id[ETA_DEVID_LEN];
        bool ok = strlen(hex) == 2 * ETA_DEVID_LEN;
        for (int i = 0; ok && i < ETA_DEVID_LEN; i++) {
            unsigned v = 0;
            ok = isxdigit((unsigned char)hex[2 * i]) && isxdigit((unsigned char)hex[2 * i + 1]) && sscanf(hex + 2 * i, "%2x", &v) == 1;
            id[i] = (uint8_t)v;
        }
        if (!ok) { e = "bad sender id"; r = -1; return; }
        if (!c.pr.paired || atomic_load(&c.pinned) < 0) { e = "no receiver connected"; r = -1; return; }
        eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_SET, c.epoch);
        ADD(ETA_TAG_PAIR_ID, id, ETA_DEVID_LEN);
        send_ctrl(c.pr.mac);
        fprintf(stderr, "etad: asked the receiver to pair sender %s\n", hex);
    });
    *err = e;
    return r;
}

int control_set_cycle(uint32_t us, const char **err)
{
    if (!eta_cycle_ok(us)) { *err = "cycle must be 125 us, or 250..4000 in steps of 250"; return -1; }
    __block int r = 0;
    __block bool small = false;
    dispatch_sync(q, ^{
        if ((small = us * 2 > group_buffer_us())) return;
        char v[16], p[512];
        int n = snprintf(v, sizeof v, "%u\n", us);
        path(p, sizeof p, "cycle_us");
        r = eta_state_save(p, v, (size_t)n);
        bool changed = us != c.cycle_us || c.cycle_fallback;
        c.cycle_us = us;
        c.cycle_fallback = false;
        fprintf(stderr, "etad: send cycle %u us\n", us);
        bool group = c.sp.live || grp.first_ok;   /* revision 1.9: a group plays, or waits to start, without the first receiver */
        if (changed && (c.st == STREAMING || c.st == OPENING || group)) {   /* fixed per stream (SPEC 8.2): reopen at the new cycle */
            stop_stream(etad_now_ns(), true);
        }
    });
    *err = small ? "the buffer is too small for that cycle: it needs two at least" : r ? "could not save the cycle setting" : NULL;
    return small ? -1 : r;
}

const char *const dsd_names[3] = { "auto", "native", "dop" };

int dsd_parse(const char *s)
{
    for (int i = 0; i < 3; i++) if (!strncmp(s, dsd_names[i], strlen(dsd_names[i]))) return i;
    return -1;
}

int control_set_dsd(int mode)
{
    __block int r = 0;
    dispatch_sync(q, ^{
        c.dsd_mode = mode;
        char p[512], v[16];
        path(p, sizeof p, "dsd");
        int n = snprintf(v, sizeof v, "%s\n", dsd_names[mode]);
        r = eta_state_save(p, v, (size_t)n);
        if (r) fprintf(stderr, "etad: could not save the dsd setting\n");
        fprintf(stderr, "etad: dsd %s (from the next track)\n", dsd_names[mode]);
    });
    return r;
}

/* For a DSD file at this word rate: DoP? Auto picks native DSD when the receiver lists it at the rate, DoP when it
 * lists a 24-bit-capable PCM format at twice the rate instead, and native otherwise (the stream then reports why). */
bool control_dsd_use_dop(uint32_t word_rate)
{
    __block bool dop = false;
    dispatch_sync(q, ^{
        if (c.dsd_mode != DSD_AUTO) { dop = c.dsd_mode == DSD_DOP; return; }
        const eta_caps *k = group_caps();   /* a group: what every member takes */
        dop = k->n && !eta_choose_wire(ETA_PHYS_DSD32, word_rate, k) && eta_choose_wire(ETA_PHYS_S24_3, word_rate * 2, k);
    });
    return dop;
}

int control_set_failover(bool on)
{
    __block int r = 0;
    dispatch_sync(q, ^{
        c.failover = on;
        c.fo_round = 0;
        char p[512];
        path(p, sizeof p, "failover");
        r = eta_state_save(p, on ? "on\n" : "off\n", on ? 3 : 4);
        if (r) fprintf(stderr, "etad: could not save the failover setting\n");
        fprintf(stderr, "etad: failover %s%s\n", on ? "on" : "off", on && !c.mode_auto ? " (no effect while an interface is pinned)" : "");
    });
    return r;
}

static bool plain_name(const char *n)   /* BSD names only: en14, not anything that needs escaping */
{
    if (!*n || strlen(n) >= 16) return false;
    for (; *n; n++)
        if (!((*n >= 'a' && *n <= 'z') || (*n >= '0' && *n <= '9'))) return false;
    return true;
}

int control_set_interface(const char *name, const char **err)
{
    __block int r = 0;
    __block const char *e = NULL;
    dispatch_sync(q, ^{
        bool aut = !strcmp(name, "auto");
        int found = -1;
        for (int i = 0; i < c.nifs && !aut; i++)
            if (c.ifs[i].fd >= 0 && !strcmp(c.ifs[i].name, name)) found = i;
        if (!aut && (found < 0 || !plain_name(name))) { e = "no such interface (see: interfaces)"; r = -1; return; }
        uint64_t now = etad_now_ns();
        int pin = atomic_load(&c.pinned);
        if (pin >= 0) {
            if (c.st == STREAMING || c.st == OPENING || c.st == CLOSING) {   /* best effort: tell the receiver */
                leave(now);
                if (c.pr.paired) send_close(now);
            }
            bpf_set_peer(&c.ifs[pin], NULL);
        }
        atomic_store_explicit(&c.pinned, -1, memory_order_release);
        c.mode_auto = aut;
        if (!aut) strlcpy(c.mode_name, name, sizeof c.mode_name);
        c.max_packet = 0;              /* a new link: PROBE again */
        c.have_peer_epoch = false;
        c.status_armed = false;
        c.rx.have = false;
        c.last_error[0] = 0;
        char p[512];
        path(p, sizeof p, "interface");
        if (eta_state_save(p, aut ? "auto\n" : c.mode_name, aut ? 5 : strlen(c.mode_name)))
            fprintf(stderr, "etad: could not save the path choice\n");
        go(DISCOVERING);
        send_hello();
        c.next_hello = now + 1000 * MS;
        fprintf(stderr, "etad: path: %s\n", aut ? "auto (wired first, then Wi-Fi)" : name);
        if (!aut && c.ifs[found].wifi) fprintf(stderr, "etad: Wi-Fi chosen: experimental (v1 is designed for a cable)\n");
    });
    if (err) *err = e;
    return r;
}

char *control_interfaces_json(void)
{
    __block char *out = NULL;
    dispatch_sync(q, ^{
        iface_info f[ETAD_MAX_IF];
        int n = 0, sel = -1, pin = atomic_load(&c.pinned);
        for (int i = 0; i < c.nifs; i++) {
            if (c.ifs[i].fd < 0) continue;
            strlcpy(f[n].name, c.ifs[i].name, sizeof f[n].name);
            strlcpy(f[n].label, c.ifs[i].label, sizeof f[n].label);
            f[n].wifi = c.ifs[i].wifi;
            iface_refresh(f[n].name, &f[n].link, &f[n].mtu);
            if (pin >= 0 ? i == pin : (!c.mode_auto && !strcmp(c.mode_name, f[n].name))) sel = n;
            n++;
        }
        out = json_interfaces(f, n, c.mode_auto ? "auto" : c.mode_name, sel);
    });
    return out;
}

/* ---- stats (design item 45) ---- */

static const char *wire_name(eta_format f)
{
    switch (f) {
    case ETA_FMT_S16_LE: return "S16_LE";  case ETA_FMT_S24_3LE: return "S24_3LE";
    case ETA_FMT_S24_LE: return "S24_LE";  case ETA_FMT_S32_LE: return "S32_LE";
    case ETA_FMT_DSD_U32_BE: return "DSD_U32_BE";  case ETA_FMT_DSD_U32_LE: return "DSD_U32_LE";
    default: return "?";
    }
}

static const char *phys_name(uint32_t p)
{
    static const char *const n[] = { "16-bit", "24-bit packed", "24-bit in 32", "32-bit", "float", "DSD" };
    return p < 6 ? n[p] : "?";
}

/* Revision 1.9: `status` "group": null for one receiver, else every member in order (the leader leads the clock) */
static char *group_json(uint64_t now)
{
    if (ng == 1) return strdup("null");
    size_t cap = 4096, n = 0;
    char *o = malloc(cap);
    if (!o) return NULL;
    int l = grp.leader;
    bool lead_lag = l >= 0 && g[l].have_lag && now - g[l].lag_at < 500 * MS;
    n += (size_t)snprintf(o + n, cap - n, "[");
    for (int i = 0; i < ng && n < cap; i++) {
        const member *m = &g[i];
        char id[2 * ETA_DEVID_LEN + 3] = "null", js[160], jn[160], jd[160], je[400], lag[32] = "null", err[32] = "null";
        bool paired = i ? m->paired : c.pr.paired, has_id = i ? m->has_id : c.pr.has_id;
        const uint8_t *mac = i ? m->mac : c.pr.mac;
        if (paired && has_id) { id[0] = '"'; eta_devid_hex(i ? m->id : c.pr.id, id + 1); strcat(id, "\""); }
        else if (paired) snprintf(id, sizeof id, "\"%02x:%02x:%02x:%02x:%02x:%02x\"", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
        const char *le = i ? m->last_error : c.last_error;
        if (json_str(js, sizeof js, m->sel, false) < 0) strcpy(js, "\"\"");
        if (json_str(jn, sizeof jn, i ? m->rx_name : c.rx_name, true) < 0) strcpy(jn, "\"\"");
        if (json_str(jd, sizeof jd, i ? m->dac_name : c.dac_name, true) < 0) strcpy(jd, "\"\"");
        if (!le[0]) strcpy(je, "null");
        else if (json_str(je, sizeof je, le, false) < 0) strcpy(je, "\"error\"");
        bool fresh = m->have_lag && now - m->lag_at < 500 * MS && in_stream(i);
        if (fresh) snprintf(lag, sizeof lag, "%.3f", m->lag_ns * 1e-6);
        if (fresh && i == l) strcpy(err, "0");   /* sync error: lag_i - lag_leader (docs/designs/multi_receiver.md 6) */
        else if (fresh && lead_lag) snprintf(err, sizeof err, "%.1f", (m->lag_ns - g[l].lag_ns) * 1e-3);
        const uint32_t *k = i ? m->counters : c.rx.counters;
        n += (size_t)snprintf(o + n, cap - n,
            "%s{\"select\":%s,\"id\":%s,\"name\":%s,\"dac\":%s,\"state\":\"%s\",\"role\":\"%s\",\"lag_ms\":%s,\"sync_error_us\":%s,"
            "\"slips\":%u,\"gaps\":%u,\"underruns\":%u,\"last_error\":%s}",
            i ? "," : "", js, id, jn, jd, stname[mstate(i)], c.sp.live && i == l ? "leader" : c.sp.live && in_stream(i) ? "follower" : "waiting",
            lag, err, m->slips, k[0], k[3], je);
    }
    if (n + 2 > cap) { free(o); return NULL; }
    strcpy(o + n, "]");
    return o;
}

char *control_status_json(void)
{
    __block char *out = NULL;
    dispatch_sync(q, ^{
        size_t cap = 16384;
        char *o = malloc(cap), a[160], b[160];
        if (!o) return;
        /* SPEC 11.1, 11.2: identities, the failover setting and the paths to the receiver */
        char mine[2 * ETA_DEVID_LEN + 1], pid[2 * ETA_DEVID_LEN + 3] = "null", paths[ETAD_MAX_IF * 64 + 8];
        eta_devid_hex(c.devid, mine);
        if (c.pr.paired && c.pr.has_id) { pid[0] = '"'; eta_devid_hex(c.pr.id, pid + 1); strcat(pid, "\""); }
        uint8_t pm[6];
        int pl[ETAD_MAX_IF], pcur, np = current_paths(pl, &pcur);
        size_t pk = (size_t)snprintf(paths, sizeof paths, "[");
        for (int i = 0; i < np; i++)
            pk += (size_t)snprintf(paths + pk, sizeof paths - pk, "%s{\"interface\":\"%s\",\"binding\":\"%s\",\"current\":%s}", i ? "," : "",
                                   c.ifs[pl[i]].name, peer_mac_on(pl[i], pm) && is_udp(pm) ? "udp" : "raw", i == pcur ? "true" : "false");
        snprintf(paths + pk, sizeof paths - pk, "]");
        char le[400];
        if (json_str(a, sizeof a, c.dac_name, true) < 0) strcpy(a, "\"\"");
        if (json_str(b, sizeof b, c.rx_name, true) < 0) strcpy(b, "\"\"");
        if (!c.last_error[0]) strcpy(le, "null");
        else if (json_str(le, sizeof le, c.last_error, false) < 0) strcpy(le, "\"error\"");
        eta_shm *s = W.shm;
        uint32_t phys, rate, bpf;
        shm_format(&phys, &rate, &bpf);
        int pin = atomic_load(&c.pinned);
        bool live = c.st == STREAMING;
        double level = live ? eta_clock_level_ms(&c.clk) : 0;
        char rxo[1400] = "[";   /* SPEC 1.5: the receiver's devices */
        for (int i = 0; i < c.n_rx_out; i++) {
            char ji[140], jn[100];
            if (json_str(ji, sizeof ji, c.rx_out[i].id, true) < 0 || json_str(jn, sizeof jn, c.rx_out[i].name, true) < 0) continue;
            size_t k = strlen(rxo);
            snprintf(rxo + k, sizeof rxo - k, "%s{\"id\":%s,\"name\":%s,\"current\":%s,\"leader\":%s}", k > 1 ? "," : "", ji, jn,
                     c.rx_out[i].cur ? "true" : "false", c.rx_out[i].leader ? "true" : "false");
        }
        strlcat(rxo, "]", sizeof rxo);
        char rxw[600] = "[";   /* revision 1.8: senders waiting to pair */
        for (int i = 0; i < c.n_rx_wait; i++) {
            char jn[100];
            if (json_str(jn, sizeof jn, c.rx_wait[i].name, true) < 0) continue;
            size_t k = strlen(rxw);
            snprintf(rxw + k, sizeof rxw - k, "%s{\"id\":\"%s\",\"name\":%s}", k > 1 ? "," : "", c.rx_wait[i].id, jn);
        }
        strlcat(rxw, "]", sizeof rxw);
        char player[512] = "null", tn[300];   /* eta play: what is playing, and where */
        play_status ps;
        play_info(&ps);
        if (ps.active) {
            if (json_str(tn, sizeof tn, ps.name, true) < 0) strcpy(tn, "\"\"");
            snprintf(player, sizeof player, "{\"state\":\"%s\",\"track\":%s,\"index\":%d,\"count\":%d,\"format\":\"%s\",\"rate\":%u,"
                     "\"dsd_rate\":%u,\"dop\":%s,\"position_s\":%.1f,\"duration_s\":%.1f,\"bit_perfect\":true}",
                     ps.paused ? "paused" : "playing", tn, ps.index + 1, ps.count, phys_name(ps.phys), ps.rate,
                     ps.dsd_rate, ps.dop ? "true" : "false", ps.position_s, ps.duration_s);
        }
        char *grs = group_json(etad_now_ns());
        if (!grs) { free(o); return; }
        int n = snprintf(o, cap,
            "{\"ok\":true,\"version\":1,\"role\":\"sender\",\"state\":\"%s\",\"interface\":\"%s\",\"interface_mode\":\"%s\",\"last_error\":%s,\"paired\":%s,\"peer\":\"%02x:%02x:%02x:%02x:%02x:%02x\",\"peer_id\":%s,\"device_id\":\"%s\",\"failover\":%s,\"dsd\":\"%s\",\"paths\":%s,\"receiver\":%s,\"dac\":%s,"
            "\"device_format\":\"%s\",\"rate\":%u,\"sender_mode\":\"%s\",\"io_running\":%s,\"playing\":%s,\"bit_perfect\":%s,"
            "\"wire_format\":\"%s\",\"max_packet\":%u,\"packets_per_cycle\":%u,\"generation\":%u,"
            "\"ppm\":%.2f,\"level_ms\":%.2f,\"buffer_ms\":%g,\"buffer_min_ms\":%g,\"cycle_us\":%u,\"cycle_setting_us\":%u,\"gaps\":%llu,\"late_cycles\":%llu,\"underruns\":%llu,\"packets\":%llu,"
            "\"overwrites\":%llu,\"late_io\":%llu,\"dropped\":%llu,\"player\":%s,\"rx_outputs\":%s,\"rx_waiting\":%s,\"group\":%s,\"rx\":",
            stname[c.st], pin >= 0 ? c.ifs[pin].name : "", c.mode_auto ? "auto" : c.mode_name, le, c.pr.paired ? "true" : "false", c.pr.mac[0], c.pr.mac[1], c.pr.mac[2], c.pr.mac[3],
            c.pr.mac[4], c.pr.mac[5], pid, mine, c.failover ? "true" : "false", dsd_names[c.dsd_mode], paths, b, a, phys_name(phys), rate, sender_modes[atomic_load(&smode)],
            plugin_io_running() ? "true" : "false", play_active() ? "true" : "false",
            atomic_load(&s->bit_perfect) && phys != ETA_SHM_PHYS_F32 ? "true" : "false",
            live ? wire_name(c.sp.wire) : "", live ? c.max_packet : 0, live ? c.sp.ppc : 0, live ? c.sp.gen : 0,
            atomic_load(&s->rate_offset_ppb) / 1000.0, level, (c.buffer_us ? c.buffer_us : ETA_TARGET_MS * 1000) / 1000.0, group_min_us() / 1000.0,
            live ? c.sp.cycle_us : (c.cycle_fallback ? ETA_CYCLE_US : c.cycle_us), c.cycle_us, (unsigned long long)atomic_load(&W.gaps),
            (unsigned long long)atomic_load(&W.late_cycles), (unsigned long long)atomic_load(&W.underruns),
            (unsigned long long)atomic_load(&W.packets), (unsigned long long)atomic_load(&s->overwrites),
            (unsigned long long)atomic_load(&s->late_io), (unsigned long long)c.dropped, player, rxo, rxw, grs);
        free(grs);
        if (n < 0 || (size_t)n >= cap) { free(o); return; }
        if (c.rx.have)
            n += snprintf(o + n, cap - (size_t)n,
                "{\"state\":%u,\"output_running\":%s,\"played_pos\":%llu,\"output_delay\":%u,\"ring_level\":%u,"
                "\"gaps\":%u,\"late\":%u,\"too_far\":%u,\"underruns\":%u,\"sw_timestamps\":%u,\"wrong_generation\":%u,"
                "\"arrival_us\":[%u,%u,%u,%u],\"write_us\":[%u,%u,%u,%u]}}",
                c.rx.state, c.rx.running ? "true" : "false", (unsigned long long)c.rx.played, c.rx.delay, c.rx.ring,
                c.rx.counters[0], c.rx.counters[1], c.rx.counters[2], c.rx.counters[3], c.rx.counters[4], c.rx.counters[5],
                c.rx.arr[0], c.rx.arr[1], c.rx.arr[2], c.rx.arr[3], c.rx.wr[0], c.rx.wr[1], c.rx.wr[2], c.rx.wr[3]);
        else
            n += snprintf(o + n, cap - (size_t)n, "null}");
        if ((size_t)n >= cap) { free(o); return; }
        out = o;
    });
    return out;
}

char *control_histo_csv(void)
{
    eta_histo_snap h;
    eta_histo_snapshot(&W.send_h, &h);
    size_t cap = 16 + (ETA_HISTO_BUCKETS + 1) * 24;
    char *o = malloc(cap);
    if (!o) return NULL;
    size_t n = (size_t)snprintf(o, cap, "send_spacing_us,count\n");
    for (int i = 0; i <= ETA_HISTO_BUCKETS; i++)
        if (h.count[i]) n += (size_t)snprintf(o + n, cap - n, i < ETA_HISTO_BUCKETS ? "%d,%u\n" : ">=%d,%u\n", i * ETA_HISTO_US, h.count[i]);
    return o;
}
