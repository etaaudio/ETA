/* 2.8.1's own etad behind plain functions, for the tests to run with the same inputs as the Blood code. SPDX-License-Identifier: MIT
 * Its Mac headers are 2.8.1's own stub (c/stub/mac_stub.h). */
#include <stdarg.h>
#include <sys/stat.h>
#include "begin.h"
#include "mac/Daemon/control.c"
#undef fprintf
#undef exit
#undef fopen
#undef fclose
#undef clock_gettime

/* ---- what is pure ---- */
int c_json_str(const uint8_t *s, size_t n, int utf8, uint8_t *out, size_t cap)   /* s with its NUL */
{
    (void)n;
    return json_str((char *)out, cap, (const char *)s, utf8);
}

static int text(char *o, uint8_t *out, size_t cap)   /* takes o */
{
    if (!o) return -1;
    size_t n = strlen(o);
    if (n > cap) return -2;
    memcpy(out, o, n);
    free(o);
    return (int)n;
}

static peer_list rx_list;
void c_peers_new(void) { memset(&rx_list, 0, sizeof rx_list); }
void c_peers_note(const uint8_t *mac, const uint8_t *id, uint32_t standing, const char *name, const char *detail, int32_t on, uint64_t now)
{
    peers_note(&rx_list, mac, id, (int)standing, name, detail, on, now);
}
void c_peers_age(uint64_t now) { peers_age(&rx_list, now); }
int c_peers_json(const uint8_t *pair, const char *name, uint64_t now, uint8_t *out, size_t cap)
{
    pair_rec p;
    bool have = pair && pair_decode(pair, PAIR_FILE_LEN, &p);
    return text(json_peers(&rx_list, have ? &p : NULL, name, now), out, cap);
}

/* What it says of the file, and the file it writes of that */
int c_pair_again(const uint8_t *b, size_t n, uint8_t *out, size_t cap)
{
    pair_rec p;
    if (cap < PAIR_FILE_LEN || !pair_decode(b, (ssize_t)n, &p)) return 0;
    return (int)pair_encode(&p, out);
}
int c_pair_match(const uint8_t *b, size_t n, const uint8_t *mac, const char *ifname, const uint8_t *id)
{
    pair_rec p;
    return pair_decode(b, (ssize_t)n, &p) ? pair_match(&p, mac, ifname, id) : -1;
}
/* in: 4 bytes each, usable, wifi, link, known */
int c_paths(const uint8_t *in, size_t n, int32_t pinned, int32_t only, uint8_t *out, size_t cap)
{
    path_in p[16];
    int o[16];
    for (size_t i = 0; i < n / 4; i++) p[i] = (path_in){ in[4 * i], in[4 * i + 1], in[4 * i + 2], in[4 * i + 3] };
    int k = paths_order(p, (int)(n / 4), pinned, only, o);
    for (int i = 0; i < k && (size_t)i < cap; i++) out[i] = (uint8_t)o[i];
    return k;
}
int c_failover(int32_t n, int32_t cur, uint32_t round) { return failover_pick(n, cur, round); }

/* caps: the wire format and the rate, for each. out: phys << 24 | rate */
int c_offers(const uint8_t *formats, size_t n, const uint32_t *rates, size_t rn, uint32_t *out, size_t cap)
{
    eta_caps k = { 0 };
    eta_shm_format f[ETA_SHM_FORMATS];
    for (size_t i = 0; i < n && i < rn && k.n < ETA_CAPS_MAX; i++) { k.e[k.n].format = formats[i]; k.e[k.n++].rate = rates[i]; }
    uint32_t m = caps_advertise(&k, f, ETA_SHM_FORMATS);
    for (uint32_t i = 0; i < m && i < cap; i++) out[i] = (uint32_t)f[i].phys << 24 | f[i].rate;
    return (int)m;
}

/* ---- the whole service, one for the process: a pretend network, clock and songs, as in 2.8.1's tests/test_group_mac.c ---- */
static uint64_t T = 1000000000000ull;
uint64_t mac_now(void) { return T; }
#ifdef __APPLE__
pthread_mutex_t mac_queue = PTHREAD_RECURSIVE_MUTEX_INITIALIZER;
#else
pthread_mutex_t mac_queue = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
#endif
const uint8_t etad_broadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

/* What it says and sends, for the test to take: a text, and packets as interface, address, length (2 bytes) and bytes */
static struct { char say[1 << 18]; size_t nsay; uint8_t sent[1 << 20]; size_t nsent; int code; } out_;
int c_log(FILE *f, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    int k = f == stderr ? vsnprintf(out_.say + out_.nsay, sizeof out_.say - out_.nsay, fmt, a) : vfprintf(f, fmt, a);
    va_end(a);
    if (f == stderr && k > 0 && out_.nsay + (size_t)k < sizeof out_.say) out_.nsay += (size_t)k;
    return k;
}
void c_exit(int code) { if (out_.code < 0) out_.code = code; }

static bpf_if ifs[4];
static struct { bool link; uint32_t mtu; bool there; } port[4];
static disc_rec disc[DISC_MAX];
int bpf_send(bpf_if *t, const uint8_t dst[6], const void *b, size_t n)
{
    if (out_.nsent + 9 + n > sizeof out_.sent) return 0;
    uint8_t *o = out_.sent + out_.nsent;
    o[0] = (uint8_t)(t - ifs);
    memcpy(o + 1, dst, 6);
    o[7] = (uint8_t)n; o[8] = (uint8_t)(n >> 8);
    memcpy(o + 9, b, n);
    out_.nsent += 9 + n;
    return 0;
}
/* narrowing the filter is said as a packet of no bytes */
int bpf_set_peer(bpf_if *t, const uint8_t m[6]) { return bpf_send(t, m ? m : etad_broadcast, "", 0); }
int bpf_recv(bpf_if *t, uint8_t *b, size_t n, uint8_t s[6]) { (void)t; (void)b; (void)n; (void)s; return 0; }
int iface_scan(iface_info *o, int max)
{
    int n = 0;
    for (int i = 0; i < 4 && n < max; i++) if (port[i].there) {
        o[n] = (iface_info){ .wifi = ifs[i].wifi, .link = port[i].link, .mtu = port[i].mtu };
        strcpy(o[n++].name, ifs[i].name);
    }
    return n;
}
void iface_refresh(const char *name, bool *link, uint32_t *m)
{
    for (int i = 0; i < 4; i++) if (!strcmp(ifs[i].name, name)) { *link = port[i].link; *m = port[i].mtu; }
}
bool udp_wanted(bpf_if *t, uint64_t now) { (void)t; (void)now; return false; }
int dnssd_start(dispatch_queue_t x) { (void)x; return 0; }
void dnssd_stop(void) {}
const disc_rec *dnssd_table(void) { return disc; }
bool eui64_mac(const struct in6_addr *a, uint8_t m[6]) { memcpy(m, a->s6_addr + 8, 3); memcpy(m + 3, a->s6_addr + 13, 3); m[0] ^= 2; return a->s6_addr[11] == 0xff && a->s6_addr[12] == 0xfe; }

/* the songs: song n is all bytes n + 1, ten minutes long; every third one is at 44.1 kHz */
struct dec { int n; };
volatile bool eta_dec_queue = true;
dec *dec_open(int fd, uint32_t *phys, uint32_t *rate, uint64_t *frames, const char **err, bool (*quit)(void))
{
    (void)quit; (void)err;
    dec *d = malloc(sizeof *d);
    struct stat st;
    d->n = fstat(fd, &st) ? 0 : (int)st.st_size;
    close(fd);
    *phys = ETA_SHM_PHYS_S16;
    *rate = d->n % 3 == 2 ? 44100 : 48000;
    *frames = *rate * 600ull;
    return d;
}
uint32_t dec_ready(dec *d) { (void)d; return UINT32_MAX; }
uint32_t dec_read(dec *d, uint8_t *o, uint32_t frames) { memset(o, d->n + 1, (size_t)frames * 4); return frames; }
bool dec_exact(const dec *d) { (void)d; return true; }
bool dec_lossy(const dec *d) { (void)d; return false; }
bool dec_live(const dec *d) { (void)d; return false; }
void dec_set_dop(dec *d) { (void)d; }
bool dec_set_pcm(dec *d, uint32_t phys, uint32_t rate, bool dither) { (void)d; (void)phys; (void)rate; (void)dither; return false; }
int dec_seek(dec *d, uint64_t frame) { (void)d; (void)frame; return 0; }
void dec_close(dec *d) { free(d); }

/* ---- switch.h ---- */
/* o: 4 numbers each, same_addr | busy << 1 | wifi << 2, used, since */
int c_pick(const uint64_t *o, size_t n, uint64_t lost_at, uint64_t now)
{
    switch_seen s[8];
    for (size_t i = 0; i < n / 3; i++) s[i] = (switch_seen){ o[3 * i] & 1, o[3 * i] >> 1 & 1, o[3 * i] >> 2 & 1, (int)(int64_t)o[3 * i + 1], o[3 * i + 2] };
    return switch_pick(s, (int)(n / 3), lost_at, now);
}
static epoch_watch ew_;
static known_rx kn_;
static gone_rx gn_[GONE_MAX];
static try_set tr_;
static int was_;
static sync_watch sw_;
static fail_log fl_;
void c_switch_new(void)
{
    memset(&ew_, 0, sizeof ew_); memset(&kn_, 0, sizeof kn_); memset(gn_, 0, sizeof gn_); memset(&tr_, 0, sizeof tr_); memset(&sw_, 0, sizeof sw_); memset(&fl_, 0, sizeof fl_);
    was_ = -1;
}
int c_epoch(int have, uint32_t cur, uint32_t epoch, uint64_t now)
{
    bool told = ew_.told;
    return epoch_stray(&ew_, have, (uint16_t)cur, (uint16_t)epoch, now, "etad") ? 1 + !told : 0;
}
void c_epoch_changed(uint32_t was) { epoch_changed(&ew_, (uint16_t)was); }
/* 0: use, 1: use in a group, 2: del */
int c_known(int what, const uint8_t *id, uint8_t *out, size_t cap)
{
    (void)cap;
    if (what == 2) known_del(&kn_, id, NULL); else known_use(&kn_, id, !what, NULL);
    memcpy(out, kn_.id, (size_t)kn_.n * 16);
    return kn_.n * 16;
}
/* each place: at */
int c_gone(int what, const uint8_t *id, const char *name, uint64_t now, uint64_t *out, size_t cap)
{
    (void)cap;
    int any = 0;
    if (what == 0) gone_add(gn_, id, name, now); else if (what == 1) gone_del(gn_, id); else any = gone_any(gn_, now);
    for (int i = 0; i < GONE_MAX; i++) out[i] = gn_[i].at;
    return any;
}
/* what: 0 failed, 1 anew, 2 watch, 3 step, 4 path_step. set: cycle, buffer. Returns changed | state << 1 */
int c_trial(int what, int wifi, uint32_t *set, size_t n, uint32_t min_us)
{
    (void)n;
    bool r = false;
    if (what == 0) try_failed(&tr_);
    else if (what < 3) try_anew(&tr_, what == 2, &set[0]);
    else if (what == 3) r = try_step(&tr_, wifi, &set[0], &set[1], min_us);
    else r = path_step(&was_, wifi, &set[0], &set[1], min_us);
    return r | (int)tr_.st << 1;
}
int c_sync(int newcomer, int fresh, int64_t off, uint64_t now) { return sync_failed(&sw_, newcomer, fresh, off, now); }
int c_thrice(uint64_t now) { return failed_thrice(&fl_, now); }
int c_may(int busy, uint64_t busy_at, int wifi, int used, uint64_t now) { return join_may(busy, busy_at, wifi, used, now); }

/* ---- update.c ---- */
static update_run up_;
static other_run ot_;
void c_update_new(void) { free(up_.file); memset(&up_, 0, sizeof up_); memset(&ot_, 0, sizeof ot_); }
int c_update_start(const uint8_t *file, size_t n, const char *system, const char *running, int dac, uint32_t epoch, uint32_t room, uint64_t now, uint8_t *out, size_t cap)
{
    uint8_t *f = malloc(n + 1);
    memcpy(f, file, n);
    const char *e = update_start(&up_, f, n, system, running, dac, (uint16_t)epoch, room, now);
    return text(strdup(e ? e : ""), out, cap);
}
int c_update_next(uint64_t now, uint32_t epoch, uint8_t *b, size_t cap) { return (int)update_next(&up_, now, (uint16_t)epoch, b, cap); }
static void tlvs(eta_tlv_index *t, const uint8_t *result, size_t rn, const uint8_t *place, size_t pn)
{
    memset(t, 0, sizeof *t);
    if (rn) { t->v[ETA_TAG_UPDATE_RESULT] = result; t->n[ETA_TAG_UPDATE_RESULT] = (uint8_t)rn; }
    if (pn) { t->v[ETA_TAG_UPDATE_PLACE] = place; t->n[ETA_TAG_UPDATE_PLACE] = (uint8_t)pn; }
}
void c_update_answer(const uint8_t *result, size_t rn, const uint8_t *place, size_t pn, uint64_t now)
{
    static eta_tlv_index t;
    tlvs(&t, result, rn, place, pn);
    update_answer(&up_, &t, now);
}
void c_update_caps(const char *system, const char *version, int dac, uint32_t epoch) { update_caps(&up_, system, version, dac, (uint16_t)epoch); }
int c_update_says(uint8_t *out, size_t cap)
{
    char s[400];
    snprintf(s, sizeof s, "%d %d %s", up_.st, update_percent(&up_), up_.st == UPD_FAILED ? up_.error : "");
    return text(strdup(s), out, cap);
}
int c_other_start(const char *to, const char *offered, uint32_t epoch, uint64_t now, uint8_t *out, size_t cap)
{
    const char *e = other_start(&ot_, to, offered, (uint16_t)epoch, now);
    return text(strdup(e ? e : ""), out, cap);
}
int c_other_next(int playing, uint64_t now, uint32_t epoch, uint8_t *b, size_t cap) { return (int)other_next(&ot_, playing, now, (uint16_t)epoch, b, cap); }
void c_other_answer(const uint8_t *result, size_t rn, uint64_t now)
{
    static eta_tlv_index t;
    tlvs(&t, result, rn, NULL, 0);
    other_answer(&ot_, &t, now);
}
int c_other_caps(const uint8_t *id, int ours, const char *system, uint32_t epoch, uint64_t now) { return other_caps(&ot_, id, ours, system, (uint16_t)epoch, now); }
int c_other_says(uint8_t *out, size_t cap)
{
    char s[400];
    snprintf(s, sizeof s, "%d %s %s", ot_.st, ot_.to, ot_.error);
    return text(strdup(s), out, cap);
}

/* ---- eta_up.h: a song of `left` frames, each its own number ---- */
static eta_up u_;
static uint32_t song_at, song_end;
static uint32_t song_more(void *with, uint8_t *o, uint32_t n)
{
    (void)with;
    uint32_t k = song_end - song_at < n ? song_end - song_at : n;
    for (uint32_t i = 0; i < 2 * k; i++) { uint32_t v = song_at + i / 2 < 40 ? 0 : (song_at * 2 + i) * 2654435761u; o[3 * i] = (uint8_t)(v >> 8); o[3 * i + 1] = (uint8_t)(v >> 16); o[3 * i + 2] = (uint8_t)(v >> 24); }
    song_at += k;
    return k;
}
void c_up_open(uint32_t times, int dither) { eta_up_open(&u_, times, dither); }
void c_up_song(uint32_t from, uint32_t end) { song_at = from; song_end = end; }
uint64_t c_up_from(uint64_t frame) { return eta_up_from(&u_, frame); }
void c_up_at(uint64_t frame) { eta_up_at(&u_, frame, song_more, NULL); }
uint32_t c_up_rest(void) { return eta_up_rest(&u_); }
uint32_t c_up_read(uint8_t *o, size_t cap, uint32_t n, int last) { (void)cap; return eta_up_read(&u_, song_more, NULL, o, n, last); }
uint32_t c_up_rate(uint32_t rate, const uint8_t *formats, size_t n, const uint32_t *rates, size_t rn)
{
    eta_caps k = { 0 };
    for (size_t i = 0; i < n && i < rn && k.n < ETA_CAPS_MAX; i++) { k.e[k.n].format = formats[i]; k.e[k.n++].rate = rates[i]; }
    return eta_up_rate(rate, &k);
}

/* ---- etad as it is when it starts: every variable of its files as in the program (begin.h put them in these sections) ---- */
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <mach-o/getsect.h>
#include <mach-o/loader.h>
__attribute__((section("__DATA,kept"))) static char *kept_ = NULL;
static char *mac_sect(const char *name, unsigned long *n)
{
    uint32_t i, count = _dyld_image_count();
    for (i = 0; i < count; i++) {
        const struct mach_header_64 *h = (const struct mach_header_64 *)_dyld_get_image_header(i);
        char *p;
        if (!h || h->magic != MH_MAGIC_64) continue;
        p = (char *)getsectiondata(h, "__DATA", name, n);
        if (p && *n) return p;
    }
    *n = 0;
    return NULL;
}
#else
extern char __start_etad_data[], __stop_etad_data[], __start_etad_bss[], __stop_etad_bss[];
__attribute__((section("kept"))) static char *kept_ = NULL;
#endif
void c_reset(uint64_t shm)
{
#ifdef __APPLE__
    unsigned long n = 0, nb = 0;
    char *data = mac_sect("etad_data", &n);
    char *bss = mac_sect("etad_bss", &nb);
    if (data && n) {
        if (!kept_) { kept_ = malloc(n); memcpy(kept_, data, n); }
        memcpy(data, kept_, n);
    }
    if (bss && nb) memset(bss, 0, nb);
#else
    size_t n = (size_t)(__stop_etad_data - __start_etad_data);
    if (!kept_) { kept_ = malloc(n); memcpy(kept_, __start_etad_data, n); }
    memcpy(__start_etad_data, kept_, n);
    memset(__start_etad_bss, 0, (size_t)(__stop_etad_bss - __start_etad_bss));
#endif
    out_.code = -1;
    W.shm = (eta_shm *)(uintptr_t)shm;
    W.shm_size = sizeof(eta_shm);
}
/* what was sent since the last time */
int c_sent(uint8_t *out, size_t cap)
{
    size_t n = out_.nsent < cap ? out_.nsent : cap;
    memcpy(out, out_.sent, n);
    out_.nsent = 0;
    return (int)n;
}
int c_said(uint8_t *out, size_t cap)
{
    size_t n = out_.nsay < cap ? out_.nsay : cap;
    memcpy(out, out_.say, n);
    out_.nsay = 0;
    return (int)n;
}

/* ---- sender.c on its own ---- */
static int send_first(const uint8_t dst[6], const void *b, size_t n) { return bpf_send(&ifs[0], dst, b, n); }
static int send_other(int ifi, const uint8_t dst[6], const void *b, size_t n) { return bpf_send(&ifs[ifi], dst, b, n); }
/* s: live, epoch, rate, phys, wire, cycle_us, hold, lead, parts; then for each: live, on, generation, packets, cap, address's last byte */
void c_stream(const uint32_t *s, size_t n)
{
    (void)n;
    stream_params p = { .live = s[0], .epoch = s[1], .rate = s[2], .phys = s[3], .wire = (eta_format)s[4], .cycle_us = s[5], .hold = s[6], .lead = s[7] };
    p.bpf_phys = s[3] == ETA_SHM_PHYS_S16 ? 4 : s[3] == ETA_SHM_PHYS_S24_3 ? 6 : 8;
    p.bpf_wire = eta_bytes_per_frame(p.wire);
    p.n_more = (uint8_t)(s[8] - 1);
    const uint32_t *m = s + 9;
    p.out0 = !m[0]; p.gen = (uint16_t)m[2]; p.ppc = m[3]; p.cap_frames = m[4]; p.peer[5] = (uint8_t)m[5];
    for (uint32_t i = 1; i < s[8]; i++) p.more[i - 1] = (member_params){ m[6 * i], (int8_t)m[6 * i + 1], (uint16_t)m[6 * i + 2], { 0, 0, 0, 0, 0, (uint8_t)m[6 * i + 5] }, m[6 * i + 3], m[6 * i + 4] };
    W.send = send_first;
    W.send_on = send_other;
    stream_publish(&p);
}
void c_shape(int dither, uint64_t feed) { atomic_store(&shape_dither, dither); atomic_store(&shape_feed, feed); }
void c_cycle(uint64_t now) { sender_cycle(now); }
/* what the sender told: sent_pos, sent_ns, started, gaps, underruns, late cycles, packets, 8 joined, 8 base */
void c_told(uint64_t *o, size_t n)
{
    (void)n;
    *o++ = W.sent_wire_pos; *o++ = W.sent_ns; *o++ = W.started_epoch; *o++ = W.gaps; *o++ = W.underruns; *o++ = W.late_cycles; *o++ = W.packets;
    for (int i = 0; i < 8; i++) *o++ = W.joined[i];
    for (int i = 0; i < 8; i++) *o++ = W.base[i];
}
int c_spacing(char *out, size_t cap) { (void)cap; eta_histo_snap s; eta_histo_snapshot(&W.send_h, &s); return sprintf(out, "%llu %u", (unsigned long long)s.n, s.max); }
/* eta_shm.h's own view of the memory: offsets of its fields, and what etad reads there */
int c_layout(uint64_t *o, size_t n)
{
    const size_t at[] = { sizeof(eta_shm), offsetof(eta_shm, caps_seq), offsetof(eta_shm, caps_generation), offsetof(eta_shm, n_formats), offsetof(eta_shm, device_name),
        offsetof(eta_shm, formats), offsetof(eta_shm, link_state), offsetof(eta_shm, daemon_heartbeat), offsetof(eta_shm, rate_offset_ppb), offsetof(eta_shm, buffer_ms),
        offsetof(eta_shm, read_pos), offsetof(eta_shm, stream_base), offsetof(eta_shm, source_override), offsetof(eta_shm, io_running), offsetof(eta_shm, format_epoch),
        offsetof(eta_shm, phys), offsetof(eta_shm, rate), offsetof(eta_shm, bytes_per_frame), offsetof(eta_shm, ring_frames), offsetof(eta_shm, bit_perfect),
        offsetof(eta_shm, anchor), offsetof(eta_shm, timebase), offsetof(eta_shm, write_pos), offsetof(eta_shm, plugin_heartbeat), offsetof(eta_shm, late_io),
        offsetof(eta_shm, overwrites), offsetof(eta_shm, ring), sizeof(eta_anchor), offsetof(eta_anchor, sample), offsetof(eta_anchor, host), offsetof(eta_anchor, ppb) };
    size_t k = sizeof at / sizeof at[0];
    for (size_t i = 0; i < k && i < n; i++) o[i] = at[i];
    return (int)k;
}
uint64_t c_peek(uint64_t h, uint64_t at) { uint64_t v; memcpy(&v, (const char *)(uintptr_t)h + at, 8); return v; }
void c_poke(uint64_t h, uint64_t at, uint32_t v) { memcpy((char *)(uintptr_t)h + at, &v, 4); }

/* ---- ahead.c ---- */
void c_ahead_open(uint32_t grant, uint64_t now) { W.send = send_first; ahead_open(&W.sp, grant, now); }   /* the stream as c_stream gave it */
void c_ahead_none(void) { ahead_none(); }
void c_ahead_status(uint64_t played, uint64_t arrived, int running, uint64_t now) { ahead_status(played, arrived, running, now); }
void c_ahead_nack(const uint8_t *v, size_t n, uint64_t now) { ahead_nack(v, (int)n, now); }
void c_ahead_over(uint64_t played) { ahead_over(played); }
int c_ahead_put(const uint8_t *in, size_t n, uint32_t frames) { (void)n; return ahead_put(in, frames); }
int c_ahead_send(uint64_t now) { return ahead_send(now); }
/* on, over, where, until, heard, room, played out, stored seconds */
void c_ahead_told(uint64_t now, uint64_t *o, size_t n)
{
    (void)n;
    uint64_t at = 0;
    o[0] = ahead_on(); o[1] = ahead_is_over(&at); o[2] = at; o[3] = ahead_until(); o[4] = ahead_heard(now); o[5] = ahead_room(); o[6] = ahead_played_out();
    double s = ahead_stored_s(now);
    memcpy(&o[7], &s, 8);
}

/* ---- control.c: its files, its cards, and what comes in ---- */
static struct { char name[40]; uint8_t b[2048]; size_t n; bool there; } file_[48];
static bool full_;   /* the disk: nothing can be saved */
static char *writes_;
static size_t nwrites_;
static char to_[40];
static const char *base(const char *path) { const char *s = strrchr(path, '/'); return s ? s + 1 : path; }
static int file_at(const char *path, bool add)
{
    int room = -1;
    for (int i = 0; i < 48; i++) {
        if (file_[i].there && !strcmp(file_[i].name, base(path))) return i;
        if (!file_[i].there && room < 0) room = i;
    }
    if (!add || room < 0) return -1;
    snprintf(file_[room].name, sizeof file_[room].name, "%s", base(path));
    file_[room].there = true;
    return room;
}
int c_state_save(const char *path, const void *b, size_t n)
{
    int i = full_ ? -1 : file_at(path, true);
    if (i < 0 || n > sizeof file_[i].b) return -ENOSPC;
    memcpy(file_[i].b, b, file_[i].n = n);
    return 0;
}
ssize_t c_state_load(const char *path, void *b, size_t cap)
{
    int i = file_at(path, false);
    if (i < 0) return -ENOENT;
    size_t n = file_[i].n < cap ? file_[i].n : cap;
    memcpy(b, file_[i].b, n);
    return (ssize_t)n;
}
int c_device_id(const char *path, unsigned char id[16])
{
    if (c_state_load(path, id, 16) == 16) return 0;
    memset(id, 0x5e, 16);
    return c_state_save(path, id, 16);
}
int c_host_id(uint8_t *id) { memset(id, 0x57, 16); return 0; }
int c_unlink(const char *path)
{
    int i = file_at(path, false);
    if (i < 0) { errno = ENOENT; return -1; }
    file_[i].there = false;
    return 0;
}
FILE *c_fopen(const char *path, const char *how)
{
    int i = file_at(path, false);
    if (how[0] == 'r') return i < 0 || !file_[i].n ? NULL : fmemopen(file_[i].b, file_[i].n, "rb");
    if (full_) return NULL;
    snprintf(to_, sizeof to_, "%s", base(path));
    return open_memstream(&writes_, &nwrites_);
}
int c_fclose(FILE *f)
{
    int r = fclose(f);
    if (to_[0]) { c_state_save(to_, writes_, nwrites_); free(writes_); }
    to_[0] = 0;
    return r;
}
int c_clock(int clock, struct timespec *t) { (void)clock; t->tv_sec = (time_t)(T / 1000000000); t->tv_nsec = (long)(T % 1000000000); return 0; }
static uint16_t chance_[2];
static int nchance_;
void c_random(void *b, size_t n) { memset(b, 0x5e, n); if (n == 2) memcpy(b, &chance_[nchance_++ & 1], 2); }

void c_file(const char *name, const uint8_t *b, size_t n) { c_state_save(name, b, n); }
void c_full(int on) { full_ = on; }
/* each file: its name with its NUL, its length (4 bytes) and bytes, by name */
int c_files(uint8_t *o, size_t cap)
{
    size_t at = 0;
    char last[40] = "";
    for (;;) {
        int k = -1;
        for (int i = 0; i < 48; i++) if (file_[i].there && strcmp(file_[i].name, last) > 0 && (k < 0 || strcmp(file_[i].name, file_[k].name) < 0)) k = i;
        if (k < 0 || at + 44 + file_[k].n > cap) return (int)at;
        strcpy(last, file_[k].name);
        strcpy((char *)o + at, last);
        at += strlen(last) + 1;
        eta_put32(o + at, (uint32_t)file_[k].n);
        memcpy(o + at + 4, file_[k].b, file_[k].n);
        if (!strcmp(last, "caps")) for (int f = 0; f < 2; f++) {   /* what was in its two names before: strcpy left it after the NUL */
            char *s = (char *)o + at + 4 + 64 * f;
            size_t k_ = strnlen(s, 64), end = file_[k].n < 64u * (f + 1) ? file_[k].n : 64u * (f + 1);
            if (64 * f + k_ < end) memset(s + k_, 0, end - 64 * f - k_);
        }
        at += 4 + file_[k].n;
    }
}

/* a card as it is now: 4 of them, en3 and en5 on the cable, en0 on Wi-Fi, en7 on the cable */
void c_card(uint32_t i, int there, int link, uint32_t mtu) { port[i].there = there; port[i].link = link; port[i].mtu = mtu; }
void c_time(uint64_t now) { T = now; }
void c_start(const char *interface, uint32_t n, uint32_t closed, uint32_t epoch, uint32_t gen)   /* closed: a bit for each that can't be opened */
{
    static const char *const names[] = { "en3", "en5", "en0", "en7" };
    static char how[32];
    static etad_cfg cfg = { "/state", how };
    snprintf(how, sizeof how, "%s", interface);
    chance_[0] = (uint16_t)epoch; chance_[1] = (uint16_t)gen;
    for (int i = 0; i < 4; i++) {
        memset(&ifs[i], 0, sizeof ifs[i]);
        ifs[i].fd = closed >> i & 1 ? -1 : 100 + i;
        ifs[i].ufd = -1;
        ifs[i].mtu = port[i].mtu;
        ifs[i].wifi = i == 2;
        strcpy(ifs[i].name, names[i]);
        snprintf(ifs[i].label, sizeof ifs[i].label, "%s \"%s\"", i == 2 ? "Wi-Fi" : "USB LAN", names[i]);
    }
    control_start(&cfg, ifs, (int)n);
}
void c_packet(uint32_t on, const uint8_t *b, size_t n, const uint8_t *from) { on_packet((int)on, b, (int)n, from, T); }
void c_tick(void) { tick(); }
void c_wake(void) { control_wake(); }
void c_stop(void) { control_stop_and_exit(); }
int c_code(void) { return out_.code; }
char *c_reply_for(char *cmd);
int c_command(const uint8_t *line, size_t n, uint8_t *out, size_t cap)
{
    char cmd[640] = { 0 };
    memcpy(cmd, line, n < sizeof cmd - 1 ? n : sizeof cmd - 1);
    return text(c_reply_for(cmd), out, cap);
}
int c_histo(uint8_t *out, size_t cap) { return text(control_histo_csv(), out, cap); }
/* reading from it failed: control_start's own handler, whose block isn't compiled here. 1: it isn't read any more */
int c_failed(uint32_t ifi, int err)
{
    int r = -err;
    if (r < 0 && (!in_use((int)ifi) || (c.songs && c.st == STREAMING) || rx_taken())) {
        c_log(stderr, "etad: %s: %s; restarting once nothing plays\n", c.ifs[ifi].name, strerror(-r));
        dead_if = c.ifs[ifi].name;
        return 1;
    }
    c_log(stderr, "etad: %s: %s; exiting so launchd restarts us\n", c.ifs[ifi].name, strerror(-r));
    c_exit(1);
    return 0;
}
/* DNS-SD: what is announced. on: the card's place, 4: this Mac itself */
void c_announce(uint32_t i, int used, const uint8_t *id, const char *name, int raw, uint32_t on, const uint8_t *mac, uint64_t last)
{
    static const char *const names[] = { "en3", "en5", "en0", "en7", "" };
    disc_rec *d = &disc[i];
    *d = (disc_rec){ .used = used, .have_txt = true, .have_id = true, .have_addr = mac != NULL, .udp = true, .raw = raw, .v1 = true, .last_ns = last };
    memcpy(d->id, id, 16);
    snprintf(d->name, sizeof d->name, "%s", name);
    strcpy(d->ifname, names[on]);
    if (mac) {
        uint8_t *a = d->addr.s6_addr;
        a[0] = 0xfe; a[1] = 0x80;
        memcpy(a + 8, mac, 3); a[8] ^= 2; a[11] = 0xff; a[12] = 0xfe; memcpy(a + 13, mac + 3, 3);
    }
}
int c_update_with(const uint8_t *b, size_t n, int check, uint8_t *out, size_t cap)
{
    uint8_t *f = malloc(n + 1);
    memcpy(f, b, n);
    eta_update what;
    const char *e = NULL;
    memset(&what, 0, sizeof what);
    control_update(f, n, check ? &what : NULL, &e);
    return text(strdup(e ? e : ""), out, cap);
}
/* what the player asks. o: the way, format, rate and dither of a DSD file; a lossy song's rate and dither; whether it takes phys at rate */
void c_asks(uint32_t phys, uint32_t rate, uint32_t *o, size_t n)
{
    (void)n;
    bool d = false;
    o[1] = o[2] = 0;
    o[0] = (uint32_t)control_dsd_way(rate, &o[1], &o[2], &d); o[3] = d;
    d = false;
    o[4] = control_up_rate(rate, &d); o[5] = d;
    o[6] = control_takes(phys, rate);
}
void c_skips(uint32_t rate, uint32_t dsd) { control_skips(rate, dsd); }
int c_g(double v, uint8_t *out, size_t cap) { return snprintf((char *)out, cap, "%g", v); }
/* what 2.8.1's own test sets by hand: the user's cycle, a receiver played to before, the place where the paired one was last */
void c_set_cycle(uint32_t us) { c.cycle_us = us; }
void c_played(const uint8_t *id) { known_use(&c.known, id, true, "known"); }
void c_hop(const char *name) { strlcpy(c.pr.ifname, name, sizeof c.pr.ifname); c.pinned = -1; go(DISCOVERING); }
void c_measured(int64_t saved, int64_t now, const char *dac)   /* the clock: saved, and as it is measured now; the DAC it was for */
{
    if (saved >= 0) { c.saved_ppb = saved; c.saved_integral = (double)saved / 1000; }
    if (now >= 0) c.clk.ppb = now;
    if (dac) strcpy(c.dac_name, dac);
}
void c_leads(int i) { grp.leader = i; }
void c_histo_add(uint32_t us) { eta_histo_add(&W.send_h, us); }
