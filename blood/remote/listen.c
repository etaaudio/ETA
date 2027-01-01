/* TLS listener with the remote's pre-shared key, as 2.8.1's RemoteLink.swift. SPDX-License-Identifier: MIT
 * Network.framework is C here because Blood has no audited TLS 1.2 PSK. */
#include <Network/Network.h>
#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#include <dispatch/dispatch.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MOST 8
#define LINE_MAX 4096

struct Line {
    uint32_t who;
    uint32_t n;
    char *s;
    struct Line *next;
};

struct Phone {
    int used;
    int ready;
    uint32_t id;
    nw_connection_t c;
    char rest[LINE_MAX + 2];
    size_t rest_n;
};

static nw_listener_t listener;
static uint8_t key_bytes[32];
static struct Phone phones[MOST];
static uint32_t next_id = 1;
static struct Line *head, *tail;
static uint32_t fresh[MOST];
static int fresh_n;
static dispatch_queue_t q;
static int bound_port;

static void push_line(uint32_t who, const char *s, uint32_t n)
{
    struct Line *l = calloc(1, sizeof *l);
    if (!l) return;
    l->who = who;
    l->n = n;
    if (n) {
        l->s = malloc(n);
        if (!l->s) { free(l); return; }
        memcpy(l->s, s, n);
    }
    if (tail) tail->next = l;
    else head = l;
    tail = l;
}

static int slot_of(nw_connection_t c)
{
    for (int i = 0; i < MOST; i++) if (phones[i].used && phones[i].c == c) return i;
    return -1;
}

static int count_used(void)
{
    int n = 0;
    for (int i = 0; i < MOST; i++) if (phones[i].used) n++;
    return n;
}

static void drop_slot(int i)
{
    if (i < 0 || !phones[i].used) return;
    uint32_t id = phones[i].id;
    int was = phones[i].ready;
    if (phones[i].c) nw_connection_cancel(phones[i].c);
    phones[i].c = NULL;
    phones[i].used = 0;
    phones[i].ready = 0;
    phones[i].rest_n = 0;
    if (was) push_line(id, NULL, 0);
}

static void take_bytes(int i, const char *p, size_t size)
{
    size_t at = 0;
    while (at < size) {
        if (phones[i].rest_n >= LINE_MAX && p[at] != '\n') { drop_slot(i); return; }
        size_t room = LINE_MAX - phones[i].rest_n;
        size_t n = size - at;
        if (n > room + 1) n = room + 1;
        memcpy(phones[i].rest + phones[i].rest_n, p + at, n);
        phones[i].rest_n += n;
        at += n;
        size_t from = 0;
        for (size_t j = 0; j < phones[i].rest_n; j++) {
            if (phones[i].rest[j] != '\n') continue;
            size_t len = j - from;
            if (len > LINE_MAX) { drop_slot(i); return; }
            push_line(phones[i].id, phones[i].rest + from, (uint32_t)len);
            from = j + 1;
        }
        if (from) {
            memmove(phones[i].rest, phones[i].rest + from, phones[i].rest_n - from);
            phones[i].rest_n -= from;
        }
        if (phones[i].rest_n > LINE_MAX) { drop_slot(i); return; }
    }
}

static void receive(nw_connection_t c)
{
    nw_connection_receive(c, 1, 4096, ^(dispatch_data_t content, nw_content_context_t ctx, bool done, nw_error_t err) {
        (void)ctx; (void)err;
        dispatch_async(q, ^{
            int i = slot_of(c);
            if (i < 0) return;
            if (content) {
                dispatch_data_apply(content, ^bool(dispatch_data_t region, size_t offset, const void *buffer, size_t size) {
                    (void)region; (void)offset;
                    take_bytes(i, buffer, size);
                    return true;
                });
            }
            if (!done && phones[i].used) receive(c);
            else drop_slot(i);
        });
    });
}

int eta_remote_listen(const uint8_t *key, const char *name)
{
    if (listener) return 0;
    memcpy(key_bytes, key, 32);
    if (!q) q = dispatch_queue_create("eta.remote", DISPATCH_QUEUE_SERIAL);
    nw_parameters_t params = nw_parameters_create_secure_tcp(
        ^(nw_protocol_options_t tls) {
            sec_protocol_options_t sec = nw_tls_copy_sec_protocol_options(tls);
            dispatch_data_t secret = dispatch_data_create(key_bytes, 32, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
            dispatch_data_t ident = dispatch_data_create("eta-remote", 10, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
            sec_protocol_options_add_pre_shared_key(sec, secret, ident);
            sec_protocol_options_append_tls_ciphersuite(sec, (tls_ciphersuite_t)0x00a8);
            sec_protocol_options_set_min_tls_protocol_version(sec, tls_protocol_version_TLSv12);
            sec_protocol_options_set_max_tls_protocol_version(sec, tls_protocol_version_TLSv12);
            sec_protocol_options_set_tls_resumption_enabled(sec, false);
            sec_protocol_options_set_tls_tickets_enabled(sec, false);
        },
        ^(nw_protocol_options_t tcp) {
            nw_tcp_options_set_no_delay(tcp, true);
            nw_tcp_options_set_enable_keepalive(tcp, true);
            nw_tcp_options_set_keepalive_idle_time(tcp, 5);
            nw_tcp_options_set_keepalive_interval(tcp, 2);
            nw_tcp_options_set_keepalive_count(tcp, 3);
        });
    listener = nw_listener_create(params);
    nw_listener_set_queue(listener, q);
    nw_listener_set_new_connection_handler(listener, ^(nw_connection_t c) {
        if (count_used() >= MOST) { nw_connection_cancel(c); return; }
        int slot = -1;
        for (int i = 0; i < MOST; i++) if (!phones[i].used) { slot = i; break; }
        if (slot < 0) { nw_connection_cancel(c); return; }
        phones[slot].used = 1;
        phones[slot].ready = 0;
        phones[slot].id = next_id++;
        phones[slot].c = c;
        phones[slot].rest_n = 0;
        nw_connection_set_queue(c, q);
        nw_connection_set_state_changed_handler(c, ^(nw_connection_state_t state, nw_error_t error) {
            (void)error;
            int i = slot_of(c);
            if (i < 0) return;
            if (state == nw_connection_state_ready) {
                phones[i].ready = 1;
                if (fresh_n < MOST) fresh[fresh_n++] = phones[i].id;
                receive(c);
            } else if (state == nw_connection_state_failed || state == nw_connection_state_cancelled) {
                drop_slot(i);
            }
        });
        nw_connection_start(c);
        uint32_t id = phones[slot].id;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC), q, ^{
            int i = slot_of(c);
            if (i >= 0 && phones[i].id == id && !phones[i].ready) drop_slot(i);
        });
    });
    nw_listener_set_state_changed_handler(listener, ^(nw_listener_state_t state, nw_error_t error) {
        (void)error;
        if (state == nw_listener_state_ready) bound_port = (int)nw_listener_get_port(listener);
    });
    if (name && name[0]) {
        nw_advertise_descriptor_t ad = nw_advertise_descriptor_create_bonjour_service(name, "_eta-remote._tcp", NULL);
        nw_listener_set_advertise_descriptor(listener, ad);
    }
    nw_listener_start(listener);
    /* Network.framework assigns the port on its own queue. Wait so the caller can print it. */
    for (int i = 0; i < 200 && bound_port == 0; i++) usleep(10000);
    return bound_port ? 0 : -1;
}

int eta_remote_port(void)
{
    if (!listener) return 0;
    int p = (int)nw_listener_get_port(listener);
    return p ? p : bound_port;
}

void eta_remote_stop(void)
{
    if (!listener) return;
    nw_listener_cancel(listener);
    listener = NULL;
    bound_port = 0;
    if (!q) return;
    dispatch_sync(q, ^{
        for (int i = 0; i < MOST; i++) drop_slot(i);
        while (head) {
            struct Line *n = head->next;
            free(head->s);
            free(head);
            head = n;
        }
        tail = NULL;
    });
}

int eta_remote_take(uint32_t *who, uint8_t *buf, uint32_t cap)
{
    if (!q) return 0;
    __block int out = 0;
    dispatch_sync(q, ^{
        struct Line *l = head;
        if (!l) return;
        head = l->next;
        if (!head) tail = NULL;
        if (who) *who = l->who;
        if (l->n == 0) { free(l); out = -1; return; }
        uint32_t n = l->n > cap ? cap : l->n;
        if (buf && n) memcpy(buf, l->s, n);
        free(l->s);
        free(l);
        out = (int)n;
    });
    return out;
}

int eta_remote_send(uint32_t who, const uint8_t *bytes, uint32_t n)
{
    if (!q) return -1;
    __block int wrote = -1;
    dispatch_sync(q, ^{
        for (int i = 0; i < MOST; i++) {
            if (phones[i].used && phones[i].ready && phones[i].id == who) {
                dispatch_data_t d = dispatch_data_create(bytes, n, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
                nw_connection_send(phones[i].c, d, NW_CONNECTION_DEFAULT_MESSAGE_CONTEXT, true, ^(nw_error_t e) { (void)e; });
                wrote = (int)n;
                break;
            }
        }
    });
    return wrote;
}

int eta_remote_fresh(void)
{
    if (!q) return 0;
    __block int id = 0;
    dispatch_sync(q, ^{
        if (fresh_n > 0) {
            id = (int)fresh[0];
            for (int i = 1; i < fresh_n; i++) fresh[i - 1] = fresh[i];
            fresh_n--;
        }
    });
    return id;
}

int eta_remote_count(void)
{
    if (!q) return 0;
    __block int n = 0;
    dispatch_sync(q, ^{
        for (int i = 0; i < MOST; i++) if (phones[i].used && phones[i].ready) n++;
    });
    return n;
}

/* Load Compression at run time. A Mac without the framework still builds, and the pack stays stored blocks. */
enum { COMPRESSION_LZFSE = 0x801 };
static size_t (*encode_buffer)(uint8_t *, size_t, const uint8_t *, size_t, void *, int);
static size_t (*decode_buffer)(uint8_t *, size_t, const uint8_t *, size_t, void *, int);
static int compression_ready;

static int load_compression(void)
{
    if (compression_ready) return encode_buffer && decode_buffer;
    compression_ready = 1;
    void *h = dlopen("/System/Library/Frameworks/Compression.framework/Compression", RTLD_NOW);
    if (!h) return 0;
    encode_buffer = dlsym(h, "compression_encode_buffer");
    decode_buffer = dlsym(h, "compression_decode_buffer");
    return encode_buffer && decode_buffer;
}

int eta_remote_lzfse(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t cap)
{
    if (!out || cap == 0) return (int)(n + 64);
    if (!load_compression()) return -1;
    size_t got = encode_buffer(out, cap, in, n, NULL, COMPRESSION_LZFSE);
    return got ? (int)got : -1;
}

int eta_remote_unlzfse(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t cap)
{
    if (!load_compression()) return -1;
    size_t got = decode_buffer(out, cap, in, n, NULL, COMPRESSION_LZFSE);
    return got ? (int)got : -1;
}

int eta_remote_probe(int port, const uint8_t *key, const char *line, char *out, int cap)
{
    (void)port; (void)key; (void)line; (void)out; (void)cap;
    return -1;
}

int eta_remote_plain(int port, const char *line)
{
    (void)port; (void)line;
    return -1;
}

/* The HAL object whose UID is com.etaaudio.device, or 0. TranslateUID can miss a device that is already listed. */
static AudioObjectID eta_output(void)
{
    AudioObjectPropertyAddress translate = {
        kAudioHardwarePropertyTranslateUIDToDevice,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain
    };
    CFStringRef want = CFSTR("com.etaaudio.device");
    AudioObjectID device = 0;
    UInt32 n = sizeof device;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &translate, sizeof want, &want, &n, &device) == noErr && device != 0)
        return device;

    AudioObjectPropertyAddress list = {
        kAudioHardwarePropertyDevices,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain
    };
    UInt32 bytes = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &list, 0, NULL, &bytes) != noErr || bytes < sizeof(AudioObjectID))
        return 0;
    AudioObjectID *ids = malloc(bytes);
    if (!ids) return 0;
    AudioObjectID found = 0;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &list, 0, NULL, &bytes, ids) == noErr) {
        UInt32 count = bytes / (UInt32)sizeof(AudioObjectID);
        for (UInt32 i = 0; i < count && found == 0; i++) {
            AudioObjectPropertyAddress uid_at = {
                kAudioDevicePropertyDeviceUID,
                kAudioObjectPropertyScopeGlobal,
                kAudioObjectPropertyElementMain
            };
            CFStringRef uid = NULL;
            UInt32 size = sizeof uid;
            if (AudioObjectGetPropertyData(ids[i], &uid_at, 0, NULL, &size, &uid) != noErr || !uid) continue;
            if (CFStringCompare(uid, want, 0) == kCFCompareEqualTo) found = ids[i];
            CFRelease(uid);
        }
    }
    free(ids);
    return found;
}

static int set_output(AudioObjectPropertySelector which, AudioObjectID device)
{
    AudioObjectPropertyAddress out = { which, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    return AudioObjectSetPropertyData(kAudioObjectSystemObject, &out, 0, NULL, sizeof device, &device) == noErr ? 0 : -1;
}

static int output_is(AudioObjectPropertySelector which, AudioObjectID device)
{
    AudioObjectPropertyAddress out = { which, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain };
    AudioObjectID now = 0;
    UInt32 n = sizeof now;
    return AudioObjectGetPropertyData(kAudioObjectSystemObject, &out, 0, NULL, &n, &now) == noErr && now == device ? 0 : -1;
}

/* 0: the default output is ETA. -1: Core Audio has no com.etaaudio.device, or the switch failed. */
int eta_remote_to_eta(void)
{
    for (int i = 0; i < 20; i++) {
        AudioObjectID device = eta_output();
        if (device != 0 && set_output(kAudioHardwarePropertyDefaultOutputDevice, device) == 0) {
            (void)set_output(kAudioHardwarePropertyDefaultSystemOutputDevice, device);
            if (output_is(kAudioHardwarePropertyDefaultOutputDevice, device) == 0) return 0;
        }
        usleep(50 * 1000);
    }
    return -1;
}
