/* tab-check: the ETA tab as Windows shows it. The real page of eta-proppage.dll in a real property sheet, its boxes and
 * buttons used, against a pretend eta-send (pretend_send.h) on the real kind of socket, in a folder of its own.
 * Usage: tab-check <path of eta-proppage.dll> (tests/windows.sh). SPDX-License-Identifier: MIT */
#define COBJMACROS
#include <winsock2.h>
#include <afunix.h>
#include <initguid.h>
#include <windows.h>
#include <commctrl.h>
#include <prsht.h>
#include <shlobj.h>
#include <stdlib.h>
#include "pretend_send.h"
#include "proppage.h"

DEFINE_GUID(CLSID_EtaPage, 0x2e943831, 0x5106, 0x43a6, 0x90, 0x38, 0x58, 0xd7, 0x65, 0x08, 0x86, 0xf2);   /* proppage.c, and the driver's INF */
static HWND sheet, page;
static char said[300], dir[MAX_PATH + 20], path[MAX_PATH + 50];   /* the last message box; eta-send's folder and socket */
static int failed;

static void die(const char *what) { printf("FAIL  tab-check: %s (%lu, socket %d)\n", what, GetLastError(), WSAGetLastError()); ExitProcess(1); }

static DWORD WINAPI eta_send(void *listening)
{
    SOCKET l = (SOCKET)(uintptr_t)listening;
    for (ULONGLONG then = GetTickCount64();;) {
        fd_set in;
        FD_ZERO(&in);
        FD_SET(l, &in);
        bool asked = select(0, &in, NULL, NULL, &(struct timeval){ 0, 5000 }) == 1;
        for (ULONGLONG now = GetTickCount64(); then < now; then++) a_ms();
        if (!asked) continue;
        SOCKET c = accept(l, NULL, NULL);
        char line[100] = "";
        for (int n = 0, k; n < 99 && !strchr(line, '\n') && (k = recv(c, line + n, 99 - n, 0)) > 0;) line[n += k] = 0;
        const char *r = answer(line);
        send(c, r, (int)strlen(r), 0);
        shutdown(c, SD_SEND);
        closesocket(c);
    }
    return 0;
}

static DWORD WINAPI user(void *arg)   /* reads message boxes and presses OK; ends it all after a minute */
{
    (void)arg;
    for (int t = 0; t < 1200; t++, Sleep(50)) {
        DWORD pid = 0;
        HWND m = FindWindowA("#32770", "ETA");
        if (!m || !GetWindowThreadProcessId(m, &pid) || pid != GetCurrentProcessId()) continue;
        char text[300];
        if (!GetDlgItemTextA(m, 0xffff, text, sizeof text)) continue;   /* being made, or closing */
        strcpy(said, text);
        PostMessageA(m, WM_CLOSE, 0, 0);
    }
    die("not done after a minute");
    return 0;
}

static BOOL CALLBACK take(HPROPSHEETPAGE h, LPARAM lp) { *(HPROPSHEETPAGE *)lp = h; return TRUE; }

static bool usable(int id) { MSG m; while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) if (!PropSheet_IsDialogMessage(sheet, &m)) DispatchMessageA(&m); return IsWindowEnabled(GetDlgItem(page, id)); }
static void choose(int id, const char *text)
{
    if (SendDlgItemMessageA(page, id, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)text) == CB_ERR) { printf("FAIL  no \"%s\" in the list\n", text); failed++; }
    SendMessageA(page, WM_COMMAND, MAKEWPARAM(id, CBN_SELCHANGE), (LPARAM)GetDlgItem(page, id));
}
static bool apply(void) { said[0] = 0; return SendMessageA(sheet, PSM_APPLY, 0, 0); }   /* the Apply button. false: the page keeps its window open */

static void check(bool ok, const char *what)
{
    char c[80] = "", b[80] = "", s[200] = "";
    GetDlgItemTextA(page, IDC_CYCLE, c, sizeof c);
    GetDlgItemTextA(page, IDC_BUFFER, b, sizeof b);
    GetDlgItemTextA(page, IDC_STATE, s, sizeof s);
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (ok) return;
    failed++;
    printf("      the page: Send cycle \"%s\"%s, Buffer \"%s\"%s, \"%s\"; its message: \"%s\"; eta-send has %u us and %u us\n",
           c, usable(IDC_CYCLE) ? "" : " (grey)", b, usable(IDC_BUFFER) ? "" : " (grey)", s, said, cycle, buffer);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    char tmp[MAX_PATH];
    GetTempPathA(sizeof tmp, tmp);
    snprintf(dir, sizeof dir, "%seta-tab-%lu", tmp, GetCurrentProcessId());
    CreateDirectoryA(dir, NULL);
    _putenv_s("LOCALAPPDATA", dir);   /* not the eta-send of this PC */
    snprintf(path, sizeof path, "%s\\ETA", dir);
    CreateDirectoryA(path, NULL);
    strcat(path, "\\eta-send.sock");
    CreateThread(NULL, 0, user, NULL, 0, NULL);

    /* as the Sound control panel does */
    HMODULE dll = LoadLibraryA(argc > 1 ? argv[1] : "eta-proppage.dll");
    HRESULT (WINAPI *get)(REFCLSID, REFIID, void **) = dll ? (HRESULT (WINAPI *)(REFCLSID, REFIID, void **))(void (*)(void))GetProcAddress(dll, "DllGetClassObject") : NULL;
    IClassFactory *f;
    IShellPropSheetExt *ext;
    HPROPSHEETPAGE h = NULL;
    struct { LPARAM AddPageParam; LPWSTR id; void *fx; } params = { (LPARAM)&h, NULL, NULL };
    if (!get || get(&CLSID_EtaPage, &IID_IClassFactory, (void **)&f) || IClassFactory_CreateInstance(f, NULL, &IID_IShellPropSheetExt, (void **)&ext) ||
        IShellPropSheetExt_AddPages(ext, take, (LPARAM)&params) || !h) die("no page from eta-proppage.dll");
    PROPSHEETHEADERW ps = { .dwSize = sizeof ps, .dwFlags = PSH_MODELESS, .pszCaption = L"tab-check", .nPages = 1, .phpage = &h };
    sheet = (HWND)PropertySheetW(&ps);
    if (!sheet || sheet == (HWND)-1 || !(page = PropSheet_GetCurrentPageHwnd(sheet))) die("can't show the page");
    check(!usable(IDC_CYCLE) && !usable(IDC_BUFFER), "eta-send isn't running: both boxes are grey");

    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
    SOCKET l = socket(AF_UNIX, SOCK_STREAM, 0);
    if (l == INVALID_SOCKET || bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 8)) die("no socket for the pretend eta-send");
    publish();
    CreateThread(NULL, 0, eta_send, (void *)(uintptr_t)l, 0, NULL);
    SendMessageA(page, WM_COMMAND, MAKEWPARAM(IDC_REFRESH, BN_CLICKED), (LPARAM)GetDlgItem(page, IDC_REFRESH));
    check(usable(IDC_BUFFER), "it has started, Refresh: Buffer can be used");
    check(usable(IDC_CYCLE), "and Send cycle");

    choose(IDC_CYCLE, "4000 ");
    choose(IDC_BUFFER, "200 ms");
    bool took = apply();
    for (int t = 0; t < 40 && (cycle != 4000 || buffer != 200000); t++) Sleep(50);
    check(took && cycle == 4000 && buffer == 200000 && !said[0], "a longer send cycle with a larger buffer, Apply: eta-send has both");

    refuses = true;
    choose(IDC_BUFFER, "100 ms");
    check(!apply() && strstr(said, "refused"), "the receiver refuses a buffer: the page says so and stays");
    refuses = false;
    check(apply() && buffer == 100000, "Apply again, and it takes it: it was asked again");

    DestroyWindow(sheet);
    DeleteFileA(path);
    *strrchr(path, '\\') = 0;
    RemoveDirectoryA(path);
    RemoveDirectoryA(dir);
    printf("tab-check: %s\n", failed ? "FAILED" : "ok");
    ExitProcess(failed != 0);
}
