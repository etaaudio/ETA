/* eta-send's status socket, Linux and Windows (status.h). SPDX-License-Identifier: MIT */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE   /* struct ucred: who is asking */
#endif
#ifdef _WIN32
#include <winsock2.h>   /* before windows.h (eta_thread.h) */
#include <afunix.h>
#endif
#include "eta_feed.h"
#include "send_status.h"
#include "send_thread.h"
#include "send_player.h"
#include "send_net_tx.h"
#ifdef ETA_SEND_UPDATES
#include "send_updates.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define sock_close closesocket
typedef SOCKET sock_t;
#define BAD_SOCK INVALID_SOCKET
#else
#include <errno.h>
#include <grp.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#define sock_close close
typedef int sock_t;
#define BAD_SOCK (-1)
#endif

#define MAX_LINE (1 << 20)   /* `play files` with 200 long paths */

static eta_mutex mu;
static char *snap[3];        /* status, peers, interfaces */
static uint32_t unpair_req, cycle_req, rxbuf_req, block_req, dsd_req, dither_req, mode_req, asw_req, ahead_req;   /* 0 = none; from block_req on: the value + 1 */
static char rxpair_req[2 * ETA_DEVID_LEN + 1];       /* "" = none */
static char group_req[8 * 66];   /* revision 1.9: `group a,b`; valid while group_set */
static bool group_set;
static char feed_req[40];        /* "" = none */
static char rxout_req[4 * 66];   /* revision 1.10: `rx output a b`; valid while rxout_set */
static bool rxout_set;
static char iface_req[80], if_mode[80], if_name[80];   /* `interface <name>`, "" = none; what is chosen, and in use */
static sock_t lsock = BAD_SOCK;

const char *status_default_path(void)
{
    static char p[1024];
    if (p[0]) return p;
#ifdef _WIN32
    const char *base = getenv("LOCALAPPDATA");
    snprintf(p, sizeof p, "%s\\ETA\\eta-send.sock", base ? base : ".");
#else
    const char *run = getenv("XDG_RUNTIME_DIR");
    if (geteuid() == 0 || !run || !*run) snprintf(p, sizeof p, "/run/eta-send/eta-send.sock");
    else snprintf(p, sizeof p, "%s/eta-send.sock", run);
#endif
    return p;
}

/* Quoted for JSON: UTF-8 kept. */
static const char *quoted(const char *in, char *o, size_t cap)
{
    size_t k = 0;
    o[k++] = '"';
    for (; *in && k + 3 < cap; in++) {
        if (*in == '"' || *in == '\\') o[k++] = '\\';
        o[k++] = (unsigned char)*in < 0x20 ? '?' : *in;
    }
    o[k++] = '"';
    o[k] = 0;
    return o;
}

/* Asked of the system here, not in the main loop: it takes milliseconds, and music may be playing. */
#define MAX_IFS 24
static int list_interfaces(net_if *l, char mode[80])
{
    char now[80];
    eta_lock(&mu);
    strcpy(mode, if_mode);
    strcpy(now, if_name);
    eta_unlock(&mu);
    int n = net_list(l, MAX_IFS - 1), i = 0;
    while (i < n && strcmp(l[i].name, now)) i++;
    if (now[0] && i == n) {   /* one of another kind, given with --iface */
        l[n] = (net_if){ .link = true, .wifi = net_wifi(now) };
        strcpy(l[n].name, now);
        strcpy(l[n++].label, now);
    }
    if (now[0] && i) { net_if t = l[0]; l[0] = l[i]; l[i] = t; }   /* the one in use first */
    return n;
}

static char *interfaces_json(bool any)
{
    static net_if l[MAX_IFS];   /* one thread serves */
    char mode[80], a[200], b[300];
    int n = list_interfaces(l, mode);
    size_t cap = 256 + (size_t)n * 640;
    char *o = malloc(cap);
    if (!o) return NULL;
    int k = snprintf(o, cap, "{\"ok\":true,\"mode\":%s,\"interfaces\":[", quoted(mode, a, sizeof a));
    for (int i = 0; i < n; i++)
        k += snprintf(o + k, cap - (size_t)k, "%s{\"name\":%s,\"kind\":\"%s\",\"label\":%s,\"mtu\":%u,\"link\":%s,\"selected\":%s}", i ? "," : "",
                      quoted(l[i].name, a, sizeof a), l[i].wifi ? "wifi" : "ethernet", quoted(l[i].label, b, sizeof b), l[i].mtu, l[i].link ? "true" : "false",
                      i || !any ? "false" : "true");
    snprintf(o + k, cap - (size_t)k, "]}");
    return o;
}

static bool known_interface(const char *name)
{
    static net_if l[MAX_IFS];
    char mode[80];
    int n = list_interfaces(l, mode);
    for (int i = 0; i < n; i++) if (!strcmp(l[i].name, name)) return true;
    return false;
}

static char *reply_for(char *cmd, const player_who *who)
{
    cmd[strcspn(cmd, "\r\n")] = 0;
    int i = !strcmp(cmd, "status") ? 0 : !strcmp(cmd, "peers") ? 1 : !strcmp(cmd, "interfaces") ? 2 : -1;
    if (i == 2) {
        eta_lock(&mu);
        bool known = if_mode[0], any = if_name[0];   /* none in use: its adapter is out */
        eta_unlock(&mu);
        char *o = known ? interfaces_json(any) : NULL;
        if (o) return o;
    }
    if (i >= 0) {
        eta_lock(&mu);
        char *o = strdup(snap[i] ? snap[i] : "{\"ok\":false,\"error\":\"not ready\"}");
        eta_unlock(&mu);
        return o;
    }
#ifdef ETA_SEND_UPDATES
    if (!strncmp(cmd, "rx update ", 10) || !strncmp(cmd, "rx update-check ", 16) || !strncmp(cmd, "rx switch ", 10)) {
        char *o = malloc(512);
        if (o) updates_command(cmd, who, o, 512);
        return o;
    }
    if (updates_running()) return strdup("{\"ok\":false,\"error\":\"the receiver is being updated: wait until that is done\"}");
#endif
    if (!strncmp(cmd, "play feed ", 10)) {   /* crossfeed, as for the player's own outputs */
        eta_feed f;
        bool on;
        if (!eta_feed_parse(cmd + 10, &on, &f)) return strdup("{\"ok\":false,\"error\":\"crossfeed: off, or dB, Hz and microseconds\"}");
        eta_lock(&mu);
        if (on) snprintf(feed_req, sizeof feed_req, "%g %g %g", f.db, f.hz, f.us); else strcpy(feed_req, "off");
        eta_unlock(&mu);
        return strdup("{\"ok\":true}");
    }
    if (!strncmp(cmd, "play ", 5)) {
        char *o = malloc(4096);
        if (o) player_command(cmd, who, o, 4096);
        return o;
    }
    uint32_t *req = NULL, v = 0;
    const char *bad = NULL;
    if (!strcmp(cmd, "unpair")) { req = &unpair_req; v = 1; }
    else if (!strncmp(cmd, "cycle ", 6)) {
        long us = strtol(cmd + 6, NULL, 10);
        if (!eta_cycle_ok((unsigned)us)) bad = "cycle must be 125 us, or 250..4000 in steps of 250";
        else { req = &cycle_req; v = (uint32_t)us; }
    } else if (!strncmp(cmd, "rx buffer ", 10)) {
        if (!(v = eta_buffer_parse(cmd + 10))) bad = "buffer must be 10..500 ms, or less if the receiver can (1.5)";
        else req = &rxbuf_req;   /* us */
    } else if (!strncmp(cmd, "rx usb ", 7)) {   /* revision 1.13, for tests */
        int us = eta_block_parse(cmd + 7);
        if (us < 0) bad = "rx usb takes auto, 0.125, 0.25, 0.5, 1, 2, 5 or 10 (ms)";
        else { req = &block_req; v = (uint32_t)us + 1; }
    } else if (!strncmp(cmd, "rx output ", 10)) {   /* SPEC 7.4; several DACs in sync: revision 1.10 */
        const char *l = cmd + 10;
        int n = 0;
        bool ok = true;
        for (const char *p = l; *p;) {
            p += strspn(p, " ");
            size_t k = strcspn(p, " ");
            if (!k) break;
            ok &= k <= 64;
            n++;
            p += k;
        }
        if (!ok || n < 1 || n > 4 || strlen(l) >= sizeof rxout_req) bad = "rx output: 1 to 4 ids from rx_outputs, space-separated";
        else {
            eta_lock(&mu);
            strcpy(rxout_req, l);
            rxout_set = true;
            eta_unlock(&mu);
            return strdup("{\"ok\":true}");
        }
    } else if (!strcmp(cmd, "group") || !strncmp(cmd, "group ", 6)) {   /* "group" alone: one receiver, as before groups */
        const char *l = cmd[5] ? cmd + 6 : "";
        int n = *l ? 1 : 0;
        for (const char *c = l; *c; c++) n += *c == ',';
        if (strlen(l) >= sizeof group_req || n > 8) bad = "group: at most 8 receivers, comma-separated";
        else {
            eta_lock(&mu);
            strcpy(group_req, l);
            group_set = true;
            eta_unlock(&mu);
            return strdup("{\"ok\":true}");
        }
    } else if (!strncmp(cmd, "dsd ", 4)) {
        const char *m = cmd + 4;
        v = !strcmp(m, "auto") ? 1 : !strcmp(m, "native") ? 2 : !strcmp(m, "dop") ? 3 : !strcmp(m, "pcm") ? 4 : 0;
        if (v) req = &dsd_req;
        else bad = "dsd takes auto, native, dop or pcm";   /* as the Mac's etad */
    } else if (!strncmp(cmd, "dither ", 7)) {
        const char *m = cmd + 7;
        v = !strcmp(m, "auto") ? 1 : !strcmp(m, "on") ? 2 : !strcmp(m, "off") ? 3 : 0;
        if (v) req = &dither_req;
        else bad = "dither takes auto, on or off";
    } else if (!strncmp(cmd, "rx pair ", 8)) {
        const char *h = cmd + 8;
        if (strlen(h) != 2 * ETA_DEVID_LEN || strspn(h, "0123456789abcdefABCDEF") != 2 * ETA_DEVID_LEN) bad = "bad sender id";
        else {
            eta_lock(&mu);
            memcpy(rxpair_req, h, sizeof rxpair_req);
            eta_unlock(&mu);
            return strdup("{\"ok\":true}");
        }
    } else if (!strcmp(cmd, "sender priority") || !strcmp(cmd, "sender normal") || !strcmp(cmd, "sender standby")) {
        req = &mode_req;
        v = cmd[7] == 'n' ? 1 : cmd[7] == 'p' ? 2 : 3;
    } else if (!strcmp(cmd, "autoswitch on") || !strcmp(cmd, "autoswitch off")) {
        req = &asw_req;
        v = cmd[12] == 'n' ? 2 : 1;
    } else if (!strcmp(cmd, "ahead on") || !strcmp(cmd, "ahead off")) {
        req = &ahead_req;
        v = cmd[7] == 'n' ? 2 : 1;
    } else if (!strncmp(cmd, "interface ", 10)) {
        const char *n = cmd + 10;
        if (strcmp(n, "auto") && !known_interface(n)) bad = "no network interface of that name (interfaces lists them)";
        else {
            eta_lock(&mu);
            snprintf(iface_req, sizeof iface_req, "%s", n);
            eta_unlock(&mu);
            return strdup("{\"ok\":true}");
        }
    } else if (!strncmp(cmd, "pair ", 5)) bad = "pair from the receiver: eta-tui there, key p";
    else bad = "unknown command";
    if (req) {
        eta_lock(&mu);
        *req = v;
        eta_unlock(&mu);
        return strdup("{\"ok\":true}");
    }
    char *o = malloc(256);
    if (o) snprintf(o, 256, "{\"ok\":false,\"error\":\"%s\"}", bad);
    return o;
}

static void *serve(void *arg)
{
    (void)arg;
    char *line = malloc(MAX_LINE);
    for (;;) {
        sock_t c = accept(lsock, NULL, NULL);
        if (c == BAD_SOCK) { eta_sleep_ms(100); continue; }
        player_who who = { 0 };
#ifdef _WIN32
        DWORD to = 2000;
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof to);
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, (const char *)&to, sizeof to);
#else
        struct timeval to = { 2, 0 };
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof to);
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof to);
        struct ucred cr;
        socklen_t cl = sizeof cr;
        if (!getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cr, &cl)) who = (player_who){ true, (uint32_t)cr.uid, (uint32_t)cr.gid };
#endif
        size_t n = 0;
        int r = 1;
        /* one line; read in blocks (a file list can be long), stop at the newline */
        while (line && n < MAX_LINE - 1 && (r = (int)recv(c, line + n, (int)(MAX_LINE - 1 - n), 0)) > 0) {
            char *nl = memchr(line + n, '\n', (size_t)r);
            n += (size_t)r;
            if (nl) { n = (size_t)(nl - line); break; }
        }
        char *o = NULL;
        if (line) { line[n] = 0; o = reply_for(line, &who); }
        if (o) {
            send(c, o, (int)strlen(o), 0);
            send(c, "\n", 1, 0);
            free(o);
        }
#ifdef _WIN32
        shutdown(c, SD_SEND);   /* without it a client reading to EOF sometimes never sees the close */
#else
        shutdown(c, SHUT_WR);
#endif
        sock_close(c);
    }
    return NULL;
}

int status_start(const char *path)
{
    eta_mutex_init(&mu);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (strlen(path) >= sizeof a.sun_path) { fprintf(stderr, "eta-send: status socket path too long\n"); return -1; }
    strcpy(a.sun_path, path);
#ifdef _WIN32
    char dir[MAX_PATH];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '\\');
    if (slash) { *slash = 0; CreateDirectoryA(dir, NULL); }
    DeleteFileA(path);   /* a stale socket from a previous run */
#else
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash && slash != dir) { *slash = 0; mkdir(dir, 0755); }   /* /run/eta-send outside the service */
    unlink(path);
#endif
    lsock = socket(AF_UNIX, SOCK_STREAM, 0);
    if (lsock == BAD_SOCK || bind(lsock, (struct sockaddr *)&a, sizeof a) || listen(lsock, 8)) {
#ifdef _WIN32
        fprintf(stderr, "eta-send: status socket %s: error %d (eta-tui won't connect)\n", path, WSAGetLastError());
#else
        fprintf(stderr, "eta-send: status socket %s: %s (eta-tui won't connect)\n", path, strerror(errno));
#endif
        if (lsock != BAD_SOCK) sock_close(lsock);
        lsock = BAD_SOCK;
        return -1;
    }
#ifndef _WIN32
    if (geteuid() == 0) {   /* like eta-rx's: the group eta may use it (design item 24) */
        struct group *g = getgrnam("eta");
        if (g && chown(path, (uid_t)-1, g->gr_gid)) perror("chown status socket");
        chmod(path, 0660);
    } else {
        chmod(path, 0600);
    }
#endif
    return eta_thread(serve, NULL);
}

void status_publish(const char *status, const char *peers, const char *interfaces)
{
    if (lsock == BAD_SOCK) return;
    const char *in[3] = { status, peers, interfaces };
    char *n[3];
    for (int i = 0; i < 3; i++) n[i] = strdup(in[i]);
    eta_lock(&mu);
    for (int i = 0; i < 3; i++) { free(snap[i]); snap[i] = n[i]; }
    eta_unlock(&mu);
}

static uint32_t take(uint32_t *req)
{
    eta_lock(&mu);
    uint32_t v = *req;
    *req = 0;
    eta_unlock(&mu);
    return v;
}

bool status_take_unpair(void) { return lsock != BAD_SOCK && take(&unpair_req); }
uint32_t status_take_cycle(void) { return lsock != BAD_SOCK ? take(&cycle_req) : 0; }
uint32_t status_take_rx_buffer(void) { return lsock != BAD_SOCK ? take(&rxbuf_req) : 0; }
int status_take_rx_block(void) { return lsock != BAD_SOCK ? (int)take(&block_req) - 1 : -1; }
int status_take_mode(void) { return lsock != BAD_SOCK ? (int)take(&mode_req) - 1 : -1; }
int status_take_autoswitch(void) { return lsock != BAD_SOCK ? (int)take(&asw_req) - 1 : -1; }

bool status_take_rx_output(char *out, size_t cap)
{
    if (lsock == BAD_SOCK) return false;
    eta_lock(&mu);
    bool r = rxout_set;
    if (r) snprintf(out, cap, "%s", rxout_req);
    rxout_set = false;
    eta_unlock(&mu);
    return r;
}

bool status_take_feed(char *out, size_t cap)
{
    if (lsock == BAD_SOCK) return false;
    eta_lock(&mu);
    bool r = feed_req[0] != 0;
    if (r) snprintf(out, cap, "%s", feed_req);
    feed_req[0] = 0;
    eta_unlock(&mu);
    return r;
}

bool status_take_group(char *out, size_t cap)
{
    if (lsock == BAD_SOCK) return false;
    eta_lock(&mu);
    bool r = group_set;
    if (r) snprintf(out, cap, "%s", group_req);
    group_set = false;
    eta_unlock(&mu);
    return r;
}

int status_take_ahead(void) { return lsock != BAD_SOCK ? (int)take(&ahead_req) - 1 : -1; }

bool status_take_interface(char *out, size_t cap)
{
    if (lsock == BAD_SOCK) return false;
    eta_lock(&mu);
    bool r = iface_req[0];
    if (r) snprintf(out, cap, "%s", iface_req);
    iface_req[0] = 0;
    eta_unlock(&mu);
    return r;
}

void status_interface(const char *mode, const char *name)
{
    if (lsock == BAD_SOCK) return;
    eta_lock(&mu);
    snprintf(if_mode, sizeof if_mode, "%s", mode);
    snprintf(if_name, sizeof if_name, "%s", name);
    eta_unlock(&mu);
}

int status_take_dither(void) { return lsock != BAD_SOCK ? (int)take(&dither_req) - 1 : -1; }
int status_take_dsd(void) { return lsock != BAD_SOCK ? (int)take(&dsd_req) - 1 : -1; }

bool status_take_rx_pair(char out[2 * ETA_DEVID_LEN + 1])
{
    if (lsock == BAD_SOCK) return false;
    eta_lock(&mu);
    memcpy(out, rxpair_req, sizeof rxpair_req);
    rxpair_req[0] = 0;
    eta_unlock(&mu);
    return out[0] != 0;
}
