/* Lossless audio files for `eta play`, decoded with macOS's own AudioToolbox.
 * SPDX-License-Identifier: MIT
 *
 * WAV, AIFF/AIFC, CAF, FLAC and ALAC (Apple Lossless) come out as integer PCM at
 * the file's own bit depth and rate: the original samples, exactly. DSD files (DSF and
 * uncompressed DFF) are read here, not by AudioToolbox, and come out as native DSD
 * words (ETA_SHM_PHYS_DSD32): the file's bits, exactly, at the DSD rate / 32. Lossy files
 * (MP3, AAC) and float files are refused, since nothing about them can be bit-perfect
 * to an integer DAC. The file is read through the descriptor `eta` handed over:
 * etad runs as _eta and can't open the user's files by path. The whole file is read
 * into RAM first (ram_load), so playback never waits on the disk.
 * ponytail: the file's own bytes in RAM, not decoded PCM: a third of the memory, and
 * decoding from RAM costs ~1% of a core. */
#include "etad.h"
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
    /* DSD files: frame f of DSF is at data + (4f / block) * 2 block + ch * block + 4f % block; DFF interleaves bytes */
    int dsd;                 /* 0 (AudioToolbox), DSD_DSF or DSD_DFF */
    const uint8_t *data;
    uint64_t frames, pos;
    uint32_t block;
    bool lsb_first;          /* DSF with 1 bit per sample: each byte's oldest bit is its LSB */
    bool dop;                /* DoP: 24-bit PCM frames at twice the word rate; pos and frames count them */
};
enum { DSD_DSF = 1, DSD_DFF = 2 };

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

static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t le64(const uint8_t *p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

/* DSF (Sony): "DSD " chunk, "fmt " chunk, "data" chunk of 4096-byte blocks per channel, in turn. */
static const char *dsf_open(dec *d, uint32_t *rate)
{
    const uint8_t *b = d->ram;
    size_t n = d->size;
    if (n < 28 + 52 + 12 || le64(b + 4) != 28 || memcmp(b + 28, "fmt ", 4)) return "not a DSF file macOS or ETA can read";
    const uint8_t *f = b + 28;
    uint64_t flen = le64(f + 4);
    if (flen < 52 || 28 + flen + 12 > n) return "damaged DSF header";
    if (le32(f + 16) != 0) return "DSF that isn't plain DSD";
    if (le32(f + 24) != 2) return "not stereo";
    uint32_t fs = le32(f + 28), bits = le32(f + 32), block = le32(f + 44);
    uint64_t samples = le64(f + 36);
    const uint8_t *c = f + flen;
    if (memcmp(c, "data", 4) || !block || block % 4 || fs % 32 || fs < 2822400 || (bits != 1 && bits != 8)) return "unusual DSF";
    uint64_t per_ch = (samples + 7) / 8, blocks = (per_ch + block - 1) / block;
    if ((size_t)(c + 12 - b) + blocks * block * 2 > n) return "DSF shorter than its header says";
    d->data = c + 12;
    d->block = block;
    d->lsb_first = bits == 1;
    d->frames = samples / 32;   /* ponytail: a last partial word (under 32 bits, ~11 us) is dropped */
    *rate = fs / 32;
    return NULL;
}

/* DSDIFF (Philips): big-endian "FRM8" form; PROP/SND holds FS and CMPR, the "DSD " chunk the bytes, L R L R. */
static const char *dff_open(dec *d, uint32_t *rate)
{
    const uint8_t *b = d->ram, *end = d->ram + d->size;
    if (d->size < 16 || memcmp(b + 12, "DSD ", 4)) return "not a DSDIFF file";
    uint32_t fs = 0, ch = 0;
    bool plain = false;
    for (const uint8_t *p = b + 16; p + 12 <= end;) {
        uint64_t len = be64(p + 4);
        const uint8_t *body = p + 12;
        if (len > (uint64_t)(end - body)) return "damaged DFF";
        if (!memcmp(p, "PROP", 4) && len >= 4 && !memcmp(body, "SND ", 4)) {
            for (const uint8_t *q = body + 4; q + 12 <= body + len;) {
                uint64_t l2 = be64(q + 4);
                if (l2 > (uint64_t)(body + len - q - 12)) return "damaged DFF";
                if (!memcmp(q, "FS  ", 4) && l2 >= 4) fs = be32(q + 12);
                if (!memcmp(q, "CHNL", 4) && l2 >= 2) ch = (uint32_t)q[12] << 8 | q[13];
                if (!memcmp(q, "CMPR", 4) && l2 >= 4) plain = !memcmp(q + 12, "DSD ", 4);
                q += 12 + l2 + (l2 & 1);
            }
        } else if (!memcmp(p, "DSD ", 4)) {
            if (!plain) return "DST-compressed DFF: not supported";
            if (ch != 2) return "not stereo";
            if (fs % 32 || fs < 2822400) return "unusual DFF rate";
            d->data = body;
            d->frames = len / 8;
            *rate = fs / 32;
            return NULL;
        }
        p = body + len + (len & 1);
    }
    return "DFF without sound data";
}

static void dsd_frame(const dec *d, uint64_t f, uint8_t *out)
{
    static uint8_t rev[256];
    if (!rev[1]) for (int i = 0; i < 256; i++) { int r = 0; for (int k = 0; k < 8; k++) if (i >> k & 1) r |= 0x80 >> k; rev[i] = (uint8_t)r; }
    for (int ch = 0; ch < 2; ch++)
        for (int k = 0; k < 4; k++) {
            uint8_t v;
            if (d->dsd == DSD_DFF) v = d->data[f * 8 + (uint64_t)k * 2 + (uint64_t)ch];
            else {
                uint64_t i = f * 4 + (uint64_t)k;
                v = d->data[i / d->block * d->block * 2 + (uint64_t)ch * d->block + i % d->block];
                if (d->lsb_first) v = rev[v];
            }
            out[ch * 4 + k] = v;   /* oldest byte first: the word is big-endian with the oldest bit at the top */
        }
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
    if (size >= 4 && (!memcmp(ram, "DSD ", 4) || !memcmp(ram, "FRM8", 4))) {
        d->dsd = ram[0] == 'D' ? DSD_DSF : DSD_DFF;
        if ((*err = d->dsd == DSD_DSF ? dsf_open(d, rate) : dff_open(d, rate))) goto fail;
        *phys = ETA_SHM_PHYS_DSD32;
        *frames = d->frames;
        d->bpf = 8;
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

/* DoP 1.1: each 24-bit sample is a marker byte (0x05 and 0xFA in turn, frame by frame) over 16 DSD bits,
 * the older byte in the middle. Stored as ETA_SHM_PHYS_S24_3, so it travels the bit-perfect PCM path. */
void dec_set_dop(dec *d)
{
    if (!d->dsd || d->dop) return;
    d->dop = true;
    d->frames *= 2;
    d->pos *= 2;
    d->bpf = 6;
}

uint32_t dec_read(dec *d, uint8_t *out, uint32_t frames)
{
    uint32_t done = 0;
    if (d->dop) {
        uint8_t w[8];
        for (; done < frames && d->pos < d->frames; done++, d->pos++) {
            dsd_frame(d, d->pos / 2, w);
            const uint8_t *half = w + (d->pos & 1) * 2;   /* the word's older 16 bits, then its newer 16 */
            uint8_t *o = out + (size_t)done * 6, mark = d->pos & 1 ? 0xFA : 0x05;
            for (int ch = 0; ch < 2; ch++) { o[ch * 3] = half[ch * 4 + 1]; o[ch * 3 + 1] = half[ch * 4]; o[ch * 3 + 2] = mark; }
        }
        return done;
    }
    if (d->dsd) {
        for (; done < frames && d->pos < d->frames; done++, d->pos++) dsd_frame(d, d->pos, out + (size_t)done * 8);
        return done;
    }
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
    if (d->dsd) { if (frame > d->frames) return -1; d->pos = frame; return 0; }
    return ExtAudioFileSeek(d->ext, (SInt64)frame) ? -1 : 0;
}

void dec_close(dec *d)
{
    if (!d) return;
    if (d->ext) ExtAudioFileDispose(d->ext);
    if (d->af) AudioFileClose(d->af);
    free(d->ram);
    free(d);
}
