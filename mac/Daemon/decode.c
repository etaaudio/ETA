/* Lossless audio files for `eta play`, decoded with macOS's own AudioToolbox.
 * SPDX-License-Identifier: MIT
 *
 * WAV, AIFF/AIFC, CAF, FLAC and ALAC (Apple Lossless) come out as integer PCM at
 * the file's own bit depth and rate: the original samples, exactly. DSD files (DSF and
 * uncompressed DFF) are read by common/eta_decode.c, shared with the Linux and Windows
 * players, and come out as native DSD words (ETA_SHM_PHYS_DSD32): the file's bits,
 * exactly, at the DSD rate / 32. Lossy files
 * (MP3, AAC) and float files are refused, since nothing about them can be bit-perfect
 * to an integer DAC. The file is read through the descriptor `eta` handed over:
 * etad runs as _eta and can't open the user's files by path. The whole file is read
 * into RAM first (ram_load), so playback never waits on the disk.
 * ponytail: the file's own bytes in RAM, not decoded PCM: a third of the memory, and
 * decoding from RAM costs ~1% of a core. */
#include "etad.h"
#include "eta_decode.h"
#include <AudioToolbox/AudioToolbox.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

struct dec {
    uint8_t *ram;
    size_t size;
    AudioFileID af;
    ExtAudioFileRef ext;
    uint32_t bpf;
    eta_dec *dsd;            /* DSF and DFF: common/eta_decode.c */
};

static OSStatus cb_read(void *ctx, SInt64 pos, UInt32 n, void *buf, UInt32 *got)
{
    dec *d = ctx;
    size_t k = pos < 0 || (size_t)pos >= d->size ? 0 : d->size - (size_t)pos < n ? d->size - (size_t)pos : n;
    if (k) memcpy(buf, d->ram + pos, k);
    *got = (UInt32)k;
    return noErr;
}

static SInt64 cb_size(void *ctx) { return (SInt64)((dec *)ctx)->size; }

uint8_t *ram_load(int fd, size_t *size)
{
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_size <= 0) return NULL;
    uint8_t *b = malloc((size_t)st.st_size);
    size_t got = 0;
    ssize_t r = 1;
    while (b && got < (size_t)st.st_size && (r = pread(fd, b + got, (size_t)st.st_size - got, (off_t)got)) > 0) got += (size_t)r;
    if (!b || got < (size_t)st.st_size) { free(b); return NULL; }
    *size = got;
    return b;
}

/* The bit depth of the source samples, or 0 for lossy or float. */
static uint32_t source_bits(const AudioStreamBasicDescription *f)
{
    switch (f->mFormatID) {
    case kAudioFormatLinearPCM:
        if (f->mFormatFlags & kAudioFormatFlagIsFloat) return 0;
        return f->mBitsPerChannel;
    case kAudioFormatAppleLossless:
    case kAudioFormatFLAC:   /* both carry the source depth in the flags */
        switch (f->mFormatFlags) {
        case kAppleLosslessFormatFlag_16BitSourceData: return 16;
        case kAppleLosslessFormatFlag_20BitSourceData: return 24;   /* 20-bit fits a 24-bit container exactly */
        case kAppleLosslessFormatFlag_24BitSourceData: return 24;
        case kAppleLosslessFormatFlag_32BitSourceData: return 32;
        default: return 0;
        }
    default:
        return 0;
    }
}

dec *dec_open(int fd, uint32_t *phys, uint32_t *rate, uint64_t *frames, const char **err)
{
    size_t size = 0;
    uint8_t *ram = ram_load(fd, &size);
    if (fd >= 0) close(fd);
    return dec_open_mem(ram, size, phys, rate, frames, err);
}

dec *dec_open_mem(uint8_t *ram, size_t size, uint32_t *phys, uint32_t *rate, uint64_t *frames, const char **err)
{
    if (!ram) { *err = "can't read the file into memory"; return NULL; }
    dec *d = calloc(1, sizeof *d);
    if (!d) { free(ram); *err = "out of memory"; return NULL; }
    d->ram = ram;
    d->size = size;
    eta_dec_kind k = eta_dec_sniff(ram, size);
    if (k == ETA_DEC_DSF || k == ETA_DEC_DFF) {
        eta_phys p;
        d->ram = NULL;   /* eta_dec takes it */
        if (!(d->dsd = eta_dec_open(ram, size, &p, rate, frames, err))) goto fail;
        *phys = ETA_SHM_PHYS_DSD32;
        return d;
    }
    AudioStreamBasicDescription f = { 0 };
    UInt32 sz = sizeof f;
    SInt64 n = 0;
    UInt32 nsz = sizeof n;
    if (AudioFileOpenWithCallbacks(d, cb_read, NULL, cb_size, NULL, 0, &d->af)) { *err = "not an audio file macOS can read"; goto fail; }
    if (ExtAudioFileWrapAudioFileID(d->af, false, &d->ext) ||
        ExtAudioFileGetProperty(d->ext, kExtAudioFileProperty_FileDataFormat, &sz, &f) ||
        ExtAudioFileGetProperty(d->ext, kExtAudioFileProperty_FileLengthFrames, &nsz, &n)) { *err = "can't read the file's format"; goto fail; }
    uint32_t bits = source_bits(&f);
    if (!bits) { *err = "not lossless (MP3, AAC or float): it can't play bit-perfect"; goto fail; }
    if (f.mChannelsPerFrame != 2) { *err = "not stereo"; goto fail; }
    if (bits != 16 && bits != 24 && bits != 32) { *err = "unusual bit depth"; goto fail; }
    *phys = bits == 16 ? ETA_SHM_PHYS_S16 : bits == 24 ? ETA_SHM_PHYS_S24_3 : ETA_SHM_PHYS_S32;
    *rate = (uint32_t)f.mSampleRate;
    *frames = n > 0 ? (uint64_t)n : 0;
    d->bpf = 2 * bits / 8;
    /* The client format: the same depth, packed, signed, little-endian, interleaved. Decoding a
     * lossless file to its own depth is exact; no dither or conversion happens. */
    AudioStreamBasicDescription c = {
        .mSampleRate = f.mSampleRate, .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked,
        .mBytesPerPacket = d->bpf, .mFramesPerPacket = 1, .mBytesPerFrame = d->bpf,
        .mChannelsPerFrame = 2, .mBitsPerChannel = bits,
    };
    if (ExtAudioFileSetProperty(d->ext, kExtAudioFileProperty_ClientDataFormat, sizeof c, &c)) { *err = "can't decode it to integer PCM"; goto fail; }
    *err = NULL;
    return d;
fail:
    dec_close(d);
    return NULL;
}

void dec_set_dop(dec *d)
{
    if (d->dsd) eta_dec_set_dop(d->dsd);
}

uint32_t dec_read(dec *d, uint8_t *out, uint32_t frames)
{
    if (d->dsd) return eta_dec_read(d->dsd, out, frames);
    uint32_t done = 0;
    while (done < frames) {
        AudioBufferList bl = { 1, { { 2, (frames - done) * d->bpf, out + (size_t)done * d->bpf } } };
        UInt32 n = frames - done;
        if (ExtAudioFileRead(d->ext, &n, &bl) || !n) break;   /* error or end of file */
        done += n;
    }
    return done;
}

int dec_seek(dec *d, uint64_t frame)
{
    if (d->dsd) return eta_dec_seek(d->dsd, frame);
    return ExtAudioFileSeek(d->ext, (SInt64)frame) ? -1 : 0;
}

void dec_close(dec *d)
{
    if (!d) return;
    eta_dec_close(d->dsd);
    if (d->ext) ExtAudioFileDispose(d->ext);
    if (d->af) AudioFileClose(d->af);
    free(d->ram);
    free(d);
}
