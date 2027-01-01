/* --loopback on Windows: a stream begins with what plays now, and an output that is gone is told of. Its own code
 * (win_stub.h) with a pretend output. SPDX-License-Identifier: MIT */
#include "win_stub.h"
#include <setjmp.h>

typedef unsigned char BYTE;
typedef unsigned UINT32;
typedef int IMMDevice, IMMDeviceEnumerator, IMMDeviceCollection, IPropertyStore, IAudioClient, IAudioCaptureClient;
typedef struct { int vt; wchar_t *pwszVal; } PROPVARIANT;
typedef struct { unsigned short wFormatTag, nChannels, wBitsPerSample; unsigned nSamplesPerSec; } WAVEFORMATEX;
typedef struct { WAVEFORMATEX Format; struct { unsigned Data1; } SubFormat; } WAVEFORMATEXTENSIBLE;
enum { WAVE_FORMAT_IEEE_FLOAT = 3, WAVE_FORMAT_EXTENSIBLE = 0xfffe, AUDCLNT_BUFFERFLAGS_SILENT = 2, VT_LPWSTR = 31, THREAD_PRIORITY_HIGHEST = 2 };
#define SUCCEEDED(hr) ((hr) >= 0)
#define FAILED(hr) ((hr) < 0)
/* finding and opening the output, which this test doesn't do */
#define WideCharToMultiByte(cp, f, w, n, out, cap, a, b) ((void)(w), (out)[(cap) - (cap)] = 0)
#define CharLowerA(s) ((void)(s))
#define _stricmp strcasecmp
#define CoInitializeEx(...) ((void)0)
#define CoCreateInstance(...) E_FAIL
#define CoTaskMemFree(p) ((void)(p))
#define PropVariantInit(v) memset(v, 0, sizeof *(v))
#define PropVariantClear(v) ((void)(v))
#define IPropertyStore_GetValue(ps, ...) ((void)(ps), E_FAIL)
#define IPropertyStore_Release(ps) ((void)(ps))
#define IMMDevice_OpenPropertyStore(d, ...) ((void)(d), E_FAIL)
#define IMMDevice_Activate(d, ...) ((void)(d), E_FAIL)
#define IMMDevice_Release(d) ((void)(d))
#define IMMDeviceEnumerator_EnumAudioEndpoints(e, ...) ((void)(e), E_FAIL)
#define IMMDeviceEnumerator_GetDefaultAudioEndpoint(e, ...) ((void)(e), E_FAIL)
#define IMMDeviceCollection_GetCount(c, n) ((void)(c), (void)(n))
#define IMMDeviceCollection_Item(c, ...) ((void)(c), E_FAIL)
#define IMMDeviceCollection_Release(c) ((void)(c))
#define IAudioClient_GetMixFormat(ac, wf) ((void)(wf), E_FAIL)
#define IAudioClient_Initialize(...) E_FAIL
#define IAudioClient_GetService(...) E_FAIL
#define IAudioClient_Start(...) E_FAIL
#define SetThreadPriority(th, p) ((void)(th))
/* the output: 96 frames (2 ms) each time, every sample the ms it was played at */
static bool gone;
static UINT32 ready;
static float packet[2 * 96];
#define IAudioCaptureClient_GetNextPacketSize(cc, n) (*(n) = ready, gone ? E_FAIL : S_OK)
#define IAudioCaptureClient_GetBuffer(cc, data, n, flags, a, b) (*(data) = (BYTE *)packet, *(n) = 96, *(flags) = 0, S_OK)
#define IAudioCaptureClient_ReleaseBuffer(cc, n) ((void)(ready = 0))
#include "source_wasapi.c"

uint64_t win_ms = 5000000;
eta_shape *drv_shape;
static jmp_buf stop;
static bool streaming;
static uint64_t end;
static double late;   /* ms from played to sent */

void Sleep(unsigned long ms)   /* the capture thread's: meanwhile the output plays on and eta-send reads */
{
    for (; ms; ms--) {
        if (++win_ms == end) longjmp(stop, 1);
        int32_t out[2 * 48];
        if (!streaming) continue;
        loop_read(ETA_FMT_S32_LE, (uint8_t *)out, 48);
        late = out[0] ? (double)(win_ms - 5000000) - out[0] / 2147483648.0 * 1000000 : -1;
    }
    for (int i = 0; i < 2 * 96; i++) packet[i] = (float)(win_ms - 5000000) / 1000000;
    ready = 96;
}

static bool captures(int ms)   /* false: the thread has ended */
{
    end = win_ms + (uint64_t)ms;
    if (setjmp(stop)) return true;
    capture(NULL);
    return false;
}

#define check(x) do { if (!(x)) { printf("line %d: %s; what is sent was played %.0f ms ago\n", __LINE__, #x, late); exit(1); } } while (0)

int main(void)
{
    L.rate = 48000;
    L.channels = 2;
    L.float_fmt = true;
    check(captures(3000));   /* no receiver yet */
    streaming = true;
    check(captures(1000) && late > 0 && late < 100);
    streaming = false;       /* the receiver is away for longer than the FIFO holds */
    check(captures(60000));
    streaming = true;
    check(captures(1000) && late > 0 && late < 100);
    streaming = false;       /* a sender held up for a moment still has all of it to send */
    uint64_t sent = L.tail;
    check(captures(300));
    streaming = true;
    check(captures(10) && L.tail - sent < 48 * 20);
    gone = true;
    check(!captures(1000));
    puts("--loopback: ok");
    return 0;
}
