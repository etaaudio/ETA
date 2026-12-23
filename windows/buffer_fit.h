/* How a receiver buffer and a send cycle fit (eta-tui's block_sends, buffer_step and fit_warning), all in us.
 * SPDX-License-Identifier: MIT */
#ifndef BUFFER_FIT_H
#define BUFFER_FIT_H

/* Sends per block of the picture: as few as make 40 blocks or less, and whole blocks when the sends fit evenly. */
static inline unsigned fit_block(unsigned us, unsigned cycle)
{
    unsigned n = us / cycle, even = us % cycle == 0;
    for (unsigned k = 1; k <= n; k++)
        if ((us + cycle * k - 1) / (cycle * k) <= 40 && (!even || n % k == 0)) return k;
    return 1;
}

/* The next size down (dir -1) or up (1) that holds whole sends, two at least; whole ms from 10 up. 0: none. */
static inline unsigned fit_near(unsigned us, unsigned cycle, unsigned min, int dir)
{
    unsigned b = dir > 0 ? us / 125 * 125 + 125 : us ? (us - 1) / 125 * 125 : 0;
    for (; b && b <= 500000; b = dir > 0 ? b + 125 : b - 125)
        if (b % cycle == 0 && b >= min && b >= 2 * cycle && (b < 10000 || b % 1000 == 0)) return b;
    return 0;
}

/* How a buffer and a send cycle play: 0 clear, 1 rare gaps, 2 gaps, 3 broken (the same in eta-tui and EtaPanel.swift).
 * Before there is anything to count it is a forecast: gaps plus times run dry in 20 s, measured on one Raspberry Pi 4 in fast
 * mode with one USB DAC over a cable, the worst run. After 20 s of music the receiver's own count decides. */
static inline int play_forecast(unsigned us, unsigned cycle)   /* sizes between two measured ones play like the smaller */
{
    static const unsigned cyc[6] = { 125, 250, 500, 1000, 2000, 4000 };
    static const struct { unsigned us; unsigned char v[6]; } m[] = {
        { 500, { 3, 3, 3, 3, 3, 3 } },
        { 1000, { 2, 2, 2, 3, 3, 3 } },
        { 2000, { 1, 2, 3, 3, 3, 3 } },
        { 3000, { 1, 1, 0, 1, 3, 3 } },
        { 5000, { 2, 0, 0, 1, 3, 3 } },
        { 10000, { 1, 0, 0, 1, 1, 0 } },
        { 14000, { 0, 0, 1, 1, 1, 0 } },
        { 20000, { 0, 0, 0, 1, 1, 0 } },
        { 50000, { 0, 0, 0, 0, 0, 0 } },
    };
    int r = (int)(sizeof m / sizeof *m) - 1, c = 5;
    while (r >= 0 && m[r].us > us) r--;
    while (c >= 0 && cyc[c] > cycle) c--;
    return us < 2 * cycle || r < 0 || c < 0 ? 3 : m[r].v[c];
}

typedef struct { unsigned us, cycle; double since, base; int counting, known, last, cur; } play_track;

/* Every status: `count` is the stream's gaps and dry moments so far, `now` in s. The first 3 s, the start, don't count. */
static inline int play_update(play_track *p, unsigned us, unsigned cycle, int playing, double count, double now)
{
    if (us != p->us || cycle != p->cycle) { p->us = us; p->cycle = cycle; p->known = p->counting = p->cur = 0; p->since = now; }
    if (!playing || (p->counting && count < p->base)) { p->counting = p->cur = 0; p->since = now; }
    else if (!p->counting) { if (now - p->since >= 3) { p->counting = 1; p->base = count; p->since = now; } }
    else {
        double n = count - p->base;
        p->cur = n < 1 ? 0 : n < 10 ? 1 : n < 100 ? 2 : 3;
        if (now - p->since >= 20) { p->last = p->cur; p->known = 1; p->cur = 0; p->base = count; p->since = now; }
    }
    int l = p->known ? p->last : play_forecast(us, cycle);
    return us < 2 * cycle ? 3 : l > p->cur ? l : p->cur;
}

#endif
