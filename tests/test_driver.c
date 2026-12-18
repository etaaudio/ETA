/* ETA plug-in without coreaudiod (design item 34). SPDX-License-Identifier: MIT
 * macOS only. Build and run: make -C mac test-driver */
#include <CoreAudio/AudioServerPlugIn.h>
#include <assert.h>
#include <mach/mach_time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eta_shm.h"
#include "eta_tuning.h"

void *ETA_Create(CFAllocatorRef alloc, CFUUIDRef type);
void eta_driver_test_attach(eta_shm *s);
void eta_driver_test_tick(void);
int eta_driver_test_phys_of(const AudioStreamBasicDescription *d);
extern uint64_t (*eta_driver_clock)(void);

static uint64_t fake_now;
static uint64_t fake_clock(void) { return fake_now; }
static AudioServerPlugInDriverRef D;
static int changed;

static OSStatus props_changed(AudioServerPlugInHostRef h, AudioObjectID o, UInt32 n, const AudioObjectPropertyAddress *a)
{
    (void)h; (void)o; (void)n; (void)a;
    changed++;
    return 0;
}

/* The real HAL stops IO, then asks the driver to perform the change. */
static OSStatus req_change(AudioServerPlugInHostRef h, AudioObjectID dev, UInt64 action, void *info)
{
    (void)h;
    return (*D)->PerformDeviceConfigurationChange(D, dev, action, info);
}

static const AudioServerPlugInHostInterface host = { props_changed, NULL, NULL, NULL, req_change };

static UInt32 get(AudioObjectID obj, AudioObjectPropertySelector sel, AudioObjectPropertyScope scope, void *buf, UInt32 cap)
{
    AudioObjectPropertyAddress a = { sel, scope, kAudioObjectPropertyElementMain };
    UInt32 size = 0;
    assert((*D)->GetPropertyData(D, obj, 0, &a, 0, NULL, cap, &size, buf) == 0);
    return size;
}

static OSStatus set(AudioObjectID obj, AudioObjectPropertySelector sel, const void *data, UInt32 size)
{
    AudioObjectPropertyAddress a = { sel, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    return (*D)->SetPropertyData(D, obj, 0, &a, 0, NULL, size, data);
}

static void write_caps(eta_shm *s, const uint32_t *rates, int nr)
{
    static const uint8_t phys[] = { ETA_SHM_PHYS_F32, ETA_SHM_PHYS_S16, ETA_SHM_PHYS_S24_3, ETA_SHM_PHYS_S32 };
    atomic_fetch_add(&s->caps_seq, 1);
    s->n_formats = 0;
    for (int r = 0; r < nr; r++)
        for (int p = 0; p < 4; p++) s->formats[s->n_formats++] = (eta_shm_format){ .phys = phys[p], .rate = rates[r] };
    strcpy(s->device_name, "ETA: Test DAC");
    atomic_fetch_add(&s->caps_seq, 1);
    atomic_fetch_add(&s->caps_generation, 1);
}

static void write_mix(double out_time, double cur_time, UInt32 frames, void *buf)
{
    AudioServerPlugInIOCycleInfo c = { 0 };
    c.mOutputTime.mSampleTime = out_time;
    c.mCurrentTime.mSampleTime = cur_time;
    assert((*D)->DoIOOperation(D, 2, 3, 0, kAudioServerPlugInIOOperationWriteMix, frames, &c, buf, NULL) == 0);
}

int main(void)
{
    mach_timebase_info_data_t mtb;
    mach_timebase_info(&mtb);
    eta_timebase tb = { mtb.numer, mtb.denom };
    eta_driver_clock = fake_clock;
    fake_now = 1000000;

    eta_shm *s = calloc(1, sizeof *s);
    assert(s);
    s->magic = ETA_SHM_MAGIC;
    s->layout_version = ETA_SHM_LAYOUT_VERSION;
    s->ring_bytes = ETA_SHM_RING_BYTES;
    uint32_t rates[] = { 44100, 96000, 192000 };
    write_caps(s, rates, 3);
    atomic_store(&s->link_state, ETA_LINK_READY);
    atomic_store(&s->daemon_heartbeat, 1);

    /* ---- factory, interface, objects ---- */
    D = ETA_Create(NULL, kAudioServerPlugInTypeUUID);
    assert(D);
    void *iface = NULL;
    assert((*D)->QueryInterface(D, CFUUIDGetUUIDBytes(kAudioServerPlugInDriverInterfaceUUID), &iface) == S_OK && iface == D);
    assert((*D)->Initialize(D, &host) == 0);
    AudioObjectID ids[4];
    assert(get(kAudioObjectPlugInObject, kAudioPlugInPropertyDeviceList, kAudioObjectPropertyScopeGlobal, ids, sizeof ids) == 0);   /* no caps yet */
    eta_driver_test_attach(s);
    eta_driver_test_tick();
    assert(get(kAudioObjectPlugInObject, kAudioPlugInPropertyDeviceList, kAudioObjectPropertyScopeGlobal, ids, sizeof ids) == 4 && ids[0] == 2);
    assert(changed >= 1);   /* device list announced */
    CFStringRef name;
    get(2, kAudioObjectPropertyName, kAudioObjectPropertyScopeGlobal, &name, sizeof name);
    assert(CFStringCompare(name, CFSTR("ETA: Test DAC"), 0) == kCFCompareEqualTo);
    CFRelease(name);
    assert(get(2, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeOutput, ids, sizeof ids) == 4 && ids[0] == 3);
    assert(get(2, kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput, ids, sizeof ids) == 0);
    AudioValueRange vr[8];
    assert(get(2, kAudioDevicePropertyAvailableNominalSampleRates, kAudioObjectPropertyScopeGlobal, vr, sizeof vr) == 3 * sizeof *vr);
    Float64 rate;
    get(2, kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, &rate, sizeof rate);
    assert(rate == 44100);
    AudioStreamRangedDescription fm[16];
    assert(get(3, kAudioStreamPropertyAvailablePhysicalFormats, kAudioObjectPropertyScopeGlobal, fm, sizeof fm) == 12 * sizeof *fm);
    AudioStreamBasicDescription f;
    get(3, kAudioStreamPropertyPhysicalFormat, kAudioObjectPropertyScopeGlobal, &f, sizeof f);
    assert((f.mFormatFlags & kAudioFormatFlagIsFloat) && f.mSampleRate == 44100 && f.mBytesPerFrame == 8);
    UInt32 u, size;
    AudioObjectPropertyAddress probe = { kAudioDevicePropertyClockAlgorithm, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    assert((*D)->HasProperty(D, 2, 0, &probe));
    probe.mSelector = kAudioPlugInPropertyTranslateUIDToDevice;
    assert((*D)->GetPropertyDataSize(D, kAudioObjectPlugInObject, 0, &probe, 0, NULL, &size) == 0 && size == sizeof(AudioObjectID));
    printf("ok   objects, caps, name, rates, formats\n");

    /* ---- format change: integer 24-bit at 96 kHz ---- */
    uint32_t epoch = atomic_load(&s->format_epoch);
    for (uint32_t i = 0; i < 12; i++)
        if (fm[i].mFormat.mBitsPerChannel == 24 && fm[i].mFormat.mSampleRate == 96000) f = fm[i].mFormat;
    assert(!(f.mFormatFlags & kAudioFormatFlagIsNonMixable));   /* mixable: AUHAL players write float */
    assert(set(3, kAudioStreamPropertyPhysicalFormat, &f, sizeof f) == 0);
    assert(s->phys == ETA_SHM_PHYS_S24_3 && s->rate == 96000 && s->bytes_per_frame == 6 && s->ring_frames == 24000);
    assert(atomic_load(&s->format_epoch) > epoch && atomic_load(&s->bit_perfect) == 1);
    get(2, kAudioDevicePropertyZeroTimeStampPeriod, kAudioObjectPropertyScopeGlobal, &u, sizeof u);
    assert(u == 24000);
    get(2, kAudioDevicePropertySafetyOffset, kAudioObjectPropertyScopeOutput, &u, sizeof u);
    assert(u == 48);
    AudioStreamBasicDescription bad = f;
    bad.mBytesPerFrame = bad.mBytesPerPacket = 8;   /* 24-in-32: not offered */
    assert(set(3, kAudioStreamPropertyPhysicalFormat, &bad, sizeof bad) == kAudioDeviceUnsupportedFormatError);
    printf("ok   format change through the configuration-change path\n");

    /* ---- 24-in-32 alignment: only low-aligned maps to S24_4 ---- */
    bad.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsNonMixable;
    assert(eta_driver_test_phys_of(&bad) == ETA_SHM_PHYS_S24_4);
    bad.mFormatFlags |= kAudioFormatFlagIsAlignedHigh;
    assert(eta_driver_test_phys_of(&bad) == -1);
    bad.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsBigEndian;
    assert(eta_driver_test_phys_of(&bad) == -1);
    printf("ok   24-in-32 high-aligned and big-endian refused\n");

    /* ---- IO into the ring ---- */
    assert((*D)->StartIO(D, 2, 0) == 0 && atomic_load(&s->io_running) == 1);
    eta_anchor_val av = eta_anchor_read(&s->anchor);
    assert(av.sample == 0 && av.host == fake_now);
    static uint8_t buf[512 * 6], ring_view[512 * 6];
    for (size_t i = 0; i < sizeof buf; i++) buf[i] = (uint8_t)(i * 7 + 3);
    write_mix(100, 50, 512, buf);
    assert(!memcmp(s->ring + 100 * 6, buf, sizeof buf));
    assert(atomic_load(&s->write_pos) == 612 && atomic_load(&s->plugin_heartbeat) == 1 && atomic_load(&s->late_io) == 0);
    write_mix(24000 - 10, 0, 20, buf);   /* wraps */
    assert(!memcmp(s->ring + (24000 - 10) * 6, buf, 10 * 6) && !memcmp(s->ring, buf + 10 * 6, 10 * 6));
    assert(atomic_load(&s->overwrites) == 10);   /* nobody reading: read_pos 0, ring 24000 */
    write_mix(1000, 2000, 512, buf);   /* the HAL was late: counted, still copied */
    assert(atomic_load(&s->late_io) == 1 && !memcmp(s->ring + 1000 * 6, buf, sizeof buf));
    printf("ok   IO: ring placement, wrap, overwrites, late writes\n");

    /* ---- link down: stale heartbeat, then back ---- */
    fake_now += (uint64_t)300000000 * tb.denom / tb.numer;   /* 300 ms, heartbeat unchanged */
    eta_driver_test_tick();
    memcpy(ring_view, s->ring + 5000 * 6, sizeof ring_view);
    uint64_t wp = atomic_load(&s->write_pos);
    write_mix(5000, 0, 512, buf);
    assert(atomic_load(&s->write_pos) == wp && !memcmp(ring_view, s->ring + 5000 * 6, sizeof ring_view));
    atomic_fetch_add(&s->daemon_heartbeat, 1);
    eta_driver_test_tick();
    write_mix(5000, 0, 512, buf);
    assert(atomic_load(&s->write_pos) == 5512);
    atomic_store(&s->source_override, 1);   /* `eta play` owns the ring */
    write_mix(7000, 0, 512, buf);
    assert(atomic_load(&s->write_pos) == 5512);
    atomic_store(&s->source_override, 0);
    printf("ok   discard while the link is down or eta play runs\n");

    /* ---- a short stop (Chrome between videos): the timeline runs on, stale frames are cleared ---- */
    assert((*D)->StopIO(D, 2, 0) == 0 && atomic_load(&s->io_running) == 0);
    eta_anchor_val before = eta_anchor_read(&s->anchor);
    fake_now += (uint64_t)2000000000 * tb.denom / tb.numer;   /* 2 s: 8 laps of 250 ms */
    assert((*D)->StartIO(D, 2, 0) == 0 && atomic_load(&s->io_running) == 1);
    av = eta_anchor_read(&s->anchor);
    assert(av.sample >= before.sample + 8 * 24000 && av.host <= fake_now);   /* caught up, not back at 0 */
    static const uint8_t zero[512 * 6];
    assert(!memcmp(s->ring + 100 * 6, zero, sizeof zero) && !memcmp(s->ring + 5000 * 6, zero, sizeof zero));
    printf("ok   short IO stop: timeline continues, old frames cleared from the ring\n");

    /* ---- timeline: laps, anchors, slew toward rate_offset_ppb (a long stop starts it over) ---- */
    assert((*D)->StopIO(D, 2, 0) == 0 && atomic_load(&s->io_running) == 0);
    fake_now += (uint64_t)(ETA_IO_KEEP_NS / 1000000) * 1000000 * tb.denom / tb.numer;
    assert((*D)->StartIO(D, 2, 0) == 0);
    av = eta_anchor_read(&s->anchor);
    assert(av.sample == 0 && av.host == fake_now);
    eta_lap ref, nxt;
    eta_lap_init(&ref, fake_now, 24000, 96000, tb);
    int64_t ref_ppb = 0;
    nxt = ref;
    eta_lap_next(&nxt, ref_ppb);
    atomic_store(&s->rate_offset_ppb, 100000);   /* +100 ppm: 20 laps at 5 ppm per 250 ms lap */
    int64_t last_ppb = 0;
    for (int lap = 1; lap <= 30; lap++) {
        fake_now = nxt.host;   /* exactly at the boundary */
        Float64 st;
        UInt64 ht, seed;
        assert((*D)->GetZeroTimeStamp(D, 2, 0, &st, &ht, &seed) == 0);
        av = eta_anchor_read(&s->anchor);
        int64_t step = av.ppb - last_ppb;
        assert(step >= 0 && step <= 5000);
        double lap_s = (double)(nxt.host - ref.host) * tb.numer / tb.denom * 1e-9;
        int64_t max = (int64_t)(ETA_SLEW_PPB_PER_S * lap_s), d = 100000 - ref_ppb;
        ref = nxt;
        ref_ppb += d > max ? max : d;
        nxt = ref;
        eta_lap_next(&nxt, ref_ppb);
        assert(st == (Float64)ref.sample && ht == ref.host && av.sample == ref.sample && av.host == ref.host && av.ppb == ref_ppb);
        assert(av.sample == (uint64_t)lap * 24000);
        last_ppb = av.ppb;
    }
    assert(last_ppb == 100000);
    printf("ok   timeline: 30 laps match eta_lap, offset slews <= 20 ppm/s to +100 ppm\n");

    /* ---- caps change while a format is set: the HAL path picks a new one ---- */
    assert((*D)->StopIO(D, 2, 0) == 0);
    uint32_t fewer[] = { 44100, 192000 };
    write_caps(s, fewer, 2);
    eta_driver_test_tick();
    assert(s->rate == 44100 && s->phys == ETA_SHM_PHYS_F32);   /* 96 kHz gone: falls back to float 44.1 */
    assert(get(3, kAudioStreamPropertyAvailablePhysicalFormats, kAudioObjectPropertyScopeGlobal, fm, sizeof fm) == 8 * sizeof *fm);
    printf("ok   caps change: formats replaced, current format re-chosen\n");

    /* ---- latency: the receiver's buffer level (SPEC 1.4), 50 ms until etad says otherwise ---- */
    UInt32 lat;
    Float64 sr;
    get(2, kAudioDevicePropertyNominalSampleRate, kAudioObjectPropertyScopeGlobal, &sr, sizeof sr);
    get(2, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput, &lat, sizeof lat);
    assert(lat == (UInt32)(sr * 50 / 1000));
    changed = 0;
    atomic_store(&s->buffer_ms, 200);
    eta_driver_test_tick();
    get(2, kAudioDevicePropertyLatency, kAudioObjectPropertyScopeOutput, &lat, sizeof lat);
    assert(lat == (UInt32)(sr * 200 / 1000) && changed);
    printf("ok   latency follows the receiver's buffer level, with a change notice\n");

    /* ---- volume: a control on the device; gain in ProcessMix, none at 100% ---- */
    AudioObjectID ctl[2];
    assert(get(2, kAudioObjectPropertyControlList, kAudioObjectPropertyScopeGlobal, ctl, sizeof ctl) == 4 && ctl[0] == 4);
    AudioClassID cls;
    get(4, kAudioObjectPropertyClass, kAudioObjectPropertyScopeGlobal, &cls, sizeof cls);
    assert(cls == kAudioVolumeControlClassID);
    AudioServerPlugInIOCycleInfo cyc = { 0 };
    float mix[4] = { 0.5f, -0.25f, 0.1234567f, 1.0f }, orig[4];
    memcpy(orig, mix, sizeof mix);
    assert((*D)->DoIOOperation(D, 2, 3, 0, kAudioServerPlugInIOOperationProcessMix, 2, &cyc, mix, NULL) == 0);
    assert(!memcmp(mix, orig, sizeof mix));   /* 100%: bit-exact */
    Float32 v = 0.5f, db;
    assert(set(4, kAudioLevelControlPropertyScalarValue, &v, sizeof v) == 0);
    get(4, kAudioLevelControlPropertyDecibelValue, kAudioObjectPropertyScopeGlobal, &db, sizeof db);
    assert(db > -12.05f && db < -12.0f);   /* 40 log10(0.5) */
    assert((*D)->DoIOOperation(D, 2, 3, 0, kAudioServerPlugInIOOperationProcessMix, 2, &cyc, mix, NULL) == 0);
    assert(mix[0] == 0.125f && mix[1] == -0.0625f);
    db = -96.0f;
    assert(set(4, kAudioLevelControlPropertyDecibelValue, &db, sizeof db) == 0);
    get(4, kAudioLevelControlPropertyScalarValue, kAudioObjectPropertyScopeGlobal, &v, sizeof v);
    assert(v == 0.0f);
    printf("ok   volume: control object, dB mapping, gain only below 100%%\nall passed\n");
    free(s);
    return 0;
}
