/* For tests/eta_filter.sh. A library with the ETA Filter add-on's functions and none of its processing: it only turns the sound down, and fades that in and out.
 * And, as a program, codesign's detached signature, which codesign itself makes only with a keychain:
 *   sign cd <SHA256SUMS> <its SHA-256, hex> <out>,  sign wrap <CodeDirectory> <CMS> <out>.  SPDX-License-Identifier: MIT */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef SIGN
#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif
#ifndef API
#define API 1
#endif
typedef struct { double rate, fade; int on; } standin;
EXPORT unsigned eta_filter_api(void) { return API; }
EXPORT void *eta_filter_new(double rate) { standin *f = calloc(1, sizeof *f); if (f) f->rate = rate; return f; }
EXPORT void eta_filter_free(void *f) { free(f); }
EXPORT void eta_filter_reset(void *p, double rate) { standin *f = p; f->rate = rate; f->fade = 0; }
EXPORT void eta_filter_on(void *p, int on) { ((standin *)p)->on = on; }
EXPORT void eta_filter_frame(void *p, double s[2])
{
    standin *f = p;
    f->fade += (f->on ? 1 : -1) * 50 / f->rate;
    f->fade = f->fade < 0 ? 0 : f->fade > 1 ? 1 : f->fade;
    s[0] *= 1 - 0.4 * f->fade; s[1] *= 1 - 0.4 * f->fade;
}
EXPORT int eta_filter_active(const void *p) { const standin *f = p; return f->on || f->fade > 0; }
#else
static uint8_t *file(const char *path, size_t *n)
{
    static uint8_t b[2][1 << 16];
    static int k;
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    k = !k;
    *n = fread(b[k], 1, sizeof b[k], f);
    fclose(f);
    return b[k];
}
static void be(FILE *f, uint32_t v) { for (int k = 24; k >= 0; k -= 8) fputc((int)(v >> k & 255), f); }
int main(int argc, char **argv)
{
    size_t n, m;
    if (argc != 5) return 2;
    if (!strcmp(argv[1], "cd")) {
        file(argv[2], &n);
        FILE *f = fopen(argv[4], "wb");
        if (!f) return 2;
        be(f, 0xfade0c02); be(f, 44 + 11 + 32); be(f, 0x20001); be(f, 0); be(f, 44 + 11); be(f, 44); be(f, 0); be(f, 1); be(f, (uint32_t)n);
        fputc(32, f); fputc(2, f); fputc(0, f); fputc(0, f); be(f, 0);
        fwrite("SHA256SUMS", 1, 11, f);
        for (int i = 0; i < 32; i++) { unsigned v; if (sscanf(argv[3] + 2 * i, "%2x", &v) != 1) return 2; fputc((int)v, f); }
        return fclose(f);
    }
    uint8_t *cd = file(argv[2], &n), *cms = file(argv[3], &m);
    FILE *f = fopen(argv[4], "wb");
    if (!f) return 2;
    be(f, 0xfade0cc0); be(f, (uint32_t)(28 + n + 8 + m)); be(f, 2); be(f, 0); be(f, 28); be(f, 0x10000); be(f, (uint32_t)(28 + n));
    fwrite(cd, 1, n, f); be(f, 0xfade0b01); be(f, (uint32_t)(8 + m)); fwrite(cms, 1, m, f);
    return fclose(f);
}
#endif
