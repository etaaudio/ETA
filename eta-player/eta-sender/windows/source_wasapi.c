/* SPDX-License-Identifier: MIT */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <ksmedia.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "source_wasapi.h"
#include "source_drv.h"   /* drv_shape */

#define FIFO_FRAMES (1u << 18)          /* power of two; > 1 s at 192 kHz */
#define TARGET_MS   60                  /* FIFO depth the sender aims for */
#define BAND_MS     20                  /* drop/repeat only outside TARGET ± BAND */

static struct {
    float buf[FIFO_FRAMES * 2];
    _Atomic uint64_t head, tail;        /* frames written by the capture thread / read by the sender */
    uint32_t rate, channels;
    bool float_fmt;                      /* the mix is 32-bit float (else 16-bit PCM) */
    IAudioClient *ac;
    IAudioCaptureClient *cc;
    loop_stats st;
    char name[256];
} L;

static void utf8(const wchar_t *w, char *out, int cap) { WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cap, NULL, NULL); }

static IMMDeviceEnumerator *enumerator(void)
{
    static IMMDeviceEnumerator *e;
    if (!e) {
        CoInitializeEx(NULL, COINIT_MULTITHREADED);
        if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&e))) e = NULL;
    }
    return e;
}

static void device_name(IMMDevice *d, char *out, int cap)
{
    IPropertyStore *ps;
    PROPVARIANT v;
    out[0] = 0;
    if (FAILED(IMMDevice_OpenPropertyStore(d, STGM_READ, &ps))) return;
    PropVariantInit(&v);
    if (SUCCEEDED(IPropertyStore_GetValue(ps, &PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) utf8(v.pwszVal, out, cap);
    PropVariantClear(&v);
    IPropertyStore_Release(ps);
}

void loop_list_outputs(void)
{
    IMMDeviceEnumerator *e = enumerator();
    IMMDeviceCollection *c;
    UINT n = 0;
    char def[256] = "";
    IMMDevice *d;
    if (!e || FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(e, eRender, DEVICE_STATE_ACTIVE, &c))) {
        fprintf(stderr, "eta-send: can't list audio outputs\n");
        return;
    }
    if (SUCCEEDED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, eRender, eConsole, &d))) { device_name(d, def, sizeof def); IMMDevice_Release(d); }
    IMMDeviceCollection_GetCount(c, &n);
    printf("Outputs (use part of the name with --loopback, or \"default\"):\n");
    for (UINT i = 0; i < n; i++) {
        char nm[256];
        if (FAILED(IMMDeviceCollection_Item(c, i, &d))) continue;
        device_name(d, nm, sizeof nm);
        printf("  %s%s\n", nm, strcmp(nm, def) ? "" : "   (default)");
        IMMDevice_Release(d);
    }
    IMMDeviceCollection_Release(c);
}

static IMMDevice *find(const char *want)
{
    IMMDeviceEnumerator *e = enumerator();
    IMMDevice *d = NULL;
    if (!e) return NULL;
    if (!_stricmp(want, "default")) {
        if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, eRender, eConsole, &d))) d = NULL;
        return d;
    }
    IMMDeviceCollection *c;
    UINT n = 0;
    if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(e, eRender, DEVICE_STATE_ACTIVE, &c))) return NULL;
    IMMDeviceCollection_GetCount(c, &n);
    for (UINT i = 0; i < n && !d; i++) {
        IMMDevice *x;
        char nm[256];
        if (FAILED(IMMDeviceCollection_Item(c, i, &x))) continue;
        device_name(x, nm, sizeof nm);
        char a[256], b[256];
        snprintf(a, sizeof a, "%s", nm);
        snprintf(b, sizeof b, "%s", want);
        CharLowerA(a);
        CharLowerA(b);
        if (strstr(a, b)) d = x;
        else IMMDevice_Release(x);
    }
    IMMDeviceCollection_Release(c);
    return d;
}

/* Capture thread: move packets from WASAPI into the FIFO as float stereo. */
static DWORD WINAPI capture(LPVOID arg)
{
    (void)arg;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    for (;;) {
        Sleep(2);
        UINT32 next = 0;
        HRESULT hr;
        while (SUCCEEDED(hr = IAudioCaptureClient_GetNextPacketSize(L.cc, &next)) && next) {
            BYTE *data;
            UINT32 frames;
            DWORD flags;
            if (FAILED(IAudioCaptureClient_GetBuffer(L.cc, &data, &frames, &flags, NULL, NULL))) break;
            uint64_t h = atomic_load_explicit(&L.head, memory_order_relaxed);
            uint64_t t = atomic_load_explicit(&L.tail, memory_order_acquire);
            for (UINT32 i = 0; i < frames && h - t < FIFO_FRAMES; i++, h++) {
                float l = 0, r = 0;
                if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
                    if (L.float_fmt) {
                        const float *s = (const float *)data + (size_t)i * L.channels;
                        l = s[0];
                        r = L.channels > 1 ? s[1] : s[0];
                    } else {
                        const int16_t *s = (const int16_t *)data + (size_t)i * L.channels;
                        l = s[0] / 32768.0f;
                        r = (L.channels > 1 ? s[1] : s[0]) / 32768.0f;
                    }
                }
                L.buf[(h % FIFO_FRAMES) * 2] = l;
                L.buf[(h % FIFO_FRAMES) * 2 + 1] = r;
            }
            atomic_store_explicit(&L.head, h, memory_order_release);
            IAudioCaptureClient_ReleaseBuffer(L.cc, frames);
        }
        if (FAILED(hr)) {   /* unplugged, switched off or given another format: this capture is over */
            fprintf(stderr, "eta-send: \"%s\" is gone or has changed (0x%08lx): silence until eta-send is started again\n", L.name, (unsigned long)hr);
            return 0;
        }
    }
}

int loop_open(const char *name, uint32_t *rate)
{
    IMMDevice *d = find(name);
    if (!d) {
        fprintf(stderr, "eta-send: no output matching \"%s\" (try --list-outputs)\n", name);
        return -1;
    }
    device_name(d, L.name, sizeof L.name);
    WAVEFORMATEX *wf = NULL;
    HRESULT hr = IMMDevice_Activate(d, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&L.ac);
    if (SUCCEEDED(hr)) hr = IAudioClient_GetMixFormat(L.ac, &wf);
    if (FAILED(hr)) {
        fprintf(stderr, "eta-send: can't open \"%s\" (0x%08lx)\n", L.name, (unsigned long)hr);
        return -1;
    }
    L.rate = wf->nSamplesPerSec;
    L.channels = wf->nChannels;
    L.float_fmt = wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
                  (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
                   ((WAVEFORMATEXTENSIBLE *)wf)->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT);   /* sub-format GUIDs start with the tag */
    if (!(L.float_fmt && wf->wBitsPerSample == 32) && !(!L.float_fmt && wf->wBitsPerSample == 16)) {
        fprintf(stderr, "eta-send: \"%s\" mixes in %u-bit %s; only 32-bit float or 16-bit is handled\n", L.name,
                wf->wBitsPerSample, L.float_fmt ? "float" : "integer");
        return -1;
    }
    hr = IAudioClient_Initialize(L.ac, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 1000000 /* 100 ms */, 0, wf, NULL);
    if (SUCCEEDED(hr)) hr = IAudioClient_GetService(L.ac, &IID_IAudioCaptureClient, (void **)&L.cc);
    if (SUCCEEDED(hr)) hr = IAudioClient_Start(L.ac);
    CoTaskMemFree(wf);
    IMMDevice_Release(d);
    if (FAILED(hr)) {
        fprintf(stderr, "eta-send: loopback capture on \"%s\" failed (0x%08lx)\n", L.name, (unsigned long)hr);
        return -1;
    }
    HANDLE th = CreateThread(NULL, 0, capture, NULL, 0, NULL);
    if (!th) return -1;
    SetThreadPriority(th, THREAD_PRIORITY_HIGHEST);
    *rate = L.rate;
    fprintf(stderr, "eta-send: capturing \"%s\" (%u Hz, %u ch, %s). Not bit-perfect: Windows has mixed it.\n", L.name, L.rate,
            L.channels, L.float_fmt ? "float" : "16-bit");
    return 0;
}

/* Pace: fill to TARGET before playing (silence meanwhile) and refill the same
 * way after running dry; while playing, nudge the depth back toward TARGET by
 * one dropped or repeated frame at most every ADJUST_EVERY reads (25 ms):
 * enough for +-800 ppm, rare enough to be inaudible. */
#define ADJUST_EVERY 50

void loop_read(eta_format w, uint8_t *out, uint32_t frames)
{
    static float tmp[8960 * 2];
    static bool playing;
    static uint32_t since_adjust;
    static uint64_t read_at;   /* ms */
    uint64_t t = atomic_load_explicit(&L.tail, memory_order_relaxed);
    uint64_t h = atomic_load_explicit(&L.head, memory_order_acquire);
    uint64_t now = GetTickCount64();
    if (now - read_at > 500) t = h;   /* no stream until now: from the present, not what was captured meanwhile */
    read_at = now;
    uint64_t have = h - t, target = (uint64_t)L.rate * TARGET_MS / 1000, band = (uint64_t)L.rate * BAND_MS / 1000;
    if (frames > sizeof tmp / sizeof tmp[0] / 2) frames = sizeof tmp / sizeof tmp[0] / 2;
    if (!playing && have >= target) playing = true;
    if (playing && have < frames) playing = false;   /* ran dry: refill rather than stutter */
    if (!playing) {
        memset(tmp, 0, (size_t)frames * 2 * sizeof tmp[0]);
        L.st.silent += frames;
    } else {
        int adjust = 0;
        if (++since_adjust >= ADJUST_EVERY) {
            if (have > target + band) adjust = 1;
            else if (have < target - band) adjust = -1;
            if (adjust) since_adjust = 0;
        }
        if (adjust > 0) { t++; L.st.dropped++; }
        for (uint32_t i = 0; i < frames; i++) {
            if (adjust < 0 && i == frames / 2 && i) {   /* repeat the previous frame once */
                tmp[i * 2] = tmp[i * 2 - 2];
                tmp[i * 2 + 1] = tmp[i * 2 - 1];
                L.st.repeated++;
                adjust = 0;
                continue;
            }
            tmp[i * 2] = L.buf[(t % FIFO_FRAMES) * 2];
            tmp[i * 2 + 1] = L.buf[(t % FIFO_FRAMES) * 2 + 1];
            t++;
        }
    }
    atomic_store_explicit(&L.tail, t, memory_order_release);
    L.st.fifo_ms = L.rate ? (uint32_t)((h - t) * 1000 / L.rate) : 0;
    eta_shape_run(drv_shape, ETA_PHYS_F32, w, L.rate, (const uint8_t *)tmp, out, frames);
}

loop_stats loop_get_stats(void) { return L.st; }
