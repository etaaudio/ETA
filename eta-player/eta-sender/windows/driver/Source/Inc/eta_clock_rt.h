/* Speakers (ETA)'s play clock, shared by the driver and tests/test_drv_clock.c. SPDX-License-Identifier: MIT
 *
 * Positions are in frames * 10^7 (one frame at 1 Hz per 100 ns tick), so a rate change re-anchors at the
 * exact point reached, fraction and all. Whole frames there would drop up to one frame a change, and
 * eta-send changes the rate several times a second: the clock fell behind the DAC by ~0.1 ms a second. */
#pragma once

#define ETA_CLK_UNIT 10000000ull   /* positions per frame */

/* Where the clock is `hns` after an anchor, at `rate` Hz offset by `ppb`. Exact for 600 hours of one rate at 768 kHz (overflow past 667). */
static inline unsigned long long eta_clk_advance(long long hns, unsigned long rate, long ppb)
{
    unsigned long long s = (unsigned long long)(hns > 0 ? hns : 0) * rate;   /* at the nominal rate */
    long long adj = (long long)(s / 1000000000ull) * ppb + (long long)(s % 1000000000ull) * ppb / 1000000000ll;
    return s + (unsigned long long)adj;   /* |ppb| <= ETA_DRV_PPB_CAP: never below 0 */
}
