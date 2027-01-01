/* eta-send's player (player.c) with the Mac's decoder: Apple's own, as etad has it, so that ALAC, AAC, MP3 and WMA play here too.
 * build.mk gives player.c these names in place of eta_dec_*. SPDX-License-Identifier: MIT */
#include "etad.h"
#include "../../windows/lossy.h"
#include "eta_decode.h"
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

/* macOS keeps 8 KB in a pipe with a name, too little for FLAC at high rates, and 64 KB in one without: a thread carries it over. */
struct carry { int to; char name[1024]; };
static void *carry(void *arg)
{
    struct carry *c = arg;
    static const size_t N = 16384;
    char *b = malloc(N);
    int from = b ? open(c->name, O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
    ssize_t n = 0;
    for (bool gone = from < 0; !gone && !n;) {   /* until ETA Player opens its end. Then it takes the name away, and also when the station was stopped before that */
        gone = access(c->name, F_OK);
        if (!(n = read(from, b, N))) usleep(10000);
    }
    if (n) fcntl(from, F_SETFL, 0);
    if (n < 0) n = read(from, b, N);   /* it is open, and the sound comes later */
    if (n <= 0) write(c->to, "no sound at all", 16);   /* no head of live sound: the player goes on at once, where it waits 5 s for one after an empty end */
    for (; n > 0; n = read(from, b, N)) {
        ssize_t at = 0, k = 0;
        while (at < n && (k = write(c->to, b + at, (size_t)(n - at))) > 0) at += k;
        if (k <= 0) break;   /* the player has stopped: ETA Player learns it from the closed pipe */
    }
    if (from >= 0) close(from);
    close(c->to);
    free(b);
    free(c);
    return NULL;
}
static int station(const char *name)
{
    int p[2];
    pthread_t t;
    struct carry *c = malloc(sizeof *c);
    if (!c || pipe(p)) { free(c); return -1; }
    for (int i = 0; i < 2; i++) fcntl(p[i], F_SETFD, FD_CLOEXEC);
    fcntl(p[1], F_SETNOSIGPIPE, 1);
    c->to = p[1];
    strlcpy(c->name, name, sizeof c->name);
    if (pthread_create(&t, NULL, carry, c)) { close(p[0]); close(p[1]); free(c); return -1; }
    pthread_detach(t);
    return p[0];
}

extern _Atomic bool out_exact;   /* the song that plays is bit-perfect */

eta_dec *out_dec_open(uint8_t *ram, size_t size, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err);
eta_dec *out_dec_open_part(int fd, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err, bool (*quit)(void));
uint32_t out_dec_ready(eta_dec *d);
void out_dec_set_dop(eta_dec *d);
bool out_dec_set_pcm(eta_dec *d, eta_phys phys, uint32_t rate, bool dither);
uint32_t out_dec_read(eta_dec *d, uint8_t *out, uint32_t frames);
int out_dec_seek(eta_dec *d, uint64_t frame);
void out_dec_close(eta_dec *d);

eta_dec *out_dec_open(uint8_t *ram, size_t size, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err)
{
    uint32_t p = 0;
    dec *d;
    char pipe[1024];
    if (size > 9 && size - 9 < sizeof pipe && !memcmp(ram, "ETA-LIVE\n", 9)) {   /* a radio station: this file names the pipe its sound comes through (RadioPlay.swift) */
        memcpy(pipe, ram + 9, size - 9);
        pipe[size - 9] = 0;
        free(ram);
        d = dec_open(station(pipe), &p, rate, frames, err, NULL);
    } else {
        bool pcm = size > 12 && (!memcmp(ram, "RIFF", 4) || !memcmp(ram, "RF64", 4) || !memcmp(ram, "FORM", 4) || !memcmp(ram, "caff", 4));   /* not exact, and yet not lossy: float */
        d = dec_open_mem(ram, size, &p, rate, frames, err);
        if (d && !pcm && !dec_exact(d) && p == ETA_SHM_PHYS_S24_3 && lossy_add(d)) p = ETA_SHM_PHYS_S24_4;
    }
    _Static_assert((int)ETA_SHM_PHYS_S24_3 == (int)ETA_PHYS_S24_3 && (int)ETA_SHM_PHYS_S24_4 == (int)ETA_PHYS_S24_4 && (int)ETA_SHM_PHYS_S32 == (int)ETA_PHYS_S32 && (int)ETA_SHM_PHYS_DSD32 == (int)ETA_PHYS_DSD32, "the same numbers");
    if (d) *phys = (eta_phys)p;
    return (eta_dec *)d;
}
eta_dec *out_dec_open_part(int fd, eta_phys *phys, uint32_t *rate, uint64_t *frames, const char **err, bool (*quit)(void))
{
    uint32_t p;
    dec *d = dec_open_part(fd, &p, rate, frames, quit);
    *err = NULL;
    if (d) *phys = (eta_phys)p;
    return (eta_dec *)d;
}
uint32_t out_dec_ready(eta_dec *d) { return dec_ready((dec *)d); }
void out_dec_set_dop(eta_dec *d) { dec_set_dop((dec *)d); }
bool out_dec_set_pcm(eta_dec *d, eta_phys phys, uint32_t rate, bool dither) { return dec_set_pcm((dec *)d, phys, rate, dither); }
uint32_t out_dec_read(eta_dec *d, uint8_t *out, uint32_t frames)
{
    out_exact = dec_exact((dec *)d);
    uint32_t n = dec_read((dec *)d, out, frames);
    if (lossy_is(d)) lossy_widen(out, n);
    return n;
}
int out_dec_seek(eta_dec *d, uint64_t frame) { return dec_seek((dec *)d, frame); }
void out_dec_close(eta_dec *d) { lossy_gone(d); dec_close((dec *)d); }
