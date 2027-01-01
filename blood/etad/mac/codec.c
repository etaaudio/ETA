/* AudioToolbox for songs that eta.decode doesn't take: ALAC, CAF, MP3, AAC, float. SPDX-License-Identifier: MIT */
#include <AudioToolbox/AudioToolbox.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MOST = 16 };

typedef struct {
    uint8_t *ram;
    size_t size;
    AudioFileID af;
    ExtAudioFileRef ext;
    uint32_t bpf;
} slot;

static slot slots[MOST];
static char why[128];

static OSStatus cb_read(void *ctx, SInt64 pos, UInt32 n, void *buf, UInt32 *got)
{
    slot *d = ctx;
    size_t k = pos < 0 || (size_t)pos >= d->size ? 0 : d->size - (size_t)pos < n ? d->size - (size_t)pos : n;
    if (k) memcpy(buf, d->ram + pos, k);
    *got = (UInt32)k;
    return noErr;
}

static SInt64 cb_size(void *ctx) { return (SInt64)((slot *)ctx)->size; }

static uint32_t source_bits(const AudioStreamBasicDescription *f)
{
    switch (f->mFormatID) {
    case kAudioFormatLinearPCM:
        if (f->mFormatFlags & kAudioFormatFlagIsFloat) return 0;
        return f->mBitsPerChannel;
    case kAudioFormatAppleLossless:
    case kAudioFormatFLAC:
        switch (f->mFormatFlags) {
        case kAppleLosslessFormatFlag_16BitSourceData: return 16;
        case kAppleLosslessFormatFlag_20BitSourceData: return 24;
        case kAppleLosslessFormatFlag_24BitSourceData: return 24;
        case kAppleLosslessFormatFlag_32BitSourceData: return 32;
        default: return 0;
        }
    default:
        return 0;
    }
}

static void close_slot(slot *d)
{
    if (d->ext) ExtAudioFileDispose(d->ext);
    if (d->af) AudioFileClose(d->af);
    free(d->ram);
    memset(d, 0, sizeof *d);
}

int etad_at_open(const uint8_t *ram, size_t size, uint32_t *phys, uint32_t *rate, uint64_t *frames, int *exact, int *lossy)
{
    *why = 0;
    int at = -1;
    for (int i = 0; i < MOST; i++) if (!slots[i].ram) { at = i; break; }
    if (at < 0) { snprintf(why, sizeof why, "too many songs open"); return -1; }
    slot *d = &slots[at];
    d->ram = malloc(size);
    if (!d->ram) { snprintf(why, sizeof why, "out of memory"); return -1; }
    memcpy(d->ram, ram, size);
    d->size = size;
    AudioStreamBasicDescription f = { 0 };
    UInt32 sz = sizeof f;
    SInt64 n = 0;
    UInt32 nsz = sizeof n;
    if (AudioFileOpenWithCallbacks(d, cb_read, NULL, cb_size, NULL, 0, &d->af)) {
        snprintf(why, sizeof why, "not an audio file macOS can read");
        close_slot(d);
        return -1;
    }
    if (ExtAudioFileWrapAudioFileID(d->af, false, &d->ext) ||
        ExtAudioFileGetProperty(d->ext, kExtAudioFileProperty_FileDataFormat, &sz, &f) ||
        ExtAudioFileGetProperty(d->ext, kExtAudioFileProperty_FileLengthFrames, &nsz, &n)) {
        snprintf(why, sizeof why, "can't read the file's format");
        close_slot(d);
        return -1;
    }
    uint32_t bits = source_bits(&f);
    *exact = bits != 0;
    *lossy = f.mFormatID != kAudioFormatLinearPCM && f.mFormatID != kAudioFormatAppleLossless && f.mFormatID != kAudioFormatFLAC;
    if (!bits) bits = 24;
    if (f.mChannelsPerFrame != 1 && f.mChannelsPerFrame != 2) {
        snprintf(why, sizeof why, "more than two channels");
        close_slot(d);
        return -1;
    }
    if (bits != 16 && bits != 24 && bits != 32) {
        snprintf(why, sizeof why, "unusual bit depth");
        close_slot(d);
        return -1;
    }
    *phys = bits == 16 ? 0 : bits == 24 ? 1 : 3;
    *rate = (uint32_t)f.mSampleRate;
    *frames = n > 0 ? (uint64_t)n : 0;
    d->bpf = 2 * bits / 8;
    AudioStreamBasicDescription c = {
        .mSampleRate = f.mSampleRate, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
        .mBytesPerPacket = d->bpf, .mFramesPerPacket = 1, .mBytesPerFrame = d->bpf,
        .mChannelsPerFrame = 2, .mBitsPerChannel = bits,
    };
    if (ExtAudioFileSetProperty(d->ext, kExtAudioFileProperty_ClientDataFormat, sizeof c, &c)) {
        snprintf(why, sizeof why, "can't decode it to integer PCM");
        close_slot(d);
        return -1;
    }
    if (f.mChannelsPerFrame == 1) {
        AudioConverterRef conv = NULL;
        UInt32 csz = sizeof conv;
        SInt32 both[2] = { 0, 0 };
        CFArrayRef none = NULL;
        if (ExtAudioFileGetProperty(d->ext, kExtAudioFileProperty_AudioConverter, &csz, &conv) || !conv ||
            AudioConverterSetProperty(conv, kAudioConverterChannelMap, sizeof both, both) ||
            ExtAudioFileSetProperty(d->ext, kExtAudioFileProperty_ConverterConfig, sizeof none, &none)) {
            snprintf(why, sizeof why, "can't play its one channel on both sides");
            close_slot(d);
            return -1;
        }
    }
    return at;
}

uint32_t etad_at_read(int h, uint8_t *out, uint32_t frames)
{
    if (h < 0 || h >= MOST || !slots[h].ext) return 0;
    slot *d = &slots[h];
    uint32_t done = 0;
    while (done < frames) {
        AudioBufferList bl = { 1, { { 2, (frames - done) * d->bpf, out + (size_t)done * d->bpf } } };
        UInt32 n = frames - done;
        if (ExtAudioFileRead(d->ext, &n, &bl) || !n) break;
        done += n;
    }
    return done;
}

int etad_at_seek(int h, uint64_t frame)
{
    if (h < 0 || h >= MOST || !slots[h].ext) return -1;
    return ExtAudioFileSeek(slots[h].ext, (SInt64)frame) ? -1 : 0;
}

void etad_at_close(int h)
{
    if (h >= 0 && h < MOST) close_slot(&slots[h]);
}

const char *etad_at_why(void) { return why; }
