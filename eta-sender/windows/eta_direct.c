/* eta-direct.dll: "ETA Direct": ETA as an ASIO-compatible device. SPDX-License-Identifier: MIT
 *
 * For DAWs and players that output to ASIO, bypassing the Windows mixer. The
 * DLL plays into a ring shared with eta-send (eta_direct.h), which reads it as
 * it reads Speakers (ETA): the DLL's clock runs at nominal * (1 + ppb / 1e9),
 * with ppb the DAC's offset from eta-send, so nothing is dropped, repeated or
 * resampled. Stereo out, 32-bit integer samples: 16- and 24-bit audio passes
 * bit-perfect (high-aligned), as with an exclusive-mode WASAPI player.
 *
 * The ASIO ABI is declared here from its published interface (no SDK
 * headers). install.ps1 registers it under HKLM\SOFTWARE\ASIO\ETA Direct. */
#include "win_plat.h"   /* winsock2.h before windows.h */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "eta_direct.h"

/* {23B1984D-9BF0-4401-B781-B99047AD125D}: install.ps1 registers it; hosts pass it as the IID too */
static const CLSID CLSID_EtaDirect = { 0x23b1984d, 0x9bf0, 0x4401, { 0xb7, 0x81, 0xb9, 0x90, 0x47, 0xad, 0x12, 0x5d } };

/* ---- the ASIO ABI (x64: long is 32 bits) ---- */
typedef long ASIOBool, ASIOError;
typedef struct { unsigned long hi, lo; } ASIO64;   /* ASIOSamples and ASIOTimeStamp */
typedef struct { long index, associatedChannel, associatedGroup; ASIOBool isCurrentSource; char name[32]; } ASIOClockSource;
typedef struct { long channel; ASIOBool isInput, isActive; long channelGroup, type; char name[32]; } ASIOChannelInfo;
typedef struct { ASIOBool isInput; long channelNum; void *buffers[2]; } ASIOBufferInfo;
typedef struct {
    void (*bufferSwitch)(long index, ASIOBool direct);
    void (*sampleRateDidChange)(double rate);
    long (*asioMessage)(long selector, long value, void *message, double *opt);
    void *(*bufferSwitchTimeInfo)(void *params, long index, ASIOBool direct);
} ASIOCallbacks;
enum { ASE_OK = 0, ASE_NotPresent = -1000, ASE_HWMalfunction, ASE_InvalidParameter, ASE_InvalidMode, ASE_SPNotAdvancing, ASE_NoClock, ASE_NoMemory };
enum { ASIOSTInt32LSB = 18 };
enum { kAsioSelectorSupported = 1, kAsioResetRequest = 3 };

typedef struct Eta Eta;
typedef struct {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(Eta *, REFIID, void **);
    ULONG (STDMETHODCALLTYPE *AddRef)(Eta *);
    ULONG (STDMETHODCALLTYPE *Release)(Eta *);
    ASIOBool (*init)(Eta *, void *sysHandle);
    void (*getDriverName)(Eta *, char *name);
    long (*getDriverVersion)(Eta *);
    void (*getErrorMessage)(Eta *, char *string);
    ASIOError (*start)(Eta *);
    ASIOError (*stop)(Eta *);
    ASIOError (*getChannels)(Eta *, long *in, long *out);
    ASIOError (*getLatencies)(Eta *, long *in, long *out);
    ASIOError (*getBufferSize)(Eta *, long *min, long *max, long *pref, long *gran);
    ASIOError (*canSampleRate)(Eta *, double rate);
    ASIOError (*getSampleRate)(Eta *, double *rate);
    ASIOError (*setSampleRate)(Eta *, double rate);
    ASIOError (*getClockSources)(Eta *, ASIOClockSource *c, long *n);
    ASIOError (*setClockSource)(Eta *, long index);
    ASIOError (*getSamplePosition)(Eta *, ASIO64 *pos, ASIO64 *stamp);
    ASIOError (*getChannelInfo)(Eta *, ASIOChannelInfo *info);
    ASIOError (*createBuffers)(Eta *, ASIOBufferInfo *infos, long n, long frames, ASIOCallbacks *cb);
    ASIOError (*disposeBuffers)(Eta *);
    ASIOError (*controlPanel)(Eta *);
    ASIOError (*future)(Eta *, long selector, void *opt);
    ASIOError (*outputReady)(Eta *);
} EtaVtbl;

/* ---- the driver ---- */
#define MIN_FRAMES  32
#define MAX_FRAMES  8192
#define PREF_FRAMES 512

struct Eta {
    const EtaVtbl *vt;
    volatile LONG refs;
    char err[124];
    eta_direct_shm *shm;
    HANDLE map;
    double rate;
    long frames;
    int32_t *bufs[2][2];          /* [channel][half]; NULL: the host didn't create that channel */
    void *alloc;
    ASIOCallbacks *cb;
    HANDLE thread;
    volatile LONG running;
    volatile LONG64 pos, stamp;   /* sample position and its QPC time in ns, for getSamplePosition */
    unsigned gen;                 /* our stream's: we are heard while it is the ring's */
    uint64_t seen;                /* else the gen and write_pos there, */
    long still;                   /* and how many frames we played since they changed */
};

static volatile LONG objects, locks;

/* A new stream (or none): eta-send resyncs when gen changes. Bit 31 keeps ours apart from the speaker driver's.
 * False: another program made one after `was`, and the ring is its. */
static bool new_gen(Eta *e, unsigned was, bool running)
{
    eta_drv_read *h = &e->shm->hdr;
    unsigned gen = 0x80000000u | ((was + 1) & 0x7fffffffu);
    if (InterlockedCompareExchange((volatile LONG *)&h->gen, (LONG)gen, (LONG)was) != (LONG)was) return false;
    e->gen = gen;
    e->still = 0;
    h->running = 0;
    MemoryBarrier();
    h->rate = (unsigned)e->rate;
    h->channels = 2; h->bits = h->valid_bits = 32; h->block_align = 8; h->is_float = 0;
    h->block = (unsigned short)e->frames;   /* at most MAX_FRAMES */
    h->write_pos = 0;
    MemoryBarrier();
    h->running = running;
    return true;
}

/* Every program that has ETA Direct open shares the ring. The last one to start is heard. The others play on unheard, and
 * one of them takes its place half a second after it stopped (a program that changes its rate stops and starts), or 5 s
 * after its last sound if it died: one that was only held up keeps it.
 * ponytail: ETA Direct 2.3.0 and before writes whether it is heard or not, until the program that has it loaded restarts. */
static bool heard(Eta *e)
{
    eta_drv_read *h = &e->shm->hdr;
    unsigned gen = h->gen;
    if (gen == e->gen) { h->running = 1; return true; }   /* again: 2.3.0 clears it when a program loads it */
    uint64_t now = (uint64_t)gen << 32 | (unsigned)h->write_pos;
    e->still = now == e->seen ? e->still + e->frames : 0;
    e->seen = now;
    return e->still >= e->rate * (h->running ? 5 : 0.5) && new_gen(e, gen, true);
}

/* Half `half` of the host's buffers, interleaved, onto the ring. */
static void publish(Eta *e, int half)
{
    eta_drv_read *h = &e->shm->hdr;
    if (!heard(e)) return;
    uint64_t wp = h->write_pos;
    for (long i = 0; i < e->frames; i++)
        for (int c = 0; c < 2; c++) {
            int32_t v = e->bufs[c][half] ? e->bufs[c][half][i] : 0;
            memcpy(e->shm->ring + ((wp + (uint64_t)(i * 2 + c) * 4) & (ETA_DRV_RING_BYTES - 1)), &v, 4);
        }
    /* data before position: eta-send never reads past write_pos. Not if another program has just started: it is 0 again */
    InterlockedCompareExchange64((volatile LONG64 *)&h->write_pos, (LONG64)(wp + (uint64_t)e->frames * 8), (LONG64)wp);
}

static DWORD WINAPI clock_thread(void *arg)
{
    Eta *e = arg;
    plat_realtime();
    uint64_t next = plat_mono_ns();
    double frac = 0;
    long half = 0;
    while (e->running) {
        long long ppb = e->shm->ppb;
        if (ppb > ETA_DRV_PPB_CAP) ppb = ETA_DRV_PPB_CAP;
        if (ppb < -ETA_DRV_PPB_CAP) ppb = -ETA_DRV_PPB_CAP;
        frac += e->frames * 1e9 / (e->rate * (1 + ppb / 1e9));
        next += (uint64_t)frac;
        frac -= (uint64_t)frac;
        plat_sleep_until(next);
        uint64_t now;
        while ((now = plat_mono_ns()) < next) {}
        /* ponytail: a stall longer than one buffer drops the lost time (the DAW was late too); eta-send pads with silence */
        if (now > next + (uint64_t)(e->frames * 1e9 / e->rate)) next = now;
        publish(e, half ^ 1);   /* the half the host filled last time */
        InterlockedAdd64(&e->pos, e->frames);
        e->stamp = (LONG64)now;
        e->cb->bufferSwitch(half, 1);
        half ^= 1;
    }
    return 0;
}

static HRESULT STDMETHODCALLTYPE qi(Eta *e, REFIID iid, void **out)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &CLSID_EtaDirect)) { *out = e; e->vt->AddRef(e); return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE addref(Eta *e) { return InterlockedIncrement(&e->refs); }

static ASIOError a_stop(Eta *e);
static ASIOError a_dispose(Eta *e);

static ULONG STDMETHODCALLTYPE release(Eta *e)
{
    ULONG n = InterlockedDecrement(&e->refs);
    if (n) return n;
    a_dispose(e);
    if (e->shm) UnmapViewOfFile(e->shm);
    if (e->map) CloseHandle(e->map);
    HeapFree(GetProcessHeap(), 0, e);
    InterlockedDecrement(&objects);
    return 0;
}

static ASIOBool a_init(Eta *e, void *sys)
{
    (void)sys;
    if (e->shm) return 1;
    char base[MAX_PATH], path[MAX_PATH + 32];
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", base, MAX_PATH);
    if (!n || n >= MAX_PATH) { snprintf(e->err, sizeof e->err, "LOCALAPPDATA is not set"); return 0; }
    snprintf(path, sizeof path, "%s\\ETA", base);
    CreateDirectoryA(path, NULL);   /* eta-send makes it too; whichever runs first */
    snprintf(path, sizeof path, "%s" ETA_DIRECT_FILE, base);
    HANDLE f = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { snprintf(e->err, sizeof e->err, "can't open %%LOCALAPPDATA%%" ETA_DIRECT_FILE " (%lu)", GetLastError()); return 0; }
    e->map = CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, sizeof(eta_direct_shm), NULL);
    CloseHandle(f);
    e->shm = e->map ? MapViewOfFile(e->map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(eta_direct_shm)) : NULL;
    if (!e->shm) { snprintf(e->err, sizeof e->err, "can't map %%LOCALAPPDATA%%" ETA_DIRECT_FILE " (%lu)", GetLastError()); return 0; }
    return 1;
}

static void a_name(Eta *e, char *s) { (void)e; strcpy(s, "ETA Direct"); }
static long a_version(Eta *e) { (void)e; return 1; }
static void a_errmsg(Eta *e, char *s) { strcpy(s, e->err[0] ? e->err : "no error"); }

static ASIOError a_start(Eta *e)
{
    if (!e->cb) return ASE_InvalidMode;
    if (e->running) return ASE_OK;
    e->pos = 0;
    e->stamp = (LONG64)plat_mono_ns();
    while (!new_gen(e, e->shm->hdr.gen, true)) {}
    e->running = 1;
    e->thread = CreateThread(NULL, 0, clock_thread, e, 0, NULL);
    if (!e->thread) { e->running = 0; new_gen(e, e->gen, false); return ASE_HWMalfunction; }
    return ASE_OK;
}

static ASIOError a_stop(Eta *e)
{
    if (!e->running) return ASE_OK;
    e->running = 0;
    WaitForSingleObject(e->thread, INFINITE);
    CloseHandle(e->thread);
    e->thread = NULL;
    new_gen(e, e->gen, false);   /* not when another program is heard */
    return ASE_OK;
}

static ASIOError a_channels(Eta *e, long *in, long *out) { (void)e; *in = 0; *out = 2; return ASE_OK; }

/* ponytail: one buffer of ours plus eta-send's read point (8 ms and up to one more buffer, drv_point.h); the receiver's buffer comes on top, unknown here */
static ASIOError a_latencies(Eta *e, long *in, long *out)
{
    *in = 0;
    *out = 2 * (e->frames ? e->frames : PREF_FRAMES) + (long)(e->rate * 0.008);
    return ASE_OK;
}

static ASIOError a_bufsize(Eta *e, long *mn, long *mx, long *pref, long *gran)
{
    (void)e; *mn = MIN_FRAMES; *mx = MAX_FRAMES; *pref = PREF_FRAMES; *gran = -1;   /* powers of two */
    return ASE_OK;
}

static ASIOError a_can_rate(Eta *e, double r)
{
    unsigned takes = e->shm ? e->shm->takes : 0;
    for (size_t i = 0; i < ETA_DIRECT_NRATES; i++) if (r == ETA_DIRECT_RATES[i] && (!takes || takes >> i & 1)) return ASE_OK;
    return ASE_NoClock;
}

static ASIOError a_get_rate(Eta *e, double *r) { *r = e->rate; return ASE_OK; }

static ASIOError a_set_rate(Eta *e, double r)
{
    if (r == 0) return ASE_OK;   /* "external clock": ours always is */
    if (a_can_rate(e, r)) return ASE_NoClock;
    if (r == e->rate) return ASE_OK;
    bool was = e->running;
    a_stop(e);
    e->rate = r;
    return was ? a_start(e) : ASE_OK;   /* a new gen: eta-send re-opens the stream at the new rate */
}

static ASIOError a_clocks(Eta *e, ASIOClockSource *c, long *n)
{
    (void)e;
    if (*n < 1) return ASE_InvalidParameter;
    memset(c, 0, sizeof *c);
    c->associatedChannel = c->associatedGroup = -1;
    c->isCurrentSource = 1;
    strcpy(c->name, "DAC (via ETA receiver)");
    *n = 1;
    return ASE_OK;
}

static ASIOError a_set_clock(Eta *e, long i) { (void)e; return i == 0 ? ASE_OK : ASE_InvalidParameter; }

static ASIOError a_position(Eta *e, ASIO64 *pos, ASIO64 *stamp)
{
    uint64_t p = (uint64_t)e->pos, t = (uint64_t)e->stamp;
    pos->hi = (unsigned long)(p >> 32); pos->lo = (unsigned long)p;
    stamp->hi = (unsigned long)(t >> 32); stamp->lo = (unsigned long)t;
    return ASE_OK;
}

static ASIOError a_chinfo(Eta *e, ASIOChannelInfo *ci)
{
    if (ci->isInput || ci->channel < 0 || ci->channel > 1) return ASE_InvalidParameter;
    ci->isActive = e->bufs[ci->channel][0] != NULL;
    ci->channelGroup = 0;
    ci->type = ASIOSTInt32LSB;
    strcpy(ci->name, ci->channel ? "ETA Right" : "ETA Left");
    return ASE_OK;
}

static ASIOError a_create(Eta *e, ASIOBufferInfo *bi, long n, long frames, ASIOCallbacks *cb)
{
    if (e->running) return ASE_InvalidMode;
    if (!e->shm || !cb || frames < MIN_FRAMES || frames > MAX_FRAMES) return ASE_InvalidParameter;
    for (long i = 0; i < n; i++) if (bi[i].isInput || bi[i].channelNum < 0 || bi[i].channelNum > 1) return ASE_InvalidParameter;
    a_dispose(e);
    e->alloc = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (size_t)frames * 4 * 4);   /* 2 channels x 2 halves */
    if (!e->alloc) return ASE_NoMemory;
    for (long i = 0; i < n; i++)
        for (int h = 0; h < 2; h++)
            bi[i].buffers[h] = e->bufs[bi[i].channelNum][h] = (int32_t *)e->alloc + ((size_t)bi[i].channelNum * 2 + h) * frames;
    e->frames = frames;
    e->cb = cb;
    return ASE_OK;
}

static ASIOError a_dispose(Eta *e)
{
    a_stop(e);
    if (e->alloc) HeapFree(GetProcessHeap(), 0, e->alloc);
    e->alloc = NULL;
    memset(e->bufs, 0, sizeof e->bufs);
    e->cb = NULL;
    return ASE_OK;
}

static ASIOError a_panel(Eta *e)
{
    (void)e;
    MessageBoxA(NULL, "ETA plays to the receiver's DAC through eta-send.\n"
                      "Send cycle and receiver buffer: eta-tui, or Speakers (ETA) > Properties > ETA tab.",
                "ETA", MB_OK | MB_ICONINFORMATION);
    return ASE_OK;
}

static ASIOError a_future(Eta *e, long sel, void *opt) { (void)e; (void)sel; (void)opt; return ASE_InvalidParameter; }
static ASIOError a_ready(Eta *e) { (void)e; return ASE_NotPresent; }   /* we read the host's half one switch later */

static const EtaVtbl vtbl = {
    qi, addref, release, a_init, a_name, a_version, a_errmsg, a_start, a_stop, a_channels, a_latencies,
    a_bufsize, a_can_rate, a_get_rate, a_set_rate, a_clocks, a_set_clock, a_position, a_chinfo,
    a_create, a_dispose, a_panel, a_future, a_ready,
};

/* ---- COM plumbing ---- */
static HRESULT STDMETHODCALLTYPE cf_qi(IClassFactory *f, REFIID iid, void **out)
{
    if (IsEqualIID(iid, &IID_IUnknown) || IsEqualIID(iid, &IID_IClassFactory)) { *out = f; return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE cf_addref(IClassFactory *f) { (void)f; return 2; }
static ULONG STDMETHODCALLTYPE cf_release(IClassFactory *f) { (void)f; return 1; }

static HRESULT STDMETHODCALLTYPE cf_create(IClassFactory *f, IUnknown *outer, REFIID iid, void **out)
{
    (void)f;
    *out = NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    Eta *e = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *e);
    if (!e) return E_OUTOFMEMORY;
    e->vt = &vtbl;
    e->refs = 1;
    e->rate = 48000;
    InterlockedIncrement(&objects);
    HRESULT hr = qi(e, iid, out);
    release(e);
    return hr;
}

static HRESULT STDMETHODCALLTYPE cf_lock(IClassFactory *f, BOOL lock)
{
    (void)f;
    if (lock) InterlockedIncrement(&locks); else InterlockedDecrement(&locks);
    return S_OK;
}

static IClassFactoryVtbl cf_vtbl = { cf_qi, cf_addref, cf_release, cf_create, cf_lock };
static IClassFactory factory = { &cf_vtbl };

__declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    if (!IsEqualCLSID(clsid, &CLSID_EtaDirect)) { *out = NULL; return CLASS_E_CLASSNOTAVAILABLE; }
    return cf_qi(&factory, iid, out);
}

__declspec(dllexport) HRESULT WINAPI DllCanUnloadNow(void) { return objects || locks ? S_FALSE : S_OK; }

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h);
    return TRUE;
}
