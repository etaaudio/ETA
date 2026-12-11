/* direct-check: bit-perfect check of ETA Direct. SPDX-License-Identifier: MIT
 *
 * Acts as an ASIO host (eta_direct.c compiled in, no registry or DAW needed),
 * plays a counter for a few seconds and reads it back through the ring as
 * eta-send does (source_drv.c), checking every frame. Touches neither audio
 * devices nor the network. Run eta-send elsewhere or not at all: it would set
 * the clock offset, which is fine. Usage: direct-check [rate] [buffer frames] */
#include "eta_direct.c"
#include <stdlib.h>
#include "source_drv.h"

static Eta *eta;
static uint32_t next_out;   /* the counter the host writes next */

static void on_switch(long half, ASIOBool direct)
{
    (void)direct;
    for (long i = 0; i < eta->frames; i++, next_out++) {
        eta->bufs[0][half][i] = (int32_t)next_out;
        eta->bufs[1][half][i] = (int32_t)~next_out;
    }
}
static void on_rate(double r) { (void)r; }
static long on_msg(long sel, long v, void *m, double *o) { (void)sel; (void)v; (void)m; (void)o; return 0; }

int main(int argc, char **argv)
{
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
    eta->vt->disposeBuffers(eta);
    eta->vt->Release(eta);
    drv_stats after = drv_get_stats();
    printf("direct-check: %u frames checked, %u wrong; %llu resyncs, %llu silent (start-up and Sleep jitter)\n",
           checked, bad, (unsigned long long)(after.resyncs - before.resyncs), (unsigned long long)(after.silent - before.silent));
    return bad || checked < chunk * 100 ? 1 : 0;
}
