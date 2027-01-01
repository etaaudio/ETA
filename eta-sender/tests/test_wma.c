/* Our WMA decoder (mac/Daemon/wma) makes the same sound on every computer, to the last bit, and no damaged file harms it. sh tests/run.sh. SPDX-License-Identifier: MIT */
#include "../mac/Daemon/wma/Wma.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *name, size_t *size)
{
    char path[100];
    snprintf(path, sizeof path, "tests/wma/%s.wma", name);
    FILE *f = fopen(path, "rb");
    uint8_t *b = malloc(1 << 20);
    assert(f && b);
    *size = fread(b, 1, 1 << 20, f);
    fclose(f);
    return b;
}
static uint64_t sound(const uint8_t *b, size_t size)   /* a number made of every bit of it (FNV-1a, by samples); 0: refused */
{
    eta_wma_info t;
    const char *err;
    eta_wma *w = eta_wma_open(b, size, &t, &err);
    if (!w) { assert(err); return 0; }
    uint64_t h = 14695981039346656037u;
    float x[2000];
    for (size_t n; (n = eta_wma_read(w, x, 1000));) for (size_t i = 0; i < n * (size_t)t.channels; i++) {
        uint32_t v;
        memcpy(&v, x + i, 4);
        h = (h ^ (v == 0x80000000u ? 0 : v)) * 1099511628211u;
    }
    eta_wma_close(w);
    return h;
}

int main(void)
{
    static const struct { const char *name; uint64_t is; } F[] = { { "v1-noise", 0x779d6e06fbb98b63 }, { "v1-stereo", 0xe7e312cd6758311f }, { "v2-noise", 0xba36b31b698da949 }, { "v2-short-blocks", 0xc4d1f3a3385f23da },
        { "v2-short-noise", 0xe73251c621f91df3 }, { "v2-stereo", 0xdb3bc30be9ab42dc }, { "tagged", 0x5f0cf5b03bac6fc1 } };
    uint32_t r = 1;
    for (size_t i = 0; i < sizeof F / sizeof *F; i++) {
        size_t size;
        uint8_t *b = load(F[i].name, &size);
        uint64_t is = sound(b, size);
        if (is != F[i].is) { printf("FAIL %s: %016llx\n", F[i].name, (unsigned long long)is); return 1; }
        for (size_t n = 0; n < size; n += 1 + size / 40) { uint8_t *c = malloc(n + 1); assert(c); memcpy(c, b, n); sound(c, n); free(c); }
        for (int k = 0; k < 60; k++) {   /* some bytes wrong */
            uint8_t *c = malloc(size);
            assert(c);
            memcpy(c, b, size);
            for (int j = 0; j < 4; j++) { r = r * 1664525 + 1013904223; c[(r >> 8) % (k & 1 ? size : 700)] = (uint8_t)r; }
            sound(c, size);
            free(c);
        }
        free(b);
    }
    puts("ok   WMA: the sound to the last bit, cut and damaged files");
    return 0;
}
