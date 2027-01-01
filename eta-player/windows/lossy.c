/* The decoder of this PC's own outputs, for eta-send's player.c: the linker puts these in the place of eta_dec_open and so on (Makefile). A song that decode.c marked as lossy
 * comes in the format of lossy.h. mac/App/OutputFiles.c is its counterpart. Plain C: tests/lossy_test.c. SPDX-License-Identifier: MIT */
#include "lossy.h"
#include "eta_decode.h"

eta_dec *__real_eta_dec_open(uint8_t *ram, size_t size, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err);
uint32_t __real_eta_dec_read(eta_dec *d, uint8_t *out, uint32_t frames);
void __real_eta_dec_close(eta_dec *d);
eta_dec *__wrap_eta_dec_open(uint8_t *ram, size_t size, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err)
{
    bool is = lossy_marked(ram, size);
    eta_dec *d = __real_eta_dec_open(ram, size, phys, rate, frames, err);
    if (d && is && *phys == ETA_PHYS_S24_3 && lossy_add(d)) *phys = ETA_PHYS_S24_4;
    return d;
}
uint32_t __wrap_eta_dec_read(eta_dec *d, uint8_t *out, uint32_t frames)
{
    uint32_t n = __real_eta_dec_read(d, out, frames);
    if (lossy_is(d)) lossy_widen(out, n);
    return n;
}
void __wrap_eta_dec_close(eta_dec *d) { lossy_gone(d); __real_eta_dec_close(d); }
