/* direct-check: bit-perfect check of ETA Direct. SPDX-License-Identifier: MIT
 *
 * Acts as an ASIO host (eta_direct.c compiled in, no registry or DAW needed),
 * plays a counter for a few seconds and reads it back through the ring as
 * eta-send does (source_drv.c), checking every frame. Touches neither audio
 * devices nor the network. Run eta-send elsewhere or not at all: it would set
 * the clock offset, which is fine. Usage: direct-check [rate] [buffer frames]
 *
 * direct-check --testsignal <rate> <buffer frames> <seconds> plays ETA's test
 * signal (32-bit, seed 1, after 1 s of silence) the same way and reads nothing back: run eta-send and
 * `eta-rx --verify` on the receiver for an end-to-end check over the network.
 * direct-check --tone <rate> <buffer frames> <seconds> plays a quiet 440 Hz
 * tone (-40 dBFS) instead: safe on a real DAC, for checking each rate plays. */
#include "eta_direct.c"
#include <stdlib.h>
#include "source_drv.h"
#include "eta_testsignal.h"
#include <math.h>

static Eta *eta;
static uint32_t next_out;   /* the counter the host writes next */
static bool testsignal, tone;
static uint64_t ts_pos;
static uint8_t ts_buf[MAX_FRAMES * 8];

static void on_switch(long half, ASIOBool direct)
{
    (void)direct;
    if (tone) {
        for (long i = 0; i < eta->frames; i++, ts_pos++)
            eta->bufs[0][half][i] = eta->bufs[1][half][i] = (int32_t)(0.01 * 2147483647.0 * sin(6.283185307179586 * 440.0 * (double)ts_pos / eta->rate));
        return;
    }
    if (testsignal) {   /* interleaved S32_LE from eta_ts_fill, split into the host's two channel buffers */
        static const eta_ts ts = { 1, 0, 32 };
        static uint64_t lead;   /* 1 s of silence first: eta-send opens the stream on sound, and the preamble must not be cut */
        if (lead < (uint64_t)eta->rate) {
            for (long i = 0; i < eta->frames; i++) eta->bufs[0][half][i] = eta->bufs[1][half][i] = 0;
            lead += (uint64_t)eta->frames;
            return;
        }
        eta_ts_fill(&ts, ETA_FMT_S32_LE, ts_pos, (uint32_t)eta->frames, ts_buf);
        for (long i = 0; i < eta->frames; i++) {
            memcpy(&eta->bufs[0][half][i], ts_buf + i * 8, 4);
            memcpy(&eta->bufs[1][half][i], ts_buf + i * 8 + 4, 4);
        }
        ts_pos += (uint64_t)eta->frames;
        return;
    }
    for (long i = 0; i < eta->frames; i++, next_out++) {
        eta->bufs[0][half][i] = (int32_t)next_out;
        eta->bufs[1][half][i] = (int32_t)~next_out;
    }
}
static void on_rate(double r) { (void)r; }
static long on_msg(long sel, long v, void *m, double *o) { (void)sel; (void)v; (void)m; (void)o; return 0; }

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--testsignal")) { testsignal = true; argv++; argc--; }
    else if (argc > 1 && !strcmp(argv[1], "--tone")) { tone = testsignal = true; argv++; argc--; }   /* testsignal: play only, no read-back */
    double rate = argc > 1 ? atof(argv[1]) : 48000;
    long frames = argc > 2 ? atol(argv[2]) : 256;
    static ASIOCallbacks cb = { on_switch, on_rate, on_msg, NULL };
    ASIOBufferInfo bi[2] = { { 0, 0, { 0 } }, { 0, 1, { 0 } } };
    IClassFactory *f;
    if (DllGetClassObject(&CLSID_EtaDirect, &IID_IClassFactory, (void **)&f) ||
        f->lpVtbl->CreateInstance(f, NULL, &CLSID_EtaDirect, (void **)&eta)) { fprintf(stderr, "direct-check: no driver object\n"); return 1; }
    if (!eta->vt->init(eta, NULL)) { char m[128]; eta->vt->getErrorMessage(eta, m); fprintf(stderr, "direct-check: init: %s\n", m); return 1; }
    if (eta->vt->setSampleRate(eta, rate) || eta->vt->createBuffers(eta, bi, 2, frames, &cb) || eta->vt->start(eta)) {
        fprintf(stderr, "direct-check: can't start at %.0f Hz, %ld frames\n", rate, frames);
        return 1;
    }
    if (testsignal) {
        Sleep((DWORD)((argc > 3 ? atof(argv[3]) : 10) * 1000));
        eta->vt->disposeBuffers(eta);
        printf(tone ? "direct-check: played %llu tone frames at %.0f Hz\n" : "direct-check: played %llu test-signal frames at %.0f Hz\n", (unsigned long long)ts_pos, rate);
        return 0;
    }
    if (drv_open()) return 1;

    uint32_t chunk = (uint32_t)(rate / 100), want = 0, checked = 0, bad = 0;
    uint8_t *out = malloc((size_t)chunk * 8);
    bool synced = false;
    drv_stats before = drv_get_stats();
    for (int t = 0; t < 300; t++) {   /* 3 s in 10 ms reads, roughly eta-send's pace */
        Sleep(10);
        drv_stats s0 = drv_get_stats();
        drv_read(ETA_FMT_S32_LE, out, chunk);
        drv_stats s1 = drv_get_stats();
        if (s1.resyncs != s0.resyncs || s1.silent != s0.silent) { synced = false; continue; }   /* a jump: pick up again */
        for (uint32_t i = 0; i < chunk; i++) {
            uint32_t l, r;
            memcpy(&l, out + i * 8, 4);
            memcpy(&r, out + i * 8 + 4, 4);
            if (!synced) { want = l; synced = true; }
            if (l != want || r != ~want) { if (bad++ < 5) fprintf(stderr, "direct-check: frame %u: %08x %08x, want %08x\n", checked, l, r, want); want = l; }
            want++;
            checked++;
        }
    }
    drv_stats after = drv_get_stats();
    /* A host killed while playing: its clock stops and the ring's running stays set. eta-send must read it as stopped. */
    eta->running = 0;
    WaitForSingleObject(eta->thread, INFINITE);
    CloseHandle(eta->thread);
    eta->thread = NULL;
    drv_get_format();
    Sleep(700);
    bool stale_seen = !drv_get_format().running;
    eta->shm->hdr.running = 0;   /* don't leave the file saying so */
    eta->vt->disposeBuffers(eta);
    eta->vt->Release(eta);
    printf("direct-check: %u frames checked, %u wrong; %llu resyncs, %llu silent (start-up and Sleep jitter)\n",
           checked, bad, (unsigned long long)(after.resyncs - before.resyncs), (unsigned long long)(after.silent - before.silent));
    printf("direct-check: a stopped clock with running set reads as %s\n", stale_seen ? "stopped (ok)" : "RUNNING (bad)");
    return bad || checked < chunk * 100 || !stale_seen ? 1 : 0;
}
