/* The ETA tab of the Windows sound settings: its own code (win_stub.h) against a pretend eta-send (pretend_send.h).
 * tab_check.c shows the real page on Windows. SPDX-License-Identifier: MIT */
#include "win_stub.h"
#include "pretend_send.h"
#define socket(...) 1
#define connect(...) (up ? 0 : -1)
#define setsockopt(s, l, o, v, n) ((void)(v))
#define send(s, b, n, f) hear(b, n)
#define recv(s, b, n, f) reply(b, n)
static bool up;
static void hear(const char *b, int n);
static int reply(char *b, int cap);
#include "proppage.c"

uint64_t win_ms;
LONG_PTR win_result;
static char said[300];   /* the last message box */
int MessageBoxA(HWND w, const char *text, const char *title, UINT flags) { (void)w; (void)title; (void)flags; snprintf(said, sizeof said, "%s", text); return 0; }

void Sleep(unsigned long ms) { for (; ms; ms--) { win_ms++; a_ms(); } }

static char line[100];
static void hear(const char *b, int n) { strncat(line, b, (size_t)n); }
static int reply(char *b, int cap)
{
    int n = snprintf(b, (size_t)cap, "%s", answer(line));
    line[0] = 0;
    return n;
}

/* ---- the page's boxes ---- */
static struct { int n, sel; bool on; } box[2];
LRESULT SendDlgItemMessageA(HWND d, int id, UINT msg, WPARAM w, LPARAM l)
{
    (void)d; (void)l;
    int i = id == IDC_BUFFER;
    if (msg == CB_RESETCONTENT) { box[i].n = 0; box[i].sel = -1; }
    if (msg == CB_ADDSTRING) box[i].n++;
    if (msg == CB_SETCURSEL) box[i].sel = (int)w;
    return box[i].sel;
}
BOOL EnableWindow(HWND w, BOOL on) { return box[(intptr_t)w == IDC_BUFFER].on = on; }

#define check(x) do { if (!(x)) { printf("line %d: %s; cycle %u us, buffer %u us; the page says \"%s\"\n", __LINE__, #x, cycle, buffer, said); exit(1); } } while (0)

static void refresh(void) { page_proc(NULL, WM_COMMAND, IDC_REFRESH, 0); }
static bool set(unsigned c, unsigned b)   /* chosen in the boxes (0: left alone), then Apply. True: the page took it */
{
    for (int i = 0; c && i < box[0].n; i++) if (CYCLES[i] == c) box[0].sel = i;
    for (int i = 0; b && i < box[1].n; i++) if (BUFFERS[buf_first + (size_t)i] == b) box[1].sel = i;
    said[0] = 0;
    page_proc(NULL, WM_NOTIFY, 0, (LPARAM)&(NMHDR){ PSN_APPLY });
    bool took = win_result == PSNRET_NOERROR;
    Sleep(1000);
    return took;
}

int main(void)
{
    page_proc(NULL, WM_INITDIALOG, 0, 0);   /* eta-send isn't running yet */
    check(!box[0].on && !box[1].on);
    up = true;
    publish();
    refresh();
    check(box[1].on);
    check(box[0].on);
    paired = false;
    publish();
    refresh();
    check(box[0].on && !box[1].on);
    paired = true;
    publish();
    refresh();

    check(set(4000, 200000) && cycle == 4000 && buffer == 200000);   /* longer sends wait for the larger buffer */
    refresh();
    check(set(500, 10000) && cycle == 500 && buffer == 10000);       /* and a smaller buffer for the shorter ones */
    refresh();
    check(set(1000, 5000) && set(500, 20000) && cycle == 500 && buffer == 20000);   /* without a Refresh too */

    lost = true;   /* the page says so, and the next Apply asks again */
    check(!set(0, 50000) && said[0] && buffer == 20000);
    lost = false;
    check(set(0, 50000) && buffer == 50000);
    refuses = true;
    check(!set(0, 100000) && strstr(said, "refused") && buffer == 50000);
    refuses = false;
    check(set(0, 5000) && !set(4000, 0) && strstr(said, "twice") && cycle == 500 && buffer == 5000);   /* they don't fit: neither changes */
    check(!set(4000, 0));
    refresh();

    cycle = 750, buffer = 100000;   /* `eta-send --cycle 750`: not in the box, which shows the next smaller one */
    publish();
    refresh();
    check(set(0, 200000) && cycle == 750 && buffer == 200000);   /* only what was chosen changes */
    refresh();
    buffer = 300000;   /* another computer sets it meanwhile */
    check(set(1000, 0) && cycle == 1000 && buffer == 300000);
    cycle = 4000, buffer = 5000;   /* on the receiver itself */
    publish();
    refresh();
    unsigned n = sets;
    check(set(0, 0) && sets == n && !said[0]);   /* OK with nothing chosen closes the dialog */

    up = false;
    check(!set(500, 0) && strstr(said, "answer"));
    puts("the ETA tab: ok");
    return 0;
}
