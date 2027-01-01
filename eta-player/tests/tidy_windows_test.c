/* The library and Tidy Up of the real ETA Player on Windows, in a folder of its own, for what only shows with their windows. It presses what a screen reader finds, and is ETA Meta's
 * stand-in itself: nothing goes to the internet. It waits for what should happen, up to 8 s each. SPDX-License-Identifier: MIT
 *     x86_64-w64-mingw32-gcc -std=gnu11 -Wall -Wextra tidy_windows_test.c -o tidy_windows_test.exe -lole32 -loleaut32 -luuid -loleacc -lgdi32 -static
 *     tidy_windows_test.exe <eta-player.exe> [parts, as in PARTS], while no other ETA Player runs */
#define COBJMACROS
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
static char dir[MAX_PATH];
static PROCESS_INFORMATION it;
static int bad;
#define UNTAGGED "Glass Harbor - Northern Lines"   /* a folder with songs without tags */

static void put(const char *name, const void *p, size_t n) { FILE *f = fopen(name, "wb"); if (!f || fwrite(p, 1, n, f) != n) { printf("can't write %s\n", name); exit(2); } fclose(f); }

/* A move, and the look for the first album's covers on this computer, go on until they are stopped. If it is told to end in the middle of a move, it puts a song back first, which takes until the test says so. */
static int eta_meta(void)
{
    char l[4000], was[20] = "";
    int asked = 0, saved = 0;
    bool cut = false;   /* an undo that didn't work */
    CreateMutexW(NULL, FALSE, L"eta-meta's stand-in");
    if (GetLastError() == ERROR_ALREADY_EXISTS) put("two", "", 0);
    _setmode(_fileno(stdout), _O_BINARY);
    for (printf("eta-meta\t1\n"); fflush(stdout), fgets(l, sizeof l, stdin); snprintf(was, sizeof was, "%.19s", l)) {
        int n = strchr(l, '\t') ? atoi(strchr(l, '\t') + 1) : 0;
        if (!strncmp(l, "options-online", 14)) put("asked", l, strlen(l));
        l[strcspn(l, "\t\r\n")] = 0;
        if (!strcmp(l, "move") || (!strcmp(l, "options") && n == 1)) continue;
        if (!strcmp(l, "stop")) { printf("failed\t%s\tstopped\n", was); continue; }
        if (!strcmp(l, "undo")) { cut = true; printf("failed\tundo\tnot-moved\n"); continue; }
        if (!strcmp(l, "open") && cut) { printf("failed\topen\tunfinished\n"); continue; }
        if (!strcmp(l, "try")) Sleep(1500);
        if (!strcmp(l, "dupes")) printf("twice\t1\t3\t9000000\t/B\t/A\n");
        if (!strcmp(l, "arts")) {
            char at[MAX_PATH];
            GetCurrentDirectoryA(sizeof at, at);
            for (char *c = at; *c; c++) if (*c == '\\') *c = '/';
            printf("art\t1\tnone\t\tOdalys\tBlue\t/Music/Blue\nart\t2\tnone\t\t\t\t%s/Music/" UNTAGGED "\nart\t3\tnone\t\tGlass Harbor\tTide Tables\t/Music/Tide Tables\n", at);
        }
        if (!strcmp(l, "dated")) for (int i = 1; i <= 2; i++) printf("dated\t%d\t2009\t%s\t\tOdalys\tAlbum %d\t/Music/%d\n", i, saved & i ? "have" : "none", i, i);
        if (!strcmp(l, "released")) { asked++; printf("first\t%d\t\t%d\tmusicbrainz\t\t%d\tno-key\t\t\t\t\tAlbum\n", n, 1970 + asked, 1970 + asked); }
        if (!strcmp(l, "write-released")) saved |= n;
        bool busy = !access("busy", 0);   /* MusicBrainz; and no song has lost its album */
        if (busy && !strcmp(l, "renumber")) { printf("failed\trenumber\tbusy\n"); continue; }
        if (!strcmp(l, "renumber")) printf("fix\t1\t2\t2\trenumbered\tOdalys\tBlue\t/B\nfix\t2\t5\t9\trenumbered look\tOdalys\tRed\t/R\ntag\t1\t/B/a.wav\t\t\t\t3\t0\t1405\n");
        if (!busy && !strcmp(l, "strays")) printf("place\t0\tstray\t1\t/U/F01/X.mp3\t/Odalys/Blue/03 So.mp3\tjoins\tOdalys\tBlue\nplace\t1\tstray-mix\t1\t/U/Mix/Y.mp3\t/Odalys/Red/04 No.mp3\tnew\tOdalys\tRed\n");
        if (!strcmp(l, "write")) printf("wrote\t2\n");
        printf("done\t%s\n", strcmp(l, "options-online") ? l : "options-online");   /* the player looks for this word in the file */
    }
    if (!strcmp(was, "move")) { for (int i = 0; access("go", 0) && i < 400; i++) Sleep(50); rename("Music\\away.txt", "Music\\back.wav"); }
    return 0;
}

/* ---- the window ---- */

typedef struct { IAccessible *a; VARIANT c; HWND h; wchar_t name[200]; } thing;
static bool see(const wchar_t *in, const wchar_t *name, thing *t)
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
        if (t->name[0] && (*name == '=' ? !wcscmp(t->name, name + 1) : !wcsncmp(t->name, name, wcslen(name)))) return true;   /* "=Mix": all of the name, as others begin so */
    }
    IAccessible_Release(t->a);
    return false;
}
static bool there(const wchar_t *in, const wchar_t *name) { thing t; bool is = see(in, name, &t); if (is) IAccessible_Release(t.a); return is; }
#define can(name) lets(TIDY, name)
static bool lets(const wchar_t *in, const wchar_t *name)   /* it can be pressed */
{
    thing t;
    VARIANT v = { .lVal = STATE_SYSTEM_UNAVAILABLE };
    if (!see(in, name, &t)) return false;
    IAccessible_get_accState(t.a, t.c, &v);
    IAccessible_Release(t.a);
    return !(v.lVal & STATE_SYSTEM_UNAVAILABLE);
}
static bool check(bool ok, const char *what)
{
    thing t;
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    static const wchar_t *const WHERE[] = { MAIN, TIDY, MENU };
    static const char *const SAYS[] = { "the player", "Tidy Up", "the menu" };
    for (int i = 0; !ok && i < 3; i++) if (see(WHERE[i], L"", &t)) {
        for (LONG n = t.c.lVal; n > 0; n--) { BSTR s = NULL; t.c.lVal = n; IAccessible_get_accName(t.a, t.c, &s); printf("       %s: %ls\n", SAYS[i], s ? s : L""); SysFreeString(s); }
        IAccessible_Release(t.a);
    }
    bad += !ok;
    fflush(stdout);
    return ok;
}
static bool press(const wchar_t *in, const wchar_t *name)
{
    thing t;
    if (!UNTIL(lets(in, name)) || !see(in, name, &t)) { printf("     no \"%ls\" in %ls\n", name, in); return check(false, "the window has what the test presses"); }
    IAccessible_accDoDefaultAction(t.a, t.c);
    IAccessible_Release(t.a);
    return true;
}
static LONG place(const wchar_t *name, UINT msg, double along)   /* of something in the large window: where its middle is, on the screen. msg: the mouse goes there first, or 0 */
{
    thing t;
    LONG x = 0, y = 0, w = 0, h = 0;
    if (!UNTIL(see(MAIN, name, &t))) return -1;
    IAccessible_accLocation(t.a, &x, &y, &w, &h, t.c);
    IAccessible_Release(t.a);
    POINT p = { x + (LONG)(w * along), y + h / 2 };
    ScreenToClient(t.h, &p);
    if (msg) PostMessageW(t.h, msg, 0, MAKELPARAM(p.x, p.y));
    return x + w / 2;
}
static unsigned long picture(void)   /* of all that the large window shows: the same number, the same picture */
{
    HWND h = FindWindowW(MAIN, NULL);
    RECT r;
    GetClientRect(h, &r);
    HDC from = GetDC(h), to = CreateCompatibleDC(from);
    BITMAPINFO i = { .bmiHeader = { sizeof i.bmiHeader, r.right, r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0 } };
    DWORD *px, sum = 5381;
    HBITMAP b = CreateDIBSection(to, &i, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    HGDIOBJ was = SelectObject(to, b);
    BitBlt(to, 0, 0, r.right, r.bottom, from, 0, 0, SRCCOPY);
    GdiFlush();
    for (LONG k = 0; k < r.right * r.bottom; k++) sum = sum * 33 ^ (px[k] & 0xFFFFFF);
    SelectObject(to, was); DeleteObject(b); DeleteDC(to); ReleaseDC(h, from);
    return sum;
}
static unsigned long still(void) { unsigned long a, b = picture(); do { a = b; Sleep(300); b = picture(); } while (a != b); return a; }   /* once nothing moves */
static HWND box(void)   /* the player's message box, or Windows' dialog for files */
{
    DWORD of;
    for (HWND h = NULL; (h = FindWindowExW(NULL, h, L"#32770", NULL));) if (GetWindowThreadProcessId(h, &of) && of == it.dwProcessId && IsWindowVisible(h)) return h;
    return NULL;
}
static void answer(int id) { HWND h = box(); PostMessageW(h, WM_COMMAND, (WPARAM)id, 0); UNTIL(box() != h); }
static BOOL CALLBACK field(HWND h, LPARAM out)   /* where Windows' dialog for files has the name typed in; Windows and Wine have it at different depths */
{
    char c[20] = "";
    int id = GetDlgCtrlID(h);
    GetClassNameA(h, c, sizeof c);
    if (strcmp(c, "Edit") || (id != 0x47C && id != 0x480)) return TRUE;
    *(HWND *)out = h;
    return FALSE;
}
static bool typed(const char *text)
{
    HWND h = NULL;
    char got[MAX_PATH + 20] = "";
    EnumChildWindows(box(), field, (LPARAM)&h);
    SendMessageA(h, WM_SETTEXT, 0, (LPARAM)text);
    SendMessageA(h, WM_GETTEXT, sizeof got, (LPARAM)got);
    return h && !strcmp(got, text);
}
static BOOL CALLBACK in_dialog(HWND h, LPARAM a)
{
    char c[40] = "", t[200] = "";
    (void)a;
    GetClassNameA(h, c, sizeof c); SendMessageA(h, WM_GETTEXT, sizeof t, (LPARAM)t);
    if (IsWindowVisible(h)) printf("       the dialog: %s %d \"%s\"\n", c, GetDlgCtrlID(h), t);
    return TRUE;
}
static bool library_has(const char *name)
{
    static char all[100000];
    FILE *f = fopen("ETA\\library.txt", "rb");
    all[f ? fread(all, 1, sizeof all - 1, f) : 0] = 0;
    if (f) fclose(f);
    return strstr(all, name) != NULL;
}
static void silence(const char *name)
{
    static const char wav[44 + 352800] = "RIFF\x44\x62\x05\0WAVEfmt \x10\0\0\0\1\0\2\0\x44\xAC\0\0\x10\xB1\2\0\4\0\x10\0" "data\x20\x62\x05";   /* two silent seconds */
    put(name, wav, sizeof wav);
}
static void look(const wchar_t *file)   /* the library finds this one, new */
{
    char n[MAX_PATH], u[40];
    snprintf(u, sizeof u, "%ls", file);
    snprintf(n, sizeof n, "Music\\%s", u); CreateDirectoryA(n, NULL);
    snprintf(n, sizeof n, "Music\\%s\\%s.wav", u, u); silence(n);
    press(MAIN, L"More"); press(MENU, L"Look for Changed Files");
    snprintf(n, sizeof n, "%s.wav", u); UNTIL(library_has(n));
}

/* ---- what is tried ---- */

static void covers(void)
{
    wchar_t n[] = L"Album 1";
    for (int i = 1; i <= 8; i++) { n[6] = (wchar_t)('0' + i); look(n); }
    check(UNTIL(there(MAIN, L"All albums: 1 of 8")), "the library shows its albums");
    #define SLAB L"All albums"
    place(SLAB, WM_LBUTTONDOWN, 0.5); place(SLAB, WM_MOUSEMOVE, 0.7); place(SLAB, WM_MOUSEMOVE, 0.9); place(SLAB, WM_LBUTTONUP, 0.9);
    check(UNTIL(there(MAIN, L"Show all albums")), "a stretch is chosen on the slab");
    look(L"Another");
    Sleep(1000);
    check(there(MAIN, L"Show all albums"), "it stays when the library has something new");
    press(MAIN, L"Show all albums");
}
static const unsigned char RED[] = { 137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0, 144, 119, 83, 222, 0, 0, 0, 12, 73, 68, 65, 84, 120, 218, 99, 120, 38, 34, 2, 0, 2, 242, 1, 15, 75, 191, 222, 14, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66, 96, 130 },
                           BLUE[] = { 137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0, 144, 119, 83, 222, 0, 0, 0, 12, 73, 68, 65, 84, 120, 218, 99, 16, 17, 121, 6, 0, 1, 78, 1, 15, 71, 190, 240, 23, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66, 96, 130 },   /* one pixel each */
                           CHOSEN[] = { 0, 0, 0, 24, 116, 69, 88, 116, 67, 111, 109, 109, 101, 110, 116, 0, 69, 84, 65, 32, 99, 104, 111, 115, 101, 110, 32, 99, 111, 118, 101, 114, 217, 248, 67, 32 };   /* what Album Art puts behind a PNG's first 33 bytes */
static void song_in(const char *folder, const char *album)   /* a song with a red picture inside */
{
    static const unsigned char wav[48] = "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\1\0\2\0\x44\xAC\0\0\x10\xB1\2\0\4\0\x10\0" "data\4\0\0";
    unsigned char b[300];
    char p[MAX_PATH];
    size_t n = 66, l = strlen(album);
    memset(b, 0, sizeof b);
    memcpy(b, wav, sizeof wav); memcpy(b + 48, "id3 ", 4); memcpy(b + 56, "ID3\3", 4);
    memcpy(b + n, "TALB", 4); b[n + 7] = (unsigned char)(l + 1); memcpy(b + n + 11, album, l); n += 11 + l;
    memcpy(b + n, "APIC", 4); b[n + 7] = 13 + sizeof RED; memcpy(b + n + 11, "image/png\0\3", 11); memcpy(b + n + 23, RED, sizeof RED); n += 23 + sizeof RED;
    b[64] = (unsigned char)((n - 66) >> 7); b[65] = (n - 66) & 127; b[52] = (unsigned char)(n - 56); b[4] = (unsigned char)(n - 8);
    snprintf(p, sizeof p, "Music\\%s", folder); CreateDirectoryA(p, NULL);
    snprintf(p, sizeof p, "Music\\%s\\%s.wav", folder, album); put(p, b, n);
}
static bool shows(const char *folder, const char *album, bool blue)   /* the colour the library has for its cover */
{
    static char all[100000];
    char id[100];
    FILE *f = fopen("ETA\\library.txt", "rb");
    all[f ? fread(all, 1, sizeof all - 1, f) : 0] = 0;
    if (f) fclose(f);
    snprintf(id, sizeof id, "\\Music\\%s\t%s\t", folder, album);
    const char *at = strstr(all, id);
    double hue = at ? atof(at + strlen(id)) : -1;
    return blue ? hue > 0.55 && hue < 0.75 : (hue >= 0 && hue < 0.1) || hue > 0.9;
}
static void folder_covers(void)   /* a blue cover.png beside songs with a red picture inside */
{
    unsigned char chosen[sizeof BLUE + sizeof CHOSEN];
    memcpy(chosen, BLUE, 33); memcpy(chosen + 33, CHOSEN, sizeof CHOSEN); memcpy(chosen + 33 + sizeof CHOSEN, BLUE + 33, sizeof BLUE - 33);
    song_in("Alone", "one"); put("Music\\Alone\\cover.png", BLUE, sizeof BLUE);
    song_in("Broken", "one"); put("Music\\Broken\\cover.png", BLUE, 20);
    song_in("Shared", "one"); song_in("Shared", "two"); put("Music\\Shared\\cover.png", BLUE, sizeof BLUE);
    song_in("Picked", "one"); song_in("Picked", "two"); put("Music\\Picked\\cover.png", chosen, sizeof chosen);
    press(MAIN, L"More"); press(MENU, L"Look for Changed Files");
    check(UNTIL(shows("Alone", "one", true)), "cover.png in an album's folder goes before the picture in the song");
    check(UNTIL(shows("Broken", "one", false)), "but not one that can't be opened");
    check(UNTIL(shows("Shared", "one", false) && shows("Shared", "two", false)), "nor where albums share the folder");
    check(UNTIL(shows("Picked", "one", true) && shows("Picked", "two", true)), "there only one chosen in Album Art does");
    song_in("Alone", "two");
    press(MAIN, L"More"); press(MENU, L"Look for Changed Files");
    check(UNTIL(shows("Alone", "one", false) && shows("Alone", "two", false)), "and an album is looked at again once another one shares its folder");
}
static void lost(void)   /* the mouse is taken away in the middle of a drag, as by Alt+Tab */
{
    #define KEY(k) PostMessageW(FindWindowW(MAIN, NULL), WM_KEYDOWN, k, 0)
    #define LOST() do { Sleep(200); PostMessageW(FindWindowW(MAIN, NULL), WM_CAPTURECHANGED, 0, 0); PostMessageW(FindWindowW(MAIN, NULL), WM_MOUSELEAVE, 0, 0); KEY(VK_END); KEY(VK_HOME); } while (0)
    LOST();
    unsigned long was = still();
    KEY(VK_END);
    check(still() != was, "the picture of the window changes with the album");
    KEY(VK_HOME); check(still() == was, "and is the same again");
    place(SLAB, WM_LBUTTONDOWN, 0.5); place(SLAB, WM_MOUSEMOVE, 0.7); place(SLAB, WM_MOUSEMOVE, 0.9); LOST();
    check(UNTIL(still() == was), "the bubble on the slab isn't held any more");
    place(L"Sort by Tempo", WM_LBUTTONDOWN, 0.5); place(L"Sort by Tempo", WM_MOUSEMOVE, 1.2); place(L"Sort by Tempo", WM_MOUSEMOVE, 1.6); LOST();
    check(UNTIL(still() == was), "nor the switch for the order");
}
static bool albums(const wchar_t *of)   /* " of 10": how many the slab says there are */
{
    thing t;
    if (!see(MAIN, SLAB, &t)) return false;
    IAccessible_Release(t.a);
    const wchar_t *at = wcsstr(t.name, of);
    return at && (!at[wcslen(of)] || at[wcslen(of)] == L',');
}
static void editions(void)   /* an album and its mono edition, by their folders' names */
{
    static const char *const DIRS[] = { "Music\\Nobody - Echo", "Music\\Nobody - Echo [Mono]" }, *const SONGS[] = { "One", "Two", "Three" };
    char n[MAX_PATH];
    for (int d = 0; d < 2; d++) {
        CreateDirectoryA(DIRS[d], NULL);
        for (int i = 0; i < 3; i++) { snprintf(n, sizeof n, "%s\\%s.wav", DIRS[d], SONGS[i]); silence(n); }
    }
    press(MAIN, L"More"); press(MENU, L"Look for Changed Files");
    check(UNTIL(albums(L" of 10")), "two editions of an album are one");
    press(MAIN, L"Editions as one album");
    check(UNTIL(albums(L" of 11")), "the button beside the orders shows each by itself");
    press(MAIN, L"Editions as one album");
    check(UNTIL(albums(L" of 10")), "and as one again");
}
static bool chosen(const wchar_t *name)
{
    thing t;
    VARIANT v = { .lVal = 0 };
    if (!see(MAIN, name, &t)) return false;
    IAccessible_get_accState(t.a, t.c, &v);
    IAccessible_Release(t.a);
    return v.lVal & STATE_SYSTEM_CHECKED;
}
static void orders(void)   /* in the bar over an open album and Mix too, where a click on one leads to the covers. Only the covers have the slab */
{
    KEY(VK_RETURN);
    check(UNTIL(!there(MAIN, SLAB)) && UNTIL(there(MAIN, L"Sort by Genre")), "an open album has the orders over it");
    press(MAIN, L"Sort by Genre");
    check(UNTIL(there(MAIN, SLAB)) && chosen(L"Sort by Genre"), "a click on one leads from there to the covers in that order");
    press(MAIN, L"=Mix");
    check(UNTIL(!there(MAIN, SLAB)) && UNTIL(there(MAIN, L"Sort by Genre")), "so has Mix");
    press(MAIN, L"Sort by Genre");
    check(UNTIL(there(MAIN, SLAB)) && chosen(L"Sort by Genre"), "a click on the order that is chosen already leads to the covers too");
    press(MAIN, L"Sort by Tempo"); UNTIL(chosen(L"Sort by Tempo"));
    press(MAIN, L"=Mix"); UNTIL(!there(MAIN, SLAB));
    press(MAIN, L"Sort by Tempo");
    check(UNTIL(there(MAIN, SLAB)) && chosen(L"Sort by Tempo"), "from Mix Tempo stays Tempo");
    press(MAIN, L"Sort by Tempo");
    check(UNTIL(chosen(L"Sort by Key")), "and over the covers another click on it changes it to Key");
    press(MAIN, L"=Mix"); UNTIL(!there(MAIN, SLAB));
    place(L"Sort by Color", WM_LBUTTONDOWN, 0.5); place(L"Sort by Color", WM_MOUSEMOVE, 1.5); place(L"Sort by Artist", WM_MOUSEMOVE, 0.5); place(L"Sort by Artist", WM_LBUTTONUP, 0.5);
    check(UNTIL(there(MAIN, SLAB)) && chosen(L"Sort by Artist"), "so does the switch, drawn to another order with the mouse");
    press(MAIN, L"Sort by Color"); UNTIL(chosen(L"Sort by Color"));
}
static void click(LONG y)   /* at the left edge of the large window, where no cover is while few are found */
{
    HWND h = FindWindowW(MAIN, NULL);
    PostMessageW(h, WM_LBUTTONDOWN, 0, MAKELPARAM(12, y)); PostMessageW(h, WM_LBUTTONUP, 0, MAKELPARAM(12, y));
}
static LONG above(LONG by)   /* the slab, in the large window */
{
    thing t;
    LONG x = 0, y = 0, w = 0, h = 0;
    if (!UNTIL(see(MAIN, SLAB, &t))) return 0;
    IAccessible_accLocation(t.a, &x, &y, &w, &h, t.c);
    IAccessible_Release(t.a);
    POINT p = { x, y };
    ScreenToClient(t.h, &p);
    return p.y - by;
}
static BOOL CALLBACK search(HWND h, LPARAM text) { return !IsWindowVisible(h) || !SendMessageW(h, WM_SETTEXT, 0, text); }
static void look_for(const wchar_t *text) { press(MAIN, L"Search"); UNTIL(!EnumChildWindows(FindWindowW(MAIN, NULL), search, (LPARAM)text)); }
static void beside(void)   /* the covers, and below them beside the title */
{
    look_for(L"Album 5");
    check(UNTIL(albums(L" of 1")), "a search leaves one album");
    click(above(150)); Sleep(500);
    check(albums(L" of 1"), "a click beside the covers only closes the results");
    click(above(150));
    check(UNTIL(albums(L" of 10")), "the next one leaves the search");
    still();
    check(labs(place(L"Album 5,", 0, 0.5) - place(SLAB, 0, 0.5)) < 5, "and the album stays in the middle");
    look_for(L"Album 6"); UNTIL(albums(L" of 1")); KEY(VK_ESCAPE);
    click(above(30));
    check(UNTIL(albums(L" of 10")), "so does a click beside the title");
    look_for(L"Nothing like it"); UNTIL(!there(MAIN, SLAB)); KEY(VK_ESCAPE);
    click(300);
    check(UNTIL(albums(L" of 10")), "and one where nothing was found");
}
static wchar_t in_middle(double along)   /* '3' for "Album 3", whose cover is in the middle; along: a double-click there, from the cover's left edge, sent at once, as the first click changes what is there */
{
    static const UINT ALL[] = { WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_LBUTTONUP };
    wchar_t cover[] = L"Album 0, , ";   /* its song's name ends before the second comma */
    thing t;
    LONG x = 0, y = 0, w = 0, h = 0;
    bool is = false;
    for (int i = 0; !is && i < 400; i++) { cover[6] = (wchar_t)('0' + i % 10); is = see(MAIN, cover, &t); }
    if (!is) return 0;
    IAccessible_accLocation(t.a, &x, &y, &w, &h, t.c);
    IAccessible_Release(t.a);
    POINT p = { x + (LONG)(w * along), y + h / 2 };
    ScreenToClient(t.h, &p);
    for (int i = 0; along > 0 && i < 4; i++) PostMessageW(t.h, ALL[i], 0, MAKELPARAM(p.x, p.y));
    return cover[6];
}
static void box_ok(void) { HWND h = box(); if (h) answer(GetDlgCtrlID(FindWindowExW(h, NULL, L"Button", NULL))); }   /* the only button of a box isn't always IDOK */
static void no_eta(void) { UNTIL(box()); box_ok(); Sleep(500); box_ok(); }   /* a song plays through ETA, which isn't here: the player says so */
static bool chose(wchar_t n)   /* the song that Mix stands at is that album's. Mix has more songs, any of them */
{
    char l[2000], want[40];
    bool is = false;
    FILE *f = fopen("ETA\\mix.txt", "rb");
    snprintf(want, sizeof want, "\\Album %c\\", (char)n);
    while (f && fgets(l, sizeof l, f)) is |= l[0] == 'N' && l[1] == '\t' && strstr(l, want);
    if (f) fclose(f);
    return is;
}
static void double_clicks(void)
{
    wchar_t beside[] = L"Album 0", middle[] = L"Album 0";
    KEY(VK_HOME); KEY(VK_RIGHT); still();
    middle[6] = in_middle(1.2); still();   /* on the next one */
    beside[6] = in_middle(0);
    no_eta();
    check(beside[6] != middle[6] && there(MAIN, SLAB), "a double-click on a cover beside the middle brings it there");
    check(UNTIL(chose(beside[6])), "and plays its album");
    KEY(VK_HOME); KEY(VK_RIGHT); still();
    in_middle(0.5); no_eta();
    check(UNTIL(!there(MAIN, SLAB)), "a double-click on the cover in the middle opens its album");
    check(UNTIL(chose(middle[6])), "and plays it");
    press(MAIN, L"Sort by Color"); UNTIL(there(MAIN, SLAB));
}
static bool begins(void) { return CreateProcessA("eta-player.exe", NULL, NULL, NULL, FALSE, 0, NULL, dir, &(STARTUPINFOA){ .cb = sizeof(STARTUPINFOA) }, &it); }
#define OPEN UNTIL(there(MAIN, L"More: music folders"))
static void last_song(void)   /* it was closed with Mix open, after a song of Album 7 */
{
    char at[MAX_PATH + 60];
    PostMessageW(FindWindowW(MAIN, NULL), WM_CLOSE, 0, 0);
    if (!check(WaitForSingleObject(it.hProcess, 8000) == WAIT_OBJECT_0, "it closes")) return;
    snprintf(at, sizeof at, "1.0\t%s\\Music\\Album 7\\Album 7.wav\r\n", dir); put("ETA\\last.txt", at, strlen(at));
    put("ETA\\player.ini", "[player]\nlibrary=0\norder=0\n", 27);
    check(begins() && OPEN && UNTIL(there(MAIN, SLAB)), "it opens with the covers");
    check(UNTIL(in_middle(0) == L'7'), "and the album of the last song in the middle");
    KEY(VK_RIGHT); still();
    look(L"Later"); Sleep(1000);
    check(in_middle(0) != L'7', "which stays only until you go on");
}
static void moves(void)
{
    press(MAIN, L"More"); press(MENU, L"Tidy Up Library");
    press(TIDY, L"Start"); press(TIDY, L"Move"); UNTIL(there(TIDY, L"Stop"));
    PostMessageW(FindWindowW(TIDY, NULL), WM_CLOSE, 0, 0); UNTIL(box()); answer(IDOK);
    UNTIL(!FindWindowW(TIDY, NULL));
    press(MAIN, L"More"); press(MENU, L"Tidy Up Library"); press(TIDY, L"Start");
    Sleep(1500); put("go", "", 0);
    check(UNTIL(library_has("back.wav")), "the library looks once the files are back, after the window was closed in the middle of a move");
    check(access("two", 0), "nothing else begins before they are");
    if (there(TIDY, L"Start")) press(TIDY, L"Start");
    check(UNTIL(there(TIDY, L"Move")), "and then it does");
    press(TIDY, L"Stop"); UNTIL(there(TIDY, L"Start"));
}
static void rest(void)   /* To Be Sorted alone: only what is sure is ticked, and Skip goes on to its second list */
{
    static const wchar_t *const OTHERS[] = { L"Unpack", L"Duplicates", L"Merge", L"Fix tags", L"Sort", L"Covers" };
    check(UNTIL(there(TIDY, L"To Be Sorted")), "an ETA Meta that knows it has To Be Sorted");
    for (int i = 0; i < 6; i++) press(TIDY, OTHERS[i]);
    press(TIDY, L"Start");
    check(UNTIL(there(TIDY, L"Write 2 Songs")) && there(TIDY, L"Red, Odalys"), "of the wrong track numbers only the sure ones are ticked");
    press(TIDY, L"Write 2 Songs");
    check(UNTIL(there(TIDY, L"Move 1")) && there(TIDY, L"03 So, to Blue, Odalys") && there(TIDY, L"04 No, to Red, Odalys"), "then the songs that lost their album, and one of a mix isn't ticked");
    press(TIDY, L"Skip"); UNTIL(can(L"Start"));
    press(TIDY, L"Start"); UNTIL(there(TIDY, L"Write 2 Songs")); press(TIDY, L"Skip");
    check(UNTIL(there(TIDY, L"Move 1")), "Skip goes on to the second list");
    press(TIDY, L"Skip"); UNTIL(can(L"Start"));
    check(there(TIDY, L"To Be Sorted, Skipped"), "both skipped");
    put("busy", "", 0);
    press(TIDY, L"Start");
    check(UNTIL(there(TIDY, L"To Be Sorted, Not everything was checked")), "a list that couldn't be checked stays said, though the next has nothing to do");
    remove("busy"); UNTIL(can(L"Start"));
    for (int i = 0; i < 6; i++) press(TIDY, OTHERS[i]);
}
static void release_dates(void)
{
    press(TIDY, L"Open Release Dates"); press(TIDY, L"Search Online"); press(TIDY, L"Save 2 Dates");
    check(UNTIL(there(TIDY, L"Album 1, Odalys. Year now: 2009. First release: 1971, Saved")), "the date of an album is saved");
    UNTIL(can(L"Done"));
    press(TIDY, L"Album 1");
    if (UNTIL(there(TIDY, L"Search Again")) && can(L"Search Again")) { press(TIDY, L"Search Again"); UNTIL(!there(TIDY, L"Album 1, Odalys. Year now: 2009. First release: 1971, Saved")); }
    check(there(TIDY, L"Album 1, Odalys. Year now: 2009. First release: 1971, Saved"), "what is saved stays as it is in the files");
    press(TIDY, L"Done"); UNTIL(there(TIDY, L"Start"));
}
static BOOL CALLBACK type(HWND h, LPARAM text) { return !IsWindowVisible(h) || !SendMessageW(h, WM_SETTEXT, 0, text); }
static void key(void)
{
    press(TIDY, L"Discogs Key"); UNTIL(can(L"Save"));
    EnumChildWindows(FindWindowW(TIDY, NULL), type, (LPARAM)L"a key");
    press(TIDY, L"Save");
    check(UNTIL(there(TIDY, L"Save") && !can(L"Save")), "Save is off while the key is checked");
    check(UNTIL(can(L"Save")), "and on again after it");
    press(TIDY, L"Back");
}
static BOOL CALLBACK find_text(HWND h, LPARAM arg)   /* a field that shows has this in it: then it is NULL */
{
    const wchar_t **want = (const wchar_t **)arg;
    wchar_t t[300] = L"";
    if (IsWindowVisible(h)) SendMessageW(h, WM_GETTEXT, sizeof t / sizeof *t, (LPARAM)t);
    if (*want && !wcscmp(t, *want)) *want = NULL;
    return TRUE;
}
static bool field_has(const wchar_t *text) { EnumChildWindows(FindWindowW(TIDY, NULL), find_text, (LPARAM)&text); return !text; }
static void names(void)   /* an album without tags: its songs, and an artist and titles from its names */
{
    press(TIDY, L"" UNTAGGED);
    check(UNTIL(there(TIDY, L"Quiet Room, 0:02") && there(TIDY, L"Paper Moons, 0:02")), "an album shows its songs");
    check(UNTIL(field_has(L"Glass Harbor") && field_has(L"Northern Lines")), "the artist and the title come from its names");
    check(there(TIDY, L"Search for the title " UNTAGGED), "the folder's name is another title");
    press(TIDY, L"Search for the title Tide Tables");
    check(UNTIL(field_has(L"Tide Tables")), "and so is another album by the same artist");
    press(TIDY, L"Back");
}
static bool has_asked(const char *what)
{
    char l[400] = "";
    FILE *f = fopen("asked", "rb");
    if (f) { l[fread(l, 1, sizeof l - 1, f)] = 0; fclose(f); }
    return strstr(l, what);
}
static void at_once(void)   /* the search icon on an album */
{
    remove("asked");
    press(TIDY, L"Search MusicBrainz for the cover of Tide Tables");
    check(UNTIL(has_asked("\tGlass Harbor\tTide Tables")), "the search icon opens an album and asks MusicBrainz at once");
    press(TIDY, L"Back"); UNTIL(there(TIDY, L"Search MusicBrainz")); remove("asked");
    press(TIDY, L"Search MusicBrainz for the cover of " UNTAGGED);
    check(UNTIL(has_asked("\tGlass Harbor\tNorthern Lines")), "for one without tags with the names from its files");
    press(TIDY, L"Back"); UNTIL(there(TIDY, L"Search MusicBrainz"));
}
static void album_art(void)
{
    char p[MAX_PATH + 20];
    CreateDirectoryA("Music\\" UNTAGGED, NULL);
    silence("Music\\" UNTAGGED "\\01 Quiet Room.wav"); silence("Music\\" UNTAGGED "\\02 Paper Moons.wav");
    press(TIDY, L"Open Album Art"); at_once(); names(); press(TIDY, L"Blue, Odalys"); press(TIDY, L"Choose File");
    snprintf(p, sizeof p, "%s\\cover.png", dir);
    UNTIL(box()); Sleep(500);
    bool is = UNTIL(typed(p));
    answer(IDOK);
    if (box()) { PostMessageW(GetDlgItem(box(), IDOK), BM_CLICK, 0, 0); UNTIL(!box()); }
    if (!check(is && !box(), "Windows' dialog takes the picture's name")) { EnumChildWindows(box(), in_dialog, 0); return; }
    UNTIL(can(L"Use This Cover")); press(TIDY, L"Use This Cover");
    check(UNTIL(there(TIDY, L"Undo")), "the user's own picture is used while the player still looks for others");
    check(UNTIL(can(L"Search Online")), "and then a search is still possible");
    press(TIDY, L"Undo"); UNTIL(!can(L"Undo")); UNTIL(can(L"Undo"));   /* it doesn't work, and the folder can't be opened before it does */
    press(TIDY, L"Back"); press(TIDY, L"Blue, Odalys"); Sleep(500);
    check(there(TIDY, L"Blue, Odalys") && !there(TIDY, L"Back"), "no album opens before the last change is undone");
    press(TIDY, L"Done"); UNTIL(there(TIDY, L"Start"));
}

static int total(void)   /* how many albums the slab says there are */
{
    thing t;
    if (!see(MAIN, SLAB, &t)) return -1;
    IAccessible_Release(t.a);
    const wchar_t *at = wcsstr(t.name, L" of ");
    return at ? _wtoi(at + 4) : -1;
}
static unsigned crc(const unsigned char *p, size_t n) { unsigned c = ~0u; while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); } return ~c; }
static unsigned char *big(unsigned char *p, unsigned v) { for (int i = 0; i < 4; i++) p[i] = (unsigned char)(v >> (24 - 8 * i)); return p + 4; }
static void stripes(const char *name)   /* a PNG of 700 x 700, black and white lines of 2: small, it is all grey */
{
    enum { SIDE = 700, RAW = SIDE * (SIDE + 1), BLOCK = 65535 };
    static unsigned char f[RAW + 1000], raw[RAW];
    static const unsigned char head[] = { 137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, SIDE >> 8, SIDE & 255, 0, 0, SIDE >> 8, SIDE & 255, 8, 0, 0, 0, 0 };
    unsigned a = 1, b = 0;
    for (int i = 0; i < RAW; i++) { int x = i % (SIDE + 1); raw[i] = x && (x - 1) / 2 % 2 ? 255 : 0; a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    memcpy(f, head, sizeof head);
    unsigned char *p = big(f + sizeof head, crc(f + 12, 17)), *len = p, *data = p + 4;
    memcpy(data, "IDAT\x78\x01", 6); p = data + 6;
    for (int at = 0; at < RAW; at += BLOCK) {   /* not compressed */
        int n = RAW - at < BLOCK ? RAW - at : BLOCK;
        *p++ = at + n == RAW; *p++ = (unsigned char)n; *p++ = (unsigned char)(n >> 8); *p++ = (unsigned char)~n; *p++ = (unsigned char)(~n >> 8);
        memcpy(p, raw + at, (size_t)n); p += n;
    }
    p = big(p, b << 16 | a);
    big(len, (unsigned)(p - data - 4));
    p = big(p, crc(data, (size_t)(p - data)));
    memcpy(p, "\0\0\0\0IEND\xAE\x42\x60\x82", 12);
    put(name, f, (size_t)(p + 12 - f));
}
static bool sharp(void)   /* the lines on the cover in the middle can be seen: the small one is grey, and in Wine, which only leaves lines out as it shrinks, has wider ones */
{
    HWND h = FindWindowW(MAIN, NULL);
    RECT r;
    int was = 0, changes = 0;
    LONG y = above(200);
    GetClientRect(h, &r);
    HDC c = GetDC(h);
    for (int x = r.right / 2 - 30; x < r.right / 2 + 30; x++) { int g = GetGValue(GetPixel(c, x, y)); changes += abs(g - was) > 100; was = g; }
    ReleaseDC(h, c);
    return changes > 25;
}
static bool is_red(const char *name)   /* the very bytes that song_in puts inside */
{
    unsigned char b[200];
    FILE *f = fopen(name, "rb");
    size_t n = f ? fread(b, 1, sizeof b, f) : 0;
    if (f) fclose(f);
    return n == sizeof RED && !memcmp(b, RED, n);
}
static void covers_step(void)
{
    static const wchar_t *const OFF[] = { L"Unpack", L"Duplicates", L"Merge", L"Fix tags", L"Sort", L"To Be Sorted" };
    song_in("Inside", "one"); song_in("Several", "one"); song_in("Several", "two");
    press(MAIN, L"More"); press(MENU, L"Look for Changed Files");
    UNTIL(shows("Inside", "one", false) && shows("Several", "two", false)); Sleep(1500);
    if (!there(TIDY, L"Start")) { press(MAIN, L"More"); press(MENU, L"Tidy Up Library"); }
    for (int i = 0; i < 6; i++) press(TIDY, OFF[i]);
    press(TIDY, L"Start");
    check(UNTIL(there(TIDY, L"Save 1 Cover")) && there(TIDY, L"one"), "the Covers step finds a cover that is only inside the songs, where the folder has one album");
    check(access("Music\\Inside\\cover.png", 0), "it isn't beside them before the user says so");
    press(TIDY, L"Save 1 Cover"); UNTIL(there(TIDY, L"Start"));
    check(is_red("Music\\Inside\\cover.png") && access("Music\\Inside\\cover.new", 0) && access("Music\\Several\\cover.png", 0), "and saves it there, as it is, and no other");
    for (int i = 0; i < 6; i++) press(TIDY, OFF[i]);
}
static void large_covers(void)
{
    char at[MAX_PATH + 60];
    PostMessageW(FindWindowW(TIDY, NULL), WM_CLOSE, 0, 0); UNTIL(!FindWindowW(TIDY, NULL));   /* it lies over the covers */
    CreateDirectoryA("Music\\Zebra", NULL); silence("Music\\Zebra\\Zebra.wav"); stripes("Music\\Zebra\\cover.png");
    press(MAIN, L"More"); press(MENU, L"Look for Changed Files");
    look_for(L"Zebra"); check(UNTIL(albums(L" of 1")), "an album with fine lines on its cover");
    KEY(VK_ESCAPE);
    check(UNTIL(sharp()), "its cover is sharp once the row stands still");
    Sleep(500);
    PostMessageW(FindWindowW(MAIN, NULL), WM_CLOSE, 0, 0); WaitForSingleObject(it.hProcess, 8000);
    snprintf(at, sizeof at, "1.0\t%s\\Music\\Zebra\\Zebra.wav\r\n", dir); put("ETA\\last.txt", at, strlen(at));
    check(MoveFileA("Music", "Away"), "the disk with the music goes away");
    check(begins() && OPEN && UNTIL(there(MAIN, L"Zebra, ")) && UNTIL(sharp()), "and after a start the cover is still sharp");
    MoveFileA("Away", "Music");
}
static void all_pictures(void)   /* of an open album: its cover, one in a folder of scans, which is there twice, and one inside the song */
{
    #define PANE_KEY(k) PostMessageW(FindWindowW(MENU, NULL), WM_KEYDOWN, k, 0)
    song_in("Book", "Pages"); put("Music\\Book\\cover.png", BLUE, sizeof BLUE);
    CreateDirectoryA("Music\\Book\\Scans", NULL); stripes("Music\\Book\\Scans\\back.png"); put("Music\\Book\\Scans\\front.png", BLUE, sizeof BLUE);
    press(MAIN, L"More"); press(MENU, L"Look for Changed Files");
    look_for(L"Pages"); UNTIL(albums(L" of 1")); KEY(VK_ESCAPE); KEY(VK_RETURN);
    place(L"Cover: show", WM_LBUTTONDOWN, 0.5); place(L"Cover: show", WM_LBUTTONUP, 0.5); Sleep(300);
    check(!there(MENU, L"") && !there(MAIN, SLAB), "a click on the cover of an open album does nothing");
    place(L"Cover: show", WM_LBUTTONDOWN, 0.5); place(L"Cover: show", WM_LBUTTONUP, 0.5); place(L"Cover: show", WM_LBUTTONDBLCLK, 0.5); place(L"Cover: show", WM_LBUTTONUP, 0.5);
    check(UNTIL(there(MENU, L"cover.png, 1 of 3")), "a double-click shows all its pictures, the cover first, and one that is there twice once");
    PANE_KEY(VK_RIGHT); check(UNTIL(there(MENU, L"back.png, 2 of 3")), "then those in a folder of scans");
    PANE_KEY(VK_RIGHT); check(UNTIL(there(MENU, L"In \u201cPages.wav\u201d, 3 of 3")), "and the one inside the song");
    PANE_KEY(VK_ESCAPE); check(UNTIL(!FindWindowW(MENU, NULL)) && !there(MAIN, SLAB), "Escape closes them, and the album stays open");
    KEY(VK_ESCAPE); UNTIL(there(MAIN, SLAB)); KEY(VK_ESCAPE);
}
static void singles(void)   /* loose songs, the album at the end */
{
    CreateDirectoryA("Music\\Unsorted", NULL); CreateDirectoryA("Music\\Unsorted\\Mixes", NULL); CreateDirectoryA("Music\\Unsorted\\Mixes\\F01", NULL); CreateDirectoryA("Music\\Unsorted\\Mixes\\F02", NULL);
    silence("Music\\Unsorted\\Mixes\\F01\\Loose one.wav"); silence("Music\\Unsorted\\Mixes\\F02\\Loose two.wav");   /* where ETA Meta puts what it can't sort */
    press(MAIN, L"More"); press(MENU, L"Look for Changed Files"); UNTIL(library_has("Loose two.wav")); Sleep(1500);
    KEY(VK_END); still(); KEY(VK_RETURN);
    check(UNTIL(there(MAIN, L"To Be Sorted. Some of these songs may belong to an album.")), "Singles offers To Be Sorted");
    press(MAIN, L"To Be Sorted. Some of these");
    check(UNTIL(can(L"Start")), "which opens Tidy Up, and starts nothing");
    press(TIDY, L"Start"); check(UNTIL(there(TIDY, L"Write 2 Songs")), "Start then goes to To Be Sorted alone");
    press(TIDY, L"Stop"); UNTIL(can(L"Start"));
    PostMessageW(FindWindowW(TIDY, NULL), WM_CLOSE, 0, 0); UNTIL(!FindWindowW(TIDY, NULL));
    press(MAIN, L"Don't show this again"); check(UNTIL(!there(MAIN, L"To Be Sorted.")), "it can be closed for good");
    KEY(VK_ESCAPE); UNTIL(there(MAIN, SLAB)); KEY(VK_RETURN); Sleep(500);
    check(there(MAIN, L"Cover: show") && !there(MAIN, L"To Be Sorted."), "and stays closed");
    KEY(VK_ESCAPE); UNTIL(there(MAIN, SLAB));
}
static void notification_area(void)   /* what a click and a right-click on the icon tell the window */
{
    #define ICON(what) PostMessageW(FindWindowW(MAIN, NULL), WM_APP + 3, 1, what)
    HWND h = FindWindowW(MAIN, NULL), over = NULL;
    RECT r;
    char log[600], at[MAX_PATH + 60];
    SYSTEMTIME t;
    PostMessageW(h, WM_CLOSE, 0, 0); WaitForSingleObject(it.hProcess, 8000);   /* Album 3 played last, and was played today */
    snprintf(at, sizeof at, "1.0\t%s\\Music\\Album 3\\Album 3.wav\r\n", dir); put("ETA\\last.txt", at, strlen(at));
    GetSystemTime(&t);
    #define PLAY "{\"key\":\"%s\",\"title\":\"Album 3\",\"artist\":\"\",\"album\":\"Album 3\",\"start\":\"%04d-%02d-%02dT%02d:%02d:%02dZ\",\"seconds\":%d}\n"
    snprintf(log, sizeof log, PLAY PLAY, "\\u001falbum 3\\u001falbum 3", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, 3720, "y", 2020, 1, 1, 1, 1, 1, 60); put("ETA\\listening.jsonl", log, strlen(log));
    if (!check(begins() && OPEN, "it opens")) return;
    h = FindWindowW(MAIN, NULL); still();
    ICON(WM_LBUTTONUP); check(UNTIL(IsIconic(h)), "a click on the icon minimizes the window");
    ICON(WM_LBUTTONUP); check(UNTIL(!IsIconic(h) && IsWindowVisible(h)), "and the next one shows it again");
    GetWindowRect(h, &r);
    over = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP | WS_VISIBLE, r.left - 5, r.top - 5, r.right - r.left + 10, r.bottom - r.top + 10, NULL, NULL, NULL, NULL);
    ICON(WM_LBUTTONUP); Sleep(500); check(!IsIconic(h), "one that is covered isn't minimized");
    DestroyWindow(over);
    ICON(WM_RBUTTONUP);
    check(UNTIL(there(MENU, L"Play")) && there(MENU, L"Stop") && there(MENU, L"Open ETA Player") && there(MENU, L"Exit") && there(MENU, L"Album 3") && there(MENU, L"Played 1 time. Today: 62 minutes"), "a right-click opens the controls, with the last song and what the listening log has on it");
    PostMessageW(FindWindowW(MENU, NULL), WM_KEYDOWN, VK_ESCAPE, 0); UNTIL(!FindWindowW(MENU, NULL)); Sleep(400);
    ShowWindow(h, SW_MINIMIZE); ICON(WM_RBUTTONUP); press(MENU, L"Open ETA Player"); check(UNTIL(!IsIconic(h)), "which show the window, too");
    press(MAIN, L"More"); press(MENU, L"Show in Notification Area"); Sleep(300);
    check(GetPrivateProfileIntA("player", "tray", 1, "ETA\\player.ini") == 0 || GetPrivateProfileIntA("player", "tray", 1, ".\\ETA\\player.ini") == 0, "More takes the icon away");
    press(MAIN, L"More"); press(MENU, L"Show in Notification Area");
}
static void many_files(void)   /* one that hangs holds up only itself: whoever opens it waits for as long as the test has this lock on it. Wine doesn't know such locks */
{
    static OVERLAPPED o;
    DWORD k;
    int was = total();
    if (GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version")) { puts("NOT TRIED: a file that hangs"); return; }
    CreateDirectoryA("Music\\Hangs", NULL); silence("Music\\Hangs\\Hangs.wav");
    CreateDirectoryA("Music\\Reads", NULL); silence("Music\\Reads\\Reads.wav");
    HANDLE h = CreateFileA("Music\\Hangs\\Hangs.wav", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (!check(h != INVALID_HANDLE_VALUE && !DeviceIoControl(h, FSCTL_REQUEST_BATCH_OPLOCK, NULL, 0, NULL, 0, &k, &o) && GetLastError() == ERROR_IO_PENDING, "the test can make a file hang")) return;
    press(MAIN, L"More"); press(MENU, L"Look for Changed Files");
    check(UNTIL(total() == was + 1), "the library shows the other new songs while one file hangs");
    CloseHandle(h);
    check(UNTIL(total() == was + 2), "and that one once it can be read");
}

static const struct { const char *name; void (*run)(void); } PARTS[] = {{ "covers", covers }, { "lost", lost }, { "orders", orders }, { "editions", editions }, { "beside", beside }, { "double_clicks", double_clicks }, { "last_song", last_song }, { "moves", moves }, { "rest", rest }, { "release_dates", release_dates }, { "key", key }, { "album_art", album_art }, { "folder_covers", folder_covers }, { "covers_step", covers_step }, { "large_covers", large_covers }, { "all_pictures", all_pictures }, { "singles", singles }, { "notification_area", notification_area }, { "many_files", many_files } };   /* each goes on from what the ones before left */

static DWORD WINAPI limit(void *a) { (void)a; Sleep(150000); check(false, "all is done in time"); TerminateProcess(it.hProcess, 1); ExitProcess(1); }
int main(int argc, char **argv)
{
    char self[MAX_PATH], exe[MAX_PATH], t[MAX_PATH + 40];
    if (argc > 1 && !strcmp(argv[1], "player")) return eta_meta();
    GetModuleFileNameA(NULL, self, sizeof self);
    if (argc < 2 || !GetFullPathNameA(argv[1], sizeof exe, exe, NULL) || FindWindowW(MAIN, NULL)) { puts("tidy_windows_test.exe <eta-player.exe>, while no ETA Player runs"); return 2; }
    GetTempPathA(sizeof dir, dir);
    snprintf(dir + strlen(dir), sizeof dir - strlen(dir), "eta%llu", GetTickCount64());
    CreateDirectoryA(dir, NULL); SetCurrentDirectoryA(dir); CreateDirectoryA("ETA", NULL); CreateDirectoryA("Music", NULL);
    SetEnvironmentVariableA("LOCALAPPDATA", dir);   /* its settings and its library */
    if (!CopyFileA(exe, "eta-player.exe", FALSE) || !CopyFileA(self, "eta-meta.exe", FALSE)) { puts("can't copy the player"); return 2; }
    static const unsigned char png[] = { 137, 80, 78, 71, 13, 10, 26, 10, 0, 0, 0, 13, 73, 72, 68, 82, 0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0, 144, 119, 83, 222, 0, 0, 0, 12, 73, 68, 65, 84, 120, 218, 99, 248, 207, 192, 0, 0, 3, 1, 1, 0, 247, 3, 65, 67, 0, 0, 0, 0, 73, 69, 78, 68, 174, 66, 96, 130 };   /* one red pixel */
    put("cover.png", png, sizeof png);
    put("Music\\away.txt", "", 0);
    snprintf(t, sizeof t, "ETA library 1\nF\t%s\\Music\nend\n", dir);
    put("ETA\\library.txt", t, strlen(t));
    put("ETA\\player.ini", "[player]\nlibrary=1\norder=0\n", 27);   /* by colour: the bubble is small */
    setlocale(LC_ALL, "");
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    CreateThread(NULL, 0, limit, NULL, 0, NULL);
    if (!begins()) { printf("the player doesn't start: %lu\n", GetLastError()); return 2; }
    if (check(OPEN || OPEN, "the window is there")) for (size_t i = 0; i < sizeof PARTS / sizeof *PARTS; i++) {   /* the first one always: it makes the library */
        bool wanted = argc < 3 || !i;
        for (int k = 2; k < argc; k++) wanted |= !strcmp(argv[k], PARTS[i].name);
        if (wanted) PARTS[i].run();
    }
    TerminateProcess(it.hProcess, 0);
    WaitForSingleObject(it.hProcess, 5000);
    SetCurrentDirectoryA("..");
    snprintf(t, sizeof t, "rmdir /s /q \"%s\"", dir); system(t);
    printf("%s\n", bad ? "FAILED" : "ok   the library and Tidy Up on Windows");
    return bad ? 1 : 0;
}
