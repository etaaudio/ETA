/* A queue of lossy and lossless songs of the same rate, through eta-send's player and the decoder of windows/lossy.c: only the lossy ones may play at four times their rate,
 * so the two never share a stream, and lossy ones after each other have no gap.
 *     lossy_test <empty folder>. SPDX-License-Identifier: MIT */
#include "../windows/lossy.h"
#include "player.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
static void le(FILE *f, uint32_t v, int n) { for (int i = 0; i < n; i++) fputc((int)(v >> 8 * i & 255), f); }
enum { N = 100003 };
static uint8_t pcm[3][N * 6];
static void song(const char *p, int k, bool lossy) {
    uint32_t x = 7 + (uint32_t)k, size = N * 6; FILE *f = fopen(p, "wb");
    for (uint32_t i = 0; i < size; i++) { x = x * 1664525 + 1013904223; pcm[k][i] = (uint8_t)(x >> 24); }
    fwrite("RIFF", 1, 4, f); le(f, 36 + size + (lossy ? 8 : 0), 4); fwrite("WAVEfmt ", 1, 8, f); le(f, 16, 4); le(f, 1, 2); le(f, 2, 2); le(f, 44100, 4); le(f, 44100 * 6, 4); le(f, 6, 2); le(f, 24, 2); fwrite("data", 1, 4, f); le(f, size, 4);
    fwrite(pcm[k], 1, size, f); if (lossy) fwrite(LOSSY_MARK, 1, 8, f); fclose(f); }
int main(int argc, char **argv)
{
    assert(argc == 2 && !chdir(argv[1]));
    song("a.wav", 0, true); song("b.wav", 1, false); song("c.wav", 2, true);
    char r[500], cmd[2000];
    snprintf(cmd, sizeof cmd, "play files 0\t%s/a.wav\t%s/b.wav\t%s/c.wav\t%s/a.wav", argv[1], argv[1], argv[1], argv[1]);
    player_init(); player_command(cmd, &(player_who){ 0 }, r, sizeof r); assert(strstr(r, "\"ok\":true"));
    const int order[4] = { 0, 1, 2, 0 }; const eta_phys want[4] = { ETA_PHYS_S24_4, ETA_PHYS_S24_3, ETA_PHYS_S24_4, ETA_PHYS_S24_4 };
    size_t at = 0; int s = 0, streams = 0; eta_phys last = ETA_PHYS_DSD32;
    static uint8_t b[512 * 8];
    for (int idle = 0; s < 4 && idle < 500;) {
        eta_phys p; uint32_t rate;
        if (!player_want(&p, &rate)) { usleep(10000); idle++; continue; }
        if (p != last) { streams++; last = p; }
        uint32_t k = player_read(b, 512), w = p == ETA_PHYS_S24_4 ? 4 : 3;
        for (uint32_t i = 0; i < 2 * k; i++) {
            assert(p == want[s]); assert(!memcmp(b + w * i, pcm[order[s]] + 3 * at, 3)); if (w == 4) assert(b[w * i + 3] == (b[w * i + 2] & 0x80 ? 255 : 0));
            if (++at == 2 * N) { at = 0; s++; }
        }
    }
    assert(s == 4 && streams == 3); puts("ok   lossy and lossless songs in one queue: every sample, and each kind in a stream of its own");
    return 0;
}
