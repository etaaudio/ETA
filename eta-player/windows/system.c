/* Windows' media keys and the player in its volume flyout (the Mac's MediaKeys.swift), and "Check for Updates" (CheckUpdate.swift). SPDX-License-Identifier: MIT */
#include "app.h"
#include "release.h"
#include <bcrypt.h>
#include <commctrl.h>
#include <roapi.h>
#include <shcore.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winhttp.h>
#include <winstring.h>

/* ---- media keys: Windows.Media.SystemMediaTransportControls ---- */

/* mingw's windows.media.h lacks these classes, so methods are called by their place in the table: six belong to IInspectable. */
#define CALL(o, slot, types, ...) (((HRESULT (STDMETHODCALLTYPE *)types)(*(void ***)(o))[slot])(o, __VA_ARGS__))
#define DO(o, slot) (((HRESULT (STDMETHODCALLTYPE *)(void *))(*(void ***)(o))[slot])(o))
static const IID CONTROLS = { 0x99fa3ff4, 0x1742, 0x42a6, { 0x90, 0x2e, 0x08, 0x7d, 0x41, 0xf9, 0x65, 0xec } }, CONTROLS2 = { 0xea98d2f6, 0x7f3c, 0x4af2, { 0xa5, 0x86, 0x72, 0x88, 0x98, 0x08, 0xef, 0xb1 } },
    INTEROP = { 0xddb0472d, 0xc911, 0x4a1f, { 0x86, 0xd9, 0xdc, 0x3d, 0x71, 0xa9, 0x5f, 0x5a } }, TIMELINE = { 0x5125316a, 0xc3a2, 0x475b, { 0x85, 0x07, 0x93, 0x53, 0x4d, 0xc8, 0x8f, 0x15 } },
    MUSIC2 = { 0x00368462, 0x97d3, 0x44b9, { 0xb0, 0x0f, 0x00, 0x8a, 0xfc, 0xef, 0xaf, 0x18 } }, ON_BUTTON = { 0x0557e996, 0x7b23, 0x5bae, { 0xaa, 0x81, 0xea, 0x0d, 0x67, 0x11, 0x43, 0xa4 } },
    ON_POSITION = { 0x44e34f15, 0xbdc0, 0x50a7, { 0xac, 0xe4, 0x39, 0xe9, 0x1f, 0xb7, 0x53, 0xf1 } }, STREAMS = { 0x857309dc, 0x3fbf, 0x4e7d, { 0x98, 0x6f, 0xef, 0x3b, 0x1a, 0x07, 0xa9, 0x64 } },
    STREAM = { 0x905a0fe1, 0xbc53, 0x11df, { 0x8c, 0x49, 0x00, 0x1e, 0x4f, 0xc6, 0x86, 0xda } }, AGILE = { 0x94ea2b94, 0xe9cc, 0x49e0, { 0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90 } };
static void *controls, *controls2, *shows, *streams;

/* The two events. Windows calls them on a thread of its own, so they only post. */
typedef struct handler { void **table; const IID *id; bool position; } handler;
static HRESULT STDMETHODCALLTYPE h_query(handler *h, REFIID id, void **out) { bool ok = IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &AGILE) || IsEqualIID(id, h->id); *out = ok ? h : NULL; return ok ? S_OK : E_NOINTERFACE; }
static ULONG STDMETHODCALLTYPE h_ref(handler *h) { (void)h; return 1; }   /* static: they stay */
static HRESULT STDMETHODCALLTYPE h_invoke(handler *h, void *from, void *what)
{
    (void)from;
    INT64 t = 0;
    int button = 0;
    if (h->position) { if (SUCCEEDED(CALL(what, 6, (void *, INT64 *), &t))) PostMessageW(win, WM_APP_KEY, 100, (LPARAM)(t / 10000)); }
    else if (SUCCEEDED(CALL(what, 6, (void *, int *), &button))) PostMessageW(win, WM_APP_KEY, (WPARAM)button, 0);
    return S_OK;
}
static void *TABLE[] = { (void *)h_query, (void *)h_ref, (void *)h_ref, (void *)h_invoke };
static handler on_button = { TABLE, &ON_BUTTON, false }, on_position = { TABLE, &ON_POSITION, true };

static HRESULT named(const wchar_t *name, const IID *id, void **out, bool make)
{
    HSTRING s;
    HRESULT r = WindowsCreateString(name, (UINT32)wcslen(name), &s);
    if (FAILED(r)) return r;
    if (!make) r = RoGetActivationFactory(s, id, out);
    else { IInspectable *i = NULL; r = RoActivateInstance(s, &i); if (SUCCEEDED(r)) { r = IInspectable_QueryInterface(i, id, out); IInspectable_Release(i); } }
    WindowsDeleteString(s);
    return r;
}
void keys_start(void)
{
    void *f = NULL;
    INT64 token;
    if (FAILED(named(L"Windows.Media.SystemMediaTransportControls", &INTEROP, &f, false))) return;   /* no media keys then */
    if (FAILED(CALL(f, 6, (void *, HWND, REFIID, void **), win, &CONTROLS, &controls))) controls = NULL;
    IUnknown_Release((IUnknown *)f);
    if (!controls) return;
    static const int ON[] = { 13, 15, 17, 25, 27 };   /* play, stop, pause, previous, next */
    for (size_t i = 0; i < N(ON); i++) CALL(controls, ON[i], (void *, boolean), TRUE);
    CALL(controls, 32, (void *, void *, INT64 *), &on_button, &token);
    CALL(controls, 8, (void *, void **), &shows);
    if (SUCCEEDED(IUnknown_QueryInterface((IUnknown *)controls, &CONTROLS2, &controls2))) CALL(controls2, 13, (void *, void *, INT64 *), &on_position, &token);
    named(L"Windows.Storage.Streams.RandomAccessStreamReference", &STREAMS, &streams, false);
    CALL(controls, 11, (void *, boolean), FALSE);
}

static void put_string(void *o, int slot, const wchar_t *s) { HSTRING h; if (SUCCEEDED(WindowsCreateString(s, (UINT32)wcslen(s), &h))) { CALL(o, slot, (void *, HSTRING), h); WindowsDeleteString(h); } }
static void put_cover(const song *s)
{
    size_t n = 0;
    uint8_t *file = s && art && streams ? cover_file(s->path, &n) : NULL;
    IStream *mem = file ? SHCreateMemStream(file, (UINT)n) : NULL;
    void *stream = NULL, *ref = NULL;
    free(file);
    if (mem && SUCCEEDED(CreateRandomAccessStreamOverStream(mem, BSOS_DEFAULT, &STREAM, &stream))) CALL(streams, 8, (void *, void *, void **), stream, &ref);
    CALL(shows, 11, (void *, void *), ref);
    if (ref) IUnknown_Release((IUnknown *)ref);
    if (stream) IUnknown_Release((IUnknown *)stream);
    if (mem) IStream_Release(mem);
}
static wchar_t told[1000];
void keys_again(void) { told[0] = 0; keys_tell(); }
/* Told only what changed: Windows moves the position on by itself. */
void keys_tell(void)
{
    static int state = -1;
    static bool told_art;
    static double at_, since, of;
    if (!controls || !shows) return;
    const song *s = now_song;
    int st = !playing ? 0 : paused ? 4 : 3;
    wchar_t what[1000];
    swprintf(what, N(what), L"%.299ls\n%.599ls", now_title, now_more);
    bool other = playing && (wcscmp(what, told) || told_art != art);
    if (st != state) {
        CALL(controls, 11, (void *, boolean), playing);
        CALL(controls, 7, (void *, int), st);
    }
    if (other) {
        void *m = NULL, *m2 = NULL;
        wcscpy(told, what);
        told_art = art;
        CALL(shows, 7, (void *, int), 1);   /* music */
        if (SUCCEEDED(CALL(shows, 12, (void *, void **), &m)) && m) {
            put_string(m, 7, now_title);
            put_string(m, 11, s ? W(s->artist) : L"");
            if (SUCCEEDED(IUnknown_QueryInterface((IUnknown *)m, &MUSIC2, &m2))) { put_string(m2, 7, s ? W(s->album) : L""); IUnknown_Release((IUnknown *)m2); }
            IUnknown_Release((IUnknown *)m);
        }
        put_cover(s);
        DO(shows, 17);
    }
    double now = now_s(), due = at_ + (state == 3 ? now - since : 0);
    if (playing && controls2 && (other || st != state || of != duration || fabs(position - due) >= 2)) {
        void *t = NULL;
        at_ = position; since = now; of = duration;
        if (SUCCEEDED(named(L"Windows.Media.SystemMediaTransportControlsTimelineProperties", &TIMELINE, &t, true))) {
            CALL(t, 7, (void *, INT64), 0);
            CALL(t, 9, (void *, INT64), (INT64)(duration * 1e7));
            CALL(t, 11, (void *, INT64), 0);
            CALL(t, 13, (void *, INT64), (INT64)(duration * 1e7));
            CALL(t, 15, (void *, INT64), (INT64)(position * 1e7));
            CALL(controls2, 12, (void *, void *), t);
            IUnknown_Release((IUnknown *)t);
        }
    }
    if (!playing) told[0] = 0;
    state = st;
}

/* ---- updates: ETA's releases on GitHub ---- */

enum { MOST = 256 << 20 };
#define HOST L"github.com"
/* kind: what was asked. ETA's own releases (repo: ETA) and the receiver's system are looked for in the same way. */
typedef struct { enum { CHECK, GET, LOOK, START, SWITCH } kind; bool rx, test, nothing; char repo[40], running[40], version[40], sum[65], name[100], path[3 * LONG_PATH]; wchar_t error[400], file[LONG_PATH]; } answer;
static bool busy;
rel_rx rx_new;   /* the receiver's row: the window's thread only */
double rx_switched;   /* when "Switch to ODE" was asked for here; 0: it wasn't, or its end was seen */

/* One request. Returns the status code, 0 with *why when there was no answer. Into *out, or the file f with its checksum; or only where it leads (to). */
static int fetch(const wchar_t *host, const wchar_t *path, char **out, size_t most, HANDLE f, uint8_t sum[32], wchar_t *to, const wchar_t **why)
{
    int code = 0;
    DWORD c = 0, n = sizeof c;
    size_t len = 0;
    char *buf = NULL, *part = malloc(65536);
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    HINTERNET s = WinHttpOpen(L"ETA-Player/" PLAYER_VERSION " (https://github.com/etaaudio/ETA)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0), h = s ? WinHttpConnect(s, host, 443, 0) : NULL;
    HINTERNET r = h ? WinHttpOpenRequest(h, to ? L"HEAD" : L"GET", path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE) : NULL;
    *why = L"GitHub isn't answering. Try again later.";
    if (!r || !part) goto end;
    WinHttpSetTimeouts(r, 10000, 10000, 15000, 30000);
    if (to) { DWORD no = WINHTTP_DISABLE_REDIRECTS; WinHttpSetOption(r, WINHTTP_OPTION_DISABLE_FEATURE, &no, sizeof no); }
    if (!WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0) || !WinHttpReceiveResponse(r, NULL)) {
        DWORD e = GetLastError();
        if (e == ERROR_WINHTTP_NAME_NOT_RESOLVED || e == ERROR_WINHTTP_CANNOT_CONNECT) *why = L"No internet connection.";
        goto end;
    }
    if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &c, &n, NULL)) goto end;
    if (to) { n = 600 * sizeof(wchar_t); if (!WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, NULL, to, &n, NULL)) to[0] = 0; code = (int)c; goto end; }
    if (c != 200) { code = (int)c; goto end; }
    if (f && (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) || BCryptCreateHash(alg, &hash, NULL, 0, NULL, 0, 0))) goto end;
    for (;;) {
        DWORD got = 0, put = 0;
        if (!WinHttpReadData(r, part, 65536, &got)) goto end;   /* cut off */
        if (!got) break;
        if (len + got > most) { *why = L"The file is too large to be an update."; goto end; }
        if (f) {
            BCryptHashData(hash, (PUCHAR)part, got, 0);
            if (!WriteFile(f, part, got, &put, NULL) || put != got) { *why = L"Couldn't save the file on this PC."; goto end; }
        } else {
            char *b = realloc(buf, len + got + 1);
            if (!b) goto end;
            buf = b;
            memcpy(buf + len, part, got);
            buf[len + got] = 0;
        }
        len += got;
    }
    if (f && BCryptFinishHash(hash, sum, 32, 0)) goto end;
    if (out) { *out = buf ? buf : _strdup(""); buf = NULL; }
    code = 200;
end:
    free(buf); free(part);
    if (hash) BCryptDestroyHash(hash);
    if (alg) BCryptCloseAlgorithmProvider(alg, 0);
    if (r) WinHttpCloseHandle(r);
    if (h) WinHttpCloseHandle(h);
    if (s) WinHttpCloseHandle(s);
    return code;
}
static void refused(answer *a, int code, const wchar_t *why)
{
    if (code == 403 || code == 429) wcscpy(a->error, L"GitHub got too many requests from your internet connection. Try again later.");
    else if (code) swprintf(a->error, N(a->error), L"GitHub sent an error (%d). Try again later.", code); else swprintf(a->error, N(a->error), L"%ls", why);
}

/* Speakers (ETA), the beta driver, is on this PC: ETA's install.ps1 notes its certificate. */
bool has_driver(void) { return !RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ETA", L"DriverCert", RRF_RT_REG_SZ, NULL, NULL, NULL); }
/* The file of one version and its checksum, for rel_offer */
static int look_at(void *ctx, const char *version)
{
    answer *a = ctx;
    const wchar_t *why;
    wchar_t path[300];
    char *text = NULL;
    swprintf(path, N(path), L"/%hs/releases/download/v%hs/SHA256SUMS", a->repo, version);
    int c = fetch(HOST, path, &text, 1 << 20, NULL, NULL, NULL, &why);
    bool there = c == 200 && (a->rx ? rel_sum(text, NULL, a->sum, a->name) : rel_setup(text, version, has_driver(), a->sum, a->name));
    if (c == 404) {   /* a draft, or a release without SHA256SUMS: only a receiver's is offered then */
        swprintf(path, N(path), L"/repos/%hs/releases/tags/v%hs", a->repo, version);
        c = fetch(L"api.github.com", path, &text, 4 << 20, NULL, NULL, NULL, &why);
        there = c == 200 && a->rx && rel_described(text, a->sum, a->name);
    }
    free(text);
    if (c == 200) return there ? REL_NEW : REL_NO_FILE;
    if (c == 404) return REL_NONE;
    refused(a, c, why);
    return REL_FAILED;
}
static DWORD WINAPI newest(void *arg)
{
    answer *a = arg;
    const wchar_t *why;
    wchar_t to[600] = L"", path[300];
    char *feed = NULL, latest[80] = "";
    swprintf(path, N(path), L"/%hs/releases/latest", a->repo);
    int c = fetch(HOST, path, NULL, 0, NULL, NULL, to, &why);
    wchar_t *tag = wcsstr(to, L"/releases/tag/v");
    if (!c || (c != 404 && (c < 300 || c > 399))) { refused(a, c, why); goto done; }
    if (tag) utf8(tag + 15, latest, 40);
    swprintf(path, N(path), L"/%hs/releases.atom", a->repo);
    if ((c = fetch(HOST, path, &feed, 4 << 20, NULL, NULL, NULL, &why)) != 200) { refused(a, c, why); goto done; }
    a->nothing = rel_offer(latest, feed, a->running, look_at, a, a->version, &a->test) == REL_NO_FILE;
done:
    free(feed);
    PostMessageW(win, WM_APP_RELEASE, 0, (LPARAM)a);
    return 0;
}
/* Hands a file to eta-send, which reads it whole and checks it before anything stops. */
static void give(answer *a, const char *command, const char *path)
{
    char c[3 * LONG_PATH + 40], r[1024];
    snprintf(c, sizeof c, "%s %s", command, path);
    if (ask_within(60000, c, r, sizeof r)) wcscpy(a->error, L"ETA's background service isn't running.");
    else if (!jbool(r, "ok") && !jstr(r, "error", a->error, N(a->error))[0]) wcscpy(a->error, L"The update failed.");
    else if (a->kind == LOOK) jraw(r, "version", a->version, sizeof a->version);
}
static DWORD WINAPI dropped_file(void *arg)
{
    answer *a = arg;
    give(a, a->kind == LOOK ? "rx update-check" : "rx update", a->path);
    PostMessageW(win, WM_APP_RELEASE, 0, (LPARAM)a);
    return 0;
}
static DWORD WINAPI switch_over(void *arg)
{
    answer *a = arg;
    give(a, "rx switch", "ode-os");
    PostMessageW(win, WM_APP_RELEASE, 0, (LPARAM)a);
    return 0;
}
static DWORD WINAPI get(void *arg)
{
    answer *a = arg;
    const wchar_t *why;
    wchar_t dir[LONG_PATH], id[40], path[300];
    uint8_t sum[32];
    char hex[65];
    GUID g;
    a->kind = GET;
    CoCreateGuid(&g);
    StringFromGUID2(&g, id, N(id));
    DWORD n = GetTempPathW(N(dir) - 100, dir);
    swprintf(dir + n, N(dir) - n, L"ETA %ls", id);
    swprintf(a->file, N(a->file), L"%ls\\%hs", dir, a->name);
    HANDLE f = n && CreateDirectoryW(dir, NULL) ? CreateFileW(a->file, GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL) : INVALID_HANDLE_VALUE;
    if (f == INVALID_HANDLE_VALUE) { wcscpy(a->error, L"Couldn't save the file on this PC."); goto done; }
    swprintf(path, N(path), L"/%hs/releases/download/v%hs/%hs", a->repo, a->version, a->name);
    int c = fetch(HOST, path, NULL, MOST, f, sum, NULL, &why);
    CloseHandle(f);
    if (c != 200) { if (c) swprintf(a->error, N(a->error), L"Couldn't download the file (GitHub error %d). Try again later.", c); else wcscpy(a->error, why); }
    else {
        for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", sum[i]);
        if (strcmp(hex, a->sum)) wcscpy(a->error, L"The download is damaged. Try again.");
    }
    if (a->rx && !a->error[0]) give(a, "rx update", utf8(a->file, a->path, sizeof a->path));
    if (a->rx || a->error[0]) { DeleteFileW(a->file); RemoveDirectoryW(dir); }
done:
    PostMessageW(win, WM_APP_RELEASE, 0, (LPARAM)a);
    return 0;
}
static bool on_thread(LPTHREAD_START_ROUTINE f, answer *a) { HANDLE t = a ? CreateThread(NULL, 0, f, a, 0, NULL) : NULL; if (t) CloseHandle(t); else free(a); return t != NULL; }
void update_check(void)
{
    answer *a = busy ? NULL : calloc(1, sizeof *a);
    if (!a) return;
    strcpy(a->repo, "etaaudio/ETA");
    strcpy(a->running, PLAYER_VERSION);
    busy = on_thread(newest, a);
}
void rx_check(const char *system, const char *version)
{
    const char *repo = rel_repo(system);
    if (!repo || rx_new.checking || rx_new.getting) return;
    rx_new = (rel_rx){ 0 };
    snprintf(rx_new.of, sizeof rx_new.of, "%s %s", system, version);
    snprintf(rx_new.repo, sizeof rx_new.repo, "%s", repo);
    answer *a = calloc(1, sizeof *a);
    if (!a) return;
    a->rx = true;
    snprintf(a->repo, sizeof a->repo, "%s", repo);
    snprintf(a->running, sizeof a->running, "%s", version);
    rx_new.checking = on_thread(newest, a);
}
void rx_install(void)
{
    if (rx_new.found != REL_NEW || rx_new.getting || rx_new.checking) return;
    answer *a = calloc(1, sizeof *a);
    if (!a) return;
    a->rx = true;
    strcpy(a->repo, rx_new.repo);
    strcpy(a->version, rx_new.version);
    strcpy(a->name, rx_new.name);
    strcpy(a->sum, rx_new.sum);
    rx_new.error[0] = 0;
    rx_new.getting = on_thread(get, a);
}
bool rx_file(const char *path)
{
    char e[8];
    if (strcmp(ext_of(path, e, sizeof e), "update")) return false;
    answer *a = calloc(1, sizeof *a);
    if (!a) return true;
    a->rx = true;
    a->kind = LOOK;
    snprintf(a->path, sizeof a->path, "%s", path);
    on_thread(dropped_file, a);
    return true;
}
static bool say(const wchar_t *title, const wchar_t *text, const wchar_t *yes)   /* true for `yes` */
{
    TASKDIALOG_BUTTON b[] = { { 100, yes }, { IDCANCEL, L"Not Now" } };
    TASKDIALOGCONFIG c = { .cbSize = sizeof c, .hwndParent = small_win ? small_win : win, .dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW, .pszWindowTitle = L"ETA Player", .pszMainInstruction = title, .pszContent = text };
    if (yes) { c.pButtons = b; c.cButtons = 2; c.nDefaultButton = 100; } else c.dwCommonButtons = TDCBF_OK_BUTTON;
    int r = 0;
    TaskDialogIndirect(&c, &r, NULL, NULL);
    return r == 100;
}
void rx_switch(void)
{
    if (!say(L"Switch to ODE?", W(rel_switch_ask(jbool(status_j, "rx_no_way_back"))), L"Switch to ODE")) return;
    answer *a = calloc(1, sizeof *a);
    if (!a) return;
    a->rx = true;
    a->kind = SWITCH;
    if (on_thread(switch_over, a)) rx_switched = now_s();
}
static bool brings_other(const char *path)
{
    wchar_t w[LONG_PATH];
    unsigned char b[196];
    DWORD n = 0;
    LARGE_INTEGER size = { 0 };
    HANDLE f = CreateFileW(wide(path, w, N(w)), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return false;
    bool ok = ReadFile(f, b, sizeof b, &n, NULL) && GetFileSizeEx(f, &size);
    CloseHandle(f);
    return ok && rel_brings_other(b, n, (unsigned long long)size.QuadPart);
}
static void rx_answer(answer *a)
{
    char e[sizeof rx_new.error] = "";
    utf8(a->error, e, sizeof e);
    if (a->kind == SWITCH) { rx_switched = e[0] ? 0 : now_s(); if (e[0]) say(L"Couldn't switch to ODE", a->error, NULL); }
    else if (a->kind == CHECK) rel_checked(&rx_new, e[0] ? REL_FAILED : !a->version[0] ? REL_UP_TO_DATE : a->nothing ? REL_NO_FILE : REL_NEW, a->test, a->version, a->name, a->sum, e);
    else if (a->kind == GET) rel_got(&rx_new, e, now_s());
    else if (e[0]) { if (a->kind == START) rx_new.started = 0; say(L"This file can't update the receiver", a->error, NULL); }
    else if (a->kind == START) { rx_new.started = now_s(); panel_show(true); }
    else {
        char system[60], now[40], v[40];
        wchar_t name[100], os[60];
        jraw(status_j, "rx_system", system, sizeof system);
        jraw(status_j, "rx_version", now, sizeof now);
        jstr(status_j, "receiver", name, N(name));
        strcpy(v, a->version);
        if (!strcmp(system, "beta-os") && brings_other(a->path)) {   /* rx_no_way_back: ODE's one trial start on this card failed, as on the Mac */
            if (say(L"Install ODE beside \u03B2ETA OS, and switch to it?", L"ODE goes into the empty space on the same card. \u03B2ETA OS stays. The card needs about 1 GB. Sending the file takes a few minutes; then the Pi starts ODE once. If ODE doesn't come up, switch the Pi off and on: \u03B2ETA OS is back.", L"Install ODE and Switch")
                && (!jbool(status_j, "rx_no_way_back") || say(L"ODE's earlier trial start on this Pi failed", L"If ODE doesn't start, going back to \u03B2ETA OS means writing the card again on your computer.", L"Install ODE Anyway"))) {
                a->kind = START; rx_new = (rel_rx){ .started = now_s() }; on_thread(dropped_file, a); return;
            }
        } else if (say(F(L"Update %ls?", name[0] ? name : L"the receiver"), F(L"%ls %hs becomes %hs.\n\nThe music stops and the receiver restarts. This takes about a minute. If the new version doesn't work, the receiver goes back to the old one.",
                                                                       wide(rel_system(system), os, N(os)), now, v), L"Stop Music and Update")) { a->kind = START; rx_new = (rel_rx){ .started = now_s() }; on_thread(dropped_file, a); return; }
    }
    free(a);
}
static bool rx_busy(void)   /* the installer stops eta-send, which would be in the middle of it */
{
    if (!panel_updating()) return false;
    say(panel_switching() ? L"The receiver is switching to ODE" : L"The receiver is being updated", L"Wait until it finishes. Then update ETA.", NULL);
    return true;
}
void update_answer(LPARAM lp)
{
    answer *a = (answer *)lp;
    if (a->rx) { rx_answer(a); return; }
    if (a->kind == GET) {
        if (a->error[0]) say(L"Couldn't download the update", a->error, NULL);
        else if (rx_busy() || !tidy_close()) { DeleteFileW(a->file); PathRemoveFileSpecW(a->file); RemoveDirectoryW(a->file); }   /* asked again: much can begin during the download */
        else if ((INT_PTR)ShellExecuteW(win, L"open", a->file, NULL, NULL, SW_SHOWNORMAL) > 32) DestroyWindow(win);   /* the installer replaces this program */
        else say(L"Couldn't open the installer", L"Nothing was changed.", NULL);
    } else if (a->error[0]) say(L"Couldn't check for updates", a->error, NULL);
    else if (!a->version[0]) say(L"ETA is up to date", F(L"You have version %hs.", PLAYER_VERSION), NULL);
    else if (a->nothing) say(F(L"ETA %hs is available", a->version), F(L"There is no installer for Windows. You have version %hs.", PLAYER_VERSION), NULL);
    else if (say(F(L"ETA %hs is available", a->version), F(L"%lsYou have version %hs.\n\nETA Player closes and the installer opens. Windows asks for your permission. The music stops for a moment. Your pairing and settings stay.",
                                                              a->test ? L"This is a test version. " : L"", PLAYER_VERSION), L"Install") && !rx_busy()) { busy = on_thread(get, a); return; }
    free(a);
    busy = false;
}
