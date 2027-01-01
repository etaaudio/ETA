/* drv-check: bit-perfect check of the ETA speaker driver. SPDX-License-Identifier: MIT
 *
 * Plays the test signal into "Speakers (ETA)" in WASAPI exclusive mode
 * and reads it back through the driver's ring (source_drv.c), as eta-send
 * does, then checks every frame. Touches neither the default output nor the
 * network, but a running eta-send reads the same ring and plays it on the receiver.
 * Usage: drv-check [--format S16_LE|S24_3LE|S24_32|S32_LE] [--rate Hz] [--seconds n] [--level dBFS]
 * (S24_32 is Windows' 24-in-32, high-aligned.)
 * --level (default -70) plays the signal that quiet or quieter: each sample is shifted right
 * (6.02 dB a bit) and checked as sent. The preamble needs 16 bits, so a 32-bit format goes to
 * -96 dBFS, S24_3LE to -48 and S16_LE only 0; --level 0 is full scale. */
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "source_drv.h"
#include "eta_testsignal.h"
#include <math.h>

/* Arithmetic right shift by sh of every sample (n bytes each, little-endian) in place. */
static void quieter(uint8_t *p, size_t samples, unsigned n, unsigned sh)
{
    for (size_t i = 0; i < samples; i++, p += n) {
        uint32_t v = 0;
        for (unsigned b = 0; b < n; b++) v |= (uint32_t)p[b] << (8 * (4 - n + b));
        v = (uint32_t)((int32_t)v >> sh);
        for (unsigned b = 0; b < n; b++) p[b] = (uint8_t)(v >> (8 * (4 - n + b)));
    }
}

/* Undo quieter() for sync: shift left by sh (the preamble's low bits are zero, so it comes back exact). */
static void louder(uint8_t *p, size_t samples, unsigned n, unsigned sh)
{
    for (size_t i = 0; i < samples; i++, p += n) {
        uint32_t v = 0;
        for (unsigned b = 0; b < n; b++) v |= (uint32_t)p[b] << (8 * (4 - n + b));
        v <<= sh;
        for (unsigned b = 0; b < n; b++) p[b] = (uint8_t)(v >> (8 * (4 - n + b)));
    }
}

DEFINE_GUID(SUBTYPE_PCM_, 0x00000001, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71);

static IAudioClient *open_eta_speaker(void)
{
    IMMDeviceEnumerator *e;
    IMMDeviceCollection *c;
    IAudioClient *ac = NULL;
    UINT n = 0;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&e))) return NULL;
    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(e, eRender, DEVICE_STATE_ACTIVE, &c))) return NULL;
    IMMDeviceCollection_GetCount(c, &n);
    for (UINT i = 0; i < n && !ac; i++) {
        IMMDevice *d;
        IPropertyStore *ps;
        PROPVARIANT v;
        if (FAILED(IMMDeviceCollection_Item(c, i, &d))) continue;
        PropVariantInit(&v);
        if (SUCCEEDED(IMMDevice_OpenPropertyStore(d, STGM_READ, &ps))) {
            if (SUCCEEDED(IPropertyStore_GetValue(ps, &PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR && wcsstr(v.pwszVal, L"ETA"))
                IMMDevice_Activate(d, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&ac);
            PropVariantClear(&v);
            IPropertyStore_Release(ps);
        }
        IMMDevice_Release(d);
    }
    return ac;
}

int main(int argc, char **argv)
{
    const char *fname = "S24_32";
    uint32_t rate = 44100;
    double secs = 10, level = -70;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--format")) fname = argv[i + 1];
        else if (!strcmp(argv[i], "--rate")) rate = (uint32_t)strtoul(argv[i + 1], NULL, 10);
        else if (!strcmp(argv[i], "--seconds")) secs = strtod(argv[i + 1], NULL);
        else if (!strcmp(argv[i], "--level")) level = strtod(argv[i + 1], NULL);
    }
    /* Windows container/valid bits, and the wire format the same bytes are */
    uint16_t cbits, vbits;
    eta_format w;
    if (!strcmp(fname, "S16_LE")) { cbits = 16; vbits = 16; w = ETA_FMT_S16_LE; }
    else if (!strcmp(fname, "S24_3LE")) { cbits = 24; vbits = 24; w = ETA_FMT_S24_3LE; }
    else if (!strcmp(fname, "S24_32")) { cbits = 32; vbits = 24; w = ETA_FMT_S32_LE; }
    else if (!strcmp(fname, "S32_LE")) { cbits = 32; vbits = 32; w = ETA_FMT_S32_LE; }
    else { fprintf(stderr, "drv-check: unknown format %s\n", fname); return 2; }
    unsigned sh = level < 0 ? (unsigned)ceil(-level / 6.0206) : 0;   /* peak at or below `level` */
    if (sh > cbits - 16u) {
        fprintf(stderr, "drv-check: --level %g is below what %s can carry (%g dBFS); use S32_LE or S24_32\n", level, fname,
                -6.0206 * (cbits - 16) + 0.0);
        return 2;
    }

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (drv_open()) { fprintf(stderr, "drv-check: no ETA speaker\n"); return 1; }
    IAudioClient *ac = open_eta_speaker();
    if (!ac) { fprintf(stderr, "drv-check: no Speakers (ETA) endpoint\n"); return 1; }
    WAVEFORMATEXTENSIBLE fx = { 0 };
    fx.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    fx.Format.nChannels = 2;
    fx.Format.nSamplesPerSec = rate;
    fx.Format.wBitsPerSample = cbits;
    fx.Format.nBlockAlign = (WORD)(2 * cbits / 8);
    fx.Format.nAvgBytesPerSec = rate * fx.Format.nBlockAlign;
    fx.Format.cbSize = sizeof fx - sizeof fx.Format;
    fx.Samples.wValidBitsPerSample = vbits;
    fx.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    fx.SubFormat = SUBTYPE_PCM_;
    REFERENCE_TIME dur = 1000000;   /* 100 ms */
    HRESULT hr = IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_EXCLUSIVE, 0, dur, dur, (WAVEFORMATEX *)&fx, NULL);
    if (FAILED(hr)) { fprintf(stderr, "drv-check: exclusive %s at %u Hz refused: 0x%08lx\n", fname, rate, (unsigned long)hr); return 1; }
    IAudioRenderClient *rc;
    UINT32 bufsz;
    IAudioClient_GetBufferSize(ac, &bufsz);
    IAudioClient_GetService(ac, &IID_IAudioRenderClient, (void **)&rc);

    eta_ts ts = { 7, 0, (uint8_t)vbits };
    uint64_t wpos = 0, rframes = 0, checked = 0, index = 0;
    uint32_t bad = 0;
    eta_ts_sync_state sync = { 0 };
    eta_ts got;
    int locked = 0;
    int64_t skip = 0;
    uint32_t wbpf = eta_bytes_per_frame(w);
    uint8_t *in = malloc((size_t)rate * wbpf), *ex = malloc((size_t)rate * wbpf);
    eta_mismatch first = { 0 };

    BYTE *p;
    if (SUCCEEDED(IAudioRenderClient_GetBuffer(rc, bufsz, &p))) {
        eta_ts_fill(&ts, w, wpos, bufsz, p);
        quieter(p, 2 * (size_t)bufsz, cbits / 8, sh);
        wpos += bufsz;
        IAudioRenderClient_ReleaseBuffer(rc, bufsz, 0);
    }
    LARGE_INTEGER f, t0, t;
    QueryPerformanceFrequency(&f);
    IAudioClient_Start(ac);
    QueryPerformanceCounter(&t0);
    timeBeginPeriod(1);
    for (;;) {
        Sleep(2);
        QueryPerformanceCounter(&t);
        double el = (double)(t.QuadPart - t0.QuadPart) / (double)f.QuadPart;
        if (el > secs) break;
        UINT32 pad;
        if (SUCCEEDED(IAudioClient_GetCurrentPadding(ac, &pad)) && pad < bufsz &&
            SUCCEEDED(IAudioRenderClient_GetBuffer(rc, bufsz - pad, &p))) {
            eta_ts_fill(&ts, w, wpos, bufsz - pad, p);
            quieter(p, 2 * (size_t)(bufsz - pad), cbits / 8, sh);
            wpos += bufsz - pad;
            IAudioRenderClient_ReleaseBuffer(rc, bufsz - pad, 0);
        }
        uint64_t due = (uint64_t)(el * rate);   /* read at the nominal rate: driver ppb is 0 */
        uint32_t nf = (uint32_t)(due - rframes);
        if (nf > rate) nf = rate;
        if (!nf) continue;
        drv_get_format();   /* drv_read goes by it */
        drv_read(w, in, nf, 0);
        rframes += nf;
        uint8_t *q = in;
        uint32_t left = nf;
        if (!locked) {
            memcpy(ex, q, (size_t)left * wbpf);   /* sync on a copy with the preamble at full scale again */
            louder(ex, 2 * (size_t)left, wbpf / 2, sh);
            int64_t off = eta_ts_sync(&sync, w, ex, left, &got);
            if (off < 0) continue;
            locked = 1;
            index = got.start;
            skip = off;
        }
        if (skip >= left) { skip -= left; continue; }
        q += skip * wbpf;
        left -= (uint32_t)skip;
        skip = 0;
        eta_mismatch m;
        uint32_t b;
        if (sh) {   /* expected = the signal from index on, made quieter the same way */
            eta_ts_fill(&ts, w, index + ETA_TS_PREAMBLE, left, ex);
            quieter(ex, 2 * (size_t)left, wbpf / 2, sh);
            b = 0;
            for (uint32_t j = 0; j < 2 * left; j++)
                if (memcmp(ex + (size_t)j * (wbpf / 2), q + (size_t)j * (wbpf / 2), wbpf / 2) && !b++)
                    m = (eta_mismatch){ .index = index + j / 2, .channel = j % 2 };
        } else
            b = eta_ts_check(&ts, w, index, q, left, &m);
        if (b && !bad) first = m;
        bad += b;
        index += left;
        checked += left;
    }
    timeEndPeriod(1);
    IAudioClient_Stop(ac);
    drv_stats ds = drv_get_stats();
    printf("drv-check %s %u Hz, %.1f dBFS: %s, %llu frames checked, %u mismatched samples, %llu resyncs, level %.1f ms\n", fname, rate, -6.0206 * sh,
           locked && !bad && !ds.resyncs && checked ? "PASS" : "FAIL", (unsigned long long)checked, bad,
           (unsigned long long)ds.resyncs, ds.level_ms);
    if (bad) printf("  first mismatch at index %llu ch %u\n", (unsigned long long)first.index, first.channel);
    return locked && !bad && !ds.resyncs && checked ? 0 : 1;
}
