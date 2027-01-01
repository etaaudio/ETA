/* eta-mkfile: test-signal files (design item 33). SPDX-License-Identifier: MIT
 *
 * Writes the shared test signal (sync preamble, then signal) as a WAV that a
 * player can play, or as headerless samples for eta-send --file. eta-rx
 * --verify then checks every sample that arrives.
 *
 * DSF and DFF (--rate is the DSD rate, e.g. 2822400 for DSD64): the test signal as
 * native DSD words (each 32-bit word one signal sample; eta-rx --verify checks it, but it
 * is noise, never for a real DAC), or with --tone a quiet 440 Hz tone (-40 dB, a 2nd-order
 * sigma-delta: fine for checking that a DAC plays DSD, not for listening tests).
 * ponytail: DoP WAV comes with DoP sending. */
#include "eta_testsignal.h"
#include <errno.h>
#include <math.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FILE *out;
static const char *path;

static void die(const char *why)
{
    fprintf(stderr, "eta-mkfile: %s\n", why);
    if (out) { fclose(out); remove(path); }   /* never leave a partial file */
    exit(1);
}

static void put(const void *p, size_t n) { if (fwrite(p, 1, n, out) != n) die(strerror(errno)); }
static void put16(uint32_t v) { uint8_t b[2] = { (uint8_t)v, (uint8_t)(v >> 8) }; put(b, 2); }
static void put32(uint32_t v) { uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; put(b, 4); }

static void be32w(uint32_t v) { uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; put(b, 4); }
static void be64w(uint64_t v) { be32w((uint32_t)(v >> 32)); be32w((uint32_t)v); }
static void le64w(uint64_t v) { put32((uint32_t)v); put32((uint32_t)(v >> 32)); }

/* DSD: words frames of [L word][R word], 4 bytes each big-endian, oldest bit at the top, written as DSF or DFF. */
static int write_dsd(int dff, uint32_t fs, uint64_t words, const eta_ts *ts, int tone)
{
    uint64_t per_ch = words * 4;
    uint8_t *ch[2] = { malloc(per_ch + 4096), malloc(per_ch + 4096) };
    if (!ch[0] || !ch[1]) die("out of memory");
    static uint8_t buf[8192 * 8];
    double i1[2] = { 0 }, i2[2] = { 0 }, y[2] = { 1, 1 };
    for (uint64_t pos = 0; pos < words;) {
        uint32_t n = words - pos < 8192 ? (uint32_t)(words - pos) : 8192;
        if (tone) {
            for (uint32_t i = 0; i < n; i++)
                for (int c = 0; c < 2; c++) {
                    uint32_t w = 0;
                    for (int k = 0; k < 32; k++) {   /* 2nd-order sigma-delta: two integrators, 1-bit quantizer */
                        double t = (double)((pos + i) * 32 + (uint64_t)k) / fs, x = 0.005 * sin(6.283185307179586 * 440.0 * t);
                        i1[c] += x - y[c];
                        i2[c] += i1[c] - y[c];
                        y[c] = i2[c] >= 0 ? 1 : -1;
                        w = w << 1 | (y[c] > 0);
                    }
                    uint8_t *p = buf + (size_t)i * 8 + (size_t)c * 4;
                    p[0] = (uint8_t)(w >> 24); p[1] = (uint8_t)(w >> 16); p[2] = (uint8_t)(w >> 8); p[3] = (uint8_t)w;
                }
        } else if (eta_ts_fill(ts, ETA_FMT_DSD_U32_BE, pos, n, buf)) die("test signal refused the format");
        for (uint32_t i = 0; i < n; i++)
            for (int c = 0; c < 2; c++) memcpy(ch[c] + (pos + i) * 4, buf + (size_t)i * 8 + (size_t)c * 4, 4);
        pos += n;
    }
    if (dff) {   /* DSDIFF 1.5: FVER, PROP/SND (FS, CHNL, CMPR), DSD; bytes interleaved L R, MSB first */
        static const char cname[] = "not compressed";
        uint64_t prop = 4 + (12 + 4) + (12 + 10) + (12 + 20), data = per_ch * 2;
        put("FRM8", 4); be64w(4 + (12 + 4) + (12 + prop) + 12 + data + (data & 1)); put("DSD ", 4);
        put("FVER", 4); be64w(4); be32w(0x01050000);
        put("PROP", 4); be64w(prop); put("SND ", 4);
        put("FS  ", 4); be64w(4); be32w(fs);
        put("CHNL", 4); be64w(10); put("\0\2", 2); put("SLFT", 4); put("SRGT", 4);
        put("CMPR", 4); be64w(19); put("DSD ", 4); put("\16", 1); put(cname, 14); put("\0", 1);   /* 19 bytes + pad */
        put("DSD ", 4); be64w(data);
        for (uint64_t i = 0; i < per_ch; i++) { put(ch[0] + i, 1); put(ch[1] + i, 1); }
    } else {   /* DSF: 1 bit per sample, LSB first, 4096-byte blocks per channel in turn, last block padded */
        static uint8_t rev[256];
        for (int i = 0; i < 256; i++) { int r = 0; for (int k = 0; k < 8; k++) if (i >> k & 1) r |= 0x80 >> k; rev[i] = (uint8_t)r; }
        uint64_t blocks = (per_ch + 4095) / 4096, data = blocks * 4096 * 2;
        for (int c = 0; c < 2; c++) {
            memset(ch[c] + per_ch, 0x69, blocks * 4096 - per_ch);   /* padding: DSD silence */
            for (uint64_t i = 0; i < blocks * 4096; i++) ch[c][i] = rev[ch[c][i]];
        }
        put("DSD ", 4); le64w(28); le64w(28 + 52 + 12 + data); le64w(0);
        put("fmt ", 4); le64w(52); put32(1); put32(0); put32(2); put32(2); put32(fs); put32(1); le64w(words * 32); put32(4096); put32(0);
        put("data", 4); le64w(12 + data);
        for (uint64_t b = 0; b < blocks; b++) { put(ch[0] + b * 4096, 4096); put(ch[1] + b * 4096, 4096); }
    }
    free(ch[0]);
    free(ch[1]);
    return 0;
}

static void usage(void)
{
    fprintf(stderr, "usage: eta-mkfile --format S16|S24|S32 --rate <Hz> --seconds <n> [--seed <n>] [--raw] --out <path>\n"
                    "       eta-mkfile --format DSF|DFF --rate <DSD rate, e.g. 2822400> --seconds <n> [--seed <n> | --tone] --out <path>\n"
                    "  WAV by default (24-bit is packed 3-byte); --raw writes headerless samples for eta-send --file.\n");
    exit(2);
}

int main(int argc, char **argv)
{
    static const struct option o[] = {
        { "format", 1, 0, 'f' }, { "rate", 1, 0, 'r' }, { "seconds", 1, 0, 's' }, { "seed", 1, 0, 'S' },
        { "raw", 0, 0, 'R' }, { "out", 1, 0, 'o' }, { "tone", 0, 0, 'T' }, { 0, 0, 0, 0 },
    };
    eta_ts ts = { 1, 0, 0 };
    eta_format f = 0;
    uint32_t rate = 0;
    double seconds = 0;
    int raw = 0, dsd = 0, tone = 0, c;
    while ((c = getopt_long(argc, argv, "", o, NULL)) != -1) {
        switch (c) {
        case 'f':
            if (!strcmp(optarg, "S16")) { f = ETA_FMT_S16_LE; ts.bits = 16; }
            else if (!strcmp(optarg, "S24")) { f = ETA_FMT_S24_3LE; ts.bits = 24; }
            else if (!strcmp(optarg, "S32")) { f = ETA_FMT_S32_LE; ts.bits = 32; }
            else if (!strcmp(optarg, "DSF") || !strcmp(optarg, "DFF")) { f = ETA_FMT_DSD_U32_BE; ts.bits = 32; dsd = optarg[1] == 'S' ? 1 : 2; }
            else if (!strcmp(optarg, "DOP")) { fprintf(stderr, "eta-mkfile: DOP comes with DoP sending\n"); return 2; }
            else usage();
            break;
        case 'r': rate = (uint32_t)strtoul(optarg, NULL, 10); break;
        case 's': seconds = strtod(optarg, NULL); break;
        case 'S': ts.seed = strtoull(optarg, NULL, 0); break;
        case 'R': raw = 1; break;
        case 'o': path = optarg; break;
        case 'T': tone = 1; break;
        default: usage();
        }
    }
    if (!f || !rate || seconds <= 0 || !path || optind != argc || (tone && !dsd) || (dsd && raw)) usage();
    if (dsd) {
        if (rate % 32 || rate < 2822400) die("--rate for DSF/DFF is the DSD rate: 2822400 (DSD64), 5644800, 11289600, ...");
        uint64_t words = (uint64_t)(seconds * rate / 32);
        if (!tone && words < ETA_TS_PREAMBLE) die("too short: the sync preamble alone is 1024 words");
        if (!(out = fopen(path, "wb"))) { perror(path); return 1; }
        write_dsd(dsd == 2, rate, words, &ts, tone);
        if (fclose(out)) { out = NULL; remove(path); perror(path); return 1; }
        printf("%s: %s DSD%u, %.2f s, %s\n", path, dsd == 2 ? "DFF" : "DSF", rate / 44100, (double)words * 32 / rate,
               tone ? "440 Hz tone at -40 dB" : "test signal (noise: only for eta-rx --verify)");
        return 0;
    }

    uint16_t bpf = eta_bytes_per_frame(f);
    uint64_t frames = (uint64_t)(seconds * rate);
    if (frames < ETA_TS_PREAMBLE) die("too short: the sync preamble alone is 1024 frames");
    uint64_t data = frames * bpf;
    int ext = ts.bits > 16;                      /* WAVE_FORMAT_EXTENSIBLE for 24 and 32 bit */
    uint32_t fmt_len = ext ? 40 : 16;
    if (!raw && 4 + 8 + fmt_len + 8 + data > 0xFFFFFFFFull) die("over 4 GiB: WAV can't hold it (use fewer seconds, or --raw)");

    if (!(out = fopen(path, "wb"))) { perror(path); return 1; }
    if (!raw) {
        put("RIFF", 4); put32((uint32_t)(4 + 8 + fmt_len + 8 + data)); put("WAVE", 4);
        put("fmt ", 4); put32(fmt_len);
        put16(ext ? 0xFFFE : 1); put16(2); put32(rate); put32(rate * bpf); put16(bpf); put16((uint16_t)(bpf / 2 * 8));
        if (ext) {
            static const uint8_t pcm_guid[16] = { 1, 0, 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 };
            put16(22); put16(ts.bits); put32(0x3);   /* cbSize, valid bits, front left | front right */
            put(pcm_guid, 16);
        }
        put("data", 4); put32((uint32_t)data);
    }
    static uint8_t buf[8192 * 8];
    for (uint64_t pos = 0; pos < frames;) {
        uint32_t n = frames - pos < 8192 ? (uint32_t)(frames - pos) : 8192;
        if (eta_ts_fill(&ts, f, pos, n, buf)) die("test signal refused the format");
        put(buf, (size_t)n * bpf);
        pos += n;
    }
    if (fclose(out)) { out = NULL; remove(path); perror(path); return 1; }
    printf("%s: %s %u-bit %u Hz, %.2f s (%llu frames, seed %llu)\n", path, raw ? "raw" : "WAV", ts.bits, rate,
           (double)frames / rate, (unsigned long long)frames, (unsigned long long)ts.seed);
    return 0;
}
