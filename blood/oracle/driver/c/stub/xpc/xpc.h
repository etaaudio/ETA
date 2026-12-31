/* SPDX-License-Identifier: MIT */
#ifndef STUB_XPC_H
#define STUB_XPC_H
#include <dispatch/dispatch.h>
#include <stddef.h>
#include <stdint.h>
typedef struct mac_xpc *xpc_object_t, *xpc_connection_t;
typedef const struct mac_kind { int k; } *xpc_type_t;
extern const struct mac_kind _xpc_type_error, _xpc_type_dictionary, _xpc_type_shmem;
#define XPC_TYPE_ERROR (&_xpc_type_error)
#define XPC_TYPE_DICTIONARY (&_xpc_type_dictionary)
#define XPC_TYPE_SHMEM (&_xpc_type_shmem)
xpc_connection_t xpc_connection_create_mach_service(const char *name, dispatch_queue_t q, uint64_t flags);
void xpc_connection_set_event_handler(xpc_connection_t c, void (^f)(xpc_object_t));
void xpc_connection_resume(xpc_connection_t c);
void xpc_connection_cancel(xpc_connection_t c);
void xpc_connection_send_message_with_reply(xpc_connection_t c, xpc_object_t m, dispatch_queue_t q, void (^f)(xpc_object_t));
xpc_object_t xpc_dictionary_create(const char *const *keys, const xpc_object_t *values, size_t n);
void xpc_dictionary_set_string(xpc_object_t d, const char *key, const char *s);
xpc_object_t xpc_dictionary_get_value(xpc_object_t d, const char *key);
xpc_type_t xpc_get_type(xpc_object_t o);
size_t xpc_shmem_map(xpc_object_t o, void **at);
void xpc_release(xpc_object_t o);
#endif
