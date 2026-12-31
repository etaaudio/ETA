/* The little threading eta-send's player and status socket need, on Linux and Windows.
 * SPDX-License-Identifier: MIT */
#ifndef ETA_THREAD_H
#define ETA_THREAD_H

#ifdef _WIN32
#include <windows.h>
typedef CRITICAL_SECTION eta_mutex;
#define eta_mutex_init(m)  InitializeCriticalSection(m)
#define eta_lock(m)        EnterCriticalSection(m)
#define eta_unlock(m)      LeaveCriticalSection(m)
#define eta_sleep_ms(ms)   Sleep(ms)
#include <stdlib.h>
typedef struct { void *(*fn)(void *); void *arg; } eta_thread_start;
static DWORD WINAPI eta_thread_tramp(LPVOID p)
{
    eta_thread_start s = *(eta_thread_start *)p;
    free(p);
    s.fn(s.arg);
    return 0;
}
static inline int eta_thread(void *(*fn)(void *), void *arg)
{
    eta_thread_start *s = malloc(sizeof *s);
    if (!s) return -1;
    *s = (eta_thread_start){ fn, arg };
    HANDLE t = CreateThread(NULL, 0, eta_thread_tramp, s, 0, NULL);
    if (!t) { free(s); return -1; }
    CloseHandle(t);
    return 0;
}
#else
#include <pthread.h>
#include <time.h>
typedef pthread_mutex_t eta_mutex;
#define eta_mutex_init(m)  pthread_mutex_init(m, NULL)
#define eta_lock(m)        pthread_mutex_lock(m)
#define eta_unlock(m)      pthread_mutex_unlock(m)
#define eta_sleep_ms(ms)   nanosleep(&(struct timespec){ (ms) / 1000, (long)((ms) % 1000) * 1000000 }, NULL)
static inline int eta_thread(void *(*fn)(void *), void *arg)
{
    pthread_t t;
    if (pthread_create(&t, NULL, fn, arg)) return -1;
    pthread_detach(t);
    return 0;
}
#endif

#endif
