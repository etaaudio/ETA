/* The real ETA Player on Windows, in a folder of its own, for what only shows with a window, a menu or a message box: quick clicks, the position line, the keys, and closing it while Tidy Up
 * moves files. It presses what a screen reader finds. eta-send and ETA Meta are stand-ins, both in here: no sound, no network, no receiver. It waits for what should happen, up to 8 s each.
 *     player_test.exe <eta-player.exe>, while no other ETA Player runs. SPDX-License-Identifier: MIT */
#define COBJMACROS
#include <winsock2.h>
#include <afunix.h>
#include <windows.h>
#include <winioctl.h>
#include <oleacc.h>
#include <fcntl.h>
#include <io.h>
#include <locale.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAIN L"ETAPlayer"
#define MENU L"EtaGlass"
#define TIDY L"EtaTidy"
#define UNTIL(c) ({ ULONGLONG to_ = GetTickCount64() + 8000; bool is_; while (!(is_ = (c)) && GetTickCount64() < to_) Sleep(20); is_; })
static char dir[MAX_PATH], heard[400][8000], player[500] = "null", asks[100] = "", ode[400] = "", state[20] = "STREAMING";   /* heard: the commands; player, asks and ode: what plays, who wants to pair, and the receiver's other system, for the status */
static volatile LONG nheard;
static SRWLOCK lock = SRWLOCK_INIT;
static PROCESS_INFORMATION it;
static int bad;

/* ---- the stand-ins ---- */

/* The status stays as it was, whatever is asked: as in the second before the next one. But crossfeed and dither are as asked:
 * the player believes its own question for 2 s only, and a slow computer needs longer between two double-clicks. */
static DWORD WINAPI eta_send(void *l)
{
    static char q[8000], a[2000], dither[20] = "auto";
    bool feed = false;
    for (;;) {
        SOCKET s = accept((SOCKET)l, NULL, NULL);
        int n = 0, k;
        while (n < (int)sizeof q - 1 && (k = recv(s, q + n, (int)sizeof q - 1 - n, 0)) > 0 && q[(n += k) - 1] != '\n') {}
        q[n ? n - 1 : 0] = 0;
        AcquireSRWLockExclusive(&lock);
        if (!strcmp(q, "status")) snprintf(a, sizeof a, "{\"ok\":true,\"state\":\"%s\",\"paired\":true,\"receiver\":\"Alpha\",\"dac\":\"One\",\"peer_id\":\"aa\",\"buffer_ms\":50,\"buffer_min_ms\":1.5,\"cycle_setting_us\":500,"
            "\"dither\":\"%s\",\"dsd\":\"auto\",\"crossfeed\":\"%s\",\"sender_mode\":\"normal\",\"group\":null,\"rx_waiting\":[%s],%s\"player\":%s}\n", state, dither, feed ? "6.0 700 280" : "off", asks, ode, player);
        else if (!strcmp(q, "peers")) strcpy(a, "{\"ok\":true,\"paired\":{\"id\":\"aa\",\"name\":\"Alpha\"},\"group\":[{\"id\":\"aa\",\"name\":\"Alpha\"}],\"seen\":[{\"id\":\"bb\",\"name\":\"Bravo\",\"status\":\"available\"},{\"id\":\"cc\",\"name\":\"Charlie\",\"status\":\"available\"}]}\n");
        else { strcpy(a, "{\"ok\":true}\n"); if (n && nheard < 400) { strcpy(heard[nheard], q); nheard++; }
            if (!strncmp(q, "play feed ", 10)) feed = strcmp(q + 10, "off"); else if (!strncmp(q, "dither ", 7)) snprintf(dither, sizeof dither, "%.19s", q + 7); }
        ReleaseSRWLockExclusive(&lock);
        send(s, a, (int)strlen(a), 0);
        closesocket(s);
    }
    return 0;
}
static int eta_meta(void)   /* a move and an undo go on until they are stopped. The undo puts a song back first */
{
    char l[4000], was[20] = "";
    _setmode(_fileno(stdout), _O_BINARY);
    for (printf("eta-meta\t1\n"); fflush(stdout), fgets(l, sizeof l, stdin); snprintf(was, sizeof was, "%.19s", l)) {
        l[strcspn(l, "\t\r\n")] = 0;
        if (!strcmp(l, "undo")) rename("Music\\away.txt", "Music\\back.wav");
        else if (!strcmp(l, "stop")) printf("%sfailed\t%s\tstopped\n", !strcmp(was, "undo") ? "undone\t1\n" : "", was);
        else if (strcmp(l, "move")) printf("%sdone\t%s\n", !strcmp(l, "dupes") ? "twice\t1\t3\t9000000\t/B\t/A\n" : "", l);
    }
    return 0;
}
static void says(char *what, const char *j) { AcquireSRWLockExclusive(&lock); strcpy(what, j); ReleaseSRWLockExclusive(&lock); }
static void plays(const char *j) { says(player, j); }
static const char *asked(int from, const char *start) { for (int i = from; i < nheard; i++) if (!strncmp(heard[i], start, strlen(start))) return heard[i]; return NULL; }

static const char *last_asked(const char *start) { for (int i = nheard; i--;) if (!strncmp(heard[i], start, strlen(start))) return heard[i]; return ""; }

/* ---- the window ---- */

typedef struct { IAccessible *a; VARIANT c; HWND h; wchar_t name[200]; } thing;
static bool see(const wchar_t *in, const wchar_t *name, thing *t)   /* the last one whose name begins so: a row's own buttons come before the bar's. "=Mix": all of the name, as others begin so. NULL: prints them all */
{
    LONG n = 0;
    t->h = FindWindowW(in, NULL);
    if (!t->h || !IsWindowVisible(t->h) || FAILED(AccessibleObjectFromWindow(t->h, (DWORD)OBJID_CLIENT, &IID_IAccessible, (void **)&t->a))) return false;
    IAccessible_get_accChildCount(t->a, &n);
    for (t->c.vt = VT_I4; n > 0; n--) {
        BSTR s = NULL;
        t->c.lVal = n;
        IAccessible_get_accName(t->a, t->c, &s);
        lstrcpynW(t->name, s ? s : L"", 200);
        SysFreeString(s);
        if (!name) printf("       there is \"%ls\"\n", t->name); else if (t->name[0] && (*name == '=' ? !wcscmp(t->name, name + 1) : !wcsncmp(t->name, name, wcslen(name)))) return true;
    }
    IAccessible_Release(t->a);
    return false;
}
static bool there(const wchar_t *in, const wchar_t *name) { thing t; bool is = see(in, name, &t); if (is) IAccessible_Release(t.a); return is; }
static bool ticked(const wchar_t *in, const wchar_t *name)
{
    thing t;
    VARIANT s = { .vt = VT_EMPTY };
    if (!see(in, name, &t)) return false;
    IAccessible_get_accState(t.a, t.c, &s);
    IAccessible_Release(t.a);
    return s.vt == VT_I4 && (s.lVal & STATE_SYSTEM_CHECKED);
}
static BOOL CALLBACK show(HWND h, LPARAM in)
{
    wchar_t c[60] = L"", t[300] = L"";
    DWORD of;
    GetWindowThreadProcessId(h, &of);
    if (of != it.dwProcessId || !IsWindowVisible(h)) return TRUE;
    GetClassNameW(h, c, 60); GetWindowTextW(h, t, 300);
    printf("       %s%ls \"%ls\"\n", in ? "  " : "window ", c, t);
    if (!in) EnumChildWindows(h, show, 1);
    return TRUE;
}
static bool check(bool ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) { bad++; for (int i = 0; i < nheard; i++) printf("       heard %.150s\n", heard[i]); EnumWindows(show, 0); DWORD how; if (GetExitCodeProcess(it.hProcess, &how) && how != STILL_ACTIVE) printf("       the player ended with %lx\n", how); }
    fflush(stdout);
    return ok;
}
static bool press(const wchar_t *in, const wchar_t *name)
{
    thing t;
    if (!UNTIL(see(in, name, &t))) { printf("     no \"%ls\" in %ls\n", name, in); see(in, NULL, &t); return check(false, "the window has what the test presses"); }
    IAccessible_accDoDefaultAction(t.a, t.c);
    IAccessible_Release(t.a);
    return true;
}
static void mouse(UINT msg, const wchar_t *name, double along)   /* on something of the large window */
{
    thing t;
    LONG x, y, w, h;
    if (!UNTIL(see(MAIN, name, &t))) return;
    IAccessible_accLocation(t.a, &x, &y, &w, &h, t.c);
    IAccessible_Release(t.a);
    POINT p = { x + (LONG)(w * along), y + h / 2 };
    if (msg != WM_MOUSEWHEEL) ScreenToClient(t.h, &p);
    PostMessageW(t.h, msg, msg == WM_MOUSEWHEEL ? MAKEWPARAM(0, -20 * WHEEL_DELTA) : 0, MAKELPARAM(p.x, p.y));
}
static void twice_slowly_at(LONG x, LONG y)   /* a double-click of a hand: the window is drawn anew between the two */
{
    HWND h = FindWindowW(MAIN, NULL);
    PostMessageW(h, WM_LBUTTONDOWN, 0, MAKELPARAM(x, y)); PostMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y)); Sleep(250);
    PostMessageW(h, WM_LBUTTONDBLCLK, 0, MAKELPARAM(x, y)); PostMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
}
static void twice_on(const wchar_t *name)   /* a double-click, all of it at once: the player waits only a moment for the second one */
{
    thing t;
    LONG x, y, w, h;
    if (!UNTIL(see(MAIN, name, &t))) return;
    IAccessible_accLocation(t.a, &x, &y, &w, &h, t.c);
    IAccessible_Release(t.a);
    POINT p = { x + w / 2, y + h / 2 };
    ScreenToClient(t.h, &p);
    static const UINT ALL[] = { WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_LBUTTONUP };
    for (int i = 0; i < 4; i++) PostMessageW(t.h, ALL[i], 0, MAKELPARAM(p.x, p.y));
}
static void key(WPARAM k) { PostMessageW(FindWindowW(MAIN, NULL), WM_KEYDOWN, k, 1); }
static HWND box(void)   /* the player's message box */
{
    DWORD of;
    for (HWND h = NULL; (h = FindWindowExW(NULL, h, L"#32770", NULL));) if (GetWindowThreadProcessId(h, &of) && of == it.dwProcessId && IsWindowVisible(h)) return h;
    return NULL;
}
static void answer(int id) { HWND h = box(); PostMessageW(h, WM_COMMAND, (WPARAM)id, 0); UNTIL(box() != h); }
static bool runs(void) { return WaitForSingleObject(it.hProcess, 0) == WAIT_TIMEOUT; }
static bool library_has(const char *name)
{
    static char all[100000];
    FILE *f = fopen("ETA\\library.txt", "rb");
    all[f ? fread(all, 1, sizeof all - 1, f) : 0] = 0;
    if (f) fclose(f);
    return strstr(all, name) != NULL;
}

static void library_line(const char *name)   /* what it has of a song */
{
    char l[4000];
    FILE *f = fopen("ETA\\library.txt", "rb");
    while (f && fgets(l, sizeof l, f)) if (strstr(l, name)) printf("       %s", l);
    if (f) fclose(f);
}

/* ---- what is tried ---- */

static void at_start(void)
{
    check(UNTIL(library_has("Song 9.wav")), "the library reads its folder, which nobody had time for before");
    bool wma = check(UNTIL(library_has("\tWMA\t44100\t0\t2\t")), "a WMA has the format Windows knows");
    if (!check(UNTIL(library_has("Lattice\tOdalys\tEmber\t")), "and its tags") || !wma) library_line("tagged.wma");
    check(UNTIL(access("ETA\\decoded\\0.wav.1.tmp", 0)), "half a decoded song from before is gone");
}
static void close_settings(void)   /* on GitHub's computers the press is lost now and then, and nobody knows why yet: the log says when */
{
    for (int i = 0; i < 3; i++) {
        press(MAIN, L"Close the settings");
        for (int k = 0; k < 100; k++) { if (there(MAIN, L"Receiver")) return; Sleep(20); }
        printf("     the settings are still open after \"Close the settings\", time %d\n", i + 1);
    }
    check(false, "the settings close");
}
static void receiver(void)
{
    int from = nheard;
    says(asks, "{\"id\":\"dd\",\"name\":\"Delta\"}");
    press(MAIN, L"Receiver"); press(MAIN, L"Allow Delta"); UNTIL(asked(from, "rx pair dd"));   /* the status goes on listing it, as when the receiver is slow */
    check(UNTIL(!there(MAIN, L"Allow Delta")), "a computer that was allowed to pair doesn't go on asking");
    says(asks, "");
    press(MAIN, L"Play To"); press(MAIN, L"Play To");
    bool opens = UNTIL(there(MENU, L"Alpha"));
    Sleep(300);   /* a second one would be there by now */
    PostMessageW(FindWindowW(MENU, NULL), WM_CLOSE, 0, 0);
    check(opens && UNTIL(!FindWindowW(MENU, NULL)), "two clicks on a slow list open one menu");
    close_settings();
}
static void press_in_box(int id) { HWND h = box(); PostMessageW(h, WM_USER + 102, (WPARAM)id, 0); UNTIL(box() != h); }   /* TDM_CLICK_BUTTON */
#define BETA "\"rx_system\":\"beta-os\",\"rx_version\":\"2.5.0\",\"rx_no_way_back\":true,\"update\":null,"
static void switch_to_ode(void)
{
    #define ODE L"Switch to ODE"
    says(ode, BETA "\"rx_other\":\"\",\"switch\":null,");
    press(MAIN, L"Receiver"); UNTIL(there(MAIN, L"Close the settings")); Sleep(1500);   /* the status was read since */
    check(!there(MAIN, ODE), "no Switch to ODE without ODE on the card");
    says(ode, BETA "\"rx_other\":\"ode-os\",\"switch\":null,");
    int from = nheard;
    press(MAIN, ODE);
    check(UNTIL(box()), "Switch to ODE asks first");
    press_in_box(IDCANCEL); Sleep(300);
    check(!asked(from, "rx switch"), "Not Now: nothing is asked of the receiver");
    press(MAIN, ODE); UNTIL(box()); press_in_box(100);
    check(UNTIL(asked(from, "rx switch ode-os")), "Switch to ODE: eta-send is told");
    says(ode, BETA "\"rx_other\":\"ode-os\",\"switch\":{\"state\":\"restarting\",\"system\":\"ode-os\",\"error\":null},");
    Sleep(2500);   /* longer than the button is away after a click by itself */
    check(!there(MAIN, ODE), "it isn't offered again while the Pi restarts");
    says(ode, BETA "\"rx_other\":\"ode-os\",\"switch\":{\"state\":\"failed\",\"system\":\"ode-os\",\"error\":\"ODE didn't start. \316\262ETA OS is running again.\"},");
    check(UNTIL(there(MAIN, ODE)), "but again when \316\262ETA OS is back");
    says(ode, "");
    UNTIL(!there(MAIN, ODE));
    close_settings();
}
static bool dark(void) { thing t; if (!see(MAIN, L"DSP", &t)) return false; IAccessible_Release(t.a); return !wcscmp(t.name, L"DSP"); }   /* lit, its name says more */
static void quick_clicks(void)
{
    press(MAIN, L"Receiver"); press(MAIN, L"Details for Experts");
    for (int i = 0; i < 50 && !there(MAIN, L"Charlie"); i++) { mouse(WM_MOUSEWHEEL, L"Close the settings", 0.5); Sleep(50); }
    int from = nheard;
    press(MAIN, L"Bravo"); UNTIL(asked(from, "group aa,bb"));
    press(MAIN, L"Charlie");
    check(UNTIL(asked(from, "group aa,bb,cc")), "two receivers clicked one after the other both play");

    from = nheard;
    twice_on(L"DSP"); UNTIL(asked(from, "dither on") && there(MAIN, L"DSP. The sound modes are on"));
    twice_on(L"DSP");
    check(UNTIL(asked(from, "dither off") && asked(from, "dsd auto") && asked(from, "play feed off")), "the sound modes switched on with a double-click on DSP, and off again at once, are off");
    Sleep(500);
    check(!FindWindowW(MENU, NULL), "a double-click doesn't open crossfeed's window");
    mouse(WM_LBUTTONDOWN, L"DSP", 0.5); mouse(WM_LBUTTONUP, L"DSP", 0.5);
    check(UNTIL(there(MENU, L"Medium")), "a click on DSP does");
    check(UNTIL(there(MENU, L"All")) && !ticked(MENU, L"All"), "its switch All is off while the sound modes are");
    from = nheard;
    press(MENU, L"All");
    check(UNTIL(asked(from, "dither on") && asked(from, "play feed ") && ticked(MENU, L"All") && there(MAIN, L"DSP. The sound modes are on")), "All switches the sound modes on, as a double-click on DSP does");
    from = nheard;
    press(MENU, L"All");
    check(UNTIL(asked(from, "dither off") && asked(from, "dsd auto") && asked(from, "play feed off") && !ticked(MENU, L"All") && dark()), "and off again, with the button dark: all of it is asked for, also what the status says is off");
    from = nheard;
    press(MENU, L"All"); press(MENU, L"All");
    UNTIL(asked(from, "dither off") && asked(from, "play feed off")); Sleep(500);
    check(!strcmp(last_asked("dither "), "dither off") && !strcmp(last_asked("play feed "), "play feed off") && !strcmp(last_asked("dsd "), "dsd auto") && dark(), "on, then off at once, ends as off");
    static const struct { const wchar_t *mode; const char *says; } MODES[] = { { L"Low", "play feed 9.500 700 280" }, { L"Strong", "play feed 4.500 700 280" }, { L"Custom", "play feed 4.500 700 280" }, { L"Resistor", "play feed 6.021 0 0" }, { L"Low", "play feed 9.500 700 280" } };
    for (int i = 0; i < 5; i++) {
        char what[80];
        from = nheard;
        press(MENU, MODES[i].mode);
        snprintf(what, sizeof what, "crossfeed's mode %ls: %s", MODES[i].mode, MODES[i].says);
        check(UNTIL(asked(from, MODES[i].says)), what);
    }
    check(UNTIL(ticked(MENU, L"All")), "crossfeed switched on by itself switches All on");
    thing t;
    LONG x, y, w, h;
    from = nheard;
    if (!check(UNTIL(see(MENU, L"Amount", &t)), "a preset has its sliders")) return;
    IAccessible_accLocation(t.a, &x, &y, &w, &h, t.c);
    IAccessible_Release(t.a);
    POINT p = { x + 1, y + h / 2 };
    ScreenToClient(t.h, &p);
    PostMessageW(t.h, WM_LBUTTONDOWN, 0, MAKELPARAM(p.x, p.y)); PostMessageW(t.h, WM_LBUTTONUP, 0, MAKELPARAM(p.x, p.y));
    check(UNTIL(asked(from, "play feed 15.000 700 280")), "Amount all to the left is the least crossfeed");
    press(MENU, L"Low"); UNTIL(asked(from, "play feed 9.500 700 280"));
    from = nheard;
    press(MENU, L"Custom");
    check(UNTIL(asked(from, "play feed 15.000 700 280")), "which made it Custom, and that keeps its values while another mode is chosen");
    press(MENU, L"Off");
    check(UNTIL(asked(from, "play feed off") && !there(MENU, L"Amount")), "off, crossfeed has nothing to set");
    check(UNTIL(!ticked(MENU, L"All")), "and All is off with it");
    PostMessageW(FindWindowW(MENU, NULL), WM_CLOSE, 0, 0); UNTIL(!FindWindowW(MENU, NULL));
}
static void position_line(void)
{
    plays("{\"state\":\"playing\",\"track\":\"x\",\"index\":3,\"count\":9,\"format\":\"S16\",\"rate\":44100,\"position_s\":100,\"duration_s\":200}");
    UNTIL(there(MAIN, L"Position: 1:40 of 3:20"));
    mouse(WM_LBUTTONDOWN, L"Position", 0.25);
    UNTIL(!there(MAIN, L"Position: 1:40"));
    plays("null");   /* the song ends while the line is held */
    UNTIL(there(MAIN, L"Play") && !there(MAIN, L"Pause"));
    mouse(WM_LBUTTONUP, L"Position", 0.25);
    plays("{\"state\":\"playing\",\"track\":\"y\",\"index\":4,\"count\":9,\"format\":\"S16\",\"rate\":44100,\"position_s\":5,\"duration_s\":300}");
    check(UNTIL(there(MAIN, L"Position: 0:05 of 5:00")), "the position goes on with the next song");
    plays("null");
    UNTIL(there(MAIN, L"Play") && !there(MAIN, L"Pause"));
}
static void keys(void)
{
    int from = nheard;
    thing t;
    mouse(WM_LBUTTONDOWN, L"Song 5", 0.3); mouse(WM_LBUTTONUP, L"Song 5", 0.3);
    key(VK_DOWN); key(VK_RETURN);
    UNTIL(asked(from, "play files"));
    check(asked(from, "play files 5\t"), "the arrow keys go on from the row that was clicked");   /* 0 is the first */
    plays("{\"state\":\"playing\",\"track\":\"Song 2.wav\",\"index\":7,\"count\":8,\"format\":\"S16\",\"rate\":44100,\"position_s\":5,\"duration_s\":300}");
    check(UNTIL(there(MAIN, L"Song 2, playing")), "what another program plays has its own title");
    plays("null");
    press(MAIN, L"Receiver");   /* the click closed it */
    if (!check(UNTIL(see(MAIN, L"Close the settings", &t)), "the settings open")) return;
    IAccessible_accSelect(t.a, SELFLAG_TAKEFOCUS, t.c);
    IAccessible_Release(t.a);
    key(VK_RETURN);
    UNTIL(!there(MAIN, L"Close the settings"));
    from = nheard;
    key(VK_RETURN); press(MAIN, L"Next");
    check(UNTIL(asked(from, "play next")) && !asked(from, "play files"), "Enter plays nothing where a button has just gone");
}
static void put(const char *name, const void *p, size_t n);
static const char LIBRARY[] = "[player]\r\nlibrary=1\r\n";
static bool starts(void) { return CreateProcessA("eta-player.exe", NULL, NULL, NULL, FALSE, 0, NULL, dir, &(STARTUPINFOA){ .cb = sizeof(STARTUPINFOA) }, &it); }
static bool goes_on(int from)   /* the third song, from 1.5 s on */
{
    const char *play = asked(from, "play files 2\t"), *seek = asked(from, "play seek 1.5");
    return play && seek && play < seek;
}
static void last_song(void)
{
    #define PLAYS(state) plays("{\"state\":\"" state "\",\"track\":\"Song 3.wav\",\"index\":2,\"count\":9,\"format\":\"S16\",\"rate\":44100,\"position_s\":1.5,\"duration_s\":2}")
    int from = nheard;
    twice_on(L"Song 4"); UNTIL(asked(from, "play files 3\t"));
    PLAYS("playing"); UNTIL(there(MAIN, L"Song 3, playing"));
    PostMessageW(FindWindowW(MAIN, NULL), WM_APP + 3, 1, WM_RBUTTONUP);   /* on its icon in the notification area */
    check(UNTIL(there(MENU, L"Next: Song 4") && there(MENU, L"Pause")) && there(MENU, L"Song 3") && there(MENU, L"Next: Song 6") && !there(MENU, L"Next: Song 7"), "the icon's panel shows the song and the next three");
    PostMessageW(FindWindowW(MENU, NULL), WM_CLOSE, 0, 0); UNTIL(!FindWindowW(MENU, NULL));
    plays("{\"state\":\"playing\",\"track\":\"Song 9.wav\",\"index\":8,\"count\":9,\"format\":\"S16\",\"rate\":44100,\"position_s\":1.9,\"duration_s\":2}"); UNTIL(there(MAIN, L"Song 9, playing"));
    from = nheard;
    plays("null"); UNTIL(asked(from, "play files 9\t"));
    check(asked(from, "play files 9\t") && !asked(from, "play seek"), "the album is over: Mix goes on with a song of its own, from its start");
    plays("{\"state\":\"playing\",\"track\":\"?\",\"index\":250,\"count\":251,\"format\":\"S16\",\"rate\":44100,\"position_s\":0.5,\"duration_s\":300}"); UNTIL(there(MAIN, L"Position: 0:00 of 5:00"));
    from = nheard;
    twice_on(L"Song 3"); UNTIL(asked(from, "play files 2\t"));
    PLAYS("playing"); UNTIL(there(MAIN, L"Song 3, playing"));
    from = nheard;
    twice_on(L"Song 3"); press(MAIN, L"Next");
    UNTIL(asked(from, "play next")); Sleep(300);   /* a new start would be there by now */
    check(asked(from, "play next") && !asked(from, "play files"), "the song that plays, chosen again, plays on");
    says(state, "READY"); Sleep(2500);   /* another computer took the receiver: the player still says "playing" */
    from = nheard;
    twice_on(L"Song 3");
    check(UNTIL(goes_on(from)), "but if another computer took the receiver, it takes it back, and the song goes on");
    says(state, "STREAMING");
    plays("{\"state\":\"playing\",\"track\":\"Song 8.wav\",\"index\":7,\"count\":9,\"format\":\"S16\",\"rate\":44100,\"position_s\":5,\"duration_s\":200}"); UNTIL(there(MAIN, L"Song 8, playing"));
    from = nheard;
    press(MAIN, L"Next"); press(MAIN, L"Next");
    check(UNTIL(asked(from, "play files 9\t")) && asked(from, "play next"), "Next twice at the last song but one: the last one, and then Mix goes on");
    PLAYS("playing"); from = nheard; twice_on(L"Song 3"); UNTIL(asked(from, "play files 2\t"));
    PLAYS("paused"); UNTIL(there(MAIN, L"Song 3, paused"));
    from = nheard;
    twice_on(L"Song 3");
    check(UNTIL(asked(from, "play resume")) && !asked(from, "play files"), "and goes on if it was paused");
    press(MAIN, L"Stop"); UNTIL(asked(from, "play stop")); plays("null");
    check(UNTIL(there(MAIN, L"Position: 0:01 of 0:02")), "after Stop its place stays in sight");
    from = nheard;
    key(VK_SPACE);
    check(UNTIL(goes_on(from)), "and Play goes on there");
    static char half[44 + 176400];
    FILE *f = fopen("Music\\Song 3.wav", "rb");
    if (f) { fread(half, 1, 44, f); fclose(f); }
    memcpy(half + 4, "\x34\xB1\2", 4); memcpy(half + 40, "\x10\xB1\2", 4);
    put("Music\\Song 3.wav", half, sizeof half);
    from = nheard;
    key(VK_SPACE); UNTIL(asked(from, "play files 2\t")); Sleep(300);
    check(asked(from, "play files 2\t") && !asked(from, "play seek"), "but from its start if the file got shorter than that meanwhile");
    CopyFileA("Music\\Song 1.wav", "Music\\Song 3.wav", FALSE);
    from = nheard;
    twice_on(L"Song 4"); UNTIL(asked(from, "play files 3\t")); press(MAIN, L"Next"); UNTIL(asked(from, "play files 4\t"));
    Sleep(300);
    check(asked(from, "play files 3\t") && asked(from, "play files 4\t") && !asked(from, "play seek"), "another song starts at its beginning, and so does the one after it with Next, though the first isn't there yet");
}
/* The listening log, and the library for the suggestions add-on. The songs are 2 s long, so one counts after a second. */
static bool file_says(const char *name, const char *what)
{
    static char b[1 << 16];
    FILE *f = fopen(name, "rb");
    b[f ? fread(b, 1, sizeof b - 1, f) : 0] = 0;
    if (f) fclose(f);
    return strstr(b, what) != NULL;
}
static void hears(int n)
{
    char t[300];
    int from = nheard;
    wchar_t w[40];
    swprintf(w, 40, L"Song %d", n); twice_on(w); UNTIL(asked(from, "play files"));
    for (int i = 1; i < 4; i++) {
        snprintf(t, sizeof t, "{\"state\":\"playing\",\"track\":\"Song %d.wav\",\"index\":%d,\"count\":9,\"format\":\"S16\",\"rate\":44100,\"position_s\":%.1f,\"duration_s\":2}", n, n - 1, 0.6 * i);
        plays(t); swprintf(w, 40, L"Song %d, playing", n); UNTIL(there(MAIN, w)); Sleep(1200);
    }
    plays("null"); UNTIL(!there(MAIN, w));
}
static void listening_log(void)
{
    static const char LOG[] = "ETA\\listening.jsonl";
    remove(LOG);
    hears(7);
    check(UNTIL(file_says(LOG, "\"title\":\"Song 7\"")), "a song that was heard is in the listening log");
    press(MAIN, L"More"); press(MENU, L"Pause"); UNTIL(!there(MENU, L"Pause"));
    hears(6);
    check(!file_says(LOG, "\"title\":\"Song 6\"") && file_says(LOG, "\"title\":\"Song 7\""), "paused, it records nothing and keeps what it has");
    press(MAIN, L"More"); press(MENU, L"Pause"); UNTIL(!there(MENU, L"Pause"));
    press(MAIN, L"More"); press(MENU, L"Clear"); if (UNTIL(box())) answer(IDOK);
    check(UNTIL(GetFileAttributesA(LOG) == INVALID_FILE_ATTRIBUTES), "Clear deletes it");
    check(UNTIL(file_says("ETA\\library.json", "Song 7.wav\"")), "the library is there for the suggestions add-on");
}
static void small_player(void)
{
    PROCESS_INFORMATION again;
    press(MAIN, L"Small Player"); UNTIL(!IsWindowVisible(FindWindowW(MAIN, NULL)));
    bool ends = CreateProcessA("eta-player.exe", NULL, NULL, NULL, FALSE, 0, NULL, dir, &(STARTUPINFOA){ .cb = sizeof(STARTUPINFOA) }, &again) && !WaitForSingleObject(again.hProcess, 8000);
    Sleep(300);
    check(ends && !IsWindowVisible(FindWindowW(MAIN, NULL)), "started again, the small player stays the only window");
    PostMessageW(FindWindowW(L"EtaSmallPlayer", NULL), WM_CLOSE, 0, 0); UNTIL(IsWindowVisible(FindWindowW(MAIN, NULL)));
}
static bool some_away(void)   /* as the menu has it */
{
    press(MAIN, L"More"); UNTIL(there(MENU, L"Remove from Library"));
    bool is = there(MENU, L"Can't Be Read Now");
    PostMessageW(FindWindowW(MENU, NULL), WM_CLOSE, 0, 0); UNTIL(!FindWindowW(MENU, NULL));
    return is;
}
static void look(void) { press(MAIN, L"More"); press(MENU, L"Look for Changed Files"); }
static void folders(void)
{
    press(MAIN, L"Album");   /* from the open album to the covers */
    UNTIL(library_has("\t2\t-1\t0\n"));   /* it has looked for their keys too: nothing else is new afterwards */
    UNTIL(!rename("Music", "Away")); look();
    bool away = UNTIL(some_away());
    UNTIL(!rename("Away", "Music")); look();
    check(away && UNTIL(!some_away()), "a folder that is back can be read");
}
static bool searching(void) { HWND e = FindWindowExW(FindWindowW(MAIN, NULL), NULL, L"Edit", NULL); return e && IsWindowVisible(e); }
static void search_closes(void)
{
    press(MAIN, L"Search your music");
    bool open = UNTIL(searching());
    RECT r;
    HWND h = FindWindowW(MAIN, NULL);
    GetClientRect(h, &r);
    PostMessageW(h, WM_LBUTTONDOWN, 0, MAKELPARAM(12, r.bottom / 2)); PostMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(12, r.bottom / 2));
    check(open && UNTIL(!searching()), "a click beside the open search closes it, also in the library");
}
static void kept_running(void)   /* "Keep in Notification Area" is this entry */
{
    static const wchar_t KEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", VALUE[] = L"ETA Player";
    HWND h = FindWindowW(MAIN, NULL);
    int from = nheard;
    if (!RegGetValueW(HKEY_CURRENT_USER, KEY, VALUE, RRF_RT_REG_SZ, NULL, NULL, NULL)) { puts("NOT TRIED: this PC's own ETA Player is kept in the notification area"); return; }
    RegSetKeyValueW(HKEY_CURRENT_USER, KEY, VALUE, REG_SZ, L"", sizeof(wchar_t));
    PostMessageW(h, WM_CLOSE, 0, 0);
    bool hides = UNTIL(!IsWindowVisible(h));
    Sleep(300);   /* a stop would be there by now */
    RegDeleteKeyValueW(HKEY_CURRENT_USER, KEY, VALUE);
    check(hides && runs() && !asked(from, "play stop"), "kept in the notification area, closing hides the window and the music goes on");
    ShowWindow(h, SW_SHOW);
}
static void tidy_up(void)
{
    press(MAIN, L"More"); press(MENU, L"Tidy Up Library");
    press(TIDY, L"Undo Last Move"); UNTIL(box()); answer(IDOK);
    UNTIL(!access("Music\\back.wav", 0));
    press(TIDY, L"Stop");
    check(UNTIL(library_has("back.wav")), "the library learns of an undo that was stopped");

    press(TIDY, L"Start"); press(TIDY, L"Move"); UNTIL(there(TIDY, L"Stop"));
    HWND h = FindWindowW(MAIN, NULL);
    PostMessageW(h, WM_CLOSE, 0, 0);
    if (!check(UNTIL(box() || !runs()) && runs(), "ETA Player asks before it closes while files are moved")) return;
    answer(IDCANCEL);
    check(runs() && there(TIDY, L"Stop"), "Cancel: the move goes on");
    PostMessageW(h, WM_CLOSE, 0, 0); UNTIL(box());
    int from = nheard;
    answer(IDOK);
    check(UNTIL(!runs()), "OK: it closes");
    check(asked(from, "play stop"), "and the music on a receiver stops");
}
static void once_more(void)
{
    int from = nheard;
    if (runs()) return;   /* tidy_up has said so */
    if (!check(starts() && UNTIL(there(MAIN, L"Position: 0:01 of 0:02")), "started again, it has the last song and its place")) return;
    press(MAIN, L"=Mix");   /* it opens with the covers */
    key(VK_SPACE);
    check(UNTIL(goes_on(from)), "and Play goes on there too");
}

/* A song on its way: its file can't be opened by others while `h` is open, so ETA Player's thread that starts it waits there. */
static HANDLE slow(const char *name)
{
    static OVERLAPPED o;
    HANDLE h = INVALID_HANDLE_VALUE;
    DWORD k;
    memset(&o, 0, sizeof o);
    bool ok = UNTIL((h = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL)) != INVALID_HANDLE_VALUE
        && ((!DeviceIoControl(h, FSCTL_REQUEST_BATCH_OPLOCK, NULL, 0, NULL, 0, &k, &o) && GetLastError() == ERROR_IO_PENDING) || (CloseHandle(h), false)));   /* not while the library reads it */
    check(ok, "the test can make a song slow to load");
    return h;
}
static int becomes(int from)   /* of the queue that came since: 0 none or stopped, 1 plays, 2 waits. As eta-send's player.c does it */
{
    int is = 0;
    for (int i = from; i < nheard; i++) {
        const char *q = heard[i];
        if (!strncmp(q, "play files ", 11)) is = 1;
        else if (!strcmp(q, "play stop")) is = 0;
        else if (is) is = !strcmp(q, "play pause") ? 2 : !strcmp(q, "play toggle") ? 3 - is : !strcmp(q, "play resume") || !strncmp(q, "play seek ", 10) ? 1 : is;
    }
    return is;
}
static void pause_while_it_loads(void)
{
    twice_on(L"Song 3"); PLAYS("playing"); UNTIL(there(MAIN, L"Song 3, playing"));   /* its place is kept, and Play reads the file for it */
    plays("{\"state\":\"playing\",\"track\":\"Elsewhere.flac\",\"index\":250,\"count\":251,\"format\":\"S16\",\"rate\":44100,\"position_s\":5,\"duration_s\":300}");
    if (!check(UNTIL(!there(MAIN, L"Song 3, playing") && there(MAIN, L"Pause")), "another song plays")) return;

    int from = nheard;
    HANDLE h = slow("Music\\Song 3.wav");
    twice_on(L"Song 3"); press(MAIN, L"Pause"); UNTIL(asked(from, "play "));
    check(!asked(from, "play files"), "the song is still on its way");
    CloseHandle(h);
    UNTIL(asked(from, "play seek")); Sleep(500);
    check(becomes(from) == 2, "Pause while a song loads: it waits, paused");

    UNTIL(there(MAIN, L"Pause"));
    from = nheard; h = slow("Music\\Song 3.wav");
    twice_on(L"Song 3"); press(MAIN, L"Pause"); press(MAIN, L"Play");
    Sleep(300); CloseHandle(h);
    UNTIL(asked(from, "play seek")); Sleep(500);
    check(becomes(from) == 1, "Pause and then Play while it loads: it plays");

    UNTIL(there(MAIN, L"Pause"));
    from = nheard; h = slow("Music\\Song 3.wav");
    twice_on(L"Song 3"); press(MAIN, L"Pause"); twice_on(L"Song 4"); UNTIL(asked(from, "play files 3\t"));
    CloseHandle(h); Sleep(500);
    check(becomes(from) == 1 && !asked(from, "play files 2\t"), "another song chosen after Pause plays");

    UNTIL(there(MAIN, L"Pause"));
    from = nheard; h = slow("Music\\Song 3.wav");
    twice_on(L"Song 3"); press(MAIN, L"Pause"); press(MAIN, L"Stop"); UNTIL(asked(from, "play stop"));
    plays("null"); CloseHandle(h); Sleep(500);
    check(!asked(from, "play files") && UNTIL(!there(MAIN, L"Pause")), "Stop after Pause stops");
}
static bool box_says(const wchar_t *what);
static bool box_says(const wchar_t *what) { wchar_t t[600] = L""; HWND h = box(); if (h) GetDlgItemTextW(h, 0xFFFF, t, 600); return wcsstr(t, what) != NULL; }
static void box_ok(void) { HWND h = box(); if (h) answer(GetDlgCtrlID(FindWindowExW(h, NULL, L"Button", NULL))); }   /* the only button of a box isn't always IDOK */
static void close_player(void) { TerminateProcess(it.hProcess, 0); WaitForSingleObject(it.hProcess, 5000); UNTIL(!FindWindowW(MAIN, NULL)); }
/* This PC's output, one that isn't there: a song that starts on it ends with another box, "The output isn't connected" or as Windows says it. */
static void full_volume(void)
{
    #define WARNS UNTIL(box_says(L"full volume"))
    #define TRIED (UNTIL(box()) && !box_says(L"full volume"))
    static const char INI[] = "[player]\r\nlibrary=1\r\noutput=none\r\nconvert=1\r\nvolume=20\r\n";
    close_player();
    put("ETA\\player.ini", INI, sizeof INI - 1);
    if (!check(starts() && UNTIL(there(MAIN, L"Output.")), "it opens with this PC's output")) return;
    press(MAIN, L"Output.");
    press(MAIN, L"Convert when needed");
    check(WARNS, "Convert When Needed off, the volume at 20 % and nothing playing: the user is warned of full volume");
    box_ok();
    key(VK_SPACE);
    check(TRIED, "and then Play plays");
    box_ok();
    press(MAIN, L"Convert when needed"); Sleep(300);
    press(MAIN, L"Convert when needed");   /* the second process still runs, with nothing to play */
    check(WARNS, "off once more after the last song: warned again");
    close_player();   /* a crash before the answer */
    if (!check(starts() && UNTIL(there(MAIN, L"Output.")), "it opens again")) return;
    key(VK_SPACE);
    check(WARNS, "after a crash, Play warns first");
    box_ok();
    Sleep(2500);
    check(!box(), "and starts nothing by itself");
    key(VK_SPACE);
    check(TRIED, "the next Play plays");
    box_ok();

    press(MAIN, L"Output."); press(MAIN, L"Convert when needed"); Sleep(300);
    HANDLE h = slow("Music\\Song 3.wav");   /* the last song, from its place */
    key(VK_SPACE); Sleep(300);
    press(MAIN, L"Convert when needed");
    check(WARNS, "off while a song loads: warned");
    box_ok();
    CloseHandle(h); Sleep(2500);
    check(!box(), "and that song doesn't start by itself");
    key(VK_SPACE);
    check(TRIED, "but with Play");
    box_ok();
}

/* This PC's own outputs: the second process, on one that isn't there. What becomes of a DSD song, player.c says before the device is opened. */
static char all[20000];
static const char *said(const char *what)
{
    FILE *f = fopen("said.txt", "rb");
    all[f ? fread(all, 1, sizeof all - 1, f) : 0] = 0;
    if (f) fclose(f);
    return strstr(all, what);
}
static int answers(void) { int n = 0; for (const char *c = said("{\"ok\":"); c; c = strstr(c + 1, "{\"ok\":")) n++; return n; }
static bool told(HANDLE to, const char *cmd) { DWORD k; int n = answers(); return WriteFile(to, cmd, (DWORD)strlen(cmd), &k, NULL) && UNTIL(answers() > n); }   /* one at a time, as the window does */
static void dsd_song(const char *const set[3], const char *becomes, const char *never, const char *what)
{
    SECURITY_ATTRIBUTES mine = { sizeof mine, NULL, TRUE };
    HANDLE in, to, out = CreateFileA("said.txt", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &mine, CREATE_ALWAYS, 0, NULL);
    PROCESS_INFORMATION p;
    char play[MAX_PATH + 40], cmd[] = "eta-player.exe --play-here none";
    if (out == INVALID_HANDLE_VALUE || !CreatePipe(&in, &to, &mine, 0)) { check(false, what); return; }
    SetHandleInformation(to, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOA s = { .cb = sizeof s, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in, .hStdOutput = out, .hStdError = out };
    bool ok = CreateProcessA("eta-player.exe", cmd, NULL, NULL, TRUE, 0, NULL, dir, &s, &p);
    CloseHandle(in); CloseHandle(out);
    if (!ok) { CloseHandle(to); check(false, what); return; }
    for (int i = 0; i < 3 && set[i]; i++) ok = ok && told(to, set[i]);
    snprintf(play, sizeof play, "play files 0\t%s\\Music\\d.dsf\n", dir);
    ok = ok && told(to, play) && UNTIL(told(to, "status\n") && said(becomes)) && !said(never);
    CloseHandle(to);   /* its input ends, and so does it */
    if (WaitForSingleObject(p.hProcess, 5000) != WAIT_OBJECT_0) TerminateProcess(p.hProcess, 1);
    CloseHandle(p.hThread); CloseHandle(p.hProcess);
    if (!check(ok, what)) { said(""); printf("       said %.1500s\n", all); }
}
static void dsd_here(void)
{
    enum { BLOCKS = 4 };
    static unsigned char d[92 + BLOCKS * 8192] = "DSD \x1C\0\0\0\0\0\0\0" "\x5C\x80\0\0\0\0\0\0" "\0\0\0\0\0\0\0\0" "fmt \x34\0\0\0\0\0\0\0" "\1\0\0\0\0\0\0\0\2\0\0\0\2\0\0\0"
        "\0\x11\x2B\0\1\0\0\0" "\0\0\2\0\0\0\0\0" "\0\x10\0\0\0\0\0\0" "data\x0C\x80\0\0\0\0\0\0";   /* DSD64, of silence */
    memset(d + 92, 0x69, sizeof d - 92);
    put("Music\\d.dsf", d, sizeof d);
    static const char PCM[] = "2822400 Hz made into PCM, with dither", DOP[] = "sending DoP", SKIP[] = "This DSD song was skipped. To play it, turn on Convert When Needed";
    dsd_song((const char *[3]){ "play convert on\n" }, PCM, DOP, "a DSD song on this PC's output is made into PCM, with dither");
    dsd_song((const char *[3]){ "play convert on\n", "play dsd dop\n" }, DOP, PCM, "as DoP if the user chose it");
    dsd_song((const char *[3]){ "play convert on\n", "play only 64\n" }, DOP, PCM, "or chose DSD for every song");
    dsd_song((const char *[3]){ "play convert on\n", "play dsd dop\n", "play volume 50\n" }, PCM, DOP, "but turned down, as PCM");
    dsd_song((const char *[3]){ "play convert on\n", "play dsd dop\n", "play only 48000\n" }, PCM, DOP, "and as PCM where only 48 kHz is to go");
    dsd_song((const char *[3]){ "play convert on\n", "play dsd dop\n", "play dsd auto\n" }, PCM, DOP, "and as PCM once DoP is chosen no more");
    dsd_song((const char *[3]){ "play dsd dop\n" }, DOP, SKIP, "DoP needs no converting");
    dsd_song((const char *[3]){ NULL }, SKIP, DOP, "without either it is skipped, and that is said");
    remove("Music\\d.dsf"); remove("said.txt");
}

/* DSP switched off for one of this PC's outputs (ETA#275): the ETA Filter with it, which is on here, and it stays so when ETA Player starts again. */
static bool starts_in_mix(void) { if (!starts()) return false; UNTIL(there(MAIN, L"=Mix")); press(MAIN, L"=Mix"); return true; }   /* it opens with the covers, at the last song's album */
static bool opens(void) { return starts_in_mix() && (UNTIL(there(MAIN, L"Song 1")) || UNTIL(there(MAIN, L"Song 1"))); }
static void ends(void) { TerminateProcess(it.hProcess, 0); WaitForSingleObject(it.hProcess, 5000); CloseHandle(it.hThread); CloseHandle(it.hProcess); }
static void off_stays(void)
{
    char ini[MAX_PATH + 40];
    snprintf(ini, sizeof ini, "%s\\ETA\\player.ini", dir);
    ends();
    WritePrivateProfileStringA("player", "output", "none", ini); WritePrivateProfileStringA("player", "filter none", "1", ini); WritePrivateProfileStringA("player", "crossfeed none", "-2", ini); WritePrivateProfileStringA("player", "rate none", "96000", ini);
    check(opens() && UNTIL(there(MAIN, L"DSP. The sound modes are on")), "an output's ETA Filter alone lights DSP");
    twice_on(L"DSP");
    check(UNTIL(dark()), "a double-click turns it off");
    ends();
    check(opens() && UNTIL(dark()), "and it is off after a restart");
    twice_on(L"DSP");
    check(UNTIL(there(MAIN, L"DSP. The sound modes are on")) && GetPrivateProfileIntA("player", "filter none", 0, ini) == 1, "on: the ETA Filter is back");
    check(UNTIL(GetPrivateProfileIntA("player", "rate none", 0, ini) == 96000), "and the sample rate");
    twice_on(L"DSP"); check(UNTIL(dark()) && GetPrivateProfileIntA("player", "rate none", 1, ini) == 0, "off again: songs keep their own sample rate");
    twice_on(L"DSP"); check(UNTIL(there(MAIN, L"DSP. The sound modes are on")) && UNTIL(GetPrivateProfileIntA("player", "rate none", 0, ini) == 96000), "and on brings it back every time");
    ends();   /* as it is after an update: the filter is there, and nobody has touched its switch */
    for (const char *const *k = (const char *const[]){ "filter none", "modes filter none", "dsp off none", "rate none", "modes dsd none", NULL }; *k; k++) WritePrivateProfileStringA("player", *k, NULL, ini);
    WritePrivateProfileStringA("player", "crossfeed none", "-2", ini);
    check(opens() && UNTIL(dark()), "an ETA Filter that nobody switched on doesn't light DSP");
    twice_on(L"DSP"); check(UNTIL(there(MAIN, L"DSP. The sound modes are on")) && GetPrivateProfileIntA("player", "filter none", 0, ini) != 1, "a double-click turns the effects on, and not the ETA Filter");
    twice_on(L"DSP"); check(UNTIL(dark()), "off");
    twice_on(L"DSP"); check(UNTIL(there(MAIN, L"DSP. The sound modes are on")) && GetPrivateProfileIntA("player", "filter none", 0, ini) != 1, "nor when it is done again");
}

/* Mix, without the add-on: a list that is there before anything plays, one song at a time for eta-send, and what Next, a song's end and a click teach it. */
static char rows[12][300];   /* the songs' names in the list, as it is saved */
static int nrows, now_at;
static bool read_rows(void)
{
    char l[4000], *v;
    FILE *f = fopen("ETA\\mix.txt", "rb");
    nrows = 0; now_at = -1;
    while (f && nrows < 12 && fgets(l, sizeof l, f)) if ((*l == 'R' || *l == 'N') && l[1] == '\t') {
        int k = 0;
        for (v = strtok(l, "\t"); v && k < 4; v = strtok(NULL, "\t")) k++;
        if (*l == 'N') now_at = nrows;
        const char *name = v && strrchr(v, '\\') ? strrchr(v, '\\') + 1 : "?";
        snprintf(rows[nrows++], 300, "%s", name);
    }
    if (f) fclose(f);
    return nrows > 5;
}
static int songs_in(const char *cmd) { int n = 0; for (; cmd && *cmd; cmd++) n += *cmd == '\t'; return n; }
static void at_place(int index, const char *file, double at, double of)
{
    char t[500], one[40] = "";
    for (int i = nheard; i-- > 0 && !*one && strstr(file, ".wma");) if (!strncmp(heard[i], "play files", 10)) {   /* eta-send has it decoded, and names it by that file */
        const char *d = strstr(heard[i], "\\decoded\\");
        if (d) { snprintf(one, sizeof one, "%.20s", d + 9); file = one; }
        break;
    }
    snprintf(t, sizeof t, "{\"state\":\"playing\",\"track\":\"%s\",\"index\":%d,\"count\":%d,\"format\":\"S16\",\"rate\":44100,\"position_s\":%.1f,\"duration_s\":%.1f}", file, index, index + 1, at, of);
    plays(t); Sleep(1300);
}
static void f_edit(const char *name, const char *what, const char *with_)   /* in every line */
{
    static char b[1 << 16], o[1 << 16];
    FILE *f = fopen(name, "rb");
    b[f ? fread(b, 1, sizeof b - 1, f) : 0] = 0; o[0] = 0;
    if (f) fclose(f);
    char *p = b, *q;
    for (; (q = strstr(p, what)); p = q + strlen(what)) { strncat(o, p, (size_t)(q - p)); strcat(o, with_); }
    strcat(o, p);
    put(name, o, strlen(o));
}
static void mix(void)
{
    static const char INI[] = "[player]\r\nlibrary=0\r\nmixCards=0\r\n", OLD[] = "D:\\Mine\\1.flac\r\nD:\\Mine\\2.flac\r\n", LOG[] = "ETA\\listening.jsonl";
    char was[12][300], cmd[40];
    close_player(); plays("null");
    put("ETA\\player.ini", INI, sizeof INI - 1); put("ETA\\playlist.txt", OLD, sizeof OLD - 1);
    remove("ETA\\mix.txt"); remove("ETA\\last.txt"); remove(LOG);
    int from = nheard;
    if (!check(starts() && UNTIL(read_rows()) && UNTIL(there(MAIN, L"Refresh Mix")), "Mix has songs before anything plays")) return;
    check(UNTIL(ticked(MAIN, L"Balanced")) && file_says("ETA\\mix.txt", "\tshuffle\t") && !file_says("ETA\\mix.txt", "Mine"), "it is on Balanced, shuffled as there is no add-on, and the playlist of an earlier version isn't in it");
    Sleep(500); check(!asked(from, "play "), "and nothing starts by itself");
    Sleep(1500); read_rows();   /* it asked for the add-on's songs meanwhile, and shuffled again without one */
    press(MAIN, L"Play"); UNTIL(asked(from, "play files 0\t"));
    check(songs_in(asked(from, "play files 0\t")) == 1, "Play starts the first song, and eta-send gets only that one");
    at_place(0, rows[0], 7, 200);
    check(UNTIL(read_rows() && now_at == 0) && there(MAIN, L"Pause"), "it plays");
    memcpy(was, rows, sizeof was);
    from = nheard;
    press(MAIN, L"Next");
    check(UNTIL(asked(from, "play files 1\t")) && UNTIL(file_says(LOG, "\"choice\":\"skipped\"")), "Next starts the next one, and is a skip");
    at_place(1, was[1], 7, 200);
    UNTIL(read_rows() && now_at == 1);
    check(!strcmp(rows[0], was[0]) && !strcmp(rows[1], was[1]), "what played stays in the list");
    memcpy(was, rows, sizeof was);
    from = nheard;
    at_place(1, was[1], 199.5, 200); plays("null");
    check(UNTIL(asked(from, "play files 2\t")) && UNTIL(file_says(LOG, "\"choice\":\"heard\"")), "at its end the list goes on, and the song was heard");
    at_place(2, was[2], 7, 200); UNTIL(read_rows() && now_at == 2);

    from = nheard;
    press(MAIN, L"Calm");
    check(UNTIL(ticked(MAIN, L"Calm")) && UNTIL(file_says("ETA\\player.ini", "etaMood=calm")), "a mood is chosen, and remembered");
    press(MAIN, L"Mix: Calm"); press(MENU, L"Energetic");
    check(UNTIL(ticked(MAIN, L"Energetic")) && UNTIL(file_says("ETA\\player.ini", "etaMood=energetic")), "also with the rings in the bar");
    bool other = false;
    for (int i = 0; i < 5 && !other; i++) { read_rows(); memcpy(was, rows, sizeof was); press(MAIN, L"Refresh Mix"); other = UNTIL(read_rows() && memcmp(was[3], rows[3], sizeof was[3] * 3)); }   /* by chance it may be the same */
    Sleep(1500); read_rows();   /* shuffled again, once there was no add-on to ask */
    check(other && !strcmp(was[2], rows[2]) && now_at == 2, "Refresh makes a new list below the song that plays");
    check(!asked(from, "play "), "and none of that touches what plays");
    read_rows();
    wchar_t w[300];
    MultiByteToWideChar(CP_UTF8, 0, rows[4], -1, w, 300);
    if (wcsrchr(w, L'.')) *wcsrchr(w, L'.') = 0;
    if (!wcscmp(w, L"tagged")) wcscpy(w, L"Lattice");
    from = nheard;
    twice_on(w); snprintf(cmd, sizeof cmd, "play files 4\t");
    check(UNTIL(asked(from, cmd)), "a click on a song plays it, and the list goes on from there");
    Sleep(500); int n = 0; for (int i = from; i < nheard; i++) n += !strncmp(heard[i], "play files", 10);
    check(n == 1, "a double-click plays it once, though the page moved under the mouse");
    /* its place in the scrolled page is that of a mood once the song plays: the second click is for the song, too */
    at_place(4, rows[4], 7, 200);
    thing t; LONG x, y, ww, hh;
    if (check(UNTIL(see(MAIN, L"Calm", &t)), "the moods are there")) {
        IAccessible_accLocation(t.a, &x, &y, &ww, &hh, t.c); IAccessible_Release(t.a);
        POINT p = { x + ww / 2, y + hh / 2 };
        ScreenToClient(t.h, &p);
        for (int i = 0; i < 3; i++) { mouse(WM_MOUSEWHEEL, L"Calm", 0.5); Sleep(100); }
        from = nheard;
        twice_slowly_at(p.x, p.y); UNTIL(asked(from, "play files")); Sleep(500);
        check(asked(from, "play files") && ticked(MAIN, L"Energetic") && !there(MAIN, L"All albums"), "a double-click in the scrolled page only plays the song");
    }

    /* its folder is removed from the library: only what played stays in Mix. The files are kept for what follows */
    plays("null"); close_player();
    CopyFileA("ETA\\mix.txt", "ETA\\mix.kept", FALSE); CopyFileA("ETA\\last.txt", "ETA\\last.kept", FALSE);
    wchar_t folder[MAX_PATH]; swprintf(folder, MAX_PATH, L"%hs\\Music", dir);
    if (check(starts_in_mix() && UNTIL(there(MAIN, L"Refresh Mix")), "it starts again")) {
        press(MAIN, L"Library"); press(MAIN, L"More"); press(MENU, folder);
        bool left = UNTIL((read_rows(), now_at >= 0 && nrows == now_at + 1));
        Sleep(2500); read_rows();   /* a new list would be there by now */
        check(left && nrows == now_at + 1, "a folder that leaves the library leaves what comes next in Mix, and Mix takes nothing from it again");
    }
    close_player();
    put("ETA\\player.ini", INI, sizeof INI - 1);
    MoveFileExA("ETA\\mix.kept", "ETA\\mix.txt", MOVEFILE_REPLACE_EXISTING); MoveFileExA("ETA\\last.kept", "ETA\\last.txt", MOVEFILE_REPLACE_EXISTING);

    /* the last song's drive is away: a message, and Mix keeps its songs */
    f_edit("ETA\\mix.txt", dir, "Q:\\Gone"); f_edit("ETA\\last.txt", dir, "Q:\\Gone");
    put("ETA\\library.txt", "ETA library 1\nF\tQ:\\Gone\nend\n", 31);
    read_rows(); int had = nrows;
    from = nheard;
    if (check(starts_in_mix() && UNTIL(there(MAIN, L"Refresh Mix")), "it starts without the drive")) {
        Sleep(1000); press(MAIN, L"Play");
        check(UNTIL(box_says(L"can't be reached")), "Play says that the song can't be reached");
        box_ok(); Sleep(1500); read_rows();
        check(nrows == had && !asked(from, "play files"), "and Mix keeps its songs");
    }
    char list[2000] = "";
    FILE *f = fopen("ETA\\playlist.txt", "rb"); if (f) { list[fread(list, 1, sizeof list - 1, f)] = 0; fclose(f); }
    check(!strcmp(list, OLD), "the old playlist is still saved, for whoever goes back");
    plays("null");
}

static DWORD WINAPI limit(void *a) { (void)a; Sleep(170000); check(false, "all is done in time"); TerminateProcess(it.hProcess, 1); ExitProcess(1); }
static void put(const char *name, const void *p, size_t n) { FILE *f = fopen(name, "wb"); if (!f || fwrite(p, 1, n, f) != n) { printf("can't write %s\n", name); exit(2); } fclose(f); }
int main(int argc, char **argv)
{
    char self[MAX_PATH], exe[MAX_PATH], t[8000] = "", n[MAX_PATH + 40];
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    WSADATA w;
    GetModuleFileNameA(NULL, self, sizeof self);
    if (strstr(self, "eta-meta")) return eta_meta();
    if (argc != 2 || !GetFullPathNameA(argv[1], sizeof exe, exe, NULL) || FindWindowW(MAIN, NULL)) { puts("player_test.exe <eta-player.exe>, while no ETA Player runs"); return 2; }
    char wma[MAX_PATH] = "", *in;   /* beside this test's source */
    snprintf(wma, sizeof wma, "%s", __FILE__);
    if ((in = strrchr(wma, '/'))) in[1] = 0; else wma[0] = 0;
    strncat(wma, "tagged.wma", sizeof wma - strlen(wma) - 1);
    if (!GetFullPathNameA(wma, sizeof self, self, NULL)) return 2;
    snprintf(wma, sizeof wma, "%s", self); GetModuleFileNameA(NULL, self, sizeof self);
    GetTempPathA(sizeof dir, dir);
    snprintf(dir + strlen(dir), sizeof dir - strlen(dir), "eta%llu", GetTickCount64());
    if (!CreateDirectoryA(dir, NULL)) { printf("%s isn't new\n", dir); return 2; }   /* settings from before would count */
    SetCurrentDirectoryA(dir); CreateDirectoryA("ETA", NULL); CreateDirectoryA("ETA\\decoded", NULL); CreateDirectoryA("Music", NULL);
    SetEnvironmentVariableA("LOCALAPPDATA", dir);   /* its settings, its library and eta-send's socket */
    if (!CopyFileA(exe, "eta-player.exe", FALSE) || !CopyFileA(self, "eta-meta.exe", FALSE)) { puts("can't copy the player"); return 2; }
    static const char wav[44 + 352800] = "RIFF\x44\x62\x05\0WAVEfmt \x10\0\0\0\1\0\2\0\x44\xAC\0\0\x10\xB1\2\0\4\0\x10\0" "data\x20\x62\x05";   /* two silent seconds */
    for (int i = 1; i <= 9; i++) { snprintf(n, sizeof n, "Music\\Song %d.wav", i); put(n, wav, sizeof wav); snprintf(t + strlen(t), sizeof t - strlen(t), "%s\\%s\r\n", dir, n); }
    static const char red[] = "\x89PNG\x0d\x0a\x1a\x0a\x00\x00\x00\x0dIHDR\x00\x00\x00\x01\x00\x00\x00\x01\x08\x02\x00\x00\x00\x90wS\xde\x00\x00\x00\x0cIDATx\xda\x63\xb8\xa0\xa0\x00\x00\x02\xd4\x01\x11\xf2\xa2\x0c\xfa\x00\x00\x00\x00IEND\xae\x42`\x82";   /* a PNG of one dot */
    put("Music\\cover.png", red, sizeof red - 1);
    if (!CopyFileA(wma, "Music\\tagged.wma", FALSE)) { printf("no %s\n", wma); return 2; }
    put("Music\\away.txt", wav, sizeof wav); put("ETA\\decoded\\0.wav.1.tmp", wav, sizeof wav);
    put("ETA\\playlist.txt", t, strlen(t));
    snprintf(t, sizeof t, "ETA library 1\nF\t%s\\Music\nend\n", dir);
    put("ETA\\library.txt", t, strlen(t));
    put("ETA\\player.ini", LIBRARY, sizeof LIBRARY - 1);

    setlocale(LC_ALL, "");
    WSAStartup(MAKEWORD(2, 2), &w);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    SOCKET l = socket(AF_UNIX, SOCK_STREAM, 0);
    if (snprintf(a.sun_path, sizeof a.sun_path, "%s\\ETA\\eta-send.sock", dir) >= (int)sizeof a.sun_path) { printf("too long for a socket: %s\n", dir); return 2; }
    if (bind(l, (struct sockaddr *)&a, sizeof a) || listen(l, 8)) { printf("no socket at %s: %d\n", a.sun_path, WSAGetLastError()); return 2; }
    CreateThread(NULL, 0, eta_send, (void *)l, 0, NULL);
    dsd_here();
    CreateThread(NULL, 0, limit, NULL, 0, NULL);
    if (!starts()) { printf("the player doesn't start: %lu\n", GetLastError()); return 2; }
    #define OPEN UNTIL(there(MAIN, L"Song 1") && there(MAIN, L"Receiver"))
    if (check(OPEN || OPEN, "the window is there, with the library and its receiver")) { press(MAIN, L"Music, "); UNTIL(there(MAIN, L"Song 9")); at_start(); receiver(); switch_to_ode(); quick_clicks(); position_line(); keys(); last_song(); listening_log(); pause_while_it_loads(); small_player(); folders(); search_closes(); kept_running(); tidy_up(); once_more(); off_stays(); full_volume(); mix(); }
    TerminateProcess(it.hProcess, 0);
    WaitForSingleObject(it.hProcess, 5000);
    SetCurrentDirectoryA("..");
    snprintf(n, sizeof n, "rmdir /s /q \"%s\"", dir); system(n);
    printf("%s\n", bad ? "FAILED" : "ok   the player on Windows");
    return bad ? 1 : 0;
}
