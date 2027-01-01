/* Playing on this PC's own outputs, without Windows' mixer: WASAPI exclusive mode, and the ASIO drivers that are installed. SPDX-License-Identifier: MIT
 *
 * It happens in a second eta-player.exe (`--play-here <id>`): a driver that hangs or crashes takes that one with it, not the window. The window writes the
 * commands eta-send knows (`play files`, `play pause`, ...) to its input and reads a line of JSON for each; eta-send's own player (its player.c) loads and
 * decodes there too, so a song is the same as on a receiver. The device runs at the song's rate, or the song is skipped and the reason said, or, if the user wants it, converted (convert.h).
 * An output's id: Windows' own, or `asio:<name>`. The ASIO interface is declared here, as eta-sender's eta_direct.c does, with no file of Steinberg's SDK. ASIO is a
 * registered trademark of Steinberg Media Technologies GmbH. */
#define COBJMACROS
#include "app.h"
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>
#include <stdarg.h>
#include "../eta-sender/linux/eta-send/player.h"
#include "convert.h"

static const wchar_t ASIO[] = L"asio:";
enum { ASIO_N = 5 };

static ULONGLONG awake_ms(void) { ULONGLONG t = 0; QueryUnbiasedInterruptTime(&t); return t / 10000; }   /* without the time the PC sleeps: that is no hung driver */

/* ---- what there is ---- */

bool out_is_asio(const wchar_t *id) { return !wcsncmp(id, ASIO, ASIO_N); }

static bool name_of(IMMDevice *d, wchar_t *out, int cap)
{
    IPropertyStore *s;
    PROPVARIANT v;
    out[0] = 0;
    if (FAILED(IMMDevice_OpenPropertyStore(d, STGM_READ, &s))) return false;
    PropVariantInit(&v);
    if (SUCCEEDED(IPropertyStore_GetValue(s, &PKEY_Device_FriendlyName, &v)) && v.vt == VT_LPWSTR) lstrcpynW(out, v.pwszVal, cap);
    PropVariantClear(&v);
    IPropertyStore_Release(s);
    return out[0];
}
static IMMDeviceEnumerator *devices(void)
{
    IMMDeviceEnumerator *e;
    return SUCCEEDED(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&e)) ? e : NULL;
}
/* An unplugged one has its name too. */
static void name_by_id(const wchar_t *id, wchar_t *out, int cap)
{
    IMMDevice *d;
    IMMDeviceEnumerator *e;
    lstrcpynW(out, out_is_asio(id) ? id + ASIO_N : L"The output", cap);
    if (out_is_asio(id) || !(e = devices())) return;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(e, id, &d))) { wchar_t n[200]; if (name_of(d, n, N(n))) lstrcpynW(out, n, cap); IMMDevice_Release(d); }
    IMMDeviceEnumerator_Release(e);
}
/* HDMI or DisplayPort. */
static const PROPERTYKEY FORM = { { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } }, 0 };   /* PKEY_AudioEndpoint_FormFactor, which MinGW only declares */
static bool is_screen(const wchar_t *id)
{
    IMMDevice *d;
    IPropertyStore *s;
    PROPVARIANT v;
    bool yes = false;
    IMMDeviceEnumerator *e = out_is_asio(id) ? NULL : devices();
    if (!e) return false;
    if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(e, id, &d))) {
        if (SUCCEEDED(IMMDevice_OpenPropertyStore(d, STGM_READ, &s))) {
            PropVariantInit(&v);
            yes = SUCCEEDED(IPropertyStore_GetValue(s, &FORM, &v)) && v.vt == VT_UI4 && v.ulVal == DigitalAudioDisplayDevice;
            PropVariantClear(&v);
            IPropertyStore_Release(s);
        }
        IMMDevice_Release(d);
    }
    IMMDeviceEnumerator_Release(e);
    return yes;
}
static void add_out(outs *o, const wchar_t *id, const wchar_t *name, bool can)
{
    if (o->n == N(o->d) || wcsstr(name, L"(ETA)") || !wcscmp(name, L"ETA Direct")) return;   /* ETA's own lead to the receiver */
    for (int i = 0; i < o->n; i++) if (!wcscmp(o->d[i].id, id)) return;   /* a driver with a 64-bit version comes first */
    lstrcpynW(o->d[o->n].id, id, N(o->d[0].id));
    lstrcpynW(o->d[o->n].name, name, N(o->d[0].name));
    o->d[o->n++].can = can;
}
static DWORD WINAPI lister(void *arg)
{
    outs *o = arg;
    IMMDeviceCollection *c;
    IMMDevice *d;
    UINT n = 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *e = devices();
    if (e && SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(e, eRender, DEVICE_STATE_ACTIVE, &c))) {
        IMMDeviceCollection_GetCount(c, &n);
        for (UINT i = 0; i < n; i++) {
            wchar_t name[200], *id;
            if (FAILED(IMMDeviceCollection_Item(c, i, &d))) continue;
            if (name_of(d, name, N(name)) && SUCCEEDED(IMMDevice_GetId(d, &id))) { add_out(o, id, name, true); CoTaskMemFree(id); }
            IMMDevice_Release(d);
        }
        IMMDeviceCollection_Release(c);
    }
    if (e) IMMDeviceEnumerator_Release(e);
    for (int old = 0; old < 2; old++) {   /* ETA Player has 64 bits, and can't load a driver with 32 */
        HKEY k;
        wchar_t id[200];
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\ASIO", 0, KEY_READ | (old ? KEY_WOW64_32KEY : KEY_WOW64_64KEY), &k)) continue;
        wcscpy(id, ASIO);
        for (DWORD i = 0, len = N(id) - ASIO_N; !RegEnumKeyExW(k, i, id + ASIO_N, &len, NULL, NULL, NULL, NULL); i++, len = N(id) - ASIO_N) add_out(o, id, id + ASIO_N, !old);
        RegCloseKey(k);
    }
    CoUninitialize();
    if (!PostMessageW(win, WM_APP_OUTS, 0, (LPARAM)o)) free(o);
    return 0;
}
void out_list(void)
{
    outs *o = calloc(1, sizeof *o);
    HANDLE t = o ? CreateThread(NULL, 0, lister, o, 0, NULL) : NULL;
    if (t) CloseHandle(t); else free(o);
}

/* ---- the second process: what every output needs ---- */

static CRITICAL_SECTION turn;   /* player_want and the player_read after it, with no command in between: the song could have another format by then */
static wchar_t dev_id[200];
static char dev[400];           /* its name */
static char trouble[600];
static volatile DWORD trouble_at;
static volatile ULONGLONG beat;   /* the driver came back from its last call */
static volatile bool quit;
static HANDLE done;
static struct {
    eta_phys p;
    uint32_t rate;
    int32_t lead;               /* frames of silence first: many DACs are mute while they find a new rate */
    uint32_t tail;              /* frames in the device's memory */
    volatile uint64_t silent;   /* frames since the music ended */
    volatile bool other;        /* the song due has another format */
    uint8_t mark;
    eta_phys q;                 /* what the device gets: the song's own (p, rate), or what C makes of it */
    uint32_t out, only;
    int order;
    bool undithered;
} S;
static conv C;                  /* C.h: it converts */
static volatile bool convert;   /* the user wants to hear what the device can't take as it is, */
static volatile int loud = 100;   /* and at this volume */
static volatile uint32_t only;   /* the user's sample rate: nothing else is asked of the device. A screen may say that it takes 44.1 kHz too, and then is silent: nothing tells, so the window starts it with 48000. 0: the song's own, if it can be */
static bool barred(uint32_t rate) { return only && !conv_is_dsd(only) && rate != only; }
static volatile int modulator;   /* how DSD is made: BAE_SDM_STANDARD or BAE_SDM_PRECISION */
static volatile bool undithered;   /* Dither is off: a lossy song (lossy.h) plays as any other */
static bool lossy_song(eta_phys p) { return p == ETA_PHYS_S24_4 && !undithered; }
static volatile bool fed;        /* crossfeed, */
static eta_feed cross;        /* like this; `turn` guards it */
static volatile int filter;      /* the ETA Filter's switch: FILTER_AUTO, FILTER_ON or FILTER_OFF */
static volatile uint32_t to_rate, to_dsd; static volatile int to_bits;   /* for the window; 0: nothing is converted */
static volatile bool whole;     /* C.whole: at full volume it is as it was */


static void say(const char *fmt, ...)
{
    va_list a;
    EnterCriticalSection(&turn);
    va_start(a, fmt);
    vsnprintf(trouble, sizeof trouble, fmt, a);
    va_end(a);
    for (char *c = trouble; *c; c++) if (*c == '"') *c = '\''; else if (*c == '\\') *c = '/'; else if ((unsigned char)*c < 32) *c = ' ';   /* it goes into JSON */
    trouble_at = GetTickCount() | 1;
    LeaveCriticalSection(&turn);
}
static void command(const char *cmd, char *reply, size_t cap)
{
    EnterCriticalSection(&turn);
    player_command(cmd, &(player_who){ 0 }, reply, cap);
    LeaveCriticalSection(&turn);
}
#define FAIL(...) do { char r_[200]; say(__VA_ARGS__); command("play stop", r_, sizeof r_); } while (0)   /* the output itself: no other song would play either */

static bool is_dop(void) { char j[2048]; player_json(j, sizeof j); return strstr(j, "\"dop\":true"); }
static void begin(eta_phys p, uint32_t rate)
{
    conv_close(&C);
    S.p = S.q = p; S.rate = S.out = rate; S.silent = 0; S.other = false; S.only = only; S.order = modulator; S.undithered = undithered;
    S.lead = (int32_t)(rate / 5);
    S.mark = p == ETA_PHYS_S24_3 && is_dop() ? 0xFA : 0;
}
static bool begin_as(eta_phys p, uint32_t rate, eta_phys q, uint32_t out, bool dsd)
{
    begin(p, rate);
    S.q = q; S.out = out;
    S.lead = (int32_t)(out / 5);
    S.mark = 0;
    if (!conv_open(&C, p, rate, q, out)) return false;
    if (S.undithered && p == ETA_PHYS_S24_4 && q == ETA_PHYS_S24_3 && rate == out) C.whole = true;
    if (dsd) { conv_to_dsd(&C, S.order); S.mark = 0xFA; }
    return true;
}
static bool turned(void) { return convert && loud < 100; }
static uint32_t no_dop;          /* the lowest rate at which the device refused DoP; 0: none yet */
static volatile bool by_dop;     /* the user says that the device knows DoP */
/* WASAPI: DSD as DoP at this rate, only when the user chose it, as no device says whether it knows DoP. false: as PCM, which is then converted like any other song. */
static bool goes_dop(uint32_t rate) { return (by_dop || conv_is_dsd(only)) && (!convert || !((no_dop && rate >= no_dop) || turned() || barred(rate))); }
static void dsd_changed(void) { if (!out_is_asio(dev_id)) player_dsd_changed(); }   /* the next DSD song asks again. An ASIO driver gets DSD as it is, whatever is set */
static bool altered(eta_phys p) { return turned() || (convert && (fed || conv_is_dsd(only) || lossy_song(p) || filter_runs(filter))); }   /* a lossy song gets dither */
/* The song due is DSD in 24 bits, and what plays is converted: a stream ends there. */
static bool dop_due(void) { return C.h && S.p == ETA_PHYS_S24_3 && S.rate >= 176400 && is_dop(); }
static uint32_t song_in(uint8_t *b, uint32_t n)   /* as the song has them */
{
    eta_phys p;
    uint32_t r, k = 0;
    EnterCriticalSection(&turn);
    C.cross.on = fed; C.cross.feed = cross;
    C.filter.on = filter_runs(filter);
    if (player_want(&p, &r) && p == S.p && r == S.rate && !dop_due()) { k = player_read(b, n); if (dop_due()) k = conv_before_dop(b, k); }
    S.other = player_want(&p, &r) && (p != S.p || r != S.rate || dop_due());
    LeaveCriticalSection(&turn);
    return k;
}
static void fill_in(uint8_t *b, uint32_t n)   /* as the device gets them */
{
    uint32_t k, f = frame_bytes(S.p);
    if (S.lead > 0) { S.lead -= (int32_t)n; quiet(S.q, b, 0, n, C.dsd ? &C.mark : &S.mark); return; }
    if (!C.h) {
        k = song_in(b, n);
        quiet(S.p, b, k, n, &S.mark);
        S.silent = k ? n - k : S.silent + n;
        return;
    }
    for (uint32_t m; n; n -= m, b += (size_t)m * frame_bytes(S.q)) {
        m = n < CONV_PIECE ? n : CONV_PIECE;
        uint32_t need = conv_need(&C, m);
        k = need ? song_in(C.raw, need) : 0;
        memset(C.raw + (size_t)k * f, 0, (size_t)(need - k) * f);
        conv_run(&C, C.raw, need, b, m, conv_gain(loud));
        S.silent = k ? (uint64_t)(need - k) * S.out / S.rate : S.silent + m;
    }
}
/* The stream can end: the next song needs another one and this one is played, or nothing came for 5 s, and other programs may have the device. */
static bool over(void) { return quit || S.only != only || (C.h && S.p == ETA_PHYS_S24_4 && S.undithered != undithered) || (C.dsd && S.order != modulator) || (C.h ? !convert : S.mark || S.p == ETA_PHYS_DSD32 ? turned() : altered(S.p)) || (S.other && S.silent > S.tail) || S.silent > 5ull * S.out; }
static uint32_t in_filter(void) { return C.h ? (uint32_t)((uint64_t)C.taps * S.out / S.rate) + 1 : 0; }   /* what the converter still holds of a song that ended */
static void shows(void) { to_rate = C.h ? S.out : 0; to_bits = C.h ? song_bits(S.q) : 0; to_dsd = C.dsd ? conv_dsd_name(S.out) : 0; whole = C.whole; }
static bool filtered(void) { return to_rate && filter_runs(filter); }
static bool changed(void) { return to_rate && !(whole && loud == 100 && !fed && !filtered()); }
static void started(void) { EnterCriticalSection(&turn); trouble[0] = 0; shows(); LeaveCriticalSection(&turn); }
static volatile uint32_t rates;   /* bits of CONV_RATE, from an ASIO driver */
static uint32_t refused;   /* a rate the driver doesn't have: no need for a second try */


/* ---- WASAPI, exclusive ---- */

static const GUID PCM = { 1, 0, 0x10, { 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 } };   /* KSDATAFORMAT_SUBTYPE_PCM */
typedef struct { IAudioClient *c; uint32_t rate; HRESULT hr; WAVEFORMATEXTENSIBLE w; } wasapi;

static bool wasapi_takes(form f, void *with)
{
    wasapi *a = with;
    if (FAILED(a->hr) && a->hr != AUDCLNT_E_UNSUPPORTED_FORMAT) return false;   /* the device is gone or in use: no format is to blame */
    WORD frame = (WORD)(2 * f.bytes);
    a->w = (WAVEFORMATEXTENSIBLE){ .Format = { WAVE_FORMAT_EXTENSIBLE, 2, a->rate, a->rate * frame, frame, (WORD)(8 * f.bytes), 22 },
                                   .Samples.wValidBitsPerSample = (WORD)f.bits, .dwChannelMask = 3, .SubFormat = PCM };
    a->hr = IAudioClient_IsFormatSupported(a->c, AUDCLNT_SHAREMODE_EXCLUSIVE, &a->w.Format, NULL);
    if (a->hr != S_OK && f.bits == 16) {   /* some drivers know 16 bits only the old way */
        a->w.Format.wFormatTag = WAVE_FORMAT_PCM;
        a->w.Format.cbSize = 0;
        a->hr = IAudioClient_IsFormatSupported(a->c, AUDCLNT_SHAREMODE_EXCLUSIVE, &a->w.Format, NULL);
    }
    if (a->hr == S_FALSE || a->hr == E_INVALIDARG) a->hr = AUDCLNT_E_UNSUPPORTED_FORMAT;
    return a->hr == S_OK;
}
static void wasapi_fail(HRESULT hr)
{
    if (hr == AUDCLNT_E_DEVICE_IN_USE) FAIL("Another app is using %s. Close it, then press play.", dev);
    else if (hr == AUDCLNT_E_EXCLUSIVE_MODE_NOT_ALLOWED) FAIL("Windows doesn't let apps take control of %s. Open its Properties in Windows. Under Advanced, allow applications to take exclusive control.", dev);
    else if (hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) FAIL("%s isn't connected.", dev);
    else FAIL("%s doesn't work (Windows error 0x%08lx).", dev, (unsigned long)hr);
}
/* Plays until over() or a failure. false: it doesn't take this format. */
static bool wasapi_play(void)
{
    IMMDeviceEnumerator *e = devices();
    IMMDevice *d = NULL;
    IAudioRenderClient *r = NULL;
    wasapi a = { .rate = S.out };
    HANDLE ready = CreateEventW(NULL, FALSE, FALSE, NULL), fast = NULL;
    uint8_t *b = NULL;
    BYTE *to;
    UINT32 n = 0;
    DWORD state = 0, task = 0;
    REFERENCE_TIME period = 500000, least;   /* 50 ms: a player needs no short delay */
    form f = { 0, 0 };
    bool takes = true, usual = false;
    HRESULT hr = e ? IMMDeviceEnumerator_GetDevice(e, dev_id, &d) : E_FAIL;
    if (SUCCEEDED(hr) && (FAILED(IMMDevice_GetState(d, &state)) || state != DEVICE_STATE_ACTIVE)) hr = AUDCLNT_E_DEVICE_INVALIDATED;
    for (int tries = 0; SUCCEEDED(hr) && tries < 4; tries++) {   /* every Initialize that fails needs a new client */
        if (a.c) { IAudioClient_Release(a.c); a.c = NULL; }
        a.hr = S_OK;
        if (FAILED(hr = IMMDevice_Activate(d, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&a.c))) break;
        if (!pick_form(S.q, wasapi_takes, &a, &f)) { hr = a.hr; break; }
        hr = IAudioClient_Initialize(a.c, AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, period, period, &a.w.Format, NULL);
        if (SUCCEEDED(hr)) break;
        if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED && SUCCEEDED(IAudioClient_GetBufferSize(a.c, &n)) && tries < 3) { period = (REFERENCE_TIME)(1e7 * n / S.out + 0.5); hr = S_OK; }
        else if ((hr == AUDCLNT_E_INVALID_DEVICE_PERIOD || hr == AUDCLNT_E_BUFFER_SIZE_ERROR || hr == E_INVALIDARG || hr == E_OUTOFMEMORY) && !usual && tries < 3)
            usual = SUCCEEDED(hr = IAudioClient_GetDevicePeriod(a.c, &period, &least));   /* 50 ms is too long for it: its own */
    }
    if (hr == AUDCLNT_E_UNSUPPORTED_FORMAT) { takes = false; goto out; }
    if (FAILED(hr) || FAILED(hr = IAudioClient_SetEventHandle(a.c, ready)) || FAILED(hr = IAudioClient_GetBufferSize(a.c, &n)) ||
        FAILED(hr = IAudioClient_GetService(a.c, &IID_IAudioRenderClient, (void **)&r))) { wasapi_fail(hr); goto out; }
    if (!(b = malloc((size_t)n * 8))) { FAIL("Not enough memory."); goto out; }
    S.tail = 2 * n + in_filter();
    fast = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
    for (bool runs = false; !over();) {
        beat = awake_ms();
        if (runs && WaitForSingleObject(ready, 2000) != WAIT_OBJECT_0) {   /* unplugged, or the driver stands still */
            hr = IMMDevice_GetState(d, &state);
            if (FAILED(hr) || state != DEVICE_STATE_ACTIVE) wasapi_fail(AUDCLNT_E_DEVICE_INVALIDATED); else FAIL("%s stopped playing.", dev);
            break;
        }
        if (FAILED(hr = IAudioRenderClient_GetBuffer(r, n, &to))) { wasapi_fail(hr); break; }
        fill_in(b, n);
        eta_convert(S.q, form_wire(f), b, to, n);
        if (FAILED(hr = IAudioRenderClient_ReleaseBuffer(r, n, 0)) || (!runs && FAILED(hr = IAudioClient_Start(a.c)))) { wasapi_fail(hr); break; }
        if (!runs) started();
        runs = true;
    }
    IAudioClient_Stop(a.c);
    if (fast) AvRevertMmThreadCharacteristics(fast);
out:
    free(b);
    if (r) IAudioRenderClient_Release(r);
    if (a.c) IAudioClient_Release(a.c);
    if (d) IMMDevice_Release(d);
    if (e) IMMDeviceEnumerator_Release(e);
    CloseHandle(ready);
    return takes;
}

/* ---- ASIO: the interface, from its published description (long has 32 bits here) ---- */

typedef struct { long hi, lo; } asio_64;
typedef struct { long channel, input, active, group, type; char name[32]; } asio_channel;
typedef struct { long input, channel; void *half[2]; } asio_buffer;
typedef struct { void (*turn)(long half, long direct); void (*rate)(double rate); long (*ask)(long what, long value, void *message, double *more); void *(*turn_time)(void *time, long half, long direct); } asio_calls;
typedef struct { long kind; char more[508]; } asio_format;   /* 0: PCM, 1: DSD */
enum { ASIO_SET_FORMAT = 0x23111961, ASIO_DONE = 0x3f4847a0 };
typedef struct asio asio;
struct asio {
    const struct {
        HRESULT (STDMETHODCALLTYPE *QueryInterface)(asio *, REFIID, void **);
        ULONG (STDMETHODCALLTYPE *AddRef)(asio *);
        ULONG (STDMETHODCALLTYPE *Release)(asio *);
        long (*init)(asio *, void *window);
        void (*name)(asio *, char *);
        long (*version)(asio *);
        void (*error)(asio *, char *);
        long (*start)(asio *);
        long (*stop)(asio *);
        long (*channels)(asio *, long *in, long *out);
        long (*latencies)(asio *, long *in, long *out);
        long (*sizes)(asio *, long *least, long *most, long *best, long *step);
        long (*can_rate)(asio *, double);
        long (*rate)(asio *, double *);
        long (*set_rate)(asio *, double);
        long (*clocks)(asio *, void *, long *);
        long (*set_clock)(asio *, long);
        long (*position)(asio *, asio_64 *, asio_64 *);
        long (*channel)(asio *, asio_channel *);
        long (*make)(asio *, asio_buffer *, long n, long frames, asio_calls *);
        long (*drop)(asio *);
        long (*panel)(asio *);
        long (*future)(asio *, long what, void *);
        long (*ready)(asio *);
    } *v;
};

static struct { asio *a; asio_buffer b[2]; long type[2]; uint32_t n; uint8_t *mem; bool ready; volatile bool again; volatile LONG turns; } A;

static void a_turn(long half, long direct)   /* on the driver's thread */
{
    (void)direct;
    fill_in(A.mem, A.n);
    for (int c = 0; c < 2; c++) asio_put(A.type[c], S.q, A.mem, c, A.b[c].half[half & 1], A.n);
    if (A.ready) A.a->v->ready(A.a);
    InterlockedIncrement(&A.turns);
}
static void *a_turn_time(void *time, long half, long direct) { (void)time; a_turn(half, direct); return NULL; }
static void a_rate(double rate) { if (fabs(rate - (S.q == ETA_PHYS_DSD32 ? 32.0 : 1) * S.out) > 1) A.again = true; }
static long a_ask(long what, long value, void *message, double *more)
{
    (void)message; (void)more;
    switch (what) {
    case 1: return value >= 1 && value <= 6;   /* does it know this question? */
    case 2: return 2;                          /* the version of ASIO */
    case 3: case 4: case 5: A.again = true; return 1;   /* start anew: its settings changed */
    case 6: return 1;                          /* other latencies: no matter */
    }
    return 0;
}
static bool asio_class(CLSID *id)
{
    wchar_t t[80], key[260];
    DWORD n = sizeof t;
    swprintf(key, N(key), L"SOFTWARE\\ASIO\\%ls", dev_id + ASIO_N);
    return !RegGetValueW(HKEY_LOCAL_MACHINE, key, L"CLSID", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, NULL, t, &n) && SUCCEEDED(CLSIDFromString(t, id));
}
static void pump(DWORD ms)   /* drivers have windows of their own on this thread */
{
    MSG m;
    MsgWaitForMultipleObjects(0, NULL, FALSE, ms, QS_ALLINPUT);
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    beat = awake_ms();
}
static bool asio_play(void)
{
    static ULONGLONG since;
    static int often;
    static asio_calls calls = { a_turn, a_rate, a_ask, a_turn_time };
    CLSID id;
    bool dsd = S.q == ETA_PHYS_DSD32, takes = true, made = false;
    double rate = dsd ? 32.0 * S.out : S.out, now = 0;
    long in = 0, out = 0, least, most, best = 0, step;
    asio_format kind = { .kind = dsd };
    memset(&A, 0, sizeof A);
    if (!asio_class(&id) || FAILED(CoCreateInstance(&id, NULL, CLSCTX_INPROC_SERVER, &id, (void **)&A.a))) { FAIL("The ASIO driver %s isn't installed correctly.", dev); return true; }
    if (!A.a->v->init(A.a, GetDesktopWindow())) {
        char t[256] = "";
        wchar_t w[256];
        A.a->v->error(A.a, t);
        t[255] = 0;
        MultiByteToWideChar(CP_ACP, 0, t, -1, w, N(w));
        char u[800];
        FAIL("%s didn't start. Check that it is connected and that no other app is using it. %.300s", dev, utf8(w, u, sizeof u));
        goto out;
    }
    if (A.a->v->channels(A.a, &in, &out) || out < 2) { FAIL("%s has no stereo output.", dev); goto out; }
    bool set = A.a->v->future(A.a, ASIO_SET_FORMAT, &kind) == ASIO_DONE;   /* most drivers don't know the question: then it is PCM */
    if (dsd && !set) { takes = false; goto out; }
    if (!dsd) { uint32_t has = 0; for (int i = 0; i < CONV_RATES; i++) has |= (uint32_t)!A.a->v->can_rate(A.a, CONV_RATE[i]) << i; rates = has; }
    long e = A.a->v->can_rate(A.a, rate);
    if (!e) e = A.a->v->set_rate(A.a, rate);
    if (e == -1000 || e == -999) { FAIL("%s isn't connected, or another app is using it.", dev); goto out; }   /* no other song would play either */
    if (e) { takes = false; refused = S.out; goto out; }
    for (int i = 0; !A.a->v->rate(A.a, &now) && fabs(now - rate) > 1 && i < 20; i++) pump(50);   /* some take a moment */
    if (fabs(now - rate) > 1) { takes = false; refused = S.out; goto out; }
    for (int c = 0; c < 2; c++) {
        asio_channel ch = { .channel = c };
        if (A.a->v->channel(A.a, &ch)) { FAIL("%s didn't say which outputs it has.", dev); goto out; }
        if (!asio_takes(ch.type, S.q)) { takes = false; goto out; }
        A.type[c] = ch.type;
        A.b[c].channel = c;
    }
    if (A.a->v->sizes(A.a, &least, &most, &best, &step) || best < 1 || (dsd && best % 32)) { if (dsd) takes = false; else FAIL("%s didn't give a buffer size.", dev); goto out; }
    A.n = (uint32_t)(dsd ? best / 32 : best);
    S.tail = 3 * A.n + in_filter();
    if (!(A.mem = malloc((size_t)A.n * 8))) { FAIL("Not enough memory."); goto out; }
    if (A.a->v->make(A.a, A.b, 2, best, &calls)) { FAIL("%s didn't accept the music.", dev); goto out; }
    made = true;
    uint8_t mark = S.mark;
    quiet(S.q, A.mem, 0, A.n, &mark);   /* it may play one half before it asks for the first: zeros would be a thump in DSD */
    for (int h = 0; h < 2; h++) for (int c = 0; c < 2; c++) asio_put(A.type[c], S.q, A.mem, c, A.b[c].half[h], A.n);
    A.ready = !A.a->v->ready(A.a);
    if (A.a->v->start(A.a)) { FAIL("%s didn't start playing. Another app may be using it.", dev); goto out; }
    started();
    LONG was = 0;
    ULONGLONG moved = awake_ms();
    while (!over() && !A.again) {
        pump(10);
        if (A.turns != was) { was = A.turns; moved = beat; }
        else if (beat - moved > 3000) { FAIL("%s stopped playing. Check that it is still connected.", dev); break; }
    }
    if (A.again) {
        often = awake_ms() - since < 5000 ? often + 1 : 0;
        since = awake_ms();
        if (often > 3) { often = 0; FAIL("%s keeps restarting. Check its settings.", dev); }
    }
    A.a->v->stop(A.a);
out:
    if (made) A.a->v->drop(A.a);
    A.a->v->Release(A.a);
    free(A.mem);
    return takes;
}

/* The song in another form, the nearest that the device takes. false: it takes none of them. */
static bool converted(eta_phys p, uint32_t rate, bool by_asio)
{
    static struct { eta_phys p, q; uint32_t rate, out, only; bool dsd, undithered; } last;   /* what worked is tried first */
    if (last.only != only || last.undithered != undithered) last.rate = 0;
    last.only = only; last.undithered = undithered;
    refused = 0;
    for (int i = last.rate == rate && last.p == p ? -1 : 0; !quit; i++) {
        eta_phys q = last.q;
        uint32_t out = last.out;
        bool dsd = last.dsd;
        if (i >= 0 && !conv_try_as(only, rate, lossy_song(p), i, &q, &out, &dsd)) return false;
        if (barred(out)) continue;
        if (out == refused || !begin_as(p, rate, q, out, dsd) || !(by_asio ? asio_play() : wasapi_play())) continue;
        last.p = p; last.q = q; last.rate = rate; last.out = out; last.dsd = dsd;
        return true;
    }
    return true;
}

/* ---- the second process: its life ---- */

/* The beginning of the player's object, with what the song is converted to. j: player_json's answer, "null" or "{...". */
static const char *with_form(const char *j)
{
    static char t[200];
    if (j[0] != '{') return "";
    snprintf(t, sizeof t, "{\"to_rate\":%u,\"to_bits\":%d,\"loud\":%d,\"to_dsd\":%u,\"crossfeed\":%s,\"filter\":%s,\"filter_installed\":%s,", changed() ? (unsigned)to_rate : 0, (int)to_bits, to_rate ? (int)loud : 100, (unsigned)to_dsd, to_rate && fed ? "true" : "false", filtered() ? "true" : "false", eta_filter_installed() ? "true" : "false");
    return t;
}
static DWORD WINAPI answers(void *arg)
{
    (void)arg;
    enum { MOST = 1 << 20 };   /* `play files` with 200 long paths */
    static char line[MOST], r[8192], j[4096];
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE), out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD k, n = 0;
    while (n < MOST - 1 && ReadFile(in, line + n, MOST - 1 - n, &k, NULL) && k) {
        n += k;
        if (line[n - 1] != '\n') continue;
        line[n - 1] = 0;
        n = 0;
        if (!strcmp(line, "status")) {
            EnterCriticalSection(&turn);
            player_json(j, sizeof j);
            snprintf(r, sizeof r - 1, "{\"ok\":true,\"stuck\":%s,\"trouble\":\"%s\",\"trouble_at\":%lu,\"rates\":%u,\"player\":%s%s}", awake_ms() - beat > 10000 ? "true" : "false", trouble, trouble[0] ? trouble_at : 0ul, (unsigned)rates, with_form(j), j[0] == '{' ? j + 1 : j);
            LeaveCriticalSection(&turn);
        } else if (!strncmp(line, "play convert ", 13)) {
            bool on = !strcmp(line + 13, "on");
            if (!on && turned()) {   /* it would be at full volume at once */
                command("play pause", r, sizeof r - 1);
                if (strstr(r, "\"ok\":true")) say("Paused: with Convert When Needed off, music plays at full volume. Turn your amplifier down, then press play.");
            }
            convert = on;
            dsd_changed();
            strcpy(r, "{\"ok\":true}");
        } else if (!strncmp(line, "play volume ", 12)) { int v = atoi(line + 12); v = v < 0 ? 0 : v > 100 ? 100 : v; if ((v < 100) != (loud < 100)) dsd_changed(); loud = v; strcpy(r, "{\"ok\":true}"); }
        else if (!strncmp(line, "play only ", 10)) { only = (uint32_t)atoi(line + 10); dsd_changed(); strcpy(r, "{\"ok\":true}"); }
        else if (!strncmp(line, "play dsd ", 9)) { by_dop = !strcmp(line + 9, "dop"); dsd_changed(); strcpy(r, "{\"ok\":true}"); }   /* else auto. From the next song */
        else if (!strncmp(line, "play modulator ", 15)) { modulator = !strcmp(line + 15, "7") ? BAE_SDM_PRECISION : BAE_SDM_STANDARD; strcpy(r, "{\"ok\":true}"); }
        else if (!strncmp(line, "play dither ", 12)) {   /* auto or off */
            bool off = !strcmp(line + 12, "off"), known = off || !strcmp(line + 12, "auto");
            if (known) undithered = off;
            strcpy(r, known ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"dither: auto or off\"}");
        }
        else if (!strncmp(line, "play filter ", 12)) {   /* auto, on or off */
            int f = 3;
            while (f-- && strcmp(line + 12, FILTER_WORDS[f])) {}
            if (f >= 0) filter = f;
            strcpy(r, f >= 0 ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"filter: auto, on or off\"}");
        }
        else if (!strncmp(line, "play feed ", 10)) {   /* off, or its db, hz and us */
            eta_feed f;
            bool on, known = eta_feed_parse(line + 10, &on, &f);
            EnterCriticalSection(&turn);
            if (on) cross = f;
            fed = on;
            LeaveCriticalSection(&turn);
            strcpy(r, known ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"crossfeed: off, or dB, Hz and microseconds\"}");
        }
        else command(line, r, sizeof r - 1);
        strcat(r, "\n");
        if (!WriteFile(out, r, (DWORD)strlen(r), &k, NULL)) break;
    }
    quit = true;   /* the window is closed, or has another output */
    WaitForSingleObject(done, 1500);
    TerminateProcess(GetCurrentProcess(), 0);   /* also when the driver hangs */
    return 0;
}

int out_process(const wchar_t *id)
{
    wchar_t name[200];
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);   /* a driver that crashes: the window says it */
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);   /* as ASIO drivers want it */
    InitializeCriticalSection(&turn);
    lstrcpynW(dev_id, id, N(dev_id));
    name_by_id(id, name, N(name));
    utf8(name, dev, sizeof dev);
    done = CreateEventW(NULL, TRUE, FALSE, NULL);
    beat = awake_ms();
    player_init();
    eta_filter_load(NULL, NULL);   /* the ETA Filter add-on, if it is there and from ETA */
    HANDLE t = CreateThread(NULL, 0, answers, NULL, 0, NULL);
    if (!t) return 1;
    bool by_asio = out_is_asio(id);
    while (!quit) {
        eta_phys p, p2;
        uint32_t r, r2;
        pump(0);
        EnterCriticalSection(&turn);
        bool due = player_want(&p, &r), no_way = false;
        if (player_take_started()) trouble[0] = 0;
        if (due && p == ETA_PHYS_DSD32 && !by_asio) {   /* WASAPI has no DSD */
            if (goes_dop(2 * r)) player_dop();
            else if (!convert || !dsd_pcm(r) || !player_pcm(ETA_PHYS_S24_3, dsd_pcm(r), true)) { player_unplayable("DSD that can't be converted"); no_way = true; }
            due = player_want(&p, &r);
            if (due && p == ETA_PHYS_DSD32) due = false;   /* the next song, meanwhile: from the start */
        }
        LeaveCriticalSection(&turn);
        if (no_way) say("%s", convert ? "ETA Player couldn't convert this DSD song. It was skipped." : "This DSD song was skipped. To play it, turn on Convert When Needed under Play To, or choose DoP if your DAC supports it.");
        if (!due) { pump(20); continue; }
        bool dop = is_dop(), dsd = dop || p == ETA_PHYS_DSD32, full = dsd ? !turned() : !altered(p), by_c = convert && !dsd;
        if (by_c && song_bits(p) <= 24 && converted(p, r, by_asio)) continue;   /* also what the device takes as it is, which stays so at full volume: then the volume turns without a gap */
        if (full && !barred(r) && !(by_c && song_bits(p) <= 24)) { begin(p, r); if (by_asio ? asio_play() : wasapi_play()) continue; }
        if (by_c && song_bits(p) > 24 && converted(p, r, by_asio)) continue;
        if (!by_asio && dop && convert && dsd_pcm(r / 2)) {   /* once more, as PCM */
            if (full && !barred(r) && (!no_dop || r < no_dop)) no_dop = r;
            EnterCriticalSection(&turn);
            if (player_want(&p2, &r2) && p2 == p && r2 == r) player_dsd_anew();
            LeaveCriticalSection(&turn);
            continue;
        }
        char why[500];
        if (dop && !full) snprintf(why, sizeof why, "DSD can't be turned down. It plays with the volume at 100 %%");
        else if (dop) snprintf(why, sizeof why, "%s can't play DSD%u (DoP: 24-bit / %g kHz)", dev, r / 2 * 32 / 44100, r / 1000.0);
        else if (barred(r) && !convert) snprintf(why, sizeof why, "%s can only play %g kHz now", dev, only / 1000.0);
        else snprintf(why, sizeof why, "%s can't play %d-bit / %g kHz in stereo", dev, song_bits(p), r / 1000.0);
        EnterCriticalSection(&turn);
        if (player_want(&p2, &r2) && p2 == p && r2 == r) {   /* else the user went on meanwhile */
            if (p == ETA_PHYS_DSD32) player_dop();
            else { player_unplayable(why); say("%s. The song was skipped.%s", why, dop ? "" : convert ? " ETA Player couldn't convert it either." : " To play it, turn on Convert When Needed under Play To."); }
        }
        LeaveCriticalSection(&turn);
    }
    SetEvent(done);
    WaitForSingleObject(t, INFINITE);
    return 0;
}

/* ---- the window's side ---- */

bool out_here;
wchar_t out_id[200], out_name[200];
static bool screen;
static uint32_t asio_has;   /* bits of CONV_RATE that an ASIO driver said it has: only while it plays */
static const wchar_t *rate_key(void) { static wchar_t k[210]; swprintf(k, N(k), L"rate %ls", out_id); return k; }   /* each output has its own */
int out_rate(void) { return setting(rate_key(), screen ? 48000 : 0); }
int out_rate_own(void) { int r = out_rate(); return screen && r == 48000 ? 0 : r; }
void out_set_rate(int r) { set_setting(rate_key(), r >= 0 ? r : screen ? 48000 : 0); }
static const wchar_t *off_key(void) { static wchar_t k[215]; swprintf(k, N(k), L"dsp off %ls", out_here ? out_id : L"receiver"); return k; }
bool out_off(void) { return setting(off_key(), 0); }
void out_set_off(bool off) { set_setting(off_key(), off); }
static const wchar_t *filter_key(void) { static wchar_t k[210]; swprintf(k, N(k), L"filter %ls", out_id); return k; }
int out_filter(void) { int f = setting(filter_key(), FILTER_AUTO); return f == FILTER_ON || f == FILTER_OFF ? f : FILTER_AUTO; }
void out_set_filter(int f) { set_setting(filter_key(), f); }
bool out_filter_there(int said) { return eta_filter_there(said); }
static const wchar_t *dop_key(void) { static wchar_t k[210]; swprintf(k, N(k), L"dop %ls", out_id); return k; }
bool out_dop(void) { return setting(dop_key(), 0); }
/* With Convert When Needed off nothing turns the volume down. "full volume" says that the user was told since: without it, whatever ran or crashed meanwhile, they are told before anything starts. */
static bool untold(void) { return out_here && !setting(L"convert", 1) && setting(L"volume", 100) < 100 && !setting(L"full volume", 0); }
bool out_may_start(void)
{
    static bool tells;   /* a song that would come next while the box is open */
    if (!untold()) return true;
    if (tells) return false;
    tells = true;
    message(L"With Convert When Needed off, music plays at full volume. Turn your amplifier down, then press play.");
    set_setting(L"full volume", 1);
    tells = false;
    return false;
}
void out_set_convert(bool on)
{
    if (!on && setting(L"volume", 100) < 100) { turn_done(turn_take()); set_setting(L"full volume", 0); }   /* both before it is off: a song on its way doesn't start, and a crash in between loses no warning */
    set_setting(L"convert", on);
    run("play convert %s", on ? "on" : "off");
    redraw();   /* the switch is off behind the box */
    if (!on) out_may_start();
}
void out_set_dop(bool on) { set_setting(dop_key(), on); }
static const wchar_t *feed_key(void) { static wchar_t k[215]; swprintf(k, N(k), L"crossfeed %ls", out_here ? out_id : L"receiver"); return k; }
int out_feed(void) { int f = setting(feed_key(), -2); return abs(f) == 4 ? f / 2 : f >= -6 && f <= 6 && f ? f : -2; }   /* 4 was Mono, which is gone: medium */
static const int FEED[3][3] = { { 95, 700, 280 }, { 60, 700, 280 }, { 45, 700, 280 } };   /* tenths of a dB, Hz, us */
static const wchar_t *own_key(int i) { static const wchar_t *const T[] = { L"dB", L"Hz", L"us", L"resistor", L"source" }; static wchar_t k[220]; swprintf(k, N(k), L"%ls %ls", feed_key(), T[i]); return k; }
int out_feed_value(int i) { int f = abs(out_feed()) - 1; return i > 2 ? setting(own_key(i), 1) : f < 3 ? FEED[f][i] : setting(own_key(i), FEED[1][i]); }
static void own_from(int f) { if (abs(f) < 4) for (int k = 0; k < 3; k++) set_setting(own_key(k), FEED[abs(f) - 1][k]); }
void out_set_feed(int f)
{
    if (f == 5 && !setting(own_key(0), 0)) own_from(out_feed());   /* custom for the first time: from what was chosen */
    set_setting(feed_key(), f);
}
void out_set_feed_value(int i, int v)
{
    int f = out_feed();
    if (i < 3 && abs(f) != 5) { own_from(f); set_setting(feed_key(), f < 0 ? -5 : 5); }
    set_setting(own_key(i), v);
}
double out_feed_below(void) { return abs(out_feed()) == 6 ? 20 * log10(1 + pow(10, out_feed_value(3) - out_feed_value(4))) : out_feed_value(0) / 10.0; }
const char *out_feed_words(void)
{
    static char w[60];
    if (out_feed() < 0) return "play feed off";
    bool plain = out_feed() == 6;
    int db = (int)lround(out_feed_below() * 1000);
    snprintf(w, sizeof w, "play feed %d.%03d %d %d", db / 1000, db % 1000, plain ? 0 : out_feed_value(1), plain ? 0 : out_feed_value(2));
    return w;
}
static DWORD WINAPI rate_lister(void *arg)
{
    IMMDevice *d;
    uint32_t has = 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMMDeviceEnumerator *e = devices();
    if (e && SUCCEEDED(IMMDeviceEnumerator_GetDevice(e, arg, &d))) {
        static const form FORMS[] = { { 2, 16 }, { 3, 24 }, { 4, 24 }, { 4, 32 } };
        wasapi a = { 0 };
        if (SUCCEEDED(IMMDevice_Activate(d, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&a.c))) {
            for (int i = 0; i < CONV_RATES; i++) for (int k = 0; k < 4 && !(has >> i & 1); k++) { a.rate = CONV_RATE[i]; a.hr = S_OK; has |= (uint32_t)wasapi_takes(FORMS[k], &a) << i; }
            IAudioClient_Release(a.c);
        }
        IMMDevice_Release(d);
    }
    if (e) IMMDeviceEnumerator_Release(e);
    CoUninitialize();
    free(arg);
    PostMessageW(win, WM_APP_RATES, has, 0);
    return 0;
}
void out_rates(void)   /* an ASIO driver isn't loaded for it, the window must not hang or crash with one: what it said when it last played */
{
    if (out_is_asio(out_id)) { PostMessageW(win, WM_APP_RATES, asio_has, 0); return; }
    wchar_t *id = _wcsdup(out_id);
    HANDLE t = id ? CreateThread(NULL, 0, rate_lister, id, 0, NULL) : NULL;
    if (t) CloseHandle(t); else free(id);
}
static CRITICAL_SECTION one;
static HANDLE child, to_child, from_child, leaving;   /* leaving: it was stopped, and lets go of the device */
static char lost[600];
static DWORD lost_at;

static void drop(void)   /* locked. Its input ends, so it stops the music and ends itself */
{
    if (!child) return;
    CloseHandle(to_child); CloseHandle(from_child); CloseHandle(child);
    child = NULL;
}
static void let_go(void)   /* locked. Stopped: other programs may have the device at once, and a driver keeps nothing. launch() waits for that: the next song would find the device in use */
{
    CloseHandle(to_child); CloseHandle(from_child);
    leaving = child;
    child = NULL;
}
static void lose(const char *what)   /* locked */
{
    char n[600];
    TerminateProcess(child, 1);
    drop();
    snprintf(lost, sizeof lost, "%.300s: %s", utf8(out_name, n, sizeof n), what);
    for (char *c = lost; *c; c++) if (*c == '"' || *c == '\\') *c = '\'';
    lost_at = GetTickCount() | 1;
}
static bool launch(void)   /* locked */
{
    wchar_t exe[LONG_PATH], cmd[LONG_PATH + 300];
    SECURITY_ATTRIBUTES mine = { sizeof mine, NULL, TRUE };
    HANDLE in = NULL, out = NULL;
    PROCESS_INFORMATION p;
    lost[0] = 0;
    if (leaving) { if (WaitForSingleObject(leaving, 2500) != WAIT_OBJECT_0) TerminateProcess(leaving, 1); CloseHandle(leaving); leaving = NULL; }
    GetModuleFileNameW(NULL, exe, N(exe));
    swprintf(cmd, N(cmd), L"\"%ls\" --play-here \"%ls\"", exe, out_id);
    if (!CreatePipe(&in, &to_child, &mine, 1 << 16)) return false;
    if (!CreatePipe(&from_child, &out, &mine, 1 << 16)) { CloseHandle(in); CloseHandle(to_child); return false; }
    SetHandleInformation(to_child, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(from_child, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW s = { .cb = sizeof s, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in, .hStdOutput = out };
    bool ok = CreateProcessW(exe, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &s, &p);
    CloseHandle(in); CloseHandle(out);
    if (!ok) { CloseHandle(to_child); CloseHandle(from_child); return false; }
    CloseHandle(p.hThread);
    child = p.hProcess;
    return true;
}
/* One command and its answer. The driver isn't called on the thread that answers, so an answer that doesn't come means that the process is gone. */
static bool talk(int ms, const char *cmd, char *out, size_t cap)   /* locked */
{
    DWORD k, there;
    size_t n = 0;
    if (!WriteFile(to_child, cmd, (DWORD)strlen(cmd), &k, NULL) || !WriteFile(to_child, "\n", 1, &k, NULL)) return false;
    for (ULONGLONG end = awake_ms() + (ULONGLONG)ms; n + 1 < cap;) {
        if (!PeekNamedPipe(from_child, NULL, 0, NULL, &there, NULL)) return false;
        if (!there) { if (awake_ms() > end) return false; Sleep(2); continue; }
        if (!ReadFile(from_child, out + n, (DWORD)(there < cap - 1 - n ? there : cap - 1 - n), &k, NULL)) return false;
        n += k;
        out[n] = 0;
        if (out[n - 1] == '\n') return true;
    }
    return false;
}
int out_ask(int ms, const char *cmd, char *out, size_t cap)
{
    static char all[8192];
    EnterCriticalSection(&one);
    bool status = !strcmp(cmd, "status"), had = child != NULL;
    if (!child && !strncmp(cmd, "play files ", 11) && !launch()) {
        snprintf(out, cap, "{\"ok\":false,\"error\":\"ETA Player couldn't start playing. Quit ETA Player, then open it again.\"}");
        LeaveCriticalSection(&one);
        return 0;
    }
    char turn_to[40];
    if (!strcmp(cmd, "play volume")) { snprintf(turn_to, sizeof turn_to, "play volume %d", setting(L"volume", 100)); cmd = turn_to; }
    if (!strcmp(cmd, "play dither")) cmd = out_off() ? "play dither off" : "play dither auto";   /* each command has its own thread: the one that comes last says what is set by then */
    if (!child && (!strncmp(cmd, "play convert ", 13) || !strncmp(cmd, "play volume ", 12) || !strncmp(cmd, "play only ", 10) || !strncmp(cmd, "play dsd ", 9) || !strncmp(cmd, "play feed ", 10) || !strncmp(cmd, "play filter ", 12) || !strncmp(cmd, "play dither ", 12) || !strncmp(cmd, "play modulator ", 15) || !strncmp(cmd, "play album-queue ", 17) || !strcmp(cmd, "play stop"))) had = true;   /* it hears of it when it starts */
    if (child && !had && setting(L"volume", 100) < 100) { snprintf(turn_to, sizeof turn_to, "play volume %d", setting(L"volume", 100)); talk(10000, turn_to, all, sizeof all); }
    if (child && !had && setting(L"convert", 1)) talk(10000, "play convert on", all, sizeof all);   /* it is new. If it is gone, the next line notices */
    if (child && !had && out_rate()) { snprintf(turn_to, sizeof turn_to, "play only %d", out_rate()); talk(10000, turn_to, all, sizeof all); }
    if (child && !had && out_dop()) talk(10000, "play dsd dop", all, sizeof all);
    if (child && !had && out_feed() > 0) talk(10000, out_feed_words(), all, sizeof all);
    if (child && !had && out_off()) talk(10000, "play dither off", all, sizeof all);
    if (child && !had && out_filter() != FILTER_AUTO) { snprintf(turn_to, sizeof turn_to, "play filter %s", FILTER_WORDS[out_filter()]); talk(10000, turn_to, all, sizeof all); }
    if (child && !had && setting(L"precise", 0)) talk(10000, "play modulator 7", all, sizeof all);
    if (child && !had && !setting(L"album queue", 1)) talk(10000, "play album-queue off", all, sizeof all);
    if (child && (!had || !strncmp(cmd, "play files ", 11)) && outdated()) snprintf(all, sizeof all, "{\"ok\":true}");   /* stopped, or another song chosen, while it started or while this waited */
    else if (child && !talk(had ? ms : 10000, cmd, all, sizeof all)) lose("the device's driver stopped working. Press play to try again.");
    else if (child && status && jbool(all, "stuck")) lose("the device isn't responding. Unplug it and plug it in again. Then press play.");
    if (child && status && jnum_or(all, "rates", 0) > 0) asio_has = (uint32_t)jnum_or(all, "rates", 0);
    if (child) snprintf(out, cap, "%s", all);
    else if (status) snprintf(out, cap, "{\"ok\":true,\"trouble\":\"%s\",\"trouble_at\":%lu,\"player\":null}", lost, lost[0] ? lost_at : 0ul);
    else snprintf(out, cap, had ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"nothing is playing\"}");   /* had: status says what happened */
    if (child && !strcmp(cmd, "play stop")) { let_go(); snprintf(out, cap, "{\"ok\":true}"); }   /* also when the last song has just ended */
    LeaveCriticalSection(&one);
    return 0;
}
void out_close(void) { turn_done(turn_take()); EnterCriticalSection(&one); drop(); lost[0] = 0; LeaveCriticalSection(&one); }
void out_choose(const wchar_t *id)   /* NULL: a receiver. The music stops: the next output may be much louder */
{
    char r[1024];
    turn_done(turn_take());   /* a song on its way doesn't start on it */
    if (!out_here && id) ask_within(1000, "play stop", r, sizeof r);   /* still to eta-send */
    out_close();
    lstrcpynW(out_id, id ? id : L"", N(out_id));
    out_name[0] = 0;
    if (id) name_by_id(id, out_name, N(out_name));
    screen = id && is_screen(id);
    asio_has = 0;
    out_here = id != NULL;
    set_setting_words(L"output", out_id);
}
void out_start(void)
{
    InitializeCriticalSection(&one);
    setting_words(L"output", out_id, N(out_id));
    out_here = out_id[0];
    if (out_here) { name_by_id(out_id, out_name, N(out_name)); screen = is_screen(out_id); }
}
