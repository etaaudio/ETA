/* Just enough of the Mac's headers to run etad's own control.c, sender.c, ahead.c and source_test.c in a test on Linux.
 * SPDX-License-Identifier: MIT
 * 2.8.1's tests/mac_stub.h, but without clang's blocks, for Blood gives C no -fblocks: control.c's copy here has `{` where 2.8.1 has `^{`, and
 * `goto out_` for a block's `return`. That is all that was changed in it. The test has the clock (mac_now) and runs the queue: a block runs at
 * once, one at a time. The handlers of sources aren't there: the test hands over the packets and calls tick(). */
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
typedef int dispatch_source_t;
extern pthread_mutex_t mac_queue;
#ifndef __block
#define __block
#endif
enum { DISPATCH_SOURCE_TYPE_READ, DISPATCH_SOURCE_TYPE_TIMER };
#define DISPATCH_QUEUE_SERIAL 0
#define DISPATCH_TIME_NOW 0
#define NSEC_PER_MSEC 1000000ull
#define NSEC_PER_USEC 1000ull
#define dispatch_queue_create(name, kind) (&mac_queue)
#define dispatch_sync(q, ...) do { __label__ out_; pthread_mutex_lock(q); { __VA_ARGS__ } out_: pthread_mutex_unlock(q); } while (0)
#define dispatch_async dispatch_sync
#define dispatch_time(from, ns) (ns)
#define dispatch_after(when, q, ...) ((void)(when))
#define dispatch_source_create(type, fd, mask, q) ((void)(fd), (void)(q), 1)
#define dispatch_source_set_event_handler(s, ...) ((void)(s))
#define dispatch_source_set_timer(s, start, every, leeway) ((void)(s), (void)(every))
#define dispatch_source_cancel(s) ((void)(s))
#define dispatch_resume(s) ((void)(s))

/* time and threads */
typedef struct { uint32_t numer, denom; } mach_timebase_info_data_t;
typedef struct { uint32_t period, computation, constraint, preemptible; } thread_time_constraint_policy_data_t;
typedef void *thread_policy_t;
#ifdef __APPLE__
/* pthread.h already brought in the Mac's own qos and clock names. */
#ifndef KERN_SUCCESS
#define KERN_SUCCESS 0
#endif
#ifndef THREAD_TIME_CONSTRAINT_POLICY
#define THREAD_TIME_CONSTRAINT_POLICY 2
#endif
#ifndef THREAD_TIME_CONSTRAINT_POLICY_COUNT
#define THREAD_TIME_CONSTRAINT_POLICY_COUNT 4
#endif
#ifdef CLOCK_UPTIME_RAW
#undef CLOCK_UPTIME_RAW
#endif
#define CLOCK_UPTIME_RAW 0
#else
enum { KERN_SUCCESS, THREAD_TIME_CONSTRAINT_POLICY, THREAD_TIME_CONSTRAINT_POLICY_COUNT, QOS_CLASS_USER_INTERACTIVE };
#define CLOCK_UPTIME_RAW 0
#endif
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
