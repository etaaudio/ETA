/* As shim.c: 2.8.1's file decoders. A decoder is its address, 0 for none. SPDX-License-Identifier: MIT */
#include "eta_decode.h"
#include <stdlib.h>
#include <string.h>

int c_dec_sniff(const uint8_t *b, size_t n) { return (int)eta_dec_sniff(b, n); }

/* out: format, rate, frames. 0: why not is in err, with a NUL */
uint64_t c_dec_open(const uint8_t *file, size_t n, uint64_t *out, size_t outn, uint8_t *err, size_t errn)
{
    uint8_t *ram = malloc(n ? n : 1);
    eta_phys p = 0;
    uint32_t rate = 0;
    uint64_t frames = 0;
    const char *why = NULL;
    if (!ram || outn < 3 || errn < 64) abort();
    memcpy(ram, file, n);
    eta_dec *d = eta_dec_open(ram, n, &p, &rate, &frames, &why);
    if (!d) strncpy((char *)err, why, errn);
    else { out[0] = p; out[1] = rate; out[2] = frames; }
    return (uint64_t)(uintptr_t)d;
}
#define D ((eta_dec *)(uintptr_t)d)
uint32_t c_dec_read(uint64_t d, uint8_t *out, size_t n, uint32_t frames) { (void)n; return eta_dec_read(D, out, frames); }
int c_dec_seek(uint64_t d, uint64_t frame) { return eta_dec_seek(D, frame); }
void c_dec_set_dop(uint64_t d) { eta_dec_set_dop(D); }
int c_dec_set_pcm(uint64_t d, int p, uint32_t rate, uint8_t dither) { return eta_dec_set_pcm(D, (eta_phys)p, rate, dither); }
uint32_t c_dec_damaged(uint64_t d) { return eta_dec_damaged(D); }
void c_dec_close(uint64_t d) { eta_dec_close(D); }
