/* Our WMA decoder (eta-sender's mac/Daemon/wma) on real files. SPDX-License-Identifier: MIT
 *   check file.wma ...   one line each: its length and a number made of every bit of its sound. The same number on two computers: the same sound, to the last bit.
 *   check 0123456789abcdef=file.wma ...   and it has to be that number.
 *   On Windows also how far that is from what Windows itself makes of the file. *   check -keep folder ...   writes that there too, 24 bits in four bytes. */
#include "../eta-sender/mac/Daemon/wma/Wma.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    uint8_t *p = malloc(n > 0 ? (size_t)n : 1);
    *size = p && n > 0 ? fread(p, 1, (size_t)n, f) : 0;
    fclose(f);
    return p;
}
static uint64_t mark(uint64_t h, const float *x, size_t n)   /* FNV-1a, by whole samples */
{
    for (size_t i = 0; i < n; i++) { uint32_t v; memcpy(&v, x + i, 4); if (v == 0x80000000u) v = 0; h = (h ^ v) * 1099511628211u; }
    return h;
}

#ifdef _WIN32
#define COBJMACROS
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
/* Windows' own decoder, as whole numbers of `bits`; NULL if it won't. */
static int32_t *windows_own(const char *path, int bits, int rate, int ch, size_t *frames)
{
    static const GUID AUDIO = { 0x73647561, 0, 0x10, { 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 } }, PCM = { 1, 0, 0x10, { 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 } };
    WCHAR w[1024];
    IMFSourceReader *r = NULL; IMFMediaType *t = NULL;
    int32_t *out = NULL; size_t n = 0, room = 0;
    MultiByteToWideChar(CP_ACP, 0, path, -1, w, 1024);
    HRESULT hr = MFCreateSourceReaderFromURL(w, NULL, &r);
    if (FAILED(hr) || FAILED(MFCreateMediaType(&t))) { printf("    Windows can't open it (%08lx)\n", (unsigned long)hr); return NULL; }
    IMFMediaType_SetGUID(t, &MF_MT_MAJOR_TYPE, &AUDIO); IMFMediaType_SetGUID(t, &MF_MT_SUBTYPE, &PCM);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BITS_PER_SAMPLE, (UINT32)bits); IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_NUM_CHANNELS, (UINT32)ch); IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32)rate);
    IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_BLOCK_ALIGNMENT, (UINT32)(ch * bits / 8)); IMFMediaType_SetUINT32(t, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32)(rate * ch * bits / 8)); IMFMediaType_SetUINT32(t, &MF_MT_ALL_SAMPLES_INDEPENDENT, 1);
    hr = IMFSourceReader_SetCurrentMediaType(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, NULL, t);
    if (FAILED(hr)) { printf("    Windows at %d bits: no (%08lx)\n", bits, (unsigned long)hr); IMFSourceReader_Release(r); return NULL; }
    for (;;) {
        DWORD flags = 0; IMFSample *s = NULL; IMFMediaBuffer *b = NULL; BYTE *p; DWORD len;
        if (FAILED(IMFSourceReader_ReadSample(r, (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, NULL, &flags, NULL, &s)) || flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
        if (!s) continue;
        IMFSample_ConvertToContiguousBuffer(s, &b); IMFMediaBuffer_Lock(b, &p, NULL, &len);
        size_t k = len / (size_t)(bits / 8);
        if (n + k > room) { room = (n + k) * 2; int32_t *o = realloc(out, room * 4); if (!o) break; out = o; }
        for (size_t i = 0; i < k; i++, n++) out[n] = bits == 16 ? (int16_t)(p[2 * i] | p[2 * i + 1] << 8) : (int32_t)((uint32_t)p[3 * i] << 8 | (uint32_t)p[3 * i + 1] << 16 | (uint32_t)p[3 * i + 2] << 24) >> 8;
        IMFMediaBuffer_Unlock(b); IMFMediaBuffer_Release(b); IMFSample_Release(s);
    }
    IMFSourceReader_Release(r); IMFMediaType_Release(t);
    *frames = n / (size_t)ch;
    return out;
}
static const char *keep;
static void compare(const char *path, const float *x, size_t frames, int rate, int ch)
{
    for (int bits = 16; bits <= 24; bits += 8) {
        size_t n = 0;
        int32_t *w = windows_own(path, bits, rate, ch, &n);
        if (!w) continue;
        if (keep && bits == 24) {
            char to[1200]; const char *name = path;
            for (const char *c = path; *c; c++) if (*c == '/' || *c == '\\') name = c + 1;
            snprintf(to, sizeof to, "%.500s/%.600s.raw", keep, name);
            FILE *f = fopen(to, "wb");
            if (f) { fwrite(w, 4 * (size_t)ch, n, f); fclose(f); }
        }
        double full = bits == 16 ? 32768 : 8388608, best = 1e300; long at = 0;
        size_t from = frames / 3, some = 20000;   /* where the two lie on each other: tried on a piece from the middle */
        for (long d = -10000; d <= 10000 && from + some + 10000 < n && from > 10000; d++) {
            double e = 0;
            for (size_t i = 0; i < some && e < best; i += 7) { double v = x[(from + i) * (size_t)ch] * full - w[(size_t)((long)(from + i) + d) * (size_t)ch]; e += v * v; }
            if (e < best) { best = e; at = d; }
        }
        double err = 0, sum = 0, most = 0; size_t same = 0, one = 0, all = 0;
        for (size_t i = 0; i < frames; i++) {
            long j = (long)i + at;
            if (j < 0 || (size_t)j >= n) continue;
            for (int c = 0; c < ch; c++, all++) {
                double v = floor(x[i * (size_t)ch + (size_t)c] * full + 0.5), o = w[(size_t)j * (size_t)ch + (size_t)c];
                v = v > full - 1 ? full - 1 : v < -full ? -full : v;
                double d = fabs(v - o); same += d == 0; one += d <= 1; if (d > most) most = d; err += d * d; sum += v * v;
            }
        }
        printf("    Windows at %d bits: %zu frames, ours begin %ld later; the same %.4f%%, within one step %.4f%%, largest difference %.0f steps, %.1f dB below the music\n", bits, n, at, 100.0 * (double)same / (double)all, 100.0 * (double)one / (double)all, most, 10 * log10(sum / (err > 0 ? err : 1e-9)));
        free(w);
    }
}
#endif

int main(int argc, char **argv)
{
#ifdef _WIN32
    CoInitializeEx(NULL, COINIT_MULTITHREADED); MFStartup(MF_VERSION, MFSTARTUP_LITE);
#endif
    int bad = argc < 2;
    for (int a = 1; a < argc; a++) {
#ifdef _WIN32
        if (!strcmp(argv[a], "-keep") && a + 1 < argc) { keep = argv[++a]; continue; }
#endif
        size_t size = 0, n = 0; eta_wma_info t; const char *err = "can't be read", *path = argv[a];
        bool told = strlen(path) > 17 && path[16] == '=';
        uint64_t want = told ? strtoull(path, NULL, 16) : 0;
        if (told) path += 17;
        uint8_t *file = load(path, &size);
        eta_wma *w = file ? eta_wma_open(file, size, &t, &err) : NULL;
        if (!w) { printf("%s: %s\n", path, err); free(file); bad = 1; continue; }
        float *x = malloc((size_t)t.frames * (size_t)t.channels * sizeof *x);
        if (x) n = eta_wma_read(w, x, (size_t)t.frames);
        uint64_t is = mark(14695981039346656037u, x, n * (size_t)t.channels);
        printf("%016llx  WMA %d, %d Hz, %d ch, %d kb/s, %zu frames  %s%s\n", (unsigned long long)is, t.version, t.rate, t.channels, t.bitrate / 1000, n, path, !told ? "" : is == want ? ": ok" : ": FAIL, not the same sound");
        if (told && is != want) bad = 1;
#ifdef _WIN32
        if (x) compare(path, x, n, t.rate, t.channels);
#endif
        free(x); eta_wma_close(w); free(file);
    }
    return bad;
}
