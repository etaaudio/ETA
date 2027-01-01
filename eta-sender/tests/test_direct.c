/* ETA Direct in several programs at once: its own code writes the ring, eta-send's own (source_drv.c) reads it, on a
 * pretend clock (win_stub.h). SPDX-License-Identifier: MIT */
#include "win_stub.h"
#include "eta_direct.c"
#include "source_drv.h"

uint64_t win_ms = 1000000;
_Alignas(4096) unsigned char win_file[sizeof(eta_direct_shm)];
void Sleep(unsigned long ms) { win_ms += ms; }
int MessageBoxA(HWND w, const char *text, const char *title, UINT flags) { (void)w; (void)text; (void)title; (void)flags; return 0; }

enum { NOBODY, A, B, C, OLD };   /* OLD: a program that still has ETA Direct 2.3.0 loaded */
static struct { Eta *e; double due; bool held; } p[OLD];   /* every sample a program plays is its number */
static unsigned ms_of[OLD + 1];   /* since the last run() began: ms of each that eta-send got */
static bool old_plays;
#define check(x) do { if (!(x)) { printf("line %d: %s; got %u ms of silence, %u of A, %u of B, %u of C, %u of the old one\n", __LINE__, #x, ms_of[0], ms_of[1], ms_of[2], ms_of[3], ms_of[4]); exit(1); } } while (0)

static void load(int i)
{
    IClassFactory *f;
    check(!DllGetClassObject(&CLSID_EtaDirect, &IID_IClassFactory, (void **)&f) && !f->lpVtbl->CreateInstance(f, NULL, &CLSID_EtaDirect, (void **)&p[i].e));
    check(p[i].e->vt->init(p[i].e, NULL));
}

static void start(int i, double rate, long frames)
{
    static ASIOCallbacks cb;   /* never called: no clock thread here */
    ASIOBufferInfo bi[2] = { { 0, 0, { 0 } }, { 0, 1, { 0 } } };
    Eta *e = p[i].e;
    check(!e->vt->setSampleRate(e, rate) && !e->vt->createBuffers(e, bi, 2, frames, &cb));
    for (long n = 0; n < frames * 4; n++) ((int32_t *)e->alloc)[n] = i;
    check(!e->vt->start(e));
    p[i].due = 0;
}

static void stop(int i) { p[i].e->vt->stop(p[i].e); }

/* 2.3.0 (new_gen, publish and a_init of that version): asks nobody, 48 frames at a time. */
static void old_gen(bool running)
{
    eta_drv_read *h = &((eta_direct_shm *)win_file)->hdr;
    h->rate = 48000; h->channels = 2; h->bits = h->valid_bits = 32; h->block_align = 8; h->block = 48; h->write_pos = 0;
    h->gen = 0x80000000u | ((h->gen + 1) & 0x7fffffffu);
    h->running = old_plays = running;
}
static void old_write(void)
{
    eta_direct_shm *m = (eta_direct_shm *)win_file;
    for (int i = 0; i < 96; i++) memcpy(m->ring + ((m->hdr.write_pos + (unsigned)i * 4) & (ETA_DRV_RING_BYTES - 1)), &(int32_t){ OLD }, 4);
    m->hdr.write_pos += 48 * 8;
}
static void old_load(void) { ((eta_direct_shm *)win_file)->hdr.running = 0; }

/* Every program that plays writes its buffers, eta-send reads 1 ms at a time. */
static void run(int ms)
{
    memset(ms_of, 0, sizeof ms_of);
    for (int t = 0; t < ms; t++) {
        win_ms++;
        if (old_plays) old_write();
        for (int i = A; i <= C; i++) {
            Eta *e = p[i].e;
            if (e && e->running && !p[i].held) for (p[i].due += e->rate / 1000; p[i].due >= e->frames; p[i].due -= e->frames) publish(e, 0);
        }
        static int32_t out[2 * 192];
        drv_format f = drv_get_format();
        uint32_t n = f.rate / 1000;
        drv_read(ETA_FMT_S32_LE, (uint8_t *)out, n, 0);
        for (uint32_t i = 1; i < 2 * n; i++) check(!out[i] || out[i] == out[0]);   /* never two programs in one ms */
        ms_of[f.running ? out[0] : NOBODY]++;   /* not running: eta-send ends the stream */
    }
}

int main(void)
{
    setenv("LOCALAPPDATA", ".", 1);
    load(A);
    start(A, 48000, 480);
    check(!drv_open());
    run(1000);
    check(ms_of[A] > 950 && ms_of[A] + ms_of[NOBODY] == 1000);

    load(B);   /* a program that only looks which drivers there are */
    run(1000);
    check(ms_of[A] == 1000);
    old_load();
    run(1000);
    check(ms_of[A] > 950);

    start(B, 96000, 960);   /* the last one to start is heard, at its rate */
    run(1000);
    check(ms_of[B] > 950 && !ms_of[A] && drv_get_format().rate == 96000);
    stop(B);   /* and when it stops, the other again */
    run(1000);
    check(ms_of[A] > 400 && !ms_of[B] && drv_get_format().rate == 48000);
    start(B, 96000, 960);
    run(100);
    stop(A);   /* the one not heard */
    run(1000);
    check(ms_of[B] == 1000);

    start(A, 48000, 480);
    stop(B);
    run(300);
    start(B, 192000, 960);   /* a player goes to a song of another rate: nobody comes between */
    run(1000);
    check(ms_of[B] > 950 && !ms_of[A]);
    load(C);
    stop(B);
    run(400);
    start(C, 44100, 8192);   /* its first buffer comes later than half a second after B's stop */
    run(3000);
    check(ms_of[C] > 2000 && !ms_of[A] && drv_get_format().rate == 44100);

    p[C].held = true;   /* held up for 2 s: silence, and then its sound again */
    run(2000);
    check(!ms_of[A] && !drv_get_format().running);
    p[C].held = false;
    run(1000);
    check(ms_of[C] > 500);
    p[C].held = true;   /* dead: running stays set */
    run(4000);
    check(!ms_of[A] && ms_of[NOBODY] > 3500);
    run(3000);
    check(ms_of[A] > 1500);

    old_gen(true);   /* the older one starts, and stops */
    run(1000);
    check(ms_of[OLD] > 950 && !ms_of[A]);
    old_gen(false);
    run(1000);
    check(ms_of[A] > 400 && !ms_of[OLD]);

    p[A].held = true;   /* the last one died, another program loads: its last sound isn't played over and over */
    run(1000);
    p[B].e->vt->Release(p[B].e);
    load(B);
    run(1000);
    check(ms_of[NOBODY] == 1000 && !drv_get_format().running);
    for (int i = A; i <= C; i++) p[i].e->vt->Release(p[i].e);
    puts("ETA Direct in several programs: ok");
    return 0;
}
