/* ETA Player for Windows: a drag-and-drop music player, bit-perfect, beside ETA's status and settings.
 * SPDX-License-Identifier: MIT
 *
 * The counterpart of the Mac's ETA Player (eta-player's mac/App/ETAPlayer.swift). It plays through eta-send's own
 * player (`play files`, docs/status-socket.md), which reads each track into RAM and feeds the stream
 * directly: Windows' mixer and volume are never in the way. Beside the playlist: the receiver's state,
 * computers waiting to pair with it (Allow: `rx pair <id>`), the send cycle, receiver buffer and DSD mode (as
 * the ETA tab), and one Receivers list: a tick per receiver plays to it (`group`, several together: beta),
 * its outputs under it (`rx output`, several in sync), Unpair. All of it over eta-send's status socket,
 * polled from a thread. Not here, as eta-send refuses them on Windows: choosing the network adapter
 * (chosen at install) and pairing a receiver that is only heard (`pair`).
 * "Keep in notification area" starts it with Windows, in the tray, and says when a computer is waiting
 * to pair. Installing and updating stay with the installer; "Uninstall ETA..." runs its uninstaller.
 * MP3, AAC, WMA and Apple Lossless, which eta-send doesn't read, are decoded here by Windows' Media
 * Foundation into a 24-bit WAV that eta-send plays (see "decoded by Windows" below). */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define COBJMACROS
#include <winsock2.h>
#include <afunix.h>
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "buffer_fit.h"

#define N(a) (sizeof(a) / sizeof *(a))
enum {
    ID_PREV = 100, ID_PLAY, ID_STOP, ID_NEXT, ID_TITLE, ID_FORMAT, ID_POS, ID_SEEK, ID_DUR, ID_LIST,
    ID_G_RX, ID_VERDICT, ID_INFO, ID_LEVEL, ID_G_WAIT, ID_WAIT, ID_ALLOW, ID_G_SET, ID_L_CYCLE, ID_CYCLE,
    ID_L_BUF, ID_BUFFER, ID_L_DSD, ID_DSD, ID_L_NET, ID_NET, ID_G_PAIR, ID_RXLIST, ID_UNPAIR, ID_PAIRNOTE, ID_SENDER, ID_SIZES, ID_L_DEFAULTS, ID_DEFAULTS,
    IDM_ADD_FILES = 200, IDM_ADD_FOLDER, IDM_TRAY, IDM_AUTOSWITCH, IDM_UNINSTALL, IDM_EXIT, IDM_OPEN, IDM_PLAY_ROW, IDM_REMOVE, IDM_UNPAIR,
};
enum { WM_APP_STATUS = WM_APP + 1, WM_APP_ERROR, WM_APP_TRAY, WM_APP_PEERS };
#define CLASS L"ETAPlayer"
#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define RUN_VALUE L"ETA Player"

/* Ready-made pairs, buffer and send cycle in us (eta-tui's DEFAULTS). Any other pair is the user's own: the last row. */
static const unsigned DEFAULTS[][2] = { { 20000, 500 }, { 300000, 4000 } };
static const wchar_t *const DEFAULT_NAMES[] = { L"ETA: 20 ms buffer, 0.5 ms sends (live)", L"Smooth: 300 ms buffer, 4 ms sends (0.3 s behind)", L"Your own: pick below" };
static const unsigned DEFAULT_ROWS[] = { 0, 1, 2 };
_Static_assert(sizeof DEFAULT_NAMES / sizeof *DEFAULT_NAMES == sizeof DEFAULTS / sizeof *DEFAULTS + 1, "a name for each, and the user's own");
static const unsigned CYCLES[] = { 125, 250, 500, 1000, 2000, 3000, 4000 };
static const wchar_t *const CYCLE_NAMES[] = { L"125 \u00b5s: for buffers under 1 ms", L"250 \u00b5s: steadiest wired", L"500 \u00b5s: default", L"1 ms",
                                              L"2 ms: lighter load", L"3 ms", L"4 ms: Wi-Fi" };
static const unsigned BUFFERS[] = { 350, 400, 500, 750, 1000, 1500, 2000, 3000, 5000, 6000, 10000, 12000, 20000, 24000, 30000, 48000, 50000, 96000, 100000, 150000, 200000, 300000, 500000 };   /* us */
static const wchar_t *const BUFFER_NAMES[] = { L"0.35 ms: may click", L"0.4 ms: may click", L"0.5 ms: may click", L"0.75 ms: may click", L"1 ms: may click", L"1.5 ms: may click",
                                               L"2 ms: may click", L"3 ms: may click", L"5 ms: may click", L"6 ms: may click", L"10 ms: real-time kernel", L"12 ms", L"20 ms",
                                               L"24 ms", L"30 ms: quiet wired", L"48 ms",
                                               L"50 ms: default", L"96 ms", L"100 ms: busy network", L"150 ms", L"200 ms: Wi-Fi", L"300 ms: weak Wi-Fi",
                                               L"500 ms: most robust" };
_Static_assert(sizeof BUFFERS / sizeof *BUFFERS == sizeof BUFFER_NAMES / sizeof *BUFFER_NAMES, "one name per size");
static const unsigned DSDS[] = { 0, 1, 2 };   /* eta-send's `dsd auto|native|dop` */
static const char *const DSD_MODES[] = { "auto", "native", "dop" };
static const unsigned SMODES[] = { 0, 1, 2 };   /* eta-send's `sender priority|normal|standby` */
static const char *const SMODE_NAMES[] = { "priority", "normal", "standby" };
static const wchar_t *const SMODE_LABELS[] = { L"Sender: Priority (always ready, more CPU)", L"Sender: Normal (idles when silent)",
                                               L"Sender: Standby (sends nothing)" };
static const wchar_t *const DSD_NAMES[] = { L"Auto: native if the DAC takes it", L"Native DSD", L"DoP (DSD over PCM)" };
static const wchar_t *const EXTS[] = { L"flac", L"wav", L"wave", L"aif", L"aiff", L"aifc", L"dsf", L"dff" };   /* eta_decode.c */
static const wchar_t *const MF_EXTS[] = { L"mp3", L"m4a", L"aac", L"wma" };   /* decoded here by Windows */

static HWND win;
static HFONT font, bold, glyphs;
static HICON icon_big, icon_small;
static UINT dpi = 96, taskbar_created;
static wchar_t **tracks;   /* the playlist: absolute paths */
static int ntracks, cap_tracks;
static int queue_lo = -1, queue_n, cur_row = -1;   /* the rows eta-send's queue came from; the playing row */
static bool player_on, paused, seeking;
static bool auto_switch = true;   /* eta-send's `autoswitch on|off` */
static unsigned shown_cycle, shown_buffer, shown_dsd = 99, shown_default = 99;
static int want_default = -1;   /* its cycle is set once the receiver holds its buffer: before, eta-send refuses a long one */
static ULONGLONG want_until;
static play_track track;
static int play_level;   /* the picture's colour: buffer_fit.h */
static unsigned shown_rate;            /* the rate sizes are counted at (live_rate); 0: ms only */
static unsigned view_min = 10000;      /* the receiver's smallest buffer, for the picture (draw_sizes) */
static size_t buf_first = N(BUFFERS);   /* the smallest BUFFERS entry listed: what the receiver (`buffer_min_ms`) and the cycle allow */
static char waiting_ids[4][33], shown_waiting[200], told_waiting[200];
static bool show_waiting;   /* the Waiting to pair box, at the top of the panel, only while someone waits (as on the Mac) */
static ULONGLONG waiting_until;   /* ...and for a while after: a request drops out of rx_waiting between polls, and the box
                                   * coming and going moved Allow (and the whole panel) from under the pointer */
#define WAITING_HOLD_MS 30000
static wchar_t shown_net[100];
static COLORREF verdict_color;

static int S(int x) { return MulDiv(x, (int)dpi, 96); }
static HWND item(int id) { return GetDlgItem(win, id); }

/* ---- eta-send's status socket ---- */

static int ask(const char *cmd, char *out, size_t cap)
{
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    const char *base = getenv("LOCALAPPDATA");
    snprintf(a.sun_path, sizeof a.sun_path, "%s\\ETA\\eta-send.sock", base ? base : ".");
    SOCKET s = socket(AF_UNIX, SOCK_STREAM, 0);
    size_t n = 0, len = strlen(cmd);
    int r = -1;
    if (s != INVALID_SOCKET && !connect(s, (struct sockaddr *)&a, sizeof a)) {
        DWORD to = 2000;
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
static const char *jfind(const char *j, const char *key)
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

static void jsub(const char *j, const char *key, char *out, size_t cap)
{
    const char *p = jfind(j, key), *e = p ? jend(p) : p;
    size_t n = p ? (size_t)(e - p) : 0;
    if (n >= cap) n = 0;
    memcpy(out, p ? p : "", n);
    out[n] = 0;
}

static double jnum(const char *j, const char *key)
{
    const char *p = jfind(j, key);
    return p && (*p == '-' || (*p >= '0' && *p <= '9')) ? strtod(p, NULL) : NAN;
}

static bool jbool(const char *j, const char *key)
{
    const char *p = jfind(j, key);
    return p && !strncmp(p, "true", 4);
}

/* A string value as UTF-16; "" if absent or not a string. */
static const wchar_t *jstr(const char *j, const char *key, wchar_t *out, int cap)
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
static bool jnext(const char **p, const char *end, char *out, size_t cap)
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

static DWORD WINAPI run_thread(void *arg)
{
    char *cmd = arg, r[1024];   /* `play files` is long, but its reply is short */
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
    return 0;
}

static void run_owned(char *cmd)
{
    HANDLE t = cmd ? CreateThread(NULL, 0, run_thread, cmd, 0, NULL) : NULL;
    if (t) CloseHandle(t); else free(cmd);
}

static void run(const char *fmt, ...)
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

/* ---- the playlist ---- */

static wchar_t *app_dir_file(const wchar_t *name, wchar_t *out)
{
    const wchar_t *base = _wgetenv(L"LOCALAPPDATA");
    swprintf(out, MAX_PATH, L"%ls\\ETA", base ? base : L".");
    CreateDirectoryW(out, NULL);
    swprintf(out, MAX_PATH, L"%ls\\ETA\\%ls", base ? base : L".", name);
    return out;
}

static void save(void)
{
    wchar_t p[MAX_PATH];
    FILE *f = _wfopen(app_dir_file(L"playlist.txt", p), L"wb");
    if (!f) return;
    for (int i = 0; i < ntracks; i++) {
        char u[4 * MAX_PATH];
        if (WideCharToMultiByte(CP_UTF8, 0, tracks[i], -1, u, sizeof u, NULL, NULL)) fprintf(f, "%s\n", u);
    }
    fclose(f);
}

static void append(const wchar_t *path)
{
    if (ntracks == cap_tracks) {
        int c = cap_tracks ? 2 * cap_tracks : 256;
        wchar_t **t = realloc(tracks, (size_t)c * sizeof *t);
        if (!t) return;
        tracks = t;
        cap_tracks = c;
    }
    if ((tracks[ntracks] = _wcsdup(path))) ntracks++;
}

static bool has_ext(const wchar_t *path, const wchar_t *const *exts, size_t n)
{
    const wchar_t *e = PathFindExtensionW(path);
    for (size_t i = 0; *e && i < n; i++)
        if (!_wcsicmp(e + 1, exts[i])) return true;
    return false;
}

static bool is_mf(const wchar_t *path) { return has_ext(path, MF_EXTS, N(MF_EXTS)); }
static bool is_audio(const wchar_t *path) { return has_ext(path, EXTS, N(EXTS)) || is_mf(path); }

static int by_name(const void *a, const void *b) { return StrCmpLogicalW(*(wchar_t *const *)a, *(wchar_t *const *)b); }

/* A file, or a folder's audio files (recursively, in Explorer's name order). */
static void add_path(const wchar_t *path)
{
    DWORD at = GetFileAttributesW(path);
    if (at == INVALID_FILE_ATTRIBUTES) return;
    if (!(at & FILE_ATTRIBUTE_DIRECTORY)) { if (is_audio(path)) append(path); return; }
    wchar_t pat[MAX_PATH], **sub = NULL;
    int n = 0, cap = 0;
    swprintf(pat, N(pat), L"%ls\\*", path);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (n == cap) {
            wchar_t **t = realloc(sub, (size_t)(cap = cap ? 2 * cap : 64) * sizeof *t);
            if (!t) break;
            sub = t;
        }
        size_t len = wcslen(path) + wcslen(fd.cFileName) + 2;
        if ((sub[n] = malloc(len * sizeof(wchar_t)))) swprintf(sub[n++], len, L"%ls\\%ls", path, fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    qsort(sub, (size_t)n, sizeof *sub, by_name);
    for (int i = 0; i < n; i++) { add_path(sub[i]); free(sub[i]); }
    free(sub);
}

static void list_changed(void)
{
    ListView_SetItemCountEx(item(ID_LIST), ntracks, 0);
    InvalidateRect(item(ID_LIST), NULL, FALSE);
    save();
}

static void load(void)
{
    wchar_t p[MAX_PATH], w[MAX_PATH];
    char u[4 * MAX_PATH];
    FILE *f = _wfopen(app_dir_file(L"playlist.txt", p), L"rb");
    if (!f) return;
    while (fgets(u, sizeof u, f)) {
        u[strcspn(u, "\r\n")] = 0;
        if (u[0] && MultiByteToWideChar(CP_UTF8, 0, u, -1, w, N(w))) append(w);
    }
    fclose(f);
}

static void remove_selected(void)
{
    HWND lv = item(ID_LIST);
    int k = 0;
    for (int i = 0; i < ntracks; i++) {
        if (ListView_GetItemState(lv, i, LVIS_SELECTED)) free(tracks[i]);
        else tracks[k++] = tracks[i];
    }
    ntracks = k;
    ListView_SetItemState(lv, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    queue_lo = cur_row = -1;   /* the playing queue no longer maps to rows */
    list_changed();
}

static int selected_row(void) { return ListView_GetNextItem(item(ID_LIST), -1, LVNI_SELECTED); }

/* ---- MP3, AAC, WMA and Apple Lossless: decoded by Windows ----
 * eta-send's player reads FLAC, WAV, AIFF, DSF and DFF itself. For these, ETA Player decodes with Media
 * Foundation to a 24-bit WAV in %LOCALAPPDATA%\ETA\decoded and queues that instead. eta-send reads the
 * track due and the next into RAM as soon as they are queued, so only a few need to exist: the track
 * before the playing one, it and the next three (the decoder thread keeps them, deleting the rest).
 * ALAC comes out bit-exact (16- and 24-bit samples survive float); MP3, AAC and WMA are lossy, and the
 * window says so. ponytail: skipping ahead faster than the decoder (about 1 s a track) skips a track. */
static CRITICAL_SECTION dec_mu, dec_one;   /* dec_one: one decode at a time, none twice */
static HANDLE dec_wake;
static volatile LONG dec_gen;   /* moves on when the wanted tracks change: a decode for the old ones stops */
static wchar_t *dec_want[8];   /* the sources to keep decoded (copies: the playlist may change meanwhile) */
static int dec_nwant;
static struct { uint64_t h; wchar_t codec[8]; } dec_codecs[32];
static unsigned dec_ncodecs;

static uint64_t fnv(const wchar_t *s)
{
    uint64_t h = 1469598103934665603ULL;
    for (; *s; s++) { h ^= (uint64_t)towlower(*s); h *= 1099511628211ULL; }
    return h;
}

static wchar_t *decoded_dir(wchar_t *out)
{
    app_dir_file(L"decoded", out);
    CreateDirectoryW(out, NULL);
    return out;
}

/* What eta-send is given for a track: the file itself, or its decoded WAV. */
static void queued_path(const wchar_t *src, wchar_t *out)
{
    wchar_t d[MAX_PATH];
    if (is_mf(src)) swprintf(out, MAX_PATH, L"%ls\\%016llx.wav", decoded_dir(d), (unsigned long long)fnv(src));
    else swprintf(out, MAX_PATH, L"%ls", src);
}

/* "MP3", "AAC", "ALAC", "WMA"... for a decoded track; "" until it is decoded. */
static void codec_of(const wchar_t *src, wchar_t *out)
{
    uint64_t h = fnv(src);
    out[0] = 0;
    EnterCriticalSection(&dec_mu);
    for (size_t i = 0; i < N(dec_codecs); i++)
        if (dec_codecs[i].h == h) wcscpy(out, dec_codecs[i].codec);
    LeaveCriticalSection(&dec_mu);
}

/* src to dst, a 24-bit stereo WAV (mono doubled; ponytail: more channels keep the first two). */
static bool mf_decode(const wchar_t *src, const wchar_t *dst, wchar_t *codec, const volatile LONG *gen, LONG at)
{
    const DWORD S = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    IMFSourceReader *r = NULL;
    IMFMediaType *t = NULL;
    FILE *f = NULL;
    bool ok = false;
    uint64_t frames = 0;
    UINT32 rate = 0, ch = 0;
    GUID sub = { 0 };
    wcscpy(codec, L"lossy");
    if (FAILED(MFCreateSourceReaderFromURL(src, NULL, &r))) return false;
    if (SUCCEEDED(IMFSourceReader_GetNativeMediaType(r, S, 0, &t))) {
        IMFMediaType_GetGUID(t, &MF_MT_SUBTYPE, &sub);
        IMFMediaType_Release(t);
        t = NULL;
    }
    wcscpy(codec, IsEqualGUID(&sub, &MFAudioFormat_MP3) ? L"MP3" : IsEqualGUID(&sub, &MFAudioFormat_AAC) ? L"AAC"
                : IsEqualGUID(&sub, &MFAudioFormat_ALAC) ? L"ALAC" : IsEqualGUID(&sub, &MFAudioFormat_WMAudioV8)
                  || IsEqualGUID(&sub, &MFAudioFormat_WMAudioV9) ? L"WMA" : L"lossy");
    if (FAILED(MFCreateMediaType(&t))) goto out;
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
    IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &MFAudioFormat_Float);
    if (FAILED(IMFSourceReader_SetCurrentMediaType(r, S, NULL, t))) goto out;
    IMFMediaType_Release(t);
    t = NULL;
    if (FAILED(IMFSourceReader_GetCurrentMediaType(r, S, &t))) goto out;
    IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate);
    IMFMediaType_GetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, &ch);
    if (!rate || !ch || !(f = _wfopen(dst, L"wb"))) goto out;
    uint8_t h[44] = { 0 };
    fwrite(h, 1, sizeof h, f);
    for (;;) {
        DWORD flags = 0;
        IMFSample *s = NULL;
        IMFMediaBuffer *b = NULL;
        if ((gen && *gen != at) || FAILED(IMFSourceReader_ReadSample(r, S, 0, NULL, &flags, NULL, &s))) break;
        if (s && SUCCEEDED(IMFSample_ConvertToContiguousBuffer(s, &b))) {
            BYTE *p;
            DWORD len;
            if (SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &len))) {
                const float *x = (const float *)p;
                DWORD n = len / 4 / ch;
                uint8_t *o = malloc((size_t)n * 6 + 1);
                for (DWORD i = 0; o && i < n; i++)
                    for (UINT32 c = 0; c < 2; c++) {
                        float v = x[i * ch + (ch > 1 ? c : 0)] * 8388608.0f;
                        long q = v >= 8388607.0f ? 8388607 : v <= -8388608.0f ? -8388608   /* not lrintf: MinGW's */
                               : (long)(v + (v < 0 ? -0.5f : 0.5f));                        /* doubles the time */
                        uint8_t *d = o + i * 6 + c * 3;
                        d[0] = (uint8_t)q; d[1] = (uint8_t)(q >> 8); d[2] = (uint8_t)(q >> 16);
                    }
                if (o) { fwrite(o, 6, n, f); frames += n; }
                free(o);
                IMFMediaBuffer_Unlock(b);
            }
            IMFMediaBuffer_Release(b);
        }
        if (s) IMFSample_Release(s);
        if (flags & MF_SOURCE_READERF_ERROR) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { ok = frames > 0; break; }
    }
    if (ok) {   /* the header, now the length is known: PCM, 2 channels, 24-bit */
        uint32_t data = (uint32_t)(frames * 6), v[] = { 36 + data, 16, 1 | 2 << 16, rate, rate * 6, 6 | 24 << 16, data };
        memcpy(h, "RIFF", 4); memcpy(h + 4, &v[0], 4); memcpy(h + 8, "WAVEfmt ", 8); memcpy(h + 16, &v[1], 20);
        memcpy(h + 36, "data", 4); memcpy(h + 40, &v[6], 4);
        ok = !fseek(f, 0, SEEK_SET) && fwrite(h, 1, sizeof h, f) == sizeof h && !ferror(f);
    }
out:
    if (f && fclose(f)) ok = false;
    if (t) IMFMediaType_Release(t);
    IMFSourceReader_Release(r);
    if (f && !ok) DeleteFileW(dst);
    return ok;
}

/* The decoded WAV for src, made if it isn't there yet (given up if gen moves on from at). */
static void ensure_decoded(const wchar_t *src, const volatile LONG *gen, LONG at)
{
    wchar_t dst[MAX_PATH], tmp[MAX_PATH + 32], codec[8];
    queued_path(src, dst);
    if (!is_mf(src)) return;
    EnterCriticalSection(&dec_one);
    if (GetFileAttributesW(dst) != INVALID_FILE_ATTRIBUTES) { LeaveCriticalSection(&dec_one); return; }
    swprintf(tmp, N(tmp), L"%ls.%lu.tmp", dst, GetCurrentThreadId());   /* never half a file under dst */
    if (mf_decode(src, tmp, codec, gen, at) && MoveFileExW(tmp, dst, MOVEFILE_REPLACE_EXISTING)) {
        EnterCriticalSection(&dec_mu);
        dec_codecs[dec_ncodecs % N(dec_codecs)].h = fnv(src);
        wcscpy(dec_codecs[dec_ncodecs++ % N(dec_codecs)].codec, codec);
        LeaveCriticalSection(&dec_mu);
    } else DeleteFileW(tmp);
    LeaveCriticalSection(&dec_one);
}

/* Keep row-1 to row+3 decoded (those that need it), in the order they are due, and nothing else. */
static void want_rows(int row)
{
    EnterCriticalSection(&dec_mu);
    while (dec_nwant) free(dec_want[--dec_nwant]);
    for (int k = 0; k < 5; k++) {
        int r = k < 4 ? row + k : row - 1;
        if (r >= 0 && r < ntracks && is_mf(tracks[r])) dec_want[dec_nwant++] = _wcsdup(tracks[r]);
    }
    InterlockedIncrement(&dec_gen);
    LeaveCriticalSection(&dec_mu);
    SetEvent(dec_wake);
}

static DWORD WINAPI decoder(void *arg)
{
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    for (;;) {
        WaitForSingleObject(dec_wake, INFINITE);
        wchar_t *want[N(dec_want)], d[MAX_PATH], pat[MAX_PATH], p[MAX_PATH], keep[N(dec_want)][MAX_PATH];
        int n;
        EnterCriticalSection(&dec_mu);
        LONG at = dec_gen;
        for (n = 0; n < dec_nwant; n++) want[n] = _wcsdup(dec_want[n]);
        LeaveCriticalSection(&dec_mu);
        for (int i = 0; i < n; i++) { if (want[i] && dec_gen == at) ensure_decoded(want[i], &dec_gen, at); free(want[i]); }
        EnterCriticalSection(&dec_mu);   /* delete what is wanted no longer, as of now */
        for (n = 0; n < dec_nwant; n++) queued_path(dec_want[n], keep[n]);
        swprintf(pat, N(pat), L"%ls\\*.wav", decoded_dir(d));
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(pat, &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                bool kept = false;
                swprintf(p, N(p), L"%ls\\%ls", d, fd.cFileName);
                for (int i = 0; i < n; i++) kept |= !_wcsicmp(p, keep[i]);
                if (!kept) DeleteFileW(p);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        LeaveCriticalSection(&dec_mu);
    }
    return 0;
}

typedef struct { char *cmd; wchar_t *first; } play_job;

/* `play files`, once the first track exists. eta-send waits for the next one's file (the decoder
 * thread makes it), so playing starts after one track's decode, not two. */
static DWORD WINAPI play_thread(void *arg)
{
    play_job *j = arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ensure_decoded(j->first, NULL, 0);
    free(j->first);
    run_thread(j->cmd);
    free(j);
    return 0;
}

/* Play from this row. eta-send takes up to 200 tracks: a window around it. */
static void play(int row)
{
    if (row < 0 || row >= ntracks) return;
    int lo = row > 50 ? row - 50 : 0, hi = lo + 200 < ntracks ? lo + 200 : ntracks;
    size_t cap = 32;
    for (int i = lo; i < hi; i++) cap += 3 * MAX_PATH + 2;
    char *c = malloc(cap);
    play_job *j = calloc(1, sizeof *j);
    if (!c || !j) { free(c); free(j); return; }
    size_t n = (size_t)snprintf(c, cap, "play files %d", row - lo);
    for (int i = lo; i < hi; i++) {
        wchar_t q[MAX_PATH];
        queued_path(tracks[i], q);
        c[n++] = '\t';
        int k = WideCharToMultiByte(CP_UTF8, 0, q, -1, c + n, (int)(cap - n), NULL, NULL);
        n += k > 0 ? (size_t)k - 1 : 0;
    }
    c[n] = 0;
    queue_lo = lo;
    queue_n = hi - lo;
    want_rows(row);
    j->cmd = c;
    j->first = _wcsdup(tracks[row]);
    HANDLE t = CreateThread(NULL, 0, play_thread, j, 0, NULL);
    if (t) CloseHandle(t);
    else { free(j->first); free(j); free(c); }
}

static void title_of(const wchar_t *path, wchar_t *out, size_t cap)
{
    swprintf(out, cap, L"%ls", PathFindFileNameW(path));
    PathRemoveExtensionW(out);
}

/* ---- tray ---- */

static bool tray_wanted(void) { return !RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ, NULL, NULL, NULL); }

static void tray(DWORD msg, const wchar_t *tip, const wchar_t *info)
{
    NOTIFYICONDATAW n = { .cbSize = sizeof n, .hWnd = win, .uID = 1, .uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE,
                          .uCallbackMessage = WM_APP_TRAY, .hIcon = icon_small };
    swprintf(n.szTip, N(n.szTip), L"%.127ls", tip ? tip : L"ETA Player");
    if (info) {
        n.uFlags |= NIF_INFO;
        n.dwInfoFlags = NIIF_INFO;
        swprintf(n.szInfoTitle, N(n.szInfoTitle), L"Waiting to pair");
        swprintf(n.szInfo, N(n.szInfo), L"%ls", info);
    }
    Shell_NotifyIconW(msg, &n);
}

static void set_tray(bool on)
{
    if (on) {
        wchar_t exe[MAX_PATH], v[MAX_PATH + 16];
        GetModuleFileNameW(NULL, exe, N(exe));
        swprintf(v, N(v), L"\"%ls\" --tray", exe);
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, REG_SZ, v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t)));
        tray(NIM_ADD, NULL, NULL);
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE);
        tray(NIM_DELETE, NULL, NULL);
    }
    CheckMenuItem(GetSubMenu(GetMenu(win), 0), IDM_TRAY, on ? MF_CHECKED : MF_UNCHECKED);
}

static void show(void)
{
    ShowWindow(win, IsIconic(win) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(win);
}

/* ---- status ---- */

static void set_text(int id, const wchar_t *t)
{
    wchar_t old[1024];
    GetWindowTextW(item(id), old, N(old));
    if (wcscmp(old, t)) SetWindowTextW(item(id), t);
}

static void mmss(double s, wchar_t *out)
{
    int t = isfinite(s) && s > 0 ? (int)s : 0;
    swprintf(out, 16, L"%d:%02d", t / 60, t % 60);
}

/* The rate sizes are counted at, as in eta-tui: what plays, or what the sender is set to while nothing does. 0 for a DSD
 * file (its bits aren't samples of that kind) and when it isn't known. */
static unsigned live_rate(const char *j)
{
    char pl[2048];
    jsub(j, "player", pl, sizeof pl);
    double r = jnum(j, "rate");
    return (pl[0] == '{' && jnum(pl, "dsd_rate") > 0) || !(r > 0 && r < 1e8) ? 0 : (unsigned)r;
}

static unsigned samples(unsigned us, unsigned rate) { return (unsigned)(((unsigned long long)us * rate + 500000) / 1000000); }

/* A send cycle or buffer, with its samples at the rate now. */
static void add_size(HWND combo, const wchar_t *name, unsigned us)
{
    wchar_t w[80];
    if (shown_rate) swprintf(w, N(w), L"%ls  (%u samples)", name, samples(us, shown_rate));
    else swprintf(w, N(w), L"%ls", name);
    SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)w);
}

/* Another rate: count again, but never under an open list. The callers of list_buffers and pick fill in the rest. */
static void show_rate(unsigned rate)
{
    HWND c = item(ID_CYCLE);
    if (rate == shown_rate || SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0) || SendMessageW(item(ID_BUFFER), CB_GETDROPPEDSTATE, 0, 0)) return;
    shown_rate = rate;
    SendMessageW(c, CB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < N(CYCLES); i++) add_size(c, CYCLE_NAMES[i], CYCLES[i]);
    shown_cycle = 0;
    buf_first = N(BUFFERS);
}

static void list_buffers(double min_us)
{
    HWND c = item(ID_BUFFER);
    size_t first = 0;
    while (first < N(BUFFERS) - 1 && BUFFERS[first] < min_us) first++;
    if (first == buf_first || SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0)) return;
    buf_first = first;
    shown_buffer = 0;
    SendMessageW(c, CB_RESETCONTENT, 0, 0);
    for (size_t i = first; i < N(BUFFERS); i++) add_size(c, BUFFER_NAMES[i], BUFFERS[i]);
}

static void pick(int id, const unsigned *v, size_t n, unsigned cur, unsigned *shown)
{
    HWND c = item(id);
    if (cur == *shown || SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0)) return;
    size_t sel = 0;
    for (size_t i = 0; i < n; i++)
        if (v[i] <= cur) sel = i;
    SendMessageW(c, CB_SETCURSEL, sel, 0);
    *shown = cur;
}

/* The receiver's buffer as a row of sends, with its samples below (eta-tui's buffer_view): green when the sends fit
 * evenly, the cut one in orange, red when it can't hold the two it needs. The scale shows only where there is room. */
static void draw_sizes(const DRAWITEMSTRUCT *di)
{
    HDC dc = di->hDC;
    RECT r = di->rcItem;
    unsigned us = shown_buffer, cyc = shown_cycle;
    FillRect(dc, &r, GetSysColorBrush(COLOR_WINDOW));
    if (!us || !cyc) return;
    static const COLORREF PLAY[] = { RGB(63, 153, 110), RGB(251, 179, 21), RGB(241, 138, 89), RGB(220, 60, 61) };
    int w = r.right - r.left, bar = S(20), row = S(16);
    bool full = r.bottom - r.top >= S(100), even = us % cyc == 0, small = us < 2 * cyc;
    unsigned k = fit_block(us, cyc), block = k * cyc, n = (us + block - 1) / block;
    wchar_t t[200], fits[64];
    HFONT was = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
    if (full) {
        if (k == 1) wcscpy(t, L"one send"); else swprintf(t, N(t), L"%u sends", k);
        if (shown_rate) swprintf(t + wcslen(t), N(t) - wcslen(t), L": %u samples at %g kHz", samples(block, shown_rate), shown_rate / 1000.0);
        else swprintf(t + wcslen(t), N(t) - wcslen(t), L": %g ms", block / 1000.0);
        TextOutW(dc, r.left, r.top, L"Each block is ", 14);
        SIZE z;
        GetTextExtentPoint32W(dc, L"Each block is ", 14, &z);
        TextOutW(dc, r.left + z.cx, r.top, t, (int)wcslen(t));
        r.top += row + S(2);
    }
    for (unsigned i = 0; i < n; i++) {
        int gap = S(2) > 2 ? 2 : 1;
        RECT b = { r.left + (int)((double)i * block / us * w), r.top, r.left + (int)((double)(i + 1) * block / us * w) - gap, r.top + bar };
        if (b.right > r.right) b.right = r.right;
        SetDCBrushColor(dc, PLAY[play_level]);
        FillRect(dc, &b, GetStockObject(DC_BRUSH));
    }
    r.top += bar + S(3);
    if (full && shown_rate) {
        TextOutW(dc, r.left, r.top, L"Samples", 7);
        SetTextAlign(dc, TA_RIGHT);
        for (unsigned q = 1; q <= 4; q++) {
            swprintf(t, N(t), L"%u", (unsigned)(((unsigned long long)us * shown_rate * q + 2000000) / 4000000));
            TextOutW(dc, r.left + w * (int)q / 4, r.top, t, (int)wcslen(t));
        }
        SetTextAlign(dc, TA_LEFT);
        r.top += row;
    }
    unsigned lo = fit_near(us, cyc, view_min, -1), hi = fit_near(us, cyc, view_min, 1);
    if (lo && hi) swprintf(fits, N(fits), L"%g or %g", lo / 1000.0, hi / 1000.0);
    else swprintf(fits, N(fits), L"%g", (lo ? lo : hi) / 1000.0);
    if (small) swprintf(t, N(t), L"\u26A0 Too small: it must hold two sends, %g ms or more. Or pick a shorter send cycle.", 2 * cyc / 1000.0);
    else if (even) swprintf(t, N(t), L"\u2713 Even: %u sends fit.", us / cyc);
    else swprintf(t, N(t), L"\u26A0 Uneven: %.1f sends, so the last one is cut. It still plays; %ls ms fits evenly.", (double)us / cyc, fits);
    if (view_min > 350) swprintf(t + wcslen(t), N(t) - wcslen(t), L" This receiver's smallest: %g ms.", view_min / 1000.0);
    SetTextColor(dc, small ? RGB(196, 43, 28) : even ? RGB(16, 124, 16) : RGB(196, 104, 0));
    r.top += full ? S(3) : 0;
    r.bottom = di->rcItem.bottom;
    DrawTextW(dc, t, -1, &r, DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(dc, was);
}

static void on_player(const char *j)
{
    char pl[2048];
    wchar_t t[600], f[700], w[600], pos[16], dur[16];
    jsub(j, "player", pl, sizeof pl);
    bool on = pl[0] == '{';
    int idx = on ? (int)jnum(pl, "index") : -1;   /* 0-based on Linux and Windows */
    int row = on && queue_lo >= 0 && idx >= 0 && idx < queue_n && queue_lo + idx < ntracks ? queue_lo + idx : -1;
    bool was_paused = paused;
    jstr(pl, "state", w, N(w));
    paused = !wcscmp(w, L"paused");
    if (row != cur_row || paused != was_paused) {
        HWND lv = item(ID_LIST);
        if (cur_row >= 0) ListView_RedrawItems(lv, cur_row, cur_row);
        if (row >= 0) ListView_RedrawItems(lv, row, row);
        cur_row = row;
        if (row >= 0) want_rows(row);   /* decoded tracks: the window moves with play */
    }
    player_on = on;
    if (row >= 0) title_of(tracks[row], t, N(t));
    else if (on) jstr(pl, "track", t, N(t));
    else wcscpy(t, L"Not playing");
    set_text(ID_TITLE, t);

    f[0] = 0;
    if (on && !wcscmp(w, L"loading")) wcscpy(f, L"Loading into RAM\u2026");
    else if (on) {
        double dsd = jnum(pl, "dsd_rate"), rate = jnum(pl, "rate");
        wchar_t fmt[16];
        jstr(pl, "format", fmt, N(fmt));
        int bits = !wcsncmp(fmt, L"S16", 3) ? 16 : !wcsncmp(fmt, L"S24", 3) ? 24 : !wcsncmp(fmt, L"S32", 3) ? 32 : 0;
        wchar_t codec[8] = L"";
        if (row >= 0 && is_mf(tracks[row])) codec_of(tracks[row], codec);
        if (codec[0] && wcscmp(codec, L"ALAC"))   /* lossy: what reaches the DAC is Windows' decode */
            swprintf(f, N(f), L"%ls%ls, decoded by Windows: not bit-perfect \u00b7 %g kHz", paused ? L"Paused \u00b7 " : L"",
                     codec, isfinite(rate) ? rate / 1000 : 0);
        else if (dsd > 0)
            swprintf(f, N(f), L"%lsBit-perfect \u00b7 DSD%g \u00b7 %ls \u00b7 in RAM", paused ? L"Paused \u00b7 " : L"",
                     dsd / 44100, jbool(pl, "dop") ? L"DoP" : L"native DSD");
        else
            swprintf(f, N(f), L"%lsBit-perfect \u00b7 %d-bit / %g kHz \u00b7 in RAM", paused ? L"Paused \u00b7 " : L"", bits,
                     isfinite(rate) ? rate / 1000 : 0);
    }
    jstr(pl, "error", w, N(w));
    if (w[0]) swprintf(f + wcslen(f), N(f) - wcslen(f), L"%ls%ls", f[0] ? L"   \u2014 " : L"", w);
    set_text(ID_FORMAT, f);

    double p = on ? jnum(pl, "position_s") : 0, d = on ? jnum(pl, "duration_s") : 0;
    mmss(p, pos);
    mmss(d, dur);
    set_text(ID_DUR, dur);
    HWND sk = item(ID_SEEK);
    EnableWindow(sk, on);
    if (!seeking) {
        set_text(ID_POS, pos);
        SendMessageW(sk, TBM_SETRANGEMAX, FALSE, isfinite(d) && d > 0 ? (LPARAM)(d * 10) : 1);
        SendMessageW(sk, TBM_SETPOS, TRUE, isfinite(p) ? (LPARAM)(p * 10) : 0);
    }
    set_text(ID_PLAY, on && !paused ? L"\uE769" : L"\uE768");   /* Segoe MDL2 Assets: Pause, Play */
}

static void layout(void);

/* ---- the Receivers list (as the Mac's): a tick per receiver, its outputs under it ----
 * A receiver ticked plays (revision 1.9, `group a,b`, beta: the first ticked leads the clock); under the
 * paired one its outputs, the ones playing first, the rest folded under "Other outputs (n)" (revision 1.10,
 * `rx output a b`: they play in sync, the first leads). One receiver and one output stay ticked. */
enum { ROW_RX, ROW_OUT, ROW_FOLD };
typedef struct { int kind, check, indent; char key[80]; wchar_t text[96], detail[200]; } rxrow;   /* check: 0 none, 1 off, 2 on */
static rxrow rows[40];
static int nrows, nheard;
static bool other_open, filling;
static char status_j[16384], peers_j[8192], paired_id[80];
static char chosen_key[8][80], chosen_sel[8][80], use_ids[8][80];   /* the receivers playing, by id and as `group` names them; the outputs playing */
static int nchosen, nuse;

/* A string value as it is in the JSON (ids: hex, MACs, udp:[fe80::...]); "" if absent or null. */
static char *jraw(const char *j, const char *key, char *out, size_t cap)
{
    char v[128];
    jsub(j, key, v, sizeof v);
    size_t n = v[0] == '"' && strlen(v) >= 2 ? strlen(v) - 2 : 0;
    snprintf(out, cap, "%.*s", (int)n, v + 1);
    return out;
}

/* The object in array text arr whose key is val, copied to out; false if none. */
static bool jfind_obj(const char *arr, const char *key, const char *val, char *out, size_t cap)
{
    char k[80];
    for (const char *p = arr, *e = arr + strlen(arr); jnext(&p, e, out, cap);)
        if (!strcmp(jraw(out, key, k, sizeof k), val)) return true;
    return false;
}

static void add_row(int kind, int check, int indent, const char *key, const wchar_t *text, const wchar_t *detail)
{
    if (nrows == N(rows)) return;
    rxrow *r = &rows[nrows++];
    memset(r, 0, sizeof *r);
    r->kind = kind;
    r->check = check;
    r->indent = indent;   /* in steps of the list's blank image width: the tick moves too, so outputs sit under their receiver */
    snprintf(r->key, sizeof r->key, "%s", key);
    swprintf(r->text, N(r->text), L"%ls", text);
    swprintf(r->detail, N(r->detail), L"%ls", detail);
}

/* The paired receiver's outputs (status rx_outputs): those playing, leader first, then the fold. */
static void add_outputs(const char *j)
{
    static char outs[4096];
    char obj[512], id[80];
    wchar_t name[64], t[96];
    jsub(j, "rx_outputs", outs, sizeof outs);
    const char *e = outs + strlen(outs);
    nuse = 0;
    for (int pass = 0; pass < 2; pass++)   /* the leader, then the others in use */
        for (const char *p = outs; nuse < 8 && jnext(&p, e, obj, sizeof obj);)
            if (jbool(obj, "current") && jbool(obj, "leader") == !pass) jraw(obj, "id", use_ids[nuse++], sizeof use_ids[0]);
    int unused = 0;
    for (int pass = 0; pass < 2; pass++)   /* the ones in use, then the rest */
        for (const char *p = outs; jnext(&p, e, obj, sizeof obj);) {
            jraw(obj, "id", id, sizeof id);
            bool on = false;
            for (int i = 0; i < nuse; i++) on |= !strcmp(use_ids[i], id);
            if (pass == 0 || on) continue;
            unused++;
        }
    for (int i = 0; i < nuse; i++) {
        jfind_obj(outs, "id", use_ids[i], obj, sizeof obj);
        jstr(obj, "name", name, N(name));
        swprintf(t, N(t), L"%ls%ls", name[0] ? name : L"?", nuse > 1 && i == 0 ? L" (leads)" : L"");
        add_row(ROW_OUT, 2, 1, use_ids[i], t, L"");
    }
    if (!unused) return;
    swprintf(t, N(t), L"%ls Other outputs (%d)", other_open ? L"\u25be" : L"\u25b8", unused);
    add_row(ROW_FOLD, 0, 1, "", t, L"");
    for (const char *p = outs; other_open && jnext(&p, e, obj, sizeof obj);) {
        jraw(obj, "id", id, sizeof id);
        bool on = false;
        for (int i = 0; i < nuse; i++) on |= !strcmp(use_ids[i], id);
        if (on) continue;
        jstr(obj, "name", name, N(name));
        add_row(ROW_OUT, 1, 2, id, name[0] ? name : L"?", L"");
    }
}

/* Rebuilds the rows from the last status and peers, and updates the list where they differ. */
static void rx_refresh(void)
{
    static char members[8192], pgroup[4096], seen[4096];
    char obj[1024], id[80], st[32], pname[80];
    wchar_t name[64], shown[100], detail[200], w[100];
    const char *j = status_j;
    rxrow old[N(rows)];
    int nold = nrows;
    memcpy(old, rows, sizeof rows);
    nrows = nheard = nchosen = 0;
    jsub(j, "group", members, sizeof members);
    jsub(peers_j, "group", pgroup, sizeof pgroup);
    jsub(peers_j, "seen", seen, sizeof seen);
    jsub(peers_j, "paired", obj, sizeof obj);
    jraw(obj, "id", paired_id, sizeof paired_id);
    jraw(obj, "name", pname, sizeof pname);
    jstr(j, "receiver", shown, N(shown));

    /* the receivers playing: the group's members, else the paired one (by DEVICE_ID, or name for one known by address) */
    for (const char *p = members, *e = p + strlen(p); nchosen < 8 && jnext(&p, e, obj, sizeof obj); nchosen++) {
        jraw(obj, "select", chosen_sel[nchosen], sizeof chosen_sel[0]);
        if (!jraw(obj, "id", chosen_key[nchosen], sizeof chosen_key[0])[0]) strcpy(chosen_key[nchosen], chosen_sel[nchosen]);
    }
    char pk[80];   /* eta-send names the paired one by address in `paired`, by DEVICE_ID in `group`: the same receiver */
    for (const char *p = pgroup, *e = p + strlen(p); pname[0] && jnext(&p, e, obj, sizeof obj);)
        if (!strcmp(jraw(obj, "name", pk, sizeof pk), pname)) { jraw(obj, "id", paired_id, sizeof paired_id); break; }
    if (!nchosen && paired_id[0]) {
        strcpy(chosen_key[0], paired_id);
        snprintf(chosen_sel[0], sizeof chosen_sel[0], "%s", strchr(paired_id, ':') ? pname : paired_id);
        nchosen = 1;
    }

    /* every receiver: members, then the paired ones and those heard, each once */
    const char *lists[] = { members, pgroup, seen };
    char done[24][80];
    int ndone = 0;
    for (int l = 0; l < 3; l++)
        for (const char *p = lists[l], *e = p + strlen(p); ndone < 24 && jnext(&p, e, obj, sizeof obj);) {
            if (!jraw(obj, "id", id, sizeof id)[0] && (l || !jraw(obj, "select", id, sizeof id)[0])) continue;
            bool dup = false;
            for (int i = 0; i < ndone; i++) dup |= !strcmp(done[i], id);
            if (dup) continue;
            strcpy(done[ndone++], id);
            jstr(obj, "name", name, N(name));
            char m[1024] = "", sd[1024] = "";
            bool member = false, ingroup = jfind_obj(pgroup, "id", id, sd, sizeof sd), heard = jfind_obj(seen, "id", id, sd, sizeof sd);
            for (const char *q = members, *qe = q + strlen(q); !member && jnext(&q, qe, m, sizeof m);) {
                char k[80];
                if (!jraw(m, "id", k, sizeof k)[0]) jraw(m, "select", k, sizeof k);
                member = !strcmp(k, id);
            }
            if (!member) m[0] = 0;
            if (heard) jraw(sd, "status", st, sizeof st);
            else strcpy(st, member || ingroup ? "paired" : "");
            /* under the name, as the Mac's: the DAC, the status unless paired, and while several play the role, sync and slips */
            detail[0] = 0;
            wchar_t part[200];
#define PART(...) do { swprintf(part, N(part), __VA_ARGS__); if (part[0]) swprintf(detail + wcslen(detail), N(detail) - wcslen(detail), L"%ls%ls", detail[0] ? L" \u00b7 " : L"", part); } while (0)
            jstr(heard ? sd : m, heard ? "detail" : "dac", w, N(w));
            if (!w[0] && member) jstr(m, "dac", w, N(w));
            PART(L"%ls", w);
            MultiByteToWideChar(CP_UTF8, 0, !strcmp(st, "paired") ? "" : !strcmp(st, "refused") ? "paired to another sender" : st, -1, w, N(w));
            PART(L"%ls", w);
            if (nchosen > 1 && member) {
                double se = jnum(m, "sync_error_us"), sl = jnum(m, "slips");
                PART(L"%ls", jstr(m, "role", w, N(w)));
                if (isfinite(se)) PART(L"sync %+.0f \u00b5s", se);
                if (isfinite(sl)) PART(L"%g slips", sl);
            }
            if (member) PART(L"%ls", jstr(m, "last_error", w, N(w)));
            else if (!members[0] && nchosen == 1 && !strcmp(chosen_key[0], id) && !strcmp(jraw(j, "state", sd, sizeof sd), "FAULT")) PART(L"not answering");
#undef PART
            bool on = false;
            for (int i = 0; i < nchosen; i++) on |= !strcmp(chosen_key[i], id);
            bool can = strcmp(st, "discovered") && strcmp(st, "refused");   /* those need `pair`, which eta-send refuses */
            if (!name[0]) MultiByteToWideChar(CP_UTF8, 0, id, -1, name, N(name));
            add_row(ROW_RX, can ? (on ? 2 : 1) : 0, 0, id, name, detail);
            nheard++;
            if ((paired_id[0] && !strcmp(id, paired_id)) || (shown[0] && !wcscmp(name, shown))) add_outputs(j);
        }

    set_text(ID_PAIRNOTE, !nheard ? L"No receivers heard in the last minute. To pair this PC, choose Allow in ETA Player on a "
                                    L"computer that's paired, or use eta-tui on the receiver (key p)."
                          : nheard < 2 ? L"Others show here once heard. Tick several to play to them together (beta)."
                          : L"Tick several to play to them together (beta); the first ticked leads the clock.");
    HWND lv = item(ID_RXLIST);
    filling = true;
    while (ListView_GetItemCount(lv) > nrows) ListView_DeleteItem(lv, ListView_GetItemCount(lv) - 1);
    for (int i = 0; i < nrows; i++) {
        rxrow *r = &rows[i];
        if (i >= ListView_GetItemCount(lv)) ListView_InsertItem(lv, (&(LVITEMW){ .mask = LVIF_TEXT, .iItem = i, .pszText = (wchar_t *)L"" }));
        else if (i < nold && !memcmp(&old[i], r, sizeof *r)) continue;
        ListView_SetItem(lv, (&(LVITEMW){ .mask = LVIF_TEXT | LVIF_INDENT, .iItem = i, .pszText = r->text, .iIndent = r->indent }));
        ListView_SetItemText(lv, i, 1, r->detail);
        ListView_SetItemState(lv, i, INDEXTOSTATEIMAGEMASK(r->check), LVIS_STATEIMAGEMASK);
    }
    filling = false;
}

/* A tick changed by the user: play to that receiver or output too, or leave it out (one stays). */
static void rx_toggle(int i, bool on)
{
    rxrow *r = &rows[i];
    char l[1024] = "";
    int n = 0;
    if (r->kind == ROW_RX) {
        for (int k = 0; k < nchosen; k++)
            if (on || strcmp(chosen_key[k], r->key)) n += snprintf(l + strlen(l), sizeof l - strlen(l), "%s%s", n ? "," : "", chosen_sel[k]) > 0;
        if (on) {   /* `group` names a receiver by DEVICE_ID, or by name if it is known only by address */
            char name[100] = "";
            WideCharToMultiByte(CP_UTF8, 0, r->text, -1, name, sizeof name, NULL, NULL);
            n += snprintf(l + strlen(l), sizeof l - strlen(l), "%s%s", n ? "," : "", strchr(r->key, ':') ? name : r->key) > 0;
        }
        if (n) run("group %s", l);
    } else if (r->kind == ROW_OUT) {
        for (int k = 0; k < nuse; k++)
            if (on || strcmp(use_ids[k], r->key)) n += snprintf(l + strlen(l), sizeof l - strlen(l), "%s%s", n ? " " : "", use_ids[k]) > 0;
        if (on) n += snprintf(l + strlen(l), sizeof l - strlen(l), "%s%s", n ? " " : "", r->key) > 0;
        if (n && n <= 4) run("rx output %s", l);
    }
    r->check = -1;   /* the tick follows eta-send: the next status sets it, or puts it back if refused */
}

static unsigned shown_smode = 99;

static void on_status(const char *j)
{
    wchar_t v[600], st[32], rx[100], dac[100], ifc[100], err[200], info[700], name[64];
    char sub[1024];
    bool up = j && jbool(j, "ok"), paired = up && jbool(j, "paired");
    COLORREF green = RGB(16, 124, 16), orange = RGB(196, 104, 0), red = RGB(196, 43, 28), color = GetSysColor(COLOR_GRAYTEXT);
    jsub(j, "rx", sub, sizeof sub);
    double problems = (isfinite(jnum(sub, "gaps")) ? jnum(sub, "gaps") : 0) + (isfinite(jnum(sub, "underruns")) ? jnum(sub, "underruns") : 0);
    jstr(j, "state", st, N(st));
    jstr(j, "receiver", rx, N(rx));
    jstr(j, "dac", dac, N(dac));
    jstr(j, "interface", ifc, N(ifc));
    jstr(j, "last_error", err, N(err));
    wchar_t sm[16] = L"";
    unsigned smode = 1;   /* normal */
    if (up) jstr(j, "sender_mode", sm, N(sm));
    for (unsigned i = 0; i < N(SMODES); i++) if (sm[0] && sm[0] == SMODE_NAMES[i][0] && sm[1] == SMODE_NAMES[i][1]) smode = i;
    bool standby = smode == 2;
    pick(ID_SENDER, SMODES, N(SMODES), smode, &shown_smode);
    EnableWindow(item(ID_SENDER), up);
    if (!up) { wcscpy(v, L"eta-send isn't running. It starts at logon: Task Scheduler, \"ETA sender\"."); color = red; }
    else if (standby) wcscpy(v, L"Standby: nothing is sent");
    else if (!wcscmp(st, L"STREAMING") && jbool(sub, "output_running")) {
        if (problems == 0) { wcscpy(v, L"Playing, no dropouts"); color = green; }
        else { swprintf(v, N(v), L"Playing, %g glitch(es) this stream", problems); color = orange; }
    } else if (!wcscmp(st, L"STREAMING")) { wcscpy(v, L"Starting: the receiver is filling its buffer"); color = orange; }
    else if (!wcscmp(st, L"READY")) { wcscpy(v, L"Connected, nothing playing"); color = green; }
    else if (!wcscmp(st, L"PROBING") || !wcscmp(st, L"OPENING")) { wcscpy(v, L"Opening a stream"); color = orange; }
    else if (!wcscmp(st, L"CLOSING")) { wcscpy(v, L"Stopping"); color = orange; }
    else if (!wcscmp(st, L"DISCOVERING")) { wcscpy(v, L"Looking for the receiver"); color = orange; }
    else if (!wcscmp(st, L"FAULT")) { wcscpy(v, L"Lost the receiver; retrying"); color = red; }
    else wcscpy(v, st);
    if (err[0]) {
        swprintf(v + wcslen(v), N(v) - wcslen(v), L"\n%ls", err);
        if (color == green) color = orange;
    }
    wchar_t old[100];
    jstr(j, "switched_from", old, N(old));   /* SPEC 11.5: shown for 10 minutes */
    if (up && old[0]) swprintf(v + wcslen(v), N(v) - wcslen(v), L"\nSwitched to %ls: %ls is gone", rx, old);
    jstr(j, "notice", old, N(old));          /* SPEC 11.7: the same */
    if (up && old[0]) swprintf(v + wcslen(v), N(v) - wcslen(v), L"\n%ls", old);
    if (color != verdict_color) { verdict_color = color; InvalidateRect(item(ID_VERDICT), NULL, TRUE); }
    set_text(ID_VERDICT, v);
    static wchar_t tip[600];
    if (wcscmp(tip, v) && tray_wanted()) { wcscpy(tip, v); tray(NIM_MODIFY, v, NULL); }

    double lvl = jnum(j, "level_ms"), tgt = jnum(j, "buffer_ms"), ppm = jnum(j, "ppm");
    if (!isfinite(tgt) || tgt <= 0) tgt = 50;
    wchar_t buf[48] = L"\u2014", clk[48] = L"\u2014";
    if (up && isfinite(lvl)) swprintf(buf, N(buf), L"%.1f / %g ms", lvl, tgt);
    if (up && isfinite(ppm)) swprintf(clk, N(clk), L"%+.1f ppm vs the DAC", ppm);
    swprintf(info, N(info), L"Receiver:\t%ls\r\nDAC:\t%ls\r\nNetwork:\t%ls\r\nBuffer:\t%ls\r\nClock:\t%ls\r\nGlitches:\tgaps %g \u00b7 underruns %g \u00b7 late %g",
             paired ? (rx[0] ? rx : L"connected") : L"not paired", dac[0] ? dac : L"\u2014", ifc[0] ? ifc : L"\u2014", buf, clk,
             isfinite(jnum(sub, "gaps")) ? jnum(sub, "gaps") : 0, isfinite(jnum(sub, "underruns")) ? jnum(sub, "underruns") : 0,
             isfinite(jnum(sub, "late")) ? jnum(sub, "late") : 0);   /* packets too late to play; not eta-send's late wake-ups, which it makes up for */
    set_text(ID_INFO, info);
    SendMessageW(item(ID_LEVEL), PBM_SETRANGE32, 0, (LPARAM)(tgt * 20));
    SendMessageW(item(ID_LEVEL), PBM_SETPOS, up && isfinite(lvl) ? (WPARAM)(lvl * 10) : 0, 0);

    /* Revision 1.8: other computers asking the receiver to pair; Allow lets one in */
    char ids[200] = "", obj[256];
    const char *p = up ? jfind(j, "rx_waiting") : NULL, *end = p && *p == '[' ? jend(p) : p;
    int nw = 0;
    wchar_t names[4][64], first[64] = L"";
    while (p && nw < 4 && jnext(&p, end, obj, sizeof obj)) {
        char id[40];
        jsub(obj, "id", id, sizeof id);
        snprintf(waiting_ids[nw], sizeof waiting_ids[nw], "%.*s", id[0] == '"' ? (int)strlen(id) - 2 : 0, id + 1);
        jstr(obj, "name", names[nw], N(names[nw]));
        if (!names[nw][0]) MultiByteToWideChar(CP_UTF8, 0, waiting_ids[nw], -1, names[nw], N(names[nw]));
        strncat(ids, waiting_ids[nw], sizeof ids - strlen(ids) - 1);
        if (!strstr(told_waiting, waiting_ids[nw]) && !first[0]) wcscpy(first, names[nw]);
        nw++;
    }
    ULONGLONG now = GetTickCount64();
    if (paired && nw > 0) waiting_until = now + WAITING_HOLD_MS;
    bool hold = paired && !nw && now < waiting_until;   /* keep the last requests, and Allow, where they were */
    if (!paired) waiting_until = 0;
    if (!hold && strcmp(ids, shown_waiting)) {
        HWND lb = item(ID_WAIT);
        int sel = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0);
        SendMessageW(lb, LB_RESETCONTENT, 0, 0);
        for (int i = 0; i < nw; i++) SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)names[i]);
        SendMessageW(lb, LB_SETCURSEL, sel >= 0 && sel < nw ? sel : 0, 0);
        snprintf(shown_waiting, sizeof shown_waiting, "%s", ids);
        if (first[0] && tray_wanted() && !IsWindowVisible(win)) {
            swprintf(info, N(info), L"%ls asks to pair with %ls. Open ETA Player to allow it.", first, rx[0] ? rx : L"the receiver");
            tray(NIM_MODIFY, v, info);
        }
        snprintf(told_waiting, sizeof told_waiting, "%s", ids);
    }
    swprintf(name, N(name), L"Waiting to pair with %ls", paired && rx[0] ? rx : L"the receiver");
    set_text(ID_G_WAIT, name);
    bool want = paired && (nw > 0 || hold);
    EnableWindow(item(ID_ALLOW), want && SendMessageW(item(ID_WAIT), LB_GETCOUNT, 0, 0) > 0);
    if (show_waiting != want) {
        show_waiting = want;
        for (int id = ID_G_WAIT; id <= ID_ALLOW; id++) ShowWindow(item(id), show_waiting ? SW_SHOWNA : SW_HIDE);
        layout();
    }

    /* The network path: on Windows the adapter is chosen at install (install.ps1 -Interface), so it only shows */
    wchar_t net[100];
    swprintf(net, N(net), L"%ls", ifc[0] ? ifc : L"\u2014");
    if (wcscmp(net, shown_net)) {
        HWND nc = item(ID_NET);
        SendMessageW(nc, CB_RESETCONTENT, 0, 0);
        SendMessageW(nc, CB_ADDSTRING, 0, (LPARAM)net);
        SendMessageW(nc, CB_SETCURSEL, 0, 0);
        wcscpy(shown_net, net);
    }

    if (up) {
        double c = jnum(j, "cycle_setting_us");
        show_rate(live_rate(j));
        pick(ID_CYCLE, CYCLES, N(CYCLES), isfinite(c) && c > 0 ? (unsigned)c : 500, &shown_cycle);
        double min = jnum(j, "buffer_min_ms");
        min = isfinite(min) && min > 0 ? min * 1000 : 10000;
        view_min = (unsigned)min;
        if (isfinite(c) && 2 * c > min) min = 2 * c;
        if (min > tgt * 1000) min = tgt * 1000;
        list_buffers(min);
        pick(ID_BUFFER, BUFFERS + buf_first, N(BUFFERS) - buf_first, (unsigned)(tgt * 1000 + 0.5), &shown_buffer);
        unsigned buf = (unsigned)(tgt * 1000 + 0.5), cyc = isfinite(c) && c > 0 ? (unsigned)c : 500, def = 0;
        if (want_default >= 0 && GetTickCount64() > want_until) want_default = -1;   /* the receiver never took the buffer */
        if (want_default >= 0 && buf == DEFAULTS[want_default][0]) {
            if (cyc != DEFAULTS[want_default][1]) run("cycle %u", DEFAULTS[want_default][1]);
            want_default = -1;
        }
        while (def < N(DEFAULTS) && (buf != DEFAULTS[def][0] || cyc != DEFAULTS[def][1])) def++;
        pick(ID_DEFAULTS, DEFAULT_ROWS, N(DEFAULT_ROWS), def, &shown_default);
        play_level = play_update(&track, shown_buffer, shown_cycle, !wcscmp(st, L"STREAMING") && jbool(sub, "output_running"), problems, GetTickCount64() / 1000.0);
        static unsigned drawn[5];
        if (drawn[0] != shown_buffer || drawn[1] != shown_cycle || drawn[2] != view_min || drawn[3] != (unsigned)play_level || drawn[4] != shown_rate) {
            drawn[4] = shown_rate;
            drawn[3] = (unsigned)play_level;
            drawn[0] = shown_buffer;
            drawn[1] = shown_cycle;
            drawn[2] = view_min;
            InvalidateRect(item(ID_SIZES), NULL, FALSE);
        }
    }
    wchar_t dm[16];
    unsigned mode = 99;
    for (unsigned i = 0; up && jstr(j, "dsd", dm, N(dm)) && i < N(DSD_MODES); i++)
        if (dm[0] == DSD_MODES[i][0]) mode = i;   /* a, n, d */
    if (mode < N(DSDS)) pick(ID_DSD, DSDS, N(DSDS), mode, &shown_dsd);
    EnableWindow(item(ID_DSD), mode < N(DSDS));   /* an eta-send from before 0.3.5 has no DSD setting */
    EnableWindow(item(ID_CYCLE), up);
    EnableWindow(item(ID_BUFFER), paired);
    EnableWindow(item(ID_DEFAULTS), paired);
    EnableWindow(item(ID_UNPAIR), paired);
    auto_switch = !up || !jfind(j, "auto_switch") || jbool(j, "auto_switch");
    HMENU f = GetSubMenu(GetMenu(win), 0);
    CheckMenuItem(f, IDM_AUTOSWITCH, auto_switch ? MF_CHECKED : MF_UNCHECKED);
    EnableMenuItem(f, IDM_AUTOSWITCH, up && jfind(j, "auto_switch") ? MF_ENABLED : MF_GRAYED);
    on_player(up ? j : NULL);
    snprintf(status_j, sizeof status_j, "%s", up ? j : "");
    rx_refresh();
}

/* ---- window ---- */

/* A blank image list: report view indents a row, tick and all, by its image width, so outputs nest under their receiver. */
static void rx_indent(void)
{
    HIMAGELIST il = ImageList_Create(S(18), 1, ILC_COLOR32, 0, 0);
    HIMAGELIST old = ListView_SetImageList(item(ID_RXLIST), il, LVSIL_SMALL);
    if (old) ImageList_Destroy(old);
}

static void make_fonts(void)
{
    if (font) { DeleteObject(font); DeleteObject(bold); DeleteObject(glyphs); }
    font = CreateFontW(-MulDiv(9, (int)dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    bold = CreateFontW(-MulDiv(12, (int)dpi, 72), 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    glyphs = CreateFontW(-MulDiv(12, (int)dpi, 72), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe MDL2 Assets");
    for (HWND c = GetWindow(win, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
        int id = GetDlgCtrlID(c);
        SendMessageW(c, WM_SETFONT, (WPARAM)(id >= ID_PREV && id <= ID_NEXT ? glyphs : id == ID_TITLE ? bold : font), TRUE);
    }
}

static void layout(void)
{
    RECT r;
    GetClientRect(win, &r);
    int W = r.right, H = r.bottom, pad = S(12), top = S(84), R = S(390), rx = W - R, x0 = pad + 4 * S(46) + S(10);
    HDWP d = BeginDeferWindowPos(42);
#define PUT(id, x, y, w, h) d = DeferWindowPos(d, item(id), NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE)
    for (int i = 0; i < 4; i++) PUT(ID_PREV + i, pad + i * S(46), S(22), S(40), S(36));
    PUT(ID_TITLE, x0, S(10), W - x0 - pad, S(24));
    PUT(ID_FORMAT, x0, S(36), W - x0 - pad, S(18));
    PUT(ID_POS, x0, S(58), S(44), S(20));
    PUT(ID_SEEK, x0 + S(46), S(55), W - x0 - pad - S(96), S(26));
    PUT(ID_DUR, W - pad - S(44), S(58), S(44), S(20));
    PUT(ID_LIST, pad, top, rx - 2 * pad, H - top - pad);
    int x = rx, w = R - pad, y = top, in = S(12), iw = w - 2 * in;
    if (show_waiting) {
        PUT(ID_G_WAIT, x, y, w, S(124));
        PUT(ID_WAIT, x + in, y + S(24), iw, S(58));
        PUT(ID_ALLOW, x + w - in - S(90), y + S(86), S(90), S(28));
        y += S(132);
    }
    PUT(ID_G_RX, x, y, w, S(230));
    PUT(ID_VERDICT, x + in, y + S(22), iw, S(36));
    PUT(ID_INFO, x + in, y + S(60), iw, S(104));
    PUT(ID_LEVEL, x + in, y + S(170), iw, S(10));
    PUT(ID_SENDER, x + in, y + S(190), iw, S(120));
    y += S(238);
    int pic = H >= S(850) ? S(108) : S(56);   /* the buffer picture: without its scale in a low window */
    PUT(ID_G_SET, x, y, w, S(188) + pic);
    PUT(ID_L_DEFAULTS, x + in, y + S(28), S(100), S(20));
    PUT(ID_DEFAULTS, x + in + S(104), y + S(24), iw - S(104), S(240));
    y += S(32);
    PUT(ID_L_CYCLE, x + in, y + S(28), S(100), S(20));
    PUT(ID_CYCLE, x + in + S(104), y + S(24), iw - S(104), S(240));
    PUT(ID_L_BUF, x + in, y + S(60), S(100), S(20));
    PUT(ID_BUFFER, x + in + S(104), y + S(56), iw - S(104), S(240));
    PUT(ID_SIZES, x + in, y + S(86), iw, pic - S(4));
    y += pic;
    PUT(ID_L_DSD, x + in, y + S(92), S(100), S(20));
    PUT(ID_DSD, x + in + S(104), y + S(88), iw - S(104), S(240));
    PUT(ID_L_NET, x + in, y + S(124), S(100), S(20));
    PUT(ID_NET, x + in + S(104), y + S(120), iw - S(104), S(240));
    y += S(164);
    int b = H - pad;   /* the Receivers box fills the rest */
    PUT(ID_G_PAIR, x, y, w, b - y);
    PUT(ID_RXLIST, x + in, y + S(24), iw, b - y - S(24) - S(66));
    PUT(ID_PAIRNOTE, x + in, b - S(58), iw - S(100), S(52));
    PUT(ID_UNPAIR, x + w - in - S(90), b - S(42), S(90), S(28));
#undef PUT
    EndDeferWindowPos(d);
    /* Moving controls leaves their old pixels inside the group boxes: the window clips its children (no flicker), and
     * a group box paints only its frame. Repaint all of it, group boxes erasing their insides (group_proc). */
    RedrawWindow(win, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    HWND lv = item(ID_LIST);
    int lw = rx - 2 * pad - GetSystemMetrics(SM_CXVSCROLL) - S(4);
    ListView_SetColumnWidth(lv, 0, S(26));
    ListView_SetColumnWidth(lv, 1, (lw - S(26) - S(64)) * 6 / 10);
    ListView_SetColumnWidth(lv, 2, (lw - S(26) - S(64)) * 4 / 10);
    ListView_SetColumnWidth(lv, 3, S(64));
    HWND rl = item(ID_RXLIST);
    ListView_SetColumnWidth(rl, 0, iw * 55 / 100);
    ListView_SetColumnWidth(rl, 1, iw - iw * 55 / 100 - GetSystemMetrics(SM_CXVSCROLL) - S(4));
    int tabs[] = { 64 };   /* dialog units: the info lines' values line up */
    SendMessageW(item(ID_INFO), EM_SETTABSTOPS, 1, (LPARAM)tabs);
    InvalidateRect(item(ID_SIZES), NULL, FALSE);   /* tall and low pictures differ: never keep half of the old one */
}

/* A group box that erases its inside, so nothing a moved control left there stays. It sits under every other control
 * and they all clip their siblings, so it never paints over what is inside it. */
static LRESULT CALLBACK group_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    (void)id; (void)data;
    if (msg == WM_ERASEBKGND) {
        RECT r;
        GetClientRect(h, &r);
        FillRect((HDC)wp, &r, GetSysColorBrush(COLOR_WINDOW));
        return 1;
    }
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;   /* clicks go to what is inside */
    return DefSubclassProc(h, msg, wp, lp);
}

static HWND add(const wchar_t *cls, const wchar_t *text, DWORD style, int id)
{
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style, 0, 0, 0, 0, win, (HMENU)(INT_PTR)id, NULL, NULL);
    if (c && (style & BS_TYPEMASK) == BS_GROUPBOX && !wcscmp(cls, L"BUTTON")) SetWindowSubclass(c, group_proc, 0, 0);
    return c;
}

static void create(void)
{
    add(L"BUTTON", L"\uE892", BS_PUSHBUTTON, ID_PREV);   /* Segoe MDL2 Assets: Previous, Play, Stop, Next */
    add(L"BUTTON", L"\uE768", BS_PUSHBUTTON, ID_PLAY);
    add(L"BUTTON", L"\uE71A", BS_PUSHBUTTON, ID_STOP);
    add(L"BUTTON", L"\uE893", BS_PUSHBUTTON, ID_NEXT);
    add(L"STATIC", L"Not playing", SS_LEFTNOWORDWRAP | SS_NOPREFIX | SS_ENDELLIPSIS, ID_TITLE);
    add(L"STATIC", L"", SS_LEFTNOWORDWRAP | SS_NOPREFIX | SS_ENDELLIPSIS, ID_FORMAT);
    add(L"STATIC", L"0:00", SS_RIGHT, ID_POS);
    add(TRACKBAR_CLASSW, L"", TBS_NOTICKS | TBS_BOTH | WS_TABSTOP, ID_SEEK);
    add(L"STATIC", L"0:00", SS_LEFT, ID_DUR);
    HWND lv = CreateWindowExW(0, WC_LISTVIEWW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_TABSTOP | WS_BORDER | LVS_REPORT | LVS_OWNERDATA | LVS_SHOWSELALWAYS,
                              0, 0, 0, 0, win, (HMENU)ID_LIST, NULL, NULL);
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    const wchar_t *cols[] = { L"", L"Title", L"Folder", L"Type" };
    for (int i = 0; i < 4; i++) {
        LVCOLUMNW c = { .mask = LVCF_TEXT | LVCF_WIDTH, .pszText = (wchar_t *)cols[i], .cx = 50 };
        ListView_InsertColumn(lv, i, &c);
    }
    add(L"BUTTON", L"Receiver", BS_GROUPBOX, ID_G_RX);
    add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, ID_VERDICT);
    add(L"EDIT", L"", ES_MULTILINE | ES_READONLY, ID_INFO);   /* an edit control for its tab stops */
    add(PROGRESS_CLASSW, L"", 0, ID_LEVEL);
    HWND sc = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, ID_SENDER);
    for (size_t i = 0; i < N(SMODE_LABELS); i++) SendMessageW(sc, CB_ADDSTRING, 0, (LPARAM)SMODE_LABELS[i]);
    add(L"BUTTON", L"Waiting to pair", BS_GROUPBOX, ID_G_WAIT);
    add(L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_TABSTOP, ID_WAIT);
    add(L"BUTTON", L"Allow", BS_PUSHBUTTON | WS_TABSTOP, ID_ALLOW);
    for (int id = ID_G_WAIT; id <= ID_ALLOW; id++) ShowWindow(item(id), SW_HIDE);   /* until someone waits */
    add(L"BUTTON", L"Settings", BS_GROUPBOX, ID_G_SET);
    add(L"STATIC", L"Defaults", SS_LEFT, ID_L_DEFAULTS);
    HWND c = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_DEFAULTS);
    for (size_t i = 0; i < N(DEFAULT_NAMES); i++) SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)DEFAULT_NAMES[i]);
    add(L"STATIC", L"Send cycle", SS_LEFT, ID_L_CYCLE);
    c = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_CYCLE);
    for (size_t i = 0; i < N(CYCLES); i++) add_size(c, CYCLE_NAMES[i], CYCLES[i]);
    add(L"STATIC", L"Receiver buffer", SS_LEFT, ID_L_BUF);
    c = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_BUFFER);
    add(L"STATIC", L"", SS_OWNERDRAW, ID_SIZES);
    (void)c;
    list_buffers(10000);
    add(L"STATIC", L"DSD", SS_LEFT, ID_L_DSD);
    c = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_DSD);
    for (size_t i = 0; i < N(DSD_NAMES); i++) SendMessageW(c, CB_ADDSTRING, 0, (LPARAM)DSD_NAMES[i]);
    add(L"STATIC", L"Network path", SS_LEFT, ID_L_NET);
    EnableWindow(add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, ID_NET), FALSE);   /* chosen at install */
    add(L"BUTTON", L"Receivers", BS_GROUPBOX, ID_G_PAIR);
    HWND rl = add(WC_LISTVIEWW, L"", WS_BORDER | WS_TABSTOP | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SINGLESEL, ID_RXLIST);
    ListView_SetExtendedListViewStyle(rl, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_LABELTIP | LVS_EX_DOUBLEBUFFER);
    for (int i = 0; i < 2; i++) ListView_InsertColumn(rl, i, (&(LVCOLUMNW){ .mask = LVCF_WIDTH, .cx = 100 }));
    rx_indent();
    add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, ID_PAIRNOTE);
    add(L"BUTTON", L"Unpair\u2026", BS_PUSHBUTTON | WS_TABSTOP, ID_UNPAIR);

    HMENU m = CreateMenu(), f = CreatePopupMenu();
    AppendMenuW(f, MF_STRING, IDM_ADD_FILES, L"&Add Music\u2026\tCtrl+O");
    AppendMenuW(f, MF_STRING, IDM_ADD_FOLDER, L"Add &Folder\u2026");
    AppendMenuW(f, MF_SEPARATOR, 0, NULL);
    AppendMenuW(f, MF_STRING, IDM_TRAY, L"&Keep in notification area (start with Windows)");
    AppendMenuW(f, MF_STRING, IDM_AUTOSWITCH, L"&Move to another receiver by itself when yours is gone");
    AppendMenuW(f, MF_STRING, IDM_UNINSTALL, L"&Uninstall ETA\u2026");
    AppendMenuW(f, MF_SEPARATOR, 0, NULL);
    AppendMenuW(f, MF_STRING, IDM_EXIT, L"E&xit");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)f, L"&ETA");
    SetMenu(win, m);
    DragAcceptFiles(win, TRUE);
    for (int i = 0, g[] = { ID_G_RX, ID_G_WAIT, ID_G_SET, ID_G_PAIR }; i < (int)N(g); i++)   /* the group boxes under everything (group_proc) */
        SetWindowPos(item(g[i]), HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    make_fonts();
    layout();
    list_changed();
    on_status(NULL);
}

static void add_files(void)
{
    wchar_t *buf = calloc(65536, sizeof(wchar_t));
    if (!buf) return;
    OPENFILENAMEW o = { .lStructSize = sizeof o, .hwndOwner = win, .lpstrFile = buf, .nMaxFile = 65536,
                        .lpstrFilter = L"Music (FLAC, WAV, AIFF, DSF, DFF, ALAC, MP3, AAC, WMA)\0*.flac;*.wav;*.wave;*.aif;*.aiff;*.aifc;*.dsf;*.dff;*.m4a;*.mp3;*.aac;*.wma\0All files\0*.*\0",
                        .Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY };
    if (GetOpenFileNameW(&o)) {
        wchar_t *name = buf + wcslen(buf) + 1, p[MAX_PATH];
        if (!*name) add_path(buf);   /* one file: its full path */
        for (; *name; name += wcslen(name) + 1) {
            swprintf(p, N(p), L"%ls\\%ls", buf, name);
            add_path(p);
        }
        list_changed();
    }
    free(buf);
}

static void add_folder(void)
{
    BROWSEINFOW b = { .hwndOwner = win, .lpszTitle = L"Add a folder of music", .ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE };
    PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&b);
    wchar_t p[MAX_PATH];
    if (id && SHGetPathFromIDListW(id, p)) { add_path(p); list_changed(); }
    CoTaskMemFree(id);
}

/* Inno Setup's uninstaller when ETA came from the installer, else the zip's uninstall.ps1 next to this exe. */
static void uninstall(void)
{
    if (MessageBoxW(win, L"This removes Speakers (ETA), ETA Direct, eta-send and its logon task, this PC's settings and ETA Player. "
                         L"The receiver keeps its own pairing list. Test signing stays on.\n\nUninstall ETA?",
                    L"Uninstall ETA", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK) return;
    wchar_t p[MAX_PATH], exe[MAX_PATH], args[MAX_PATH + 80];
    const wchar_t *pd = _wgetenv(L"ProgramData");
    swprintf(p, N(p), L"%ls\\ETA Setup\\unins000.exe", pd ? pd : L"C:\\ProgramData");
    INT_PTR r;
    if (GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES) r = (INT_PTR)ShellExecuteW(win, L"open", p, L"/SILENT", NULL, SW_SHOWNORMAL);
    else {
        GetModuleFileNameW(NULL, exe, N(exe));
        PathRemoveFileSpecW(exe);
        swprintf(args, N(args), L"-NoProfile -ExecutionPolicy Bypass -File \"%ls\\uninstall.ps1\"", exe);
        r = (INT_PTR)ShellExecuteW(win, L"runas", L"powershell.exe", args, NULL, SW_SHOWNORMAL);
    }
    if (r > 32) DestroyWindow(win);   /* the uninstaller removes this exe too */
}

static void menu_at(HMENU m, POINT pt)
{
    SetForegroundWindow(win);
    TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, win, NULL);
    DestroyMenu(m);
}

static LRESULT on_rx_notify(NMHDR *h)
{
    switch (h->code) {
    case LVN_ITEMCHANGED: {   /* a tick, by mouse or Space */
        NMLISTVIEW *v = (NMLISTVIEW *)h;
        UINT was = v->uOldState & LVIS_STATEIMAGEMASK, now = v->uNewState & LVIS_STATEIMAGEMASK;
        if (!filling && (v->uChanged & LVIF_STATE) && was && now && was != now && v->iItem >= 0 && v->iItem < nrows) {
            rx_toggle(v->iItem, now == INDEXTOSTATEIMAGEMASK(2));
            rx_refresh();   /* back to what is playing until eta-send has it */
        }
        return 0;
    }
    case NM_CLICK:
    case NM_RETURN: {
        int i = ListView_GetNextItem(h->hwndFrom, -1, LVNI_SELECTED);
        if (h->code == NM_CLICK) i = ((NMITEMACTIVATE *)h)->iItem;
        if (i >= 0 && i < nrows && rows[i].kind == ROW_FOLD) { other_open = !other_open; rx_refresh(); }
        return 0;
    }
    case NM_RCLICK: {   /* Unpair, on the paired receiver, as on the Mac */
        int i = ((NMITEMACTIVATE *)h)->iItem;
        if (i < 0 || i >= nrows || rows[i].kind != ROW_RX || strcmp(rows[i].key, paired_id)) return 0;
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, IDM_UNPAIR, L"Unpair\u2026");
        POINT pt;
        GetCursorPos(&pt);
        menu_at(m, pt);
        return 0;
    }
    }
    return 0;
}

static LRESULT on_notify(NMHDR *h)
{
    if (h->idFrom == ID_RXLIST) return on_rx_notify(h);
    if (h->idFrom != ID_LIST) return 0;
    switch (h->code) {
    case LVN_GETDISPINFOW: {
        LVITEMW *it = &((NMLVDISPINFOW *)h)->item;
        if (!(it->mask & LVIF_TEXT) || it->iItem >= ntracks) return 0;
        const wchar_t *p = tracks[it->iItem];
        wchar_t t[MAX_PATH];
        switch (it->iSubItem) {
        case 0: swprintf(it->pszText, it->cchTextMax, L"%ls", it->iItem == cur_row ? (paused ? L"\u275a\u275a" : L"\u25b6") : L""); break;
        case 1: title_of(p, t, N(t)); swprintf(it->pszText, it->cchTextMax, L"%ls", t); break;
        case 2:
            swprintf(t, N(t), L"%ls", p);
            PathRemoveFileSpecW(t);
            swprintf(it->pszText, it->cchTextMax, L"%ls", PathFindFileNameW(t));
            break;
        default: {
            const wchar_t *e = PathFindExtensionW(p);
            swprintf(it->pszText, it->cchTextMax, L"%ls", *e ? e + 1 : L"");
            CharUpperW(it->pszText);
        }
        }
        return 0;
    }
    case LVN_GETEMPTYMARKUP: {
        NMLVEMPTYMARKUP *m = (NMLVEMPTYMARKUP *)h;
        m->dwFlags = EMF_CENTERED;
        swprintf(m->szMarkup, N(m->szMarkup), L"Drop music here\n\nFLAC, WAV, AIFF, DSF, DFF or Apple Lossless: files or whole folders,\n"
                                                 L"bit-perfect from RAM. MP3, AAC and WMA play too, decoded by Windows.");
        return TRUE;
    }
    case NM_DBLCLK: play(((NMITEMACTIVATE *)h)->iItem); return 0;
    case NM_RETURN: play(selected_row()); return 0;
    case LVN_KEYDOWN:
        if (((NMLVKEYDOWN *)h)->wVKey == VK_DELETE) remove_selected();
        return 0;
    case NM_RCLICK: {
        if (selected_row() < 0) return 0;
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, IDM_PLAY_ROW, L"Play");
        AppendMenuW(m, MF_STRING, IDM_REMOVE, L"Remove from Playlist");
        POINT pt;
        GetCursorPos(&pt);
        menu_at(m, pt);
        return 0;
    }
    }
    return 0;
}

static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == taskbar_created && taskbar_created) {   /* Explorer restarted: the tray icon is gone */
        if (tray_wanted()) tray(NIM_ADD, NULL, NULL);
        return 0;
    }
    switch (msg) {
    case WM_CREATE: win = h; dpi = GetDpiForWindow(h); create(); return 0;
    case WM_SIZE: layout(); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){ S(820), S(760) }; return 0;
    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        dpi = HIWORD(wp);
        make_fonts();
        rx_indent();
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_DRAWITEM: if (wp == ID_SIZES) { draw_sizes((DRAWITEMSTRUCT *)lp); return TRUE; } break;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        SetBkMode(dc, TRANSPARENT);
        if ((HWND)lp == item(ID_VERDICT)) SetTextColor(dc, verdict_color);
        if ((HWND)lp == item(ID_PAIRNOTE) || (HWND)lp == item(ID_FORMAT)) SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
        SetBkColor(dc, GetSysColor(COLOR_WINDOW));
        return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    }
    case WM_APP_STATUS: on_status((char *)lp); free((char *)lp); return 0;
    case WM_APP_PEERS: snprintf(peers_j, sizeof peers_j, "%s", (char *)lp); free((char *)lp); rx_refresh(); return 0;
    case WM_APP_ERROR: MessageBoxW(h, (wchar_t *)lp, L"ETA", MB_OK | MB_ICONWARNING); free((wchar_t *)lp); return 0;
    case WM_APP_TRAY:
        if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == NIN_BALLOONUSERCLICK) show();
        else if (LOWORD(lp) == WM_RBUTTONUP) {
            HMENU m = CreatePopupMenu();
            AppendMenuW(m, MF_STRING, IDM_OPEN, L"Open ETA Player");
            AppendMenuW(m, MF_STRING, IDM_EXIT, L"Exit");
            POINT pt;
            GetCursorPos(&pt);
            menu_at(m, pt);
        }
        return 0;
    case WM_DROPFILES: {
        HDROP d = (HDROP)wp;
        wchar_t p[MAX_PATH];
        for (UINT i = 0, n = DragQueryFileW(d, 0xFFFFFFFF, NULL, 0); i < n; i++)
            if (DragQueryFileW(d, i, p, N(p))) add_path(p);
        DragFinish(d);
        list_changed();
        return 0;
    }
    case WM_HSCROLL:
        if ((HWND)lp == item(ID_SEEK)) {
            LRESULT pos = SendMessageW(item(ID_SEEK), TBM_GETPOS, 0, 0);
            wchar_t t[16];
            mmss(pos / 10.0, t);
            set_text(ID_POS, t);
            seeking = LOWORD(wp) != TB_ENDTRACK;
            if (!seeking) run("play seek %.1f", pos / 10.0);
        }
        return 0;
    case WM_NOTIFY: return on_notify((NMHDR *)lp);
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_PLAY:
            if (player_on) run("play toggle");
            else play(selected_row() >= 0 ? selected_row() : 0);
            break;
        case ID_PREV: run("play prev"); break;
        case ID_STOP: run("play stop"); break;
        case ID_NEXT: run("play next"); break;
        case ID_ALLOW: {
            int i = (int)SendMessageW(item(ID_WAIT), LB_GETCURSEL, 0, 0);
            if (i < 0 && SendMessageW(item(ID_WAIT), LB_GETCOUNT, 0, 0) == 1) i = 0;   /* the only one, even if unselected */
            if (i >= 0 && i < 4 && waiting_ids[i][0]) {
                run("rx pair %s", waiting_ids[i]);
                waiting_until = 0;   /* allowed: the box goes once the receiver drops the request */
            }
            break;
        }
        case ID_UNPAIR:
        case IDM_UNPAIR:
            if (MessageBoxW(h, L"Unpair this PC from the receiver?\n\nTo pair again, choose Allow in ETA Player on a computer that's "
                               L"still paired, or use eta-tui on the receiver (key p).",
                            L"Unpair", MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) == IDOK) run("unpair");
            break;
        case ID_CYCLE:
        case ID_BUFFER:
        case ID_DSD:
        case ID_SENDER:
        case ID_DEFAULTS:
            if (HIWORD(wp) == CBN_SELCHANGE) {
                int i = (int)SendMessageW((HWND)lp, CB_GETCURSEL, 0, 0);
                if (LOWORD(wp) == ID_DEFAULTS && i == (int)N(DEFAULTS))   /* "Your own" changes nothing: the two boxes below do */
                    SendMessageW((HWND)lp, CB_SETCURSEL, shown_default, 0);
                else if (LOWORD(wp) == ID_DEFAULTS) {
                    shown_default = 99;   /* the next status shows what it really is */
                    want_default = i >= 0 && i < (int)N(DEFAULTS) ? i : -1;
                    want_until = GetTickCount64() + 5000;
                    if (want_default >= 0 && shown_buffer != DEFAULTS[i][0]) run("rx buffer %g", DEFAULTS[i][0] / 1000.0);
                    else if (want_default >= 0) { run("cycle %u", DEFAULTS[i][1]); want_default = -1; }
                }
                if (LOWORD(wp) == ID_CYCLE || LOWORD(wp) == ID_BUFFER) want_default = -1;
                if (LOWORD(wp) == ID_CYCLE && i >= 0 && i < (int)N(CYCLES)) run("cycle %u", shown_cycle = CYCLES[i]);
                if (LOWORD(wp) == ID_BUFFER && i >= 0 && i < (int)(N(BUFFERS) - buf_first)) run("rx buffer %g", (shown_buffer = BUFFERS[buf_first + (size_t)i]) / 1000.0);
                if (LOWORD(wp) == ID_CYCLE || LOWORD(wp) == ID_BUFFER) InvalidateRect(item(ID_SIZES), NULL, FALSE);
                if (LOWORD(wp) == ID_SENDER && i >= 0 && i < (int)N(SMODES)) run("sender %s", SMODE_NAMES[shown_smode = (unsigned)i]);
                if (LOWORD(wp) == ID_DSD && i >= 0 && i < (int)N(DSDS)) run("dsd %s", DSD_MODES[shown_dsd = (unsigned)i]);
            }
            break;
        case IDM_ADD_FILES: add_files(); break;
        case IDM_ADD_FOLDER: add_folder(); break;
        case IDM_TRAY: set_tray(!tray_wanted()); break;
        case IDM_AUTOSWITCH: run("autoswitch %s", auto_switch ? "off" : "on"); break;   /* the tick follows the next status */
        case IDM_UNINSTALL: uninstall(); break;
        case IDM_OPEN: show(); break;
        case IDM_PLAY_ROW: play(selected_row()); break;
        case IDM_REMOVE: remove_selected(); break;
        case IDM_EXIT: DestroyWindow(h); break;
        }
        return 0;
    case WM_CLOSE:
        if (tray_wanted()) ShowWindow(h, SW_HIDE);   /* keeps running in the notification area */
        else DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        tray(NIM_DELETE, NULL, NULL);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int shown)
{
    (void)prev;
    int argc;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc == 4 && !wcscmp(argv[1], L"--decode")) {   /* the check: eta-player --decode <music file> <out.wav> */
        wchar_t codec[8];
        CoInitializeEx(NULL, COINIT_MULTITHREADED);
        MFStartup(MF_VERSION, MFSTARTUP_LITE);
        return mf_decode(argv[2], argv[3], codec, NULL, 0) ? 0 : 1;
    }
    bool tray_start = wcsstr(cmdline, L"--tray") != NULL;
    HWND other = FindWindowW(CLASS, NULL);
    if (other) {   /* one ETA Player: bring the running one forward */
        if (!tray_start) {
            ShowWindow(other, IsIconic(other) ? SW_RESTORE : SW_SHOW);
            SetForegroundWindow(other);
        }
        return 0;
    }
    InitializeCriticalSection(&dec_mu);
    InitializeCriticalSection(&dec_one);
    dec_wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    MFStartup(MF_VERSION, MFSTARTUP_LITE);
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    InitCommonControlsEx(&(INITCOMMONCONTROLSEX){ sizeof(INITCOMMONCONTROLSEX), ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES });
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    icon_big = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0);
    icon_small = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    WNDCLASSEXW wc = { .cbSize = sizeof wc, .lpfnWndProc = proc, .hInstance = inst, .hIcon = icon_big, .hIconSm = icon_small,
                       .hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW), .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1), .lpszClassName = CLASS };
    RegisterClassExW(&wc);
    load();
    dpi = GetDpiForSystem();
    HWND h = CreateWindowExW(0, CLASS, L"ETA Player", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                             S(1160), S(900), NULL, NULL, inst, NULL);
    if (!h) return 1;
    if (tray_wanted()) set_tray(true);   /* the tray icon, and the Run entry pointing at this copy */
    if (!tray_start || !tray_wanted()) ShowWindow(h, shown);
    HANDLE t = CreateThread(NULL, 0, poller, NULL, 0, NULL);
    if (t) CloseHandle(t);
    want_rows(-9);   /* clears what an earlier run left decoded */
    if ((t = CreateThread(NULL, 0, decoder, NULL, 0, NULL))) CloseHandle(t);
    ACCEL acc[] = { { FCONTROL | FVIRTKEY, 'O', IDM_ADD_FILES } };
    HACCEL ha = CreateAcceleratorTableW(acc, 1);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0)
        if (!TranslateAcceleratorW(h, ha, &m) && !IsDialogMessageW(h, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    return 0;
}
