/* Just enough of the Mac's headers to run etad's own control.c, sender.c, ahead.c and source_test.c in a test on Linux.
 * SPDX-License-Identifier: MIT
 * run.sh makes every Mac header they include this file. The test has the clock (mac_now) and runs the queue: a block
 * runs at once, one at a time, and a source's handler when the test calls it (mac_sources). */
#ifndef MAC_STUB_H
#define MAC_STUB_H
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

uint64_t mac_now(void);   /* ns; also the Mac's ticks */

/* dispatch */
typedef pthread_mutex_t *dispatch_queue_t;
typedef struct { uintptr_t fd; bool cancelled; void (^run)(void); } mac_source, *dispatch_source_t;
extern mac_source mac_sources[8];
extern int mac_nsources;
extern pthread_mutex_t mac_queue;
enum { DISPATCH_SOURCE_TYPE_READ, DISPATCH_SOURCE_TYPE_TIMER };
#define DISPATCH_QUEUE_SERIAL 0
#define DISPATCH_TIME_NOW 0
#define NSEC_PER_MSEC 1000000ull
#define NSEC_PER_USEC 1000ull
#define dispatch_queue_create(name, kind) (&mac_queue)
static inline void dispatch_sync(dispatch_queue_t q, void (^b)(void)) { pthread_mutex_lock(q); b(); pthread_mutex_unlock(q); }
#define dispatch_async dispatch_sync
#define dispatch_time(from, ns) (ns)
#define dispatch_after(when, q, b) ((void)(when), (void)(b))
static inline dispatch_source_t dispatch_source_create(int type, uintptr_t fd, int mask, dispatch_queue_t q)
{
    (void)type; (void)mask; (void)q;
    if (mac_nsources == 8) abort();
    mac_sources[mac_nsources].fd = fd;
    return &mac_sources[mac_nsources++];
}
static inline void dispatch_source_set_event_handler(dispatch_source_t s, void (^b)(void))   /* the block is on the stack: keep a copy */
{
    struct { void *isa; int flags, reserved; void *invoke; struct { unsigned long reserved, size; } *about; } *l = (void *)b;
    void *k = malloc(l->about->size);
    if (!k) abort();
    memcpy(k, l, l->about->size);
    s->run = (void (^)(void))k;
}
#define dispatch_source_set_timer(s, start, every, leeway) ((void)(s), (void)(every))
#define dispatch_source_cancel(s) ((s)->cancelled = true)
#define dispatch_resume(s) ((void)(s))

/* time and threads */
typedef struct { uint32_t numer, denom; } mach_timebase_info_data_t;
typedef struct { uint32_t period, computation, constraint, preemptible; } thread_time_constraint_policy_data_t;
typedef void *thread_policy_t;
enum { KERN_SUCCESS, THREAD_TIME_CONSTRAINT_POLICY, THREAD_TIME_CONSTRAINT_POLICY_COUNT, QOS_CLASS_USER_INTERACTIVE };
#define CLOCK_UPTIME_RAW 0
#define clock_gettime_nsec_np(clock) mac_now()
#define mach_absolute_time() mac_now()
#define mach_timebase_info(tb) (*(tb) = (mach_timebase_info_data_t){ 1, 1 })
#define mach_wait_until(t) ((void)(t))
#define mach_thread_self() 0
#define thread_policy_set(thread, which, p, n) ((void)(p), KERN_SUCCESS)
#define pthread_setname_np(name) ((void)(name))
#define pthread_set_qos_class_self_np(qos, more) ((void)(qos))

/* the computer's name: none */
typedef const char *CFStringRef;
#define kCFStringEncodingUTF8 0
#define SCDynamicStoreCopyComputerName(store, encoding) ((CFStringRef)NULL)
#define CFStringGetCString(s, out, cap, encoding) ((void)(s), (void)(out), false)
#define CFRelease(s) ((void)(s))
#endif
