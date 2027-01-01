// SPDX-License-Identifier: MIT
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

/* Receivers or DACs a b c d, of which eta-send says that these are on; the click at `now` on one of them. */
static chosen says_on(const char *ids) { chosen c = { 0 }; for (; *ids; ids++) { char id[2] = { *ids, 0 }, sel[3] = { 'r', *ids, 0 }; chosen_add(&c, id, sel); } return c; }
static const char *click(chosen *c, char which, bool on, bool only, double now)
{
    static char l[100];
    char id[2] = { which, 0 }, sel[3] = { 'r', which, 0 };
    return chosen_switch(c, id, sel, on, only, now, ",", l, sizeof l) ? l : "";
}
static void switches(void)
{
    chosen c = { 0 }, a = says_on("a"), ab = says_on("ab"), abc = says_on("abc"), now = says_on("cab");
    chosen_hear(&c, &a, 0);
    assert(!strcmp(click(&c, 'b', true, false, 1), "ra,rb") && !strcmp(click(&c, 'c', true, false, 1.3), "ra,rb,rc"));   /* before eta-send says anything of the first */
    chosen_hear(&c, &a, 2); chosen_hear(&c, &ab, 3); assert(c.n == 3 && chosen_at(&c, "c", "") == 2);   /* one from before them, and one from between them */
    chosen_hear(&c, &now, 4); assert(c.n == 3 && !c.until && !strcmp(c.on[0].id, "c"));   /* it has all of them, in its own order */
    chosen_hear(&c, &a, 4.5); assert(c.n == 1);   /* and what it says counts again */
    chosen_hear(&c, &abc, 5);
    assert(!strcmp(click(&c, 'a', false, false, 5), "rb,rc") && !strcmp(click(&c, 'b', false, false, 5.2), "rc") && !click(&c, 'c', false, false, 5.4)[0] && c.n == 1);   /* one stays on */
    assert(!strcmp(click(&c, 'a', true, false, 5.6), "rc,ra") && !strcmp(click(&c, 'b', true, true, 5.8), "rb"));
    chosen_hear(&c, &abc, 9.7); assert(c.n == 1); chosen_hear(&c, &abc, 9.9); assert(c.n == 3 && !c.until);   /* it never did it */
    chosen_hear(&c, &a, 10); click(&c, 'b', true, false, 10); snprintf(ab.on[1].id, sizeof ab.on[1].id, "its own number"); chosen_hear(&c, &ab, 11); assert(!c.until);

    /* The sound modes on, and off again before eta-send says so: dither goes off, and stays chosen. */
    asked d = { 0 };
    int kept = 1, status = 0, to = asked_switch(true, asked_now(&d, status, 0), &kept, 3, 1, 2);
    assert(to == 1); d = (asked){ to, 2 };
    int is = asked_now(&d, status, 0.5); to = asked_switch(false, is, &kept, 3, 1, 2);
    assert(is == 1 && to == 2 && kept == 1); d = (asked){ to, 2.5 };
    assert(asked_now(&d, 1, 1) == 2 && asked_now(&d, 2, 1.5) == 2 && asked_now(&d, 1, 1.6) == 1);
    d = (asked){ 1, 2 }; assert(asked_now(&d, 0, 1.9) == 1 && asked_now(&d, 0, 2) == 0);   /* 2 s at most */
    kept = 7; assert(asked_switch(true, 0, &kept, 3, 1, 2) == 1 && asked_switch(false, 2, &kept, 3, 1, 2) == 2 && kept == 2 && asked_switch(true, 0, &kept, 3, 1, 2) == 2);   /* dither that was off stays off */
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
    w = want_mode(SMOOTH, 1500, false, -1, 0);
    assert(want_next(&w, 50000, 1000, -1, 1, t, sizeof t) && !want_next(&w, 50000, 1000, -1, 2, t, sizeof t) && want_on(&w, 8) && !want_on(&w, 8.1));   /* its buffer got lost, and no other status comes */
    switches();
    assert(queue_over(true, 11, 200, 202) && queue_over(true, 10, 200, 202) && !queue_over(true, 11, 90, 202) && !queue_over(false, 11, 202, 202) && !queue_over(true, -1, 0, 0));   /* 10: the last song can't be opened */
    assert(place_keep(true, 90, 0) == 90 && place_keep(true, 90, 91) == 91 && place_keep(true, 90, 3) == 3 && place_keep(false, 90, 0) == 0);   /* 0 until the seek is carried out; and the user went back in it */
    assert(!place_due(true, 94.9, 90) && place_due(true, 95, 90) && place_due(true, 3, 90) && place_due(false, 90, 90));
    assert(place_start(90, 200) == 90 && place_start(90, 0) == 90 && place_start(200, 200) == 0 && place_start(201, 200) == 0 && place_start(0, 200) == 0);
    skip sk = { 0 };
    assert(!skip_shows(&sk, "", 0) && skip_shows(&sk, "skipped a", 2) && skip_shows(&sk, "skipped a", 2) && !skip_shows(&sk, "skipped a", 3) && skip_shows(&sk, "skipped b", 5));
    assert(!skip_shows(&sk, "", 0) && skip_shows(&sk, "skipped b", 1));   /* another queue */
    char longest[600]; memset(longest, 'x', 599); longest[599] = 0;
    assert(skip_shows(&sk, longest, 1) && !skip_shows(&sk, longest, 2));   /* as long as the window takes */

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

    assert(!fit_problem(20000, 500, 1000) && fit_problem(20000, 3000, 0) && strstr(fit_problem(5000, 4000, 0), "more than half") && strstr(fit_problem(3000, 500, 0), "very small"));
    assert(!strcmp(fit_ratio(500, 1000, t, sizeof t), "2 sends make 1 USB piece") && !strcmp(fit_ratio(1000, 250, t, sizeof t), "1 send makes 4 USB pieces"));
    assert(fit_window(20000, 500, 1000) == 4000 && fit_window(3000, 4000, 0) == 3000 && fit_window(20000, 4000, 125) == 4000);
    /* 4 ms sends: 6 ms doesn't fit, 8 does (and 4 can't hold two) */
    assert(fit_near(6000, 4000, 1000, 1) == 8000 && !fit_near(6000, 4000, 1000, -1) && fit_near(11000, 250, 1000, 1) == 12000 && fit_near(10000, 250, 1000, -1) == 9750 && !fit_near(500000, 500, 1000, 1));
    assert(!fit_card(20000, 500, 1500, t, sizeof t)[0] && strstr(fit_card(21000, 4000, 1500, t, sizeof t), "20 or 24 ms") && strstr(fit_card(5000, 4000, 1500, t, sizeof t), "8 ms or more"));
    assert(fit_samples(20000, 44100) == 882 && fit_samples(500000, 768000) == 384000);
    puts("ok   modes: every mode is reached, dropouts, sizes that fit, quick clicks, and where the last song goes on");
}
