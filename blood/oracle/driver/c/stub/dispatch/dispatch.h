/* SPDX-License-Identifier: MIT */
#ifndef STUB_DISPATCH_H
#define STUB_DISPATCH_H
#include <stdint.h>
typedef struct mac_queue *dispatch_queue_t;
typedef struct mac_timer *dispatch_source_t;
extern const long _dispatch_source_type_timer;
#define DISPATCH_SOURCE_TYPE_TIMER (&_dispatch_source_type_timer)
#define DISPATCH_QUEUE_SERIAL 0
#define DISPATCH_TIME_NOW 0
dispatch_queue_t dispatch_queue_create(const char *name, const void *how);
dispatch_source_t dispatch_source_create(const void *kind, uintptr_t handle, uintptr_t mask, dispatch_queue_t q);
void dispatch_source_set_timer(dispatch_source_t s, uint64_t start, uint64_t every, uint64_t leeway);
uint64_t dispatch_time(uint64_t from, int64_t ns);
void dispatch_source_set_event_handler(dispatch_source_t s, void (^f)(void));
void dispatch_source_set_event_handler_f(dispatch_source_t s, void (*f)(void *));
void dispatch_set_context(void *o, void *context);
void dispatch_resume(void *o);
#endif
