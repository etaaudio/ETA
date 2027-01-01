/* eta-proppage.dll: the "ETA" tab in Speakers (ETA) > Properties (Win+R mmsys.cpl, or Settings >
 * Sound > More sound settings). SPDX-License-Identifier: MIT
 *
 * The driver INF names this CLSID as the endpoint's PKEY_AudioEndpoint_ControlPanelPageProvider;
 * install.ps1 registers the DLL. The tab talks to eta-send's status socket, as eta-tui does
 * (`status`, `cycle <us>`, `rx buffer <ms>`), so it changes nothing eta-tui can't. */
#define COBJMACROS
#include <winsock2.h>
#include <afunix.h>
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>
#include <shlobj.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "proppage.h"

/* {2E943831-5106-43A6-9038-58D7650886F2}: ETA_PropPage.CLSID in the driver INF */
static const CLSID CLSID_EtaPage = { 0x2e943831, 0x5106, 0x43a6, { 0x90, 0x38, 0x58, 0xd7, 0x65, 0x08, 0x86, 0xf2 } };
static HINSTANCE hinst;
static volatile LONG locks;

/* The same choices as eta-tui's pickers. */
static const unsigned CYCLES[] = { 125, 250, 500, 1000, 2000, 3000, 4000 };
static const unsigned BUFFERS[] = { 350, 400, 500, 750, 1000, 1500, 2000, 3000, 5000, 6000, 10000, 12000, 20000, 24000, 30000, 48000, 50000, 96000, 100000, 150000, 200000, 300000, 500000 };   /* us */
#define N(a) (sizeof a / sizeof a[0])

/* ---- eta-send's status socket ---- */

/* One command, one reply line, into out. Returns 0 or -1 (eta-send isn't running). */
static int ask(const char *cmd, char *out, int cap)
{
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w)) return -1;
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    const char *base = getenv("LOCALAPPDATA");
    snprintf(a.sun_path, sizeof a.sun_path, "%s\\ETA\\eta-send.sock", base ? base : ".");
    SOCKET s = socket(AF_UNIX, SOCK_STREAM, 0);
    int n = 0, r = -1;
    if (s != INVALID_SOCKET && !connect(s, (struct sockaddr *)&a, sizeof a)) {
        DWORD to = 2000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&to, sizeof to);
        send(s, cmd, (int)strlen(cmd), 0);
        send(s, "\n", 1, 0);
        int k;
        /* to the newline: Windows AF_UNIX doesn't always deliver the close */
        while (n < cap - 1 && (k = recv(s, out + n, cap - 1 - n, 0)) > 0 && out[(n += k) - 1] != '\n') {}
        r = n ? 0 : -1;
    }
    out[n] = 0;
    if (s != INVALID_SOCKET) closesocket(s);
    WSACleanup();
    return r;
}

/* ponytail: strstr "JSON", fine for eta-send's flat replies; a parser if a nested key ever collides. */
static unsigned jnum(const char *j, const char *key)
{
    char k[64];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = strstr(j, k);
    return p ? (unsigned)strtoul(p + strlen(k), NULL, 10) : 0;
}

/* A level in ms, "1.5", as us. */
static unsigned jms(const char *j, const char *key, double def)
{
    char k[64];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = strstr(j, k);
    double v = p ? strtod(p + strlen(k), NULL) : 0;
    return (unsigned)((v > 0 ? v : def) * 1000 + 0.5);
}

static void jstr(const char *j, const char *key, char *out, size_t cap)
{
    char k[64];
    snprintf(k, sizeof k, "\"%s\":\"", key);
    const char *p = strstr(j, k);
    out[0] = 0;
    if (!p) return;
    p += strlen(k);
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < cap) out[i++] = *p++;
    out[i] = 0;
}

/* ---- the page ---- */

static size_t buf_first;   /* the smallest BUFFERS entry listed: what the receiver and the cycle allow */
static unsigned cur_cycle, cur_buffer;   /* what eta-send last reported, never only what it was asked for */
static unsigned shown_cycle, shown_buffer;   /* the boxes as load() filled them, or as applied since: anything else is the user's choice */

static int status(char *j, int cap)
{
    if (ask("status", j, cap)) return -1;
    cur_cycle = jnum(j, "cycle_setting_us");
    cur_buffer = jms(j, "buffer_ms", 50);
    return 0;
}

static unsigned pick(HWND d, int id, const unsigned *v, size_t n)
{
    LRESULT i = SendDlgItemMessageA(d, id, CB_GETCURSEL, 0, 0);
    return i >= 0 && (size_t)i < n ? v[i] : 0;
}
static unsigned pick_cycle(HWND d) { return pick(d, IDC_CYCLE, CYCLES, N(CYCLES)); }
static unsigned pick_buffer(HWND d) { return pick(d, IDC_BUFFER, BUFFERS + buf_first, N(BUFFERS) - buf_first); }

static void fill(HWND d, int id, const unsigned *v, size_t n, unsigned cur, const char *unit, unsigned rate)
{
    size_t sel = 0;
    for (size_t i = 0; i < n; i++) {
        char t[80], count[40] = "";
        bool cyc = id == IDC_CYCLE;
        if (rate) snprintf(count, sizeof count, ": %u samples", (unsigned)(((unsigned long long)v[i] * rate + 500000) / 1000000));
        snprintf(t, sizeof t, "%g %s%s%s", cyc ? v[i] : v[i] / 1000.0, unit, count,
                 v[i] == (cyc ? 500 : 50000) ? " (default)" : !cyc && v[i] < 10000 ? ", may click" : "");
        SendDlgItemMessageA(d, id, CB_ADDSTRING, 0, (LPARAM)t);
        if (v[i] <= cur) sel = i;
    }
    SendDlgItemMessageA(d, id, CB_SETCURSEL, sel, 0);
}

static void load(HWND d)
{
    char j[4096], t[256], rx[96], dac[96];
    SendDlgItemMessageA(d, IDC_CYCLE, CB_RESETCONTENT, 0, 0);
    SendDlgItemMessageA(d, IDC_BUFFER, CB_RESETCONTENT, 0, 0);
    bool up = !status(j, sizeof j), paired = up && strstr(j, "\"paired\":true");
    EnableWindow(GetDlgItem(d, IDC_CYCLE), up);
    EnableWindow(GetDlgItem(d, IDC_BUFFER), paired);
    if (!up) {
        SetDlgItemTextA(d, IDC_STATE, "eta-send isn't running (it starts at logon: Task Scheduler, \"ETA sender\").");
        return;
    }
    unsigned min = jms(j, "buffer_min_ms", 10);
    if (min < 2 * cur_cycle) min = 2 * cur_cycle;
    for (buf_first = 0; BUFFERS[buf_first] < min && BUFFERS[buf_first] < cur_buffer && buf_first < N(BUFFERS) - 1;) buf_first++;
    unsigned rate = jnum(j, "dsd_rate") ? 0 : jnum(j, "rate");   /* the samples of a size at the rate now; a DSD file has none of that kind, as in eta-tui */
    fill(d, IDC_CYCLE, CYCLES, N(CYCLES), cur_cycle ? cur_cycle : 500, "\xb5s", rate);
    fill(d, IDC_BUFFER, BUFFERS + buf_first, N(BUFFERS) - buf_first, cur_buffer, "ms", rate);
    shown_cycle = pick_cycle(d);
    shown_buffer = pick_buffer(d);
    jstr(j, "receiver", rx, sizeof rx);
    jstr(j, "dac", dac, sizeof dac);
    char state[32];
    jstr(j, "state", state, sizeof state);
    if (paired) snprintf(t, sizeof t, "Receiver: %s%s%s%s   (%s)", rx[0] ? rx : "connected", dac[0] ? " (" : "", dac, dac[0] ? ")" : "", state);
    else snprintf(t, sizeof t, "No receiver yet: pair this PC on the receiver (eta-tui there, key p).");
    SetDlgItemTextA(d, IDC_STATE, t);
}

/* Two sends must fit the buffer, before and after each change: shorter sends go first, longer ones last (as the Mac's panel).
 * eta-send's "ok" only says that it has the command. What came of it is in its status, renewed every 0.2 s: a buffer
 * once the receiver has answered. */
static bool apply(HWND d)
{
    char j[4096] = "", cmd[64], e[200] = "";
    unsigned c = pick_cycle(d), b = pick_buffer(d);
    struct { unsigned v, *shown, *cur; const char *fmt; double unit; } set[] = { { c, &shown_cycle, &cur_cycle, "cycle %g", 1 }, { b, &shown_buffer, &cur_buffer, "rx buffer %g", 1000 } };
    bool longer = c > cur_cycle;
    if (c == shown_cycle && b == shown_buffer) return true;   /* the window's OK asks every page */
    if (b < 2 * c) snprintf(e, sizeof e, "The buffer must be at least twice the send cycle.");
    for (size_t k = 0; k < N(set) && !e[0]; k++) {
        size_t i = k ^ longer;
        if (!set[i].v || set[i].v == *set[i].shown) continue;
        snprintf(cmd, sizeof cmd, set[i].fmt, set[i].v / set[i].unit);
        bool ok = !ask(cmd, j, sizeof j) && strstr(j, "\"ok\":true"), done = false;
        for (int t = 0; ok && !done && t < 20; t++) {
            Sleep(100);
            if (status(j, sizeof j)) break;
            done = *set[i].cur == set[i].v;
        }
        if (done) { *set[i].shown = set[i].v; continue; }
        jstr(j, ok ? "last_error" : "error", e, sizeof e);
        if (!e[0]) snprintf(e, sizeof e, ok ? "Not confirmed yet. Refresh shows what is in use." : "eta-send didn't answer. Try again.");
    }
    if (e[0]) MessageBoxA(d, e, "ETA", MB_ICONWARNING);
    return !e[0];
}

static INT_PTR CALLBACK page_proc(HWND d, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_INITDIALOG: load(d); return TRUE;
    case WM_COMMAND:
        if (HIWORD(wp) == CBN_SELCHANGE) PropSheet_Changed(GetParent(d), d);
        if (LOWORD(wp) == IDC_REFRESH) load(d);
        return TRUE;
    case WM_NOTIFY:
        if (((NMHDR *)lp)->code == PSN_APPLY) {
            SetWindowLongPtrA(d, DWLP_MSGRESULT, apply(d) ? PSNRET_NOERROR : PSNRET_INVALID_NOCHANGEPAGE);
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

static UINT CALLBACK page_ref(HWND h, UINT msg, PROPSHEETPAGEW *p)
{
    (void)h; (void)p;
    if (msg == PSPCB_ADDREF) InterlockedIncrement(&locks);
    if (msg == PSPCB_RELEASE) InterlockedDecrement(&locks);
    return 1;
}

/* ---- COM: one object with IShellExtInit and IShellPropSheetExt, and its factory ---- */

typedef struct {
    IShellExtInit init;
    IShellPropSheetExt sheet;
    LONG refs;
} Ext;

#define EXT_FROM_SHEET(p) ((Ext *)((char *)(p) - offsetof(Ext, sheet)))

static HRESULT ext_qi(Ext *e, REFIID iid, void **out)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IShellExtInit)) *out = &e->init;
    else if (IsEqualIID(iid, &IID_IShellPropSheetExt)) *out = &e->sheet;
    else { *out = NULL; return E_NOINTERFACE; }
    InterlockedIncrement(&e->refs);
    return S_OK;
}

static ULONG ext_release(Ext *e)
{
    LONG r = InterlockedDecrement(&e->refs);
    if (!r) { free(e); InterlockedDecrement(&locks); }
    return (ULONG)r;
}

static HRESULT STDMETHODCALLTYPE init_qi(IShellExtInit *t, REFIID i, void **o) { return ext_qi((Ext *)t, i, o); }
static ULONG STDMETHODCALLTYPE init_addref(IShellExtInit *t) { return (ULONG)InterlockedIncrement(&((Ext *)t)->refs); }
static ULONG STDMETHODCALLTYPE init_release(IShellExtInit *t) { return ext_release((Ext *)t); }
static HRESULT STDMETHODCALLTYPE init_init(IShellExtInit *t, PCIDLIST_ABSOLUTE f, IDataObject *d, HKEY k)
{
    (void)t; (void)f; (void)d; (void)k;   /* one ETA endpoint: nothing to learn from the data object */
    return S_OK;
}
static IShellExtInitVtbl init_vt = { init_qi, init_addref, init_release, init_init };

static HRESULT STDMETHODCALLTYPE sheet_qi(IShellPropSheetExt *t, REFIID i, void **o) { return ext_qi(EXT_FROM_SHEET(t), i, o); }
static ULONG STDMETHODCALLTYPE sheet_addref(IShellPropSheetExt *t) { return (ULONG)InterlockedIncrement(&EXT_FROM_SHEET(t)->refs); }
static ULONG STDMETHODCALLTYPE sheet_release(IShellPropSheetExt *t) { return ext_release(EXT_FROM_SHEET(t)); }
/* The Sound control panel passes this as AddPages' lParam (mmdeviceapi docs, AudioFXExtensionParams):
 * the add callback wants AddPageParam from it, not the pointer. */
typedef struct { LPARAM AddPageParam; LPWSTR pwstrEndpointID; void *pFxProperties; } AudioFXExtensionParams;

static HRESULT STDMETHODCALLTYPE sheet_add(IShellPropSheetExt *t, LPFNSVADDPROPSHEETPAGE add, LPARAM lp)
{
    (void)t;
    LPARAM addp = lp ? ((AudioFXExtensionParams *)lp)->AddPageParam : 0;
    PROPSHEETPAGEW p = { .dwSize = sizeof p, .dwFlags = PSP_USECALLBACK, .hInstance = hinst,
                         .pszTemplate = MAKEINTRESOURCEW(IDD_ETA), .pfnDlgProc = page_proc, .pfnCallback = page_ref };
    HPROPSHEETPAGE h = CreatePropertySheetPageW(&p);
    if (!h) return E_OUTOFMEMORY;
    if (!add(h, addp)) { DestroyPropertySheetPage(h); return E_FAIL; }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE sheet_replace(IShellPropSheetExt *t, EXPPS id, LPFNSVADDPROPSHEETPAGE f, LPARAM lp)
{
    (void)t; (void)id; (void)f; (void)lp;
    return E_NOTIMPL;
}
static IShellPropSheetExtVtbl sheet_vt = { sheet_qi, sheet_addref, sheet_release, sheet_add, sheet_replace };

static HRESULT STDMETHODCALLTYPE cf_qi(IClassFactory *t, REFIID i, void **o)
{
    if (IsEqualIID(i, &IID_IUnknown) || IsEqualIID(i, &IID_IClassFactory)) { *o = t; return S_OK; }
    *o = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE cf_addref(IClassFactory *t) { (void)t; return 2; }   /* static object */
static ULONG STDMETHODCALLTYPE cf_release(IClassFactory *t) { (void)t; return 1; }
static HRESULT STDMETHODCALLTYPE cf_create(IClassFactory *t, IUnknown *outer, REFIID i, void **o)
{
    (void)t;
    *o = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    Ext *e = calloc(1, sizeof *e);
    if (!e) return E_OUTOFMEMORY;
    e->init.lpVtbl = &init_vt;
    e->sheet.lpVtbl = &sheet_vt;
    e->refs = 1;
    InterlockedIncrement(&locks);
    HRESULT r = ext_qi(e, i, o);
    ext_release(e);
    return r;
}
static HRESULT STDMETHODCALLTYPE cf_lock(IClassFactory *t, BOOL l)
{
    (void)t;
    if (l) InterlockedIncrement(&locks); else InterlockedDecrement(&locks);
    return S_OK;
}
static IClassFactoryVtbl cf_vt = { cf_qi, cf_addref, cf_release, cf_create, cf_lock };
static IClassFactory factory = { &cf_vt };

STDAPI DllGetClassObject(REFCLSID c, REFIID i, void **o)
{
    if (!IsEqualCLSID(c, &CLSID_EtaPage)) { *o = NULL; return CLASS_E_CLASSNOTAVAILABLE; }
    return cf_qi(&factory, i, o);
}

STDAPI DllCanUnloadNow(void) { return locks ? S_FALSE : S_OK; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) { hinst = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}
