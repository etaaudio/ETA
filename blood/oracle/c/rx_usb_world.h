/* The pretend DAC (rx_pretend_dac.h), steered from the test. Included twice, W(name) apart: 2.8.1's C has one of its own, Blood another.
 * SPDX-License-Identifier: MIT */
#include "rx_pretend_dac.h"
#define HEARD_BYTES (32u << 20)

void W(set)(uint32_t what, int64_t v)
{
    switch (what) {
    case 0: now_ns += (uint64_t)v; break;
    case 1: answer = (int)v; break;
    case 2: exact = v; break;
    case 3: pin = (int)v; break;
    case 4: clock_hz = (uint32_t)v; break;
    case 5: asks = (uint32_t)v; break;
    case 6: settle = (int)v; break;
    case 7: unplugged = v; break;
    case 8: no_transfers = v; break;
    case 9: stuck_clock = v; break;
    case 10: mute = v; break;
    case 11: slow_at = (int)v; break;
    case 12: only[0] = (uint32_t)v; only[1] = (uint32_t)v * 2; break;
    case 13: nheard = 0; longest = 0; if (!heard) heard = malloc(HEARD_BYTES); break;
    case 14: ranges[0] = (uint8_t)v; ranges[1] = (uint8_t)(v >> 8); break;
    case 16: reap_ns = (unsigned)v; break;
    case 17: fails_at = (unsigned)v; packets_done = 0; break;
    case 18: spread = (unsigned)v; break;
    case 15: now_ns = (uint64_t)v; claimed = given_back = asked = 0; alt_now = -1; clock_hz = 48000; break;
    }
}
void W(range)(uint32_t i, uint32_t lo, uint32_t hi, uint32_t step) { range((int)i, lo, hi, step); }
void W(is)(int64_t *o, size_t n)
{
    int64_t v[] = { (int64_t)now_ns, claimed, given_back, alt_now, asked, clock_hz, qn[0], qn[1], longest, (int64_t)nheard, slow_at };
    memcpy(o, v, n * 8 < sizeof v ? n * 8 : sizeof v);
}
const uint8_t *W(heard)(void) { return heard; }
