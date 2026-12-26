/* The Windows player's play modes and what it says of sizes that don't fit: windows/modes.h, as in the Mac's EtaPanel.swift. */
#include "../windows/modes.h"
#include <assert.h>

/* A receiver that takes every command, and eta-send, which refuses a buffer under two sends. */
static int reach(mode m, int buffer, int cycle, int ahead, int min, bool wifi)
{
    want w = want_mode(m, min, wifi, ahead, 0);
    char c[60];
    int n = 0;
    for (double t = 0; t < 7; t++)
        while (want_next(&w, buffer, cycle, ahead, t, c, sizeof c)) {
            double ms; char on[4];
            if (sscanf(c, "cycle %d", &cycle) == 1) assert(2 * cycle <= buffer);
            else if (sscanf(c, "rx buffer %lf", &ms) == 1) { buffer = (int)(ms * 1000 + 0.5); assert(buffer >= 2 * cycle && buffer >= min); }
            else { assert(sscanf(c, "ahead %3s", on) == 1); ahead = !strcmp(on, "on"); }
            n++;
        }
    assert(!w.on && buffer == mode_buffer(m, min, wifi) && cycle == mode_cycle(m, wifi) && (ahead < 0 || ahead == (m == STORED)));
    assert(m == STORED || mode_of(buffer, cycle, min, wifi) == m);
    return n;
}

int main(void)
{
    char t[200];
    for (int m = QUICK; m <= SMOOTH; m++) for (int wifi = 0; wifi < 2; wifi++) for (int b = 0; b < 3; b++) for (int a = -1; a < 2; a++)
        reach((mode)m, (int[]){ 5000, 200000, 500000 }[b], (int[]){ 500, 4000, 1000 }[b], a, 1500, wifi);
    assert(reach(STORED, 5000, 500, 0, 1500, false) == 2);
    assert(mode_buffer(QUICK, 10000, false) == 10000 && mode_buffer(QUICK, 10250, false) == 10500 && mode_of(50000, 500, 10000, false) == OWN);
    want w = want_mode(QUICK, 1500, false, -1, 0);
    assert(want_next(&w, 20000, 500, -1, 0, t, sizeof t) && !strcmp(t, "rx buffer 5") && !want_next(&w, 20000, 500, -1, 1, t, sizeof t) && w.on);   /* once */
    assert(!want_next(&w, 20000, 500, -1, 9, t, sizeof t) && !w.on);   /* the receiver never took it */

    dropouts d = { 0 };
    drops_update(&d, "a", true, 5, 0); drops_update(&d, "a", true, 7, 4); assert(drops_recent(&d, 4) == -1);   /* the start doesn't count */
    drops_update(&d, "a", true, 8, 10); assert(drops_recent(&d, 11) == 1 && drops_recent(&d, 41) == 0);
    drops_update(&d, "b", true, 8, 50); assert(drops_recent(&d, 50) == -1);

    size_choice r[24];
    int n = rows_buffer(20000, 500, 10000, 0, r);
    assert(n > 5 && r[0].us == 10000 && r[n - 1].us == 500000);
    n = rows_buffer(7000, 4000, 1500, 0, r); assert(r[0].us == 7000 && !strcmp(r[0].name, "7 ms"));   /* the one in use stays */
    n = rows_cycle(20000, 500, r); assert(r[0].us == 125 && r[n - 1].us == 4000);
    n = rows_cycle(20000, 750, r); assert(r[3].us == 750);
    assert(!rows_usb(20000, 0, true, 2000, r) && rows_usb(4000, 1000, true, 2000, r) == 6 && r[0].us == 0 && !strcmp(r[0].name, "Automatic: now 1 ms"));

    assert(!fit_problem(20000, 500, 1000) && fit_problem(20000, 3000, 0) && strstr(fit_problem(5000, 4000, 0), "over half") && strstr(fit_problem(3000, 500, 0), "very small"));
    assert(!strcmp(fit_ratio(500, 1000, t, sizeof t), "2 sends make 1 USB piece") && !strcmp(fit_ratio(1000, 250, t, sizeof t), "1 send makes 4 USB pieces"));
    assert(fit_window(20000, 500, 1000) == 4000 && fit_window(3000, 4000, 0) == 3000 && fit_window(20000, 4000, 125) == 4000);
    /* 4 ms sends: 6 ms doesn't fit, 8 does (and 4 can't hold two) */
    assert(fit_near(6000, 4000, 1000, 1) == 8000 && !fit_near(6000, 4000, 1000, -1) && fit_near(11000, 250, 1000, 1) == 12000 && fit_near(10000, 250, 1000, -1) == 9750 && !fit_near(500000, 500, 1000, 1));
    assert(!fit_card(20000, 500, 1500, t, sizeof t)[0] && strstr(fit_card(21000, 4000, 1500, t, sizeof t), "20 or 24 ms") && strstr(fit_card(5000, 4000, 1500, t, sizeof t), "8 ms or more"));
    assert(fit_samples(20000, 44100) == 882 && fit_samples(500000, 768000) == 384000);
    puts("ok   modes: every mode is reached, dropouts, and sizes that fit");
}
