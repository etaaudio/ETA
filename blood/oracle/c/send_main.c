/* eta-send: Linux test sender (design item 32). SPDX-License-Identifier: MIT
 *
 * Plays the Mac's part so eta-rx can be built and tested on Linux alone:
 * the SPEC 12.1 state machine, the 500 µs cycle, and the clock loop, on a
 * local timeline instead of the plug-in's. One thread: each cycle sends its
 * audio, then drains control packets and runs timers.
 *
 * ponytail: pairing lives in memory only (a test tool restarts fresh), and an
 * error a real sender would recover from by choosing again exits instead.
 * DSD and DoP sources come with M6. */
#include "send_net_tx.h"
#include "send_switch.h"
#include "eta_clock.h"
#include "eta_proto.h"
#include "eta_testsignal.h"
#include "eta_timeline.h"
#include "eta_tuning.h"
#include "eta_format.h"
#include <ctype.h>
#include <errno.h>
#include <getopt.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32   /* windows/: Winsock UDP, waitable timers, WASAPI loopback */
#include "win_plat.h"
#include "source_wasapi.h"
#include "send_source_drv.h"
void net_win_list_interfaces(void);
#else
#include "eta_conf.h"
#include <sched.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __linux__   /* the ETA loopback card (snd-aloop) behind --driver */
#include "send_source_drv.h"
#include <time.h>
#define Sleep(ms) nanosleep(&(struct timespec){ (ms) / 1000, (long)((ms) % 1000) * 1000000 }, NULL)
#define HOST "Linux"
#define RATE_HINT "play another rate to the eta device"
#elif !defined(ETA_SEND_HOST)
#define HOST "Windows"
#define RATE_HINT "choose another format for ETA in Sound settings"
#endif
/* ETA_SEND_HOST: another program includes this file and brings its own source behind --driver (BAE Sender does).
 * Before the include it defines HOST and RATE_HINT, and declares source_drv.h's calls, host_name(), host_heard()
 * (was there sound in the last drv_read?) and host_state_dir(). */
#if defined(_WIN32) || defined(__linux__) || defined(ETA_SEND_HOST)
#define HAVE_DRV 1
#include "eta_decode.h"
#include "send_player.h"   /* the file player and the status socket: Linux and Windows */
#include "send_status.h"
#include "send_songs.h"
#include "send_up.h"
#ifdef ETA_SEND_UPDATES
#include "send_updates.h"
#endif
#else
#define HAVE_DRV 0
#endif
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#endif

#define MS 1000000ull
#define SONGS_ROUND_NS (4 * MS)   /* a stream of songs sent ahead: between two looks at what is due */
#define IDLE_TICK_NS (20 * MS)   /* no stream: enough for the socket, HELLO, the receivers' replies and new sound */
#define STANDBY_TICK_NS (100 * MS)   /* standby: nothing to start, just the socket and the receivers' replies */
enum { MODE_NORMAL, MODE_PRIORITY, MODE_STANDBY };   /* `sender`; normal first: the zeroed default */
enum st { DISCOVERING, READY, PROBING, OPENING, STREAMING, CLOSING, FAULT };
static const char *const stname[] = { "DISCOVERING", "READY", "PROBING", "OPENING", "STREAMING", "CLOSING", "FAULT" };

static struct {
    const char *iface, *file;
    eta_format fmt;
    uint32_t rate, max_packet;   /* max_packet 0 = interface MTU */
    uint32_t cycle_us;           /* --cycle (SPEC 1.6): 125..4000 us, default 500; the stream's own is cycle_us() */
    uint32_t cycle_set;          /* the chosen cycle; cycle_us is another while ETA's defaults are tried (SPEC 11.7) */
    int dsd;                     /* DSD files: 0 auto (native if the DAC lists it, else PCM), 1 native, 2 DoP, 3 PCM */
    int dither;                  /* 0 auto (only what we change: DSD made into PCM, crossfeed), 1 on (also for float sound), 2 off */
    char feed[40];               /* crossfeed: "" or off, or dB, Hz and us */
    double seconds;
    uint64_t seed;
    int binding;                 /* NET_RAW, or NET_UDP with --udp */
    const char *loopback;        /* Windows: capture this output (WASAPI loopback); format/rate from the device and DAC */
    bool driver;                 /* Windows: the ETA speaker driver; format/rate from the device and DAC */
    const char *device_id_file;  /* where our DEVICE_ID lives (SPEC 11.1); NULL = the per-user default */
    const char *status_socket;   /* --status-socket; NULL = status_default_path() */
    bool player_only;            /* --player: no other source; streams only what eta-tui plays */
    const char *receivers;       /* --receivers a,b (revision 1.9); NULL = the saved group, else one receiver */
} cfg = { .seed = 1, .cycle_us = ETA_CYCLE_US, .cycle_set = 0 };
#if HAVE_DRV
static const char *const dsd_names[4] = { "auto", "native", "dop", "pcm" };   /* cfg.dsd */
static const char *const dither_names[3] = { "auto", "on", "off" };   /* cfg.dither */
static eta_shape shape;   /* what is done to the sound on its way to the wire: dither, crossfeed */
static const char *const mode_names[3] = { "normal", "priority", "standby" };   /* s.mode */
#endif

/* One receiver the sender streams to (SPEC 11.4, revision 1.9: a group has several). Each
 * member runs its own SPEC 12.1 session; the group shares one source, one cycle and one clock. */
#define MAX_MEMBERS 8
typedef struct {
    char sel[65];                /* --receivers / `group`: a receiver NAME or DEVICE_ID hex; "" = whoever answers first */
    enum st st;
    bool paired, have_peer_epoch, pair_ok;
    epoch_watch ew;
    net_addr peer;
    uint16_t peer_epoch, gen;
    uint8_t peer_id[ETA_DEVID_LEN];   /* SPEC 11.1 */
    bool have_peer_id;           /* the receiver sent DEVICE_ID: recognise it by that, not by address */
    uint32_t caps_max_packet, max_packet, probe_size;   /* max_packet 0 = not agreed */
    bool only_500;               /* it refused another cycle: from before revision 1.6 (SPEC 9.1) */
    int tries;
    uint64_t timer, next_hello, last_status, retry_at;
    bool status_armed, busy_said;
    bool yielded;                /* it has had our audio, or another sender's took it: no TAKEOVER until ours starts anew */
    /* its stream */
    uint32_t ppc, cap_frames, seq;
    uint32_t rate; eta_format fmt;   /* what its OPEN said */
    uint64_t base;               /* group position at its OPEN_OK: its wire position 0 */
    uint64_t join_at;            /* when it got OPEN_OK */
    /* the receiver's view, from STATUS */
    uint8_t rstate;
    uint16_t rgen;               /* the stream it says it plays */
    uint32_t counters[6], underruns_seen;
    bool rx_running;
    bool have_lag;               /* revision 1.9: STATUS SYNC_LAG (SPEC 10.3) */
    int32_t lag_ns;
    uint32_t slips;
    uint64_t lag_at;
    eta_caps caps;               /* its last CAPS formats */
    eta_caps refused;            /* those its DAC didn't open with since (SPEC 9.1) */
    uint32_t block_us;   /* its USB block, CAPS BLOCK_US (SPEC 1.13); 0 = it doesn't say */
    bool block_auto;
    uint32_t block_most;   /* the largest it takes, us (BLOCK_MAX_US, SPEC 1.18) */
    uint64_t ahead_bytes;        /* CAPS AHEAD_BYTES (SPEC 10.4): what it can store; 0 = nothing */
    uint32_t buffer_us, buffer_min_us;   /* CAPS BUFFER_MS or BUFFER_US (SPEC 1.4, 1.12), and the smallest it can do; 0 = 50 ms */
    char rx_name[64], dac_name[64], last_error[96];
    struct { char id[65], name[41]; uint8_t flags; } rx_out[8];   /* CAPS OUTPUTS (SPEC 1.5): bit 0 in use, bit 1 leader (1.10) */
    int n_rx_out;
    struct { char id[2 * ETA_DEVID_LEN + 1], name[41]; } rx_wait[4];   /* senders waiting to pair, CAPS WAITING (revision 1.8) */
    int n_rx_wait;
    uint64_t gone_since;         /* SPEC 11.6: 0 while it answers */
    unsigned silent;             /* seconds it didn't while another member did */
    /* SPEC 11.8 */
    bool aut, told;              /* it joined by itself; and we said so */
    sync_watch w;
    fail_log f;
} member;

static member g[MAX_MEMBERS];
static int ng = 1;

static struct {
    net_tx net;
    FILE *src;
    uint16_t epoch, next_gen;
    bool finished;
    uint8_t my_id[ETA_DEVID_LEN];
    bool have_my_id;             /* ours is loaded */
    uint64_t next_hello, next_report, give_up, next_sync;
    /* the group stream: one source, one cycle, one clock */
    bool streaming;              /* the cycle runs */
    uint32_t cycle_us;           /* what the OPENs said: the same for all, and fixed until they end (SPEC 8.2) */
    int mode;                    /* `sender`: MODE_PRIORITY, MODE_NORMAL (the default) or MODE_STANDBY (no stream) */
    uint64_t first_ok;           /* a member's OPEN_OK while the group waits for the others (0 = none yet) */
    uint32_t cycles;             /* turns the send order (SPEC 11.4) */
    uint16_t bpf;
    uint64_t pos, limit;         /* group positions */
    uint64_t lead;               /* the wire positions run this far ahead of pos: a larger buffer at the receivers (SPEC 11.8) */
    uint32_t level_us;           /* the buffer this stream was started at, or grown to */
    uint64_t grown_at;           /* the leader's lag follows a growth slowly: until GROW_HOLD after it the others get hold_ns */
    int32_t hold_ns;
    uint64_t sent_ns;            /* when the frames before pos left */
    eta_ts ts;
    eta_lap cur, next;
    int64_t cur_ppb, saved_ppb;
    double saved_integral;
    eta_clock clk;
    int leader;                  /* the member whose DAC the clock follows; -1 = none streaming */
    /* our counters */
    uint64_t packets, late_cycles, dropped;
    eta_caps caps;               /* formats every member with a DAC lists, but for those they all refused: the group's choice */
    bool listed;                 /* they list any at all */
    bool reformat;               /* driver: Windows switched format; re-open */
    bool drv_playing, fmt_wait;  /* fmt_wait: driver plays a rate the DAC doesn't take */
    uint32_t drv_rate;           /* the driver's rate at the last look; 0: not known */
    uint64_t drv_check_at, drv_idle_since;
    /* switching between senders (SPEC 1.7), driver sources: */
    uint64_t last_sound;         /* when the source last had a non-zero sample (0 = not since it started) */
    uint64_t sound_since;        /* start of the current run of sound (gaps under 300 ms don't break it) */
    uint64_t peek_last;          /* between streams: the source read up to here, listening for sound */
    char last_error[96];         /* for the status socket */
    uint64_t next_publish;
    /* receivers that answered HELLO but aren't members, for `peers` and `group` */
    struct { char id[80], name[64]; uint64_t at, since, busy_at; net_addr addr; uint8_t devid[ETA_DEVID_LEN]; bool has_id, busy; } seen[16];
    int nseen;
    /* SPEC 11.5: another receiver in the place of one that is gone */
    unsigned lost_rounds;        /* HELLO rounds without ours */
    uint64_t lost_at;            /* SPEC 11.5: since when; 0 while it answers */
    known_rx known;              /* the receivers played to */
    known_rx out, failed;        /* SPEC 11.8, not joined again until chosen: taken out by hand (kept); fell out of sync (until a restart) */
    uint8_t cant[ETA_DEVID_LEN]; /* told last: this one didn't join, at this rate; 1: the playing one can't be followed */
    uint32_t cant_rate;
    bool wifi;                   /* our interface */
    int on_wifi;                 /* how the receiver was reached last: 0 cable, 1 Wi-Fi, -1 not known */
    char switched_from[64];      /* the receiver this one took the place of, for the apps */
    uint64_t switched_at;
    bool no_switch;              /* `autoswitch off`: stay with the chosen receiver, also when it is gone */
    gone_rx gone[GONE_MAX];      /* SPEC 11.6: switched off, not answering */
    uint64_t next_gone, next_ask;
    bool chosen;                 /* the user chose the receivers; else it is whoever answers first, also when sel names one since another joined */
    try_set trial;               /* SPEC 11.7 */
    char notice[96];             /* what we did about it, for the apps */
    uint64_t notice_at;
    /* the file player (player.c): the stream carries its audio, in this decoded format */
    bool playing;
    eta_phys pfmt;
#if HAVE_DRV
    /* songs sent ahead (SPEC 10.4): one receiver, the file player */
    bool ahead;                  /* `ahead on` */
    uint32_t ahead_ask;          /* frames the last OPEN asked for */
    songs_tx songs;
    uint64_t songs_wait;         /* READY since, not knowing yet where the DAC stopped */
    /* `interface auto` */
    bool if_auto;
    uint64_t if_heard, if_next, if_ask;   /* a receiver answered last; the next look; the cable was asked last */
    net_tx cable;                /* on Wi-Fi: is the receiver there? */
    char cable_name[80];
    bool cable_open;
    int cable_turn;
#endif
} s;

#if HAVE_DRV
/* The stream that runs, or ran last, is of songs sent ahead... */
static bool songs_streaming(void) { return s.streaming && s.songs.on; }
/* ...and where the DAC is, or stopped, isn't final yet. */
static bool songs_pending(void) { return s.songs.on && !s.songs.over; }

static void songs_end(uint64_t played)
{
    if (!songs_pending()) return;
    songs_over(&s.songs, played);
    player_songs_over(s.songs.heard_at);
    if (!s.ahead) songs_free(&s.songs);
    fprintf(stderr, "eta-send: songs ahead: the DAC stopped at %.1f s\n", (double)s.songs.heard_at / s.songs.rate);
}

/* Why songs can't be sent ahead now, or NULL (as the Mac says it). */
static const char *songs_not(void)
{
    if (ng > 1) return "several receivers play together";
    if (!g[0].ahead_bytes) return g[0].caps.n ? "the receiver can't store songs" : "no receiver";
    return NULL;
}
#else
static bool songs_streaming(void) { return false; }
#endif

#ifdef ETA_SEND_UPDATES
static update_run upd;   /* an update file on its way to the receiver (SPEC 7.5) */
static char rx_system[ETA_UPD_NAME], rx_version[ETA_UPD_VER];   /* from its CAPS, checked; empty: it can't be updated */
static bool rx_no_way_back;                                    /* its latest CAPS said so */
static other_run osw;                                          /* the receiver starts the other system on its card */
static char rx_other[ETA_UPD_NAME];                            /* which one it could start, by its latest CAPS; "": none */
static bool updating(void) { return update_active(&upd) || other_active(&osw); }
#else
static bool updating(void) { return false; }
#endif

static volatile sig_atomic_t stop;
static void on_signal(int sig) { (void)sig; stop = 1; }

static uint64_t mono(void)
{
#ifdef _WIN32
    return plat_mono_ns();
#endif
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

/* Sleep to just before t, then spin: wake-up jitter stays out of the cycle. */
static void wait_until(uint64_t t, bool spin)
{
#if defined(_WIN32)
    plat_sleep_until(t);   /* high-resolution waitable timer to just before t */
#elif defined(__APPLE__)   /* no clock_nanosleep: relative sleep, same early-wake margin */
    uint64_t now = mono();
    if (t > now + ETA_SEND_EARLY_WAKE_NS) {
        uint64_t d = t - ETA_SEND_EARLY_WAKE_NS - now;
        struct timespec ts = { (time_t)(d / 1000000000ull), (long)(d % 1000000000ull) };
        nanosleep(&ts, NULL);
    }
#else
    if (t > ETA_SEND_EARLY_WAKE_NS) {
        uint64_t w = t - ETA_SEND_EARLY_WAKE_NS;
        struct timespec ts = { (time_t)(w / 1000000000ull), (long)(w % 1000000000ull) };
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR && !stop) {}
    }
#endif
    while (spin && mono() < t) {}   /* idle: a little early is fine */
}

/* Best effort: steadier cycles. Without privileges it still runs. */
static void realtime(void)
{
#if defined(_WIN32)
    plat_realtime();
#elif defined(__APPLE__)   /* design: Pacing, step 1: Mach time-constraint policy for the 500 µs cycle */
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
#define TICKS(ns) ((uint32_t)((uint64_t)(ns) * tb.denom / tb.numer))
    thread_time_constraint_policy_data_t p = {
        .period = TICKS(ETA_CYCLE_NS), .computation = TICKS(100000), .constraint = TICKS(400000), .preemptible = 1,
    };
    kern_return_t k = thread_policy_set(mach_thread_self(), THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t)&p,
                                        THREAD_TIME_CONSTRAINT_POLICY_COUNT);
    if (k != KERN_SUCCESS) fprintf(stderr, "eta-send: warning: no time-constraint policy (%d)\n", k);
#else
    struct sched_param sp = { .sched_priority = 80 };
    if (mlockall(MCL_CURRENT | MCL_FUTURE) || sched_setscheduler(0, SCHED_FIFO, &sp))
        fprintf(stderr, "eta-send: warning: no real-time priority (%s); timing may be jittery\n", strerror(errno));
#endif
}

/* "eta-send" in a one-receiver setup, as before; "eta-send [Kitchen]" for a group member. */
static const char *who(const member *m)
{
    static char b[96];
    if (ng == 1) return "eta-send";
    snprintf(b, sizeof b, "eta-send [%.64s]", m->rx_name[0] ? m->rx_name : m->sel[0] ? m->sel : "?");
    return b;
}

/* SPEC 11.8: it joined by itself, and isn't all that is left: it never takes its receiver from another sender. */
static bool guest(const member *m) { return m->aut && ng > 1; }

/* SPEC 9.1: 500 us with a receiver that takes no other cycle, else the chosen one. A guest changes nobody's. */
static uint32_t next_cycle(void)
{
    for (int i = 0; i < ng; i++) if (g[i].only_500 && !guest(&g[i])) return ETA_CYCLE_US;
    return cfg.cycle_us;
}

/* The cycle in force, or the next stream's while none is open. */
static uint32_t cycle_us(void)
{
    for (int i = 0; i < ng; i++) if (g[i].st == OPENING || g[i].st == STREAMING) return s.cycle_us;
    return next_cycle();
}

/* It takes 500 us only, and the group plays at another cycle: it waits for the next stream. */
static bool sits_out(const member *m) { return m->only_500 && cycle_us() != ETA_CYCLE_US; }
static const char needs_500[] = "needs the 500 us cycle (older than revision 1.6)";

static void go(member *m, enum st n)
{
    if (n != m->st) fprintf(stderr, "%s: %s -> %s\n", who(m), stname[m->st], stname[n]);
    m->st = n;
    if (n != DISCOVERING && n != FAULT) s.lost_rounds = 0, s.lost_at = 0;
}

_Noreturn static void quit(int code, const char *why)
{
    fprintf(stderr, "eta-send: %s\n", why);
    exit(code);
}

/* One receiver, and it can't play: a command line's stream has nothing left to do and ends. The installed sender and the
 * player run on: the next song, or the receiver's next CAPS, may change it. */
static bool ends(void) { return ng == 1 && !cfg.driver && !cfg.player_only; }

/* ---- control packets out ---- */

static uint8_t cbuf[ETA_MAX_PACKET], abuf[ETA_MAX_PACKET], rbuf[ETA_MAX_PACKET + 64];
#define ADD(tag, p, n) eta_ctrl_add_tlv(cbuf, sizeof cbuf, (tag), (p), (n))

static void send_ctrl(const net_addr *dst)
{
    if (s.net.fd < 0) return;   /* the interface is gone */
    int r = net_tx_send(&s.net, dst, cbuf, (size_t)eta_ctrl_finish(cbuf));
    if (r < 0) fprintf(stderr, "eta-send: send failed: %s\n", strerror(-r));
}

static void send_hello(const net_addr *dst)
{
    char name[64] = { 0 };
#ifdef _WIN32
    if (plat_hostname(name, sizeof name - 1)) strcpy(name, "eta-send");
#elif defined(ETA_SEND_HOST)
    host_name(name, sizeof name);
#else
    if (gethostname(name, sizeof name - 1)) strcpy(name, "eta-send");
#endif
    uint8_t v = ETA_VERSION;
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_HELLO, s.epoch);
    ADD(ETA_TAG_VERSIONS, &v, 1);
    ADD(ETA_TAG_NAME, name, (uint8_t)strlen(name));
    if (s.have_my_id) ADD(ETA_TAG_DEVICE_ID, s.my_id, ETA_DEVID_LEN);
    uint8_t host[ETA_DEVID_LEN];
    if (eta_host_id(host) == 0) ADD(ETA_TAG_HOST_ID, host, ETA_DEVID_LEN);   /* revision 1.8: same computer, pairs by itself */
    send_ctrl(dst);
}

/* SPEC 8.3: a PROBE whose whole packet is exactly probe_size bytes. */
static void send_probe(member *m, uint64_t now)
{
    uint8_t v[2], pad[255] = { 0 };
    eta_put16(v, (uint16_t)m->probe_size);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_PROBE, s.epoch);
    ADD(ETA_TAG_PROBE_SIZE, v, 2);
    uint32_t left = m->probe_size - ETA_CTRL_HDR - 4;
    while (left) {   /* each PAD costs 2 + n bytes; never leave 1, which nothing can fill */
        uint32_t n = left - 2 > 255 ? 255 : left - 2;
        if (left - (n + 2) == 1) n--;
        ADD(ETA_TAG_PAD, pad, (uint8_t)n);
        left -= n + 2;
    }
    send_ctrl(&m->peer);
    m->timer = now + 200 * MS;
}

static void send_open(member *m, uint64_t now)
{
    uint8_t gg[2], f = (uint8_t)cfg.fmt, r[4], mp[2], ppc = (uint8_t)m->ppc, cy[2];
    eta_put16(gg, m->gen); eta_put32(r, cfg.rate); eta_put16(mp, (uint16_t)m->max_packet); eta_put16(cy, (uint16_t)s.cycle_us);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_OPEN, s.epoch);
    ADD(ETA_TAG_GENERATION, gg, 2);
    ADD(ETA_TAG_FORMAT, &f, 1);
    ADD(ETA_TAG_RATE, r, 4);
    ADD(ETA_TAG_MAX_PACKET, mp, 2);
    ADD(ETA_TAG_PACKETS_PER_CYCLE, &ppc, 1);
    ADD(ETA_TAG_CYCLE_US, cy, 2);
    if (!m->yielded && !guest(m)) ADD(ETA_TAG_TAKEOVER, NULL, 0);   /* new audio wins the receiver (SPEC 1.7) */
#if HAVE_DRV
    if (m->tries == 1) {   /* the same in every try of one OPEN */
        uint64_t most = s.ahead && s.playing && !songs_not() && songs_memory(&s.songs) ? m->ahead_bytes / s.bpf : 0;
        s.ahead_ask = most > UINT32_MAX ? UINT32_MAX : (uint32_t)most;
    }
    if (s.ahead_ask && ng == 1) {
        uint8_t v[4];
        eta_put32(v, s.ahead_ask);
        ADD(ETA_TAG_AHEAD_FRAMES, v, 4);
    }
#endif
    send_ctrl(&m->peer);
    m->timer = now + 200 * MS;
}

static void send_close(member *m, uint64_t now)
{
    uint8_t gg[2];
    eta_put16(gg, m->gen);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_CLOSE, s.epoch);
    ADD(ETA_TAG_GENERATION, gg, 2);
    send_ctrl(&m->peer);
    m->timer = now + 200 * MS;
}

/* Revision 1.9 (SPEC 10.3): a follower holds the leader's lag. */
static void send_sync(member *m, int32_t target_ns)
{
    uint8_t gg[2], t[4];
    eta_put16(gg, m->gen);
    eta_put32(t, (uint32_t)target_ns);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_SYNC, s.epoch);
    ADD(ETA_TAG_GENERATION, gg, 2);
    ADD(ETA_TAG_TARGET_LAG, t, 4);
    send_ctrl(&m->peer);
}

/* ---- the group ---- */

/* The clock follows the first member in the user's order that streams (SPEC 11.4). */
static int pick_leader(void)
{
    for (int i = 0; i < ng; i++) if (g[i].st == STREAMING) return i;
    return -1;
}

#if HAVE_DRV
/* The smallest level every paired receiver can do (revision 1.12). */
static uint32_t group_min_us(void)
{
    uint32_t us = 0;
    for (int i = 0; i < ng; i++) if (g[i].paired && g[i].buffer_min_us > us) us = g[i].buffer_min_us;
    return us ? us : ETA_BUFFER_MIN_MS * 1000;
}
#endif

/* SPEC 11.4: the leader holds the largest buffer level any member asked for; SPEC 11.8: at least GROUP_WIFI_US for a group
 * on Wi-Fi. One that joined by itself counts while it plays. */
static uint32_t group_buffer_us(void)
{
    uint32_t us = 0;
    int n = 0;
    for (int i = 0; i < ng; i++) {
        uint32_t b = g[i].buffer_us ? g[i].buffer_us : ETA_TARGET_MS * 1000;
        if (g[i].paired && (!g[i].aut || g[i].st == STREAMING) && b > us) us = b;
        n += g[i].st == STREAMING;
    }
    if (!us) us = ETA_TARGET_MS * 1000;
    return s.wifi && n > 1 && us < GROUP_WIFI_US ? GROUP_WIFI_US : us;
}

/* To the clock. A stream's buffer never shrinks while it plays (SPEC 11.8). */
static void set_level(void)
{
    uint32_t us = group_buffer_us();
    eta_clock_set_target_us(&s.clk, s.streaming && ng > 1 && s.level_us > us ? s.level_us : us);
}

static bool lists(const eta_caps *c, eta_format f, uint32_t rate)
{
    for (uint32_t i = 0; i < c->n; i++) if (c->e[i].format == f && c->e[i].rate == rate) return true;
    return false;
}

static bool takes(const member *m, eta_format f, uint32_t rate) { return lists(&m->caps, f, rate) && !lists(&m->refused, f, rate); }

/* Formats every member with a DAC lists (a group plays one stream format). One that joined by itself never lowers the
 * quality (SPEC 11.8): it counts only when no other is left. */
static void group_caps(void)
{
    bool first = true, chosen = false;
    eta_caps was = s.caps;
    s.caps.n = 0;
    for (int j = 0; j < 2 * ng && (j < ng || !chosen); j++) {
        int i = j % ng;
        const eta_caps *c = &g[i].caps;
        if (!g[i].paired || !c->n || g[i].aut != (j >= ng)) continue;
        chosen |= j < ng;
        if (first) { s.caps = *c; first = false; continue; }
        uint32_t k = 0;
        for (uint32_t a = 0; a < s.caps.n; a++)
            for (uint32_t b = 0; b < c->n; b++)
                if (s.caps.e[a].format == c->e[b].format && s.caps.e[a].rate == c->e[b].rate) { s.caps.e[k++] = s.caps.e[a]; break; }
        s.caps.n = k;
    }
#if defined(_WIN32) && !defined(ETA_SEND_HOST)
    if (cfg.driver) drv_takes(&s.caps);
#endif
    s.listed = s.caps.n > 0;
    uint32_t left = 0;   /* one that nobody's DAC opens with is no choice before a CAPS (SPEC 9.1) */
    for (uint32_t a = 0; a < s.caps.n; a++)
        for (int i = 0; i < ng; i++)
            if (g[i].paired && takes(&g[i], s.caps.e[a].format, s.caps.e[a].rate)) { s.caps.e[left++] = s.caps.e[a]; break; }
    s.caps.n = left;
#if HAVE_DRV
    bool same = was.n == s.caps.n;
    for (uint32_t i = 0; same && i < was.n; i++) same = was.e[i].format == s.caps.e[i].format && was.e[i].rate == s.caps.e[i].rate;
    if (!same) player_dsd_changed();   /* another DAC may take DSD, or not */
#else
    (void)was;
#endif
}

#if HAVE_DRV
/* The device's format; device_read() goes by the last look. */
static drv_format device_format(void)
{
    drv_format df = drv_get_format();
    s.drv_rate = df.known ? df.rate : 0;
    return df;
}
/* What the device plays, for the stream at cfg.rate: silence while it plays at another rate, until the stream is opened anew. */
static void device_read(uint8_t *out, uint32_t frames, uint32_t owed)
{
#ifndef ETA_SEND_HOST   /* BAE Sender fades out by itself, and keeps DSD's markers going */
    if (s.drv_rate != cfg.rate) { memset(out, 0, (size_t)frames * s.bpf); return; }
#endif
    drv_read(cfg.fmt, out, frames, owed);
}
static const char *state_path(const char *name);
static void unyield_all(void) { for (int i = 0; i < ng; i++) g[i].yielded = false; }
#endif

static void start_probe(member *m, uint64_t now)
{
    uint32_t sz = s.net.max_packet;   /* interface MTU; minus 48 on the UDP binding (SPEC 2.5) */
    if (cfg.max_packet && cfg.max_packet < sz) sz = cfg.max_packet;
    if (m->caps_max_packet < sz) sz = m->caps_max_packet;
    if (sz > ETA_MAX_PACKET) sz = ETA_MAX_PACKET;
    if (sz < ETA_MIN_PACKET) sz = ETA_MIN_PACKET;   /* the peer's MAX_PACKET is input: 24 would divide by zero */
    m->probe_size = sz;
    m->tries = 1;
    go(m, PROBING);
    send_probe(m, now);
}

static void start_open(member *m, uint64_t now)
{
    uint32_t payload = m->max_packet - ETA_AUDIO_HDR;
    s.cycle_us = cycle_us();
    m->ppc = eta_packets_per_cycle(cfg.rate, s.bpf, (uint16_t)payload, s.cycle_us);
    m->cap_frames = payload / s.bpf;
    m->rate = cfg.rate;
    m->fmt = cfg.fmt;
    if (m->ppc < 1 || m->ppc > 255) quit(1, "rate too high for this packet size (more than 255 packets per cycle)");
    m->gen = s.next_gen++;
    m->tries = 1;
    go(m, OPENING);
    send_open(m, now);
}

/* The cycle starts: every member that has answered OPEN starts at group position 0. */
static void start_group(uint64_t now)
{
    s.pos = 0;
#if HAVE_DRV
    shape.begun = false;
#endif
    s.sent_ns = now;
    eta_clock_init(&s.clk, cfg.rate, s.saved_ppb, s.saved_integral);
    eta_lap_init(&s.cur, now, cfg.rate * ETA_MAC_RING_MS / 1000, cfg.rate, (eta_timebase){ 1, 1 });
    s.cur_ppb = s.clk.ppb;
    s.next = s.cur;
    eta_lap_next(&s.next, s.cur_ppb);
    s.next_report = now + 1000 * MS;
    s.streaming = true;
    s.first_ok = 0;
    s.leader = pick_leader();
    for (int i = 0; i < ng; i++) {
        if (g[i].st == STREAMING) g[i].base = 0;
        g[i].w.good = g[i].w.bad = 0;   /* how long it has been in sync, or out of it, counts from here */
    }
    s.grown_at = 0;
    s.level_us = group_buffer_us();
    /* the leader starts at its own level: a larger one begins as silence, before the first sound */
    uint32_t own = s.leader >= 0 && g[s.leader].buffer_us ? g[s.leader].buffer_us : ETA_TARGET_MS * 1000;
    s.lead = ng > 1 && s.level_us > own + GROW_MIN_US ? (uint64_t)cfg.rate * s.level_us / 1000000 : 0;
    set_level();
}

#if HAVE_DRV
static void say(uint64_t now, const char *text);
#endif

/* OPEN_OK: the member's stream starts at the group's present (SPEC 11.4). ahead: the frames it lets us send ahead, or 0. */
static void member_streams(member *m, uint32_t ahead, uint64_t now)
{
    (void)ahead;
#if HAVE_DRV
    if (m->have_peer_id) {
        known_use(&s.known, m->peer_id, ng == 1, state_path("known"));   /* SPEC 11.5 */
        known_del(&s.out, m->peer_id, state_path("taken_out"));   /* SPEC 11.8: chosen again, else it wouldn't play */
        known_del(&s.failed, m->peer_id, NULL);
    }
#endif
    m->seq = 0;
    m->base = s.pos + s.lead;
    m->underruns_seen = 0;
    m->busy_said = false;
    m->last_error[0] = 0;
    m->yielded = false;   /* we hold the receiver again */
    m->have_lag = false;
    m->join_at = now;
    fprintf(stderr, "%s: streaming generation %u: %u packets/cycle, max_packet %u%s\n", who(m), m->gen, m->ppc, m->max_packet,
            s.streaming ? ", joining the group" : "");
    if (s.streaming) fprintf(stderr, "%s: joining the group at frame %llu\n", who(m), (unsigned long long)m->base);
    go(m, STREAMING);
    if (!s.streaming && !s.first_ok) s.first_ok = now;
#if HAVE_DRV
    if (ahead > s.ahead_ask) ahead = s.ahead_ask;
    if (ng == 1 || !s.streaming) s.songs.on = false;   /* a new stream, a group's too: live, unless it is opened as one of songs here */
    if (!s.ahead && !ahead && !s.songs.on) songs_free(&s.songs);
    if (ng == 1 && ahead) {
        songs_open(&s.songs, m->gen, s.pfmt, cfg.fmt, cfg.rate, m->cap_frames, ahead, now);
        s.songs_wait = 0;
        player_songs_begin(s.pfmt, cfg.rate);
        fprintf(stderr, "eta-send: songs ahead: up to %.0f s stored at the receiver\n", (double)ahead / cfg.rate);
    }
#endif
#if HAVE_DRV
    if (m->aut && !m->told) {   /* SPEC 11.8 */
        char t[96];
        m->told = true;
        snprintf(t, sizeof t, group_buffer_us() > s.level_us + GROW_MIN_US ? "%.40s joined; the buffer is %g ms until a pause" : "%.40s joined",
                 m->rx_name, group_buffer_us() / 1000.0);
        say(now, t);
    }
#endif
}

/* Stop the cycle, keeping the clock's offset for the next stream. close: CLOSE every member streaming. */
static void stop_group(uint64_t now, bool close)
{
    if (s.streaming && !songs_streaming()) eta_clock_save(&s.clk, &s.saved_ppb, &s.saved_integral);
    s.streaming = false;
    s.first_ok = 0;
    s.leader = -1;
    for (int i = 0; i < ng; i++) {
        member *m = &g[i];
        if (m->st != STREAMING) continue;
        if (close) {
            m->tries = 1;
            go(m, CLOSING);
            send_close(m, now);
        } else {
            go(m, READY);
        }
    }
}

/* One member leaves the stream (an error, a lost link, a restart); the others play on. Its next OPEN goes on with the same
 * audio, so without TAKEOVER: who has the receiver by then keeps it (SPEC 11). */
static void member_stop(member *m, uint64_t now, enum st next)
{
    (void)now;
    m->yielded = true;
    go(m, next);
    if (!s.streaming) return;
    int l = pick_leader();
    if (l < 0) {   /* nobody left to play to */
        if (!songs_streaming()) eta_clock_save(&s.clk, &s.saved_ppb, &s.saved_integral);
        s.streaming = false;
        s.leader = -1;
    } else if (l != s.leader) {
        fprintf(stderr, "eta-send: %s now leads the group's clock\n", g[l].rx_name[0] ? g[l].rx_name : "the next receiver");
        s.leader = l;
        s.grown_at = 0;
        set_level();
    }
}

#if HAVE_DRV
#define SILENCE_RELEASE_NS (5000 * MS)   /* SPEC 11: only digital silence this long: give the receiver back */
#define QUIET_ANEW_NS      (2000 * MS)   /* sound after this much silence is new audio (TAKEOVER again) */
#define TAKEOVER_SOUND_NS  (1500 * MS)   /* take a playing receiver only for this much sound: not a notification ping */

static void heard(uint64_t now)
{
    if (!s.last_sound || now - s.last_sound > 300 * MS) s.sound_since = now;
    s.last_sound = now;
}

static bool has_sound(const uint8_t *p, size_t n)
{
#ifdef ETA_SEND_HOST
    (void)p; (void)n;
    return host_heard();
#else
    for (size_t i = 0; i < n; i++) if (p[i]) return true;
    return false;
#endif
}

/* Between streams: read what the source played since the last call and note any sound.
 * ponytail: reads (and so drops) it; the stream that opens starts at the source's present anyway. */
static void listen_source(uint64_t now)
{
    static uint8_t buf[4096 * 8];
    if (!s.peek_last || now - s.peek_last > 200 * MS) {
        /* not listened (no receiver answered): that isn't quiet, so the same music isn't new audio after it */
        if (s.last_sound && s.last_sound + QUIET_ANEW_NS > s.peek_last && now - s.last_sound > 301 * MS) s.last_sound = now - 301 * MS;
        s.peek_last = now;
        return;
    }
    uint32_t f = (uint32_t)((now - s.peek_last) * cfg.rate / 1000000000ull);
    if (!f) return;
    s.peek_last += (uint64_t)f * 1000000000ull / cfg.rate;
    while (f) {
        uint32_t k = f < 4096 ? f : 4096;
        device_read(buf, k, f - k);
        if (has_sound(buf, (size_t)k * s.bpf)) heard(now);
        f -= k;
    }
}
#endif

/* One cycle: the frames due by the timeline, read once from the source, then split over
 * each member's packets. Members take turns going first, and their packets interleave, so
 * no member's cycle-start packet is always later than another's (SPEC 11.4). */
static void send_cycle(uint64_t now)
{
    static uint8_t gbuf[255 * ETA_MAX_PACKET];   /* one cycle at most: 255 packets */
#if HAVE_DRV
    static uint8_t pbuf[255 * ETA_MAX_PACKET];
#endif
    int64_t ppb = eta_clock_tick(&s.clk, now);
    while (now >= s.next.host) {   /* a new lap takes the current offset */
        s.cur = s.next;
        s.cur_ppb = ppb;
        eta_lap_next(&s.next, s.cur_ppb);
    }
#if HAVE_DRV
    if (cfg.driver) drv_set_ppb(s.cur_ppb);   /* Windows plays at the DAC's pace: the ring level holds */
#endif
    eta_anchor_val a = { s.cur.sample, s.cur.host, s.cur_ppb };
    int64_t due = eta_target_pos(&a, now, cfg.rate, &s.cur.tb) - (int64_t)s.pos;
    if (due < 0) due = 0;
    if (s.limit && due > (int64_t)(s.limit - s.pos)) due = (int64_t)(s.limit - s.pos);
#if HAVE_DRV
    int64_t all = due;
#endif
    for (int i = 0; i < ng; i++)   /* what every member can carry this cycle; the rest waits for the next */
        if (g[i].st == STREAMING && due > (int64_t)g[i].ppc * g[i].cap_frames) due = (int64_t)g[i].ppc * g[i].cap_frames;
    uint32_t f = (uint32_t)due;
#if HAVE_DRV
    uint32_t owed = (uint32_t)(all - due > cfg.rate ? cfg.rate : all - due);   /* after a late wake-up: the backlog the next cycles send */
#endif
    bool eof = false;
    if (!f) {
#if HAVE_DRV
    } else if (s.playing) {   /* decoded samples in their own format; the wire's is at least as wide */
        uint32_t got = player_read(pbuf, f);
        if (got < f) { f = got; eof = true; }   /* the queue's end or a format change: timers() re-opens or closes */
        if (f && eta_shape_run(&shape, s.pfmt, cfg.fmt, cfg.rate, pbuf, gbuf, f)) f = 0;
#endif
    } else if (s.src) {
        size_t got = fread(gbuf, s.bpf, f, s.src);
        if (got < f) { f = (uint32_t)got; eof = true; }
#ifdef _WIN32
    } else if (cfg.loopback) {
        loop_read(cfg.fmt, gbuf, f);
#endif
#if HAVE_DRV
    } else if (cfg.driver) {
        device_read(gbuf, f, owed);
        if (has_sound(gbuf, (size_t)f * s.bpf)) heard(now);
#endif
    } else {
        eta_ts_fill(&s.ts, cfg.fmt, s.pos, f, gbuf);
    }

    uint32_t n[MAX_MEMBERS][255], off[MAX_MEMBERS] = { 0 }, most = 0;
    for (int i = 0; i < ng; i++)
        if (g[i].st == STREAMING) {
            eta_split(f, g[i].ppc, g[i].cap_frames, n[i]);
            if (g[i].ppc > most) most = g[i].ppc;
        }
    for (uint32_t p = 0; p < most; p++)
        for (int k = 0; k < ng; k++) {
            int i = (int)((s.cycles + (uint32_t)k) % (uint32_t)ng);
            member *m = &g[i];
            if (m->st != STREAMING || p >= m->ppc) continue;
            uint32_t fr = n[i][p];
            memcpy(abuf + ETA_AUDIO_HDR, gbuf + (size_t)off[i] * s.bpf, (size_t)fr * s.bpf);
            eta_audio_hdr h = { m->gen, (uint16_t)fr, m->seq++, p == 0 ? ETA_F_CYCLE_START : 0, s.pos + s.lead - m->base + off[i] };
            eta_audio_hdr_write(abuf, &h);
            int r = net_tx_send(&s.net, &m->peer, abuf, ETA_AUDIO_HDR + (size_t)fr * s.bpf);
            if (r < 0) fprintf(stderr, "%s: audio send failed: %s\n", who(m), strerror(-r));
            off[i] += fr;
            s.packets++;
        }
    s.cycles++;
    s.pos += f;
    s.sent_ns = now;
    if ((eof && !s.playing) || (s.limit && s.pos >= s.limit) || stop) {
        s.finished = true;
        stop_group(now, true);
    }
}

#if HAVE_DRV
/* One round of a stream of songs sent ahead: decode, and send what is due. The receiver's DAC keeps the time. */
static void songs_send(uint64_t now)
{
    static uint8_t pbuf[8192 * 8];
    songs_tx *a = &s.songs;
    if (stop || (s.limit && a->end >= s.limit && songs_played_out(a))) { s.finished = true; stop_group(now, true); return; }
    if (a->over) return;
    uint32_t room = songs_room(a), rate;
    if (s.limit && room > s.limit - a->end) room = (uint32_t)(s.limit - a->end);
    eta_phys ph;
    while (room && player_want(&ph, &rate) && ph == a->phys && rate == a->rate) {   /* another format waits until this stream has played */
        uint32_t k = room < 8192 ? room : 8192, got = player_read(pbuf, k);
        songs_put(a, &shape, pbuf, got);
        room -= got;
        if (got < k) break;
    }
    songs_round(a, now);
    for (size_t n; (n = songs_packet(a, abuf, now)); s.packets++) {
        int r = net_tx_send(&s.net, &g[0].peer, abuf, n);
        if (r < 0) { fprintf(stderr, "eta-send: audio send failed: %s\n", strerror(-r)); break; }   /* it is asked for again */
    }
}
#endif

/* ---- control packets in ---- */

/* Last value of each tag; list tags (VERSIONS, FORMATS) and WAITING (revision 1.8) joined (SPEC 6.2). */
typedef struct {
    const uint8_t *v[256];
    uint8_t n[256];
    uint8_t list[4][1280];
    size_t nlist[4];
} tlvs;

static int parse(const uint8_t *b, size_t len, tlvs *t)
{
    memset(t->v, 0, sizeof t->v);
    memset(t->n, 0, sizeof t->n);   /* not in 2.8.1: see shim_send.c */
    t->nlist[0] = t->nlist[1] = t->nlist[2] = t->nlist[3] = 0;
    size_t off = ETA_CTRL_HDR;
    uint8_t tag, vlen;
    const uint8_t *val;
    int r;
    while ((r = eta_ctrl_next_tlv(b, len, &off, &tag, &val, &vlen)) > 0) {
        t->v[tag] = val;
        t->n[tag] = vlen;
        int li = tag == ETA_TAG_VERSIONS ? 0 : tag == ETA_TAG_FORMATS ? 1 : tag == ETA_TAG_WAITING ? 2 : tag == ETA_TAG_OUTPUTS ? 3 : -1;
        if (li >= 0 && t->nlist[li] + vlen <= sizeof t->list[li]) {
            memcpy(t->list[li] + t->nlist[li], val, vlen);
            t->nlist[li] += vlen;
        }
    }
    return r;
}

/* Present with exactly this length (0 = any length). */
static bool has(const tlvs *t, uint8_t tag, uint8_t len) { return t->v[tag] && (!len || t->n[tag] == len); }

static const char *fmt_name(uint8_t f)
{
    switch (f) {
    case ETA_FMT_S16_LE: return "S16_LE";       case ETA_FMT_S24_3LE: return "S24_3LE";
    case ETA_FMT_S24_LE: return "S24_LE";       case ETA_FMT_S32_LE: return "S32_LE";
    case ETA_FMT_DSD_U32_BE: return "DSD_U32_BE"; case ETA_FMT_DSD_U32_LE: return "DSD_U32_LE";
    default: return "?";
    }
}

/* A changed epoch means the receiver restarted: version and max_packet are void. */
static bool new_epoch(member *m, uint16_t epoch)
{
    bool changed = m->have_peer_epoch && epoch != m->peer_epoch;
    uint16_t was = m->peer_epoch;
    m->have_peer_epoch = true;
    m->peer_epoch = epoch;
    if (changed) {
        fprintf(stderr, "%s: receiver restarted (new epoch)\n", who(m));
        epoch_changed(&m->ew, was);
        m->max_packet = 0;
        m->only_500 = false;   /* it may have been updated */
#if HAVE_DRV
        if (m == &g[0]) songs_end(SONGS_LAST);
#endif
    }
    return changed;
}

/* The format to send, chosen from the formats every member lists (driver and loopback sources). */
static void choose_format(void)
{
    if (!(cfg.loopback || cfg.driver) || !s.listed || s.playing || s.streaming) return;
#if HAVE_DRV
    eta_phys ph = cfg.driver ? device_format().phys : ETA_PHYS_F32;   /* loopback: a float mix */
    if (cfg.driver) {   /* the device's format now, not the one at startup */
        drv_format df = device_format();
        if (df.known) cfg.rate = df.rate;
    }
#else
    eta_phys ph = ETA_PHYS_F32;
#endif
    eta_format w = eta_choose_wire(ph, cfg.rate, &s.caps);
    s.fmt_wait = !w && cfg.driver;
    if (s.fmt_wait) {   /* driver: Windows may switch format any time; wait for one the DAC takes */
        fprintf(stderr, "eta-send: the DAC%s doesn't take %u Hz; waiting for " HOST " to play at a rate it lists\n", ng > 1 ? "s" : "", cfg.rate);
    } else if (!w) {
        fprintf(stderr, "eta-send: the DAC%s don't take %u Hz. Set the Windows output to a rate listed:", ng > 1 ? "s" : "", cfg.rate);
        for (uint32_t i = 0; i < s.caps.n; i++) fprintf(stderr, " %s@%u", fmt_name(s.caps.e[i].format), s.caps.e[i].rate);
        quit(1, "");
    } else {
        if (w != cfg.fmt) fprintf(stderr, "eta-send: sending as %s at %u Hz\n", fmt_name((uint8_t)w), cfg.rate);
        cfg.fmt = w;
        s.bpf = eta_bytes_per_frame(w);
    }
}

/* Whether each member takes the format we send; one that doesn't sits out (alone, we stop if it doesn't list it). */
static void check_members(uint64_t now)
{
    for (int i = 0; i < ng; i++) {
        member *m = &g[i];
        if (!m->paired) continue;
        bool was = m->pair_ok;
        m->pair_ok = !s.fmt_wait && takes(m, cfg.fmt, cfg.rate);
        if (!lists(&m->caps, cfg.fmt, cfg.rate) && m->caps.n && !s.fmt_wait && !s.playing && !cfg.player_only) {
            fprintf(stderr, "%s: receiver doesn't list %s at %u Hz. It lists:", who(m), fmt_name((uint8_t)cfg.fmt), cfg.rate);
            for (uint32_t k = 0; k < m->caps.n; k++) fprintf(stderr, " %s@%u", fmt_name(m->caps.e[k].format), m->caps.e[k].rate);
            if (ends()) quit(1, "");
            fprintf(stderr, "; it sits this stream out\n");
            snprintf(m->last_error, sizeof m->last_error, "doesn't list %s at %u Hz", fmt_name((uint8_t)cfg.fmt), cfg.rate);
        }
        if (was && !m->pair_ok && m->st == STREAMING) member_stop(m, now, READY);
    }
}

/* Revision 1.9: does a CAPS answer this member's selector (its NAME, or its DEVICE_ID in hex)? */
static bool selected(const member *m, const tlvs *t)
{
    if (!m->sel[0]) return true;
    if (has(t, ETA_TAG_NAME, 0) && strlen(m->sel) == t->n[ETA_TAG_NAME] && !memcmp(m->sel, t->v[ETA_TAG_NAME], t->n[ETA_TAG_NAME])) return true;
    if (!has(t, ETA_TAG_DEVICE_ID, ETA_DEVID_LEN)) return false;
    char hex[2 * ETA_DEVID_LEN + 1];
    eta_devid_hex(t->v[ETA_TAG_DEVICE_ID], hex);
    size_t k = strlen(m->sel);
    if (k < 8) return false;   /* an id prefix: 8 hex digits at least */
    for (size_t i = 0; i < k; i++) if (tolower((unsigned char)m->sel[i]) != hex[i]) return false;
    return true;
}

/* Does a selector (a NAME, or 8+ hex digits of a DEVICE_ID) name this receiver? */
static bool names(const char *sel, const char *name, const uint8_t *id)
{
    if (!sel[0]) return false;
    if (!strcmp(sel, name)) return true;
    char hex[2 * ETA_DEVID_LEN + 1];
    size_t k = strlen(sel);
    if (!id || k < 8 || k >= sizeof hex) return false;
    eta_devid_hex(id, hex);
    for (size_t i = 0; i < k; i++) if (tolower((unsigned char)sel[i]) != hex[i]) return false;
    return true;
}

/* It answers: off the "not answering" list, where one that had never answered is under the name it was chosen by. */
static void back(const char *name, const uint8_t *id)
{
    if (id) gone_del(s.gone, id);
    for (int i = 0; i < GONE_MAX; i++) if (s.gone[i].at && !gone_known(&s.gone[i]) && names(s.gone[i].name, name, id)) s.gone[i].at = 0;
}

/* A receiver that answered but isn't a member, for `peers` and `group` (docs/status-socket.md). */
static void note_seen(const tlvs *t, const net_addr *src, uint64_t now)
{
    char id[80], nm[64];
    if (has(t, ETA_TAG_DEVICE_ID, ETA_DEVID_LEN)) eta_devid_hex(t->v[ETA_TAG_DEVICE_ID], id);
    else net_addr_str(src, id, sizeof id);
    snprintf(nm, sizeof nm, "%.*s", has(t, ETA_TAG_NAME, 0) ? t->n[ETA_TAG_NAME] : 0, has(t, ETA_TAG_NAME, 0) ? (const char *)t->v[ETA_TAG_NAME] : "");
    back(nm, has(t, ETA_TAG_DEVICE_ID, ETA_DEVID_LEN) ? t->v[ETA_TAG_DEVICE_ID] : NULL);   /* available, off */
    int i = 0;
    while (i < s.nseen && strcmp(s.seen[i].id, id)) i++;
    if (i == s.nseen) {
        if (s.nseen == (int)(sizeof s.seen / sizeof s.seen[0])) i = s.nseen - 1;
        else s.nseen++;
        s.seen[i].at = s.seen[i].busy_at = 0;
    }
    snprintf(s.seen[i].id, sizeof s.seen[i].id, "%s", id);
    snprintf(s.seen[i].name, sizeof s.seen[i].name, "%s", nm);
    if (now - s.seen[i].at > SWITCH_LAPSE) s.seen[i].since = now;
    s.seen[i].at = now;
    s.seen[i].addr = *src;
    s.seen[i].has_id = has(t, ETA_TAG_DEVICE_ID, ETA_DEVID_LEN);
    if (s.seen[i].has_id) memcpy(s.seen[i].devid, t->v[ETA_TAG_DEVICE_ID], ETA_DEVID_LEN);
    s.seen[i].busy = has(t, ETA_TAG_STATE, 1) && t->v[ETA_TAG_STATE][0] == ETA_ST_STREAMING;
    if (s.seen[i].busy) s.seen[i].busy_at = now;
}

static void on_caps(member *m, const tlvs *t, const net_addr *src, uint16_t epoch, uint64_t now)
{
    if (!memchr(t->list[0], ETA_VERSION, t->nlist[0])) return;
    bool has_id = has(t, ETA_TAG_DEVICE_ID, ETA_DEVID_LEN);
    if (!m->paired) {
        char a[80], hex[48] = "none (1.2: matched by address)";
        m->peer = *src;
        m->paired = true;
        m->have_peer_id = m->only_500 = false;
        try_anew(&s.trial, ng == 1, &cfg.cycle_us);
        if (s.on_wifi == 1) s.on_wifi = -1;   /* a new receiver: it needs the sizes for Wi-Fi too */
        if (has_id) eta_devid_hex(t->v[ETA_TAG_DEVICE_ID], hex);
        fprintf(stderr, "eta-send: paired with %s \"%.*s\", device %s\n", net_addr_str(src, a, sizeof a),
                t->n[ETA_TAG_NAME], (const char *)t->v[ETA_TAG_NAME], hex);
    }
    if (has_id && !m->have_peer_id) {   /* from pairing, or a 1.2 receiver upgraded at the same address */
        memcpy(m->peer_id, t->v[ETA_TAG_DEVICE_ID], ETA_DEVID_LEN);
        m->have_peer_id = true;
    }
    snprintf(m->rx_name, sizeof m->rx_name, "%.*s", t->n[ETA_TAG_NAME], t->v[ETA_TAG_NAME] ? (const char *)t->v[ETA_TAG_NAME] : "");
    snprintf(m->dac_name, sizeof m->dac_name, "%.*s", t->n[ETA_TAG_DAC_NAME], t->v[ETA_TAG_DAC_NAME] ? (const char *)t->v[ETA_TAG_DAC_NAME] : "");
    back(m->rx_name, has_id ? t->v[ETA_TAG_DEVICE_ID] : NULL);
    m->last_error[0] = s.last_error[0] = 0;
    bool restarted = new_epoch(m, epoch);
    m->caps_max_packet = eta_get16(t->v[ETA_TAG_MAX_PACKET]);
    m->buffer_us = eta_buffer_caps(t->v[ETA_TAG_BUFFER_MS], t->n[ETA_TAG_BUFFER_MS], t->v[ETA_TAG_BUFFER_US], t->n[ETA_TAG_BUFFER_US], &m->buffer_min_us);
    const uint8_t *bl = t->n[ETA_TAG_BLOCK_US] == 8 ? t->v[ETA_TAG_BLOCK_US] : NULL;   /* revision 1.13 */
    m->block_us = bl ? eta_get32(bl) : 0;
    m->block_auto = bl && !eta_get32(bl + 4);
    m->block_most = !bl ? 0 : t->n[ETA_TAG_BLOCK_MAX_US] == 4 ? eta_get32(t->v[ETA_TAG_BLOCK_MAX_US]) : 2000;
    m->ahead_bytes = has(t, ETA_TAG_AHEAD_BYTES, 8) ? eta_get64(t->v[ETA_TAG_AHEAD_BYTES]) : 0;
    set_level();   /* SPEC 10.2, 11.4: aim for the largest level asked */
    m->n_rx_wait = 0;   /* revision 1.8: senders waiting to pair, for ETA Player's Allow (`rx pair <id>`) */
    for (size_t i = 0; i + ETA_DEVID_LEN + 1 <= t->nlist[2] && m->n_rx_wait < 4;) {
        size_t nl = t->list[2][i + ETA_DEVID_LEN];
        if (nl > 40 || i + ETA_DEVID_LEN + 1 + nl > t->nlist[2]) break;
        eta_devid_hex(t->list[2] + i, m->rx_wait[m->n_rx_wait].id);
        memcpy(m->rx_wait[m->n_rx_wait].name, t->list[2] + i + ETA_DEVID_LEN + 1, nl);
        m->rx_wait[m->n_rx_wait++].name[nl] = 0;
        i += ETA_DEVID_LEN + 1 + nl;
    }
    m->n_rx_out = 0;   /* revision 1.5: flags (1), id length (1), id, name length (1), name; for `rx output` and eta-tui's o */
    for (size_t i = 0; i + 3 <= t->nlist[3] && m->n_rx_out < 8;) {
        size_t il = t->list[3][i + 1];
        if (il > 64 || i + 3 + il > t->nlist[3]) break;
        size_t nl = t->list[3][i + 2 + il];
        if (nl > 40 || i + 3 + il + nl > t->nlist[3]) break;
        m->rx_out[m->n_rx_out].flags = t->list[3][i];
        memcpy(m->rx_out[m->n_rx_out].id, t->list[3] + i + 2, il);
        m->rx_out[m->n_rx_out].id[il] = 0;
        memcpy(m->rx_out[m->n_rx_out].name, t->list[3] + i + 3 + il, nl);
        m->rx_out[m->n_rx_out++].name[nl] = 0;
        i += 3 + il + nl;
    }
    m->caps.n = m->refused.n = 0;
    for (size_t i = 0; i + 5 <= t->nlist[1] && m->caps.n < ETA_CAPS_MAX; i += 5)
        m->caps.e[m->caps.n++] = (eta_cap_entry){ t->list[1][i], eta_get32(t->list[1] + i + 1) };
    if (!m->caps.n) snprintf(m->last_error, sizeof m->last_error, "the receiver finds no DAC");
    else if (sits_out(m)) snprintf(m->last_error, sizeof m->last_error, "%s", needs_500);
#ifdef ETA_SEND_UPDATES
    if (m == &g[0]) {
        if (!has(t, ETA_TAG_SYSTEM, 0) || eta_system_parse(t->v[ETA_TAG_SYSTEM], t->n[ETA_TAG_SYSTEM], rx_system, rx_version)) rx_system[0] = rx_version[0] = 0;
        rx_no_way_back = has(t, ETA_TAG_NO_WAY_BACK, 1) && t->v[ETA_TAG_NO_WAY_BACK][0] == 1;
        other_name(t->v[ETA_TAG_OTHER_SYSTEM], t->n[ETA_TAG_OTHER_SYSTEM], rx_other);
        update_caps(&upd, rx_system, rx_version, m->caps.n > 0, epoch);
    }
#endif
    group_caps();
    choose_format();
    check_members(now);
    if (!m->pair_ok && !s.fmt_wait && !s.playing && !m->caps.n) fprintf(stderr, "%s: receiver has no DAC; waiting\n", who(m));
    m->last_status = now;   /* CAPS re-arms T_STATUS like STATUS (SPEC 12.1 FAULT row) */
    if (restarted) send_hello(&m->peer);   /* a restarted receiver relearns our name and HOST_ID (revision 1.8) only from HELLO */
    if (restarted) {
        if (m->st == STREAMING) member_stop(m, now, READY);
        else go(m, READY);
    } else if (m->st == DISCOVERING || m->st == FAULT) {
        go(m, READY);
    }
}

/* SPEC 11.8, below. Both may take members out of g[]: m is void after them. */
static bool count_failure(member *m, bool sync, uint64_t now);
static void remove_member(int i, uint64_t now);

/* Another sender wants or has this receiver. Nobody chose a guest here, so it leaves (SPEC 11.8): true, and m is void. */
static bool let_go(member *m, uint64_t now)
{
    if (!guest(m)) return false;
    int k = 0;
    while (k < s.nseen && !(s.seen[k].has_id && !memcmp(s.seen[k].devid, m->peer_id, ETA_DEVID_LEN))) k++;
    if (k < s.nseen) s.seen[k].busy_at = now;
    if (m->st == STREAMING) member_stop(m, now, READY); else go(m, READY);   /* it isn't ours to CLOSE any more */
    remove_member((int)(m - g), now);
    return true;
}

/* SPEC 1.7, 10.4: another sender's audio has the receiver, as TAKEN_OVER says, or its STATUS should that be lost. We ask for
 * it again each second, without TAKEOVER. */
static void taken_over(member *m, uint64_t now)
{
    if (let_go(m, now)) return;
    fprintf(stderr, "%s: another sender plays there; we resume when it stops\n", who(m));
    snprintf(m->last_error, sizeof m->last_error, "another sender took over the receiver");
    m->yielded = true;
    m->retry_at = now + 1000 * MS;
#if HAVE_DRV
    if (m->st == STREAMING && ng == 1) songs_end(SONGS_LAST);
#endif
    if (m->st == STREAMING) member_stop(m, now, READY); else go(m, READY);
}

#if HAVE_DRV
/* SPEC 10.4: a report while the last stream is one of songs sent ahead. True: nothing more to do. As etad's. */
static bool songs_status(member *m, const tlvs *t, bool streaming, uint64_t now)
{
    const uint8_t *gen = has(t, ETA_TAG_GENERATION, 2) ? t->v[ETA_TAG_GENERATION] : NULL;
    const uint8_t *at = has(t, ETA_TAG_PLAYED_POS, 8) ? t->v[ETA_TAG_PLAYED_POS] : NULL;
    bool ours = gen && at && eta_get16(gen) == s.songs.gen, early = now - m->join_at < 300 * MS;
    if (ours && streaming) {
        for (int i = 0; i < 6; i++) m->counters[i] = eta_get32(t->v[ETA_TAG_COUNTERS] + 4 * i);
        m->rx_running = t->v[ETA_TAG_OUTPUT_RUNNING][0];
        if (has(t, ETA_TAG_ARRIVED_TO, 8)) {
            eta_ahead_tx_status(&s.songs.t, eta_get64(at), eta_get64(t->v[ETA_TAG_ARRIVED_TO]), now);
            s.songs.running = m->rx_running;
        }
        if (m->st == READY && m->gen == s.songs.gen) {   /* it wasn't there to hear that it is over */
            m->tries = 1;
            go(m, CLOSING);
            send_close(m, now);
            return true;
        }
        return m->st == STREAMING;
    }
    if (ours) songs_end(eta_get64(at));   /* faded out, or played to the end */
    else if (gen && !early) songs_end(SONGS_LAST);   /* without a generation it is still fading out: the next report says where, or READY gives up after 2 s */
    if (m->st == STREAMING && streaming && !early) {   /* another sender took it while we didn't hear each other */
        taken_over(m, now);
        return true;
    }
    return false;
}
#endif

static void on_status(member *m, const tlvs *t, uint16_t epoch, uint64_t now)
{
    if (!has(t, ETA_TAG_STATE, 1) || !has(t, ETA_TAG_OUTPUT_RUNNING, 1)) { s.dropped++; return; }
    m->rstate = t->v[ETA_TAG_STATE][0];
    bool streaming = m->rstate == ETA_ST_STREAMING;
    if (streaming && !(has(t, ETA_TAG_GENERATION, 2) && has(t, ETA_TAG_PLAYED_POS, 8) && has(t, ETA_TAG_COUNTERS, 24) &&
                       has(t, ETA_TAG_OUTPUT_DELAY, 4) && has(t, ETA_TAG_RING_LEVEL, 4))) { s.dropped++; return; }
    if (streaming) m->rgen = eta_get16(t->v[ETA_TAG_GENERATION]);
    m->status_armed = true;
    m->last_status = now;
    if (new_epoch(m, epoch) && m->st != CLOSING && m->st != DISCOVERING) {
        if (m->st == FAULT) {   /* back, or another one at its address (SPEC 11.5): its CAPS says which */
            go(m, DISCOVERING);
            send_hello(&m->peer);
            return;
        }
        if (m->st == STREAMING) member_stop(m, now, READY);
        else go(m, READY);
        send_hello(&m->peer);   /* its DAC, its version and what it can store may be new: its CAPS says */
        return;
    }
    /* it plays nothing, so nobody else has it any more. Not in the first second, while it changes hands */
    if (!streaming && now >= m->retry_at && strstr(m->last_error, "another sender")) m->last_error[0] = 0;
#if HAVE_DRV
    if (s.songs.on && m == &g[0] && ng == 1 && songs_status(m, t, streaming, now)) return;
#endif
    if (m->st == FAULT) { go(m, READY); return; }
    /* closed once it isn't playing our stream: another sender may have taken it at once (SPEC 12.1) */
    if (m->st == CLOSING && (!streaming || eta_get16(t->v[ETA_TAG_GENERATION]) != m->gen)) { go(m, READY); return; }
    if (m->st == STREAMING && m->rstate == ETA_ST_IDLE && now - m->join_at > 300 * MS) {
        /* the receiver ended our stream (`output` switched its DACs, T_IDLE, a restart we missed): open a new one at
         * once rather than at the next track, as the Mac's etad does (SPEC 12.1). If another sender gets it first (its
         * TAKEN_OVER to us late or lost), we get BUSY and wait */
        fprintf(stderr, "%s: receiver is IDLE but we are streaming; opening a new stream\n", who(m));
        member_stop(m, now, READY);
        count_failure(m, false, now);
        return;
    }
    if (m->st != STREAMING || !streaming) return;
    if (m->rgen != m->gen) {   /* not a report from just before our OPEN_OK: another sender's stream */
        if (now - m->join_at > 300 * MS) taken_over(m, now);
        return;
    }

    for (int i = 0; i < 6; i++) m->counters[i] = eta_get32(t->v[ETA_TAG_COUNTERS] + 4 * i);
    m->rx_running = t->v[ETA_TAG_OUTPUT_RUNNING][0];
    m->have_lag = has(t, ETA_TAG_SYNC_LAG, 8);   /* revision 1.9 */
    if (m->have_lag) {
        m->lag_ns = (int32_t)eta_get32(t->v[ETA_TAG_SYNC_LAG]);
        m->slips = eta_get32(t->v[ETA_TAG_SYNC_LAG] + 4);
        m->lag_at = now;
    }
    if (!s.streaming || m != &g[s.leader]) return;   /* the clock follows the leader's DAC only */
    if (m->counters[3] != m->underruns_seen) {   /* receiver underrun: pause integration */
        m->underruns_seen = m->counters[3];
        s.grown_at = 0;   /* its lag starts afresh: no need to hold (SPEC 11.8) */
        eta_clock_underrun(&s.clk);
    }
    eta_clock_on_status(&s.clk, eta_clock_sent(&s.clk, s.pos + s.lead, s.sent_ns, now, s.cycle_us) - m->base, eta_get64(t->v[ETA_TAG_PLAYED_POS]), m->rx_running, now);
}

static void on_error(member *m, const tlvs *t, uint64_t now)
{
    if (!has(t, ETA_TAG_ERROR_CODE, 2)) { s.dropped++; return; }
    uint16_t code = eta_get16(t->v[ETA_TAG_ERROR_CODE]);
    fprintf(stderr, "%s: receiver ERROR 0x%04x %.*s\n", who(m), code,
            has(t, ETA_TAG_ERROR_TEXT, 0) ? t->n[ETA_TAG_ERROR_TEXT] : 0, (const char *)t->v[ETA_TAG_ERROR_TEXT]);
    switch (code) {
    case ETA_ERR_UNSUPPORTED_VERSION:
        if (ends()) quit(1, "no protocol version in common");
        snprintf(m->last_error, sizeof m->last_error, "no protocol version in common");
        m->pair_ok = false;
        if (m->st == STREAMING) member_stop(m, now, READY);
        break;
    case ETA_ERR_NOT_PAIRED:
        snprintf(m->last_error, sizeof m->last_error, "the receiver doesn't know this PC: pair it from the receiver");
        if (ends()) quit(1, "the receiver doesn't know this PC: pair it from the receiver, or run eta-rx --unpair there");
        if (m->st == STREAMING) member_stop(m, now, DISCOVERING);   /* run on, so pairing from the receiver just works */
        m->paired = false;
        m->have_peer_id = false;
        go(m, DISCOVERING);
        break;
    case ETA_ERR_UNSUPPORTED_FORMAT:
        if (ends()) quit(1, "receiver refused the format");
        snprintf(m->last_error, sizeof m->last_error, "refused %s at %u Hz", fmt_name((uint8_t)m->fmt), m->rate);
        if (takes(m, m->fmt, m->rate)) m->refused.e[m->refused.n++] = (eta_cap_entry){ (uint8_t)m->fmt, m->rate };   /* until its next CAPS */
        if (m->st == STREAMING) member_stop(m, now, READY); else go(m, READY);
        m->retry_at = now + 300 * MS;   /* another format: receivers send one ERROR a second, so its first tries may go unanswered and the last won't */
        group_caps();
        choose_format();
        check_members(now);
        break;
    case ETA_ERR_NO_DAC:   /* whatever its CAPS said: wait for the next (SPEC 9.1) */
        m->caps.n = 0;
        if (m->st == STREAMING) member_stop(m, now, READY); else go(m, READY);
        group_caps();
        check_members(now);
        break;
    case ETA_ERR_BUSY:   /* another paired sender is playing: wait, then try again */
        if (m->st != OPENING) break;   /* only ever a reply to OPEN */
        if (let_go(m, now)) break;
        if (!m->busy_said) fprintf(stderr, "%s: the receiver is playing from another sender; waiting\n", who(m));
        m->busy_said = true;
        snprintf(m->last_error, sizeof m->last_error, "playing from another sender; waiting");
        m->retry_at = now + 1000 * MS;
        go(m, READY);
        break;
    case ETA_ERR_TAKEN_OVER:   /* SPEC 1.7: another sender's new audio has the receiver */
        if (m->st == STREAMING || m->st == OPENING) taken_over(m, now);
        break;
    case ETA_ERR_BAD_PACKET_SIZE:     /* SPEC 9.1: re-probe; a receiver before 1.6 only takes the 500 us cycle */
        if (s.cycle_us != ETA_CYCLE_US) {
            fprintf(stderr, "%s: the receiver refused a %u us cycle (older than revision 1.6?): using 500\n", who(m), s.cycle_us);
            m->only_500 = true;
            snprintf(m->last_error, sizeof m->last_error, "%s", needs_500);   /* until it streams */
        } else if (ng == 1) try_failed(&s.trial);
        m->max_packet = 0;
        if (m->st == STREAMING) member_stop(m, now, READY); else go(m, READY);
        break;
    case ETA_ERR_BAD_SETTING:   /* SPEC 7.4: our SET (rx buffer, rx output, rx pair) was refused; nothing changed, the stream plays on */
        snprintf(m->last_error, sizeof m->last_error, "receiver refused the setting: %.*s",
                 has(t, ETA_TAG_ERROR_TEXT, 0) ? (int)t->n[ETA_TAG_ERROR_TEXT] : 0, (const char *)t->v[ETA_TAG_ERROR_TEXT]);
        break;
    default:
        if (ng == 1 && (m->st == STREAMING || m->st == OPENING)) try_failed(&s.trial);
        if (m->st == STREAMING) member_stop(m, now, FAULT); else go(m, FAULT);
        count_failure(m, false, now);
        break;
    }
}

#if HAVE_DRV
static const char *state_path(const char *name);
#endif

static bool answers(const member *m) { return m->st != DISCOVERING && m->st != FAULT; }
static const char *rxname(const member *m) { return m->rx_name[0] ? m->rx_name : m->sel; }

static bool names_member(const char *sel, const member *m)
{
    return !strcmp(sel, m->sel) || names(sel, m->rx_name, m->have_peer_id ? m->peer_id : NULL);
}

static void list_gone(const member *m, uint64_t now)
{
    static const uint8_t none[ETA_DEVID_LEN];   /* chosen by name, and it never answered */
    if (m->have_peer_id || rxname(m)[0]) gone_add(s.gone, m->have_peer_id ? m->peer_id : none, rxname(m), now);
    s.next_ask = now + GONE_ASK;
}

/* The receivers chosen, for the next start: none if whoever answers first will do. The ones that joined by themselves do so
 * again; if only those are left, they are kept. */
static void save_group(void)
{
#if HAVE_DRV
    FILE *f = fopen(state_path("group"), "w");
    if (!f) return;
    bool any = !s.chosen;
    for (int aut = 0; aut < 2 && !any; aut++)
        for (int i = 0; i < ng; i++) if (g[i].aut == aut) { fprintf(f, "%s%s", any ? "," : "", g[i].sel); any = true; }
    fprintf(f, "\n");
    fclose(f);
#endif
}

#if HAVE_DRV
static void say(uint64_t now, const char *text)
{
    snprintf(s.notice, sizeof s.notice, "%s", text);
    s.notice_at = now;
    fprintf(stderr, "eta-send: %s\n", text);
}
#endif

/* ---- SPEC 11.8: receivers join the music by themselves ---- */
#define GROW_HOLD (5000 * MS)

/* It leaves the group; the others play on. */
static void remove_member(int i, uint64_t now)
{
    member *m = &g[i];
    fprintf(stderr, "eta-send: %s is switched off\n", rxname(m));
    if (m->st == STREAMING || m->st == OPENING || m->st == CLOSING) send_close(m, now);   /* once: should it get lost, the receiver ends the stream itself (T_IDLE) */
    if (m->st == STREAMING) member_stop(m, now, READY);
    memmove(m, m + 1, (size_t)(--ng - i) * sizeof *m);
    if (s.leader > i) s.leader--;
    group_caps();
}

#if !HAVE_DRV
static bool count_failure(member *m, bool sync, uint64_t now) { (void)m; (void)sync; (void)now; return false; }
#else
/* This sender lets receivers join: the ETA device or player, not a command line that names its receivers. */
static bool joins(void) { return !songs_streaming() && (cfg.driver || cfg.player_only) && !cfg.receivers && !s.no_switch; }

static void drop_failed(int i, uint64_t now)
{
    if (g[i].have_peer_id) known_use(&s.failed, g[i].peer_id, true, NULL);
    remove_member(i, now);
}

/* A member lost its stream, or its sync (a newcomer: watch_sync drops it). The third time within a minute the group has
 * failed: the newest plays alone, and true. */
static bool count_failure(member *m, bool sync, uint64_t now)
{
    if (ng == 1 || cfg.receivers || (m->aut && !m->w.settled) || !failed_thrice(&m->f, now)) return false;
    int k = ng - 1;
    while (k >= 0 && (g[k].st != STREAMING || (&g[k] == m && !sync))) k--;
    if (k < 0) return false;   /* nobody plays: more likely our own cable */
    char t[96];
    snprintf(t, sizeof t, "The group kept failing; only %.40s plays now", rxname(&g[k]));
    for (int j = ng - 1; j >= 0; j--) if (j != k) { drop_failed(j, now); if (j < k) k--; }
    save_group();
    say(now, t);
    return true;
}

/* Every 100 ms while the group plays. target_ns: the lag the others should have; fresh: the leader reports it. */
static void watch_sync(int32_t target_ns, bool fresh, uint64_t now)
{
    for (int i = 0; i < ng; i++) {
        member *m = &g[i];
        if (i == s.leader) continue;
        bool playing = m->st == STREAMING;
        if (!playing && (!m->aut || m->w.settled || !lists(&m->caps, cfg.fmt, cfg.rate))) { m->w.good = m->w.bad = 0; continue; }
        bool f = playing && fresh && m->have_lag && now - m->lag_at < 500 * MS;
        if (!sync_failed(&m->w, m->aut, f, (int64_t)m->lag_ns - target_ns, now)) continue;
        m->w.good = m->w.bad = 0;
        if (m->w.settled) {
            fprintf(stderr, "%s: out of sync; opening its stream again\n", who(m));
            if (count_failure(m, true, now)) return;
            m->tries = 1;
            go(m, CLOSING);
            send_close(m, now);
        } else {
            char t[96];
            snprintf(t, sizeof t, playing ? "%.40s couldn't stay in sync, so it is off" : "%.40s didn't start, so it is off", rxname(m));
            drop_failed(i, now);
            say(now, t);
        }
        return;   /* the group changed */
    }
}

/* A larger buffer at once: the positions jump, which the receivers play as that much silence. */
static void grow(uint64_t now)
{
    uint32_t want = group_buffer_us(), more = want - s.level_us;
    const member *L = &g[s.leader];
    fprintf(stderr, "eta-send: buffer %g -> %g ms\n", s.level_us / 1000.0, want / 1000.0);
    if (L->have_lag) {   /* the others hear the new lag first, else they would throw the silence away */
        s.hold_ns = L->lag_ns + (int32_t)more * 1000;
        s.grown_at = now;
        s.next_sync = now;
    }
    s.level_us = want;
    s.lead += (uint64_t)cfg.rate * more / 1000000;
    set_level();
    eta_clock_underrun(&s.clk);   /* it waits until the level is there */
}

/* Why this receiver didn't join: once. */
static void say_cant(const uint8_t *id, uint32_t rate, const char *text, uint64_t now)
{
    if (s.cant_rate == rate && !memcmp(s.cant, id, ETA_DEVID_LEN)) return;
    s.cant_rate = rate;
    memcpy(s.cant, id, ETA_DEVID_LEN);
    say(now, text);
}

/* A CAPS while music plays, from a receiver that isn't a member (note_seen has it): does it join? */
static member *maybe_join(const tlvs *t, const net_addr *src, uint64_t now)
{
    if (!joins() || !s.streaming || ng == MAX_MEMBERS || s.trial.st != TRY_OFF || !g[0].have_peer_id || !has(t, ETA_TAG_DEVICE_ID, ETA_DEVID_LEN)) return NULL;
    const uint8_t *id = t->v[ETA_TAG_DEVICE_ID];
    int k = 0;
    while (k < s.nseen && !(s.seen[k].has_id && !memcmp(s.seen[k].devid, id, ETA_DEVID_LEN))) k++;
    if (k == s.nseen || known_find(&s.out, id) >= 0 || known_find(&s.failed, id) >= 0 ||
        !join_may(s.seen[k].busy, s.seen[k].busy_at, s.wifi, known_find(&s.known, id) >= 0, now)) return NULL;
    eta_caps c = { 0 };
    for (size_t i = 0; i + 5 <= t->nlist[1] && c.n < ETA_CAPS_MAX; i += 5) c.e[c.n++] = (eta_cap_entry){ t->list[1][i], eta_get32(t->list[1] + i + 1) };
    if (!c.n) return NULL;   /* no DAC yet */
    char why[96];
    const member *L = &g[s.leader >= 0 ? s.leader : 0];
    if (!L->have_lag || now - L->lag_at >= 500 * MS) {   /* it doesn't say how far behind it plays (SPEC 10.3): nobody can follow it */
        if (now - L->join_at < SYNC_BAD) return NULL;   /* or not yet */
        snprintf(why, sizeof why, "%.23s can't play in sync with others, so %.24s didn't join", rxname(L), s.seen[k].name);
        say_cant(id, 1, why, now);
        return NULL;
    }
    if (!lists(&c, cfg.fmt, cfg.rate)) {
        snprintf(why, sizeof why, "%.36s can't play %g kHz like this, so it didn't join", s.seen[k].name, cfg.rate / 1000.0);
        say_cant(id, cfg.rate, why, now);
        return NULL;
    }
    if (s.wifi && s.playing && s.level_us + GROW_MIN_US < GROUP_WIFI_US) {   /* the silence it needs isn't DoP: the DAC would click */
        char pl[1200];
        player_json(pl, sizeof pl);
        if (strstr(pl, "\"dop\":true")) return NULL;
    }
    if (ng == 1) eta_devid_hex(g[0].peer_id, g[0].sel);
    member *m = &g[ng++];
    memset(m, 0, sizeof *m);
    eta_devid_hex(id, m->sel);
    m->paired = m->have_peer_id = m->aut = m->yielded = true;
    memcpy(m->peer_id, id, ETA_DEVID_LEN);
    m->peer = *src;
    m->st = DISCOVERING;   /* its CAPS, this one, makes it READY */
    s.seen[k].at = 0;
    fprintf(stderr, "eta-send: %s is on; it joins the music\n", s.seen[k].name);
    return m;
}
#endif

/* SPEC 11.6: once a second, who answers? A member that doesn't while another does is switched off; the others play on. */
static void gone_tick(uint64_t now)
{
    if (cfg.receivers) return;   /* the command line's choice */
    bool ask = gone_any(s.gone, now);
#if HAVE_DRV
    ask |= s.streaming && joins();   /* is there another (SPEC 11.8)? */
#endif
    if (ask && now >= s.next_ask) {   /* is one back? */
        net_addr all = net_tx_broadcast(&s.net);
        send_hello(&all);
        s.next_ask = now + GONE_ASK;
    }
    if (now < s.next_gone) return;
    s.next_gone = now + 1000 * MS;
    bool any = false, dropped = false;
    for (int i = 0; i < ng; i++) {
        any |= answers(&g[i]);
        if (answers(&g[i])) g[i].gone_since = 0;
        else if (!g[i].gone_since) g[i].gone_since = now;
    }
    for (int i = 0; i < ng;) {
        g[i].silent = any && g[i].gone_since ? g[i].silent + 1 : 0;   /* nobody answers: more likely our own cable */
        if (ng == 1 || g[i].silent < GONE_ROUNDS) { i++; continue; }
        fprintf(stderr, "eta-send: %s doesn't answer; switched off\n", rxname(&g[i]));
        list_gone(&g[i], now);
        memmove(&g[i], &g[i + 1], (size_t)(--ng - i) * sizeof g[0]);
        if (s.leader > i) s.leader--;
        dropped = true;
    }
    if (!dropped) return;
    group_caps();
    save_group();
}

/* From here on we play to s.seen[k] alone. */
static void play_to(int k, uint64_t now)
{
    member *m = &g[0];
#if HAVE_DRV
    songs_end(SONGS_LAST);
#endif
    try_anew(&s.trial, true, &cfg.cycle_us);
    if (s.on_wifi == 1) s.on_wifi = -1;
    ng = 1;
    memset(m, 0, sizeof *m);
    m->paired = m->have_peer_id = true;
    m->yielded = true;   /* not new audio: another sender that got there first keeps it (SPEC 1.7) */
    m->peer = s.seen[k].addr;
    memcpy(m->peer_id, s.seen[k].devid, ETA_DEVID_LEN);
    m->st = DISCOVERING;   /* HELLO at once; only its CAPS makes it READY (a STATUS has no name or formats) */
    s.next_hello = now;
    if (s.chosen) snprintf(m->sel, sizeof m->sel, "%.64s", s.seen[k].id);
    if (s.chosen && !cfg.receivers) save_group();   /* else a restart goes back to the old one */
    s.seen[k].at = 0;   /* a member from here on */
    s.lost_rounds = 0, s.lost_at = 0;
}

/* SPEC 11.5: our one receiver doesn't answer; does another take its place? Asked at every HELLO. */
static bool switch_receiver(uint64_t now)
{
    member *m = &g[0];
    if (cfg.receivers || (ng == 1 && !m->paired && !m->sel[0])) return false;   /* --receivers is the user's choice */
    for (int i = 0; i < ng && ng > 1; i++) if (answers(&g[i])) return false;   /* a group: only once nobody in it answers */
    if (!s.lost_at) s.lost_at = now;
    if (s.no_switch || updating()) return false;   /* updating: it restarts, it isn't gone */
#if HAVE_DRV
    if (songs_pending() && now < songs_until(&s.songs)) return false;   /* it plays what it has stored */
#endif
    switch_seen o[16];
    int who_[16], n = 0;
    for (int i = 0; i < s.nseen; i++) {   /* our own is never in this list */
        if (!s.seen[i].has_id || now - s.seen[i].at > SWITCH_HEARD) continue;
        o[n] = (switch_seen){ ng == 1 && m->paired && net_addr_same(&s.seen[i].addr, &m->peer), s.seen[i].busy, s.wifi,
                              known_find(&s.known, s.seen[i].devid), s.seen[i].since };
        who_[n++] = i;
    }
    int k = ng == 1 && m->paired && !m->have_peer_id ? -1 : switch_pick(o, n, s.lost_at, now);
    if (k < 0) return false;
    const char *name = s.seen[who_[k]].name;
    fprintf(stderr, "eta-send: %s is gone; switched to %s\n", m->rx_name[0] ? m->rx_name : m->sel, name);
    snprintf(s.switched_from, sizeof s.switched_from, "%s", m->rx_name[0] ? m->rx_name : "another receiver");
    s.switched_at = now;
    for (int i = 0; i < ng; i++) list_gone(&g[i], now);
    play_to(who_[k], now);
    return true;
}

/* SPEC 11.1: the paired receiver's CAPS came from another address (it moved
 * interface or binding, or restarted elsewhere). Answer there from now on;
 * any stream on the old path is over (the receiver ends it), so open a new
 * one, probing again: the new path may carry a different packet size. */
static void move_peer(member *m, const net_addr *src, uint64_t now)
{
    char a[80], b[80];
    fprintf(stderr, "%s: receiver moved: %s -> %s\n", who(m), net_addr_str(&m->peer, a, sizeof a), net_addr_str(src, b, sizeof b));
    m->peer = *src;
    m->max_packet = 0;
    if (m->st == STREAMING) member_stop(m, now, READY);
    else if (m->st != DISCOVERING && m->st != FAULT) go(m, READY);   /* on_caps takes DISCOVERING and FAULT to READY */
}

#ifdef ETA_SEND_UPDATES
static void update_pump(uint64_t now)
{
    if (upd.st == UPD_NONE) return;
    size_t n = update_next(&upd, now, s.epoch, cbuf, sizeof cbuf);
    if (n) net_tx_send(&s.net, &g[0].peer, cbuf, n);   /* while the receiver restarts its cable may be dead: it is sent again */
    static int was;
    if (upd.st != was) {
        static const char *const what[] = { "", "asking the receiver", "sending", "the receiver writes its card", "waiting for the new version", "keeping the new version", "done", "failed" };
        fprintf(stderr, "eta-send: update to %s %s: %s%s%s\n", upd.u.system, upd.u.version, what[upd.st], upd.st == UPD_FAILED ? ": " : "", upd.st == UPD_FAILED ? upd.error : "");
        was = upd.st;
    }
}

/* Every tick: one that was asked for over the status socket starts, or goes on. */
static void update_tick(uint64_t now)
{
    if (updates_take(&upd, now)) {
        member *m = &g[0];
        player_who me = { 0 };
        char o[256];
        if (ng > 1 || !m->paired || m->st == DISCOVERING || m->st == FAULT) {   /* since it was asked for */
            upd.st = UPD_FAILED;
            snprintf(upd.error, sizeof upd.error, "The receiver stopped answering. Nothing was changed.");
            free(upd.file);
            upd.file = NULL;
        } else {
            upd.epoch = m->peer_epoch;
            osw.st = OTHER_NONE;   /* how the last one ended is old news */
            player_command("play stop", &me, o, sizeof o);   /* its music would start again by itself after the update */
            if (s.streaming || m->st == OPENING || m->st == CLOSING) upd.rest = now + 500 * MS;   /* it lets go of the DAC first */
            stop_group(now, true);
        }
    }
    update_pump(now);
}

/* Why the receiver can't be updated or switched now, or NULL */
static const char *no_receiver(void)
{
    if (!g[0].paired || g[0].st == DISCOVERING || g[0].st == FAULT) return "No receiver is connected.";
    return ng > 1 ? "Choose one receiver first: a group can't be updated at once." : NULL;
}

static void switch_pump(uint64_t now)
{
    enum st st = g[0].st;
    size_t n = other_next(&osw, s.streaming || st == PROBING || st == OPENING || st == STREAMING || st == CLOSING, now, s.epoch, cbuf, sizeof cbuf);
    if (n) net_tx_send(&s.net, &g[0].peer, cbuf, n);
    static int was;
    if (osw.st == was) return;
    was = osw.st;
    fprintf(stderr, "eta-send: switch to %s: %s%s%s\n", osw.to, other_states[osw.st], osw.error[0] ? ": " : "", osw.error);
}

/* Every tick: a switch that was asked for over the status socket starts, or goes on. */
static void switch_tick(uint64_t now)
{
    static uint64_t next_look;
    char to[ETA_UPD_NAME];
    if (updates_take_switch(to)) {
        const char *no = no_receiver();   /* since it was asked for */
        if (!no) no = other_start(&osw, to, rx_other, g[0].peer_epoch, now);
        if (no) other_fail(&osw, to, no);
        else {
            player_who me = { 0 };
            char o[256];
            player_command("play stop", &me, o, sizeof o);   /* its music would start again by itself afterwards */
            stop_group(now, true);
            next_look = now;
        }
        upd.st = UPD_NONE;   /* how the last one ended is old news */
    }
    if (other_active(&osw) && now >= next_look) {   /* who runs that system before the restart, and who does after it? */
        net_addr all = net_tx_broadcast(&s.net);
        send_hello(&all);
        next_look = now + 1000 * MS;
    }
    switch_pump(now);
}

/* A CAPS during a switch, from anyone */
static void switch_caps(const tlvs *t, const net_addr *src, uint16_t epoch, uint64_t now)
{
    const uint8_t *id = t->v[ETA_TAG_DEVICE_ID];
    char system[ETA_UPD_NAME], version[ETA_UPD_VER];
    if (!has(t, ETA_TAG_NAME, 0) || !has(t, ETA_TAG_SYSTEM, 0) || eta_system_parse(t->v[ETA_TAG_SYSTEM], t->n[ETA_TAG_SYSTEM], system, version)) return;
    bool ours = g[0].have_peer_id ? !memcmp(id, g[0].peer_id, ETA_DEVID_LEN) : net_addr_same(src, &g[0].peer);
    if (!other_caps(&osw, id, ours, system, epoch, now)) return;
    note_seen(t, src, now);
    int k = 0;
    while (!s.seen[k].has_id || memcmp(s.seen[k].devid, id, ETA_DEVID_LEN)) k++;
    play_to(k, now);
}

/* For the socket's thread: who would get an update. */
static void update_tell(void)
{
    const member *m = &g[0];
    updates_rx r = { .no = no_receiver(), .switching = other_active(&osw),
                     .dac = m->caps.n > 0, .epoch = m->peer_epoch,
                     .room = m->caps_max_packet < s.net.max_packet ? m->caps_max_packet : s.net.max_packet };
    if (r.room < ETA_MIN_PACKET) r.room = ETA_MIN_PACKET;
    strcpy(r.system, rx_system);
    strcpy(r.version, rx_version);
    strcpy(r.other, rx_other);
    updates_receiver(&r, updating());
}
#endif

static void on_packet(const uint8_t *b, int len, const net_addr *src, uint64_t now)
{
    eta_ctrl_hdr h;
    tlvs t;
    if (len < 4 || b[0] != ETA_MAGIC0 || b[1] != ETA_MAGIC1) return;   /* not ours: drop silently */
    if (eta_ctrl_hdr_read(b, (size_t)len, &h) || parse(b, (size_t)len, &t) < 0) { s.dropped++; return; }
    /* SPEC 11.1: recognise each receiver by DEVICE_ID when it sent one, else by address */
    bool caps_id = h.type == ETA_T_CAPS && has(&t, ETA_TAG_DEVICE_ID, ETA_DEVID_LEN);
#ifdef ETA_SEND_UPDATES
    if (caps_id && other_active(&osw)) switch_caps(&t, src, h.epoch, now);
#endif
    member *m = NULL;
    for (int i = 0; i < ng && !m; i++)
        if (g[i].paired && caps_id && g[i].have_peer_id && !memcmp(t.v[ETA_TAG_DEVICE_ID], g[i].peer_id, ETA_DEVID_LEN)) m = &g[i];
    if (m && !net_addr_same(src, &m->peer)) move_peer(m, src, now);
    for (int i = 0; i < ng && !m; i++)
        if (g[i].paired && net_addr_same(src, &g[i].peer)) {
            if (caps_id && g[i].have_peer_id) {
                /* its address with another DEVICE_ID. The same NAME: the receiver was set up again (a new card, a
                 * lost state directory), so take the new ID (SPEC 11.1). Another name: another device lives there now. */
                size_t nl = has(&t, ETA_TAG_NAME, 0) ? t.n[ETA_TAG_NAME] : 0;
                if (nl && nl < sizeof g[i].rx_name && strlen(g[i].rx_name) == nl && !memcmp(g[i].rx_name, t.v[ETA_TAG_NAME], nl)) {
                    fprintf(stderr, "%s: %s was set up again: paired with its new identity\n", who(&g[i]), g[i].rx_name);
                    g[i].have_peer_id = false;   /* on_caps stores the new one */
                } else if (ng == 1 && !cfg.receivers && !s.no_switch && (g[0].st == DISCOVERING || g[0].st == FAULT)) {
                    note_seen(&t, src, now);
                    if (!switch_receiver(now)) return;   /* SPEC 11.5: a new card in the same computer */
                } else {
                    static const char why[] = "another receiver answers at the paired one's address: unpair, then pair again";
                    if (strcmp(g[i].last_error, why)) fprintf(stderr, "%s: %s\n", who(&g[i]), why);
                    snprintf(g[i].last_error, sizeof g[i].last_error, "%s", why);   /* until the CAPS that pairs it */
                    s.dropped++;
                    return;
                }
            }
            m = &g[i];
        }
    if (!m && h.type == ETA_T_CAPS) {   /* a receiver answering HELLO: the first member waiting for one like it */
        for (int i = 0; i < ng && !m; i++) if (!g[i].paired && selected(&g[i], &t)) m = &g[i];
        if (!m && has(&t, ETA_TAG_NAME, 0)) {
            note_seen(&t, src, now);
#if HAVE_DRV
            m = maybe_join(&t, src, now);
#endif
        }
    }
    if (!m) { s.dropped++; return; }
    if (epoch_stray(&m->ew, m->paired && m->have_peer_epoch, m->peer_epoch, h.epoch, now, who(m))) return;
    m->peer.port = src->port;   /* UDP: answer the port it last used; identity ignores it */
    switch (h.type) {
    case ETA_T_CAPS:
        if (has(&t, ETA_TAG_VERSIONS, 0) && has(&t, ETA_TAG_NAME, 0) && has(&t, ETA_TAG_FORMATS, 0) &&
            has(&t, ETA_TAG_MAX_PACKET, 2) && has(&t, ETA_TAG_STATE, 1)) on_caps(m, &t, src, h.epoch, now);
        else s.dropped++;
        break;
    case ETA_T_STATUS:
        on_status(m, &t, h.epoch, now);
        break;
    case ETA_T_PROBE_OK:
        if (m->st == PROBING && has(&t, ETA_TAG_PROBE_SIZE, 2) && eta_get16(t.v[ETA_TAG_PROBE_SIZE]) == m->probe_size) {
            m->max_packet = m->probe_size;
            start_open(m, now);
        }
        break;
    case ETA_T_OPEN_OK:
        if (m->st == OPENING && has(&t, ETA_TAG_GENERATION, 2) && eta_get16(t.v[ETA_TAG_GENERATION]) == m->gen)
            member_streams(m, has(&t, ETA_TAG_AHEAD_FRAMES, 4) ? eta_get32(t.v[ETA_TAG_AHEAD_FRAMES]) : 0, now);
        break;
#if HAVE_DRV
    case ETA_T_NACK: {   /* what is missing of a song sent ahead */
        uint8_t miss[ETA_NACK_MAX * 12];
        int ml = eta_tlv_join(b, (size_t)len, ETA_TAG_MISSING, miss, sizeof miss);
        if (songs_pending() && m == &g[0] && ml > 0 && has(&t, ETA_TAG_GENERATION, 2) && eta_get16(t.v[ETA_TAG_GENERATION]) == s.songs.gen)
            eta_ahead_tx_nack(&s.songs.t, miss, ml, now);
        break;
    }
#endif
#ifdef ETA_SEND_UPDATES
    case ETA_T_UPDATE_STATE: {
        eta_tlv_index x;
        if (m == &g[0] && eta_tlv_index_build(b, (size_t)len, &x) >= 0) {
            update_answer(&upd, &x, now);
            other_answer(&osw, &x, now);
            update_pump(now);
            switch_pump(now);
        }
        break;
    }
#endif
    case ETA_T_ERROR:
        on_error(m, &t, now);
        break;
    default:
        s.dropped++;
    }
}

/* ---- timers ---- */

#if HAVE_DRV
/* Is Windows playing to the ETA speaker? Asked of the driver at most every 100 ms. */
static bool driver_playing(uint64_t now)
{
    if (now >= s.drv_check_at) {
        drv_format df = device_format();
        s.drv_playing = df.running;
        s.drv_check_at = now + 100 * MS;
        if (s.streaming && df.running && df.known && df.rate != cfg.rate) s.reformat = true;   /* only silence goes out until the stream is opened anew */
        if (!s.streaming && df.known && s.listed) {   /* between streams: follow Windows' format */
            eta_format w = eta_choose_wire(df.phys, df.rate, &s.caps);
            if (w && (s.fmt_wait || w != cfg.fmt || df.rate != cfg.rate)) {
                fprintf(stderr, "eta-send: " HOST " plays at %u Hz: sending as %s\n", df.rate, fmt_name((uint8_t)w));
                cfg.rate = df.rate;
                cfg.fmt = w;
                s.bpf = eta_bytes_per_frame(w);
                s.fmt_wait = false;
                check_members(now);
            } else if (!w && !s.fmt_wait) {   /* after the player's stream, too: never the device's sound in another format */
                s.fmt_wait = true;
                check_members(now);
            }
        }
    }
    return s.drv_playing;
}

/* JSON string: valid UTF-8 kept, quotes and backslashes escaped, control characters and invalid bytes '?'. */
static const char *jstr(const char *in, char *out, size_t cap)
{
    size_t k = 0;
    out[k++] = '"';
    for (; *in && k + 3 < cap; in++) {
        unsigned char c = (unsigned char)*in;
        int u = c >= 0x80 ? eta_utf8_len((const unsigned char *)in) : 1;
        if (c == '"' || c == '\\') { out[k++] = '\\'; out[k++] = (char)c; }
        else if (c >= 0x80 && u && k + (size_t)u + 2 < cap) { memcpy(out + k, in, (size_t)u); k += (size_t)u; in += u - 1; }
        else out[k++] = c >= 0x20 && c < 0x7f ? (char)c : '?';
    }
    out[k++] = '"';
    out[k] = 0;
    return out;
}

/* The member shown at the top level of `status`: the leader, else the first that answers. */
static member *shown(void)
{
    if (s.leader >= 0) return &g[s.leader];
    for (int i = 0; i < ng; i++) if (answers(&g[i])) return &g[i];
    return &g[0];
}

/* Snapshots for the status socket (docs/status-socket.md, sender role). */
static void publish_status(uint64_t now)
{
    static const char *const physname[] = { "S16", "S24_3", "S24_4", "S32", "float", "DSD" };
    static char st[16384], pe[8192];
    char in[512], peer[80] = "", a[160], b[160], c[160], d[200], e[160], pl[1200];
    member *m = shown();
    if (m->paired) net_addr_str(&m->peer, peer, sizeof peer);
    drv_format df = cfg.driver ? device_format() : (drv_format){ 0 };
    drv_stats ds = cfg.driver ? drv_get_stats() : (drv_stats){ 0 };
    bool streaming = s.streaming && m->st == STREAMING;
    player_json(pl, sizeof pl);
    bool fed = shape.cross.on && !(s.playing && (s.pfmt == ETA_PHYS_DSD32 || strstr(pl, "\"dop\":true")));
    char *yes = strstr(pl, "\"bit_perfect\":true");
    if (fed && yes) {   /* as the player's own outputs say it */
        char rest[1200];
        snprintf(rest, sizeof rest, "%s", yes + 18);
        snprintf(yes, sizeof pl - (size_t)(yes - pl), "\"bit_perfect\":false,\"crossfeed\":true,\"to_rate\":%u,\"to_bits\":%d%s", cfg.rate, cfg.fmt == ETA_FMT_S16_LE ? 16 : 24, rest);
    }
    int n = snprintf(st, sizeof st,
        "{\"ok\":true,\"version\":1,\"role\":\"sender\",\"state\":\"%s\",\"interface\":%s,\"interface_mode\":%s,"
        "\"paired\":%s,\"peer\":%s,\"receiver\":%s,\"dac\":%s,\"device_format\":\"%s\",\"rate\":%u,"
        "\"sender_mode\":\"%s\",\"auto_switch\":%s,\"io_running\":%s,\"playing\":%s,\"bit_perfect\":%s,\"source\":\"%s\",",
        stname[m->st], jstr(cfg.iface, a, sizeof a), s.if_auto ? "\"auto\"" : jstr(cfg.iface, b, sizeof b), m->paired ? "true" : "false",
        jstr(peer, c, sizeof c), jstr(m->rx_name, d, sizeof d), jstr(m->dac_name, e, sizeof e),
        s.playing ? physname[s.pfmt] : cfg.driver && df.known ? physname[df.phys] : "?", cfg.rate, mode_names[s.mode], s.no_switch ? "false" : "true",
        s.playing || (cfg.driver && df.running) ? "true" : "false", s.playing && streaming ? "true" : "false",
        s.playing ? strstr(pl, "\"bit_perfect\":false") ? "false" : "true" : cfg.driver && df.known && df.phys != ETA_PHYS_F32 && !s.fmt_wait && !fed ? "true" : "false",   /* false: DSD made into PCM */
        s.playing ? "ETA player" : cfg.driver ? (df.running ? HOST " (ETA driver)" : "idle (ETA driver)") : cfg.loopback ? "loopback capture" : cfg.file ? "file" : "test signal");
    n += snprintf(st + n, sizeof st - (size_t)n,
        "\"cycle_us\":%u,\"cycle_setting_us\":%u,\"dsd\":\"%s\",\"dither\":\"%s\",\"crossfeed\":\"%s\",\"album_queue\":%s,\"wire_format\":%s,\"max_packet\":%u,\"packets_per_cycle\":%u,\"generation\":%u,\"ppm\":%.2f,\"level_ms\":%.2f,\"buffer_ms\":%g,\"buffer_min_ms\":%g,\"usb_block_ms\":%g,\"usb_block_auto\":%s,\"usb_block_max_ms\":%g,"
        "\"gaps\":%u,\"late_cycles\":%llu,\"underruns\":%u,\"packets\":%llu,\"overwrites\":0,\"late_io\":0,\"dropped\":%llu,",
        cycle_us(), cfg.cycle_set, dsd_names[cfg.dsd], dither_names[cfg.dither], cfg.feed[0] ? cfg.feed : "off", eta_dec_queue ? "true" : "false", streaming ? jstr(fmt_name((uint8_t)cfg.fmt), a, sizeof a) : "null", m->max_packet, streaming ? m->ppc : 0, m->gen,
        s.clk.ppb / 1000.0, streaming && !s.songs.on ? eta_clock_level_ms(&s.clk) : 0.0, group_buffer_us() / 1000.0, group_min_us() / 1000.0, g[0].block_us / 1000.0, g[0].block_auto ? "true" : "false", g[0].block_most / 1000.0, m->counters[0], (unsigned long long)s.late_cycles,
        m->counters[3], (unsigned long long)s.packets, (unsigned long long)s.dropped);
    const char *why = songs_not();
    n += snprintf(st + n, sizeof st - (size_t)n, "\"ahead\":%s,\"ahead_can\":%s,\"ahead_why\":%s,\"stored_s\":%.1f,",
                  s.ahead ? "true" : "false", why ? "false" : "true", why ? jstr(why, a, sizeof a) : "null", songs_pending() ? songs_stored_s(&s.songs, now) : 0.0);
#ifdef ETA_SEND_UPDATES   /* SPEC 7.5 */
    static const char *const upn[] = { "", "asking", "sending", "writing", "restarting", "keeping", "done", "failed" };
    n += snprintf(st + n, sizeof st - (size_t)n, "\"rx_system\":\"%s\",\"rx_version\":\"%s\",\"rx_no_way_back\":%s,", rx_system, rx_version, rx_no_way_back ? "true" : "false");
    if (upd.st) n += snprintf(st + n, sizeof st - (size_t)n, "\"update\":{\"state\":\"%s\",\"system\":\"%s\",\"version\":\"%s\",\"percent\":%d,\"error\":%s},",
                              upn[upd.st], upd.u.system, upd.u.version, update_percent(&upd), upd.st == UPD_FAILED ? jstr(upd.error, d, sizeof d) : "null");
    else n += snprintf(st + n, sizeof st - (size_t)n, "\"update\":null,");
    n += snprintf(st + n, sizeof st - (size_t)n, "\"rx_other\":\"%s\",", rx_other);
    if (osw.st) n += snprintf(st + n, sizeof st - (size_t)n, "\"switch\":{\"state\":\"%s\",\"system\":\"%s\",\"error\":%s},",
                              other_states[osw.st], osw.to, osw.st == OTHER_FAILED ? jstr(osw.error, d, sizeof d) : "null");
    else n += snprintf(st + n, sizeof st - (size_t)n, "\"switch\":null,");
    update_tell();
#endif
    static char rx_said[sizeof m->last_error];
    if (strcmp(rx_said, m->last_error)) {   /* the newest counts: why a command was refused, or what the receiver says since */
        snprintf(rx_said, sizeof rx_said, "%s", m->last_error);
        if (rx_said[0]) s.last_error[0] = 0;
    }
    const char *err = s.last_error[0] ? s.last_error : m->last_error;
    if (err[0]) n += snprintf(st + n, sizeof st - (size_t)n, "\"last_error\":%s,", jstr(err, a, sizeof a));
    if (s.switched_from[0] && now - s.switched_at < SWITCH_SHOWN)   /* SPEC 11.5 */
        n += snprintf(st + n, sizeof st - (size_t)n, "\"switched_from\":%s,", jstr(s.switched_from, a, sizeof a));
    if (s.notice[0] && now - s.notice_at < SWITCH_SHOWN)   /* SPEC 11.7 */
        n += snprintf(st + n, sizeof st - (size_t)n, "\"notice\":%s,", jstr(s.notice, a, sizeof a));
    if (cfg.driver)
        n += snprintf(st + n, sizeof st - (size_t)n, "\"driver\":{\"level_ms\":%.2f,\"silent\":%llu,\"resyncs\":%llu},",
                      ds.level_ms, (unsigned long long)ds.silent, (unsigned long long)ds.resyncs);
    n += snprintf(st + n, sizeof st - (size_t)n, "\"player\":%s,", pl);
    {   /* the first receiver's (revision 1.5, 1.8): `rx output` and `rx pair` go to it */
        const member *r = &g[0];
        n += snprintf(st + n, sizeof st - (size_t)n, "\"rx_waiting\":[");
        for (int i = 0; i < r->n_rx_wait; i++)
            n += snprintf(st + n, sizeof st - (size_t)n, "%s{\"id\":\"%s\",\"name\":%s}", i ? "," : "", r->rx_wait[i].id, jstr(r->rx_wait[i].name, d, sizeof d));
        n += snprintf(st + n, sizeof st - (size_t)n, "],\"rx_outputs\":[");
        for (int i = 0; i < r->n_rx_out; i++)
            n += snprintf(st + n, sizeof st - (size_t)n, "%s{\"id\":%s,\"name\":%s,\"current\":%s,\"leader\":%s}", i ? "," : "",
                          jstr(r->rx_out[i].id, a, sizeof a), jstr(r->rx_out[i].name, d, sizeof d),
                          r->rx_out[i].flags & 1 ? "true" : "false", r->rx_out[i].flags & 2 ? "true" : "false");   /* leader: revision 1.10 */
        n += snprintf(st + n, sizeof st - (size_t)n, "],");
    }
    /* revision 1.9: every member of the group, in order (the leader leads the clock); null for one receiver */
    if (ng > 1) {
        const member *L = s.leader >= 0 ? &g[s.leader] : NULL;
        bool lead_lag = L && L->have_lag && now - L->lag_at < 500 * MS;
        n += snprintf(st + n, sizeof st - (size_t)n, "\"group\":[");
        for (int i = 0; i < ng; i++) {
            const member *x = &g[i];
            char id[80] = "";
            if (x->have_peer_id) eta_devid_hex(x->peer_id, id); else if (x->paired) net_addr_str(&x->peer, id, sizeof id);
            bool lag = x->have_lag && now - x->lag_at < 500 * MS;
            n += snprintf(st + n, sizeof st - (size_t)n,
                "%s{\"select\":%s,\"id\":%s,\"name\":%s,\"dac\":%s,\"state\":\"%s\",\"role\":\"%s\",\"lag_ms\":",
                i ? "," : "", jstr(x->sel, a, sizeof a), x->paired ? jstr(id, b, sizeof b) : "null", jstr(x->rx_name, c, sizeof c),
                jstr(x->dac_name, d, sizeof d), stname[x->st], x == L ? "leader" : x->st == STREAMING ? "follower" : "waiting");
            n += lag ? snprintf(st + n, sizeof st - (size_t)n, "%.3f", x->lag_ns * 1e-6) : snprintf(st + n, sizeof st - (size_t)n, "null");
            n += snprintf(st + n, sizeof st - (size_t)n, ",\"sync_error_us\":");
            n += lag && lead_lag && x != L ? snprintf(st + n, sizeof st - (size_t)n, "%.1f", (x->lag_ns - L->lag_ns) * 1e-3)
                                           : snprintf(st + n, sizeof st - (size_t)n, x == L && lag ? "0" : "null");
            n += snprintf(st + n, sizeof st - (size_t)n, ",\"slips\":%u,\"gaps\":%u,\"underruns\":%u,\"last_error\":%s}",
                          x->slips, x->counters[0], x->counters[3], x->last_error[0] ? jstr(x->last_error, e, sizeof e) :
                          x->gone_since && now - x->gone_since >= GONE_NOW ? "\"not answering\"" : "null");
        }
        n += snprintf(st + n, sizeof st - (size_t)n, "],");
    } else {
        n += snprintf(st + n, sizeof st - (size_t)n, "\"group\":null,");
    }
    snprintf(st + n, sizeof st - (size_t)n,
        "\"rx\":{\"state\":%u,\"output_running\":%s,\"gaps\":%u,\"late\":%u,\"too_far\":%u,\"underruns\":%u}}",
        m->rstate, m->rx_running ? "true" : "false", m->counters[0], m->counters[1], m->counters[2], m->counters[3]);
    /* peers: the paired receiver(s), and receivers heard that aren't members (pick them with `group`) */
    n = m->paired ? snprintf(pe, sizeof pe, "{\"ok\":true,\"paired\":{\"id\":%s,\"mac\":\"\",\"name\":%s},\"group\":[",
                             jstr(peer, a, sizeof a), jstr(m->rx_name, b, sizeof b))
                  : snprintf(pe, sizeof pe, "{\"ok\":true,\"paired\":null,\"group\":[");
    for (int i = 0, k = 0; i < ng; i++) {
        if (!g[i].paired) continue;
        char id[80];
        if (g[i].have_peer_id) eta_devid_hex(g[i].peer_id, id); else net_addr_str(&g[i].peer, id, sizeof id);
        n += snprintf(pe + n, sizeof pe - (size_t)n, "%s{\"id\":%s,\"name\":%s}", k++ ? "," : "", jstr(id, a, sizeof a), jstr(g[i].rx_name, b, sizeof b));
    }
    n += snprintf(pe + n, sizeof pe - (size_t)n, "],\"seen\":[");
    int k = 0;
    bool gone = gone_any(s.gone, now);
    for (int i = 0; i < GONE_MAX && gone; i++) {   /* SPEC 11.6 */
        if (!s.gone[i].at) continue;
        char id[2 * ETA_DEVID_LEN + 1];
        eta_devid_hex(s.gone[i].id, id);
        n += snprintf(pe + n, sizeof pe - (size_t)n, "%s{\"id\":%s,\"mac\":\"\",\"name\":%s,\"detail\":\"\",\"status\":\"not answering\",\"last_seen_s\":%.1f}",
                      k++ ? "," : "", jstr(gone_known(&s.gone[i]) ? id : s.gone[i].name, a, sizeof a), jstr(s.gone[i].name, b, sizeof b), (double)(now - s.gone[i].at) * 1e-9);
    }
    for (int i = 0; i < s.nseen; i++) {
        if (now - s.seen[i].at > 60000 * MS) continue;
        bool listed = false;
        for (int j = 0; j < GONE_MAX && s.seen[i].has_id; j++) listed |= s.gone[j].at && !memcmp(s.gone[j].id, s.seen[i].devid, ETA_DEVID_LEN);
        if (listed) continue;
        n += snprintf(pe + n, sizeof pe - (size_t)n, "%s{\"id\":%s,\"mac\":\"\",\"name\":%s,\"detail\":\"%s\",\"status\":\"available\",\"last_seen_s\":%.1f}",
                      k++ ? "," : "", jstr(s.seen[i].id, a, sizeof a), jstr(s.seen[i].name, b, sizeof b),
                      s.seen[i].has_id && known_find(&s.failed, s.seen[i].devid) >= 0 ? "couldn't stay in sync" : "", (double)(now - s.seen[i].at) * 1e-9);
    }
    snprintf(pe + n, sizeof pe - (size_t)n, "]}");
    snprintf(in, sizeof in, "{\"ok\":true,\"mode\":%s,\"interfaces\":[{\"name\":%s,\"kind\":\"%s\",\"label\":%s,"
             "\"mtu\":%u,\"link\":true,\"selected\":true}]}", s.if_auto ? "\"auto\"" : jstr(cfg.iface, a, sizeof a), jstr(cfg.iface, b, sizeof b), s.wifi ? "wifi" : "ethernet",
             jstr(cfg.iface, c, sizeof c), s.net.mtu);
    status_publish(st, pe, in);
}

/* Windows switched the ETA speaker to another rate or format: close
 * the stream and open it again in the DAC's matching format. */
static void driver_reformat(uint64_t now)
{
    drv_format df = device_format();
    eta_format w = eta_choose_wire(df.phys, df.rate, &s.caps);
    s.reformat = false;
    if (!w) {
        fprintf(stderr, "eta-send: the DAC doesn't take %u Hz; " RATE_HINT "\n", df.rate);
        stop_group(now, true);   /* driver_playing() opens it again once the device plays something the DAC takes */
        s.fmt_wait = true;
        check_members(now);
        return;
    }
    fprintf(stderr, "eta-send: " HOST " switched to %u Hz; re-opening as %s\n", df.rate, fmt_name((uint8_t)w));
    cfg.rate = df.rate;
    cfg.fmt = w;
    s.bpf = eta_bytes_per_frame(w);
    stop_group(now, true);
    check_members(now);
}
#endif

#if HAVE_DRV
/* A saved setting (cycle_us, dsd, group) next to the DEVICE_ID: the service's state directory, or ~/.local/state/eta. */
static const char *state_path(const char *name)
{
    static char p[1024];
#ifdef _WIN32
    const char *base = getenv("LOCALAPPDATA");
    snprintf(p, sizeof p, "%s\\ETA\\%s", base ? base : ".", name);
#elif defined(ETA_SEND_HOST)
    snprintf(p, sizeof p, "%s/%s", host_state_dir(), name);
#else
    const char *xdg = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
    if (xdg && *xdg) snprintf(p, sizeof p, "%s/eta/%s", xdg, name);
    else snprintf(p, sizeof p, "%s/.local/state/eta/%s", home ? home : ".", name);
#endif
    return p;
}

#ifndef ETA_SEND_HOST
static void use_dither(int mode)
{
    cfg.dither = shape.dither = mode;
    drv_shape = &shape;
}
static void use_feed(const char *how)
{
    eta_feed f;
    bool on;
    if (!eta_feed_parse(how, &on, &f)) return;
    snprintf(cfg.feed, sizeof cfg.feed, "%s", how);
    if (on) shape.cross.feed = f;
    shape.cross.on = on;
    drv_shape = &shape;
}
#endif

/* `dsd <mode>` from ETA Player or eta-tui: saved, as the Mac's etad does; from the next DSD track. */
static void set_dsd(int mode)
{
    FILE *f = fopen(state_path("dsd"), "w");
    if (f) { fprintf(f, "%s\n", dsd_names[mode]); fclose(f); }
    cfg.dsd = mode;
    player_dsd_changed();
    fprintf(stderr, "eta-send: dsd %s (from the next track)\n", dsd_names[mode]);
}

#endif

/* Revision 1.9: the receivers to play to, comma-separated (NAME or DEVICE_ID hex), the first leading
 * the clock. "" = one receiver, the first to answer, as before groups. */
static int set_group(const char *list, uint64_t now)
{
    char sel[MAX_MEMBERS][65];
    int k = 0;
    for (const char *p = list; *p; ) {
        const char *e = strchr(p, ',');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        while (len && (*p == ' ')) { p++; len--; }
        while (len && p[len - 1] == ' ') len--;
        if (len) {
            if (k == MAX_MEMBERS || len >= sizeof sel[0]) return -1;
            memcpy(sel[k], p, len);
            sel[k++][len] = 0;
        }
        if (!e) break;
        p = e + 1;
    }
    s.chosen = k > 0;
#if HAVE_DRV
    /* SPEC 11.8: a member the user leaves out stays out, unless it wasn't there to begin with */
    bool stay[MAX_MEMBERS];
    int left = 0;
    for (int i = 0; i < ng; i++) {
        bool named = !k && i == 0;
        for (int j = 0; j < k; j++) named |= names_member(sel[j], &g[i]);
        if (!named && g[i].have_peer_id && answers(&g[i])) known_use(&s.out, g[i].peer_id, true, state_path("taken_out"));
        stay[i] = left < k && !strcmp(sel[left], g[i].sel);
        left += stay[i];
    }
    if (ng > 1 && s.streaming && k && left == k) {   /* none is added: the others play on */
        for (int i = ng - 1; i >= 0; i--) if (!stay[i]) remove_member(i, now);
        return 0;
    }
#endif
    if (!k) sel[k++][0] = 0;
    /* SPEC 11.6: a receiver added while one chosen before doesn't answer takes its place */
    int at[MAX_MEMBERS], n = 0;
    bool added = false;
    for (int i = 0; i < k; i++) {
        at[i] = -1;
        for (int j = 0; j < ng; j++) if (names_member(sel[i], &g[j])) at[i] = j;
        added |= at[i] < 0 && sel[i][0];
    }
    for (int i = 0; i < k; i++) {
        const member *m = at[i] >= 0 ? &g[at[i]] : NULL;
        if (added && m && m->gone_since && now - m->gone_since >= GONE_NOW) {
            fprintf(stderr, "eta-send: %s doesn't answer; the new choice takes its place\n", rxname(m));
            list_gone(m, now);
            continue;
        }
        if (n != i) memcpy(sel[n], sel[i], sizeof sel[0]);
        n++;
    }
    k = n;
    for (int i = 0; i < k; i++)
        for (int j = 0; j < GONE_MAX; j++) if (s.gone[j].at && names(sel[i], s.gone[j].name, s.gone[j].id)) s.gone[j].at = 0;   /* chosen again */
    stop_group(now, true);
#if HAVE_DRV
    if (songs_pending()) songs_end(songs_heard(&s.songs, now));   /* nobody will say where the DAC stopped */
#endif
    member old[MAX_MEMBERS];
    int nold = ng;
    memcpy(old, g, sizeof old);
    for (int i = 0; i < k; i++) {   /* a receiver already in the group keeps its session */
        int j = 0;
        while (j < nold && strcmp(old[j].sel, sel[i])) j++;
        if (j < nold) { g[i] = old[j]; old[j].sel[0] = 1; }
        else { memset(&g[i], 0, sizeof g[i]); snprintf(g[i].sel, sizeof g[i].sel, "%.64s", sel[i]); g[i].st = DISCOVERING; }
    }
    for (int j = 0; j < nold; j++)
        if (old[j].sel[0] != 1 && old[j].st == CLOSING) send_close(&old[j], now);   /* leaving: one more CLOSE, then forgotten */
    ng = k;
    s.leader = -1;
    if (ng > 1) try_anew(&s.trial, false, &cfg.cycle_us);   /* SPEC 11.7: not in a group, whose streams have one cycle */
    group_caps();
    fprintf(stderr, "eta-send: %s", ng > 1 ? "group:" : "one receiver");
    for (int i = 0; i < ng && ng > 1; i++) fprintf(stderr, "%s %s", i ? "," : "", g[i].sel);
    fprintf(stderr, "\n");
    return 0;
}

#if HAVE_DRV
static void save_cycle(void)
{
    cfg.cycle_set = cfg.cycle_us;
    FILE *f = fopen(state_path("cycle_us"), "w");
    if (f) { fprintf(f, "%u\n", cfg.cycle_us); fclose(f); }
}

/* `cycle <us>` from eta-tui or the ETA tab: saved; a stream reopens at it (fixed per stream, SPEC 8.2). */
static void set_cycle(uint64_t now, uint32_t us)
{
    if (us * 2 > group_buffer_us()) { snprintf(s.last_error, sizeof s.last_error, "cycle: the %g ms buffer needs half that or less", group_buffer_us() / 1000.0); return; }
    s.last_error[0] = 0;
    s.trial.st = TRY_OFF;   /* the user's own choice from here */
    bool changed = us != cycle_us();
    cfg.cycle_us = us;
    for (int i = 0; i < ng; i++) g[i].only_500 = false;   /* asked for once more */
    save_cycle();
    fprintf(stderr, "eta-send: send cycle %u us\n", us);
    if (changed && s.streaming) stop_group(now, true);
}

/* `rx buffer <ms>`: SET to every paired receiver (SPEC 7.4); each answers with CAPS or ERROR BAD_SETTING. */
static void rx_set_buffer(uint32_t us)
{
    bool any = false;
    uint8_t bv[4], tag;
    uint8_t bn = (uint8_t)eta_buffer_set(us, bv, &tag);
    if (us < group_min_us()) { snprintf(s.last_error, sizeof s.last_error, "rx buffer: the receiver's smallest is %g ms", group_min_us() / 1000.0); return; }
    if (us < 2 * cycle_us()) { snprintf(s.last_error, sizeof s.last_error, "rx buffer: %g ms needs a send cycle of half that or less", us / 1000.0); return; }
    for (int i = 0; i < ng; i++) {
        if (!g[i].paired) continue;
        eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_SET, s.epoch);
        ADD(tag, bv, bn);
        send_ctrl(&g[i].peer);
        any = true;
    }
    if (!any) { snprintf(s.last_error, sizeof s.last_error, "rx buffer: no receiver connected"); return; }
    s.last_error[0] = 0;
    s.trial.st = TRY_OFF;
    fprintf(stderr, "eta-send: asked for a %g ms buffer\n", us / 1000.0);
}

static void ask_buffer(member *m, uint32_t us)
{
    uint8_t bv[4], tag, bn = (uint8_t)eta_buffer_set(us, bv, &tag);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_SET, s.epoch);
    ADD(tag, bv, bn);
    send_ctrl(&m->peer);
}

/* From the cable to Wi-Fi or back: ETA's defaults for it, before the next stream. True if they were asked for. */
static bool path_settings(member *m, uint64_t now)
{
    int was = s.on_wifi;
    uint32_t buffer = m->buffer_us, had = buffer;
    bool change = path_step(&s.on_wifi, s.wifi, &cfg.cycle_us, &buffer, m->buffer_min_us);
    if (s.on_wifi != was) {
        FILE *f = fopen(state_path("on_wifi"), "w");
        if (f) { fprintf(f, "%d\n", s.on_wifi); fclose(f); }
    }
    if (!change) return false;
    save_cycle();
    if (buffer != had) ask_buffer(m, buffer), ask_buffer(m, buffer);   /* twice: Wi-Fi may lose one */
    m->retry_at = now + 500 * MS;   /* its CAPS comes first */
    fprintf(stderr, "eta-send: the receiver is on %s: ETA's defaults for it, %g ms, %g ms\n", s.on_wifi ? "Wi-Fi" : "the cable", buffer / 1000.0, cfg.cycle_us / 1000.0);
    return true;
}

/* SPEC 11.7: the first stream to a new receiver failed: ETA's defaults for the next one, or back from them. */
static void change_settings(member *m, uint64_t now)
{
    bool undo = s.trial.st == TRY_UNDO;
    uint32_t cycle = cfg.cycle_us, buffer = m->buffer_us, was = buffer;
    if (!try_step(&s.trial, s.wifi, &cycle, &buffer, m->buffer_min_us)) return;
    cfg.cycle_us = cycle;
    if (buffer && buffer != was) ask_buffer(m, buffer);
    m->retry_at = now + 500 * MS;   /* its CAPS comes first */
    if (undo) say(now, "ETA's default settings didn't help; yours are back");
    else fprintf(stderr, "eta-send: the first stream failed; trying ETA's defaults: %g ms, %g ms\n", buffer / 1000.0, cycle / 1000.0);
}

/* After FIRST_OK of a first stream: does the DAC play? */
static void first_stream(const member *m, uint64_t now)
{
    if ((s.trial.st != TRY_WATCH && s.trial.st != TRY_ON) || now - m->join_at < FIRST_OK) return;
    if (!m->rx_running) {
        fprintf(stderr, "eta-send: the receiver doesn't play the stream\n");
        try_failed(&s.trial);
        stop_group(now, true);
        return;
    }
    if (s.trial.st == TRY_ON) {
        char t[96];
        save_cycle();
        snprintf(t, sizeof t, "Using ETA's default settings: %g ms, %g ms", group_buffer_us() / 1000.0, cfg.cycle_us / 1000.0);
        say(now, t);
    }
    s.trial.st = TRY_OFF;
}

/* `rx output <id> [<id>...]`: SET with one OUTPUT_ID each, in order, to the first receiver (SPEC 7.4):
 * ids are its rx_outputs. Several play in sync, the first leading (revision 1.10). */
static void rx_set_output(const char *ids)
{
    member *m = &g[0];
    if (!m->paired) { snprintf(s.last_error, sizeof s.last_error, "rx output: no receiver connected"); return; }
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_SET, s.epoch);
    for (const char *p = ids; *p;) {
        p += strspn(p, " ");
        size_t l = strcspn(p, " ");
        if (!l) break;
        ADD(ETA_TAG_OUTPUT_ID, p, (uint8_t)l);   /* status.c checked: up to 4, each under 65 bytes */
        p += l;
    }
    send_ctrl(&m->peer);
    s.last_error[0] = 0;
    fprintf(stderr, "eta-send: asked %s for output %s\n", m->rx_name[0] ? m->rx_name : "the receiver", ids);
}

/* `rx usb <ms|auto>`, for tests: the first receiver's USB block (SET BLOCK_US, revision 1.13); us, 0 = automatic. */
static void rx_set_block(uint32_t us)
{
    const member *m = &g[0];
    const char *e = !m->paired ? "no receiver connected" : !m->block_us ? "this receiver can't change its USB blocks" :
                    us > m->block_most ? "this receiver takes USB blocks of 2 ms at most" :
                    2 * us > (m->buffer_us ? m->buffer_us : 50000) ? "a USB block can be half the buffer at most" : NULL;
    s.last_error[0] = 0;
    if (e) { snprintf(s.last_error, sizeof s.last_error, "rx usb: %s", e); return; }
    uint8_t v[4];
    eta_put32(v, us);
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_SET, s.epoch);
    ADD(ETA_TAG_BLOCK_US, v, 4);
    send_ctrl(&m->peer);
    fprintf(stderr, "eta-send: asked for USB blocks of %u us (0 = automatic)\n", us);
}

/* `rx pair <id>`: let a sender in rx_waiting pair with our first receiver (SET PAIR_ID, revision 1.8); CAPS or ERROR BAD_SETTING follows. */
static void rx_pair(const char *hex)
{
    if (!g[0].paired) { snprintf(s.last_error, sizeof s.last_error, "rx pair: no receiver connected"); return; }
    uint8_t id[ETA_DEVID_LEN];
    for (int i = 0; i < ETA_DEVID_LEN; i++) {
        unsigned v = 0;
        sscanf(hex + 2 * i, "%2x", &v);   /* status.c checked the 32 hex digits */
        id[i] = (uint8_t)v;
    }
    eta_ctrl_begin(cbuf, sizeof cbuf, ETA_T_SET, s.epoch);
    ADD(ETA_TAG_PAIR_ID, id, ETA_DEVID_LEN);
    send_ctrl(&g[0].peer);
    fprintf(stderr, "eta-send: asked the receiver to pair sender %s\n", hex);
}
#endif

#if HAVE_DRV
/* The player's track that is due, in a format the DAC takes: cfg.fmt, cfg.rate and s.pfmt set.
 * DSD: as cfg.dsd says if the DAC takes that, else as PCM (eta_dsd_way); a track the DAC takes in no form is skipped.
 * A lossy song: at four times its rate if the DAC takes that (eta_up.h). */
static bool player_pick(uint64_t now)
{
    eta_phys ph;
    uint32_t r;
    for (int tries = 0; tries < 400 && s.listed && player_want(&ph, &r); tries++) {
#ifndef ETA_SEND_HOST
        uint32_t lossy = player_lossy();
        if (lossy) { player_up(lossy, eta_up_rate(lossy, &s.caps), cfg.dither != 2); continue; }
#endif
        eta_format w = eta_choose_wire(ph, r, &s.caps);
        if (ph == ETA_PHYS_DSD32) {
            eta_phys p;
            uint32_t to;
            int way = eta_dsd_way(cfg.dsd, r, &s.caps, &p, &to);
            if (way == ETA_DSD_DOP) { player_dop(); continue; }
#ifndef ETA_SEND_HOST
            if (way == ETA_DSD_PCM && player_pcm(p, to, cfg.dither != 2)) continue;
        } else if (!w && player_dsd_anew()) {
            continue;
#endif
        }
        if (!w) {
            char why[96];
            if (ph == ETA_PHYS_DSD32) snprintf(why, sizeof why, "the DAC takes no DSD at %u Hz, and no PCM made from it", r * 32);
            else snprintf(why, sizeof why, "the DAC doesn't take this track's format at %u Hz", r);
            player_unplayable(why);
            continue;
        }
        if (w != cfg.fmt || r != cfg.rate || !s.playing) fprintf(stderr, "eta-send: player: sending as %s at %u Hz\n", fmt_name((uint8_t)w), r);
        cfg.fmt = w;
        cfg.rate = r;
        s.bpf = eta_bytes_per_frame(w);
        s.pfmt = ph;
        s.fmt_wait = false;   /* the track's format counts now, not the device's */
        check_members(now);
        return true;
    }
    return false;
}
#endif

/* Between streams: is there audio to send now? (The player, the driver's sound, or a file / test signal.) */
static bool want_audio(uint64_t now)
{
    (void)now;
#if HAVE_DRV
    if (player_take_started()) unyield_all();   /* pressing play is new audio: it takes the receiver */
    s.playing = player_pick(now);
    if (s.playing) return true;
    if (cfg.player_only) return false;
    if (cfg.driver) {   /* open only for sound: an idle or silent computer leaves the receiver free */
        if (!driver_playing(now) || s.fmt_wait) { s.last_sound = 0; s.peek_last = 0; unyield_all(); return false; }
        listen_source(now);
        if (!s.last_sound || now - s.last_sound > QUIET_ANEW_NS) unyield_all();   /* quiet, then new audio */
        if (!s.last_sound || now - s.last_sound > 200 * MS) return false;
        /* a receiver plays from another sender: a short sound (a notification) mustn't cut it off.
         * Our own last stream, still open there after a dropout, is no reason to wait. */
        for (int i = 0; i < ng; i++)
            if (g[i].st != STREAMING && g[i].rstate == ETA_ST_STREAMING && g[i].rgen != g[i].gen && now - s.sound_since < TAKEOVER_SOUND_NS) return false;
    }
#endif
    return true;
}

/* While the group plays: does the source still want this stream? false once it closed it. */
static bool keep_streaming(uint64_t now)
{
#if HAVE_DRV
    eta_phys ph;
    uint32_t r;
    if (songs_streaming()) {
        const songs_tx *a = &s.songs;
        if (player_take_started()) unyield_all();
        bool more = player_want(&ph, &r) && ph == a->phys && r == a->rate;
        if (a->over ? now - g[0].join_at > 300 * MS : !s.ahead || player_songs_stop() || (!more && songs_played_out(a))) {
            stop_group(now, true);
            return false;
        }
        return true;
    }
    bool want = player_want(&ph, &r);
    if (player_take_started()) { unyield_all(); if (s.playing) want = false; }   /* a new queue: open anew */
    if (s.playing ? !want || ph != s.pfmt || r != cfg.rate : want) {
        /* paused, stopped, the end, a new format, or the player taking over from the device: close;
         * the members open again for whatever is due */
        stop_group(now, true);
        return false;
    }
    if (s.playing) return true;
    if (s.reformat) { driver_reformat(now); if (!s.streaming) return false; }
    if (cfg.driver && s.last_sound && now - s.last_sound > SILENCE_RELEASE_NS) {
        fprintf(stderr, "eta-send: only silence for 5 s; giving the receiver back until sound returns\n");
        stop_group(now, true);
        return false;
    }
    if (cfg.driver && !driver_playing(now)) {
        if (!s.drv_idle_since) s.drv_idle_since = now;
        if (now - s.drv_idle_since > 3000 * MS) {   /* Windows stopped: give the receiver back */
            fprintf(stderr, "eta-send: " HOST " stopped playing; closing the stream\n");
            stop_group(now, true);
            return false;
        }
    } else {
        s.drv_idle_since = 0;
    }
#endif
    (void)now;
    return true;
}

static void report(uint64_t now)
{
    if (now < s.next_report) return;
    s.next_report += 1000 * MS;
#if HAVE_DRV
    if (songs_streaming()) {
        fprintf(stderr, "eta-send: %.1f s sent ahead, %.1f s of it stored, gaps %u, underruns %u\n", (double)s.songs.t.next / s.songs.rate,
                songs_stored_s(&s.songs, now), g[0].counters[0], g[0].counters[3]);
        return;
    }
#endif
    const member *L = s.leader >= 0 ? &g[s.leader] : &g[0];
    fprintf(stderr, "eta-send: %.1f s sent, level %.1f ms, offset %+.1f ppm, gaps %u, late %u, underruns %u\n",
            (double)s.pos / cfg.rate, eta_clock_level_ms(&s.clk), s.clk.ppb / 1000.0,
            L->counters[0], L->counters[1], L->counters[3]);
    for (int i = 0; i < ng && ng > 1; i++) {
        const member *m = &g[i];
        if (m->st != STREAMING || m == L) continue;
        if (m->have_lag && L->have_lag)
            fprintf(stderr, "          %s: sync error %+.1f us, %u slips, gaps %u, underruns %u\n", m->rx_name,
                    (m->lag_ns - L->lag_ns) * 1e-3, m->slips, m->counters[0], m->counters[3]);
        else
            fprintf(stderr, "          %s: no lag reported yet (a receiver older than revision 1.9 doesn't sync)\n", m->rx_name);
    }
#if HAVE_DRV
#ifdef _WIN32
    if (cfg.loopback) {
        loop_stats ls = loop_get_stats();
        fprintf(stderr, "          capture: fifo %u ms, dropped %llu, repeated %llu, silent %llu frames\n", ls.fifo_ms,
                (unsigned long long)ls.dropped, (unsigned long long)ls.repeated, (unsigned long long)ls.silent);
    }
#endif
    if (cfg.driver && !s.playing) {
        drv_stats ds = drv_get_stats();
        fprintf(stderr, "          driver: level %.1f ms, silent %llu frames, resyncs %llu\n", ds.level_ms,
                (unsigned long long)ds.silent, (unsigned long long)ds.resyncs);
        drv_format df = device_format();
        eta_caps as = { 1, { { (uint8_t)cfg.fmt, cfg.rate } } };   /* what goes out carries it: no reason to stop, though another format may be chosen by now */
        if (df.known && !eta_choose_wire(df.phys, df.rate, &as)) s.reformat = true;
    }
#endif
}

#if HAVE_DRV
/* `ahead on|off`: saved; what plays goes on the new way. */
static void set_ahead(bool on, uint64_t now)
{
    FILE *f = fopen(state_path("ahead"), "w");
    if (f) { fprintf(f, "%s\n", on ? "on" : "off"); fclose(f); }
    if (on == s.ahead) return;
    s.ahead = on;
    fprintf(stderr, "eta-send: songs ahead %s\n", on ? "on" : "off");
    if (s.streaming && s.playing && (songs_streaming() || !songs_not())) stop_group(now, true);
    if (!on && !songs_pending() && g[0].st != OPENING) songs_free(&s.songs);   /* being opened: its OPEN_OK may still come. songs_end or the next live stream frees it */
}

/* ---- which network interface ---- */
#define IF_LOST (6 * SWITCH_SEC)    /* no receiver answers for this long: the next interface */
#define IF_ASK  (10 * SWITCH_SEC)   /* on Wi-Fi, between looks for the receiver on the cable */
#define MAX_IFS 24

/* From here on everything goes over this one; the receivers are looked for anew. */
static bool use_interface(const char *name, uint64_t now)
{
    static char used[80];
    net_tx n = { .fd = -1 };
    if (net_tx_open(&n, name, cfg.binding)) {
        snprintf(s.last_error, sizeof s.last_error, "can't use the network interface %.50s", name);
        return false;
    }
    fprintf(stderr, "eta-send: interface %s\n", name);
    s.last_error[0] = 0;
    stop_group(now, true);
    net_tx_close(&s.net);
    s.net = n;
    if (name != used) snprintf(used, sizeof used, "%s", name);
    cfg.iface = used;
    s.wifi = net_wifi(used);
    for (int i = 0; i < ng; i++) {
        g[i].max_packet = 0;
        g[i].status_armed = false;
        if (!g[i].have_peer_id) g[i].paired = false;
        go(&g[i], DISCOVERING);
    }
    for (int i = 0; i < s.nseen; i++) s.seen[i].at = 0;   /* their addresses are the old one's; busy_at still counts */
    s.next_hello = s.if_heard = now;
    s.lost_rounds = 0, s.lost_at = 0;
    status_interface(s.if_auto ? "auto" : used, used);
    return true;
}

static bool wired_first(const net_if *l, int n, int k, char name[80])   /* the k-th that has a link: cables, then Wi-Fi */
{
    for (int w = 0; w < 2; w++)
        for (int i = 0; i < n; i++)
            if (l[i].link && l[i].wifi == w && k-- == 0) { snprintf(name, 80, "%s", l[i].name); return true; }
    return false;
}

/* Where `auto` begins: the system's own choice if it is connected, else the first with a link, else any (its cable may come later). */
static bool first_interface(char name[80])
{
    static net_if l[MAX_IFS];
    int n = net_list(l, MAX_IFS);
    for (int i = 0; i < n; i++) if (l[i].usual && l[i].link) { snprintf(name, 80, "%s", l[i].name); return true; }
    if (wired_first(l, n, 0, name)) return true;
    if (n) snprintf(name, 80, "%s", l[0].name);
    return n;
}

/* The one after the one in use; round again at the end. False: there is no other. */
static bool next_interface(char name[80])
{
    static net_if l[MAX_IFS];
    int n = net_list(l, MAX_IFS), k = 0;
    while (wired_first(l, n, k, name) && strcmp(name, cfg.iface)) k++;
    return (wired_first(l, n, k + 1, name) || wired_first(l, n, 0, name)) && strcmp(name, cfg.iface);
}

static void save_interface(const char *choice);

/* `interface <name>|auto` */
static void choose_interface(const char *name, uint64_t now)
{
    if (s.cable_open) { net_tx_close(&s.cable); s.cable_open = false; }
    if (!strcmp(name, "auto")) {
        char best[80];
        s.if_auto = true;
        s.if_heard = now;
        bool answered = false;
        for (int i = 0; i < ng; i++) answered |= answers(&g[i]);
        if (!answered && first_interface(best) && strcmp(best, cfg.iface)) use_interface(best, now);   /* else stay: it works */
    } else if ((!strcmp(name, cfg.iface) && s.net.fd >= 0) || use_interface(name, now)) s.if_auto = false;
    else return;
    save_interface(name);
    status_interface(s.if_auto ? "auto" : cfg.iface, cfg.iface);
}

/* A CAPS on the cable while Wi-Fi is in use: is it our receiver? */
static bool ours_on_cable(const uint8_t *b, int len)
{
    eta_ctrl_hdr h;
    tlvs t;
    return len >= 4 && b[0] == ETA_MAGIC0 && b[1] == ETA_MAGIC1 && !eta_ctrl_hdr_read(b, (size_t)len, &h) && h.type == ETA_T_CAPS &&
           parse(b, (size_t)len, &t) >= 0 && has(&t, ETA_TAG_DEVICE_ID, ETA_DEVID_LEN) && g[0].have_peer_id &&
           !memcmp(t.v[ETA_TAG_DEVICE_ID], g[0].peer_id, ETA_DEVID_LEN);
}

/* `interface auto`, never while music plays: another one once no receiver answers here, and from Wi-Fi back to the cable. */
static void auto_interface(uint64_t now)
{
    if (s.net.fd < 0) {   /* interface_gone() */
        static net_if l[MAX_IFS];
        char first[80];
        if (now < s.if_next) return;
        s.if_next = now + 1000 * MS;
        status_interface("auto", "");   /* none in use, until one opens */
        for (int k = 0, n = net_list(l, MAX_IFS); wired_first(l, n, k, first) && !use_interface(first, now);) k++;
        return;
    }
    bool any = false, busy = s.streaming || updating() || (songs_pending() && now < songs_until(&s.songs));   /* it plays what it has stored */
    for (int i = 0; i < ng; i++) {
        any |= answers(&g[i]);
        busy |= g[i].st == PROBING || g[i].st == OPENING || g[i].st == STREAMING || g[i].st == CLOSING;
    }
    if (any || busy) s.if_heard = now;
    if (s.cable_open) {
        net_addr src;
        int n;
        bool ours = false;
        while ((n = net_tx_recv(&s.cable, rbuf, sizeof rbuf, &src)) > 0) ours |= ours_on_cable(rbuf, n);
        if (ours || busy || n < 0 || now - s.if_ask > 1000 * MS) {
            net_tx_close(&s.cable);
            s.cable_open = false;
            if (ours && !busy) use_interface(s.cable_name, now);
        }
        return;
    }
    if (busy || now < s.if_next) return;
    s.if_next = now + 1000 * MS;
    char name[80];
    if (!any && now - s.if_heard > IF_LOST) {
        s.if_heard = now;
        if (next_interface(name)) use_interface(name, now);
    } else if (any && s.wifi && now - s.if_ask > IF_ASK) {
        static net_if l[MAX_IFS];
        int n = net_list(l, MAX_IFS), cables = 0;
        s.if_ask = now;
        for (int i = 0; i < n; i++) cables += l[i].link && !l[i].wifi;
        if (!cables || !wired_first(l, n, s.cable_turn++ % cables, s.cable_name)) return;
        s.cable = (net_tx){ .fd = -1 };
        if (net_tx_open(&s.cable, s.cable_name, cfg.binding)) return;
        s.cable_open = true;
        net_tx wifi = s.net;
        net_addr all = net_tx_broadcast(&s.cable);
        s.net = s.cable;
        send_hello(&all);
        s.cable = s.net;
        s.net = wifi;
    }
}

/* The interface is gone (its adapter was pulled out), with `auto`: auto_interface() looks for one that is there. */
static void interface_gone(uint64_t now)
{
    snprintf(s.last_error, sizeof s.last_error, "the network interface %.50s is gone", cfg.iface);
    fprintf(stderr, "eta-send: %s; looking for another\n", s.last_error);
    stop_group(now, false);
    for (int i = 0; i < ng; i++) go(&g[i], DISCOVERING);
    net_tx_close(&s.net);
    s.if_next = now;
}

/* Kept with the --iface it was chosen under: setting ETA up again for another one counts more, but not for `auto`. */
static const char *iface_given;
static void save_interface(const char *choice)
{
    FILE *f = fopen(state_path("interface"), "w");
    if (f) { fprintf(f, "%s\n%s\n", iface_given ? iface_given : cfg.iface, choice); fclose(f); }
}

static bool saved_interface(char choice[80])
{
    char given[80] = "";
    FILE *f = fopen(state_path("interface"), "r");
    choice[0] = 0;
    if (f && (!fgets(given, 80, f) || !fgets(choice, 80, f))) choice[0] = 0;
    if (f) fclose(f);
    given[strcspn(given, "\r\n")] = choice[strcspn(choice, "\r\n")] = 0;
    return choice[0] && (!strcmp(given, cfg.iface) || !strcmp(cfg.iface, "auto"));
}
#endif

#define GROUP_WAIT_NS (300 * MS)   /* SPEC 11.4: the cycle waits this long for every member's OPEN_OK */

static void member_timers(member *m, uint64_t now, bool want)
{
    switch (m->st) {
    case FAULT:
        if (now >= m->next_hello) {
            if (m == &g[0] && switch_receiver(now)) break;
            send_hello(&m->peer);
            if (m == &g[0] && !cfg.receivers && ++s.lost_rounds >= SWITCH_LOOK) {   /* SPEC 11.5: is there another? */
                net_addr all = net_tx_broadcast(&s.net);
                send_hello(&all);
            }
            m->next_hello = now + 1000 * MS;
        }
        break;
    case READY:
#if HAVE_DRV
        if (m == &g[0] && songs_pending()) {   /* where did the DAC stop? The player goes on from there */
            if (!s.songs_wait) s.songs_wait = now;
            if (player_songs_jump() || now - s.songs_wait > 2000 * MS) songs_end(SONGS_LAST);
            break;
        }
        if (ng == 1 && (s.trial.st == TRY_WANT || s.trial.st == TRY_UNDO)) { change_settings(m, now); break; }
        if (ng == 1 && path_settings(m, now)) break;
#endif
        if (want && m->pair_ok && now >= m->retry_at && !sits_out(m)) {
            if (!m->max_packet) start_probe(m, now);
            else start_open(m, now);
        }
        break;
    case PROBING:
        if (now < m->timer) break;
        if (m->tries < 3) { m->tries++; send_probe(m, now); break; }
        m->max_packet = s.net.kind == NET_UDP ? 1500 - NET_UDP_HEADERS : 1500;   /* SPEC 8.3: what a usual link carries, */
        if (m->probe_size < m->max_packet) m->max_packet = m->probe_size;           /* and never more than was proposed */
        fprintf(stderr, "%s: no PROBE_OK at %u bytes; using %u\n", who(m), m->probe_size, m->max_packet);
        start_open(m, now);
        break;
    case OPENING:
        if (now < m->timer) break;
        if (m->tries < 5) { m->tries++; send_open(m, now); break; }
        fprintf(stderr, "%s: no OPEN_OK after 5 tries\n", who(m));
        if (ng == 1) try_failed(&s.trial);
        go(m, FAULT);
        if (count_failure(m, false, now)) return;
        break;
    case CLOSING:
        if (now < m->timer) break;
        if (++m->tries > 25) {
            if (ends()) quit(1, "receiver never reported IDLE after CLOSE");
            fprintf(stderr, "%s: never reported IDLE after CLOSE\n", who(m));
            go(m, FAULT);
            break;
        }
        send_close(m, now);
        break;
#if HAVE_DRV
    case STREAMING:
        if (ng == 1 && s.streaming) first_stream(m, now);
        break;
#endif
    default:
        break;
    }
    if (m->st == OPENING) m->last_status = now;   /* a receiver may send none while its DAC opens: T_OPEN ends this state (SPEC 12.3) */
    bool live = m->st == READY || m->st == PROBING || m->st == OPENING || m->st == STREAMING || m->st == CLOSING;
#if HAVE_DRV
    if (songs_streaming() && songs_pending() && m->st == STREAMING && now < songs_until(&s.songs)) {   /* SPEC 10.4: it plays what it has stored; ask once a second */
        if (now - m->last_status > ETA_STATUS_TIMEOUT_NS && now >= m->next_hello) {
            send_hello(&m->peer);
            m->next_hello = now + 1000 * MS;
        }
        return;
    }
#endif
    if (live && m->status_armed && now - m->last_status > ETA_STATUS_TIMEOUT_NS) {
        fprintf(stderr, "%s: no STATUS for 500 ms; last packet %llu ms ago\n", who(m), (unsigned long long)((now - m->ew.heard) / 1000000));
        if (m->st == STREAMING) member_stop(m, now, FAULT);
        else go(m, FAULT);
        m->next_hello = now;
        count_failure(m, false, now);
    }
}

static void timers(uint64_t now)
{
    gone_tick(now);
#if HAVE_DRV
    if (songs_pending()) player_songs_heard(songs_heard(&s.songs, now), now - s.songs.t.heard > 1000 * MS);
    if (g[0].st != READY) s.songs_wait = 0;
    if (s.if_auto) auto_interface(now);
#endif
#ifdef ETA_SEND_UPDATES
    update_tick(now);
    switch_tick(now);
#endif
    bool discovering = false, closing = false, starting = false, waiting = false;
    for (int i = 0; i < ng; i++) {
        discovering |= g[i].st == DISCOVERING;
        closing |= g[i].st == CLOSING;
        starting |= g[i].st == PROBING || g[i].st == OPENING;
        waiting |= g[i].st == STREAMING;   /* answered OPEN; the group hasn't started yet */
    }
    if (discovering && now >= s.next_hello && !(g[0].st == DISCOVERING && switch_receiver(now))) {   /* one broadcast HELLO serves every member still looking */
        net_addr all = net_tx_broadcast(&s.net);
        send_hello(&all);
        s.next_hello = now + 1000 * MS;
    }
    bool want = false;
    if (s.streaming) {
        report(now);
        want = keep_streaming(now);   /* members that come back join the running stream */
    } else {
        if (s.finished && !closing) exit(0);
        bool ready = false;
        /* listed: want_audio() has to look, also when no member takes what is due: the device may be at another
         * rate by now, and the player skips such a track, or has another. */
        for (int i = 0; i < ng; i++) ready |= g[i].st == READY && (g[i].pair_ok || s.listed);
        bool held = updating();
#if HAVE_DRV
        held |= songs_pending() && !waiting;   /* waiting: they have only just been agreed */
#endif
        /* starting: a DAC can take a second to open, and the sound is followed meanwhile */
        if ((ready || starting || waiting) && !s.finished && s.mode != MODE_STANDBY && !held) want = want_audio(now);
#if HAVE_DRV
        eta_phys ph;
        uint32_t r;
        if (!want && !starting && !waiting && s.playing && !songs_pending() && !player_want(&ph, &r)) {   /* stopped while nothing asks for a stream: standby, or no receiver */
            s.playing = false;
            if (cfg.driver) { choose_format(); check_members(now); }
        }
#endif
        /* another track, rate or cycle since OPEN: close, and open again for it */
        for (int i = 0; i < ng; i++) {
            member *m = &g[i];
            if ((m->st != STREAMING && m->st != OPENING) || (m->fmt == cfg.fmt && m->rate == cfg.rate && s.cycle_us == next_cycle())) continue;
            m->tries = 1;
            go(m, CLOSING);
            send_close(m, now);
            waiting = false;
            s.first_ok = 0;
        }
        /* the cycle starts once every member asked has answered OPEN, or after GROUP_WAIT_NS */
        if (waiting && !want) stop_group(now, true);
        else if (waiting && (!starting || now - s.first_ok > GROUP_WAIT_NS)) start_group(now);
    }
    for (int i = 0; i < ng; i++) member_timers(&g[i], now, want && !s.finished);
#if HAVE_DRV
    if (s.streaming && ng > 1 && s.leader >= 0 && group_buffer_us() > s.level_us + GROW_MIN_US) grow(now);
#endif
    /* revision 1.9 (SPEC 10.3): every 100 ms, each follower gets the leader's lag to hold */
    if (s.streaming && ng > 1 && now >= s.next_sync) {
        s.next_sync = now + 100 * MS;
        const member *L = s.leader >= 0 ? &g[s.leader] : NULL;
        bool fresh = L && L->have_lag && now - L->lag_at < 500 * MS;
        int32_t lag = L ? L->lag_ns : 0;
#if HAVE_DRV
        if (s.grown_at && now - s.grown_at >= GROW_HOLD) s.grown_at = 0;
        if (s.grown_at) fresh = true, lag = s.hold_ns;
#endif
        for (int i = 0; i < ng && fresh; i++) if (&g[i] != L && g[i].st == STREAMING) send_sync(&g[i], lag);
#if HAVE_DRV
        watch_sync(lag, fresh, now);
#endif
    }
#if HAVE_DRV
    if (now >= s.next_publish) { publish_status(now); s.next_publish = now + 200 * MS; }
    if (status_take_unpair()) {
        stop_group(now, true);
        for (int i = ng - 1; i >= 0; i--) if (g[i].aut) remove_member(i, now);   /* nobody chose it: it may join again */
        if (!ng || !s.chosen) set_group("", now);   /* whoever answers first, also when sel had a name by now */
        if (!cfg.receivers) save_group();
        for (int i = 0; i < ng; i++) {
            g[i].paired = false;
            g[i].have_peer_id = false;
            g[i].n_rx_wait = g[i].n_rx_out = 0;
            go(&g[i], DISCOVERING);
        }
        s.failed.n = 0;
        s.switched_from[0] = 0;
        fprintf(stderr, "eta-send: unpaired from the status socket\n");
    }
    uint32_t us = status_take_cycle(), bus = status_take_rx_buffer();
    if (us) set_cycle(now, us);
    if (bus) rx_set_buffer(bus);
    int block = status_take_rx_block();
    if (block >= 0) rx_set_block((uint32_t)block);
    int dsd = status_take_dsd();
    if (dsd >= 0) set_dsd(dsd);
    static bool queue = true;
    if (queue != eta_dec_queue) {   /* the player has taken `play album-queue` */
        queue = !queue;
        FILE *f = fopen(state_path("album_queue"), "w");
        if (f) { fprintf(f, "%s\n", queue ? "on" : "off"); fclose(f); }
        fprintf(stderr, "eta-send: album queue %s\n", queue ? "on" : "off");
    }
#ifndef ETA_SEND_HOST
    int di = status_take_dither();
    if (di >= 0) {
        use_dither(di);
        player_dsd_changed();
        FILE *f = fopen(state_path("dither"), "w");
        if (f) { fprintf(f, "%s\n", dither_names[di]); fclose(f); }
        fprintf(stderr, "eta-send: dither %s\n", dither_names[di]);
    }
    static uint64_t again;   /* live, crossfeed glides there. A song stored in the receiver is sent again, once nobody moves a slider any more */
    char fe[40];
    if (status_take_feed(fe, sizeof fe)) {
        use_feed(fe);
        again = now + 300 * MS;
        FILE *f = fopen(state_path("crossfeed"), "w");
        if (f) { fprintf(f, "%s\n", fe); fclose(f); }
    }
    if (again && now >= again) {
        again = 0;
        if (s.streaming && s.playing && songs_streaming() && s.pfmt != ETA_PHYS_DSD32) stop_group(now, true);
    }
#endif
    int sm = status_take_mode();
#ifdef ETA_SEND_HOST
    bool pressed = false;   /* no file player there */
#else
    bool pressed = player_take_pressed();   /* asked every time: one from before standby must not end it */
#endif
    if (s.mode == MODE_STANDBY || sm == MODE_STANDBY) {   /* pressing play ends standby. A song that is due doesn't: it was going, or only had to be loaded */
        eta_phys ph;
        uint32_t r;
        if (!songs_pending()) player_want(&ph, &r);   /* it is loaded, and a seek shows */
        if ((player_take_started() || pressed) && sm < 0) { sm = MODE_NORMAL; unyield_all(); }
    }
    if (sm >= 0 && sm != s.mode) {   /* saved: a restart keeps it */
        s.mode = sm;
        if (sm == MODE_STANDBY) stop_group(now, true);
        FILE *f = fopen(state_path("sender_mode"), "w");
        if (f) { fprintf(f, "%s\n", mode_names[sm]); fclose(f); }
        fprintf(stderr, "eta-send: sender %s\n", mode_names[sm]);
    }
    int as = status_take_autoswitch();
    if (as >= 0 && as == s.no_switch) {   /* saved: a restart keeps it */
        s.no_switch = !as;
        FILE *f = fopen(state_path("auto_switch"), "w");
        if (f) { fprintf(f, "%s\n", as ? "on" : "off"); fclose(f); }
        fprintf(stderr, "eta-send: switching to another receiver by itself: %s\n", as ? "on" : "off");
    }
    int ah = status_take_ahead();
    if (ah >= 0) set_ahead(ah, now);
    char ifn[80];
    if (status_take_interface(ifn, sizeof ifn)) choose_interface(ifn, now);
    char hex[2 * ETA_DEVID_LEN + 1];
    if (status_take_rx_pair(hex)) rx_pair(hex);
    char outs[4 * 66];
    if (status_take_rx_output(outs, sizeof outs)) rx_set_output(outs);
    char grp[MAX_MEMBERS * 66];
    if (status_take_group(grp, sizeof grp)) {
        if (set_group(grp, now)) snprintf(s.last_error, sizeof s.last_error, "group: at most %d receivers, names under 65 bytes", MAX_MEMBERS);
        else save_group();
    }
#endif
    if (s.give_up && now > s.give_up) quit(1, "gave up: stream never finished");
}

/* ---- setup ---- */

static void usage(void)
{
    fprintf(stderr,
        "usage: eta-send --iface <if> --format S16_LE|S24_3LE|S24_LE|S32_LE --rate <Hz> [--cycle <us>]\n"
        "                [--udp] [--max-packet <bytes>] [--seconds <n>] [--testsignal <seed> | --file <raw>]\n"
        "  --udp:  the IPv6 link-local UDP binding (SPEC 2.5; no privileges) instead of raw Ethernet.\n"
        "  --receivers <name|id>,...: play to these receivers in sync (SPEC 11.4), the first leading\n"
        "          the clock; a NAME, or 8+ hex digits of a DEVICE_ID. Default: the first to answer.\n"
        "  --file: a stereo PCM WAV (format and rate come from it), or headerless interleaved\n"
        "          stereo in the --format given. Default source: test signal, seed 1.\n"
#ifndef _WIN32
        "  --device-id-file <path>: where this sender keeps its DEVICE_ID (SPEC 11.1); made on first\n"
        "          use. Default $XDG_STATE_HOME/eta/device_id (~/.local/state/eta/device_id).\n"
#endif
#ifdef _WIN32
        "Windows: UDP only. --driver sends what Windows plays to Speakers (ETA), bit-perfect in\n"
        "         exclusive mode; --loopback <output|default> captures another output instead (not\n"
        "         bit-perfect); --list-outputs, --list-interfaces show the names to use.\n"
#endif
#ifdef __linux__
        "  --driver: send what apps play to the \"eta\" ALSA device (the ETA loopback card,\n"
        "          snd-aloop id=ETA), bit-perfect for integer formats.\n"
#endif
#if HAVE_DRV
        "  --status-socket <path>: where eta-tui finds this sender (default: the service's\n"
        "          /run/eta-send/eta-send.sock, %%LOCALAPPDATA%%\\ETA\\eta-send.sock on Windows).\n"
        "          eta-tui plays files through it: eta-tui play <files or folders>.\n"
        "  --player: no other source: send only what eta-tui plays (no --format or --rate).\n"
        "  --iface auto: the connected network the system uses; another when no receiver answers there.\n"
#endif
        );
    exit(2);
}

static void parse_args(int argc, char **argv)
{
    static const struct option o[] = {
        { "iface", 1, 0, 'i' }, { "format", 1, 0, 'f' }, { "rate", 1, 0, 'r' }, { "max-packet", 1, 0, 'm' }, { "cycle", 1, 0, 'c' },
        { "seconds", 1, 0, 's' }, { "testsignal", 1, 0, 't' }, { "file", 1, 0, 'F' }, { "udp", 0, 0, 'u' },
        { "loopback", 1, 0, 'L' }, { "list-outputs", 0, 0, 'O' }, { "list-interfaces", 0, 0, 'I' },
        { "driver", 0, 0, 'D' }, { "device-id-file", 1, 0, 'E' }, { "status-socket", 1, 0, 'S' }, { "player", 0, 0, 'P' },
        { "receivers", 1, 0, 'R' }, { 0, 0, 0, 0 },
    };
    static const struct { const char *n; eta_format f; } fm[] = {
        { "S16_LE", ETA_FMT_S16_LE }, { "S24_3LE", ETA_FMT_S24_3LE }, { "S24_LE", ETA_FMT_S24_LE }, { "S32_LE", ETA_FMT_S32_LE },
    };
    int c;
    while ((c = getopt_long(argc, argv, "", o, NULL)) != -1) {
        switch (c) {
        case 'i': cfg.iface = optarg; break;
        case 'r': cfg.rate = (uint32_t)strtoul(optarg, NULL, 10); break;
        case 'm': cfg.max_packet = (uint32_t)strtoul(optarg, NULL, 10); break;
        case 'c':
            cfg.cycle_us = (uint32_t)strtoul(optarg, NULL, 10);
            if (!eta_cycle_ok(cfg.cycle_us)) { fprintf(stderr, "eta-send: --cycle must be 125 us, or 250..4000 in steps of 250\n"); exit(2); }
            cfg.cycle_set = cfg.cycle_us;
            break;
        case 's': cfg.seconds = strtod(optarg, NULL); break;
        case 't': cfg.seed = strtoull(optarg, NULL, 0); break;
        case 'F': cfg.file = optarg; break;
        case 'u': cfg.binding = NET_UDP; break;
        case 'R': cfg.receivers = optarg; break;
#ifndef _WIN32
        case 'E': cfg.device_id_file = optarg; break;
#endif
#if HAVE_DRV
        case 'D': cfg.driver = true; break;
        case 'S': cfg.status_socket = optarg; break;
        case 'P': cfg.player_only = true; break;
#endif
#ifdef _WIN32
        case 'L': cfg.loopback = optarg; break;
        case 'O': loop_list_outputs(); exit(0);
        case 'I': net_win_list_interfaces(); exit(0);
#endif
        case 'f':
            for (size_t i = 0; i < sizeof fm / sizeof fm[0]; i++) if (!strcmp(optarg, fm[i].n)) cfg.fmt = fm[i].f;
            if (!cfg.fmt) {
                fprintf(stderr, "eta-send: format %s %s\n", optarg,
                        strstr(optarg, "DSD") || strstr(optarg, "DOP") ? "comes with DSD support (M6)" : "unknown");
                exit(2);
            }
            break;
        default: usage();
        }
    }
#ifdef _WIN32
    cfg.binding = NET_UDP;   /* no raw Ethernet without a capture driver */
#endif
    if (!cfg.iface || ((!cfg.fmt || !cfg.rate) && !cfg.file && !cfg.loopback && !cfg.driver && !cfg.player_only) || optind != argc) usage();
    if (cfg.player_only && !cfg.fmt) { cfg.fmt = ETA_FMT_S16_LE; cfg.rate = 44100; }   /* until a track sets them */
    if (cfg.max_packet && (cfg.max_packet < 64 || cfg.max_packet > ETA_MAX_PACKET)) {
        fprintf(stderr, "eta-send: --max-packet must be 64..%u\n", ETA_MAX_PACKET);
        exit(2);
    }
}

/* This sender's DEVICE_ID (SPEC 11.1): read from the file, or made from 16
 * random bytes and saved there the first time. */
#ifdef _WIN32
/* Windows has no eta_conf.c: the same file, %LOCALAPPDATA%\ETA\device_id (next to the status
 * socket and the saved settings), written to a temporary file and renamed into place. */
static int device_id(const char *path, uint8_t id[ETA_DEVID_LEN])
{
    char def[1024], tmp[1040];
    if (!path) {
        const char *base = getenv("LOCALAPPDATA");
        if (!base || !*base) { fprintf(stderr, "eta-send: LOCALAPPDATA is not set\n"); return -1; }
        snprintf(def, sizeof def, "%s\\ETA", base);
        CreateDirectoryA(def, NULL);   /* fails harmlessly when it exists */
        snprintf(def, sizeof def, "%s\\ETA\\device_id", base);
        path = def;
    }
    FILE *f = fopen(path, "rb");
    if (f) {
        size_t n = fread(id, 1, ETA_DEVID_LEN, f);
        fclose(f);
        if (n == ETA_DEVID_LEN) return 0;
    }
    if (plat_entropy(id, ETA_DEVID_LEN)) { fprintf(stderr, "eta-send: no randomness for the DEVICE_ID\n"); return -1; }
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = fopen(tmp, "wb");
    bool ok = f && fwrite(id, 1, ETA_DEVID_LEN, f) == ETA_DEVID_LEN;
    if (f && fclose(f)) ok = false;
    if (!ok || !MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
        fprintf(stderr, "eta-send: can't save %s (%lu)\n", path, GetLastError());
        DeleteFileA(tmp);
        return -1;
    }
    return 0;
}
#else
static int device_id(const char *path, uint8_t id[ETA_DEVID_LEN])
{
    char def[1024];
    if (!path) {   /* XDG Base Directory: state that outlives a restart */
        const char *xdg = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
        if (xdg && *xdg) snprintf(def, sizeof def, "%s/eta/device_id", xdg);
        else snprintf(def, sizeof def, "%s/.local/state/eta/device_id", home ? home : ".");
        for (char *p = def + 1; (p = strchr(p, '/')); p++) {   /* mkdir -p */
            *p = 0;
            mkdir(def, 0700);
            *p = '/';
        }
        path = def;
    }
    int r = eta_device_id(path, id);
    if (r) fprintf(stderr, "eta-send: %s: %s\n", path, strerror(-r));
    return r;
}
#endif

/* If f is a WAV, check it is stereo integer PCM the wire carries unchanged, set
 * format and rate from it, and leave f at the samples. Returns frames in the
 * data chunk, 0 if f isn't a WAV (rewound: raw samples), or exits on a WAV we
 * can't send bit-perfect. */
static uint64_t open_wav(FILE *f)
{
    uint8_t h[12], c[8], fmt[40];
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { rewind(f); return 0; }
    bool have_fmt = false;
    while (fread(c, 1, 8, f) == 8) {
        uint32_t n = eta_get32(c + 4);
        if (!memcmp(c, "fmt ", 4) && n >= 16 && n <= sizeof fmt) {
            if (fread(fmt, 1, n, f) != n) break;
            uint16_t tag = eta_get16(fmt), ch = eta_get16(fmt + 2), bits = eta_get16(fmt + 14);
            uint32_t rate = eta_get32(fmt + 4);
            if (tag == 0xFFFE && n >= 26) tag = eta_get16(fmt + 24);   /* extensible: sub-format GUID starts with the tag */
            eta_format w = bits == 16 ? ETA_FMT_S16_LE : bits == 24 ? ETA_FMT_S24_3LE : bits == 32 ? ETA_FMT_S32_LE : 0;
            if (tag != 1 || ch != 2 || !w || eta_get16(fmt + 12) != eta_bytes_per_frame(w))
                quit(1, "WAV must be stereo 16-, 24- or 32-bit integer PCM to send it unchanged");
            if ((cfg.fmt && cfg.fmt != w) || (cfg.rate && cfg.rate != rate))
                quit(1, "--format/--rate don't match the WAV (leave them out for a WAV)");
            cfg.fmt = w;
            cfg.rate = rate;
            have_fmt = true;
            if (n & 1) fseek(f, 1, SEEK_CUR);
        } else if (!memcmp(c, "data", 4) && have_fmt) {
            return n / eta_bytes_per_frame(cfg.fmt);
        } else if (fseek(f, (long)n + (n & 1), SEEK_CUR)) {
            break;
        }
    }
    quit(1, "not a usable WAV (no fmt or data chunk)");
}

int main(int argc, char **argv)
{
    parse_args(argc, argv);
    if (device_id(cfg.device_id_file, s.my_id)) quit(1, "can't read or save this sender's DEVICE_ID (--device-id-file sets where)");
    s.have_my_id = true;
    uint64_t wav_frames = 0;
    if (cfg.file) {
        if (!(s.src = fopen(cfg.file, "rb"))) { perror(cfg.file); return 1; }
        wav_frames = open_wav(s.src);
        if (!wav_frames && (!cfg.fmt || !cfg.rate)) quit(2, "a raw --file needs --format and --rate");
        if (wav_frames) fprintf(stderr, "eta-send: WAV, %.1f s\n", (double)wav_frames / cfg.rate);
    }
#ifdef _WIN32
    if (cfg.loopback) {
        if (loop_open(cfg.loopback, &cfg.rate)) return 1;
        if (!cfg.fmt) cfg.fmt = ETA_FMT_S32_LE;   /* provisional: the receiver's CAPS picks the real one */
    }
#endif
#if HAVE_DRV
    if (cfg.driver) {
        while (drv_open() && !stop) Sleep(1000);   /* at logon or during a driver update the device may not be there yet */
        if (stop) return 1;
        drv_format df = device_format();
        cfg.rate = df.known ? df.rate : 48000;   /* not known until an app plays to it, on Linux: driver_playing() follows it then. Files play before */
        cfg.fmt = ETA_FMT_S32_LE;   /* provisional: the receiver's CAPS picks the real one */
    }
#endif
    s.bpf = eta_bytes_per_frame(cfg.fmt);
    s.ts = (eta_ts){ cfg.seed, 0, cfg.fmt == ETA_FMT_S16_LE ? 16 : cfg.fmt == ETA_FMT_S32_LE ? 32 : 24 };
#if HAVE_DRV
    static char chosen_if[80], best_if[80];
    iface_given = cfg.iface;
    bool opened = false;
    if (saved_interface(chosen_if)) {   /* `interface`, last time */
        s.if_auto = !strcmp(chosen_if, "auto");
        if (s.if_auto && first_interface(best_if)) cfg.iface = best_if;
        else if (!s.if_auto) cfg.iface = chosen_if;
        opened = !net_tx_open(&s.net, cfg.iface, cfg.binding);
        if (!opened) { cfg.iface = iface_given; fprintf(stderr, "eta-send: back to %s\n", cfg.iface); }
    }
    if (!opened && !strcmp(cfg.iface, "auto")) {   /* --iface auto; there may be no network yet */
        s.if_auto = true;
        for (bool told = false; !(opened = first_interface(best_if) && !net_tx_open(&s.net, best_if, cfg.binding)) && !stop; Sleep(1000))
            if (!told) told = true, fprintf(stderr, "eta-send: waiting for a network interface\n");
        if (!opened) return 1;
        cfg.iface = best_if;
    }
    if (!opened)
#endif
    if (net_tx_open(&s.net, cfg.iface, cfg.binding)) return 1;
    s.wifi = net_wifi(cfg.iface);
#if HAVE_DRV
    player_init();
#ifndef _WIN32
    signal(SIGPIPE, SIG_IGN);   /* a status client that closes before its reply */
#endif
#ifdef ETA_SEND_UPDATES
    updates_init();
#endif
    status_start(cfg.status_socket ? cfg.status_socket : status_default_path());   /* eta-tui on this machine; works without it */
    status_interface(s.if_auto ? "auto" : cfg.iface, cfg.iface);
    FILE *hf = fopen(state_path("ahead"), "r");
    char hm[8] = "";
    if (hf && fscanf(hf, "%7s", hm) == 1) s.ahead = !strcmp(hm, "on");
    if (hf) fclose(hf);
    hm[0] = 0;
    if ((hf = fopen(state_path("album_queue"), "r"))) { if (fscanf(hf, "%7s", hm) == 1) eta_dec_queue = strcmp(hm, "off"); fclose(hf); }
    if (!cfg.cycle_set) {   /* the cycle eta-tui or the ETA tab chose last time; --cycle overrides it */
        FILE *f = fopen(state_path("cycle_us"), "r");
        unsigned us = 0;
        if (f && fscanf(f, "%u", &us) == 1 && eta_cycle_ok(us)) cfg.cycle_us = us;
        if (f) fclose(f);
    }
    FILE *wf = fopen(state_path("on_wifi"), "r");
    s.on_wifi = -1;
    if (wf && fscanf(wf, "%d", &s.on_wifi) != 1) s.on_wifi = -1;
    if (wf) fclose(wf);
    FILE *mf = fopen(state_path("sender_mode"), "r");
    char mn[16] = "";
    if (mf && fscanf(mf, "%15s", mn) == 1)
        for (int i = 0; i < 3; i++) if (!strcmp(mn, mode_names[i])) s.mode = i;
    if (mf) fclose(mf);
    FILE *af = fopen(state_path("auto_switch"), "r");
    char am[8] = "";
    if (af && fscanf(af, "%7s", am) == 1) s.no_switch = !strcmp(am, "off");
    if (af) fclose(af);
    FILE *df = fopen(state_path("dsd"), "r");
    char dm[16] = "";
    if (df && fscanf(df, "%15s", dm) == 1)
        for (int i = 0; i < 4; i++) if (!strcmp(dm, dsd_names[i])) cfg.dsd = i;
    if (df) fclose(df);
#ifndef ETA_SEND_HOST
    FILE *tf = fopen(state_path("dither"), "r");
    char tm_[8] = "";
    if (tf && fscanf(tf, "%7s", tm_) == 1)
        for (int i = 0; i < 3; i++) if (!strcmp(tm_, dither_names[i])) use_dither(i);
    if (tf) fclose(tf);
    FILE *cf = fopen(state_path("crossfeed"), "r");
    char cm[40] = "";
    if (cf && fgets(cm, sizeof cm, cf)) { cm[strcspn(cm, "\r\n")] = 0; use_feed(cm); }
    if (cf) fclose(cf);
#endif
    cfg.cycle_set = cfg.cycle_us;
    known_load(&s.known, state_path("known"));
    known_load(&s.out, state_path("taken_out"));
    char grp[8 * 66] = "";
    FILE *gf = cfg.receivers ? NULL : fopen(state_path("group"), "r");   /* `group` from eta-tui or the app, last time */
    if (gf) { if (!fgets(grp, sizeof grp, gf)) grp[0] = 0; grp[strcspn(grp, "\r\n")] = 0; fclose(gf); }
    if (grp[0] && set_group(grp, mono())) fprintf(stderr, "eta-send: ignoring the saved group %s\n", state_path("group"));
#endif
    s.leader = -1;
    if (cfg.receivers && set_group(cfg.receivers, mono())) quit(2, "--receivers: at most 8, each under 65 bytes");
    if (s.have_my_id) {
        char hex[2 * ETA_DEVID_LEN + 1];
        eta_devid_hex(s.my_id, hex);
        fprintf(stderr, "eta-send: device %s\n", hex);
    }
#ifdef _WIN32
    if (plat_entropy(&s.epoch, 2) || plat_entropy(&s.next_gen, 2)) { fprintf(stderr, "eta-send: no randomness\n"); return 1; }
#else
    if (getentropy(&s.epoch, 2) || getentropy(&s.next_gen, 2)) { perror("getentropy"); return 1; }
#endif
    s.limit = (uint64_t)(cfg.seconds * cfg.rate);
    if (wav_frames && (!s.limit || s.limit > wav_frames)) s.limit = wav_frames;   /* stop at the data chunk's end, not at trailing chunks */

    realtime();
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    uint64_t deadline = mono();
    if (cfg.seconds) s.give_up = deadline + (uint64_t)((cfg.seconds + 30) * 1e9);
    fprintf(stderr, "eta-send: %s (%s), %s at %u Hz, mtu %u\n", cfg.iface, cfg.binding == NET_UDP ? "UDP" : "raw Ethernet",
            fmt_name((uint8_t)cfg.fmt), cfg.rate, s.net.mtu);
    bool idle = false;
    for (;;) {
        wait_until(deadline, !idle);
        uint64_t now = mono();
        uint64_t cycle_ns = (uint64_t)cycle_us() * 1000;
        bool songs = songs_streaming();   /* the receiver's DAC keeps the time: no cycle, and nothing to spin for */
        if (songs) cycle_ns = SONGS_ROUND_NS;
        if (now - deadline >= cycle_ns) {   /* woke a cycle late or more: skip, never burst */
            if (s.streaming && !songs) s.late_cycles++;
            deadline += (now - deadline) / cycle_ns * cycle_ns;
        }
#if HAVE_DRV
        if (songs) songs_send(now); else
#endif
        if (s.streaming) send_cycle(now);
        int r = 0;
        net_addr src;
        while (s.net.fd >= 0 && (r = net_tx_recv(&s.net, rbuf, sizeof rbuf, &src)) > 0) on_packet(rbuf, r, &src, now);
        if (r < 0) {   /* e.g. the adapter was unplugged (ENXIO on macOS, ENETDOWN on Linux) */
            fprintf(stderr, "eta-send: receive failed: %s\n", strerror(-r));
#if HAVE_DRV
            if (s.if_auto) interface_gone(now); else
#endif
            quit(1, "network interface gone; restart with --iface <current interface>");
        }
        bool closing = false;
        for (int i = 0; i < ng; i++) closing |= g[i].st == CLOSING;
        if (stop && !s.streaming && !closing) quit(0, "stopped");
        timers(now);
        /* no stream opening, playing or closing: sleep, don't spin. New sound waits at most a tick. */
        idle = !s.streaming && s.mode != MODE_PRIORITY;
        for (int i = 0; i < ng && idle; i++) idle = !(g[i].st == PROBING || g[i].st == OPENING || g[i].st == STREAMING || g[i].st == CLOSING);
        if (songs_streaming() || (idle && updating())) {
            idle = true;
            deadline += songs_streaming() ? SONGS_ROUND_NS : 1 * MS;
            continue;
        }
        deadline += !idle ? cycle_ns : s.mode == MODE_STANDBY ? STANDBY_TICK_NS : IDLE_TICK_NS;
    }
}
