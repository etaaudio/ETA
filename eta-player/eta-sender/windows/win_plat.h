/* Windows platform layer for eta-send. SPDX-License-Identifier: MIT
 * Timing (high-resolution waitable timer, then spin), "Pro Audio" thread
 * priority, randomness and the computer name. Included by main.c on _WIN32. */
#ifndef WIN_PLAT_H
#define WIN_PLAT_H

#include <winsock2.h>
#include <windows.h>
#include <avrt.h>
#include <bcrypt.h>
#include <mmsystem.h>
#include <stdint.h>
#include <stdio.h>

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

/* The high-resolution timer wakes within ~0.5 ms; sleep to this far before
 * each deadline, then spin. ponytail: provisional, like ETA_SEND_EARLY_WAKE_NS
 * on the other platforms; measure on real PCs. Tried on 25 December 2026: measuring this PC's timer at
 * the start and waking later if it allows. On GitHub's Windows it came out at 0.6 ms again, so nothing was
 * gained: 99% of a core at 0.5 ms cycles, 48% at 1 ms, 7% at 4 ms (eta-sender pull request 32, first commit). */
#define WIN_EARLY_WAKE_NS 600000ull

static inline uint64_t plat_mono_ns(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint64_t)((__int128)c.QuadPart * 1000000000 / f.QuadPart);
}

static inline void plat_sleep_until(uint64_t t)
{
    static HANDLE timer;
    if (!timer) timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);   /* older Windows: coarser */
    uint64_t now = plat_mono_ns();
    if (!timer || t <= now + WIN_EARLY_WAKE_NS) return;
    LARGE_INTEGER due = { .QuadPart = -(LONGLONG)((t - WIN_EARLY_WAKE_NS - now) / 100) };   /* relative, 100 ns units */
    if (SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) WaitForSingleObject(timer, INFINITE);
}

/* MMCSS "Pro Audio" plus time-critical priority, 1 ms scheduler tick. */
static inline void plat_realtime(void)
{
    DWORD task = 0;
    timeBeginPeriod(1);
    if (!AvSetMmThreadCharacteristicsW(L"Pro Audio", &task))
        fprintf(stderr, "eta-send: warning: no MMCSS Pro Audio class (%lu)\n", GetLastError());
    if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL))
        fprintf(stderr, "eta-send: warning: no time-critical priority (%lu)\n", GetLastError());
}

static inline int plat_entropy(void *buf, size_t n)
{
    return BCRYPT_SUCCESS(BCryptGenRandom(NULL, buf, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG)) ? 0 : -1;
}

static inline int plat_hostname(char *buf, size_t cap)
{
    DWORD n = (DWORD)cap;
    return GetComputerNameA(buf, &n) ? 0 : -1;
}

#endif
