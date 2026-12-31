/* The library itself, as the audio service has it: loaded with dlopen, and called through the interface it gives. SPDX-License-Identifier: MIT */
#include <dlfcn.h>
#include <malloc.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "mac.h"

void rig_ours(AudioServerPlugInDriverRef (*make)(void), int (*trap)(void));
void rig_random(uint64_t seed, int steps, int wild);
void rig_volumes(int from, int step);
void rig_impossible(void);
void rig_281(void);
void rig_saw(void);

static void *(*create)(CFAllocatorRef, CFUUIDRef);
static AudioServerPlugInDriverRef ours(void) { return create(NULL, kAudioServerPlugInTypeUUID); }

/* allocations of one thread */
extern void *__libc_malloc(size_t), *__libc_calloc(size_t, size_t), *__libc_realloc(void *, size_t);
static __thread long allocated;
void *malloc(size_t n) { allocated++; return __libc_malloc(n); }
void *calloc(size_t n, size_t m) { allocated++; return __libc_calloc(n, m); }
void *realloc(void *p, size_t n) { allocated++; return __libc_realloc(p, n); }

static AudioServerPlugInDriverRef D;
static long count;
static void *io_thread(void *a)   /* a new thread, as the host's is: its first calls into the library */
{
    static float buf[1024];
    AudioServerPlugInIOCycleInfo c = { 0 };
    Float64 s; UInt64 h, seed; Boolean will, in_place;
    M = &macs[1];
    long before = allocated;
    for (int i = 0; i < 1000; i++) {
        M->now += 5000000;
        (*D)->GetZeroTimeStamp(D, 2, 0, &s, &h, &seed);
        (*D)->WillDoIOOperation(D, 2, 0, kAudioServerPlugInIOOperationWriteMix, &will, &in_place);
        (*D)->BeginIOOperation(D, 2, 0, kAudioServerPlugInIOOperationWriteMix, 512, &c);
        c.mOutputTime.mSampleTime = i * 512.0;
        (*D)->DoIOOperation(D, 2, 3, 0, kAudioServerPlugInIOOperationProcessMix, 512, &c, buf, NULL);
        (*D)->DoIOOperation(D, 2, 3, 0, kAudioServerPlugInIOOperationWriteMix, 512, &c, buf, NULL);
        (*D)->EndIOOperation(D, 2, 0, kAudioServerPlugInIOOperationWriteMix, 512, &c);
    }
    count = allocated - before;
    return a;
}
/* ---- all three kinds of threads at once, for a second ---- */
static volatile bool over;
static int (*trap)(void);
static long traps, sounded;
static OSStatus quiet_change(AudioServerPlugInHostRef h, AudioObjectID o, UInt32 n, const AudioObjectPropertyAddress *a) { (void)h; (void)o; (void)n; (void)a; return 0; }
static OSStatus quiet_ask(AudioServerPlugInHostRef h, AudioObjectID o, UInt64 c, void *i) { (void)h; (void)o; (void)c; (void)i; return 0; }
static const AudioServerPlugInHostInterface quiet = { quiet_change, NULL, NULL, NULL, quiet_ask };
static void *asker(void *a)
{
    static const uint32_t what[] = { kAudioDevicePropertyAvailableNominalSampleRates, kAudioDevicePropertyLatency, kAudioDevicePropertyDeviceIsAlive, kAudioDevicePropertyDeviceIsRunning };
    for (uint32_t i = 0; !over; i++) {
        uint8_t out[1024]; UInt32 size;
        AudioObjectPropertyAddress p = { what[i % 4], kAudioObjectPropertyScopeGlobal, 0 }, v = { kAudioLevelControlPropertyScalarValue, 0, 0 };
        Float32 x = (float)(i % 100) / 100;
        if ((*D)->GetPropertyData(D, 2, 0, &p, 0, NULL, sizeof out, &size, out) || trap()) __atomic_add_fetch(&traps, 1, __ATOMIC_RELAXED);
        if ((*D)->SetPropertyData(D, 4, 0, &v, 0, NULL, 4, &x) || trap()) __atomic_add_fetch(&traps, 1, __ATOMIC_RELAXED);
        if (i % 50 == 0) { (*D)->StartIO(D, 2, 1); (*D)->StopIO(D, 2, 1); if (trap()) __atomic_add_fetch(&traps, 1, __ATOMIC_RELAXED); }
    }
    return a;
}
static void *queue(void *a)
{
    for (int i = 0; !over; i++) {
        if (atomic_load(&M->shm->write_pos)) sounded++;
        if (i % 40 == 39) {   /* etad ends and comes back with other memory, while sound plays */
            mac_etad_ends(M); mac_jobs(M);
            mac_etad_starts(M);
            M->now += 1200ull * 24000;
        }
        atomic_fetch_add(&M->shm->daemon_heartbeat, 1);
        mac_tick(M);
        if (trap()) __atomic_add_fetch(&traps, 1, __ATOMIC_RELAXED);
        M->nlog = 0;
        usleep(200);
    }
    return a;
}
static void *player(void *a) { while (!over) io_thread(NULL); return a; }

#define check(x, what) do { if (!(x)) { printf("line %d: %s\n", __LINE__, what); return 1; } } while (0)
static int threads(void)
{
    char l[256]; int n = 0;
    FILE *f = fopen("/proc/self/status", "r");
    while (f && fgets(l, sizeof l, f)) sscanf(l, "Threads: %d", &n);
    if (f) fclose(f);
    return n;
}

int main(int argc, char **argv)
{
    if (argc < 4) return 2;
    struct sigaction was[32], is;
    stack_t stack, stack2;
    for (int i = 1; i < 32; i++) sigaction(i, NULL, &was[i]);
    sigaltstack(NULL, &stack);
    void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!lib) { puts(dlerror()); return 1; }
    create = (void *(*)(CFAllocatorRef, CFUUIDRef))dlsym(lib, "ETA_Create");
    trap = (int (*)(void))dlsym(lib, "blood_last_trap_code");
    check(create && trap, "the library lacks a name");
    check(!create(NULL, kAudioServerPlugInDriverInterfaceUUID), "another type is refused");
    rig_ours(ours, trap);

    int first = atoi(argv[2]), seeds = atoi(argv[3]);
    if (first == 0) {
        rig_281();
        D = ours();
        void *out = &D;
        check((*D)->QueryInterface(D, CFUUIDGetUUIDBytes(kAudioServerPlugInDriverInterfaceUUID), &out) == S_OK && out == D, "the interface");
        check((*D)->QueryInterface(D, CFUUIDGetUUIDBytes(IUnknownUUID), &out) == S_OK && out == D, "COM's");
        check((*D)->QueryInterface(D, CFUUIDGetUUIDBytes(kAudioServerPlugInTypeUUID), &out) == E_NOINTERFACE && !out, "no other");
        check((*D)->AddRef(D) == 1 && (*D)->Release(D) == 1, "one holder");
        AudioObjectID id;
        check((*D)->CreateDevice(D, NULL, NULL, &id) == kAudioHardwareUnsupportedOperationError && (*D)->DestroyDevice(D, 2) == kAudioHardwareUnsupportedOperationError, "no other devices");
        check(!(*D)->AddDeviceClient(D, 2, NULL) && !(*D)->RemoveDeviceClient(D, 2, NULL), "clients");
    }
    for (int s = first; s < first + seeds; s++) rig_random((uint64_t)s, 1500, s & 1);
    if (argc > 4) rig_volumes(first, 1021);
    if (first == 0) {
        rig_random(1000000, 400, 0);
        D = macs[1].driver;
        mac_etad_starts(&macs[1]);
        pthread_t t;
        Float32 half = 0.5f;
        AudioObjectPropertyAddress a = { kAudioLevelControlPropertyScalarValue, 0, 0 };
        (*D)->SetPropertyData(D, 4, 0, &a, 0, NULL, 4, &half);
        pthread_create(&t, NULL, io_thread, NULL);
        pthread_join(t, NULL);
        printf("allocations in 1000 cycles of a new thread: %ld\n", count);
        check(count == 0, "the real-time thread allocates");
        M->host = &quiet;
        (*D)->Initialize(D, &quiet);
        (*D)->StartIO(D, 2, 0);
        int maps = M->maps;
        pthread_t all[3];
        pthread_create(&all[0], NULL, player, NULL); pthread_create(&all[1], NULL, asker, NULL); pthread_create(&all[2], NULL, queue, NULL);
        sleep(2);
        over = true;
        for (int i = 0; i < 3; i++) pthread_join(all[i], NULL);
        printf("three threads for 2 s: %d times other memory, %ld looks at the ring with sound in it, %ld calls that trapped or failed, %d mapped\n", M->maps - maps,
            sounded, traps, mac_mapped(1));
        check(!traps && sounded > 100 && M->maps - maps > 10 && mac_mapped(1) <= 2, "together");
        rig_impossible();
        int changed = 0;
        for (int i = 1; i < 32; i++) { sigaction(i, NULL, &is); changed += is.sa_handler != was[i].sa_handler; }
        sigaltstack(NULL, &stack2);
        printf("signal handlers changed: %d, threads: %d\n", changed, threads());
        check(!changed && stack.ss_sp == stack2.ss_sp && threads() == 1, "the library changed the process");
    }
    rig_saw();
    return 0;
}
