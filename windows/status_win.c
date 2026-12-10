/* eta-send's status socket on Windows. SPDX-License-Identifier: MIT */
#include <winsock2.h>
#include <afunix.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "status_win.h"

static CRITICAL_SECTION mu;
static char *snap[3];   /* status, peers, interfaces */
static volatile LONG unpair_req, cycle_req, rxbuf_req;   /* 0 = none */
static SOCKET lsock = INVALID_SOCKET;

const char *status_win_path(void)
{
    static char p[MAX_PATH];
    if (!p[0]) {
        const char *base = getenv("LOCALAPPDATA");
        snprintf(p, sizeof p, "%s\\ETA\\eta-send.sock", base ? base : ".");
    }
    return p;
}

static char *dup_or(const char *s) { return _strdup(s ? s : "{\"ok\":false,\"error\":\"not ready\"}"); }

static char *reply_for(char *cmd)
{
    cmd[strcspn(cmd, "\r\n")] = 0;
    int i = !strcmp(cmd, "status") ? 0 : !strcmp(cmd, "peers") ? 1 : !strcmp(cmd, "interfaces") ? 2 : -1;
    if (i >= 0) {
        EnterCriticalSection(&mu);
        char *o = dup_or(snap[i]);
        LeaveCriticalSection(&mu);
        return o;
    }
    if (!strcmp(cmd, "unpair")) { InterlockedExchange(&unpair_req, 1); return _strdup("{\"ok\":true}"); }
    if (!strncmp(cmd, "cycle ", 6)) {
        long us = strtol(cmd + 6, NULL, 10);
        if (us < 250 || us > 4000 || us % 250) return _strdup("{\"ok\":false,\"error\":\"cycle must be 250..4000 us in steps of 250\"}");
        InterlockedExchange(&cycle_req, us);
        return _strdup("{\"ok\":true}");
    }
    if (!strncmp(cmd, "rx buffer ", 10)) {
        long ms = strtol(cmd + 10, NULL, 10);
        if (ms < 10 || ms > 500) return _strdup("{\"ok\":false,\"error\":\"buffer must be 10..500 ms\"}");
        InterlockedExchange(&rxbuf_req, ms);
        return _strdup("{\"ok\":true}");
    }
    if (!strncmp(cmd, "pair ", 5)) return _strdup("{\"ok\":false,\"error\":\"pair from the receiver: eta-tui there, key p\"}");
    if (!strncmp(cmd, "interface ", 10))
        return _strdup("{\"ok\":false,\"error\":\"the interface is set at install (install.ps1 -Interface) or with --iface\"}");
    return _strdup("{\"ok\":false,\"error\":\"unknown command\"}");
}

static DWORD WINAPI serve(LPVOID arg)
{
    (void)arg;
    for (;;) {
        SOCKET c = accept(lsock, NULL, NULL);
        if (c == INVALID_SOCKET) { Sleep(100); continue; }
        DWORD to = 1000;
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof to);
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, (const char *)&to, sizeof to);
        char line[256];
        int n = 0, r;
        while (n < (int)sizeof line - 1 && (r = recv(c, line + n, 1, 0)) == 1 && line[n] != '\n') n++;
        line[n] = 0;
        char *o = reply_for(line);
        if (o) {
            send(c, o, (int)strlen(o), 0);
            send(c, "\n", 1, 0);
            free(o);
        }
        shutdown(c, SD_SEND);   /* without it a client reading to EOF sometimes never sees the close */
        closesocket(c);
    }
    return 0;
}

int status_win_start(const char *path)
{
    InitializeCriticalSection(&mu);
    char dir[MAX_PATH];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '\\');
    if (slash) { *slash = 0; CreateDirectoryA(dir, NULL); }
    DeleteFileA(path);   /* a stale socket from a previous run */
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (strlen(path) >= sizeof a.sun_path) { fprintf(stderr, "eta-send: status socket path too long\n"); return -1; }
    strcpy(a.sun_path, path);
    lsock = socket(AF_UNIX, SOCK_STREAM, 0);
    if (lsock == INVALID_SOCKET || bind(lsock, (struct sockaddr *)&a, sizeof a) || listen(lsock, 8)) {
        fprintf(stderr, "eta-send: status socket %s: error %d (eta-tui won't connect)\n", path, WSAGetLastError());
        if (lsock != INVALID_SOCKET) closesocket(lsock);
        lsock = INVALID_SOCKET;
        return -1;
    }
    HANDLE t = CreateThread(NULL, 0, serve, NULL, 0, NULL);
    if (!t) return -1;
    CloseHandle(t);
    return 0;
}

void status_win_publish(const char *status, const char *peers, const char *interfaces)
{
    if (lsock == INVALID_SOCKET) return;
    const char *in[3] = { status, peers, interfaces };
    char *n[3];
    for (int i = 0; i < 3; i++) n[i] = _strdup(in[i]);
    EnterCriticalSection(&mu);
    for (int i = 0; i < 3; i++) { free(snap[i]); snap[i] = n[i]; }
    LeaveCriticalSection(&mu);
}

bool status_win_take_unpair(void) { return InterlockedExchange(&unpair_req, 0) != 0; }
uint32_t status_win_take_cycle(void) { return (uint32_t)InterlockedExchange(&cycle_req, 0); }
uint32_t status_win_take_rx_buffer(void) { return (uint32_t)InterlockedExchange(&rxbuf_req, 0); }
