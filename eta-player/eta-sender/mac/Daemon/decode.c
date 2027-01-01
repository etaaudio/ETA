/* Audio files for `eta play`, decoded with macOS's own AudioToolbox.
 * SPDX-License-Identifier: MIT
 *
 * WAV, AIFF/AIFC, CAF, FLAC and ALAC (Apple Lossless) come out as integer PCM at
 * the file's own bit depth and rate: the original samples, exactly. DSD files (DSF and
 * uncompressed DFF) are read by common/eta_decode.c, shared with the Linux and Windows
 * players, and come out as native DSD words (ETA_SHM_PHYS_DSD32): the file's bits,
 * exactly, at the DSD rate / 32. Standard WMA, which macOS doesn't know, is decoded by wma/. Lossy files (MP3, AAC, WMA) and float files come out as 24-bit
 * PCM at their own rate: they play, but dec_exact() says that it isn't bit-perfect (source_test.c sends the lossy ones at up to four times it). Mono
 * plays the same samples on both sides. The file is read through the descriptor `eta` handed over:
 * etad runs as _eta and can't open the user's files by path. The whole file is read
 * into RAM first (ram_load), so playback never waits on the disk; a DSD file that doesn't fit there comes piece by piece (eta_dec_open_part).
 * ponytail: the file's own bytes in RAM, not decoded PCM: a third of the memory, and
 * decoding from RAM costs ~1% of a core.
 *
 * A pipe in place of a file is live sound, such as a radio station that ETA Player decodes: LIVE_HEAD bytes, then
 * PCM until it is closed. It has no length and can't seek, and where nothing comes there is silence. */
#include "etad.h"
#include "eta_decode.h"
#include "eta_format.h"
#include "wma/Wma.h"
#include <AudioToolbox/AudioToolbox.h>
#include <errno.h>
#include <fcntl.h>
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
    bool inexact;            /* lossy or float: made into 24-bit PCM */
    bool lossy;
    eta_dec *dsd;            /* DSF and DFF: common/eta_decode.c */
    eta_wma *wma;            /* WMA: wma/; it reads from ram */
    int mono;
    int live;                /* the pipe, or -1; ram: a ring for LIVE_S seconds */
    size_t in, out;          /* bytes put into the ring and taken from it, in all */
    size_t least;            /* so much has to be there before it goes on after a gap */
    bool gap, over;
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

uint8_t *ram_load(int fd, size_t *size, bool (*quit)(void))
{
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || st.st_size <= 0) return NULL;
    uint8_t *b = malloc((size_t)st.st_size);
    size_t got = 0;
    ssize_t r;
    while (b && got < (size_t)st.st_size && !(quit && quit())) {   /* in pieces: a DSD song on a NAS takes seconds, and a stop doesn't wait for it */
        size_t k = (size_t)st.st_size - got;
        if ((r = pread(fd, b + got, quit && k > 1 << 20 ? 1 << 20 : k, (off_t)got)) <= 0) break;
        got += (size_t)r;
    }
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

enum { LIVE_HEAD = 16, LIVE_S = 4 };   /* "ETALIVE1", the rate (little-endian), the bits (16 or 24), 1 for the source's own bits, 2 zeros */

static dec *live_open(int fd, uint32_t *phys, uint32_t *rate, uint64_t *frames, const char **err, bool (*quit)(void))
{
    uint8_t h[LIVE_HEAD];
    size_t got = 0;
    dec *d = NULL;
    bool there = false;   /* the sender has opened its end, or never will */
    struct stat st;
    fcntl(fd, F_SETFL, O_NONBLOCK);
    for (int i = 0; got < sizeof h && i < 500 && !(quit && quit()); i++) {   /* 5 s at most: the sender may have to open its end first */
        there |= !fstat(fd, &st) && !st.st_nlink;   /* no name to open it by. Asked before the read: ETA Player removes the name once it has opened it */
        ssize_t k = read(fd, h + got, sizeof h - got);
        if (k > 0) got += (size_t)k;
        there |= k > 0 || (k < 0 && errno == EAGAIN);
        if (!k && there) break;   /* it has closed its end */
        if (k <= 0) usleep(10000);
    }
    uint32_t r = got < sizeof h ? 0 : (uint32_t)h[8] | (uint32_t)h[9] << 8 | (uint32_t)h[10] << 16 | (uint32_t)h[11] << 24;
    if (memcmp(h, "ETALIVE1", 8) || got < sizeof h || (h[12] != 16 && h[12] != 24) || r < 8000 || r > 384000) { *err = "not live sound"; goto fail; }
    if (!(d = calloc(1, sizeof *d))) { *err = "out of memory"; goto fail; }
    d->bpf = 2u * h[12] / 8;
    d->size = (size_t)r * d->bpf * LIVE_S;
    d->least = (size_t)r * d->bpf / 2;
    d->inexact = !h[13];
    d->gap = true;   /* until the first half second is there */
    d->live = fd;
    if (!(d->ram = malloc(d->size))) { *err = "out of memory"; free(d); goto fail; }
    *phys = h[12] == 16 ? ETA_SHM_PHYS_S16 : ETA_SHM_PHYS_S24_3;
    *rate = r;
    *frames = 0;
    *err = NULL;
    return d;
fail:
    close(fd);
    return NULL;
}

/* Never waits: this thread also keeps the output fed. */
static uint32_t live_read(dec *d, uint8_t *out, uint32_t frames)
{
    size_t want = (size_t)frames * d->bpf, have, done = 0;
    while (!d->over && (have = d->in - d->out) < d->size) {
        size_t at = d->in % d->size, k = d->size - have < d->size - at ? d->size - have : d->size - at;
        ssize_t n = read(d->live, d->ram + at, k);
        if (n > 0) d->in += (size_t)n;
        else if (!n) d->over = true;
        else if (errno != EINTR) break;
    }
    have = d->in - d->out;
    if (d->gap && (have >= d->least || d->over)) d->gap = false;
    if (!d->gap) {
        size_t n = (have < want ? have : want) / d->bpf * d->bpf;
        for (size_t k; done < n; done += k, d->out += k) {
            size_t at = d->out % d->size;
            k = n - done < d->size - at ? n - done : d->size - at;
            memcpy(out + done, d->ram + at, k);
        }
    }
    if (done < want && !d->over) { memset(out + done, 0, want - done); done = want; d->gap = true; }
    return (uint32_t)(done / d->bpf);
}

dec *dec_open_part(int fd, uint32_t *phys, uint32_t *rate, uint64_t *frames, bool (*quit)(void))
{
    eta_phys p;
    const char *err;
    eta_dec *e = eta_dec_open_part(fd, &p, rate, frames, &err, quit);
    dec *d = e ? calloc(1, sizeof *d) : NULL;
    if (!d) { eta_dec_close(e); return NULL; }
    d->live = -1;
    d->dsd = e;
    *phys = ETA_SHM_PHYS_DSD32;
    return d;
}

dec *dec_open(int fd, uint32_t *phys, uint32_t *rate, uint64_t *frames, const char **err, bool (*quit)(void))
{
    size_t size = 0;
    struct stat st;
    if (fd >= 0 && !fstat(fd, &st) && S_ISFIFO(st.st_mode)) return live_open(fd, phys, rate, frames, err, quit);
    *err = NULL;
    dec *d = dec_open_part(fd, phys, rate, frames, quit);
    uint8_t *ram = d ? NULL : ram_load(fd, &size, quit);
    if (fd >= 0) close(fd);
    return d ? d : dec_open_mem(ram, size, phys, rate, frames, err);
}

dec *dec_open_mem(uint8_t *ram, size_t size, uint32_t *phys, uint32_t *rate, uint64_t *frames, const char **err)
{
    if (!ram) { *err = "can't read the file into memory"; return NULL; }
    dec *d = calloc(1, sizeof *d);
    if (!d) { free(ram); *err = "out of memory"; return NULL; }
    d->live = -1;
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
    if (size > 16 && !memcmp(ram, "\x30\x26\xB2\x75\x8E\x66\xCF\x11", 8)) {
        eta_wma_info i;
        if (!(d->wma = eta_wma_open(ram, size, &i, err))) goto fail;   /* also protected songs, WMA Pro and Lossless */
        d->inexact = d->lossy = true;
        d->mono = i.channels == 1;
        d->bpf = 6;
        *phys = ETA_SHM_PHYS_S24_3;
        *rate = (uint32_t)i.rate;
        *frames = i.frames;
        *err = NULL;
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
    if (!bits) { d->inexact = true; d->lossy = f.mFormatID != kAudioFormatLinearPCM; bits = 24; }
    if (f.mChannelsPerFrame != 1 && f.mChannelsPerFrame != 2) { *err = "more than two channels"; goto fail; }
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
    if (f.mChannelsPerFrame == 1) {   /* the one channel on both sides */
        AudioConverterRef conv = NULL;
        UInt32 csz = sizeof conv;
        SInt32 both[2] = { 0, 0 };
        CFArrayRef none = NULL;   /* tells ExtAudioFile that its converter changed */
        if (ExtAudioFileGetProperty(d->ext, kExtAudioFileProperty_AudioConverter, &csz, &conv) || !conv ||
            AudioConverterSetProperty(conv, kAudioConverterChannelMap, sizeof both, both) ||
            ExtAudioFileSetProperty(d->ext, kExtAudioFileProperty_ConverterConfig, sizeof none, &none)) { *err = "can't play its one channel on both sides"; goto fail; }
    }
    *err = NULL;
    return d;
fail:
    dec_close(d);
    return NULL;
}

bool dec_exact(const dec *d) { return !d->inexact; }
bool dec_lossy(const dec *d) { return d->lossy; }
bool dec_live(const dec *d) { return d->live >= 0; }

void dec_set_dop(dec *d)
{
    if (d->dsd) eta_dec_set_dop(d->dsd);
}

bool dec_set_pcm(dec *d, uint32_t phys, uint32_t rate, bool dither) { return d->dsd && eta_dec_set_pcm(d->dsd, (eta_phys)phys, rate, dither); }

uint32_t dec_ready(dec *d) { return d->dsd ? eta_dec_ready(d->dsd) : UINT32_MAX; }

static uint32_t wma_read(dec *d, uint8_t *out, uint32_t frames)
{
    uint32_t done = 0;
    while (done < frames) {
        float x[1024];
        uint32_t k = frames - done < 512 ? frames - done : 512, n = (uint32_t)eta_wma_read(d->wma, x, k);
        for (uint32_t i = 0; i < 2 * n; i++) {
            int32_t y = eta_round(NULL, x[d->mono ? i / 2 : i] * 8388608.0, 8388608);
            *out++ = (uint8_t)y; *out++ = (uint8_t)((uint32_t)y >> 8); *out++ = (uint8_t)((uint32_t)y >> 16);
        }
        done += n;
        if (n < k) break;
    }
    return done;
}

uint32_t dec_read(dec *d, uint8_t *out, uint32_t frames)
{
    if (d->dsd) return eta_dec_read(d->dsd, out, frames);
    if (d->wma) return wma_read(d, out, frames);
    if (d->live >= 0) return live_read(d, out, frames);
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
    if (d->wma) return eta_wma_seek(d->wma, frame) ? 0 : -1;
    if (d->live >= 0) return -1;
    return ExtAudioFileSeek(d->ext, (SInt64)frame) ? -1 : 0;
}

void dec_close(dec *d)
{
    if (!d) return;
    eta_dec_close(d->dsd);
    if (d->wma) eta_wma_close(d->wma);
    if (d->live >= 0) close(d->live);
    if (d->ext) ExtAudioFileDispose(d->ext);
    if (d->af) AudioFileClose(d->af);
    free(d->ram);
    free(d);
}

#include "wma/Wma.c"   /* here, so that whoever builds this file needs no other */
