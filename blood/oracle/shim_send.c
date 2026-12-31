/* 2.8.1's sender behind plain functions, as shim.c. c/send_*: its files, unchanged but for the names they include and one line in
 * send_main.c. SPDX-License-Identifier: MIT
 *
 * That line: parse() clears t->n too. 2.8.1 doesn't, and on_caps looks for BLOCK_MAX_US by its length alone: a CAPS with BLOCK_US and without
 * BLOCK_MAX_US (revisions 1.13 to 1.17) after one with both (1.18) crashes it. eta.proto reads no tag that isn't there.
 *
 * eta-send's whole main() runs here as a coroutine in a made-up world: it goes on until it would sleep, then waits for the next s_run. The
 * clock, the network, the files, the player, the device and what it logs are the test's. What it does to them goes into one list, in order. */
#define _GNU_SOURCE
#include <errno.h>
#include <getopt.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sched.h>
#include <signal.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <pthread.h>
#include "send_player.h"
#include "send_net_tx.h"
#include "send_source_drv.h"

/* ---- the made-up world ---- */
#define NFILES 24
static struct {
    uint64_t now, wake;
    int spins, code;   /* code: -1 while it runs */
    uint16_t entropy[2];
    int entropies, send_error;
    uint8_t id[16], host[16];
    bool have_host;
    struct { char name[40]; uint8_t *text; size_t n; } file[NFILES];
    FILE *writing;
    char writes[40], *wtext;
    size_t wn;
    /* one packet that waits, or an error */
    uint8_t pkt[9000]; size_t npkt; net_addr from; int recv_error;
    net_if ifs[4]; int nifs; uint8_t opens;   /* opens: bit i, interface i can be opened */
    /* the player; the device */
    bool want, said, lossy, pcm_can, anew_can, jump_can, stop_can, started, pressed; uint8_t phys, times; uint32_t rate, frames; uint64_t at;
    drv_format drv; drv_stats stats; bool quiet;
    /* what `rx update` reads */
    const uint8_t *update; size_t nupdate;
} W;
static uint8_t *ev; static size_t nev, cev;   /* what it did: a letter, a length, bytes */
static FILE *err_f; static char *err_t; static size_t err_n;
static ucontext_t test_ctx, main_ctx;

static void put_raw(char what, const void *b, size_t n)
{
    if (nev + n + 5 > cev) { cev = 2 * (nev + n + 5); ev = realloc(ev, cev); }
    ev[nev++] = (uint8_t)what;
    for (int i = 0; i < 4; i++) ev[nev++] = (uint8_t)(n >> 8 * i);
    if (n) memcpy(ev + nev, b, n);
    nev += n;
}
static FILE *s_stderr(void) { if (!err_f) err_f = open_memstream(&err_t, &err_n); return err_f; }
/* What getopt itself says goes there too. */
static int w_getopt(int n, char *const *a, const char *s, const struct option *o, int *i)
{
    FILE *was = stderr;
    stderr = s_stderr();
    int r = getopt_long(n, a, s, o, i);
    stderr = was;
    return r;
}
static void flush_log(void)
{
    if (!err_f) return;
    fclose(err_f);
    if (err_n) put_raw('L', err_t, err_n);
    free(err_t); err_t = NULL; err_n = 0; err_f = NULL;
}
static void event(char what, const void *b, size_t n) { flush_log(); put_raw(what, b, n); }
static void eventf(char what, const char *f, ...) { char t[256]; va_list a; va_start(a, f); int n = vsnprintf(t, sizeof t, f, a); va_end(a); event(what, t, (size_t)n); }

static int w_clock(int c, struct timespec *t)
{
    (void)c;
    if (++W.spins > 10000) { W.code = 1000; swapcontext(&main_ctx, &test_ctx); }   /* it waits for a time that doesn't come */
    t->tv_sec = (time_t)(W.now / 1000000000); t->tv_nsec = (long)(W.now % 1000000000);
    return 0;
}
static int w_sleep(int c, int fl, const struct timespec *t, void *r)
{
    (void)c; (void)fl; (void)r;
    W.wake = (uint64_t)t->tv_sec * 1000000000 + (uint64_t)t->tv_nsec;
    swapcontext(&main_ctx, &test_ctx);
    W.spins = 0;
    return 0;
}
__attribute__((noreturn)) static void w_exit(int code) { W.code = code; for (;;) swapcontext(&main_ctx, &test_ctx); }
static int w_entropy(void *p, size_t n) { memcpy(p, &W.entropy[W.entropies++ & 1], n); return 0; }
static int w_hostname(char *o, size_t n) { snprintf(o, n, "box"); return 0; }
static int w_device_id(const char *p, uint8_t id[16]) { (void)p; memcpy(id, W.id, 16); return 0; }
static int w_host_id(uint8_t id[16]) { memcpy(id, W.host, 16); return W.have_host ? 0 : -ENOENT; }
static const char *base(const char *p) { const char *b = strrchr(p, '/'); return b ? b + 1 : p; }
static FILE *w_fopen(const char *path, const char *how)
{
    int i = 0;
    while (i < NFILES && strcmp(W.file[i].name, base(path))) i++;
    if (how[0] == 'r') return i < NFILES && W.file[i].text ? fmemopen(W.file[i].text, W.file[i].n, "r") : NULL;
    snprintf(W.writes, sizeof W.writes, "%s", base(path));
    return W.writing = open_memstream(&W.wtext, &W.wn);
}
static int w_fclose(FILE *f)
{
    int r = fclose(f);
    if (f != W.writing) return r;
    W.writing = NULL;
    size_t k = strlen(W.writes) + 1;
    char *t = malloc(k + W.wn);
    memcpy(t, W.writes, k); memcpy(t + k, W.wtext, W.wn);
    event('S', t, k + W.wn);
    free(t); free(W.wtext);
    return r;
}
static void *w_signal(int n, void *f) { (void)n; (void)f; return NULL; }
static int w_ok(void) { return 0; }

static size_t put_addr(uint8_t *b, const net_addr *a)
{
    b[0] = a->kind;
    if (a->kind == NET_RAW) { memcpy(b + 1, a->mac, 6); return 7; }
    memcpy(b + 1, a->ip6, 16); memcpy(b + 17, &a->scope, 4); memcpy(b + 21, &a->port, 2);
    return 23;
}
static int w_send(const net_addr *to, const void *b, size_t n)
{
    uint8_t t[9100];
    size_t k = put_addr(t, to);
    memcpy(t + k, b, n);
    event('P', t, k + n);
    return W.send_error ? -W.send_error : 0;
}
int net_raw_send(net_tx *n, const uint8_t d[6], const void *b, size_t len) { (void)n; net_addr a = { .kind = NET_RAW }; memcpy(a.mac, d, 6); return w_send(&a, b, len); }
int net_udp_send(net_tx *n, const net_addr *d, const void *b, size_t len) { (void)n; return w_send(d, b, len); }
int net_udp_recv(net_tx *n, uint8_t *b, size_t cap, net_addr *from)
{
    if (n->ifindex >= 100) return 0;   /* the cable it asks */
    if (W.recv_error) { int e = W.recv_error; W.recv_error = 0; return -e; }
    size_t k = W.npkt < cap ? W.npkt : cap;
    if (k) { memcpy(b, W.pkt, k); *from = W.from; }
    W.npkt = 0;
    return (int)k;
}
int net_raw_recv(net_tx *n, uint8_t *b, size_t cap, uint8_t src[6]) { net_addr a = { 0 }; int k = net_udp_recv(n, b, cap, &a); if (k > 0) memcpy(src, a.mac, 6); return k; }
static int w_open(net_tx *n, const char *name, bool udp)
{
    eventf('N', "%d %s", udp, name);
    for (int i = 0; i < W.nifs; i++) if (!strcmp(W.ifs[i].name, name) && W.opens >> i & 1) {
        n->fd = 3 + i; n->ifindex = i + 1; n->mtu = W.ifs[i].mtu; n->max_packet = udp ? n->mtu - NET_UDP_HEADERS : n->mtu;
        return 0;
    }
    n->fd = -1;
    return -ENODEV;
}
int net_raw_open(net_tx *n, const char *name) { return w_open(n, name, false); }
int net_udp_open(net_tx *n, const char *name) { return w_open(n, name, true); }
void net_udp_close(net_tx *n) { if (n->fd >= 0) eventf('C', "%d", n->fd); n->fd = -1; }
bool net_wifi(const char *name) { return !strncmp(name, "wl", 2); }
int net_list(net_if *o, int cap) { int n = W.nifs < cap ? W.nifs : cap; memcpy(o, W.ifs, (size_t)n * sizeof *o); return n; }

/* the sound: numbers that never repeat soon, so a frame lost or doubled shows */
static void sound(uint8_t *o, size_t n) { for (size_t i = 0; i < n; i++, W.at++) o[i] = W.quiet ? 0 : (uint8_t)(W.at * 0x9E3779B97F4A7C15u >> 40); }

void player_init(void) {}
/* As player.c's: what it reads is always in the format that it said last. */
bool player_want(eta_phys *p, uint32_t *r) { W.said = true; *p = (eta_phys)W.phys; *r = W.rate; return W.want; }
uint32_t player_read(uint8_t *o, uint32_t f)
{
    static const uint8_t size[] = { 4, 6, 8, 8, 8, 8 };
    uint32_t n = !W.want || !W.said ? 0 : f < W.frames ? f : W.frames;
    eventf('r', "%u", f);
    sound(o, (size_t)n * size[W.phys]);
    W.frames -= n;
    if (!W.frames) W.want = false;
    return n;
}
void player_dop(void) { event('p', "dop", 3); W.phys = ETA_PHYS_S24_3; W.rate *= 2; }
bool player_pcm(eta_phys p, uint32_t r, bool d) { eventf('p', "pcm %d %u %d", p, r, d); if (W.pcm_can) { W.phys = (uint8_t)p; W.rate = r; } return W.pcm_can; }
uint32_t player_lossy(void) { return W.want && W.lossy ? W.rate : 0; }
void player_up(uint32_t r, uint32_t to, bool d) { eventf('p', "up %u %u %d", r, to, d); W.lossy = false; W.rate = to; }
bool player_dsd_anew(void) { event('p', "anew", 4); return W.anew_can; }
void player_dsd_changed(void) { event('p', "changed", 7); }
void player_unplayable(const char *w) { eventf('p', "unplayable %s", w); W.want = false; }
void player_json(char *o, size_t n) { snprintf(o, n, W.want ? "{\"rate\":%u,\"dop\":%s}" : "null", W.rate, W.times ? "true" : "false"); }
bool player_take_started(void) { bool v = W.started; W.started = false; return v; }
bool player_take_pressed(void) { bool v = W.pressed; W.pressed = false; return v; }
void player_songs_begin(eta_phys p, uint32_t r) { eventf('p', "begin %d %u", p, r); }
void player_songs_heard(uint64_t f, bool u) { eventf('p', "heard %llu %d", (unsigned long long)f, u); }
bool player_songs_stop(void) { return W.stop_can; }
bool player_songs_jump(void) { return W.jump_can; }
void player_songs_over(uint64_t f) { eventf('p', "over %llu", (unsigned long long)f); }
void player_command(const char *c, const player_who *w, char *o, size_t n) { (void)w; event('c', c, strlen(c)); if (!strcmp(c, "play stop")) W.want = false; snprintf(o, n, "{\"ok\":true}"); }
uint8_t *player_read_file(const char *p, const player_who *w, size_t most, size_t *n, const char **e)
{
    (void)w; (void)most;
    if (!W.nupdate || strcmp(p, "/update")) { *e = "file not found"; return NULL; }
    uint8_t *r = malloc(W.nupdate);
    memcpy(r, W.update, *n = W.nupdate);
    return r;
}

eta_shape *drv_shape;
int drv_open(void) { return 0; }
drv_format drv_get_format(void) { return W.drv; }
drv_stats drv_get_stats(void) { return W.stats; }
void drv_set_ppb(int64_t p) { eventf('d', "ppb %lld", (long long)p); }
void drv_read(eta_format w, uint8_t *o, uint32_t f, uint32_t owed) { eventf('d', "read %d %u %u", w, f, owed); sound(o, (size_t)f * eta_bytes_per_frame(w)); }

/* ---- the sender. Its variables are in a section of their own, so that a new one starts from what they were ---- */
#undef stderr
#define getopt_long w_getopt
#define stderr s_stderr()
#define clock_gettime w_clock
#define clock_nanosleep w_sleep
#define nanosleep(...) w_sleep(0, 0, __VA_ARGS__)
#define exit w_exit
#define getentropy w_entropy
#define gethostname w_hostname
#define getenv(x) (!strcmp(x, "XDG_STATE_HOME") ? "/state" : NULL)
#define eta_device_id w_device_id
#define eta_host_id w_host_id
#define fopen w_fopen
#define fclose w_fclose
#define signal w_signal
#define mlockall(x) w_ok()
#define sched_setscheduler(a, b, c) ((void)(c), w_ok())
#define ETA_SEND_UPDATES
#pragma clang section bss = "sender_bss" data = "sender_data"
#define fail update_fail
#define reason update_reason
#define shown update_shown
#include "send_update.c"
#undef fail
#undef reason
#undef shown
#include "send_updates.c"
#include "send_status.c"
#undef sock_close
static void w_publish(const char *a, const char *b, const char *i);
#define status_publish w_publish
#define status_start(p) (lsock = 1, eta_mutex_init(&mu), 0)
#define main s_c_main
#include "send_main.c"
#undef main
#undef status_publish
#undef status_start
#pragma clang section bss = "" data = ""
#undef fopen
#undef fclose
#undef exit
#undef nanosleep
#undef signal
#undef getenv
static void w_publish(const char *a, const char *b, const char *i) { event('J', a, strlen(a)); event('j', b, strlen(b)); event('i', i, strlen(i)); status_publish(a, b, i); }

extern char __start_sender_bss[], __stop_sender_bss[], __start_sender_data[], __stop_sender_data[];
static char *argv_[64], args[4096];
static int argc_;
static void body(void) { W.code = s_c_main(argc_, argv_); for (;;) swapcontext(&main_ctx, &test_ctx); }

/* A world with nothing in it. */
void s_new(uint64_t now, uint16_t epoch, uint16_t gen, const uint8_t *id, size_t n, const uint8_t *host, size_t nh)
{
    static char *data;
    size_t nd = (size_t)(__stop_sender_data - __start_sender_data);
    if (!data) { data = malloc(nd); memcpy(data, __start_sender_data, nd); }
    for (int i = 0; i < 3; i++) free(snap[i]);
    songs_free(&s.songs);
    memcpy(__start_sender_data, data, nd);
    memset(__start_sender_bss, 0, (size_t)(__stop_sender_bss - __start_sender_bss));
    for (int i = 0; i < NFILES; i++) free(W.file[i].text);
    memset(&W, 0, sizeof W);
    flush_log();
    nev = 0;
    W.now = now; W.entropy[0] = epoch; W.entropy[1] = gen;
    memcpy(W.id, id, n < 16 ? n : 16);
    if ((W.have_host = nh == 16)) memcpy(W.host, host, 16);
    W.phys = ETA_PHYS_S16; W.rate = 48000;
    eta_dec_queue = true;
}
void s_file(const uint8_t *name, size_t n, const uint8_t *text, size_t k)
{
    int i = 0;
    while (i < NFILES - 1 && W.file[i].text) i++;
    snprintf(W.file[i].name, sizeof W.file[i].name, "%.*s", (int)n, (const char *)name);
    W.file[i].text = malloc(k + 1); memcpy(W.file[i].text, text, k); W.file[i].n = k;
}
void s_iface(const uint8_t *name, size_t n, uint8_t wifi, uint8_t link, uint8_t opens, uint32_t mtu, uint8_t i)
{
    if (i > 3) return;
    if (i >= W.nifs) W.nifs = i + 1;
    W.ifs[i] = (net_if){ .wifi = wifi, .link = link, .mtu = mtu };
    snprintf(W.ifs[i].name, sizeof W.ifs[i].name, "%.*s", (int)n, (const char *)name);
    snprintf(W.ifs[i].label, sizeof W.ifs[i].label, "%s", wifi ? "Wi-Fi" : "Ethernet");
    W.opens = (uint8_t)((W.opens & ~(1 << i)) | (opens ? 1 << i : 0));
}
/* The program begins. `a`: its arguments, each with a 0 after it. */
void s_start(const uint8_t *a, size_t n)
{
    static char *stack;
    if (!stack) stack = malloc(8 << 20);
    if (n >= sizeof args) return;
    memcpy(args, a, n);
    argc_ = 1; argv_[0] = "eta-send";
    for (size_t i = 0; i < n && argc_ < 63; i += strlen(args + i) + 1) argv_[argc_++] = args + i;
    argv_[argc_] = NULL;
    optind = 0;
    W.code = -1;
    getcontext(&main_ctx);
    main_ctx.uc_stack.ss_sp = stack; main_ctx.uc_stack.ss_size = 8 << 20; main_ctx.uc_link = NULL;
    makecontext(&main_ctx, body, 0);
}
/* It goes on at `now`. -1, or its exit code; 1000: it hangs. */
int s_run(uint64_t now)
{
    W.now = now; W.spins = 0;
    if (W.code == -1) swapcontext(&test_ctx, &main_ctx);
    flush_log();
    return W.code;
}
uint64_t s_wake(void) { return W.wake; }
void s_packet(const uint8_t *from, size_t n, const uint8_t *b, size_t k)
{
    W.from = (net_addr){ .kind = from[0] };
    if (n == 7) memcpy(W.from.mac, from + 1, 6);
    if (n == 23) { memcpy(W.from.ip6, from + 1, 16); memcpy(&W.from.scope, from + 17, 4); memcpy(&W.from.port, from + 21, 2); }
    memcpy(W.pkt, b, k < sizeof W.pkt ? k : 0); W.npkt = k;
}
void s_net_error(int on_recv, int on_send) { W.recv_error = on_recv; W.send_error = on_send; }
void s_player(uint8_t want, uint8_t phys, uint32_t rate, uint32_t frames, uint32_t can)
{
    if (W.phys != phys || W.rate != rate) W.said = false;
    W.want = want; W.phys = phys; W.rate = rate; W.frames = frames;
    W.lossy = can & 1; W.pcm_can = can & 2; W.anew_can = can & 4; W.jump_can = can & 8; W.stop_can = can & 16; W.started = can & 32; W.pressed = can & 64; W.times = (can & 128) != 0;
}
void s_device(uint32_t rate, uint8_t phys, uint8_t known, uint8_t running, uint8_t quiet) { W.drv = (drv_format){ rate, (eta_phys)phys, known, running }; W.quiet = quiet; }
void s_stop(void) { stop = 1; }
/* Its reply to a line on the status socket; the length. */
uint32_t s_ask(const uint8_t *cmd, size_t n, const uint8_t *file, size_t k, uint8_t *o, size_t cap)
{
    char *line = malloc(n + 1);
    memcpy(line, cmd, n); line[n] = 0;
    W.update = file; W.nupdate = k;
    char *r = reply_for(line, &(player_who){ 0 });
    W.nupdate = 0;
    size_t len = r ? strlen(r) : 0;
    if (len > cap) len = cap;
    if (r) memcpy(o, r, len);
    free(r); free(line);
    return (uint32_t)len;
}
/* What it did since the last call; its length if `o` is too small. */
uint32_t s_events(uint8_t *o, size_t cap) { size_t n = nev; if (n <= cap) { memcpy(o, ev, n); nev = 0; } return (uint32_t)n; }

/* ---- its rules alone ---- */
/* o: same_addr, busy, wifi, used + 1 and since of each */
int s_pick(const uint64_t *o, size_t n, uint64_t lost_at, uint64_t now)
{
    switch_seen v[16];
    n /= 5;
    for (size_t i = 0; i < n; i++, o += 5) v[i] = (switch_seen){ o[0], o[1], o[2], (int)o[3] - 1, o[4] };
    return switch_pick(v, (int)n, lost_at, now);
}

static epoch_watch ew;
void s_epoch_reset(void) { memset(&ew, 0, sizeof ew); }
void s_epoch_changed(uint16_t was) { epoch_changed(&ew, was); }
int s_epoch(uint8_t have, uint16_t cur, uint16_t epoch, uint64_t now)
{
    bool told = ew.told;
    return epoch_stray(&ew, have, cur, epoch, now, "x") ? told ? 1 : 2 : 0;
}

static known_rx kn;
void s_known_reset(void) { memset(&kn, 0, sizeof kn); }
int s_known_find(const uint8_t *id, size_t n) { return n == 16 ? known_find(&kn, id) : -9; }
void s_known_use(const uint8_t *id, size_t n, uint8_t alone) { if (n == 16) known_use(&kn, id, alone, NULL); }
void s_known_del(const uint8_t *id, size_t n) { if (n == 16) known_del(&kn, id, NULL); }
int s_known(uint8_t *out, size_t n) { memcpy(out, kn.id, n < sizeof kn.id ? n : sizeof kn.id); return kn.n; }

static gone_rx gn[GONE_MAX];
void s_gone_reset(void) { memset(gn, 0, sizeof gn); }
void s_gone_add(const uint8_t *id, size_t n, const uint8_t *name, size_t nn, uint64_t now)
{
    char s[65];
    if (n != 16) return;
    snprintf(s, sizeof s, "%.*s", (int)nn, (const char *)name);
    gone_add(gn, id, s, now);
}
void s_gone_del(const uint8_t *id, size_t n) { if (n == 16) gone_del(gn, id); }
int s_gone_any(uint64_t now) { return gone_any(gn, now); }
/* its time; id and name into out */
uint64_t s_gone(uint32_t i, uint8_t *out, size_t n)
{
    if (n < 81) return ~0ull;
    memcpy(out, gn[i].id, 16); memcpy(out + 16, gn[i].name, 65);
    return gn[i].at;
}

static try_set ts;
void s_try_reset(void) { memset(&ts, 0, sizeof ts); }
int s_try_failed(void) { try_failed(&ts); return ts.st; }
int s_try_anew(uint8_t watch, uint32_t *cycle) { try_anew(&ts, watch, cycle); return ts.st; }
int s_try_step(uint8_t wifi, uint32_t *cycle, uint32_t *buffer, uint32_t min) { return try_step(&ts, wifi, cycle, buffer, min) << 4 | ts.st; }
int s_path(int32_t *was, uint8_t wifi, uint32_t *cycle, uint32_t *buffer, uint32_t min) { return path_step(was, wifi, cycle, buffer, min); }
int s_join_may(uint8_t busy, uint64_t busy_at, uint8_t wifi, uint8_t used, uint64_t now) { return join_may(busy, busy_at, wifi, used, now); }

static sync_watch sw;
static fail_log fl;
void s_watch_reset(void) { memset(&sw, 0, sizeof sw); memset(&fl, 0, sizeof fl); }
int s_sync_failed(uint8_t newcomer, uint8_t fresh, int64_t off, uint64_t now) { return sync_failed(&sw, newcomer, fresh, off, now) << 1 | sw.settled; }
int s_thrice(uint64_t now) { return failed_thrice(&fl, now); }

static songs_tx sg;
static eta_shape sh;
void s_shape(uint8_t on, double db, double hz, double us) { sh.cross.on = on; if (on) sh.cross.feed = (eta_feed){ db, hz, us }; }
int s_songs_open(uint16_t gen, uint8_t phys, uint8_t wire, uint32_t rate, uint32_t cap, uint32_t grant, uint64_t now)
{
    if (!songs_memory(&sg)) return 0;
    songs_open(&sg, gen, (eta_phys)phys, (eta_format)wire, rate, cap, grant, now);
    return 1;
}
void s_songs_status(uint64_t played, uint64_t arrived, uint8_t running, uint64_t now) { eta_ahead_tx_status(&sg.t, played, arrived, now); sg.running = running; }
void s_songs_nack(const uint8_t *v, size_t n, uint64_t now) { eta_ahead_tx_nack(&sg.t, v, (int)n, now); }
void s_songs_over(uint64_t played) { songs_over(&sg, played); }
void s_songs_put(const uint8_t *in, size_t n, uint32_t frames) { (void)n; songs_put(&sg, &sh, in, frames); }
void s_songs_round(uint64_t now) { songs_round(&sg, now); }
uint32_t s_songs_packet(uint8_t *pkt, size_t n, uint64_t now) { (void)n; return (uint32_t)songs_packet(&sg, pkt, now); }
double s_songs_stored(uint64_t now) { return songs_stored_s(&sg, now); }
void s_songs_state(uint64_t now, uint64_t *o, size_t n)
{
    if (n < 6) return;
    o[0] = songs_until(&sg); o[1] = songs_heard(&sg, now); o[2] = songs_room(&sg); o[3] = sg.end; o[4] = sg.rest; o[5] = songs_played_out(&sg);
}

/* ---- eta_up.h ---- */
static eta_up up_u;
static struct { uint8_t b[6 * 4000]; uint32_t at, end; } up_song;
static uint32_t up_next(void *with, uint8_t *o, uint32_t n)
{
    (void)with;
    if (n > up_song.end - up_song.at) n = up_song.end - up_song.at;
    memcpy(o, up_song.b + 6 * (size_t)up_song.at, 6 * (size_t)n);
    up_song.at += n;
    return n;
}
void s_up_open(uint32_t times, uint8_t dither) { up_u.times = 0; eta_up_open(&up_u, times, dither); }
void s_up_song(const uint8_t *b, size_t n) { up_song.at = 0; up_song.end = n > sizeof up_song.b ? 0 : (uint32_t)(n / 6); memcpy(up_song.b, b, 6 * (size_t)up_song.end); }
void s_up_at(uint64_t frame)
{
    uint64_t f = eta_up_from(&up_u, frame);
    up_song.at = f < up_song.end ? (uint32_t)f : up_song.end;
    eta_up_at(&up_u, frame, up_next, NULL);
}
uint32_t s_up_read(uint8_t *o, size_t n, uint8_t last) { return eta_up_read(&up_u, up_next, NULL, o, (uint32_t)(n / 6), last); }
uint32_t s_up_rest(void) { return eta_up_rest(&up_u); }
uint32_t s_up_rate(uint32_t rate, const uint8_t *caps, size_t n)
{
    eta_caps c = { 0 };
    for (size_t i = 0; i + 5 <= n; i += 5) c.e[c.n++] = (eta_cap_entry){ caps[i], eta_get32(caps + i + 1) };
    return eta_up_rate(rate, &c);
}

/* ---- numbers as C writes them ---- */
uint32_t s_text(double x, uint8_t how, uint8_t decimals, uint8_t *o, size_t n)
{
    return (uint32_t)(how == 0 ? snprintf((char *)o, n, "%g", x) : how == 1 ? snprintf((char *)o, n, "%.*f", decimals, x) : snprintf((char *)o, n, "%+.*f", decimals, x));
}

/* ---- player.c itself, and its loader thread as a coroutine that goes round once for each s_p_load ---- */
static ucontext_t load_from, load_ctx;
static void *(*load_fn)(void *);
static void load_body(void) { load_fn(NULL); }
static int p_thread(void *(*fn)(void *), void *arg)
{
    static char *stack;
    (void)arg;
    if (!stack) stack = malloc(1 << 20);
    load_fn = fn;
    getcontext(&load_ctx);
    load_ctx.uc_stack.ss_sp = stack; load_ctx.uc_stack.ss_size = 1 << 20; load_ctx.uc_link = NULL;
    makecontext(&load_ctx, load_body, 0);
    return 0;
}
#undef eta_sleep_ms
#define eta_sleep_ms(ms) swapcontext(&load_ctx, &load_from)
#define eta_thread p_thread
#define jstr p_jstr
#define player_init p_init
#define player_read_file p_read_file
#define player_command p_command
#define player_want p_want
#define player_dop p_dop
#define player_pcm p_pcm
#define player_lossy p_lossy
#define player_up p_up
#define player_dsd_anew p_dsd_anew
#define player_dsd_changed p_dsd_changed
#define player_unplayable p_unplayable
#define player_read p_read
#define player_json p_json
#define player_take_started p_take_started
#define player_take_pressed p_take_pressed
#define player_songs_begin p_songs_begin
#define player_songs_heard p_songs_heard
#define player_songs_stop p_songs_stop
#define player_songs_jump p_songs_jump
#define player_songs_over p_songs_over
#include "send_player.c"

void s_p_new(void)
{
    static __typeof__(P) fresh;
    static bool have;
    if (!have) { fresh = P; have = true; }
    P = fresh;   /* what the last test had open stays so */
    eta_dec_queue = true;
    p_init();
    swapcontext(&load_from, &load_ctx);   /* to its first sleep */
}
void s_p_load(void) { swapcontext(&load_from, &load_ctx); }
uint32_t s_p_command(const uint8_t *cmd, size_t n, uint8_t *o, size_t cap)
{
    player_who who = { 0 };
    char *line = strndup((const char *)cmd, n);
    p_command(line, &who, (char *)o, cap);
    free(line);
    return (uint32_t)strlen((char *)o);
}
uint32_t s_p_json(uint8_t *o, size_t cap) { p_json((char *)o, cap); return (uint32_t)strlen((char *)o); }
/* 0: nothing; else 1 + the format. */
uint32_t s_p_want(uint32_t *rate) { eta_phys p; return p_want(&p, rate) ? 1 + (uint32_t)p : 0; }
uint32_t s_p_read(uint8_t *o, size_t n, uint32_t frames) { (void)n; return p_read(o, frames); }
void s_p_dop(void) { p_dop(); }
uint8_t s_p_pcm(uint8_t phys, uint32_t rate, uint8_t dither) { return p_pcm((eta_phys)phys, rate, dither); }
uint32_t s_p_lossy(void) { return p_lossy(); }
void s_p_up(uint32_t rate, uint32_t to, uint8_t dither) { p_up(rate, to, dither); }
uint8_t s_p_dsd_anew(void) { return p_dsd_anew(); }
void s_p_dsd_changed(void) { p_dsd_changed(); }
void s_p_unplayable(void) { p_unplayable("no DAC takes it"); }
/* Ours says it on the real standard error: this stands in for libc's write, and keeps those lines. */
static char our_say[1 << 20];
static size_t nour_say;
static bool hearing;
ssize_t write(int fd, const void *b, size_t n)
{
    if (!hearing || fd != 2 || n < 10 || memcmp(b, "eta-send: ", 10) || nour_say + n > sizeof our_say) return syscall(SYS_write, fd, b, n);
    memcpy(our_say + nour_say, b, n);
    nour_say += n;
    return (ssize_t)n;
}
void s_p_hear(uint8_t on) { hearing = on; }
/* All that was said since the last call is the same? If not, it is printed. */
uint8_t s_p_said_same(void)
{
    fflush(s_stderr());
    bool same = err_n == nour_say && !memcmp(err_t, our_say, nour_say);
    if (!same) dprintf(1, "C:\n%.*sours:\n%.*s", (int)err_n, err_t, (int)nour_say, our_say);
    fclose(err_f); free(err_t); err_f = NULL; err_t = NULL; err_n = nour_say = 0;
    return same;
}
/* started, pressed, stop, jump */
uint8_t s_p_flags(void) { return (uint8_t)(p_take_started() | p_take_pressed() << 1 | p_songs_stop() << 2 | p_songs_jump() << 3); }
void s_p_songs_begin(uint8_t phys, uint32_t rate) { p_songs_begin((eta_phys)phys, rate); }
void s_p_songs_heard(uint64_t frame, uint8_t unsure) { p_songs_heard(frame, unsure); }
void s_p_songs_over(uint64_t frame) { p_songs_over(frame); }

/* source_aloop.c on a made-up card: these snd_* are linked in place of libasound's, for it and for aloop.blood (six by way of
 * send_alsa.c).
 * There are two cards, one for each, which hear the same; what each is asked is written down. */
struct card {
    bool there, lost_format, open_fails, params_fail, start_fails;
    long active, format, rate, channels;
    long queue;             /* frames to capture; < 0: that error */
    uint64_t at;            /* frames played so far: what they sound like */
    int frame;
    char log[1 << 16];
    size_t n;
};
struct value { struct card *c; char name[40]; unsigned iface, dev, sub; long v; };
static struct card cards[3];   /* the third: what C says */
static unsigned a_side;

static void did(struct card *c, const char *f, ...)
{
    va_list a;
    va_start(a, f);
    c->n += (size_t)vsnprintf(c->log + c->n, sizeof c->log - c->n, f, a);
    va_end(a);
    if (c->n >= sizeof c->log) abort();
}
static ssize_t a_write(void *u, const char *b, size_t n) { (void)u; did(&cards[2], "%.*s", (int)n, b); return (ssize_t)n; }
static FILE *a_stderr(void)
{
    static FILE *f;
    if (!f) { f = fopencookie(NULL, "w", (cookie_io_functions_t){ .write = a_write }); setvbuf(f, NULL, _IONBF, 0); }
    return f;
}
#define snd_ctl_open s_snd_ctl_open
#define snd_ctl_close s_snd_ctl_close
#define snd_pcm_open s_snd_pcm_open
#define snd_pcm_close s_snd_pcm_close
#define snd_pcm_prepare s_snd_pcm_prepare
#define snd_pcm_start s_snd_pcm_start
#undef stderr
#define stderr a_stderr()
#undef fail
#undef reason
#define drv_open a_drv_open
#define drv_get_format a_drv_get_format
#define drv_shape a_drv_shape
#define drv_read a_drv_read
#define drv_set_ppb a_drv_set_ppb
#define drv_get_stats a_drv_get_stats
#include "send_source_aloop.c"

int snd_ctl_open(snd_ctl_t **ctl, const char *name, int mode)
{
    struct card *c = &cards[a_side];
    did(c, "ctl_open %s %d\n", name, mode);
    *ctl = (snd_ctl_t *)c;
    return c->there ? 0 : -ENODEV;
}
int snd_ctl_close(snd_ctl_t *ctl) { (void)ctl; return 0; }
int snd_ctl_elem_value_malloc(snd_ctl_elem_value_t **v) { *v = calloc(1, sizeof(struct value)); return 0; }
void snd_ctl_elem_value_free(snd_ctl_elem_value_t *v) { free(v); }
#define V ((struct value *)v)
void snd_ctl_elem_value_set_interface(snd_ctl_elem_value_t *v, snd_ctl_elem_iface_t i) { V->iface = i; }
void snd_ctl_elem_value_set_name(snd_ctl_elem_value_t *v, const char *n) { snprintf(V->name, sizeof V->name, "%s", n); }
void snd_ctl_elem_value_set_device(snd_ctl_elem_value_t *v, unsigned n) { V->dev = n; }
void snd_ctl_elem_value_set_subdevice(snd_ctl_elem_value_t *v, unsigned n) { V->sub = n; }
long snd_ctl_elem_value_get_integer(const snd_ctl_elem_value_t *v, unsigned i) { return i ? -99 : ((const struct value *)v)->v; }
void snd_ctl_elem_value_set_integer(snd_ctl_elem_value_t *v, unsigned i, long x) { if (!i) V->v = x; }
int snd_ctl_elem_read(snd_ctl_t *ctl, snd_ctl_elem_value_t *v)
{
    struct card *c = (struct card *)ctl;
    did(c, "read %s %u %u %u\n", V->name, V->iface, V->dev, V->sub);
    bool f = !strcmp(V->name, "PCM Slave Format");
    if (c->lost_format && f) return -ENOENT;
    V->v = f ? c->format : !strcmp(V->name, "PCM Slave Active") ? c->active : !strcmp(V->name, "PCM Slave Rate") ? c->rate :
           !strcmp(V->name, "PCM Slave Channels") ? c->channels : 100000;
    return 0;
}
int snd_ctl_elem_write(snd_ctl_t *ctl, snd_ctl_elem_value_t *v) { did((struct card *)ctl, "write %s %u %ld\n", V->name, V->dev, V->v); return 1; }
int snd_pcm_open(snd_pcm_t **pcm, const char *name, snd_pcm_stream_t stream, int mode)
{
    struct card *c = &cards[a_side];
    did(c, "open %s %d %d\n", name, stream, mode);
    *pcm = (snd_pcm_t *)c;
    return c->open_fails ? -EBUSY : 0;
}
#define CARD_OF ((struct card *)pcm)
int snd_pcm_close(snd_pcm_t *pcm) { did(CARD_OF, "close\n"); return 0; }
int snd_pcm_set_params(snd_pcm_t *pcm, snd_pcm_format_t f, snd_pcm_access_t a, unsigned ch, unsigned rate, int soft, unsigned us)
{
    did(CARD_OF, "params %d %d %u %u %d %u\n", f, a, ch, rate, soft, us);
    CARD_OF->frame = f == SND_PCM_FORMAT_S16_LE ? 4 : f == SND_PCM_FORMAT_S24_3LE ? 6 : 8;
    return CARD_OF->params_fail ? -EINVAL : 0;
}
int snd_pcm_prepare(snd_pcm_t *pcm) { did(CARD_OF, "prepare\n"); return 0; }
int snd_pcm_start(snd_pcm_t *pcm) { did(CARD_OF, "start\n"); return CARD_OF->start_fails ? -EIO : 0; }
snd_pcm_sframes_t snd_pcm_avail(snd_pcm_t *pcm)
{
    long q = CARD_OF->queue;
    did(CARD_OF, "avail %ld\n", q);
    if (q < 0) CARD_OF->queue = 0;   /* an error, once */
    return q;
}
snd_pcm_sframes_t snd_pcm_forward(snd_pcm_t *pcm, snd_pcm_uframes_t n)
{
    did(CARD_OF, "forward %lu\n", n);
    CARD_OF->queue -= (long)n;
    CARD_OF->at += n;
    return (snd_pcm_sframes_t)n;
}
snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t *pcm, void *b, snd_pcm_uframes_t n)
{
    struct card *c = CARD_OF;
    if (c->queue <= 0) return -EAGAIN;
    if ((long)n > c->queue) n = (snd_pcm_uframes_t)c->queue;
    size_t size = n * (size_t)c->frame;
    for (size_t i = 0; i < size; i++) ((uint8_t *)b)[i] = (uint8_t)((c->at * (size_t)c->frame + i) * 0x9E3779B97F4A7C15u >> 56);
    if (c->format == SND_PCM_FORMAT_FLOAT_LE)
        for (size_t i = 0; i < n * 2; i++) ((float *)b)[i] = (float)((int8_t)((uint8_t *)b)[i * 4]) / 100;
    c->queue -= (long)n;
    c->at += n;
    did(c, "readi %lu\n", n);
    return (snd_pcm_sframes_t)n;
}

/* Whose turn it is: 0 C's, 1 ours. */
bool s_a_on;
void s_a_side(uint32_t side) { a_side = side; s_a_on = true; }
void s_a_hear(uint8_t there, uint8_t lost, uint8_t fails, int64_t active, int64_t format, int64_t rate, int64_t channels)
{
    for (int i = 0; i < 2; i++) {
        struct card *c = &cards[i];
        c->there = there; c->lost_format = lost;
        c->open_fails = fails == 1; c->params_fail = fails == 2; c->start_fails = fails == 3;
        c->active = active; c->format = format; c->rate = rate; c->channels = channels;
    }
}
/* So many frames more; negative: the error the next look brings. */
void s_a_play(int64_t frames) { for (int i = 0; i < 2; i++) cards[i].queue = frames < 0 ? frames : cards[i].queue + frames; }
/* The log since the last call. */
uint32_t s_a_log(uint32_t side, uint8_t *o, size_t cap) { size_t n = cards[side].n; if (n > cap) abort(); memcpy(o, cards[side].log, n); cards[side].n = 0; return (uint32_t)n; }

static eta_shape a_shape;
int32_t s_a_c_open(void) { a_drv_shape = &a_shape; a_side = 0; return a_drv_open(); }
/* rate, format, known, running */
void s_a_c_format(uint32_t *o, size_t n) { (void)n; a_side = 0; drv_format f = a_drv_get_format(); o[0] = f.rate; o[1] = f.phys; o[2] = f.known; o[3] = f.running; }
void s_a_c_read(uint8_t wire, uint8_t *o, size_t n, uint32_t frames, uint32_t owed) { (void)n; a_side = 0; a_drv_read((eta_format)wire, o, frames, owed); }
void s_a_c_set_ppb(int64_t ppb) { a_side = 0; a_drv_set_ppb(ppb); }
void s_a_c_stats(double *o, size_t n) { (void)n; drv_stats t = a_drv_get_stats(); o[0] = (double)t.silent; o[1] = (double)t.resyncs; o[2] = t.level_ms; }
