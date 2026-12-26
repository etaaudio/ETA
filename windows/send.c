/* eta-send's status socket (eta-protocol/docs/status-socket.md): questions, commands, and its answers read. SPDX-License-Identifier: MIT */
#include "app.h"
#include <afunix.h>
#include <stdarg.h>

int ask(const char *cmd, char *out, size_t cap) { return ask_within(2000, cmd, out, cap); }
int ask_within(int ms, const char *cmd, char *out, size_t cap)
{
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
const char *jfind(const char *j, const char *key)
{
    char k[64];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = j ? strstr(j, k) : NULL;
    return p ? p + strlen(k) : NULL;
}

/* One past the end of the JSON value at p. */
static const char *jend(const char *p)
{
    int depth = 0;
    bool str = false;
    for (; *p; p++) {
        if (str) {
            if (*p == '\\' && p[1]) p++;
            else if (*p == '"') { str = false; if (!depth) return p + 1; }
        } else if (*p == '"') str = true;
        else if (*p == '{' || *p == '[') depth++;
        else if (*p == '}' || *p == ']') { if (!depth) return p; if (!--depth) return p + 1; }
        else if (*p == ',' && !depth) return p;
    }
    return p;
}

void jsub(const char *j, const char *key, char *out, size_t cap)
{
    const char *p = jfind(j, key), *e = p ? jend(p) : p;
    size_t n = p ? (size_t)(e - p) : 0;
    if (n >= cap) n = 0;
    memcpy(out, p ? p : "", n);
    out[n] = 0;
}

double jnum(const char *j, const char *key)
{
    const char *p = jfind(j, key);
    return p && (*p == '-' || (*p >= '0' && *p <= '9')) ? strtod(p, NULL) : NAN;
}

bool jbool(const char *j, const char *key)
{
    const char *p = jfind(j, key);
    return p && !strncmp(p, "true", 4);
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

/* The next object of the array text at *p (ending at end), copied to out; false at the end. */
bool jnext(const char **p, const char *end, char *out, size_t cap)
{
    const char *b = strchr(*p, '{');
    if (!b || b >= end) return false;
    const char *e = jend(b);
    size_t n = (size_t)(e - b) < cap ? (size_t)(e - b) : cap - 1;
    memcpy(out, b, n);
    out[n] = 0;
    *p = e;
    return true;
}

/* ---- commands, on their own thread so a busy eta-send never stalls the window ---- */

void run_now(char *cmd)
{
    char r[1024];   /* `play files` is long, but its reply is short */
    wchar_t e[300], w[600], name[64];
    e[0] = 0;
    if (ask(cmd, r, sizeof r)) wcscpy(e, L"eta-send isn't running. It starts at logon: Task Scheduler, \"ETA sender\".");
    else if (!jbool(r, "ok") && !jstr(r, "error", e, N(e))[0]) wcscpy(e, L"failed");
    if (e[0]) {
        cmd[strcspn(cmd, "\t")] = 0;   /* `play files 3` without its paths */
        if (!MultiByteToWideChar(CP_UTF8, 0, cmd, -1, name, N(name))) wcscpy(name, L"command");
        swprintf(w, N(w), L"%ls: %ls", name, e);
        wchar_t *m = _wcsdup(w);
        if (m && !PostMessageW(win, WM_APP_ERROR, 0, (LPARAM)m)) free(m);
    }
    free(cmd);
}
static DWORD WINAPI run_thread(void *arg) { run_now(arg); return 0; }

static void run_owned(char *cmd)
{
    HANDLE t = cmd ? CreateThread(NULL, 0, run_thread, cmd, 0, NULL) : NULL;
    if (t) CloseHandle(t); else free(cmd);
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

static DWORD WINAPI poller(void *arg)
{
    (void)arg;
    static char last[16384];   /* the status last posted: an unchanged one isn't redrawn */
    for (unsigned tick = 0;; tick++) {
        char *s = malloc(16384);
        if (s && ask("status", s, 16384)) { free(s); s = NULL; }   /* NULL: eta-send isn't running */
        if (s && !strcmp(s, last)) free(s);
        else {
            snprintf(last, sizeof last, "%s", s ? s : "");
            if (!PostMessageW(win, WM_APP_STATUS, 0, (LPARAM)s)) free(s);
        }
        if (tick % 2 == 0) {   /* the receivers heard: every 2 s, as on the Mac */
            char *p = malloc(8192);
            if (p && ask("peers", p, 8192)) p[0] = 0;
            if (p && !PostMessageW(win, WM_APP_PEERS, 0, (LPARAM)p)) free(p);
        }
        Sleep(1000);   /* each status redraws the window: once a second is enough */
    }
    return 0;
}

void poll_start(void) { HANDLE t = CreateThread(NULL, 0, poller, NULL, 0, NULL); if (t) CloseHandle(t); }

double jnum_or(const char *j, const char *key, double otherwise) { double v = jnum(j, key); return isfinite(v) ? v : otherwise; }

/* A string value as it is in the JSON (ids: hex, MACs, udp:[fe80::...]); "" if absent or null. */
char *jraw(const char *j, const char *key, char *out, size_t cap)
{
    char v[128];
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
