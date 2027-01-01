/* The ways to play, and how a receiver's buffer, the send cycle and the USB cycle fit together (the Mac's EtaPanel.swift). All sizes in us.
 * And what the window makes of eta-send's status: it comes once a second, and what the user just chose isn't in it yet. Header-only and portable: tests/test_modes.c. SPDX-License-Identifier: MIT */
#ifndef MODES_H
#define MODES_H
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

typedef enum { QUICK, EVERYDAY, SMOOTH, STORED, OWN } mode;   /* OWN: values of the user's own */

/* Everyday on Wi-Fi: WIFI_CYCLE_US and WIFI_BUFFER_US of eta-send/switch.h, which eta-send also sets by itself. */
static inline int mode_cycle(mode m, bool wifi) { return m == SMOOTH ? 1000 : m != QUICK && wifi ? 4000 : 500; }
/* The shortest one the receiver allows, in whole sends, if it can't go this low. */
static inline int mode_buffer(mode m, int min, bool wifi)
{
    int c = mode_cycle(m, wifi), us = m == QUICK ? 5000 : m == SMOOTH ? 500000 : wifi ? 200000 : 20000, up = (min + c - 1) / c * c;
    return us > up ? us : up;
}
static inline mode mode_of(int buffer, int cycle, int min, bool wifi)
{
    static const mode ALL[] = { EVERYDAY, SMOOTH, QUICK };
    for (int i = 0; i < 3; i++) if (mode_cycle(ALL[i], wifi) == cycle && mode_buffer(ALL[i], min, wifi) == buffer) return ALL[i];
    return OWN;
}

/* A mode on its way to the receiver, each command once: eta-send refuses a buffer under two sends, so what makes room goes first. */
typedef struct { bool on, sent_buffer, sent_cycle, sent_ahead; int buffer, cycle, ahead; double until; } want;   /* ahead: -1 the sender doesn't know it */
static inline want want_mode(mode m, int min, bool wifi, int ahead, double now)
{
    return (want){ .on = true, .buffer = mode_buffer(m, min, wifi), .cycle = mode_cycle(m, wifi), .ahead = ahead < 0 ? -1 : m == STORED, .until = now + 8 };
}
static inline bool want_on(want *w, double now) { return w->on = w->on && now <= w->until; }   /* a status that stays the same isn't heard, so ask for the time too */
/* The next command to cmd; false: none now. w->on goes off once the receiver holds it, or after 8 s. */
static inline bool want_next(want *w, int buffer, int cycle, int ahead, double now, char *cmd, size_t cap)
{
    if (!want_on(w, now)) return false;
    if (buffer == w->buffer && cycle == w->cycle && (w->ahead < 0 || ahead == w->ahead)) { w->on = false; return false; }
    if (w->ahead >= 0 && !w->sent_ahead && ahead == !w->ahead && (!w->ahead || (buffer == w->buffer && cycle == w->cycle))) {   /* songs stop going ahead first, and start doing so last */
        w->sent_ahead = true;
        snprintf(cmd, cap, "ahead %s", w->ahead ? "on" : "off");
        return true;
    }
    if (cycle > w->cycle || buffer == w->buffer) {   /* shorter sends first, longer ones last */
        if (w->sent_cycle || cycle == w->cycle) return false;
        w->sent_cycle = true;
        snprintf(cmd, cap, "cycle %d", w->cycle);
        return true;
    }
    if (w->sent_buffer) return false;
    w->sent_buffer = true;
    snprintf(cmd, cap, "rx buffer %g", w->buffer / 1000.0);
    return true;
}

/* What the user chose counts and shows at once, until eta-send says the same or the time is over: the next click goes on from it, not from a status made before it. */
typedef struct { int is; double until; } asked;
static inline int asked_now(asked *a, int says, double now) { if (a->is == says || now >= a->until) a->until = 0; return a->until > 0 ? a->is : says; }
/* The switch for the sound modes, for one setting: what to ask for. *kept: what was chosen, for the next time. */
static inline int asked_switch(bool on, int is, int *kept, int n, int first, int off)
{
    if (!on) { *kept = is; return off; }
    return *kept >= 0 && *kept < n ? *kept : first;
}
/* The same for the receivers, or the DACs, that play together, the one that leads first. sel: what a command calls it. until 0: they are as eta-send says. */
typedef struct { struct { char id[80], sel[80]; } on[24]; int n; double until; } chosen;
static inline int chosen_at(const chosen *c, const char *id, const char *sel) { int i = c->n; while (i-- && strcmp(c->on[i].id, id) && strcmp(c->on[i].sel, sel)) {} return i; }   /* -1: off. A receiver has another id once it answers */
static inline void chosen_add(chosen *c, const char *id, const char *sel)
{
    if (c->n == 24) return;
    snprintf(c->on[c->n].id, 80, "%s", id); snprintf(c->on[c->n++].sel, 80, "%s", sel);
}
static inline void chosen_hear(chosen *c, const chosen *says, double now)
{
    bool same = c->n == says->n;
    for (int i = 0; i < says->n; i++) same &= chosen_at(c, says->on[i].id, says->on[i].sel) >= 0;
    if (same || now >= c->until) { *c = *says; c->until = 0; }
}
/* One more (only: and none of the others), or one less. list: all of them, for the command; false: none would be left. */
static inline bool chosen_switch(chosen *c, const char *id, const char *sel, bool on, bool only, double now, const char *between, char *list, size_t cap)
{
    int at = chosen_at(c, id, sel);
    size_t k = 0;
    if (!on && c->n < 2) return false;
    if (only) c->n = 0; else if (at >= 0) { memmove(&c->on[at], &c->on[at + 1], (size_t)(c->n - at - 1) * sizeof c->on[0]); c->n--; }
    if (on) chosen_add(c, id, sel);   /* the new one last: the clock stays with the one that leads */
    for (int i = 0; i < c->n && k < cap; i++) k += (size_t)snprintf(list + k, cap - k, "%s%s", i ? between : "", c->on[i].sel);
    c->until = now + 4;
    return true;
}

/* Dropouts of the stream that plays: warn for 30 s after the last one. The first 3 s, the start, don't count. */
typedef struct { char key[160]; double since, last, seen; bool counting, any; } dropouts;
static inline void drops_update(dropouts *d, const char *key, bool playing, double count, double now)
{
    if (strcmp(key, d->key) || !playing || (d->counting && count < d->seen)) { snprintf(d->key, sizeof d->key, "%s", key); d->counting = d->any = false; d->since = now; }
    if (!playing) return;
    if (!d->counting) { if (now - d->since >= 3) { d->counting = true; d->seen = count; } return; }
    if (count > d->seen) { d->any = true; d->last = now; d->seen = count; }
}
static inline int drops_recent(const dropouts *d, double now) { return !d->any ? -1 : now - d->last < 30; }   /* -1: none since this stream or setting began */

/* eta-send's queue came to its end, and wasn't stopped: the last status was near the end of a song. Of any song, for eta-send passes over those it can't open and says nothing of the last ones. */
static inline bool queue_over(bool was_playing, int index, double at, double lasts) { return was_playing && index >= 0 && lasts > 0 && at > lasts - 3; }
/* The last song goes on where it was. eta-send says 0 until it has gone to the place it was sent to, so within a song a 0 says nothing. */
static inline double place_keep(bool same, double at, double says) { return same && says <= 0 ? at : says; }
/* Another song is saved at once, its place every 5 s: the PC may go off at any time. */
static inline bool place_due(bool same, double at, double saved) { return !same || fabs(at - saved) >= 5; }
/* Where the song starts. lasts 0: not known yet. Not behind its end: another file may have its name by now. */
static inline double place_start(double at, double lasts) { return lasts > 0 && at >= lasts ? 0 : at; }
/* "skipped <song>: <why>" stays in the status until the next queue. It shows while the song after it plays. */
typedef struct { char error[600]; int index; } skip;
static inline bool skip_shows(skip *s, const char *error, int index)
{
    if (strcmp(s->error, error)) { snprintf(s->error, sizeof s->error, "%s", error); s->index = index; }
    return error[0] && index == s->index;
}

/* Pairs that had thousands of gaps a minute from a Mac to a Pi 4, on one direct cable: the choices leave them out. */
static inline bool fit_plays(int buffer, int cycle) { return buffer > 1000 && (buffer > 2000 || 4 * cycle <= buffer); }

typedef struct { int us; const char *name; } size_row;
static const size_row CYCLES[] = { { 125, "125 \xC2\xB5s: for small buffers" }, { 250, "250 \xC2\xB5s: steadiest on cable" }, { 500, "500 \xC2\xB5s: default" }, { 1000, "1 ms" }, { 2000, "2 ms: less work for the PC" }, { 3000, "3 ms" }, { 4000, "4 ms: Wi-Fi" } };
static const size_row BUFFERS[] = { { 1500, "1.5 ms: may click" }, { 2000, "2 ms: may click" }, { 3000, "3 ms: may click" }, { 4000, "4 ms: may click" }, { 5000, "5 ms: may click" }, { 6000, "6 ms: may click" },
                                    { 10000, "10 ms: real-time kernel" }, { 12000, "12 ms" }, { 20000, "20 ms" }, { 24000, "24 ms" }, { 30000, "30 ms: cable, quiet network" }, { 48000, "48 ms" }, { 50000, "50 ms: default" },
                                    { 96000, "96 ms" }, { 100000, "100 ms: busy network" }, { 150000, "150 ms" }, { 200000, "200 ms: Wi-Fi" }, { 300000, "300 ms: weak Wi-Fi" }, { 500000, "500 ms: most reliable" } };
typedef struct { int us; char name[48]; } size_choice;

static inline int rows_put(size_choice *out, int n, int us, const char *name)   /* in order; name NULL: just its size */
{
    int i = n;
    while (i > 0 && out[i - 1].us > us) { out[i] = out[i - 1]; i--; }
    out[i].us = us;
    if (name) snprintf(out[i].name, sizeof out[i].name, "%s", name); else snprintf(out[i].name, sizeof out[i].name, "%g ms", us / 1000.0);
    return n + 1;
}
/* What fits the other choices, and always the one in use. out: 24 places. */
static inline int rows_cycle(int buffer, int cycle, size_choice *out)
{
    int n = 0; bool in = false;
    for (size_t i = 0; i < sizeof CYCLES / sizeof *CYCLES; i++) {
        int us = CYCLES[i].us;
        if (us == cycle) in = true;
        if (us == cycle || (2 * us <= buffer && buffer % us == 0 && fit_plays(buffer, us))) n = rows_put(out, n, us, CYCLES[i].name);
    }
    return in ? n : rows_put(out, n, cycle, NULL);
}
static inline int rows_buffer(int buffer, int cycle, int min, int usb, size_choice *out)   /* usb 0: automatic, which follows the buffer */
{
    int n = 0; bool in = false;
    if (min < 2 * cycle) min = 2 * cycle;
    for (size_t i = 0; i < sizeof BUFFERS / sizeof *BUFFERS; i++) {
        int us = BUFFERS[i].us;
        if (us == buffer) in = true;
        if (us == buffer || (us >= min && us % cycle == 0 && fit_plays(us, cycle) && (!usb || 2 * usb > us || us % usb == 0))) n = rows_put(out, n, us, BUFFERS[i].name);
    }
    return in ? n : rows_put(out, n, buffer, NULL);
}
static inline int rows_usb(int buffer, int usb, bool automatic, int most, size_choice *out)
{
    static const int ALL[] = { 125, 250, 500, 1000, 2000, 5000, 10000 };
    if (!usb) return 0;
    int n = 1;
    out[0].us = 0;
    if (automatic) snprintf(out[0].name, sizeof out[0].name, "Automatic: now %g ms", usb / 1000.0); else snprintf(out[0].name, sizeof out[0].name, "Automatic");
    for (size_t i = 0; i < sizeof ALL / sizeof *ALL; i++) if ((!automatic && ALL[i] == usb) || (ALL[i] <= most && 2 * ALL[i] <= buffer && buffer % ALL[i] == 0)) n = rows_put(out, n, ALL[i], NULL);
    return n;
}

/* The time that every row of the picture shows: a few of the larger pieces. All of it would be stripes. */
static inline int fit_window(int buffer, int cycle, int usb)
{
    int big = cycle > usb ? cycle : usb, small = usb && usb < cycle ? usb : cycle, w = 4 * big < 16 * small ? 4 * big : 16 * small;
    if (w < big) w = big;
    return w < buffer ? w : buffer;
}
static inline const char *fit_ratio(int cycle, int usb, char *out, size_t cap)
{
    if (!usb) snprintf(out, cap, "These settings fit together");
    else if (cycle < usb) snprintf(out, cap, "%g sends make 1 USB piece", (double)usb / cycle);
    else if (cycle > usb) snprintf(out, cap, "1 send makes %g USB pieces", (double)cycle / usb);
    else snprintf(out, cap, "1 send makes 1 USB piece");
    return out;
}
/* What clashes, the worst first; NULL: nothing. 3 ms: measured on a Pi 4 over the cable, 2 gaps in 20 s, and 35 with 2 ms. */
static inline const char *fit_problem(int buffer, int cycle, int usb)
{
    return 2 * cycle > buffer ? "Each send is more than half the buffer. Choose a shorter send cycle or a larger buffer."
         : 2 * usb > buffer ? "Each USB piece is more than half the buffer. Choose a shorter USB cycle or a larger buffer."
         : buffer <= 3000 ? "The buffer is very small. In our tests, the sound had gaps at 3 ms or less."
         : buffer % cycle ? "The sends don't fill the buffer evenly. Music can still play."
         : usb && buffer % usb ? "The USB pieces don't fill the buffer evenly. Music can still play." : NULL;
}
/* The next size down (dir -1) or up (1) that holds whole sends, two at least; whole ms from 10 up. 0: none. */
static inline int fit_near(int us, int cycle, int min, int dir)
{
    int b = dir > 0 ? us / 125 * 125 + 125 : (us - 1) / 125 * 125;
    for (; b > 0 && b <= 500000; b += 125 * dir) if (b % cycle == 0 && b >= min && b >= 2 * cycle && (b < 10000 || b % 1000 == 0)) return b;
    return 0;
}
/* For the card, without the picture: what is wrong and what would fit; "" when the sends fit. */
static inline const char *fit_card(int buffer, int cycle, int min, char *out, size_t cap)
{
    int lo = fit_near(buffer, cycle, min, -1), hi = fit_near(buffer, cycle, min, 1);
    if (buffer < 2 * cycle) snprintf(out, cap, "This buffer is too small for two sends. Choose %g ms or more, or a shorter send cycle.", 2 * cycle / 1000.0);
    else if (buffer % cycle == 0) out[0] = 0;
    else if (lo && hi) snprintf(out, cap, "Music still plays, but the sends don't fit evenly. %g or %g ms would fit.", lo / 1000.0, hi / 1000.0);
    else snprintf(out, cap, "Music still plays, but the sends don't fit evenly. %g ms would fit.", (lo ? lo : hi) / 1000.0);
    return out;
}
static inline int fit_samples(int us, int rate) { return (int)(((long long)us * rate + 500000) / 1000000); }
#endif
