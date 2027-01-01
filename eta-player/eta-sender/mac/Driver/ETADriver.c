/* ETA Core Audio plug-in (design items 34, 35). SPDX-License-Identifier: MIT
 *
 * One output device, one stereo stream, one volume control (gain is skipped
 * entirely at 100%, so full volume stays bit-exact). Audio goes into the ring
 * of the eta_shm region that etad hands over in its "attach" reply; etad reads
 * it on the plug-in's timeline (laps published as anchors) and sends it on.
 * Written from scratch against AudioServerPlugIn.h; no sample or GPL code.
 *
 * Threads: the HAL's property threads take g.mu; the IO thread (GetZeroTimeStamp,
 * DoIOOperation) only touches atomics and timeline state that nothing else
 * writes while IO runs; a background dispatch queue attaches to etad and polls
 * caps, heartbeat and liveness every 100 ms. */
#include <CoreAudio/AudioServerPlugIn.h>
#include <dispatch/dispatch.h>
#include <math.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdbool.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <xpc/xpc.h>
#include "eta_shm.h"
#include "eta_tuning.h"
#include "eta_xpc.h"

enum { kObjPlugIn = kAudioObjectPlugInObject, kObjDevice = 2, kObjStream = 3, kObjVolume = 4 };
#define VOL_MIN_DB (-96.0f)   /* gain = scalar^2, i.e. dB = 40 log10(scalar); scalar 0 mutes */
#define DEVICE_UID   "com.etaaudio.device"
#define MODEL_UID    "com.etaaudio.model"
#define ACTION_CAPS  UINT64_MAX            /* config change: apply pending caps; else (phys << 32) | rate */
#define NS_MS        1000000ull
#define LIVENESS_NS  ((uint64_t)ETA_LIVENESS_GRACE_S * 1000000000ull)
#define HEARTBEAT_NS (200 * NS_MS)

#ifdef ETA_DRIVER_TEST
uint64_t (*eta_driver_clock)(void) = mach_absolute_time;   /* tests drive time */
#define NOW_TICKS() eta_driver_clock()
#else
#define NOW_TICKS() mach_absolute_time()
#endif

typedef struct {
    uint32_t n;
    eta_shm_format f[ETA_SHM_FORMATS];
    char name[64];
    bool published, alive, active;
    uint32_t phys, rate, ring_frames;
} snap;

static struct {
    AudioServerPlugInHostRef host;
    pthread_mutex_t mu;
    eta_timebase tb;
    /* under mu */
    uint32_t n, pend_n;
    eta_shm_format f[ETA_SHM_FORMATS], pend_f[ETA_SHM_FORMATS];
    char name[64];
    bool published, active;
    uint32_t phys, rate;
    /* read by the IO thread */
    _Atomic uint32_t bpf, ring_frames;
    _Atomic uint32_t buffer_ms;        /* the receiver's buffer level: the device's latency */
    _Atomic(eta_shm *) shm;
    _Atomic bool link_down, alive, need_anchor;
    _Atomic uint32_t io_clients;
    _Atomic uint64_t io_cycles;
    _Atomic float vol;                 /* volume scalar 0..1 */
    /* background queue only */
    dispatch_queue_t q;
    dispatch_source_t timer;
    xpc_connection_t conn;
    bool attached, force_caps;
    size_t shm_size;
    eta_shm *old_shm;
    size_t old_size;
    uint64_t old_cycles, next_attach, last_hb, last_hb_ns, last_good_ns;
    uint32_t last_caps_gen;
    /* IO thread (and StartIO while IO is stopped) */
    eta_lap cur, next;
    int64_t cur_ppb;
    uint64_t stop_ns;                  /* when IO last stopped (StartIO/StopIO); 0 never */
} g = { .mu = PTHREAD_MUTEX_INITIALIZER, .active = true, .vol = 1.0f };

static float vol_db(float v) { return v <= 0 ? VOL_MIN_DB : fmaxf(VOL_MIN_DB, 40.0f * log10f(v)); }
static float vol_scalar(float db) { return db <= VOL_MIN_DB ? 0.0f : db >= 0 ? 1.0f : powf(10.0f, db / 40.0f); }

static uint64_t now_ns(void) { return NOW_TICKS() * g.tb.numer / g.tb.denom; }

static uint32_t phys_bpf(uint32_t p)
{
    switch (p) {
    case ETA_SHM_PHYS_S16:   return 4;
    case ETA_SHM_PHYS_S24_3: return 6;
    default:                 return 8;   /* S24_4, S32, F32 */
    }
}

static AudioStreamBasicDescription asbd(uint32_t phys, uint32_t rate)
{
    AudioStreamBasicDescription d = { .mSampleRate = rate, .mFormatID = kAudioFormatLinearPCM, .mFramesPerPacket = 1,
                                      .mChannelsPerFrame = 2, .mBytesPerFrame = phys_bpf(phys) };
    d.mBytesPerPacket = d.mBytesPerFrame;
    /* Mixable, as Apple's own DACs: AUHAL (most players) always writes float and the HAL converts it.
     * Non-mixable made AUHAL's floats land in the ring as integers (loud noise) and locked out
     * every other app. Float to integer is exact for 16- and 24-bit samples at 100% volume. */
    UInt32 integer = kAudioFormatFlagIsSignedInteger;
    switch (phys) {
    case ETA_SHM_PHYS_S16:   d.mBitsPerChannel = 16; d.mFormatFlags = integer | kAudioFormatFlagIsPacked; break;
    case ETA_SHM_PHYS_S24_3: d.mBitsPerChannel = 24; d.mFormatFlags = integer | kAudioFormatFlagIsPacked; break;
    case ETA_SHM_PHYS_S24_4: d.mBitsPerChannel = 24; d.mFormatFlags = integer; break;   /* low-aligned in 4 bytes */
    case ETA_SHM_PHYS_S32:   d.mBitsPerChannel = 32; d.mFormatFlags = integer | kAudioFormatFlagIsPacked; break;
    default:                 d.mBitsPerChannel = 32; d.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked; break;
    }
    return d;
}

/* Which physical format a client's description asks for, or -1. */
static int phys_of(const AudioStreamBasicDescription *d)
{
    if (d->mFormatID != kAudioFormatLinearPCM || d->mChannelsPerFrame != 2) return -1;
    if (d->mFormatFlags & kAudioFormatFlagIsBigEndian) return -1;   /* the ring is little-endian */
    if (d->mFormatFlags & kAudioFormatFlagIsFloat) return d->mBitsPerChannel == 32 ? ETA_SHM_PHYS_F32 : -1;
    if (!(d->mFormatFlags & kAudioFormatFlagIsSignedInteger)) return -1;
    if (d->mBitsPerChannel == 24 && d->mBytesPerFrame == 8 && (d->mFormatFlags & kAudioFormatFlagIsAlignedHigh))
        return -1;   /* S24_4 is low-aligned: high-aligned samples would lose their top byte */
    if (d->mBitsPerChannel == 16) return ETA_SHM_PHYS_S16;
    if (d->mBitsPerChannel == 32) return ETA_SHM_PHYS_S32;
    if (d->mBitsPerChannel == 24) return d->mBytesPerFrame == 6 ? ETA_SHM_PHYS_S24_3 : d->mBytesPerFrame == 8 ? ETA_SHM_PHYS_S24_4 : -1;
    return -1;
}

static bool listed(const eta_shm_format *f, uint32_t n, uint32_t phys, uint32_t rate)
{
    for (uint32_t i = 0; i < n; i++) if (f[i].phys == phys && f[i].rate == rate) return true;
    return false;
}

/* Best entry for a wanted rate and format: exact, else float at that rate,
 * else anything at that rate, else float 44.1 kHz, else the first entry. */
static bool choose(const eta_shm_format *f, uint32_t n, uint32_t rate, uint32_t phys, uint32_t *op, uint32_t *orate)
{
    if (!n) return false;
    uint32_t want[][2] = { { phys, rate }, { ETA_SHM_PHYS_F32, rate }, { UINT32_MAX, rate }, { ETA_SHM_PHYS_F32, 44100 } };
    for (size_t k = 0; k < 4; k++)
        for (uint32_t i = 0; i < n; i++)
            if ((want[k][0] == UINT32_MAX || f[i].phys == want[k][0]) && f[i].rate == want[k][1]) {
                *op = f[i].phys;
                *orate = f[i].rate;
                return true;
            }
    *op = f[0].phys;
    *orate = f[0].rate;
    return true;
}

/* ---- shared memory ---- */

/* While eta play owns the ring (source_override), etad writes the format
 * fields and the anchor; the plug-in stays out and catches up afterwards. */
static void shm_write_format(eta_shm *s)
{
    if (!s || !g.rate || atomic_load(&s->source_override)) return;
    s->phys = g.phys;
    s->rate = g.rate;
    s->bytes_per_frame = atomic_load(&g.bpf);
    s->ring_frames = atomic_load(&g.ring_frames);
    atomic_store(&s->bit_perfect, g.phys != ETA_SHM_PHYS_F32);
    atomic_fetch_add_explicit(&s->format_epoch, 1, memory_order_release);
}

/* Under mu, IO stopped (HAL config change or first caps). */
static void set_format(uint32_t phys, uint32_t rate)
{
    g.phys = phys;
    g.rate = rate;
    uint32_t bpf = phys_bpf(phys), rf = (uint32_t)((uint64_t)rate * ETA_MAC_RING_MS / 1000);
    if (rf > ETA_SHM_RING_BYTES / bpf) rf = ETA_SHM_RING_BYTES / bpf;
    atomic_store(&g.bpf, bpf);
    atomic_store(&g.ring_frames, rf);
    shm_write_format(atomic_load(&g.shm));
}

static bool read_caps(eta_shm *s, uint32_t *n, eta_shm_format *f, char *name)
{
    for (int tries = 0; tries < 1000; tries++) {
        uint32_t a = atomic_load_explicit(&s->caps_seq, memory_order_acquire);
        if (a & 1) continue;
        uint32_t k = s->n_formats < ETA_SHM_FORMATS ? s->n_formats : ETA_SHM_FORMATS;
        memcpy(f, s->formats, sizeof s->formats);
        memcpy(name, s->device_name, 64);
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&s->caps_seq, memory_order_relaxed) == a) {
            *n = k;
            name[63] = 0;
            return true;
        }
    }
    return false;
}

static void notify(AudioObjectID obj, AudioObjectPropertySelector a, AudioObjectPropertySelector b)
{
    AudioObjectPropertyAddress addr[2] = { { a, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain },
                                           { b, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain } };
    if (g.host) g.host->PropertiesChanged(g.host, obj, b ? 2 : 1, addr);
}

/* New caps from etad: name changes are announced; format changes go through
 * the HAL's configuration-change path, except for the first publication. */
static void apply_caps(uint32_t n, const eta_shm_format *f, const char *name)
{
    bool first = false, renamed = false, request = false;
    pthread_mutex_lock(&g.mu);
    if (name[0] && strcmp(name, g.name)) { memcpy(g.name, name, 64); renamed = g.published; }
    if (n && (n != g.n || memcmp(f, g.f, n * sizeof *f))) {
        if (!g.published) {
            uint32_t p, r;
            memcpy(g.f, f, sizeof g.f);
            g.n = n;
            choose(g.f, g.n, 44100, ETA_SHM_PHYS_F32, &p, &r);
            set_format(p, r);
            g.published = first = true;
        } else {
            memcpy(g.pend_f, f, sizeof g.pend_f);
            g.pend_n = n;
            request = true;
        }
    }
    pthread_mutex_unlock(&g.mu);
    if (first) notify(kObjPlugIn, kAudioPlugInPropertyDeviceList, kAudioObjectPropertyOwnedObjects);
    if (renamed) notify(kObjDevice, kAudioObjectPropertyName, 0);
    if (request && g.host) g.host->RequestDeviceConfigurationChange(g.host, kObjDevice, ACTION_CAPS, NULL);
}

static void finish_attach(eta_shm *s, size_t size)
{
    s->timebase = g.tb;
    pthread_mutex_lock(&g.mu);   /* an app that starts or stops, or a new format, comes before the exchange or finds the new region */
    shm_write_format(s);
    atomic_store(&s->io_running, atomic_load(&g.io_clients) > 0);
    eta_shm *old = atomic_exchange(&g.shm, s);
    pthread_mutex_unlock(&g.mu);
    if (old && old != s) {
        if (g.old_shm && g.old_size) munmap(g.old_shm, g.old_size);
        g.old_shm = old;
        g.old_size = g.shm_size;
        g.old_cycles = atomic_load(&g.io_cycles);
    }
    g.shm_size = size;
    g.attached = true;
    g.force_caps = true;
    g.last_hb = atomic_load(&s->daemon_heartbeat);
    g.last_hb_ns = now_ns();
    atomic_store(&g.need_anchor, true);
    atomic_store(&g.link_down, false);
}

#ifndef ETA_DRIVER_TEST
static void attach_failed(void)
{
    g.attached = false;
    atomic_store(&g.link_down, true);
    g.next_attach = now_ns() + 1000 * NS_MS;
}

static void on_reply(xpc_object_t r)
{
    xpc_object_t m = xpc_dictionary_get_value(r, ETA_XPC_SHMEM);
    void *addr = NULL;
    size_t size = m && xpc_get_type(m) == XPC_TYPE_SHMEM ? xpc_shmem_map(m, &addr) : 0;
    eta_shm *s = addr;
    if (!size || size < sizeof(eta_shm) || s->magic != ETA_SHM_MAGIC || s->layout_version != ETA_SHM_LAYOUT_VERSION ||
        s->ring_bytes != ETA_SHM_RING_BYTES) {
        if (size) munmap(addr, size);
        attach_failed();   /* version skew after an upgrade: refuse, retry later */
        return;
    }
    long page = sysconf(_SC_PAGESIZE);
    for (size_t o = 0; o < size; o += (size_t)page) (void)((volatile uint8_t *)addr)[o];   /* no page faults on the IO thread */
    finish_attach(s, size);
}

/* etad lets only root and _coreaudiod attach (on_plugin in etad_main.c).
 * ponytail: it goes by user, not by code signature; add that check if the user isn't enough. */
static void try_attach(void)
{
    if (g.conn) {
        xpc_connection_cancel(g.conn);
        xpc_release(g.conn);
    }
    xpc_connection_t c = xpc_connection_create_mach_service(ETA_XPC_SERVICE, g.q, 0);
    g.conn = c;
    xpc_connection_set_event_handler(c, ^(xpc_object_t e) {
        if (xpc_get_type(e) == XPC_TYPE_ERROR && c == g.conn) attach_failed();   /* etad gone: link down, retry */
    });
    xpc_connection_resume(c);
    xpc_object_t msg = xpc_dictionary_create(NULL, NULL, 0);
    xpc_dictionary_set_string(msg, ETA_XPC_TYPE, ETA_XPC_ATTACH);
    g.next_attach = now_ns() + 1000 * NS_MS;   /* if no reply comes, try again */
    xpc_connection_send_message_with_reply(c, msg, g.q, ^(xpc_object_t r) {
        if (c != g.conn) return;
        if (xpc_get_type(r) == XPC_TYPE_DICTIONARY) on_reply(r);
        else attach_failed();
    });
    xpc_release(msg);
}
#endif

/* Background queue, every 100 ms. */
static void tick(void)
{
    uint64_t now = now_ns();
#ifndef ETA_DRIVER_TEST
    if (!g.attached && now >= g.next_attach) try_attach();
#endif
    if (g.old_shm && (!atomic_load(&g.io_clients) || atomic_load(&g.io_cycles) - g.old_cycles >= 2)) {
        if (g.old_size) munmap(g.old_shm, g.old_size);   /* the IO thread has moved to the new region */
        g.old_shm = NULL;
    }
    eta_shm *s = atomic_load(&g.shm);
    bool fresh = false;
    static bool was_override;
    if (s) {   /* eta play just ended: put our format back (the anchor follows at the next lap) */
        bool ov = atomic_load(&s->source_override);
        if (was_override && !ov) shm_write_format(s);
        was_override = ov;
    }
    if (s && g.attached) {
        uint64_t hb = atomic_load(&s->daemon_heartbeat);
        if (hb != g.last_hb) { g.last_hb = hb; g.last_hb_ns = now; }
        fresh = now - g.last_hb_ns <= HEARTBEAT_NS;
        uint32_t gen = atomic_load_explicit(&s->caps_generation, memory_order_acquire);
        if (gen != g.last_caps_gen || g.force_caps) {
            uint32_t n;
            eta_shm_format f[ETA_SHM_FORMATS];
            char name[64];
            if (read_caps(s, &n, f, name)) {
                g.last_caps_gen = gen;
                g.force_caps = false;
                apply_caps(n, f, name);
            }
        }
        uint32_t ls = atomic_load(&s->link_state);
        if (fresh && (ls == ETA_LINK_READY || ls == ETA_LINK_STREAMING)) g.last_good_ns = now;
        uint32_t bm = atomic_load_explicit(&s->buffer_ms, memory_order_acquire);   /* SPEC 1.4: the receiver's level */
        if (!bm) bm = ETA_TARGET_MS;
        if (bm != atomic_exchange(&g.buffer_ms, bm) && g.published) notify(kObjDevice, kAudioDevicePropertyLatency, 0);
    }
    atomic_store(&g.link_down, !fresh);
    bool alive = g.published && now - g.last_good_ns < LIVENESS_NS;
    if (alive != atomic_exchange(&g.alive, alive)) notify(kObjDevice, kAudioDevicePropertyDeviceIsAlive, 0);
}

/* ---- timeline ---- */

static void publish_anchor(void)
{
    eta_shm *s = atomic_load(&g.shm);
    if (s && !atomic_load_explicit(&s->source_override, memory_order_relaxed))
        eta_anchor_publish(&s->anchor, &g.cur, g.cur_ppb);   /* after an override, the next lap republishes it */
}

static void timeline_reset(void)
{
    if (!g.rate) return;
    eta_lap_init(&g.cur, NOW_TICKS(), atomic_load(&g.ring_frames), g.rate, g.tb);
    g.next = g.cur;
    eta_lap_next(&g.next, g.cur_ppb);
    publish_anchor();
}

/* Each lap takes the shm offset, moved at most 20 ppm/s from the previous lap's. */
static void timeline_advance(uint64_t now)
{
    if (!g.cur.ring_frames || !g.cur.frame_rate) return;   /* no format yet: laps would have zero length */
    while (now >= g.next.host) {
        eta_shm *s = atomic_load(&g.shm);
        int64_t target = s ? atomic_load(&s->rate_offset_ppb) : g.cur_ppb;
        if (target > ETA_PPB_CAP) target = ETA_PPB_CAP;
        if (target < -ETA_PPB_CAP) target = -ETA_PPB_CAP;
        double lap_s = (double)(g.next.host - g.cur.host) * g.tb.numer / g.tb.denom * 1e-9;
        int64_t step = (int64_t)(ETA_SLEW_PPB_PER_S * lap_s), d = target - g.cur_ppb;
        if (d > step) d = step;
        if (d < -step) d = -step;
        g.cur = g.next;
        g.cur_ppb += d;
        g.next = g.cur;
        eta_lap_next(&g.next, g.cur_ppb);
        publish_anchor();
    }
    if (atomic_exchange(&g.need_anchor, false)) publish_anchor();   /* a new region from a re-attach */
}

/* ---- properties ---- */

#define SCALAR(T, expr) do { *size = sizeof(T); if (out) { if (cap < sizeof(T)) return kAudioHardwareBadPropertySizeError; *(T *)out = (expr); } return 0; } while (0)
#define ARRAY(T, arr, cnt) do { UInt32 need_ = (UInt32)((cnt) * sizeof(T)); if (!out) { *size = need_; return 0; } \
    UInt32 k_ = cap < need_ ? cap / (UInt32)sizeof(T) * (UInt32)sizeof(T) : need_; if (k_) memcpy(out, (arr), k_); *size = k_; return 0; } while (0)
#define CFSTR_OUT(s) SCALAR(CFStringRef, (s))

static snap take_snap(void)
{
    snap s;
    pthread_mutex_lock(&g.mu);
    s.n = g.n;
    memcpy(s.f, g.f, sizeof s.f);
    memcpy(s.name, g.name, sizeof s.name);
    s.published = g.published;
    s.active = g.active;
    s.phys = g.phys;
    s.rate = g.rate;
    pthread_mutex_unlock(&g.mu);
    s.alive = atomic_load(&g.alive);
    s.ring_frames = atomic_load(&g.ring_frames);
    return s;
}

/* Size (out == NULL) or data of one property. */
static OSStatus prop(AudioObjectID obj, const AudioObjectPropertyAddress *a, UInt32 qs, const void *q, UInt32 cap, UInt32 *size, void *out)
{
    snap st = take_snap();
    AudioObjectID none[1] = { 0 }, dev[1] = { kObjDevice }, str[1] = { kObjStream }, vol[1] = { kObjVolume }, owned[2] = { kObjStream, kObjVolume };
    bool output = a->mScope != kAudioObjectPropertyScopeInput;
    switch (obj) {
    case kObjPlugIn:
        switch (a->mSelector) {
        case kAudioObjectPropertyBaseClass:    SCALAR(AudioClassID, kAudioObjectClassID);
        case kAudioObjectPropertyClass:        SCALAR(AudioClassID, kAudioPlugInClassID);
        case kAudioObjectPropertyOwner:        SCALAR(AudioObjectID, kAudioObjectUnknown);
        case kAudioObjectPropertyManufacturer: CFSTR_OUT(CFSTR("ETA"));
        case kAudioObjectPropertyOwnedObjects:
        case kAudioPlugInPropertyDeviceList:   ARRAY(AudioObjectID, dev, st.published ? 1 : 0);
        case kAudioPlugInPropertyTranslateUIDToDevice: {
            if (qs < sizeof(CFStringRef) || !q) return kAudioHardwareBadPropertySizeError;
            CFStringRef uid = *(const CFStringRef *)q;
            SCALAR(AudioObjectID, st.published && uid && CFStringCompare(uid, CFSTR(DEVICE_UID), 0) == kCFCompareEqualTo ? kObjDevice : kAudioObjectUnknown);
        }
        case kAudioPlugInPropertyResourceBundle: CFSTR_OUT(CFSTR(""));
        default: return kAudioHardwareUnknownPropertyError;
        }
    case kObjDevice: {
        if (!st.published) return kAudioHardwareBadObjectError;
        AudioValueRange rates[ETA_SHM_FORMATS];
        UInt32 nr = 0;
        for (uint32_t i = 0; i < st.n; i++) {
            bool seen = false;
            for (UInt32 k = 0; k < nr; k++) seen |= rates[k].mMinimum == st.f[i].rate;
            if (!seen) rates[nr++] = (AudioValueRange){ st.f[i].rate, st.f[i].rate };
        }
        UInt32 stereo[2] = { 1, 2 };
        switch (a->mSelector) {
        case kAudioObjectPropertyBaseClass:            SCALAR(AudioClassID, kAudioObjectClassID);
        case kAudioObjectPropertyClass:                SCALAR(AudioClassID, kAudioDeviceClassID);
        case kAudioObjectPropertyOwner:                SCALAR(AudioObjectID, kObjPlugIn);
        case kAudioObjectPropertyName:                 CFSTR_OUT(CFStringCreateWithCString(NULL, st.name[0] ? st.name : "ETA", kCFStringEncodingUTF8));
        case kAudioObjectPropertyManufacturer:         CFSTR_OUT(CFSTR("ETA"));
        case kAudioObjectPropertyOwnedObjects:         ARRAY(AudioObjectID, owned, output ? 2 : 0);
        case kAudioObjectPropertyControlList:          ARRAY(AudioObjectID, vol, output ? 1 : 0);
        case kAudioDevicePropertyDeviceUID:            CFSTR_OUT(CFSTR(DEVICE_UID));
        case kAudioDevicePropertyModelUID:             CFSTR_OUT(CFSTR(MODEL_UID));
        case kAudioDevicePropertyTransportType:        SCALAR(UInt32, kAudioDeviceTransportTypeVirtual);
        case kAudioDevicePropertyRelatedDevices:       ARRAY(AudioObjectID, dev, 1);
        case kAudioDevicePropertyClockDomain:          SCALAR(UInt32, 0);
        case kAudioDevicePropertyDeviceIsAlive:        SCALAR(UInt32, st.alive);
        case kAudioDevicePropertyDeviceIsRunning:      SCALAR(UInt32, atomic_load(&g.io_clients) > 0);
        case kAudioDevicePropertyDeviceCanBeDefaultDevice:
        case kAudioDevicePropertyDeviceCanBeDefaultSystemDevice: SCALAR(UInt32, output);
        case kAudioDevicePropertyLatency:              SCALAR(UInt32, output ? st.rate * (atomic_load(&g.buffer_ms) ? atomic_load(&g.buffer_ms) : ETA_TARGET_MS) / 1000 : 0);
        case kAudioDevicePropertyStreams:              ARRAY(AudioObjectID, str, output ? 1 : 0);
        case kAudioDevicePropertySafetyOffset:         SCALAR(UInt32, output ? (UInt32)((uint64_t)st.rate * ETA_CYCLE_NS / 1000000000ull) : 0);
        case kAudioDevicePropertyNominalSampleRate:    SCALAR(Float64, st.rate);
        case kAudioDevicePropertyAvailableNominalSampleRates: ARRAY(AudioValueRange, rates, nr);
        case kAudioDevicePropertyIsHidden:             SCALAR(UInt32, 0);
        case kAudioDevicePropertyPreferredChannelsForStereo: ARRAY(UInt32, stereo, 2);
        case kAudioDevicePropertyZeroTimeStampPeriod:  SCALAR(UInt32, st.ring_frames);
        case kAudioDevicePropertyClockIsStable:        SCALAR(UInt32, 0);   /* follows the DAC's clock. M0(b) may change this */
        case kAudioDevicePropertyClockAlgorithm:       SCALAR(UInt32, kAudioDeviceClockAlgorithmSimpleIIR);   /* M0(b) chooses */
        default: return kAudioHardwareUnknownPropertyError;
        }
    }
    case kObjStream: {
        if (!st.published) return kAudioHardwareBadObjectError;
        AudioStreamRangedDescription fm[ETA_SHM_FORMATS];
        for (uint32_t i = 0; i < st.n; i++) fm[i] = (AudioStreamRangedDescription){ asbd(st.f[i].phys, st.f[i].rate), { st.f[i].rate, st.f[i].rate } };
        switch (a->mSelector) {
        case kAudioObjectPropertyBaseClass:            SCALAR(AudioClassID, kAudioObjectClassID);
        case kAudioObjectPropertyClass:                SCALAR(AudioClassID, kAudioStreamClassID);
        case kAudioObjectPropertyOwner:                SCALAR(AudioObjectID, kObjDevice);
        case kAudioObjectPropertyOwnedObjects:         ARRAY(AudioObjectID, none, 0);
        case kAudioObjectPropertyName:                 CFSTR_OUT(CFSTR("ETA output"));
        case kAudioStreamPropertyIsActive:             SCALAR(UInt32, st.active);
        case kAudioStreamPropertyDirection:            SCALAR(UInt32, 0);   /* output */
        case kAudioStreamPropertyTerminalType:         SCALAR(UInt32, kAudioStreamTerminalTypeLine);
        case kAudioStreamPropertyStartingChannel:      SCALAR(UInt32, 1);
        case kAudioStreamPropertyLatency:              SCALAR(UInt32, 0);
        case kAudioStreamPropertyVirtualFormat:
        case kAudioStreamPropertyPhysicalFormat:       SCALAR(AudioStreamBasicDescription, asbd(st.phys, st.rate));
        case kAudioStreamPropertyAvailableVirtualFormats:
        case kAudioStreamPropertyAvailablePhysicalFormats: ARRAY(AudioStreamRangedDescription, fm, st.n);
        default: return kAudioHardwareUnknownPropertyError;
        }
    }
    case kObjVolume: {
        if (!st.published) return kAudioHardwareBadObjectError;
        float v = atomic_load(&g.vol), x = out && cap >= sizeof(Float32) ? *(Float32 *)out : 0;   /* Convert* pass the value in */
        switch (a->mSelector) {
        case kAudioObjectPropertyBaseClass:            SCALAR(AudioClassID, kAudioLevelControlClassID);
        case kAudioObjectPropertyClass:                SCALAR(AudioClassID, kAudioVolumeControlClassID);
        case kAudioObjectPropertyOwner:                SCALAR(AudioObjectID, kObjDevice);
        case kAudioObjectPropertyOwnedObjects:         ARRAY(AudioObjectID, none, 0);
        case kAudioControlPropertyScope:               SCALAR(AudioObjectPropertyScope, kAudioObjectPropertyScopeOutput);
        case kAudioControlPropertyElement:             SCALAR(AudioObjectPropertyElement, kAudioObjectPropertyElementMain);
        case kAudioLevelControlPropertyScalarValue:    SCALAR(Float32, v);
        case kAudioLevelControlPropertyDecibelValue:   SCALAR(Float32, vol_db(v));
        case kAudioLevelControlPropertyDecibelRange:   SCALAR(AudioValueRange, ((AudioValueRange){ VOL_MIN_DB, 0 }));
        case kAudioLevelControlPropertyConvertScalarToDecibels: SCALAR(Float32, vol_db(x));
        case kAudioLevelControlPropertyConvertDecibelsToScalar: SCALAR(Float32, vol_scalar(x));
        default: return kAudioHardwareUnknownPropertyError;
        }
    }
    default:
        return kAudioHardwareBadObjectError;
    }
}

static Boolean HasProperty(AudioServerPlugInDriverRef d, AudioObjectID obj, pid_t pid, const AudioObjectPropertyAddress *a)
{
    (void)d; (void)pid;
    UInt32 size;
    CFStringRef probe = CFSTR(DEVICE_UID);
    return prop(obj, a, sizeof probe, &probe, 0, &size, NULL) == 0;
}

static OSStatus IsPropertySettable(AudioServerPlugInDriverRef d, AudioObjectID obj, pid_t pid, const AudioObjectPropertyAddress *a, Boolean *out)
{
    if (!HasProperty(d, obj, pid, a)) return kAudioHardwareUnknownPropertyError;
    *out = (obj == kObjDevice && a->mSelector == kAudioDevicePropertyNominalSampleRate) ||
           (obj == kObjStream && (a->mSelector == kAudioStreamPropertyIsActive || a->mSelector == kAudioStreamPropertyVirtualFormat ||
                                  a->mSelector == kAudioStreamPropertyPhysicalFormat)) ||
           (obj == kObjVolume && (a->mSelector == kAudioLevelControlPropertyScalarValue || a->mSelector == kAudioLevelControlPropertyDecibelValue));
    return 0;
}

static OSStatus GetPropertyDataSize(AudioServerPlugInDriverRef d, AudioObjectID obj, pid_t pid, const AudioObjectPropertyAddress *a,
                                    UInt32 qs, const void *q, UInt32 *out)
{
    (void)d; (void)pid;
    CFStringRef probe = CFSTR(DEVICE_UID);   /* TranslateUIDToDevice sizes without a real qualifier */
    return prop(obj, a, q ? qs : sizeof probe, q ? q : &probe, 0, out, NULL);
}

static OSStatus GetPropertyData(AudioServerPlugInDriverRef d, AudioObjectID obj, pid_t pid, const AudioObjectPropertyAddress *a,
                                UInt32 qs, const void *q, UInt32 cap, UInt32 *size, void *out)
{
    (void)d; (void)pid;
    return prop(obj, a, qs, q, cap, size, out);
}

/* Format and rate changes go through the HAL, which stops IO and calls PerformDeviceConfigurationChange. */
static OSStatus request_format(uint32_t phys, uint32_t rate)
{
    pthread_mutex_lock(&g.mu);
    bool ok = listed(g.f, g.n, phys, rate), same = phys == g.phys && rate == g.rate;
    pthread_mutex_unlock(&g.mu);
    if (!ok) return kAudioDeviceUnsupportedFormatError;
    if (same || !g.host) return 0;
    return g.host->RequestDeviceConfigurationChange(g.host, kObjDevice, ((uint64_t)phys << 32) | rate, NULL);
}

static OSStatus SetPropertyData(AudioServerPlugInDriverRef d, AudioObjectID obj, pid_t pid, const AudioObjectPropertyAddress *a,
                                UInt32 qs, const void *q, UInt32 size, const void *data)
{
    (void)d; (void)pid; (void)qs; (void)q;
    if (obj == kObjDevice && a->mSelector == kAudioDevicePropertyNominalSampleRate) {
        if (size < sizeof(Float64)) return kAudioHardwareBadPropertySizeError;
        uint32_t rate = (uint32_t)*(const Float64 *)data, p, r;
        pthread_mutex_lock(&g.mu);
        bool ok = choose(g.f, g.n, rate, g.phys, &p, &r) && r == rate;
        pthread_mutex_unlock(&g.mu);
        return ok ? request_format(p, r) : kAudioHardwareIllegalOperationError;
    }
    if (obj == kObjStream && (a->mSelector == kAudioStreamPropertyVirtualFormat || a->mSelector == kAudioStreamPropertyPhysicalFormat)) {
        if (size < sizeof(AudioStreamBasicDescription)) return kAudioHardwareBadPropertySizeError;
        const AudioStreamBasicDescription *f = data;
        int p = phys_of(f);
        return p < 0 ? kAudioDeviceUnsupportedFormatError : request_format((uint32_t)p, (uint32_t)f->mSampleRate);
    }
    if (obj == kObjStream && a->mSelector == kAudioStreamPropertyIsActive) {
        if (size < sizeof(UInt32)) return kAudioHardwareBadPropertySizeError;
        pthread_mutex_lock(&g.mu);
        g.active = *(const UInt32 *)data != 0;
        pthread_mutex_unlock(&g.mu);
        return 0;
    }
    if (obj == kObjVolume && (a->mSelector == kAudioLevelControlPropertyScalarValue || a->mSelector == kAudioLevelControlPropertyDecibelValue)) {
        if (size < sizeof(Float32)) return kAudioHardwareBadPropertySizeError;
        float x = *(const Float32 *)data;
        float v = a->mSelector == kAudioLevelControlPropertyDecibelValue ? vol_scalar(x) : fminf(1.0f, fmaxf(0.0f, x));
        if (atomic_exchange(&g.vol, v) != v) notify(kObjVolume, kAudioLevelControlPropertyScalarValue, kAudioLevelControlPropertyDecibelValue);
        return 0;
    }
    return kAudioHardwareUnsupportedOperationError;
}

static OSStatus PerformDeviceConfigurationChange(AudioServerPlugInDriverRef d, AudioObjectID dev, UInt64 action, void *info)
{
    (void)d; (void)dev; (void)info;
    pthread_mutex_lock(&g.mu);
    if (action == ACTION_CAPS) {
        memcpy(g.f, g.pend_f, sizeof g.f);
        g.n = g.pend_n;
        uint32_t p, r;
        if (!listed(g.f, g.n, g.phys, g.rate) && choose(g.f, g.n, g.rate, g.phys, &p, &r)) set_format(p, r);
    } else if (listed(g.f, g.n, (uint32_t)(action >> 32), (uint32_t)action)) {
        set_format((uint32_t)(action >> 32), (uint32_t)action);
    }
    pthread_mutex_unlock(&g.mu);
    return 0;
}

static OSStatus AbortDeviceConfigurationChange(AudioServerPlugInDriverRef d, AudioObjectID dev, UInt64 action, void *info)
{
    (void)d; (void)dev; (void)action; (void)info;
    return 0;
}

/* ---- IO ---- */

static OSStatus StartIO(AudioServerPlugInDriverRef d, AudioObjectID dev, UInt32 client)
{
    (void)d; (void)dev; (void)client;
    if (atomic_fetch_add(&g.io_clients, 1) == 0) {
        pthread_mutex_lock(&g.mu);
        eta_shm *s = atomic_load(&g.shm);
        uint32_t rf = atomic_load(&g.ring_frames);
        /* A short stop (Chrome between videos): the timeline runs on, so the stream etad held
         * through the stop carries on at the same positions. Otherwise sample 0 now; both keep
         * the current offset, so no rate jump. */
        if (g.stop_ns && now_ns() - g.stop_ns < ETA_IO_KEEP_NS && g.cur.frame_rate == g.rate && g.cur.ring_frames == rf)
            timeline_advance(NOW_TICKS());
        else
            timeline_reset();
        /* what was written before the stop must not play again where the new audio hasn't landed yet */
        if (s && !atomic_load(&s->source_override)) memset(s->ring, 0, (size_t)rf * atomic_load(&g.bpf));
        if (s) atomic_store(&s->io_running, 1);
        pthread_mutex_unlock(&g.mu);
    }
    return 0;
}

static OSStatus StopIO(AudioServerPlugInDriverRef d, AudioObjectID dev, UInt32 client)
{
    (void)d; (void)dev; (void)client;
    if (atomic_load(&g.io_clients) && atomic_fetch_sub(&g.io_clients, 1) == 1) {
        pthread_mutex_lock(&g.mu);
        g.stop_ns = now_ns();
        eta_shm *s = atomic_load(&g.shm);
        if (s) atomic_store(&s->io_running, 0);
        pthread_mutex_unlock(&g.mu);
    }
    return 0;
}

static OSStatus GetZeroTimeStamp(AudioServerPlugInDriverRef d, AudioObjectID dev, UInt32 client, Float64 *sample, UInt64 *host, UInt64 *seed)
{
    (void)d; (void)dev; (void)client;
    timeline_advance(NOW_TICKS());
    *sample = (Float64)g.cur.sample;
    *host = g.cur.host;
    *seed = 1;
    return 0;
}

static OSStatus WillDoIOOperation(AudioServerPlugInDriverRef d, AudioObjectID dev, UInt32 client, UInt32 op, Boolean *will, Boolean *inplace)
{
    (void)d; (void)dev; (void)client;
    *will = op == kAudioServerPlugInIOOperationWriteMix || op == kAudioServerPlugInIOOperationProcessMix;
    *inplace = true;
    return 0;
}

static OSStatus BeginEndIO(AudioServerPlugInDriverRef d, AudioObjectID dev, UInt32 client, UInt32 op, UInt32 frames, const AudioServerPlugInIOCycleInfo *c)
{
    (void)d; (void)dev; (void)client; (void)op; (void)frames; (void)c;
    return 0;
}

/* WriteMix: the HAL hands over frames in the physical format, timed by
 * mOutputTime. Copy them into the ring at their sample time; never block. */
static OSStatus DoIOOperation(AudioServerPlugInDriverRef d, AudioObjectID dev, AudioObjectID stream, UInt32 client, UInt32 op,
                              UInt32 frames, const AudioServerPlugInIOCycleInfo *c, void *buf, void *buf2)
{
    (void)d; (void)dev; (void)stream; (void)client; (void)buf2;
    if (op == kAudioServerPlugInIOOperationProcessMix) {   /* canonical float mix, before conversion */
        float v = atomic_load_explicit(&g.vol, memory_order_relaxed);
        if (v < 1.0f && buf) {   /* 100%: untouched */
            float gain = v * v, *f = buf;
            for (UInt32 i = 0; i < frames * 2; i++) f[i] *= gain;
        }
        return 0;
    }
    if (op != kAudioServerPlugInIOOperationWriteMix) return 0;
    atomic_fetch_add_explicit(&g.io_cycles, 1, memory_order_relaxed);
    eta_shm *s = atomic_load_explicit(&g.shm, memory_order_acquire);
    if (!s) return 0;
    atomic_fetch_add_explicit(&s->plugin_heartbeat, 1, memory_order_relaxed);
    if (c->mCurrentTime.mSampleTime > c->mOutputTime.mSampleTime + frames)   /* the HAL missed its deadline: still copy */
        atomic_fetch_add_explicit(&s->late_io, 1, memory_order_relaxed);
    if (atomic_load_explicit(&g.link_down, memory_order_relaxed) || atomic_load_explicit(&s->source_override, memory_order_relaxed) ||
        !buf || c->mOutputTime.mSampleTime < 0)
        return 0;   /* link down or `eta play` owns the ring: discard */
    uint32_t bpf = atomic_load_explicit(&g.bpf, memory_order_relaxed), rf = atomic_load_explicit(&g.ring_frames, memory_order_relaxed);
    if (!rf || frames > rf) return 0;
    uint64_t pos = (uint64_t)c->mOutputTime.mSampleTime, end = pos + frames;
    uint32_t i = (uint32_t)(pos % rf), first = rf - i < frames ? rf - i : frames;
    memcpy(s->ring + (size_t)i * bpf, buf, (size_t)first * bpf);
    if (first < frames) memcpy(s->ring, (const uint8_t *)buf + (size_t)first * bpf, (size_t)(frames - first) * bpf);
    uint64_t rd = atomic_load_explicit(&s->read_pos, memory_order_relaxed);
    if (end > rd + rf) atomic_fetch_add_explicit(&s->overwrites, end - rd - rf < frames ? end - rd - rf : frames, memory_order_relaxed);
    atomic_store_explicit(&s->write_pos, end, memory_order_release);
    return 0;
}

/* ---- plug-in object ---- */

static OSStatus Initialize(AudioServerPlugInDriverRef d, AudioServerPlugInHostRef host)
{
    (void)d;
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    g.tb = (eta_timebase){ tb.numer, tb.denom };
    g.host = host;
    g.last_good_ns = now_ns();   /* the 60 s grace starts now */
    atomic_store(&g.link_down, true);
#ifndef ETA_DRIVER_TEST
    g.q = dispatch_queue_create("com.etaaudio.driver", DISPATCH_QUEUE_SERIAL);
    g.timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, g.q);
    dispatch_source_set_timer(g.timer, dispatch_time(DISPATCH_TIME_NOW, 0), 100 * NS_MS, 10 * NS_MS);
    dispatch_source_set_event_handler(g.timer, ^{ tick(); });
    dispatch_resume(g.timer);
#endif
    return 0;
}

static OSStatus CreateDevice(AudioServerPlugInDriverRef d, CFDictionaryRef desc, const AudioServerPlugInClientInfo *ci, AudioObjectID *out)
{
    (void)d; (void)desc; (void)ci; (void)out;
    return kAudioHardwareUnsupportedOperationError;
}

static OSStatus DestroyDevice(AudioServerPlugInDriverRef d, AudioObjectID dev)
{
    (void)d; (void)dev;
    return kAudioHardwareUnsupportedOperationError;
}

static OSStatus Client(AudioServerPlugInDriverRef d, AudioObjectID dev, const AudioServerPlugInClientInfo *ci)
{
    (void)d; (void)dev; (void)ci;
    return 0;
}

static AudioServerPlugInDriverInterface iface;
static AudioServerPlugInDriverInterface *iface_ptr = &iface;
static AudioServerPlugInDriverRef driver_ref = &iface_ptr;

static HRESULT QueryInterface(void *d, REFIID uuid, LPVOID *out)
{
    (void)d;
    CFUUIDRef req = CFUUIDCreateFromUUIDBytes(NULL, uuid);
    bool ok = CFEqual(req, IUnknownUUID) || CFEqual(req, kAudioServerPlugInDriverInterfaceUUID);
    CFRelease(req);
    *out = ok ? driver_ref : NULL;
    return ok ? S_OK : E_NOINTERFACE;
}

static ULONG AddRef(void *d) { (void)d; return 1; }    /* a single static object */
static ULONG Release(void *d) { (void)d; return 1; }

static AudioServerPlugInDriverInterface iface = {
    NULL, QueryInterface, AddRef, Release, Initialize, CreateDevice, DestroyDevice, Client, Client,
    PerformDeviceConfigurationChange, AbortDeviceConfigurationChange, HasProperty, IsPropertySettable,
    GetPropertyDataSize, GetPropertyData, SetPropertyData, StartIO, StopIO, GetZeroTimeStamp,
    WillDoIOOperation, BeginEndIO, DoIOOperation, BeginEndIO,
};

/* Named in Info.plist CFPlugInFactories. */
__attribute__((visibility("default"))) void *ETA_Create(CFAllocatorRef alloc, CFUUIDRef type)
{
    (void)alloc;
    return CFEqual(type, kAudioServerPlugInTypeUUID) ? driver_ref : NULL;
}

#ifdef ETA_DRIVER_TEST
void eta_driver_test_attach(eta_shm *s) { finish_attach(s, 0); }
void eta_driver_test_tick(void) { tick(); }
int eta_driver_test_phys_of(const AudioStreamBasicDescription *d) { return phys_of(d); }
#endif
