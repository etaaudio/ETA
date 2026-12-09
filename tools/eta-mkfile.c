/* eta-mkfile: test-signal files (design item 33). SPDX-License-Identifier: MIT
 *
 * Writes the shared test signal (sync preamble, then signal) as a WAV that a
 * player can play, or as headerless samples for eta-send --file. eta-rx
 * --verify then checks every sample that arrives.
 * ponytail: DoP WAV and DSF come with M6. */
#include "eta_testsignal.h"
#include <errno.h>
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

static void usage(void)
{
    fprintf(stderr, "usage: eta-mkfile --format S16|S24|S32 --rate <Hz> --seconds <n> [--seed <n>] [--raw] --out <path>\n"
                    "  WAV by default (24-bit is packed 3-byte); --raw writes headerless samples for eta-send --file.\n");
    exit(2);
}

int main(int argc, char **argv)
{
    static const struct option o[] = {
        { "format", 1, 0, 'f' }, { "rate", 1, 0, 'r' }, { "seconds", 1, 0, 's' }, { "seed", 1, 0, 'S' },
        { "raw", 0, 0, 'R' }, { "out", 1, 0, 'o' }, { 0, 0, 0, 0 },
    };
    eta_ts ts = { 1, 0, 0 };
    eta_format f = 0;
    uint32_t rate = 0;
    double seconds = 0;
    int raw = 0, c;
    while ((c = getopt_long(argc, argv, "", o, NULL)) != -1) {
        switch (c) {
        case 'f':
            if (!strcmp(optarg, "S16")) { f = ETA_FMT_S16_LE; ts.bits = 16; }
            else if (!strcmp(optarg, "S24")) { f = ETA_FMT_S24_3LE; ts.bits = 24; }
            else if (!strcmp(optarg, "S32")) { f = ETA_FMT_S32_LE; ts.bits = 32; }
            else if (!strcmp(optarg, "DOP") || !strcmp(optarg, "DSF")) { fprintf(stderr, "eta-mkfile: %s comes with DSD support (M6)\n", optarg); return 2; }
            else usage();
            break;
        case 'r': rate = (uint32_t)strtoul(optarg, NULL, 10); break;
        case 's': seconds = strtod(optarg, NULL); break;
        case 'S': ts.seed = strtoull(optarg, NULL, 0); break;
        case 'R': raw = 1; break;
        case 'o': path = optarg; break;
        default: usage();
        }
    }
    if (!f || !rate || seconds <= 0 || !path || optind != argc) usage();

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
