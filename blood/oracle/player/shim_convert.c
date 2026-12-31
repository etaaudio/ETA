/* As shim.c: 2.8.1's converter. SPDX-License-Identifier: MIT */
#include "convert.h"
#include "lossy.h"

static conv C;
double c_sin(double x) { return sin(x); }
bool c_conv_open(int32_t p, uint32_t in, bool deep, uint32_t out) { conv_close(&C); return conv_open(&C, (eta_phys)p, in, deep ? ETA_PHYS_S24_3 : ETA_PHYS_S16, out); }
uint32_t c_conv_need(uint32_t n) { return conv_need(&C, n); }
/* The numbers of the low-pass, and how many there are. */
uint32_t c_conv_places(double *to, size_t cap) { uint32_t n = C.l * C.taps; if (n <= cap) memcpy(to, C.h, n * sizeof *to); return n; }
void c_conv_cross(bool on, double db, double hz, double us) { C.cross.on = on; C.cross.feed = (eta_feed){ db, hz, us }; }
void c_conv_off(void) { C.cross.on = false; }
void c_conv_run(const uint8_t *in, size_t bytes, uint8_t *out, size_t room, double gain) { conv_run(&C, in, (uint32_t)(bytes / frame_bytes(C.p)), out, (uint32_t)(room / frame_bytes(C.q)), gain); }
double c_conv_gain(int32_t percent) { return conv_gain(percent); }
int32_t c_conv_try(uint32_t only, uint32_t song, bool lossy, int32_t i)   /* rate * 4 + deep * 2 + dsd; -1: no more */
{
    eta_phys q; uint32_t r; bool dsd;
    return conv_try_as(only, song, lossy, i, &q, &r, &dsd) ? (int32_t)(r * 4 + (q == ETA_PHYS_S24_3) * 2 + dsd) : -1;
}
uint32_t c_conv_dsd(uint32_t rate, bool pcm) { return pcm ? dsd_pcm(rate) : conv_dsd_name(rate); }
uint32_t c_conv_before_dop(const uint8_t *b, size_t bytes) { return conv_before_dop(b, (uint32_t)(bytes / 6)); }
uint8_t c_quiet(int32_t p, uint8_t *b, size_t bytes, uint32_t have, uint8_t mark) { quiet((eta_phys)p, b, have, (uint32_t)(bytes / frame_bytes((eta_phys)p)), &mark); return mark; }
void c_widen(uint8_t *b, size_t bytes) { lossy_widen(b, (uint32_t)(bytes / 8)); }
bool c_is_lossy(const uint8_t *b, size_t bytes) { return lossy_marked(b, bytes); }
