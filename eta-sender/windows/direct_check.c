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
 * tone (-40 dBFS) instead: safe on a real DAC, for checking each rate plays.
 *
 * direct-check --programs: programs that use eta-direct.dll (the one beside this) start, end and are killed, and
 * eta-send must get the right one. They are this program again, with --load or --play <number> <rate> <frames> <event>. */
#include "eta_direct.c"
#include <stdlib.h>
#include "source_drv.h"
#include "eta_testsignal.h"
#include <math.h>

static Eta *eta;
static uint32_t next_out;   /* the counter the host writes next */
static bool testsignal, tone;
static ASIOBufferInfo bi[2] = { { 0, 0, { 0 } }, { 0, 1, { 0 } } };
static long frames = 256;
static int32_t number;      /* --play: every sample is this */
static uint64_t ts_pos;
static uint8_t ts_buf[MAX_FRAMES * 8];

static void on_switch(long half, ASIOBool direct)
{
    (void)direct;
    if (number) {
        for (long i = 0; i < frames; i++) ((int32_t *)bi[0].buffers[half])[i] = ((int32_t *)bi[1].buffers[half])[i] = number;
        return;
    }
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

/* ---- --programs ---- */

typedef struct { HANDLE process, end; } program;

static program run(const char *args, int n)
{
    char exe[MAX_PATH], cmd[MAX_PATH + 100];
    SECURITY_ATTRIBUTES inherit = { sizeof inherit, NULL, TRUE };
    STARTUPINFOA si = { .cb = sizeof si };
    PROCESS_INFORMATION pi = { 0 };
    HANDLE end = CreateEventA(&inherit, TRUE, FALSE, NULL);
    GetModuleFileNameA(NULL, exe, sizeof exe);
    snprintf(cmd, sizeof cmd, n ? "\"%s\" --play %d %s %llu" : "\"%s\" --load", exe, n, args, (unsigned long long)(uintptr_t)end);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) { fprintf(stderr, "direct-check: can't start %s (%lu)\n", cmd, GetLastError()); exit(1); }
    return (program){ pi.hProcess, end };
}

static bool ended(program p)   /* by itself, as a DAW that is closed */
{
    DWORD code = 1;
    SetEvent(p.end);
    if (WaitForSingleObject(p.process, 10000) || !GetExitCodeProcess(p.process, &code) || code) { printf("FAIL  a program ended with %lu\n", code); return false; }
    return true;
}

/* As eta-send: true once half a second is all of program n (0: nothing plays), within 10 s. */
static bool arrives(int n, const char *when)
{
    static int32_t out[2 * 14112];   /* 10 ms at the highest rate */
    int ms[4] = { 0 }, in_a_row = 0;
    for (uint64_t end = GetTickCount64() + 10000; GetTickCount64() < end;) {
        Sleep(10);
        drv_format f = drv_get_format();
        uint32_t k = f.rate / 100;
        memset(out, 0, sizeof out);
        drv_read(ETA_FMT_S32_LE, (uint8_t *)out, k, 0);
        int32_t who = f.running ? out[0] : 0;
        bool whole = who >= 0 && who < 4;
        for (uint32_t i = 0; i < 2 * k && whole && f.running; i++) whole = out[i] == who;
        if (whole) ms[who] += 10;
        in_a_row = whole && who == n ? in_a_row + 10 : 0;
        if (in_a_row == 500) { printf("ok    %s\n", when); return true; }
    }
    printf("FAIL  %s; in 10 s eta-send got %d ms of silence, %d of program 1, %d of 2\n", when, ms[0], ms[1], ms[2]);
    return false;
}

static int programs(void)
{
    if (drv_open()) return 1;
    program one = run("48000 480", 1);
    bool ok = arrives(1, "program 1 plays, and is heard");
    ok &= ended(run("", 0));
    ok &= arrives(1, "another program only loaded the driver: 1 is still heard");
    program two = run("96000 512", 2);
    ok &= arrives(2, "program 2 starts: it is heard");
    ok &= ended(two);
    ok &= arrives(1, "2 ends: 1 is heard again");
    two = run("96000 512", 2);
    ok &= arrives(2, "2 starts again: it is heard");
    ok &= ended(one);
    ok &= arrives(2, "1 ends, unheard: 2 is still heard");
    one = run("48000 8192", 1);
    ok &= arrives(1, "1 starts again, with the largest buffer: it is heard");
    TerminateProcess(one.process, 1);
    ok &= arrives(2, "1 is killed while it plays: 2 is heard again");
    ok &= ended(two);
    ok &= arrives(0, "2 ends: nothing plays");
    printf("direct-check: %s\n", ok ? "several programs: ok" : "several programs: FAILED");
    return !ok;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    typedef HRESULT (WINAPI *factory_fn)(REFCLSID, REFIID, void **);
    factory_fn get = DllGetClassObject;
    bool load = argc > 1 && !strcmp(argv[1], "--load");
    if (argc > 1 && !strcmp(argv[1], "--programs")) return programs();
    if (argc > 5 && !strcmp(argv[1], "--play")) { number = atoi(argv[2]); argv += 2; argc -= 2; }
    if (load || number) {
        HMODULE dll = LoadLibraryA("eta-direct.dll");
        if (!dll) { fprintf(stderr, "direct-check: can't load eta-direct.dll (%lu)\n", GetLastError()); return 1; }
        get = (factory_fn)(void (*)(void))GetProcAddress(dll, "DllGetClassObject");
    }
    if (argc > 1 && !strcmp(argv[1], "--testsignal")) { testsignal = true; argv++; argc--; }
    else if (argc > 1 && !strcmp(argv[1], "--tone")) { tone = testsignal = true; argv++; argc--; }   /* testsignal: play only, no read-back */
    double rate = argc > 1 && !load ? atof(argv[1]) : 48000;
    if (argc > 2) frames = atol(argv[2]);
    static ASIOCallbacks cb = { on_switch, on_rate, on_msg, NULL };
    IClassFactory *f;
    if (!get || get(&CLSID_EtaDirect, &IID_IClassFactory, (void **)&f) ||
        f->lpVtbl->CreateInstance(f, NULL, &CLSID_EtaDirect, (void **)&eta)) { fprintf(stderr, "direct-check: no driver object\n"); return 1; }
    if (!eta->vt->init(eta, NULL)) { char m[128]; eta->vt->getErrorMessage(eta, m); fprintf(stderr, "direct-check: init: %s\n", m); return 1; }
    if (load) { eta->vt->Release(eta); return 0; }
    if (eta->vt->setSampleRate(eta, rate) || eta->vt->createBuffers(eta, bi, 2, frames, &cb) || eta->vt->start(eta)) {
        fprintf(stderr, "direct-check: can't start at %.0f Hz, %ld frames\n", rate, frames);
        return 1;
    }
    if (number) {
        WaitForSingleObject((HANDLE)(uintptr_t)strtoull(argv[3], NULL, 10), 100000);   /* never outlives a run that failed */
        eta->vt->disposeBuffers(eta);
        eta->vt->Release(eta);
        return 0;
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
        if (t % 10 == 0) drv_get_format();   /* every 100 ms, as eta-send: drv_read goes by it */
        drv_stats s0 = drv_get_stats();
        drv_read(ETA_FMT_S32_LE, out, chunk, 0);
        drv_stats s1 = drv_get_stats();
        if (s1.resyncs != s0.resyncs || s1.silent != s0.silent) { synced = false; continue; }   /* a jump: pick up again */
        for (uint32_t i = 0; i < chunk; i++) {
            uint32_t l, r;
            memcpy(&l, out + i * 8, 4);
            memcpy(&r, out + i * 8 + 4, 4);
            if (!synced && l == r) continue;   /* the silent buffer before the host's first */
            if (!synced) { want = l; synced = true; }
            if (l != want || r != ~want) { if (bad++ < 5) fprintf(stderr, "direct-check: frame %u: %08x %08x, want %08x\n", checked, l, r, want); want = l; }
            want++;
            checked++;
        }
    }
    drv_stats after = drv_get_stats();
    /* The host goes on at another rate: silence until drv_get_format() was asked, never its samples. */
    bool quiet = !eta->vt->setSampleRate(eta, rate == 96000 ? 48000 : 96000);
    for (int t = 0; t < 20; t++) {
        Sleep(10);
        memset(out, 1, (size_t)chunk * 8);
        drv_read(ETA_FMT_S32_LE, out, chunk, 0);
        for (uint32_t i = 0; i < chunk * 8; i++) quiet &= !out[i];
    }
    quiet &= drv_get_format().rate == (rate == 96000 ? 48000 : 96000);
    /* A DAC to 192 kHz: the host is told no above it; every rate while no DAC is known. */
    eta_caps dac = { .n = 2, .e = { { .format = ETA_FMT_S32_LE, .rate = 48000 }, { .format = ETA_FMT_S32_LE, .rate = 192000 } } };
    unsigned was = eta->shm->takes;
    drv_takes(&dac);
    bool told = !eta->vt->canSampleRate(eta, 192000) && eta->vt->canSampleRate(eta, 384000) && eta->vt->setSampleRate(eta, 384000) && eta->vt->canSampleRate(eta, 44100);
    dac.n = 0;
    drv_takes(&dac);
    told &= !eta->vt->canSampleRate(eta, 384000);
    eta->shm->takes = was;   /* eta-send may run */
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
    printf("direct-check: after a change of rate the old stream gets %s; rates the DAC doesn't take are %s\n", quiet ? "silence (ok)" : "SOUND (bad)", told ? "refused (ok)" : "NOT refused (bad)");
    return bad || checked < chunk * 100 || !stale_seen || !quiet || !told ? 1 : 0;
}
