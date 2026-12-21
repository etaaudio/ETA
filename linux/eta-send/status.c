/* eta-send's status socket, Linux and Windows (status.h). SPDX-License-Identifier: MIT */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE   /* struct ucred: who is asking */
#endif
#ifdef _WIN32
#include <winsock2.h>   /* before windows.h (eta_thread.h) */
#include <afunix.h>
#endif
#include "status.h"
#include "eta_thread.h"
#include "player.h"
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
static uint32_t unpair_req, cycle_req, rxbuf_req, dsd_req, mode_req;   /* 0 = none; dsd_req, mode_req: the mode + 1 */
static char rxpair_req[2 * ETA_DEVID_LEN + 1];       /* "" = none */
static char group_req[8 * 66];   /* revision 1.9: `group a,b`; valid while group_set */
static bool group_set;
static char rxout_req[4 * 66];   /* revision 1.10: `rx output a b`; valid while rxout_set */
static bool rxout_set;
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

static char *reply_for(char *cmd, const player_who *who)
{
    cmd[strcspn(cmd, "\r\n")] = 0;
    int i = !strcmp(cmd, "status") ? 0 : !strcmp(cmd, "peers") ? 1 : !strcmp(cmd, "interfaces") ? 2 : -1;
    if (i >= 0) {
        eta_lock(&mu);
        char *o = strdup(snap[i] ? snap[i] : "{\"ok\":false,\"error\":\"not ready\"}");
        eta_unlock(&mu);
        return o;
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
        if (us < 250 || us > 4000 || us % 250) bad = "cycle must be 250..4000 us in steps of 250";
        else { req = &cycle_req; v = (uint32_t)us; }
    } else if (!strncmp(cmd, "rx buffer ", 10)) {
        long ms = strtol(cmd + 10, NULL, 10);
        if (ms < 10 || ms > 500) bad = "buffer must be 10..500 ms";
        else { req = &rxbuf_req; v = (uint32_t)ms; }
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
        v = !strcmp(m, "auto") ? 1 : !strcmp(m, "native") ? 2 : !strcmp(m, "dop") ? 3 : 0;
        if (v) req = &dsd_req;
        else bad = "dsd takes auto, native or dop";   /* as the Mac's etad */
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
    } else if (!strncmp(cmd, "pair ", 5)) bad = "pair from the receiver: eta-tui there, key p";
#ifdef _WIN32
    else if (!strncmp(cmd, "interface ", 10)) bad = "the interface is set at install (install.ps1 -Interface) or with --iface";
#else
    else if (!strncmp(cmd, "interface ", 10)) bad = "the interface is set with eta-setup sender, or --iface";
#endif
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
int status_take_mode(void) { return lsock != BAD_SOCK ? (int)take(&mode_req) - 1 : -1; }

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
