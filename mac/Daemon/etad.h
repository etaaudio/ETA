/* etad internals (design items 38-45). SPDX-License-Identifier: MIT
 *
 * Threads:
 *   sender  (time-constraint)  sender.c: the 500 us cycle; reads the shm ring
 *   control (serial dispatch)  control.c: state machine, packets in, timers, XPC work
 *   source  (normal)           source_test.c: only while `eta play` feeds the ring
 * Control -> sender: stream params under a sequence counter (W.sp_seq).
 * Sender -> control: atomics (sent_wire_pos, counters). */
#ifndef ETAD_H
#define ETAD_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <dispatch/dispatch.h>
#include <netinet/in.h>
#include <sys/types.h>
#include "eta_format.h"
#include "eta_histo.h"
#include "eta_proto.h"
#include "eta_shm.h"

#define ETAD_MAX_IF 16

/* ---- transport_bpf.c ---- */
typedef struct {
    int fd;
    char name[16];
    char label[64];           /* user-visible name, e.g. "USB 10/100/1000 LAN", "Wi-Fi" */
    bool wifi;
    uint8_t mac[6];
    uint32_t mtu;
    uint8_t *rbuf;
    size_t rcap, rlen, roff;
    /* the UDP binding (SPEC 2.5) on the same interface */
    int ufd;                  /* -1: none */
    uint32_t ifindex;
    int bcasts;               /* HELLO broadcasts in a row that found nobody to stay with */
    uint64_t last_bcast;
    struct { uint8_t key[6]; struct in6_addr ip; } udp[8];   /* receivers heard over UDP; udp_n counts on, the oldest goes */
    unsigned udp_n;
} bpf_if;
/* A receiver on UDP goes by a 6-byte key wherever a raw one goes by its MAC: the last 6 bytes that identify its
 * link-local address, with the group bit set. No MAC a frame comes from has that bit, so the two can't be mixed up. */
static inline bool is_udp(const uint8_t key[6]) { return key[0] & 1; }
void udp_key(const struct in6_addr *ip, uint8_t key[6]);
void udp_open(bpf_if *t);                                          /* bpf_open does it; apart for the test */
bool udp_wanted(bpf_if *t, uint64_t now);   /* at each HELLO broadcast: also over UDP? (raw Ethernet answers first: SPEC 11.2) */

/* An Ethernet-type BSD interface (en*): wired or Wi-Fi. No root needed. */
typedef struct {
    char name[16];
    char label[64];
    bool wifi, link;
    uint32_t mtu;
} iface_info;

extern const uint8_t etad_broadcast[6];
int  bpf_open(const char *ifname, bpf_if *t);                       /* 0 or -errno (logged) */
int  bpf_set_peer(bpf_if *t, const uint8_t mac[6]);                 /* narrow the filter after pairing; NULL: any sender */
int  bpf_send(bpf_if *t, const uint8_t dst[6], const void *buf, size_t len);
int  bpf_recv(bpf_if *t, uint8_t *buf, size_t cap, uint8_t src[6]); /* >0 len, 0 none, -errno */
void bpf_close(bpf_if *t);
int  iface_scan(iface_info *out, int max);                         /* every en* wired or Wi-Fi interface, up */
void iface_refresh(const char *name, bool *link, uint32_t *mtu);   /* current link state and MTU */

/* ---- json.c ---- */
/* Append a JSON string literal for s (quotes included). Control characters are
 * escaped; bytes >= 0x80 pass through when utf8 is set (trusted UTF-8, e.g.
 * macOS labels), else become '?' (names from the network). Returns the length
 * written, or -1 if it doesn't fit. */
int  json_str(char *out, size_t cap, const char *s, bool utf8);
/* The `interfaces` reply (docs/status-socket.md). selected: index into f, or -1. */
char *json_interfaces(const iface_info *f, int n, const char *mode, int selected);   /* malloc'd */

/* ---- peers.c: receivers heard recently (docs/status-socket.md: peers) ---- */
#define PEERS_MAX 16
enum { PEER_PAIRED, PEER_AVAILABLE, PEER_REFUSED, PEER_DISCOVERED };
typedef struct {
    char id[2 * ETA_DEVID_LEN + 1];   /* DEVICE_ID hex when known (SPEC 11.1), else the MAC string */
    uint8_t mac[6];           /* all zero: only announced by DNS-SD, never heard */
    bool has_id;
    uint8_t devid[ETA_DEVID_LEN];
    char name[64], detail[64];   /* CAPS NAME, DAC_NAME ("" if unknown) */
    int status;               /* PEER_* when last heard */
    int ifi;                  /* index into the BPF interfaces it was heard on; -1 unknown */
    uint64_t last_ns;
} peer_seen;
typedef struct { peer_seen e[PEERS_MAX]; int n; } peer_list;   /* newest first */
/* Insert or refresh a device, found by DEVICE_ID when both sides have one, else by MAC.
 * devid NULL: none in this message. name/detail NULL keep what was known. Full: the oldest goes. */
void peers_note(peer_list *l, const uint8_t mac[6], const uint8_t *devid, int status, const char *name, const char *detail, int ifi,
                uint64_t now);
void peers_age(peer_list *l, uint64_t now);                        /* drop entries older than 60 s */
const peer_seen *peers_find(const peer_list *l, const char *id);

/* ---- pairing.c: the pair record, moving peers, paths, failover (SPEC 11.1, 11.2) ---- */
enum { BIND_RAW, BIND_UDP };
typedef struct {
    bool paired, has_id;
    uint8_t id[ETA_DEVID_LEN];   /* the receiver's DEVICE_ID, if it sent one */
    uint8_t mac[6];           /* its last address */
    char ifname[16];          /* the interface it was last reached on; "" from a revision 1.2 file */
    uint8_t binding;          /* BIND_RAW, or BIND_UDP: mac is then its key (is_udp) */
} pair_rec;
#define PAIR_FILE_LEN 41
size_t pair_encode(const pair_rec *p, uint8_t out[PAIR_FILE_LEN]);
bool   pair_decode(const uint8_t *b, ssize_t n, pair_rec *p);   /* accepts the revision 1.2 6-byte file */
/* A CAPS from mac on ifname, with DEVICE_ID devid (NULL: none): the paired receiver where
 * it was (PM_PEER), the paired receiver somewhere else (PM_MOVE), or not ours. */
enum { PM_STRANGER, PM_PEER, PM_MOVE };
int pair_match(const pair_rec *p, const uint8_t mac[6], const char *ifname, const uint8_t *devid);
typedef struct { bool usable, wifi, link, known; } path_in;   /* per interface; known: the receiver was heard or announced there */
/* Paths to the paired receiver in SPEC 11.2 order, as interface indices into out.
 * pinned: the current interface (always listed), -1 none. only: the user's pinned interface, -1 auto. */
int paths_order(const path_in *in, int n, int pinned, int only, int *out);
/* Failover: the path (index into the ordered list) to try in T_HELLO round `round` of
 * FAULT besides the current one cur (-1 none): the others in order, round-robin. -1: none. */
int failover_pick(int npaths, int cur, unsigned round);

/* The `peers` reply. paired NULL when unpaired. malloc'd. */
char *json_peers(const peer_list *l, const pair_rec *paired, const char *paired_name, uint64_t now);

/* ---- dnssd.c: DNS-SD browse for _eta._udp (SPEC 2.6) ---- */
#define DISC_MAX 16
typedef struct {
    bool used, have_txt, have_id, have_addr, udp, raw, v1;
    char name[64];            /* instance name: for people only (SPEC 2.6: identify by id) */
    uint32_t ifindex;
    char ifname[16];          /* "" for kDNSServiceInterfaceIndexLocalOnly */
    uint8_t id[ETA_DEVID_LEN];
    struct in6_addr addr;     /* its IPv6 address on that interface, link-local preferred */
    uint64_t last_ns;         /* last announcement or answer (etad_now_ns clock) */
} disc_rec;
int  dnssd_start(dispatch_queue_t q);          /* browse on q; 0, or -1 if mDNSResponder is unavailable */
void dnssd_stop(void);
const disc_rec *dnssd_table(void);             /* DISC_MAX entries (check used); read only on q */
bool dnssd_parse_txt(const void *txt, uint16_t len, disc_rec *r);   /* true if it has a valid id */
bool eui64_mac(const struct in6_addr *a, uint8_t mac[6]);           /* a MAC from an EUI-64 interface id */

/* ---- sender.c ---- */
#define ETAD_MAX_MEMBERS 8     /* revision 1.9: receivers in a group (SPEC 11.4) */
typedef struct {               /* a group member after the first: its own session, the group's audio */
    bool live;                 /* in the stream now */
    int8_t ifi;                /* the interface it answers on (W.send_on) */
    uint16_t gen;
    uint8_t peer[6];
    uint32_t ppc, cap_frames;
} member_params;

typedef struct {
    bool live;
    uint32_t epoch;            /* +1 per stream: the sender restarts its positions */
    uint16_t gen;
    uint8_t peer[6];
    uint32_t rate, phys;
    eta_format wire;
    uint16_t bpf_phys, bpf_wire;
    uint32_t ppc, cap_frames;
    uint32_t cycle_us;         /* SPEC 1.6: the send cycle, 125..4000 us */
    bool hold;                 /* the plug-in's IO stopped a moment ago: send silence on the timeline (ETA_IO_HOLD_NS) */
    /* revision 1.9, a group (SPEC 11.4): gen, peer, ppc and cap_frames above are the first receiver's */
    bool out0;                 /* the first receiver isn't in the stream now; the others play on */
    uint8_t n_more;
    member_params more[ETAD_MAX_MEMBERS - 1];
} stream_params;

typedef struct {
    eta_shm *shm;
    size_t shm_size;
    /* the pinned interface's send; tests replace it */
    int (*send)(const uint8_t dst[6], const void *buf, size_t len);
    int (*send_on)(int ifi, const uint8_t dst[6], const void *buf, size_t len);   /* the other group members */
    /* control -> sender */
    _Atomic uint32_t sp_seq;
    stream_params sp;
    /* sender -> control */
    _Atomic uint64_t sent_wire_pos;   /* wire position just past the last frame sent */
    _Atomic uint64_t sent_ns;         /* when they left, on etad_now_ns's clock */
    _Atomic uint32_t started_epoch;   /* stream epoch whose first cycle has run */
    _Atomic uint64_t gaps, underruns, late_cycles, packets;
    /* revision 1.9 (SPEC 11.4): member i (0 = the first receiver) joined the stream at wire position base[i];
     * joined[i] = its generation + 1 once it has, 0 before */
    _Atomic uint32_t joined[ETAD_MAX_MEMBERS];
    _Atomic uint64_t base[ETAD_MAX_MEMBERS];
    eta_histo send_h;                 /* send spacing, us */
} etad_t;
extern etad_t W;

void stream_publish(const stream_params *p);   /* control */
void sender_cycle(uint64_t now_ticks);         /* one cycle; tests call it with a fake clock */
void sender_start(void);                       /* the real thread */
uint64_t etad_ns_to_ticks(uint64_t ns);
uint64_t etad_now_ns(void);

/* ---- caps.c ---- */
/* Physical formats to advertise for a receiver's CAPS: every (phys, rate) the
 * wire can carry losslessly, plus float, rates ascending. Returns the count. */
uint32_t caps_advertise(const eta_caps *c, eta_shm_format *out, uint32_t max);
void     caps_publish(eta_shm *shm, const eta_shm_format *f, uint32_t n, const char *name);
eta_phys phys_of(uint32_t shm_phys);

/* ---- control.c ---- */
typedef struct {
    const char *state_dir;
    const char *interface;    /* "auto" or a name */
} etad_cfg;
void control_start(const etad_cfg *cfg, bpf_if *ifs, int nifs);
void control_stop_and_exit(void);              /* SIGTERM: CLOSE, save clock, exit */
char *control_status_json(void);               /* malloc'd; runs on the control queue */
char *control_interfaces_json(void);           /* malloc'd */
int  control_set_interface(const char *name, const char **err);   /* "auto" or a name; 0, or -1 with *err */
char *control_histo_csv(void);
int  control_pair_reset(void);
char *control_peers_json(void);                /* malloc'd */
int  control_set_failover(bool on);            /* SPEC 11.2; persisted; 0 or -errno (saving) */
enum { DSD_AUTO, DSD_NATIVE, DSD_DOP };
extern const char *const dsd_names[3];          /* "auto", "native", "dop" */
int  dsd_parse(const char *s);                  /* DSD_* or -1 */
int  control_set_dsd(int mode);                 /* DSD files: native, DoP or auto; persisted; 0 or -errno */
bool control_dsd_use_dop(uint32_t word_rate);   /* for a DSD file at this word rate (any thread but control's) */
enum { SENDER_PRIORITY, SENDER_NORMAL, SENDER_STANDBY };
extern const char *const sender_modes[3];
int control_sender_mode(void);
extern _Atomic int sender_pace;   /* sender.c's thread: the `sender` mode, set by control.c */
int control_set_sender_mode(const char *name, const char **err);   /* `sender priority|normal|standby` */
int  control_set_cycle(uint32_t us, const char **err);   /* SPEC 1.6; persisted; restarts a running stream */
/* SPEC 7.4: ask the paired receiver for a buffer level (0 = leave it) and/or a device (NULL = leave it). */
int  control_rx_set(uint32_t buffer_us, const char *output_id, const char **err);
int  control_rx_pair(const char *device_id_hex, const char **err);   /* revision 1.8: SET PAIR_ID */
int  control_pair(const char *id, const char **err);   /* 0, or -1 with *err */
/* Revision 1.9: the receivers to play to, "a,b,..." (NAME or DEVICE_ID hex), the first leading the clock;
 * "" = one receiver, as before groups. Persisted. 0, or -1 with *err. */
int  control_set_group(const char *list, const char **err);

/* ---- status_sock.c: /var/run/eta/etad.sock (docs/status-socket.md) ---- */
int  status_sock_open(void);                   /* as root, before dropping privileges */
void status_sock_start(void);                  /* serve on a dispatch source */
/* play: source_test.c asks control to stream; returns 0 or -1 with *err set */
void control_wake(void);

/* ---- source_test.c ---- */
#define PLAY_MAX_TRACKS 200
typedef struct {
    bool file;
    int n;                                 /* file: tracks, played in order */
    int start;                             /* file: the track to begin with */
    int fd[PLAY_MAX_TRACKS];               /* opened by `eta` as the user (etad can't see their files) */
    char name[PLAY_MAX_TRACKS][128];
    uint64_t seed;
    uint32_t phys, rate;                   /* testsignal */
    double seconds;
} play_req;
typedef struct {
    bool active, paused;
    char name[128];
    int index, count;
    uint32_t phys, rate;
    uint32_t dsd_rate;                     /* a DSD file: its DSD rate (e.g. 11289600), sent as DoP or native; else 0 */
    bool dop;
    double position_s, duration_s;
} play_status;
int  play_start(const play_req *r, const char **err);   /* takes the descriptors */
void play_stop(void);
void play_pause(void);
void play_resume(void);
void play_skip(int dir);                   /* +1 next, -1 previous (or restart after 3 s) */
void play_seek(double s);                  /* to s seconds into the current track */
bool play_active(void);
bool play_ready(void);    /* eta play has published its format (control may open a stream) */
bool play_paused(void);
const char *play_name(void);
void play_info(play_status *o);

/* ---- decode.c: lossless files (WAV, AIFF, CAF, FLAC, ALAC) as integer PCM, DSD files (DSF, DFF) as native DSD, exactly ---- */
typedef struct dec dec;
/* Takes ownership of fd. Sets ETA_SHM_PHYS_S16/S24_3/S32, the rate and the length; NULL with *err. */
uint8_t *ram_load(int fd, size_t *size);   /* the whole file in memory (malloc'd), or NULL */
dec     *dec_open(int fd, uint32_t *phys, uint32_t *rate, uint64_t *frames, const char **err);   /* closes fd */
dec     *dec_open_mem(uint8_t *ram, size_t size, uint32_t *phys, uint32_t *rate, uint64_t *frames, const char **err);   /* owns ram */
uint32_t dec_read(dec *d, uint8_t *out, uint32_t frames);   /* frames read; fewer at the end */
void     dec_set_dop(dec *d);   /* a DSD file as DoP from now: ETA_SHM_PHYS_S24_3 at 2x the rate, 2x the frames */
int      dec_seek(dec *d, uint64_t frame);
void     dec_close(dec *d);

#endif
