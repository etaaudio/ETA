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

#endif
