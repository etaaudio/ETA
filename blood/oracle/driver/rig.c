/* Both drivers behind the interface that the Mac uses, given the same calls: every answer, every byte written, every question to the Mac and all of
 * the shared memory must be the same. SPDX-License-Identifier: MIT */
#include "mac.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eta_tuning.h"

AudioServerPlugInDriverRef spec_new(void);
static AudioServerPlugInDriverRef (*ours_new)(void);
static int (*trapped)(void);   /* the library's own record of a trap, where there is one */
void rig_ours(AudioServerPlugInDriverRef (*make)(void), int (*trap)(void)) { ours_new = make; trapped = trap; }

static uint64_t rng;
static uint64_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng * 0x2545F4914F6CDD1Dull; }
static uint32_t below(uint32_t n) { return (uint32_t)((rnd() >> 32) % n); }
static bool one_in(uint32_t n) { return below(n) == 0; }

static const char *doing = "";
static uint64_t the_seed; static int the_step;
static void differ(const char *what)
{
    mac_after = NULL;
    printf("seed %llu, step %d, %s: %s\n", (unsigned long long)the_seed, the_step, doing, what);
    for (int i = 0; i < 2; i++) printf("---- %s\n%.*s", i ? "Blood" : "2.8.1", (int)macs[i].nlog, macs[i].log);
    fflush(stdout);
    abort();
}

/* after each call: a normal entry of Blood's forgets a trap at the next one */
static void look(void) { if (M == &macs[1] && trapped && trapped()) differ("it trapped"); }

/* what the tests must have come by */
enum { SAW_ATTACH, SAW_LAP, SAW_SOUND, SAW_WRAP, SAW_DROP, SAW_LATE, SAW_OVERWRITE, SAW_KEPT, SAW_FORMAT, SAW_DEAD, SAW_GAIN, SAW_REFUSED_MEMORY, SAW_OVERRIDE, SAW_CONTINUED, SAWS };
static uint64_t saw[SAWS];
static const char *const saw_names[SAWS] = { "attached", "laps", "sound in the ring", "wrapped", "thrown away", "late", "overwritten", "changes that waited", "format changes",
    "the device gone", "volume used", "memory refused", "eta play", "timeline went on" };

/* the memory. The whole ring only now and then: it is large */
static void same_memory(bool all)
{
    eta_shm *a = macs[0].shm, *b = macs[1].shm;
    if (!a) return;
    const uint8_t *x = (const uint8_t *)a, *y = (const uint8_t *)b;
    size_t n = all ? sizeof *a : offsetof(eta_shm, ring);
    if (memcmp(x, y, n)) {
        size_t i = 0;
        while (x[i] == y[i]) i++;
        static char s[96];
        snprintf(s, sizeof s, "the shared memory differs at %zu: %u and %u", i, x[i], y[i]);
        differ(s);
    }
}
static void same(void)
{
    if (macs[0].nlog != macs[1].nlog || memcmp(macs[0].log, macs[1].log, macs[0].nlog)) differ("they asked the Mac for different things");
    macs[0].nlog = macs[1].nlog = 0;
    if (macs[0].strings != macs[1].strings || macs[0].objects != macs[1].objects || macs[0].connections != macs[1].connections || macs[0].blocks != macs[1].blocks)
        differ("different things are alive");
    if (macs[0].maps != macs[1].maps || macs[0].kept != macs[1].kept || macs[0].change != macs[1].change) differ("different requests");
    same_memory(one_in(64));
}

#define BOTH(what) do { doing = what; for (int w_ = 0; w_ < 2; w_++) { mac *m = M = &macs[w_]; (void)m;
#define END } same(); } while (0)
#define D (m->driver)
#define CALL(f, ...) ({ __auto_type r_ = (*D)->f(D, __VA_ARGS__); look(); r_; })

static const uint32_t selectors[] = {
    kAudioObjectPropertyBaseClass, kAudioObjectPropertyClass, kAudioObjectPropertyOwner, kAudioObjectPropertyName, kAudioObjectPropertyManufacturer,
    kAudioObjectPropertyOwnedObjects, kAudioPlugInPropertyDeviceList, kAudioPlugInPropertyTranslateUIDToDevice, kAudioPlugInPropertyResourceBundle,
    kAudioObjectPropertyControlList, kAudioDevicePropertyDeviceUID, kAudioDevicePropertyModelUID, kAudioDevicePropertyTransportType,
    kAudioDevicePropertyRelatedDevices, kAudioDevicePropertyClockDomain, kAudioDevicePropertyDeviceIsAlive, kAudioDevicePropertyDeviceIsRunning,
    kAudioDevicePropertyDeviceCanBeDefaultDevice, kAudioDevicePropertyDeviceCanBeDefaultSystemDevice, kAudioDevicePropertyLatency,
    kAudioDevicePropertyStreams, kAudioDevicePropertySafetyOffset, kAudioDevicePropertyNominalSampleRate, kAudioDevicePropertyAvailableNominalSampleRates,
    kAudioDevicePropertyIsHidden, kAudioDevicePropertyPreferredChannelsForStereo, kAudioDevicePropertyZeroTimeStampPeriod, kAudioDevicePropertyClockIsStable,
    kAudioDevicePropertyClockAlgorithm, kAudioStreamPropertyIsActive, kAudioStreamPropertyDirection, kAudioStreamPropertyTerminalType,
    kAudioStreamPropertyStartingChannel, kAudioStreamPropertyVirtualFormat, kAudioStreamPropertyPhysicalFormat, kAudioStreamPropertyAvailableVirtualFormats,
    kAudioStreamPropertyAvailablePhysicalFormats, kAudioControlPropertyScope, kAudioControlPropertyElement, kAudioLevelControlPropertyScalarValue,
    kAudioLevelControlPropertyDecibelValue, kAudioLevelControlPropertyDecibelRange, kAudioLevelControlPropertyConvertScalarToDecibels,
    kAudioLevelControlPropertyConvertDecibelsToScalar, 'icon', 'ctrl', 'abcd', 0,
};
enum { NSEL = sizeof selectors / sizeof *selectors };
static const uint32_t scopes[] = { kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyScopeOutput, kAudioObjectPropertyScopeInput, 0 };

static float some_float(void)
{
    static const float special[] = { 0, 1, -1, 0.5f, 1.0000001f, 0.99999994f, -96, -96.0001f, -95.99f, 12, 1e-30f, 1e30f };
    switch (below(6)) {
    case 0: return special[below(sizeof special / sizeof *special)];
    case 1: return -(float)below(100000) / 1000;
    case 2: { uint32_t b = (uint32_t)rnd(); float f; memcpy(&f, &b, 4); return f == 0 ? 0 : f; }   /* any at all, also no number */
    default: return (float)below(1000001) / 1000000;
    }
}

/* One question: whether there is such a property, whether it can be set, its size, and the answer. */
static void ask(uint32_t obj, uint32_t sel, uint32_t scope)
{
    AudioObjectPropertyAddress a = { sel, scope, one_in(9) ? 1 : 0 };
    static uint8_t out[2][4096], fill[4096];
    UInt32 room = one_in(3) ? below(80) : one_in(3) ? below(sizeof fill) : (UInt32)sizeof fill;
    bool to_nowhere = one_in(12);
    int qualifier = (int)below(5);
    UInt32 qs = one_in(6) ? below(9) : 8;
    float x = some_float();
    memset(fill, 0xA5, sizeof fill);
    memcpy(fill, &x, sizeof x);
    long r[2][8] = { { 0 } };
    char text[2][140] = { "", "" };
    BOTH("asks for a property")
        Boolean can = 9;
        UInt32 size = 77, got = 88;
        CFStringRef uid = NULL;
        const char *names[] = { "com.etaaudio.device", "com.etaaudio.model", "" };
        if (qualifier < 3) uid = CFStringCreateWithCString(NULL, names[qualifier], kCFStringEncodingUTF8);
        const void *q = qualifier == 4 ? NULL : &uid;
        r[w_][0] = CALL(HasProperty, obj, 1, &a);
        r[w_][1] = CALL(IsPropertySettable, obj, 1, &a, &can);
        r[w_][2] = can;
        r[w_][3] = CALL(GetPropertyDataSize, obj, 1, &a, qs, q, &size);
        r[w_][4] = size;
        memcpy(out[w_], fill, sizeof fill);
        r[w_][5] = CALL(GetPropertyData, obj, 1, &a, qs, q, room, &got, to_nowhere ? NULL : out[w_]);
        r[w_][6] = got;
        bool is_text = sel == kAudioObjectPropertyName || sel == kAudioObjectPropertyManufacturer || sel == kAudioPlugInPropertyResourceBundle ||
                       sel == kAudioDevicePropertyDeviceUID || sel == kAudioDevicePropertyModelUID;
        if (is_text && !r[w_][5] && !to_nowhere) {   /* the string, not its address */
            CFStringRef s;
            memcpy(&s, out[w_], sizeof s);
            struct { int refs; bool uuid; CFUUIDBytes b; char s[128]; } const *o = (const void *)s;
            snprintf(text[w_], sizeof text[w_], "%s", o ? o->s : "(none)");
            if (s) CFRelease(s);
            memset(out[w_], 0, sizeof s);
        }
        if (uid) CFRelease(uid);
    END;
    if (memcmp(r[0], r[1], sizeof r[0]) || memcmp(out[0], out[1], sizeof fill) || strcmp(text[0], text[1])) {
        printf("object %u, %08x, scope %08x, room %u\n", obj, sel, scope, room);
        for (int i = 0; i < 8; i++) printf("%ld %ld\n", r[0][i], r[1][i]);
        printf("'%s' '%s'\n", text[0], text[1]);
        differ("another answer");
    }
}

static void set(uint32_t obj, uint32_t sel, const void *data, UInt32 size)
{
    AudioObjectPropertyAddress a = { sel, kAudioObjectPropertyScopeGlobal, 0 };
    long r[2];
    BOTH("sets a property") r[w_] = CALL(SetPropertyData, obj, 1, &a, 0, NULL, size, data); END;
    if (r[0] != r[1]) { printf("object %u, %08x: %lx %lx\n", obj, sel, r[0], r[1]); differ("another answer"); }
}

static const uint32_t usual_rates[] = { 44100, 48000, 88200, 96000, 176400, 192000, 352800, 384000, 705600, 768000, 1411200, 2822400 };

static uint32_t some_rate(bool wild)
{
    static const uint32_t odd[] = { 0, 1, 3, 4, 7, 100, 8000, 44101, 5644800, 0xFFFFFFFF };
    return wild && one_in(4) ? odd[below(10)] : usual_rates[below(12)];
}

/* What etad offers next. `wild`: whatever may stand in broken memory */
static void offer(bool wild)
{
    eta_shm_format f[ETA_SHM_FORMATS];
    char name[64];
    static const char *const names[] = { "ETA", "ETA: Test DAC", "", "Wohnzimmer \xc3\xa4", "caf\xe9" };
    memset(name, wild && one_in(3) ? 'x' : 0, sizeof name);
    strcpy(name, names[below(wild ? 5 : 4)]);
    if (wild && one_in(4)) for (int i = 0; i < 64; i++) name[i] = (char)rnd();
    if (wild && one_in(4)) memset(name, 'a' + (int)below(26), sizeof name);   /* without its end */
    uint32_t n = one_in(8) ? 0 : 1 + below(one_in(4) ? 64 : 12);
    memset(f, 0, sizeof f);
    for (uint32_t i = 0; i < 64; i++) f[i] = (eta_shm_format){ .phys = (uint8_t)(wild && one_in(5) ? below(256) : below(5)), .rate = some_rate(wild) };
    if (wild && one_in(4)) f[below(64)].pad[1] = 1;
    uint32_t count = wild && one_in(5) ? (uint32_t)rnd() : n;
    bool unfinished = wild && one_in(10);
    for (int i = 0; i < 2; i++) {
        eta_shm *s = macs[i].shm;
        atomic_fetch_or(&s->caps_seq, 1);
        s->n_formats = count;
        memcpy(s->formats, f, sizeof f);
        memcpy(s->device_name, name, sizeof name);
        if (!unfinished) atomic_fetch_add(&s->caps_seq, 1);
        atomic_fetch_add(&s->caps_generation, 1);
    }
}

#define SHM(field, v) do { uint64_t v_ = (uint64_t)(v); if (macs[0].shm) { atomic_store(&macs[0].shm->field, (__typeof__(macs[0].shm->rate))v_); atomic_store(&macs[1].shm->field, (__typeof__(macs[0].shm->rate))v_); } } while (0)
#define SHM64(field, v) do { uint64_t v_ = (uint64_t)(v); if (macs[0].shm) { atomic_store(&macs[0].shm->field, v_); atomic_store(&macs[1].shm->field, v_); } } while (0)

static void pass(uint64_t ns) { for (int i = 0; i < 2; i++) macs[i].now += ns * mac_timebase.denom / mac_timebase.numer; }

static double timeline_at, last_cycle;
static bool io_on;

static void zero_time(void)
{
    double s[2]; UInt64 h[2], seed[2]; int r[2];
    BOTH("asks for the time") r[w_] = CALL(GetZeroTimeStamp, 2, 0, &s[w_], &h[w_], &seed[w_]); END;
    if (r[0] != r[1] || s[0] != s[1] || h[0] != h[1] || seed[0] != seed[1]) differ("another time");
    if (s[0] != timeline_at) saw[SAW_LAP]++;
    timeline_at = s[0];
}

static void cycle(void)
{
    static uint8_t src[8192 * 8], work[2][8192 * 8];
    uint32_t frames = one_in(20) ? below(8193) : 1u << below(12);
    double at = one_in(12) ? (double)(rnd() >> (12 + below(40))) : one_in(30) ? -1.0 - below(100) : one_in(3) ? timeline_at + below(100000) : last_cycle;
    last_cycle = at + frames;
    AudioServerPlugInIOCycleInfo c;
    memset(&c, 0, sizeof c);
    c.mOutputTime.mSampleTime = at;
    c.mCurrentTime.mSampleTime = one_in(6) ? at + frames + below(3) : at - 300;
    for (size_t i = 0; i < frames * 2; i++) { float f = (float)((int64_t)rnd() >> 40) / 8388608.0f; memcpy(src + 4 * i, &f, 4); }
    bool nothing = one_in(40);
    Boolean will[2][2];
    static const uint32_t ops[] = { kAudioServerPlugInIOOperationProcessMix, kAudioServerPlugInIOOperationWriteMix, 'read', 'cmix' };
    uint32_t other = ops[below(4)];
    uint64_t before = macs[0].shm ? atomic_load(&macs[0].shm->write_pos) : 0;
    uint64_t late = macs[0].shm ? atomic_load(&macs[0].shm->late_io) : 0, over = macs[0].shm ? atomic_load(&macs[0].shm->overwrites) : 0;
    if (macs[0].shm && macs[0].shm->ring_frames && at >= 0 && one_in(3)) SHM64(read_pos, (uint64_t)at + frames - macs[0].shm->ring_frames - 2 + below(4));   /* just read, or just not */
    BOTH("plays")
        memcpy(work[w_], src, frames * 8);
        if (CALL(WillDoIOOperation, 2, 0, other, &will[w_][0], &will[w_][1]) || CALL(BeginIOOperation, 2, 0, other, frames, &c)) differ("a step refused");
        if (CALL(DoIOOperation, 2, 3, 0, kAudioServerPlugInIOOperationProcessMix, frames, &c, nothing ? NULL : work[w_], NULL)) differ("the mix refused");
        if (CALL(DoIOOperation, 2, 3, 0, kAudioServerPlugInIOOperationWriteMix, frames, &c, nothing ? NULL : work[w_], NULL)) differ("the sound refused");
        if (CALL(DoIOOperation, 2, 3, 0, 'read', frames, &c, work[w_], NULL) || CALL(EndIOOperation, 2, 0, other, frames, &c)) differ("a step refused");
    END;
    if (memcmp(work[0], work[1], frames * 8) || memcmp(will[0], will[1], 2)) differ("other sound");
    if (memcmp(work[0], src, frames * 8)) saw[SAW_GAIN]++;
    if (macs[0].shm) {
        if (atomic_load(&macs[0].shm->write_pos) != before) saw[SAW_SOUND]++; else saw[SAW_DROP]++;
        saw[SAW_LATE] += atomic_load(&macs[0].shm->late_io) != late;
        saw[SAW_OVERWRITE] += atomic_load(&macs[0].shm->overwrites) != over;
        uint32_t rf = macs[0].shm->ring_frames;
        if (rf && at >= 0 && at < 1e15 && (uint64_t)at % rf + frames > rf) saw[SAW_WRAP]++;
    }
}

static void io(bool on)
{
    int r[2];
    UInt64 had = macs[0].shm ? macs[0].shm->anchor.sample : 0;
    if (on) BOTH("starts") r[w_] = CALL(StartIO, 2, 0); END; else BOTH("stops") r[w_] = CALL(StopIO, 2, 0); END;
    if (r[0] || r[1]) differ("refused");
    if (on && had && macs[0].shm && macs[0].shm->anchor.sample > had) saw[SAW_CONTINUED]++;
}

static void tick(void)
{
    int maps = macs[0].maps;
    BOTH("ticks") mac_tick(m); END;
    if (macs[0].maps != maps) saw[SAW_ATTACH]++;
    AudioObjectPropertyAddress a = { kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal, 0 };
    UInt32 alive = 1, size;
    M = &macs[0];
    if (!(*M->driver)->GetPropertyData(M->driver, 2, 0, &a, 0, NULL, 4, &size, &alive) && !alive) saw[SAW_DEAD]++;
}

static void beat(void) { for (int i = 0; i < 2; i++) if (macs[i].shm) atomic_fetch_add(&macs[i].shm->daemon_heartbeat, 1); }

static void break_memory(void)
{
    size_t from = 128 + below(offsetof(eta_shm, ring) - 128 - 8), n = 1 + below(8);   /* not the head: see below */
    for (size_t i = from; i < from + n; i++) {
        uint8_t v = (uint8_t)rnd();
        for (int k = 0; k < 2; k++) if (macs[k].shm) ((uint8_t *)macs[k].shm)[i] = v;
    }
}

void rig_random(uint64_t seed, int steps, int wild)
{
    static const uint32_t bases[][2] = { { 125, 3 }, { 1, 1 } };
    the_seed = seed;
    rng = seed * 0x9E3779B97F4A7C15ull + 1;
    mac_timebase = (mach_timebase_info_data_t){ bases[seed & 1][0], bases[seed & 1][1] };
    mac_after = look;
    M = &macs[0]; AudioServerPlugInDriverRef a = spec_new();
    M = &macs[1]; AudioServerPlugInDriverRef b = ours_new();
    mac_begin(&macs[0], a, 0);
    mac_begin(&macs[1], b, 1);
    macs[0].replies_first = macs[1].replies_first = one_in(2);
    timeline_at = last_cycle = 0; io_on = false; the_step = -1;
    if (one_in(2)) { for (uint32_t i = 0; i < NSEL; i++) ask(1 + below(4), selectors[i], scopes[0]); zero_time(); cycle(); }   /* before Initialize; the C divides by 0 there if an app starts */
    BOTH("begins") if (CALL(Initialize, m->host)) differ("refused"); END;
    if (!one_in(4)) { for (int i = 0; i < 2; i++) mac_etad_starts(&macs[i]); offer(false); SHM(link_state, 1); tick(); io(io_on = true); }
    for (the_step = 0; the_step < steps; the_step++) {
        uint32_t k = below(100);
        if (k < 22) ask(one_in(10) ? below(8) : 1 + below(4), one_in(20) ? (uint32_t)rnd() : selectors[below(NSEL)], scopes[below(4)]);
        else if (k < 42) { pass(rnd() % (one_in(10) ? 3000000000ull : 12000000)); beat(); if (macs[0].shm && one_in(2)) SHM64(read_pos, one_in(4) ? rnd() >> below(64) : (uint64_t)last_cycle); cycle(); zero_time(); }
        else if (k < 50) zero_time();
        else if (k < 64) { pass(below(3) ? 100000000ull : rnd() % 300000000); if (!one_in(12)) beat(); tick(); }
        else if (k < 68) { io(io_on = !io_on); if (one_in(5)) io(io_on = !io_on); }
        else if (k < 71) io(!one_in(3) == io_on);   /* more than one app, and stops too many */
        else if (k < 74) { if (macs[0].shm) offer(wild); beat(); tick(); }
        else if (k < 76) SHM(link_state, one_in(8) ? (uint32_t)rnd() : below(4));
        else if (k < 78) SHM(buffer_ms, wild && one_in(4) ? (uint32_t)rnd() : one_in(3) ? 0 : below(501));
        else if (k < 80) { int64_t p = (int64_t)below(1200001) - 600000; SHM64(rate_offset_ppb, wild && one_in(4) ? (int64_t)rnd() : p); }
        else if (k < 82) { uint32_t on = one_in(3); SHM(source_override, on); saw[SAW_OVERRIDE] += on; }
        else if (k < 86) { double rate = one_in(6) ? (double)below(4000000) / 7 : some_rate(wild); set(2, kAudioDevicePropertyNominalSampleRate, &rate, one_in(12) ? below(8) : 8); }
        else if (k < 91) {
            AudioStreamBasicDescription f = { .mSampleRate = some_rate(wild), .mFormatID = kAudioFormatLinearPCM, .mChannelsPerFrame = 2, .mFramesPerPacket = 1 };
            static const uint32_t bits[] = { 16, 24, 24, 32, 32 }, bytes[] = { 4, 6, 8, 8, 8 }, flags[] = { 12, 12, 4, 12, 9 };
            uint32_t i = below(5);
            f.mBitsPerChannel = bits[i]; f.mBytesPerFrame = f.mBytesPerPacket = bytes[i]; f.mFormatFlags = flags[i];
            if (one_in(5)) f.mFormatFlags = below(128);
            if (one_in(9)) f.mBytesPerFrame = below(12);
            if (one_in(20)) f.mChannelsPerFrame = below(4);
            if (one_in(20)) f.mFormatID = 'aac ';
            uint32_t e = macs[0].shm ? atomic_load(&macs[0].shm->format_epoch) : 0;
            set(3, one_in(2) ? kAudioStreamPropertyVirtualFormat : kAudioStreamPropertyPhysicalFormat, &f, one_in(15) ? below(40) : 40);
            if (macs[0].shm && atomic_load(&macs[0].shm->format_epoch) != e) saw[SAW_FORMAT]++;
        } else if (k < 94) {
            float x = some_float();
            set(4, one_in(2) ? kAudioLevelControlPropertyScalarValue : kAudioLevelControlPropertyDecibelValue, &x, one_in(15) ? below(4) : 4);
        } else if (k < 95) { uint32_t on = below(3); set(3, kAudioStreamPropertyIsActive, &on, one_in(8) ? below(4) : 4); }
        else if (k < 96) { uint32_t x[10]; for (int i = 0; i < 10; i++) x[i] = i < 2 ? 0 : (uint32_t)rnd(); set(below(6), one_in(2) ? selectors[below(NSEL)] : (uint32_t)rnd(), x, 40); }
        else if (k < 97) { macs[0].host_does = macs[1].host_does = (int)below(3); }
        else if (k < 98) {
            if (macs[0].kept) { BOTH("makes the change") m->kept = false; if (CALL(PerformDeviceConfigurationChange, 2, m->change, NULL)) differ("refused"); END; saw[SAW_KEPT]++; }
            else { uint64_t code = one_in(2) ? UINT64_MAX : (uint64_t)below(6) << 32 | some_rate(wild); BOTH("makes a change nobody asked for") if (CALL(PerformDeviceConfigurationChange, 2, code, NULL)) differ("refused"); END; }
        } else if (k < 99 && one_in(2)) {   /* etad ends, comes back, or answers oddly */
            uint32_t how = below(8);
            if (how < 4) { for (int i = 0; i < 2; i++) mac_etad_starts(&macs[i]); offer(false); SHM(link_state, 1); }
            else if (how < 6) for (int i = 0; i < 2; i++) mac_etad_ends(&macs[i]);
            else {
                for (int i = 0; i < 2; i++) mac_etad_ends(&macs[i]);
                BOTH("hears that etad is gone") mac_jobs(m); END;
                static const int odd[] = { ETAD_SILENT, ETAD_NO_MEMORY, ETAD_OTHER_TYPE, ETAD_SMALL, ETAD_NOT_OURS, ETAD_THERE };
                int h = odd[below(6)];
                for (int i = 0; i < 2; i++) { mac_etad_starts(&macs[i]); macs[i].etad = h; }
                if (h == ETAD_THERE) { uint32_t which = below(3); for (int i = 0; i < 2; i++) { eta_shm *s = macs[i].shm; if (which == 0) s->magic++; else if (which == 1) s->layout_version--; else s->ring_bytes--; } saw[SAW_REFUSED_MEMORY]++; }
                pass(1100000000); tick();
            }
            BOTH("hears of etad") mac_jobs(m); END;
        } else if (wild) break_memory();
    }
    same_memory(true);
    if (one_in(16) && mac_mapped(0) != mac_mapped(1)) differ("memory left mapped");
}

/* Every volume: what the player hears and what the slider shows */
void rig_volumes(int from, int step)
{
    for (int64_t bits = from; bits < 0x100000000ll; bits += step) {
        uint32_t b = (uint32_t)bits;
        float f[2];
        for (int way = 0; way < 2; way++) {
            AudioObjectPropertyAddress a = { way ? kAudioLevelControlPropertyConvertDecibelsToScalar : kAudioLevelControlPropertyConvertScalarToDecibels, 0, 0 };
            for (int w = 0; w < 2; w++) { UInt32 size; memcpy(&f[w], &b, 4); M = &macs[w]; (*M->driver)->GetPropertyData(M->driver, 4, 0, &a, 0, NULL, 4, &size, &f[w]); }
            if (memcmp(&f[0], &f[1], 4) && !(isnan(f[0]) && isnan(f[1]))) { printf("%08x: %a %a\n", b, f[0], f[1]); differ("another volume"); }
        }
    }
}

/* The driver alone: numbers no clock and no host gives, for which the C's own answer isn't defined. */
void rig_impossible(void)
{
    static const double times[] = { 1e19, 1.9e19, 1e300, INFINITY, NAN, -INFINITY, -0.0, 0x1p63, 0x1p64 };
    static float buf[16384 * 2];
    doing = "impossible numbers";
    M = &macs[1];
    AudioServerPlugInDriverRef d = M->driver;
    for (size_t i = 0; i < sizeof times / sizeof *times; i++)
        for (size_t k = 0; k < sizeof times / sizeof *times; k++) {
            AudioServerPlugInIOCycleInfo c = { 0 };
            c.mOutputTime.mSampleTime = times[i];
            c.mCurrentTime.mSampleTime = times[k];
            for (uint32_t n = 0; n <= 16384; n = n * 2 + 1) (*d)->DoIOOperation(d, 2, 3, 0, kAudioServerPlugInIOOperationWriteMix, n, &c, buf, NULL);
            AudioObjectPropertyAddress a = { kAudioDevicePropertyNominalSampleRate, 0, 0 };
            (*d)->SetPropertyData(d, 2, 0, &a, 0, NULL, 8, &times[i]);
        }
    (*d)->DoIOOperation(d, 2, 3, 0, kAudioServerPlugInIOOperationWriteMix, 0xFFFFFFFF, &(AudioServerPlugInIOCycleInfo){ 0 }, buf, NULL);
    (*d)->DoIOOperation(d, 2, 3, 0, kAudioServerPlugInIOOperationWriteMix, 64, NULL, buf, NULL);
    M->shm->magic = 0;   /* its head breaks: this driver leaves the memory alone from then on */
    eta_shm *was = malloc(sizeof *was);
    if (!was) abort();
    memcpy(was, M->shm, sizeof *was);
    AudioServerPlugInIOCycleInfo c = { 0 };
    (*d)->DoIOOperation(d, 2, 3, 0, kAudioServerPlugInIOOperationWriteMix, 512, &c, buf, NULL);
    M->now += 10000000; mac_tick(M);
    if (memcmp(was, M->shm, sizeof *was)) differ("it wrote into memory that isn't etad's");
    free(was);
    if (trapped && trapped()) differ("it trapped");
}

void rig_saw(void)
{
    for (int i = 0; i < SAWS; i++) printf("%10llu  %s\n", (unsigned long long)saw[i], saw_names[i]);
    for (int i = 0; i < SAWS; i++) if (!saw[i]) { printf("the tests never saw: %s\n", saw_names[i]); abort(); }
}

/* ---- 2.8.1's own test_driver.c. What it does to the C from inside, the pretend Mac does from outside ---- */
extern uint64_t (*eta_driver_clock)(void);
int driver_281_main(void);
static AudioServerPlugInDriverRef under_test;
static int which_one;
void *test_ETA_Create(CFAllocatorRef a, CFUUIDRef kind) { (void)a; (void)kind; return under_test; }
void eta_driver_test_tick(void) { mac_tick(&macs[which_one]); }
void eta_driver_test_attach(eta_shm *s) { M->lent = s; M->etad = ETAD_THERE; mac_tick(M); }
/* what the driver takes a description for: it is asked for that, when all are on offer */
int eta_driver_test_phys_of(const AudioStreamBasicDescription *d)
{
    static eta_shm s;
    mac kept = *M;
    uint64_t (*clock)(void) = eta_driver_clock;
    AudioServerPlugInDriverRef other = ours_new();
    if (!which_one) return -2;
    eta_driver_clock = NULL;
    mac_begin(M, other, which_one);
    memset(&s, 0, sizeof s);
    s.magic = ETA_SHM_MAGIC; s.layout_version = ETA_SHM_LAYOUT_VERSION; s.ring_bytes = ETA_SHM_RING_BYTES;
    s.n_formats = 5;
    for (int i = 0; i < 5; i++) s.formats[i] = (eta_shm_format){ .phys = (uint8_t)i, .rate = (uint32_t)d->mSampleRate };
    atomic_store(&s.caps_generation, 1);
    (*other)->Initialize(other, M->host);
    eta_driver_test_attach(&s);
    eta_driver_test_tick();
    AudioObjectPropertyAddress a = { kAudioStreamPropertyPhysicalFormat, 0, 0 };
    int r = (*other)->SetPropertyData(other, 3, 0, &a, 0, NULL, sizeof *d, d) ? -1 : (int)s.phys;
    *M = kept;
    eta_driver_clock = clock;
    return r;
}
void rig_281(void)
{
    the_seed = 0; doing = "2.8.1's test_driver.c";
    which_one = 1;
    M = &macs[1];
    mac_timebase = (mach_timebase_info_data_t){ 125, 3 };
    under_test = ours_new();
    mac_begin(M, under_test, 1);
    if (driver_281_main()) differ("it failed");
    eta_driver_clock = NULL;
    if (trapped && trapped()) differ("it trapped");
}
