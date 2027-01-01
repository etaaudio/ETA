/* TLS listener with the remote's pre-shared key, as 2.8.1's RemoteLink.swift. SPDX-License-Identifier: MIT
 * Network.framework is C here because Blood has no audited TLS 1.2 PSK. */
#include <Network/Network.h>
#include <dispatch/dispatch.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static nw_listener_t listener;
static int pipe_in = -1, pipe_out = -1;
static uint8_t key_bytes[32];

static void push_line(const char *s, size_t n)
{
    if (pipe_out < 0) return;
    uint32_t len = (uint32_t)n;
    (void)write(pipe_out, &len, 4);
    (void)write(pipe_out, s, n);
}

static void take(nw_connection_t c)
{
    nw_connection_set_queue(c, dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0));
    nw_connection_start(c);
    nw_connection_receive(c, 1, 4096, ^(dispatch_data_t content, nw_content_context_t ctx, bool done, nw_error_t err) {
        (void)ctx; (void)err;
        if (content) {
            dispatch_data_apply(content, ^bool(dispatch_data_t region, size_t offset, const void *buffer, size_t size) {
                (void)region; (void)offset;
                const char *p = buffer;
                size_t i = 0;
                while (i < size) {
                    size_t j = i;
                    while (j < size && p[j] != '\n') j++;
                    if (j < size) push_line(p + i, j - i);
                    i = j < size ? j + 1 : size;
                }
                return true;
            });
        }
        if (!done) take(c);
        else nw_connection_cancel(c);
    });
}

int eta_remote_listen(const uint8_t *key, const char *name)
{
    int ends[2];
    if (pipe(ends)) return -1;
    memcpy(key_bytes, key, 32);
    pipe_in = ends[0];
    pipe_out = ends[1];
    nw_parameters_t params = nw_parameters_create_secure_tcp(
        ^(nw_protocol_options_t tls) {
            sec_protocol_options_t sec = nw_tls_copy_sec_protocol_options(tls);
            dispatch_data_t secret = dispatch_data_create(key_bytes, 32, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
            dispatch_data_t ident = dispatch_data_create("eta-remote", 10, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
            sec_protocol_options_add_pre_shared_key(sec, secret, ident);
            sec_protocol_options_append_tls_ciphersuite(sec, (tls_ciphersuite_t)0x00a8);
            sec_protocol_options_set_tls_resumption_enabled(sec, false);
            sec_protocol_options_set_tls_tickets_enabled(sec, false);
        },
        ^(nw_protocol_options_t tcp) {
            nw_tcp_options_set_no_delay(tcp, true);
        });
    listener = nw_listener_create(params);
    nw_listener_set_queue(listener, dispatch_get_global_queue(QOS_CLASS_DEFAULT, 0));
    nw_listener_set_new_connection_handler(listener, ^(nw_connection_t c) { take(c); });
    if (name && name[0]) {
        nw_advertise_descriptor_t ad = nw_advertise_descriptor_create_bonjour_service(name, "_eta-remote._tcp", NULL);
        nw_listener_set_advertise_descriptor(listener, ad);
    }
    nw_listener_start(listener);
    return pipe_in;
}

int eta_remote_port(void)
{
    if (!listener) return 0;
    return (int)nw_listener_get_port(listener);
}

void eta_remote_stop(void)
{
    if (listener) nw_listener_cancel(listener);
    listener = NULL;
}
