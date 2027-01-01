/* Lossless audio files for the players (eta_decode.h). SPDX-License-Identifier: MIT
 * The DSD readers came from mac/Daemon/decode.c, which now uses them. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* MAP_ANON */
#endif
#define _FILE_OFFSET_BITS 64
#include "eta_decode.h"
#include "eta_flac.h"
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/stat.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif
#include <time.h>
#include <unistd.h>
#endif

typedef struct part part;

enum { HALF = 84 };   /* the second low-pass: 2 * HALF + 1 taps */

struct eta_dec {
    eta_dec_kind kind;
    uint8_t *ram;
    size_t size;
    size_t head;             /* what is there of it for the header: all, or the first piece */
    part *part;              /* ram is loaded piece by piece */
    bool gap;                /* silence until there is enough again */
    uint32_t quiet;          /* frames of it */
    const uint8_t *data;     /* WAV, AIFF, DSD: the first sample */
    uint64_t frames, pos;
    uint32_t bpf;            /* bytes per output frame */
    uint32_t in_bytes;       /* WAV, AIFF: bytes per sample in the file */
    bool big_endian;         /* AIFF (not 'sowt') */
    bool unsigned8;          /* 8-bit WAV */
    /* DSD: frame f of DSF is at data + (4f / block) * 2 block + ch * block + 4f % block; DFF interleaves bytes */
    uint32_t block;
    bool lsb_first;          /* DSF with 1 bit per sample: each byte's oldest bit is its LSB */
    bool dop;                /* DoP: 24-bit PCM frames at twice the word rate; pos and frames count them */
    /* PCM from DSD: a low-pass by the byte (low[k * 256 + byte]: what the k-th of its nb bytes adds) gives twice 44.1 or 48 kHz; pos and frames count what comes out */
    float *low;
    uint32_t word_rate, nb, step;   /* step: bytes of a channel from one frame of that to the next */
    uint64_t bytes;          /* of a channel */
    bool half, dither;       /* half: down to 44.1 or 48 kHz with a second low-pass, over the last frames of the first */
    double low2[HALF + 1], mid[256][2];
    int64_t mid_to;          /* mid has the frames before this one */
    uint64_t dice;
    eta_flac flac;
    uint32_t shift;          /* FLAC: left-justify into the container */
};

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t le64(const uint8_t *p) { return le32(p) | (uint64_t)le32(p + 4) << 32; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint64_t be64(const uint8_t *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }

eta_dec_kind eta_dec_sniff(const uint8_t *b, size_t n)
{
    if (n >= 4 && !memcmp(b, "fLaC", 4)) return ETA_DEC_FLAC;
    if (n >= 10 && !memcmp(b, "ID3", 3)) return ETA_DEC_FLAC;   /* a tag in front: eta_flac_open checks what follows */
    if (n >= 12 && !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WAVE", 4)) return ETA_DEC_WAV;
    if (n >= 12 && !memcmp(b, "FORM", 4) && (!memcmp(b + 8, "AIFF", 4) || !memcmp(b + 8, "AIFC", 4))) return ETA_DEC_AIFF;
    if (n >= 4 && !memcmp(b, "DSD ", 4)) return ETA_DEC_DSF;
    if (n >= 16 && !memcmp(b, "FRM8", 4)) return ETA_DEC_DFF;
    return ETA_DEC_NONE;
}

/* ---- a long file, piece by piece ---- */

/* ram is as long as the file, but only from lo to hi there is memory behind it. A thread of its own loads ahead of where the player
 * reads, and gives back what is behind. Closing doesn't wait for it: a NAS may not answer, so the thread cleans up. */
#ifndef PIECE   /* the test has its own */
#define PIECE ((size_t)1 << 20)
#define ROOM  mem_room()
#define GIVE_UP 10000            /* ms without an answer */
#endif
#define BEHIND  (8 * PIECE)
#define AHEAD   (120 * PIECE)
#define SPARE   (512 * PIECE)    /* of the free memory, for the rest of the computer */
volatile bool eta_dec_queue = true;

#ifdef _WIN32
typedef CRITICAL_SECTION part_mutex;
#define part_lock(p)    EnterCriticalSection(&(p)->mu)
#define part_unlock(p)  LeaveCriticalSection(&(p)->mu)
#define part_nap(ms)    Sleep(ms)
#else
typedef pthread_mutex_t part_mutex;
#define part_lock(p)    pthread_mutex_lock(&(p)->mu)
#define part_unlock(p)  pthread_mutex_unlock(&(p)->mu)
#define part_nap(ms)    nanosleep(&(struct timespec){ 0, (ms) * 1000000L }, NULL)
#endif

struct part {
    part_mutex mu;           /* lo, hi: the thread's; at: the player's; both may look */
    uint8_t *ram;
    size_t size, lo, hi, at;
    int fd;
    bool quit, failed;       /* failed: the file gives nothing for GIVE_UP. What is loaded still plays, then the song ends, unless reading works again by then */
};

#ifdef _WIN32
static uint8_t *mem_reserve(size_t n) { return VirtualAlloc(NULL, n, MEM_RESERVE, PAGE_READWRITE); }
static bool mem_get(uint8_t *p, size_t n) { return VirtualAlloc(p, n, MEM_COMMIT, PAGE_READWRITE) != NULL; }
static void mem_drop(uint8_t *p, size_t n) { if (n) VirtualFree(p, n, MEM_DECOMMIT); }
static void mem_free(uint8_t *p, size_t n) { (void)n; VirtualFree(p, 0, MEM_RELEASE); }
static uint64_t mem_room(void) { MEMORYSTATUSEX m = { .dwLength = sizeof m }; return GlobalMemoryStatusEx(&m) ? m.ullAvailPhys : UINT64_MAX; }
static uint64_t now_ms(void) { return GetTickCount64(); }
static uint64_t file_size(int fd) { long long n = _filelengthi64(fd); return n < 0 ? 0 : (uint64_t)n; }
static long read_at(int fd, uint8_t *to, size_t n, uint64_t at)
{
    OVERLAPPED o = { .Offset = (DWORD)at, .OffsetHigh = (DWORD)(at >> 32) };
    DWORD got = 0;
    return ReadFile((HANDLE)_get_osfhandle(fd), to, (DWORD)n, &got, &o) ? (long)got : -1;
}
#else
/* PROT_NONE: eta-send locks its memory, and would get all of it at once */
static uint8_t *mem_reserve(size_t n) { void *p = mmap(NULL, n, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0); return p == MAP_FAILED ? NULL : p; }
static bool mem_get(uint8_t *p, size_t n) { return !mprotect(p, n, PROT_READ | PROT_WRITE); }
static void mem_drop(uint8_t *p, size_t n) { if (n) (void)!mmap(p, n, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | MAP_FIXED, -1, 0); }   /* empty again */
/* What programs can get without anything being swapped out. */
static uint64_t mem_room(void)
{
#ifdef __APPLE__
    vm_statistics64_data_t v;
    mach_msg_type_number_t n = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&v, &n)) return UINT64_MAX;
    return ((uint64_t)v.free_count + v.external_page_count + v.purgeable_count) * vm_kernel_page_size;
#else
    FILE *f = fopen("/proc/meminfo", "r");
    unsigned long long kb = 0;
    bool known = false;
    for (char l[128]; f && !known && fgets(l, sizeof l, f);) known = sscanf(l, "MemAvailable: %llu", &kb) == 1;
    if (f) fclose(f);
    return known ? kb * 1024 : UINT64_MAX;
#endif
}
static void mem_free(uint8_t *p, size_t n) { munmap(p, n); }
static uint64_t now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }
static uint64_t file_size(int fd) { struct stat st; return fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0 ? 0 : (uint64_t)st.st_size; }
static long read_at(int fd, uint8_t *to, size_t n, uint64_t at) { return (long)pread(fd, to, n, (off_t)at); }
#endif

static void part_free(part *p)
{
    mem_free(p->ram, p->size);
#ifdef _WIN32
    DeleteCriticalSection(&p->mu);
    _close(p->fd);
#else
    pthread_mutex_destroy(&p->mu);
    close(p->fd);
#endif
    free(p);
}

static void part_run(part *p)
{
    bool bad = false;   /* the last read gave nothing, */
    uint64_t since = 0; /* and when the first of those in a row began */
    part_lock(p);
    while (!p->quit) {
        size_t keep = p->at > BEHIND ? (p->at - BEHIND) / PIECE * PIECE : 0;
        size_t old = p->lo, end = old;   /* given back, outside the lock: the player doesn't read there any more */
        if (p->at < p->lo || p->at > p->hi) {   /* a jump */
            end = p->hi;
            p->lo = p->hi = p->at / PIECE * PIECE;
        } else if (keep > p->lo) end = p->lo = keep;
        size_t n = p->size - p->hi < PIECE ? p->size - p->hi : PIECE, to = p->hi;
        if (p->hi >= p->at + AHEAD) n = 0;
        part_unlock(p);
        mem_drop(p->ram + old, end - old);
        if (!n) { part_nap(20); part_lock(p); continue; }
        size_t got = 0;
        if (!bad) since = now_ms();
        for (long r = 1; mem_get(p->ram + to, n) && got < n && (r = read_at(p->fd, p->ram + to + got, n - got, to + got)) > 0;) got += (size_t)r;
        if ((bad = got < n)) part_nap(100);
        part_lock(p);
        if (!bad) p->hi = to + n;
        p->failed = bad && now_ms() - since >= GIVE_UP;
    }
    part_unlock(p);
    part_free(p);
}
#ifdef _WIN32
static DWORD WINAPI part_main(LPVOID p) { part_run(p); return 0; }
static bool part_start(part *p) { HANDLE t = CreateThread(NULL, 0, part_main, p, 0, NULL); if (t) CloseHandle(t); return t != NULL; }
#else
static void *part_main(void *p) { part_run(p); return NULL; }
static bool part_start(part *p) { pthread_t t; if (pthread_create(&t, NULL, part_main, p)) return false; pthread_detach(t); return true; }
#endif

/* ---- PCM files ---- */

static eta_phys container(uint32_t bytes) { return bytes <= 2 ? ETA_PHYS_S16 : bytes == 3 ? ETA_PHYS_S24_3 : ETA_PHYS_S32; }

static const char *wav_open(eta_dec *d, uint32_t *rate)
{
    const uint8_t *b = d->ram, *end = d->ram + d->size;
    uint32_t bits = 0, ch = 0, align = 0;
    for (const uint8_t *p = b + 12; p + 8 <= end;) {
        uint32_t len = le32(p + 4);
        const uint8_t *body = p + 8;
        if (!memcmp(p, "fmt ", 4)) {
            if (len < 16 || len > (size_t)(end - body)) return "damaged WAV";
            uint16_t tag = le16(body);
            if (tag == 0xFFFE && len >= 26) tag = le16(body + 24);   /* WAVE_FORMAT_EXTENSIBLE: the subformat */
            if (tag == 3) return "float WAV: it can't play bit-perfect";
            if (tag != 1) return "compressed WAV: not supported";
            ch = le16(body + 2);
            *rate = le32(body + 4);
            align = le16(body + 12);
            bits = le16(body + 14);
        } else if (!memcmp(p, "data", 4)) {
            if (!bits) return "damaged WAV";
            if (ch != 2) return "not stereo";
            if ((bits != 8 && bits != 16 && bits != 24 && bits != 32) || align != ch * bits / 8 || !*rate) return "unusual WAV";
            size_t avail = (size_t)(end - body);
            d->data = body;
            d->frames = (len > avail ? avail : len) / align;   /* a header left at 0 or too long: what is there */
            d->in_bytes = bits / 8;
            d->unsigned8 = bits == 8;
            return NULL;
        }
        if (len > (size_t)(end - body)) break;
        p = body + len + (len & 1);
    }
    return "WAV without sound data";
}

static const char *aiff_open(eta_dec *d, uint32_t *rate)
{
    const uint8_t *b = d->ram, *end = d->ram + d->size;
    bool aifc = !memcmp(b + 8, "AIFC", 4);
    uint32_t bits = 0, ch = 0;
    uint64_t frames = 0;
    d->big_endian = true;
    for (const uint8_t *p = b + 12; p + 8 <= end;) {
        uint32_t len = be32(p + 4);
        const uint8_t *body = p + 8;
        if (len > (size_t)(end - body)) return "damaged AIFF";
        if (!memcmp(p, "COMM", 4)) {
            if (len < 18 || (aifc && len < 22)) return "damaged AIFF";
            ch = be16(body);
            frames = be32(body + 2);
            bits = be16(body + 6);
            int e = ((body[8] & 0x7F) << 8 | body[9]) - 16383;   /* the rate: an 80-bit extended float */
            if (body[8] & 0x80 || e < 0 || e > 31) return "unusual AIFF rate";
            *rate = (uint32_t)(be64(body + 10) >> (63 - e));
            if (aifc) {
                const uint8_t *c = body + 18;
                if (!memcmp(c, "sowt", 4)) d->big_endian = false;
                else if (memcmp(c, "NONE", 4) && memcmp(c, "twos", 4))
                    return !memcmp(c, "fl32", 4) || !memcmp(c, "fl64", 4) ? "float AIFF: it can't play bit-perfect" : "compressed AIFF: not supported";
            }
        } else if (!memcmp(p, "SSND", 4)) {
            if (!bits || len < 8) return "damaged AIFF";
            if (ch != 2) return "not stereo";
            if (bits < 1 || bits > 32 || !*rate) return "unusual AIFF";
            uint32_t off = be32(body);
            if (off > len - 8) return "damaged AIFF";
            d->in_bytes = (bits + 7) / 8;   /* AIFF samples are left-justified in whole bytes */
            d->data = body + 8 + off;
            d->frames = (len - 8 - off) / (2 * d->in_bytes);
            if (frames < d->frames) d->frames = frames;
            return NULL;
        }
        p = body + len + (len & 1);
    }
    return "AIFF without sound data";
}

static void pcm_read(eta_dec *d, uint8_t *out, uint32_t n)
{
    const uint8_t *in = d->data + d->pos * 2 * d->in_bytes;
    uint32_t ib = d->in_bytes, ob = d->bpf / 2;
    for (uint32_t i = 0; i < 2 * n; i++, in += ib, out += ob) {
        if (ib == 1) {   /* 8-bit into 16: signed, left-justified */
            int v = d->unsigned8 ? in[0] - 128 : (int8_t)in[0];
            out[0] = 0;
            out[1] = (uint8_t)v;
        } else if (d->big_endian) {
            for (uint32_t k = 0; k < ib; k++) out[k] = in[ib - 1 - k];
        } else {
            memcpy(out, in, ib);
        }
    }
}

/* ---- DSD ---- */

/* DSF (Sony): "DSD " chunk, "fmt " chunk, "data" chunk of 4096-byte blocks per channel, in turn. */
static const char *dsf_open(eta_dec *d, uint32_t *rate)
{
    const uint8_t *b = d->ram;
    size_t n = d->size;
    if (n < 28 + 52 + 12 || le64(b + 4) != 28 || memcmp(b + 28, "fmt ", 4)) return "not a DSF file ETA can read";
    const uint8_t *f = b + 28;
    uint64_t flen = le64(f + 4);
    if (flen < 52 || flen > d->head || 28 + flen + 12 > d->head) return "damaged DSF header";   /* flen first: a huge one would wrap */
    if (le32(f + 16) != 0) return "DSF that isn't plain DSD";
    if (le32(f + 24) != 2) return "not stereo";
    uint32_t fs = le32(f + 28), bits = le32(f + 32), block = le32(f + 44);
    uint64_t samples = le64(f + 36);
    const uint8_t *c = f + flen;
    if (memcmp(c, "data", 4) || !block || block % 4 || fs % 32 || fs < 2822400 || (bits != 1 && bits != 8)) return "unusual DSF";
    uint64_t per_ch = samples / 8 + (samples % 8 != 0), blocks = per_ch / block + (per_ch % block != 0);   /* no +7 wrap */
    if (blocks > n / 2 / block || (size_t)(c + 12 - b) + blocks * block * 2 > n) return "DSF shorter than its header says";
    d->data = c + 12;
    d->block = block;
    d->lsb_first = bits == 1;
    d->frames = samples / 32;   /* ponytail: a last partial word (under 32 bits, ~11 us) is dropped */
    *rate = fs / 32;
    return NULL;
}

/* DSDIFF (Philips): big-endian "FRM8" form; PROP/SND holds FS and CMPR, the "DSD " chunk the bytes, L R L R. */
static const char *dff_open(eta_dec *d, uint32_t *rate)
{
    const uint8_t *b = d->ram, *end = d->ram + d->size;
    if (d->size < 16 || memcmp(b + 12, "DSD ", 4)) return "not a DSDIFF file";
    uint32_t fs = 0, ch = 0;
    bool plain = false;
    for (const uint8_t *p = b + 16; p + 12 <= b + d->head;) {
        uint64_t len = be64(p + 4);
        const uint8_t *body = p + 12;
        if (len > (uint64_t)(end - body)) return "damaged DFF";
        if (!memcmp(p, "PROP", 4) && len > (uint64_t)(b + d->head - body)) return "unusual DFF";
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

static void dsd_frame(const eta_dec *d, uint64_t f, uint8_t *out)
{
    static uint8_t rev[256];
    if (!rev[1]) for (int i = 0; i < 256; i++) { int r = 0; for (int k = 0; k < 8; k++) if (i >> k & 1) r |= 0x80 >> k; rev[i] = (uint8_t)r; }
    for (int ch = 0; ch < 2; ch++)
        for (int k = 0; k < 4; k++) {
            uint8_t v;
            if (d->kind == ETA_DEC_DFF) v = d->data[f * 8 + (uint64_t)k * 2 + (uint64_t)ch];
            else {
                uint64_t i = f * 4 + (uint64_t)k;
                v = d->data[i / d->block * d->block * 2 + (uint64_t)ch * d->block + i % d->block];
                if (d->lsb_first) v = rev[v];
            }
            out[ch * 4 + k] = v;   /* oldest byte first: the word is big-endian with the oldest bit at the top */
        }
}

/* A windowed sinc (Kaiser, 120 dB), t samples from its middle: cut: its middle in parts of the rate, half: where it ends */
static double bessel(double x) { double s = 1, t = 1; for (int k = 1; t > s * 1e-17; k++) { t *= x / (2 * k) * (x / (2 * k)); s += t; } return s; }
static double sinc(double t, double cut, double half)
{
    const double PI = 3.14159265358979323846, u = t / half, x = 2 * PI * cut * t;
    return u * u >= 1 ? 0 : (fabs(x) < 1e-12 ? 1 : sin(x) / x) * bessel(0.1102 * (120 - 8.7) * sqrt(1 - u * u));
}

bool eta_dec_set_pcm(eta_dec *d, eta_phys p, uint32_t rate, bool dither)
{
    if ((d->kind != ETA_DEC_DSF && d->kind != ETA_DEC_DFF) || d->dop || d->low || (p != ETA_PHYS_S24_3 && p != ETA_PHYS_S16)) return false;
    uint32_t base = d->word_rate % 48000 ? 44100 : 48000, step = d->word_rate / (2 * base) * 4;
    if (!step || d->word_rate % (2 * base) || (rate != base && rate != 2 * base)) return false;
    /* flat to 20 kHz, nothing above 44.1 (48): DSD's own noise is up there */
    double fs = d->word_rate * 32.0, wide = (base - 20000) / fs, cut = (base + 20000) / 2.0 / fs, sum = 0;
    uint32_t nb = (uint32_t)(112 / (2.285 * 6.283185307 * wide) / 8 / 2 + 1) * 2, n = nb * 8;
    double *h = malloc(n * sizeof *h);
    if (!h || !(d->low = malloc((size_t)nb * 256 * sizeof *d->low))) { free(h); return false; }
    for (uint32_t i = 0; i < n; i++) sum += h[i] = sinc(i - (n - 1) / 2.0, cut, n / 2.0);
    for (uint32_t k = 0; k < nb; k++)
        for (uint32_t b = 0; b < 256; b++) {   /* a byte as the file has it */
            double v = 0;
            for (uint32_t j = 0; j < 8; j++) v += (b >> (d->lsb_first ? j : 7 - j) & 1 ? 1 : -1) * h[8 * k + j];
            d->low[(size_t)k * 256 + b] = (float)(v / sum);
        }
    free(h);
    d->nb = nb;
    d->step = step;
    d->bytes = d->frames * 4;
    d->half = rate == base;
    d->mid_to = INT64_MIN;   /* nothing in mid yet */
    d->dither = dither;
    if (d->half) {   /* flat to 20 kHz; what is above 24.1 (28) is gone, so nothing comes back below 20 */
        sum = 0;
        for (int k = 0; k <= HALF; k++) sum += (k ? 2 : 1) * (d->low2[k] = sinc(k, 0.25, HALF + 1));
        for (int k = 0; k <= HALF; k++) d->low2[k] /= sum;
        step *= 2;
    }
    d->frames = d->bytes / step;
    d->pos = d->pos * 4 / step;
    d->bpf = p == ETA_PHYS_S16 ? 4 : 6;
    return true;
}

/* Frame n of the first low-pass. Beyond the file's beginning and end it is mirrored: there the level stays, and nothing clicks. */
static void low_frame(const eta_dec *d, int64_t n, double s[2])
{
    int64_t from = n * d->step - d->nb / 2, all = (int64_t)d->bytes;
    bool inside = from >= 0 && from + d->nb <= all;
    for (uint32_t ch = 0; ch < 2; ch++) {
        double v = 0;
        for (int64_t k = 0; k < d->nb;) {
            int64_t at = from + k, to = inside ? d->nb : k + 1;
            if (at < 0) at = -1 - at;
            if (at >= all) at = 2 * all - 1 - at;
            if (at < 0 || at >= all) { k++; continue; }   /* a file shorter than the low-pass */
            uint64_t i = (uint64_t)at;
            const uint8_t *b = d->data + 2 * i + ch;
            uint32_t apart = 2;
            if (d->kind == ETA_DEC_DSF) {   /* as far as this block goes */
                uint32_t in = (uint32_t)(i % d->block);
                b = d->data + (i - in) * 2 + (uint64_t)ch * d->block + in;
                apart = 1;
                if (to - k > d->block - in) to = k + d->block - in;
            }
            for (; k < to; k++, b += apart) v += d->low[k * 256 + *b];
        }
        s[ch] = v;
    }
}

static void pcm_frame(eta_dec *d, int64_t n, double s[2])
{
    if (!d->half) { low_frame(d, n, s); return; }
    int64_t lo = 2 * n - HALF, hi = 2 * n + HALF;
    if (d->mid_to < lo || d->mid_to > hi + 1) d->mid_to = lo;   /* the first, or after a jump */
    for (; d->mid_to <= hi; d->mid_to++) low_frame(d, d->mid_to, d->mid[d->mid_to & 255]);
    for (int c = 0; c < 2; c++) {
        s[c] = d->low2[0] * d->mid[2 * n & 255][c];
        for (int k = 1; k <= HALF; k++) s[c] += d->low2[k] * (d->mid[(2 * n - k) & 255][c] + d->mid[(2 * n + k) & 255][c]);
    }
}

/* ---- all of them ---- */

static eta_dec *open_ram(uint8_t *ram, size_t size, size_t head, part *p, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err)
{
    eta_dec *d = calloc(1, sizeof *d);
    if (!d) { if (!p) free(ram); *err = "out of memory"; return NULL; }
    d->ram = ram;
    d->size = size;
    d->head = head;
    d->part = p;
    d->kind = eta_dec_sniff(ram, size);
    *rate = 0;
    switch (d->kind) {
    case ETA_DEC_FLAC:
        if ((*err = eta_flac_open(&d->flac, ram, size))) break;
        if (d->flac.bits > 32) { *err = "unusual bit depth"; break; }
        {
            uint32_t bytes = (d->flac.bits + 7) / 8;
            *phys = container(bytes);
            d->bpf = *phys == ETA_PHYS_S16 ? 4 : *phys == ETA_PHYS_S24_3 ? 6 : 8;
            d->shift = d->bpf * 4 - d->flac.bits;
            *rate = d->flac.rate;
            d->frames = d->flac.total;
        }
        break;
    case ETA_DEC_WAV:
    case ETA_DEC_AIFF:
        if ((*err = d->kind == ETA_DEC_WAV ? wav_open(d, rate) : aiff_open(d, rate))) break;
        *phys = container(d->in_bytes);
        d->bpf = *phys == ETA_PHYS_S16 ? 4 : *phys == ETA_PHYS_S24_3 ? 6 : 8;
        break;
    case ETA_DEC_DSF:
    case ETA_DEC_DFF:
        if ((*err = d->kind == ETA_DEC_DSF ? dsf_open(d, rate) : dff_open(d, rate))) break;
        *phys = ETA_PHYS_DSD32;
        d->bpf = 8;
        d->word_rate = *rate;
        break;
    default:
        *err = "not FLAC, WAV, AIFF, DSF or DFF";
    }
    if (*err) { d->part = NULL; if (p) d->ram = NULL; eta_dec_close(d); return NULL; }   /* p stays the caller's */
    *frames = d->frames;
    return d;
}

eta_dec *eta_dec_open(uint8_t *ram, size_t size, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err)
{
    if (!ram) { *err = "can't read the file into memory"; return NULL; }
    return open_ram(ram, size, size, NULL, phys, rate, frames, err);
}

eta_dec *eta_dec_open_part(int fd, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err, bool (*quit)(void))
{
    uint8_t h[16];
    uint64_t size = fd < 0 ? 0 : file_size(fd);
    *err = NULL;
    if (!eta_dec_queue || size < PIECE || size > SIZE_MAX / 2 || size + SPARE <= ROOM || read_at(fd, h, sizeof h, 0) != sizeof h) return NULL;
    eta_dec_kind k = eta_dec_sniff(h, sizeof h);
    if (k != ETA_DEC_DSF && k != ETA_DEC_DFF) return NULL;
    part *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    if (!(p->ram = mem_reserve((size_t)size))) { free(p); return NULL; }   /* 32 bits */
    p->size = (size_t)size;
#ifdef _WIN32
    p->fd = _dup(fd);
    InitializeCriticalSection(&p->mu);
#else
    p->fd = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    pthread_mutex_init(&p->mu, NULL);
#endif
    long r = 1;
    if (p->fd < 0 || !mem_get(p->ram, PIECE)) r = 0;
    while (r > 0 && p->hi < PIECE && (r = read_at(p->fd, p->ram + p->hi, PIECE - p->hi, p->hi)) > 0) p->hi += (size_t)r;
    eta_dec *d = p->hi == PIECE ? open_ram(p->ram, p->size, PIECE, p, phys, rate, frames, err) : NULL;
    *err = NULL;
    if (!d || !part_start(p)) {
        if (d) { d->part = NULL; d->ram = NULL; eta_dec_close(d); }
        part_free(p);
        return NULL;
    }
    size_t enough = (size_t)(d->data - d->ram) + (size_t)*rate * 8 * 2;
    for (bool there = false; !there && !(quit && quit());) {
        part_lock(p);
        there = p->hi >= enough || p->hi == p->size || p->failed;
        part_unlock(p);
        if (!there) part_nap(5);
    }
    return d;
}

/* The place in the file where channel byte `c` is, or the end of its block. */
static size_t place(const eta_dec *d, uint64_t c) { return (size_t)(d->data - d->ram) + (size_t)(d->kind == ETA_DEC_DFF ? c * 2 : c / d->block * d->block * 2); }

/* gone: the file gives nothing any more. From the same look as what is ready, as it can end any moment. */
static uint32_t ready_now(eta_dec *d, bool *gone)
{
    part *p = d->part;
    *gone = false;
    if (!p) return UINT32_MAX;
    uint64_t from = d->pos * 4 / (d->dop ? 2 : 1), reach = 0;   /* bytes of a channel: where the next frame begins, and how far it reaches back */
    if (d->low) {
        from = d->pos * d->step * (d->half ? 2 : 1);
        reach = d->nb / 2 + (d->half ? HALF * d->step : 0);
    }
    size_t at = place(d, from > reach ? from - reach : 0);
    part_lock(p);
    p->at = at < p->size ? at : p->size;
    size_t lo = p->lo, hi = p->hi;
    bool all = hi == p->size && at >= lo;
    *gone = p->failed && !all;
    part_unlock(p);
    if (all) return UINT32_MAX;
    size_t data = (size_t)(d->data - d->ram);
    if (at < lo || hi <= data) return *gone ? UINT32_MAX : 0;
    uint64_t c = (hi - data) / 2, can;   /* bytes of a channel that are there */
    if (d->kind == ETA_DEC_DSF) c = c / d->block * d->block;
    if (!d->low) can = c / 4 * (d->dop ? 2 : 1);
    else can = c < reach ? 0 : (c - reach) / (d->step * (d->half ? 2 : 1)) + 1;
    return can <= d->pos ? *gone ? UINT32_MAX : 0 : can - d->pos < UINT32_MAX ? (uint32_t)(can - d->pos) : UINT32_MAX - 1;
}

uint32_t eta_dec_ready(eta_dec *d) { bool gone; return ready_now(d, &gone); }

/* Silence as this file's frames, n of them. */
static void silence(eta_dec *d, uint8_t *o, uint32_t n)
{
    if (d->low) { memset(o, 0, (size_t)n * d->bpf); return; }
    memset(o, 0x69, (size_t)n * d->bpf);
    for (uint32_t i = 0; d->dop && i < n; i++) o[i * 6 + 2] = o[i * 6 + 5] = (d->pos + d->quiet + i) & 1 ? 0xFA : 0x05;
    d->quiet += n;
}

/* DoP 1.1: each 24-bit sample is a marker byte (0x05 and 0xFA in turn, frame by frame) over 16 DSD bits,
 * the older byte in the middle. Stored as ETA_PHYS_S24_3, so it travels the bit-perfect PCM path. */
void eta_dec_set_dop(eta_dec *d)
{
    if ((d->kind != ETA_DEC_DSF && d->kind != ETA_DEC_DFF) || d->dop || d->low) return;
    d->dop = true;
    d->frames *= 2;
    d->pos *= 2;
    d->bpf = 6;
}

static uint32_t read_there(eta_dec *d, uint8_t *out, uint32_t frames);

uint32_t eta_dec_read(eta_dec *d, uint8_t *out, uint32_t frames)
{
    if (!d->part) return read_there(d, out, frames);
    uint32_t done = 0;
    if (d->gap && (d->quiet & 1) && frames) { silence(d, out, 1); done = 1; }   /* DoP's markers go on in turn */
    bool failed;
    uint32_t ready = ready_now(d, &failed), n = frames - done;
    if (failed) return ready == UINT32_MAX ? done : done + read_there(d, out + (size_t)done * d->bpf, n < ready ? n : ready);   /* what there is, then the end */
    if (d->gap && ready >= d->word_rate / 2) { d->gap = false; d->quiet = 0; }   /* not in crumbs */
    if (!d->gap) {
        uint32_t k = n < ready ? n : ready, got = read_there(d, out + (size_t)done * d->bpf, k);
        done += got;
        if (got < k || k == n) return done;
        d->gap = true;
        d->quiet = 0;
    }
    silence(d, out + (size_t)done * d->bpf, frames - done);
    return frames;
}

static uint32_t read_there(eta_dec *d, uint8_t *out, uint32_t frames)
{
    uint32_t done = 0;
    if (d->kind == ETA_DEC_FLAC) {
        int32_t tmp[2 * 1024];
        uint32_t ob = d->bpf / 2;
        while (done < frames) {
            uint32_t want = frames - done < 1024 ? frames - done : 1024, k = eta_flac_read(&d->flac, tmp, want);
            uint8_t *o = out + (size_t)done * d->bpf;
            for (uint32_t i = 0; i < 2 * k; i++, o += ob) {
                uint32_t v = (uint32_t)tmp[i] << d->shift;
                for (uint32_t b = 0; b < ob; b++) o[b] = (uint8_t)(v >> (8 * b));
            }
            done += k;
            d->pos += k;
            if (k < want) break;
        }
        return done;
    }
    if (d->low) {
        uint32_t w = d->bpf / 2;
        double top = w == 2 ? 32768 : 8388608, s[2];
        for (; done < frames && d->pos < d->frames; done++, d->pos++) {
            pcm_frame(d, (int64_t)d->pos, s);
            for (int c = 0; c < 2; c++) {
                uint32_t v = (uint32_t)eta_round(d->dither ? &d->dice : NULL, s[c] * top, top);
                for (uint32_t b = 0; b < w; b++) *out++ = (uint8_t)(v >> 8 * b);
            }
        }
        return done;
    }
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
    if (d->kind == ETA_DEC_DSF || d->kind == ETA_DEC_DFF) {
        for (; done < frames && d->pos < d->frames; done++, d->pos++) dsd_frame(d, d->pos, out + (size_t)done * 8);
        return done;
    }
    done = d->frames - d->pos < frames ? (uint32_t)(d->frames - d->pos) : frames;
    pcm_read(d, out, done);
    d->pos += done;
    return done;
}

int eta_dec_seek(eta_dec *d, uint64_t frame)
{
    if (d->kind == ETA_DEC_FLAC) {
        if (eta_flac_seek(&d->flac, frame)) return -1;
        d->pos = frame;
        return 0;
    }
    if (frame > d->frames) return -1;
    d->pos = frame;
    eta_dec_ready(d);   /* it is loaded from there on */
    return 0;
}

uint32_t eta_dec_damaged(const eta_dec *d) { return d->kind == ETA_DEC_FLAC ? d->flac.damaged : 0; }

void eta_dec_close(eta_dec *d)
{
    if (!d) return;
    if (d->kind == ETA_DEC_FLAC) eta_flac_close(&d->flac);
    free(d->low);
    if (d->part) {   /* its thread frees the rest */
        part_lock(d->part);
        d->part->quit = true;
        part_unlock(d->part);
    } else free(d->ram);
    free(d);
}
