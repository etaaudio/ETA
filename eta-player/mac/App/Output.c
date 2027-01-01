/* Music on this Mac's own outputs, bit-perfect: ETA Player takes the device for itself (Core Audio's hog mode), past macOS's mixer, and gives it each song's own
 * rate and depth. A song the device can't play is skipped, or, if the user wants it, converted (windows/convert.h).
 * It happens in a second ETA Player (`--play-here <uid>`): a driver that hangs takes that one with it, not the window. The queue is eta-send's player.c.
 * windows/output.c is its counterpart. SPDX-License-Identifier: MIT */
#include "Output.h"
#include "Pick.h"
#include "../../windows/convert.h"
#include "player.h"
#include <CoreAudio/CoreAudio.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

_Atomic bool out_exact = true;   /* OutputFiles.c sets it */

static pthread_mutex_t turn = PTHREAD_MUTEX_INITIALIZER;   /* player_want and the player_read after it, with no command in between: the song could have another format by then */
static char dev_uid[400], dev[400];   /* the device, and its name */
static char trouble[600];
static uint64_t trouble_at;
static _Atomic uint64_t beat;   /* the device or its driver came back from its last call */
static _Atomic bool quit, done;
static _Atomic bool freed;     /* the user pressed Stop: other programs may have the device at once, not after the seconds that a pause has */
static _Atomic bool floats;     /* the device takes only float, as a Mac's own speakers do: what they make of it nobody says, so the window doesn't speak of bit-perfect */
static _Atomic float volume = -1;   /* the device's own, 0 to 1; -1: it has none */

static struct {
    eta_phys p;
    uint32_t rate;
    int32_t lead;               /* frames of silence first: many DACs are mute while they find a new rate */
    uint32_t tail;              /* frames between the player and the DAC */
    _Atomic uint64_t silent;    /* frames since the music ended */
    _Atomic bool other;         /* the song due has another format */
    uint8_t mark;
    eta_phys q;                 /* what the device gets: the song's own (p, rate), or what C makes of it */
    uint32_t out, only;
    int order;
    bool undithered;
} S;
static conv C;                  /* C.h: it converts */
static _Atomic bool convert;   /* the user wants to hear what the device can't take as it is, */
static _Atomic int loud = 100;   /* and at this volume */
static _Atomic uint32_t only;   /* the user's sample rate: nothing else is asked of the device. A screen may say that it takes 44.1 kHz too, and then is silent: nothing tells, so the window starts it with 48000. 0: the song's own, if it can be */
static bool barred(uint32_t rate) { return only && !conv_is_dsd(only) && rate != only; }
static _Atomic int modulator;   /* how DSD is made: BAE_SDM_STANDARD or BAE_SDM_PRECISION */
static _Atomic bool undithered;   /* Dither is off: a lossy song (lossy.h) plays as any other */
static bool lossy_song(eta_phys p) { return p == ETA_PHYS_S24_4 && !undithered; }
static _Atomic bool fed;        /* crossfeed, */
static eta_feed cross;        /* like this; `turn` guards it */
static _Atomic int filter;      /* the ETA Filter's switch: FILTER_AUTO, FILTER_ON or FILTER_OFF */
static _Atomic uint32_t to_rate, to_dsd; static _Atomic int to_bits;   /* for the window; 0: nothing is converted */
static _Atomic bool whole;     /* C.whole: at full volume it is as it was */


/* The song on its way from the feeder to the device's callback, which must never wait for a file or a lock. */
static struct {
    uint8_t *b;
    uint32_t frames;
    _Atomic uint64_t in, out;   /* frames put in and taken out */
    _Atomic bool stop;
} R;

static uint64_t now_ms(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000; }   /* stands still while the Mac sleeps */
static void rest(int ms) { usleep((useconds_t)ms * 1000); }

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list a;
    pthread_mutex_lock(&turn);
    va_start(a, fmt);
    vsnprintf(trouble, sizeof trouble, fmt, a);
    va_end(a);
    for (char *c = trouble; *c; c++) if (*c == '"') *c = '\''; else if (*c == '\\') *c = '/'; else if ((unsigned char)*c < 32) *c = ' ';   /* it goes into JSON */
    trouble_at = now_ms() + 1;
    pthread_mutex_unlock(&turn);
}
static void command(const char *cmd, char *reply, size_t cap)
{
    pthread_mutex_lock(&turn);
    player_command(cmd, &(player_who){ 0 }, reply, cap);
    pthread_mutex_unlock(&turn);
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
static uint32_t no_dop;        /* the lowest rate at which the device refused DoP; 0: none yet */
static _Atomic bool by_dop;    /* the user says that the device knows DoP */
/* DSD as DoP at this rate: only when the user chose it, as no device says whether it knows DoP. false: as PCM, which is then converted like any other song. */
static bool goes_dop(uint32_t rate) { return (by_dop || conv_is_dsd(only)) && (!convert || !((no_dop && rate >= no_dop) || turned() || barred(rate))); }
static bool altered(eta_phys p) { return turned() || (convert && (fed || conv_is_dsd(only) || lossy_song(p) || filter_runs(filter))); }   /* a lossy song gets dither */
/* The song due is DSD in 24 bits, and what plays is converted: a stream ends there. */
static bool dop_due(void) { return C.h && S.p == ETA_PHYS_S24_3 && S.rate >= 176400 && is_dop(); }
static uint32_t song_in(uint8_t *b, uint32_t n)   /* as the song has them */
{
    eta_phys p;
    uint32_t r, k = 0;
    pthread_mutex_lock(&turn);
    C.cross.on = fed; C.cross.feed = cross;
    C.filter.on = filter_runs(filter);
    if (player_want(&p, &r) && p == S.p && r == S.rate && !dop_due()) { k = player_read(b, n); if (dop_due()) k = conv_before_dop(b, k); }
    S.other = player_want(&p, &r) && (p != S.p || r != S.rate || dop_due());
    pthread_mutex_unlock(&turn);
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
/* The stream can end: the next song needs another one, or Stop was pressed, and this one is played, or nothing came for 5 s, and other programs may have the device. */
static bool over(void) { return quit || S.only != only || (C.h && S.p == ETA_PHYS_S24_4 && S.undithered != undithered) || (C.dsd && S.order != modulator) || (C.h ? !convert : S.mark || S.p == ETA_PHYS_DSD32 ? turned() : altered(S.p)) || ((S.other || freed) && S.silent > S.tail) || S.silent > 5ull * S.out; }
static uint32_t in_filter(void) { return C.h ? (uint32_t)((uint64_t)C.taps * S.out / S.rate) + 1 : 0; }   /* what the converter still holds of a song that ended */
static void shows(void) { to_rate = C.h ? S.out : 0; to_bits = C.h ? song_bits(S.q) : 0; to_dsd = C.dsd ? conv_dsd_name(S.out) : 0; whole = C.whole; }
static bool filtered(void) { return to_rate && filter_runs(filter); }
static bool changed(void) { return to_rate && !(whole && loud == 100 && !fed && !filtered()); }

/* ---- from the feeder to the device ---- */

static bool ring_open(void)   /* a fifth of a second: a pause is heard that late */
{
    R.frames = S.out / 5;
    R.in = R.out = 0;
    R.stop = false;
    return (R.b = malloc((size_t)R.frames * frame_bytes(S.q))) != NULL;
}
static bool feed(void)   /* one piece. false: it is full */
{
    uint64_t in = R.in;
    uint32_t free_ = R.frames - (uint32_t)(in - R.out), at = (uint32_t)(in % R.frames), n = R.frames / 16;
    if (free_ < n) return false;
    if (n > R.frames - at) n = R.frames - at;
    fill_in(R.b + (size_t)at * frame_bytes(S.q), n);
    R.in = in + n;
    return true;
}
static void *feeder(void *arg)
{
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    while (!R.stop) if (!feed()) rest(3);
    return arg;
}
/* Up to n frames for the device, in the form it wants. How many there were. */
static uint32_t take(long type, uint8_t *to, uint32_t stride, uint32_t size, uint32_t n)
{
    uint64_t out = R.out, there = R.in - out;
    uint32_t did = 0;
    if (n > there) n = (uint32_t)there;
    while (did < n) {
        uint32_t at = (uint32_t)((out + did) % R.frames), k = n - did < R.frames - at ? n - did : R.frames - at;
        put_frames(type, S.q, R.b + (size_t)at * frame_bytes(S.q), to + (size_t)did * stride, stride, size, k);
        did += k;
    }
    R.out = out + did;
    return did;
}

/* ---- Core Audio ---- */

#define AT(sel, scope) (&(AudioObjectPropertyAddress){ sel, scope, kAudioObjectPropertyElementMain })
#define ALL kAudioObjectPropertyScopeGlobal
#define OUTWARD kAudioObjectPropertyScopeOutput
static OSStatus get(AudioObjectID o, const AudioObjectPropertyAddress *a, void *v, UInt32 size) { return AudioObjectGetPropertyData(o, a, 0, NULL, &size, v); }
static OSStatus set(AudioObjectID o, const AudioObjectPropertyAddress *a, const void *v, UInt32 size) { return AudioObjectSetPropertyData(o, a, 0, NULL, size, v); }
static void *get_all(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 *size)   /* free() it */
{
    void *v = NULL;
    *size = 0;
    if (AudioObjectGetPropertyDataSize(o, a, 0, NULL, size) || !*size || !(v = malloc(*size)) || AudioObjectGetPropertyData(o, a, 0, NULL, size, v)) { free(v); *size = 0; return NULL; }
    return v;
}
static AudioObjectID find_device(void)
{
    AudioObjectID d = kAudioObjectUnknown;
    UInt32 size = sizeof d;
    CFStringRef uid = CFStringCreateWithCString(NULL, dev_uid, kCFStringEncodingUTF8), name = NULL;
    if (!uid) return d;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, AT(kAudioHardwarePropertyTranslateUIDToDevice, ALL), sizeof uid, &uid, &size, &d)) d = kAudioObjectUnknown;
    CFRelease(uid);
    if (d != kAudioObjectUnknown && !get(d, AT(kAudioObjectPropertyName, ALL), &name, sizeof name) && name) { CFStringGetCString(name, dev, sizeof dev, kCFStringEncodingUTF8); CFRelease(name); }
    return d;
}
static phys_form form_of(const AudioStreamBasicDescription *f, double min, double max)
{
    int ch = (int)f->mChannelsPerFrame;
    return (phys_form){ min, max, f->mFormatID == kAudioFormatLinearPCM && !(f->mFormatFlags & kAudioFormatFlagIsNonInterleaved) ? ch : 0, (int)f->mBitsPerChannel, ch ? (int)f->mBytesPerFrame / ch : 0,
        f->mFormatFlags & kAudioFormatFlagIsFloat, !(f->mFormatFlags & kAudioFormatFlagIsNonMixable), f->mFormatFlags & kAudioFormatFlagIsBigEndian, f->mFormatFlags & kAudioFormatFlagIsAlignedHigh };
}

/* The device while it is ours: kept from song to song, given back in the format it had. */
static struct {
    AudioObjectID d, stream;
    AudioStreamBasicDescription was;
    bool hog, changed;
    UInt32 buf;                 /* the stream's place among the device's buffers */
    long type;                  /* what the callback writes */
    uint32_t stride, size;
} D;

static void give_back(void)
{
    pid_t none = -1;
    if (D.changed) set(D.stream, AT(kAudioStreamPropertyPhysicalFormat, ALL), &D.was, sizeof D.was);
    if (D.hog) set(D.d, AT(kAudioDevicePropertyHogMode, ALL), &none, sizeof none);
    memset(&D, 0, sizeof D);
    volume = -1;
}
/* false: said why. */
static bool take_device(void)
{
    AudioObjectID d = find_device();
    if (d == kAudioObjectUnknown) { FAIL("%s isn't connected.", dev); return false; }
    if (D.hog && D.d == d) return true;
    give_back();
    D.d = d;
    pid_t who = -1, me = getpid();
    if (!get(d, AT(kAudioDevicePropertyHogMode, ALL), &who, sizeof who) && who != -1 && who != me) { FAIL("Another app is using %s. Close it, then press play.", dev); return false; }
    who = me;
    if (set(d, AT(kAudioDevicePropertyHogMode, ALL), &who, sizeof who) || get(d, AT(kAudioDevicePropertyHogMode, ALL), &who, sizeof who) || who != me) {
        FAIL("macOS doesn't let ETA Player take full control of %s. Choose another device under Play To.", dev);
        return false;
    }
    D.hog = true;
    UInt32 size;
    AudioObjectID *s = get_all(d, AT(kAudioDevicePropertyStreams, OUTWARD), &size);
    for (UInt32 i = 0; s && !D.stream && i < size / sizeof *s; i++) {
        AudioStreamBasicDescription f;
        if (!get(s[i], AT(kAudioStreamPropertyPhysicalFormat, ALL), &f, sizeof f) && f.mChannelsPerFrame >= 2) { D.stream = s[i]; D.buf = i; D.was = f; }
    }
    free(s);
    if (!D.stream) { FAIL("%s has no stereo output.", dev); give_back(); return false; }
    return true;
}
static void read_volume(void)
{
    Float32 v = -1;
    AudioObjectPropertyAddress left = { kAudioDevicePropertyVolumeScalar, OUTWARD, 1 };
    if (get(D.d, AT(kAudioDevicePropertyVolumeScalar, OUTWARD), &v, sizeof v) && get(D.d, &left, &v, sizeof v)) v = -1;
    volume = v;
}
/* The song's format on the device, or the one it is converted to. false: it doesn't take it. */
static bool set_format(void)
{
    UInt32 size;
    AudioStreamRangedDescription *all = get_all(D.stream, AT(kAudioStreamPropertyAvailablePhysicalFormats, ALL), &size);
    int n = all ? (int)(size / sizeof *all) : 0, i;
    phys_form *f = calloc((size_t)n + 1, sizeof *f);
    for (i = 0; f && i < n; i++) {
        AudioValueRange r = all[i].mSampleRateRange;
        double one = all[i].mFormat.mSampleRate;
        f[i] = form_of(&all[i].mFormat, one > 0 ? one : r.mMinimum, one > 0 ? one : r.mMaximum);
    }
    i = f ? pick_phys(f, n, S.q, S.out) : -1;
    AudioStreamBasicDescription want = { 0 }, now = { 0 };
    if (i >= 0) { want = all[i].mFormat; want.mSampleRate = S.out; }
    free(f); free(all);
    if (i < 0) return false;
    floats = want.mFormatFlags & kAudioFormatFlagIsFloat;
    get(D.stream, AT(kAudioStreamPropertyPhysicalFormat, ALL), &now, sizeof now);
    D.changed = true;
    if (memcmp(&now, &want, sizeof now) && set(D.stream, AT(kAudioStreamPropertyPhysicalFormat, ALL), &want, sizeof want)) return false;
    Float64 rate = 0;
    for (int t = 0; t < 150; t++) {   /* it changes when the device is ready, up to seconds later */
        beat = now_ms();
        if (!get(D.stream, AT(kAudioStreamPropertyPhysicalFormat, ALL), &now, sizeof now) && !get(D.d, AT(kAudioDevicePropertyNominalSampleRate, ALL), &rate, sizeof rate) &&
            now.mSampleRate == S.out && rate == S.out && now.mBitsPerChannel == want.mBitsPerChannel) break;
        rate = 0;
        if (quit) return true;
        rest(20);
    }
    if (rate != S.out) return false;
    AudioStreamBasicDescription v;   /* what the callback writes: the same for a format that can't be mixed, else float */
    if (get(D.stream, AT(kAudioStreamPropertyVirtualFormat, ALL), &v, sizeof v)) return false;
    phys_form w = form_of(&v, 0, 0);
    D.type = wire_type(w);
    D.stride = v.mBytesPerFrame;
    D.size = (uint32_t)w.bytes;
    return w.channels >= 2 && v.mSampleRate == S.out && asio_bits(D.type) >= song_bits(S.q);
}
static OSStatus callback(AudioObjectID d, const AudioTimeStamp *now, const AudioBufferList *in, const AudioTimeStamp *in_at, AudioBufferList *out, const AudioTimeStamp *at, void *ctx)
{
    (void)d; (void)now; (void)in; (void)in_at; (void)at; (void)ctx;
    beat = now_ms();
    if (D.buf >= out->mNumberBuffers || !out->mBuffers[D.buf].mData) return noErr;
    AudioBuffer *b = &out->mBuffers[D.buf];
    uint32_t n = b->mDataByteSize / D.stride;
    memset(b->mData, 0, b->mDataByteSize);
    take(D.type, b->mData, D.stride, D.size, n);
    return noErr;
}
/* Its inputs stay off: macOS would ask for the microphone. */
static void only_output(AudioDeviceIOProcID io)
{
    UInt32 size;
    void *in = get_all(D.d, AT(kAudioDevicePropertyStreams, kAudioObjectPropertyScopeInput), &size);
    UInt32 n = in ? size / (UInt32)sizeof(AudioObjectID) : 0;
    free(in);
    if (!n) return;
    size = (UInt32)(offsetof(AudioHardwareIOProcStreamUsage, mStreamIsOn) + n * sizeof(UInt32));
    AudioHardwareIOProcStreamUsage *u = calloc(1, size > sizeof *u ? size : sizeof *u);
    if (!u) return;
    u->mIOProc = (void *)io;
    u->mNumberStreams = n;
    set(D.d, AT(kAudioDevicePropertyIOProcStreamUsage, kAudioObjectPropertyScopeInput), u, size);
    free(u);
}
/* Plays until over() or a failure. false: the device doesn't take this format. */
static bool play(void)
{
    if (!take_device()) return true;
    if (!set_format()) return quit;
    if (quit || freed) return true;
    UInt32 late = 0, buffer = 0, safe = 0, in_stream = 0;
    get(D.d, AT(kAudioDevicePropertyLatency, OUTWARD), &late, sizeof late);
    get(D.d, AT(kAudioDevicePropertyBufferFrameSize, ALL), &buffer, sizeof buffer);
    get(D.d, AT(kAudioDevicePropertySafetyOffset, OUTWARD), &safe, sizeof safe);
    get(D.stream, AT(kAudioStreamPropertyLatency, ALL), &in_stream, sizeof in_stream);
    AudioDeviceIOProcID io = NULL;
    pthread_t t;
    if (!ring_open()) { FAIL("There isn't enough memory to play this song."); return true; }
    S.tail = R.frames + late + 2 * buffer + safe + in_stream + in_filter();
    while (feed()) {}
    if (pthread_create(&t, NULL, feeder, NULL)) { free(R.b); FAIL("ETA Player couldn't start playing. Quit ETA Player, then open it again."); return true; }
    OSStatus e = AudioDeviceCreateIOProcID(D.d, callback, NULL, &io);
    if (!e) { only_output(io); beat = now_ms(); e = AudioDeviceStart(D.d, io); }
    if (e && convert && !S.mark && !only) only = 48000;   /* it said that it takes this rate, and doesn't start: once more with the one that nearly all take. Until another output is chosen or the window closes */
    else if (e == kAudioHardwareNotRunningError) FAIL("%s didn't start. Turn it off and on, or unplug it and plug it in again. Then press play.", dev);
    else if (e) FAIL("%s doesn't work (macOS error %d).", dev, (int)e);
    else { pthread_mutex_lock(&turn); shows(); pthread_mutex_unlock(&turn); }   /* what was said about a skipped song stays: the window asks once a second */
    for (int k = 0; !e && !over(); k++) {
        if (k % 25 == 0) {
            UInt32 alive = 0;
            Float64 rate = 0;
            if (get(D.d, AT(kAudioDevicePropertyDeviceIsAlive, ALL), &alive, sizeof alive) || !alive) { FAIL("%s isn't connected.", dev); break; }
            if (!get(D.d, AT(kAudioDevicePropertyNominalSampleRate, ALL), &rate, sizeof rate) && rate != S.out) { FAIL("Another app changed the sample rate of %s. Press play to continue.", dev); break; }
            read_volume();
        }
        rest(20);
    }
    if (io) { AudioDeviceStop(D.d, io); AudioDeviceDestroyIOProcID(D.d, io); }
    beat = now_ms();
    R.stop = true;
    pthread_join(t, NULL);
    free(R.b);
    R.b = NULL;
    return true;
}

/* The song in another form, the nearest that the device takes. false: it takes none of them. */
static bool converted(eta_phys p, uint32_t rate)
{
    static struct { eta_phys p, q; uint32_t rate, out, only; bool dsd, undithered; } last;   /* what worked is tried first */
    if (last.only != only || last.undithered != undithered) last.rate = 0;
    last.only = only; last.undithered = undithered;
    for (int i = last.rate == rate && last.p == p ? -1 : 0; !quit; i++) {
        eta_phys q = last.q;
        uint32_t out = last.out;
        bool dsd = last.dsd;
        if (i >= 0 && !conv_try_as(only, rate, lossy_song(p), i, &q, &out, &dsd)) return false;
        if (barred(out)) continue;
        if (!begin_as(p, rate, q, out, dsd) || !play()) continue;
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
    snprintf(t, sizeof t, "{\"to_rate\":%u,\"to_bits\":%d,\"loud\":%d,\"to_dsd\":%u,\"crossfeed\":%s,\"filter\":%s,\"filter_installed\":%s,\"plain\":%s,", changed() ? (unsigned)to_rate : 0, (int)to_bits, to_rate ? (int)loud : 100, (unsigned)to_dsd, to_rate && fed ? "true" : "false", filtered() ? "true" : "false", eta_filter_installed() ? "true" : "false", floats ? "true" : "false");
    return t;
}
static void *answers(void *arg)
{
    enum { MOST = 1 << 20 };   /* `play files` with 200 long paths */
    static char line[MOST], r[8192], j[4096];
    size_t n = 0;
    ssize_t k;
    while (n < MOST - 1 && (k = read(0, line + n, MOST - 1 - n)) > 0) {
        n += (size_t)k;
        if (line[n - 1] != '\n') continue;
        line[n - 1] = 0;
        n = 0;
        if (!strcmp(line, "status")) {
            pthread_mutex_lock(&turn);
            player_json(j, sizeof j);
            snprintf(r, sizeof r - 1, "{\"ok\":true,\"stuck\":%s,\"trouble\":\"%s\",\"trouble_at\":%llu,\"volume\":%.3f,\"exact\":%s,\"player\":%s%s}", now_ms() > beat + 15000 ? "true" : "false",
                     trouble, trouble[0] ? (unsigned long long)trouble_at : 0ull, (double)volume, out_exact && !floats && !changed() && !strstr(j, "\"bit_perfect\":false") ? "true" : "false", with_form(j), j[0] == '{' ? j + 1 : j);
            pthread_mutex_unlock(&turn);
        } else if (!strncmp(line, "play convert ", 13)) {
            bool on = !strcmp(line + 13, "on");
            if (!on && turned()) {   /* it would be at full volume at once */
                command("play pause", r, sizeof r - 1);
                if (strstr(r, "\"ok\":true")) say("Paused: with Convert When Needed off, music plays at full volume. Turn your amplifier down, then press play.");
            }
            convert = on;
            player_dsd_changed();
            strcpy(r, "{\"ok\":true}");
        } else if (!strncmp(line, "play volume ", 12)) { int v = atoi(line + 12); v = v < 0 ? 0 : v > 100 ? 100 : v; if ((v < 100) != (loud < 100)) player_dsd_changed(); loud = v; strcpy(r, "{\"ok\":true}"); }
        else if (!strncmp(line, "play only ", 10)) { only = (uint32_t)atoi(line + 10); player_dsd_changed(); strcpy(r, "{\"ok\":true}"); }
        else if (!strncmp(line, "play dsd ", 9)) { by_dop = !strcmp(line + 9, "dop"); player_dsd_changed(); strcpy(r, "{\"ok\":true}"); }   /* else auto. From the next song */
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
            pthread_mutex_lock(&turn);
            if (on) cross = f;
            fed = on;
            pthread_mutex_unlock(&turn);
            strcpy(r, known ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"crossfeed: off, or dB, Hz and microseconds\"}");
        }
        else {
            if (!strncmp(line, "play files ", 11)) freed = false;   /* played again before it was given back: it stays */
            command(line, r, sizeof r - 1);
            if (!strcmp(line, "play stop")) freed = true;
        }
        strcat(r, "\n");
        if (write(1, r, strlen(r)) < 0) break;
    }
    quit = true;   /* the window is closed, or has another output */
    for (int i = 0; i < 100 && !done; i++) rest(10);
    alarm(1);
    if (!done) give_back();   /* the driver hangs. Without this the whole Mac would stay with this song's rate there */
    _exit(0);
    return arg;
}

bool out_filter_there(int said) { return eta_filter_there(said); }

int out_process(const char *uid)
{
    CFRunLoopRef none = NULL;
    pthread_t t;
    signal(SIGPIPE, SIG_IGN);
    snprintf(dev_uid, sizeof dev_uid, "%s", uid);
    snprintf(dev, sizeof dev, "The output");
    set(kAudioObjectSystemObject, AT(kAudioHardwarePropertyRunLoop, ALL), &none, sizeof none);   /* Core Audio's news come on a thread of its own */
    beat = now_ms();
    player_init();
    eta_filter_load(NULL, NULL);   /* the ETA Filter add-on, if it is there and from ETA */
    if (pthread_create(&t, NULL, answers, NULL)) return 1;
    for (int idle = 0; !quit;) {
        eta_phys p, p2;
        uint32_t r, r2;
        beat = now_ms();
        if (atomic_exchange(&freed, false)) give_back();
        pthread_mutex_lock(&turn);
        bool due = player_want(&p, &r), no_way = false;
        if (player_take_started()) trouble[0] = 0;
        if (due && p == ETA_PHYS_DSD32) {   /* Core Audio has no DSD */
            if (goes_dop(2 * r)) player_dop();
            else if (!convert || !dsd_pcm(r) || !player_pcm(ETA_PHYS_S24_3, dsd_pcm(r), true)) { player_unplayable("DSD that can't be converted"); no_way = true; }
            due = player_want(&p, &r);
            if (due && p == ETA_PHYS_DSD32) due = false;   /* the next song, meanwhile: from the start */
        }
        pthread_mutex_unlock(&turn);
        if (no_way) say("%s", convert ? "ETA Player couldn't convert this DSD song. It was skipped." : "This DSD song was skipped. To play it, turn on Convert When Needed under Play To, or choose DoP if your DAC supports it.");
        if (!due) { if (++idle == 50) give_back(); rest(20); continue; }   /* the next song may still be on its way from the disk */
        idle = 0;
        bool dop = is_dop(), full = dop ? !turned() : !altered(p), by_c = convert && !dop;
        if (by_c && song_bits(p) <= 24 && converted(p, r)) continue;   /* also what the device takes as it is, which stays so at full volume: then the volume turns without a gap */
        if (full && !barred(r) && !(by_c && song_bits(p) <= 24)) { begin(p, r); if (play()) continue; }
        if (by_c && song_bits(p) > 24 && converted(p, r)) continue;
        if (dop && convert && dsd_pcm(r / 2)) {   /* once more, as PCM */
            if (full && !barred(r) && (!no_dop || r < no_dop)) no_dop = r;
            pthread_mutex_lock(&turn);
            if (player_want(&p2, &r2) && p2 == p && r2 == r) player_dsd_anew();
            pthread_mutex_unlock(&turn);
            continue;
        }
        char why[500];
        if (dop && !full) snprintf(why, sizeof why, "DSD can't be turned down. It plays with the volume at 100 %%");
        else if (dop) snprintf(why, sizeof why, "%s can't play DSD%u (DoP: 24-bit / %g kHz)", dev, r / 2 * 32 / 44100, r / 1000.0);
        else if (barred(r) && !convert) snprintf(why, sizeof why, "%s can only play %g kHz now", dev, only / 1000.0);
        else snprintf(why, sizeof why, "%s can't play %d-bit / %g kHz in stereo", dev, song_bits(p), r / 1000.0);
        pthread_mutex_lock(&turn);
        bool still = player_want(&p2, &r2) && p2 == p && r2 == r;   /* else the user went on meanwhile */
        if (still) player_unplayable(why);
        pthread_mutex_unlock(&turn);
        if (still) say("%s. The song was skipped.%s", why, dop ? "" : convert ? " ETA Player couldn't convert it either." : " To play it, turn on Convert When Needed under Play To.");
    }
    give_back();
    done = true;
    pthread_join(t, NULL);
    return 0;
}
