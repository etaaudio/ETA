/* eta-send's status socket (eta-protocol/docs/status-socket.md): questions, commands, and its answers read. SPDX-License-Identifier: MIT */
#include "app.h"
#include <afunix.h>
#include <stdarg.h>

int ask(const char *cmd, char *out, size_t cap) { return ask_within(2000, cmd, out, cap); }
int ask_within(int ms, const char *cmd, char *out, size_t cap)
{
    if (out_here && !strncmp(cmd, "play ", 5)) return out_ask(ms, cmd, out, cap);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    const char *base = getenv("LOCALAPPDATA");
    snprintf(a.sun_path, sizeof a.sun_path, "%s\\ETA\\eta-send.sock", base ? base : ".");
    SOCKET s = socket(AF_UNIX, SOCK_STREAM, 0);
    size_t n = 0, len = strlen(cmd);
    int r = -1;
    if (s != INVALID_SOCKET && !connect(s, (struct sockaddr *)&a, sizeof a)) {
        DWORD to = (DWORD)ms;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof to);
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&to, sizeof to);
        size_t sent = 0;
        int k = 1;
        while (sent < len && (k = send(s, cmd + sent, (int)(len - sent), 0)) > 0) sent += (size_t)k;
        if (sent == len && send(s, "\n", 1, 0) == 1)
            while (n + 1 < cap && (k = recv(s, out + n, (int)(cap - 1 - n), 0)) > 0) {
                n += (size_t)k;
                if (out[n - 1] == '\n') break;   /* Windows AF_UNIX doesn't always deliver the close */
            }
        r = n ? 0 : -1;
    }
    out[n] = 0;
    if (s != INVALID_SOCKET) closesocket(s);
    return r;
}

/* ponytail: a strstr JSON reader, enough for eta-send's replies, whose top-level keys come before the
 * nested ones: the first `"key":` wins, so nested objects (player, rx) are copied out with jsub and read
 * on their own. A real parser if a key ever collides. */
void jsub(const char *j, const char *key, char *out, size_t cap)
{
    const char *p = jfind(j, key), *e = p ? jend(p) : p;
    size_t n = p ? (size_t)(e - p) : 0;
    if (n >= cap) n = 0;
    memcpy(out, p ? p : "", n);
    out[n] = 0;
}

/* A string value as UTF-16; "" if absent or not a string. */
const wchar_t *jstr(const char *j, const char *key, wchar_t *out, int cap)
{
    const char *p = jfind(j, key);
    char u[1024];
    size_t n = 0;
    if (p && *p == '"')
        for (p++; *p && *p != '"' && n + 4 < sizeof u; p++) {
            if (*p != '\\') { u[n++] = *p; continue; }
            p++;
            if (*p == 'u' && strlen(p) >= 5) {   /* eta-send escapes only control characters this way */
                unsigned c = (unsigned)strtoul((char[5]){ p[1], p[2], p[3], p[4], 0 }, NULL, 16);
                p += 4;
                if (c < 0x80) u[n++] = (char)c;
                else if (c < 0x800) { u[n++] = (char)(0xC0 | c >> 6); u[n++] = (char)(0x80 | (c & 0x3F)); }
                else { u[n++] = (char)(0xE0 | c >> 12); u[n++] = (char)(0x80 | (c >> 6 & 0x3F)); u[n++] = (char)(0x80 | (c & 0x3F)); }
            } else if (*p) u[n++] = strchr("nrtbf", *p) ? ' ' : *p;
            else break;
        }
    u[n] = 0;
    if (!MultiByteToWideChar(CP_UTF8, 0, u, -1, out, cap)) out[0] = 0;
    return out;
}

/* ---- commands, on their own thread so a busy eta-send never stalls the window ---- */

/* Each play and each stop gets a number on the window's thread, for its own thread may be late: a song is decoded first, and a disk or a driver may be slow. They are carried out one at a
 * time. A play that isn't the newest any more does nothing, and neither does a stop when something newer was carried out. */
static volatile LONG asked, done, went_well;
static _Thread_local LONG mine;   /* 0: a command without a number */
static SRWLOCK one_by_one = SRWLOCK_INIT;

LONG turn_take(void) { return InterlockedIncrement(&asked); }
void turn_done(LONG n) { for (LONG was; (was = done) < n && InterlockedCompareExchange(&done, n, was) != was;) ; }
bool on_its_way(void) { return done != asked; }
bool outdated(void) { return mine && mine != asked; }
bool still_so(LONG n) { return n == asked; }
bool turn_ok(LONG n) { return n == went_well; }

bool run_now(char *cmd)
{
    char r[1024];   /* `play files` is long, but its reply is short */
    wchar_t e[300], w[600], name[64];
    bool ok = false;
    e[0] = 0;
    if (ask(cmd, r, sizeof r)) wcscpy(e, L"eta-send isn't running. It starts when you sign in to Windows. To start it now, run \"ETA sender\" in Task Scheduler.");
    else if (!(ok = jbool(r, "ok")) && !jstr(r, "error", e, N(e))[0]) wcscpy(e, L"failed");
    if (!wcscmp(e, L"nothing is playing")) e[0] = 0;   /* it was stopped or ended just now: the window shows it with the next status */
    if (e[0] && !outdated()) {
        cmd[strcspn(cmd, "\t")] = 0;   /* `play files 3` without its paths */
        if (!MultiByteToWideChar(CP_UTF8, 0, cmd, -1, name, N(name))) wcscpy(name, L"command");
        swprintf(w, N(w), L"%ls: %ls", name, e);
        wchar_t *m = _wcsdup(w);
        if (m && !PostMessageW(win, WM_APP_ERROR, 0, (LPARAM)m)) free(m);
    }
    free(cmd);
    return ok;
}
/* Pause and Play while a song is on its way. What plays until then hears of it at once, and the song when it is there: `play files` and `play seek` both end a pause. */
static volatile LONG hold;   /* the song's number: it waits. Below 0: it plays */
static SRWLOCK hold_one = SRWLOCK_INIT;
bool on_hold(bool otherwise) { LONG h = hold, n = asked; return h == n || (h != -n && otherwise); }
static void hold_tell(LONG n, bool there)   /* there: the song just came. Each command has its own thread, and the last one says what was pressed last */
{
    static LONG told;
    char r[1024];
    AcquireSRWLockExclusive(&hold_one);
    LONG h = hold;
    if ((h == n || h == -n) && n == asked && (there || h != told)) { ask(h > 0 ? "play pause" : "play resume", r, sizeof r); told = h; }
    ReleaseSRWLockExclusive(&hold_one);
}
static DWORD WINAPI hold_thread(void *n) { hold_tell((LONG)(LONG_PTR)n, false); return 0; }
void hold_song(bool on)
{
    LONG n = asked;
    hold = on ? n : -n;
    HANDLE t = CreateThread(NULL, 0, hold_thread, (void *)(LONG_PTR)n, 0, NULL);
    if (t) CloseHandle(t);
}
void run_turn(char *cmd, LONG n, double from)
{
    char seek[40], r[1024];
    AcquireSRWLockExclusive(&one_by_one);
    mine = n;
    if (n > done && (n == asked || !strcmp(cmd, "play stop"))) {
        bool song = strcmp(cmd, "play stop"), ok = run_now(cmd);
        if (ok && from > 0 && !outdated()) { snprintf(seek, sizeof seek, "play seek %.1f", from); ask(seek, r, sizeof r); }   /* no message if it can't: a damaged file may only play from its start, and the status says so */
        if (ok) went_well = n;
        if (ok && song) hold_tell(n, true);
    } else free(cmd);
    turn_done(n);
    ReleaseSRWLockExclusive(&one_by_one);
}
/* Next and Previous are for the queue that was there when they were pressed: after a play that came since, one that is late would pass over a song of the new queue. */
typedef struct { LONG n; char cmd[20]; } move;
static DWORD WINAPI move_thread(void *arg)
{
    move *m = arg;
    AcquireSRWLockExclusive(&one_by_one);
    char *c = m->n == asked ? _strdup(m->cmd) : NULL;
    if (c) run_now(c);
    ReleaseSRWLockExclusive(&one_by_one);
    free(m);
    return 0;
}
void run_move(const char *cmd)
{
    move *m = malloc(sizeof *m);
    if (!m) return;
    m->n = asked; snprintf(m->cmd, sizeof m->cmd, "%s", cmd);
    HANDLE t = CreateThread(NULL, 0, move_thread, m, 0, NULL);
    if (t) CloseHandle(t); else free(m);
}
static DWORD WINAPI run_thread(void *arg) { run_now(arg); return 0; }
static DWORD WINAPI stop_thread(void *n) { char *c = _strdup("play stop"); if (c) run_turn(c, (LONG)(LONG_PTR)n, 0); return 0; }

void stop_now(void) { stop_thread((void *)(LONG_PTR)turn_take()); }

static void run_owned(char *cmd)
{
    LONG n = cmd && !strcmp(cmd, "play stop") ? turn_take() : 0;
    HANDLE t = cmd ? CreateThread(NULL, 0, n ? stop_thread : run_thread, n ? (void *)(LONG_PTR)n : cmd, 0, NULL) : NULL;
    if (t) CloseHandle(t); else turn_done(n);
    if (n || !t) free(cmd);
}

void run(const char *fmt, ...)
{
    char *c = malloc(1024);   /* `group` with 8 receivers */
    va_list ap;
    va_start(ap, fmt);
    if (c) vsnprintf(c, 1024, fmt, ap);
    va_end(ap);
    run_owned(c);
}

/* Each waits for the thread of the one before, else a slow On could arrive after Off. Only the window's thread starts them. */
typedef struct { HANDLE before; char cmd[]; } next;
static DWORD WINAPI next_thread(void *arg)
{
    next *a = arg;
    if (a->before) { WaitForSingleObject(a->before, INFINITE); CloseHandle(a->before); }
    char *c = _strdup(a->cmd);
    free(a);
    if (c) run_now(c);
    return 0;
}
void run_next(const char *fmt, ...)
{
    static HANDLE before;
    next *a = malloc(sizeof *a + 200);
    if (!a) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(a->cmd, 200, fmt, ap);
    va_end(ap);
    a->before = before;
    HANDLE t = CreateThread(NULL, 0, next_thread, a, 0, NULL);
    if (t) before = t; else free(a);   /* `before` stays, for the next one */
}

static volatile LONG poll_ms = 1000;
void poll_often(bool on) { poll_ms = on ? 200 : 1000; }
static DWORD WINAPI poller(void *arg)
{
    (void)arg;
    static char last[16384];   /* the status last posted: an unchanged one isn't redrawn */
    LONG at = 0;
    for (unsigned tick = 0;; tick++) {
        LONG now = done;   /* after each play and stop the window waits for one, also when it is as before */
        char *s = malloc(16384);
        if (s && ask("status", s, 16384)) { free(s); s = NULL; }   /* NULL: eta-send isn't running */
        if (s && !strcmp(s, last) && now == at) free(s);
        else {
            at = now;
            snprintf(last, sizeof last, "%s", s ? s : "");
            if (!PostMessageW(win, WM_APP_STATUS, (WPARAM)now, (LPARAM)s)) free(s);   /* now: what was carried out before it was asked for */
        }
        if (tick % 2 == 0) {   /* the receivers heard: every 2 s, as on the Mac */
            char *p = malloc(8192);
            if (p && ask("peers", p, 8192)) p[0] = 0;
            if (p && !PostMessageW(win, WM_APP_PEERS, 0, (LPARAM)p)) free(p);
        }
        if (out_here) {
            char *h = malloc(8192);
            LONG seen = done, n = asked;
            if (h) { out_ask(2000, "status", h, 8192); if (!PostMessageW(win, WM_APP_HERE, (WPARAM)(DWORD)seen << 32 | (DWORD)n, (LPARAM)h)) free(h); }
        }
        for (LONG ms = 0; ms < poll_ms; ms += 50) Sleep(50);   /* each status redraws the window: once a second is enough, but at the end of a song */
    }
    return 0;
}

void poll_start(void) { HANDLE t = CreateThread(NULL, 0, poller, NULL, 0, NULL); if (t) CloseHandle(t); }

/* A string value as it is in the JSON (ids: hex, MACs, udp:[fe80::...]); "" if absent or null. */
char *jraw(const char *j, const char *key, char *out, size_t cap)
{
    char v[512];   /* a file's name may be long */
    jsub(j, key, v, sizeof v);
    size_t n = v[0] == '"' && strlen(v) >= 2 ? strlen(v) - 2 : 0;
    snprintf(out, cap, "%.*s", (int)n, v + 1);
    return out;
}

/* The object in array text arr whose key is val, copied to out; false if none. */
bool jfind_obj(const char *arr, const char *key, const char *val, char *out, size_t cap)
{
    char k[80];
    for (const char *p = arr, *e = arr + strlen(arr); jnext(&p, e, out, cap);)
        if (!strcmp(jraw(out, key, k, sizeof k), val)) return true;
    return false;
}
