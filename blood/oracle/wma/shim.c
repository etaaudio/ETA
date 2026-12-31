/* 2.8.1's own WMA decoder behind plain functions, for the tests to call with the same files as the Blood code. A reader is its address, 0 for none. SPDX-License-Identifier: MIT */
#include "Wma.c"

/* out: rate, channels, frames, and 1 if a packet has no room for its own head: then this one can write past its end. err: why not, with a NUL */
uint64_t c_wma_open(const uint8_t *file, size_t n, uint64_t *out, size_t outn, uint8_t *err, size_t errn)
{
    eta_wma_info t;
    const char *why = NULL;
    if (outn < 4 || errn < 64) abort();
    eta_wma *w = eta_wma_open(file, n, &t, &why);
    if (!w) { strncpy((char *)err, why, errn); return 0; }
    out[0] = (uint64_t)t.rate; out[1] = (uint64_t)t.channels; out[2] = t.frames;
    out[3] = w->reservoir && w->align * 8 < 8 + w->core->offset_bits + 3;
    return (uint64_t)(uintptr_t)w;
}
#define W ((eta_wma *)(uintptr_t)w)
uint32_t c_wma_read(uint64_t w, float *out, size_t n, uint32_t frames) { return n < (size_t)frames * (size_t)W->ch ? UINT32_MAX : (uint32_t)eta_wma_read(W, out, frames); }
int c_wma_seek(uint64_t w, uint64_t frame) { return eta_wma_seek(W, frame); }
void c_wma_close(uint64_t w) { eta_wma_close(W); }

/* What streams of a kind have, for who writes one. out: a frame's bits (as a power of 2), the bits a packet's head says a place with, the first coefficient, 1 for noise, which tables (0 to 2), how many
 * sizes; then for each: its samples, where its coefficients end, its bands, its noise bands and how wide each is (25). 0: no such stream */
int c_wma_kind(uint64_t version, uint64_t rate, uint64_t ch, uint64_t bitrate, uint64_t align, uint64_t flags, uint64_t *out, size_t outn)
{
    wma_core *c = wma_core_open((int)version, (int)rate, (int)ch, (int)bitrate, (int)align, (int)flags);
    if (!c || outn < 6 + 5 * 29) { wma_core_close(c); return 0; }
    *out++ = (uint64_t)c->long_bits; *out++ = (uint64_t)c->offset_bits + 3; *out++ = (uint64_t)c->start; *out++ = c->noisy;
    *out++ = c->coef[0].c == COEF0 ? 0 : c->coef[0].c == COEF2 ? 1 : 2; *out++ = (uint64_t)c->nsizes;
    for (int k = 0; k < c->nsizes; k++) {
        const size_ *s = &c->size[k];
        *out++ = (uint64_t)s->len; *out++ = (uint64_t)s->end; *out++ = (uint64_t)s->nbands; *out++ = (uint64_t)s->nhigh;
        for (int i = 0; i < BANDS; i++) *out++ = s->highs[i];
    }
    wma_core_close(c);
    return 1;
}

/* How many of a file's packets have sound that can be played, and how many it has: high and low half */
uint64_t c_wma_good(const uint8_t *file, size_t n)
{
    eta_wma *w = eta_wma_open(file, n, NULL, NULL);
    uint64_t good = 0, all = w ? w->packets : 0;
    const float *x;
    for (size_t i = 0; i < all && !(w->reservoir && w->align * 8 < 8 + w->core->offset_bits + 3); i++) good += wma_core_put(w->core, w->data + i * (size_t)w->align, &x) >= 0;
    eta_wma_close(w);
    return good << 32 | all;
}
