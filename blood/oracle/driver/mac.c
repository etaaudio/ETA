/* SPDX-License-Identifier: MIT */
#include "mac.h"
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

mac macs[2], *M = macs;
void (*mac_after)(void);
mach_timebase_info_data_t mac_timebase = { 125, 3 };   /* Apple's own processors */
uint64_t (*eta_driver_clock)(void);                    /* 2.8.1's test has the clock itself */

static void say(const char *f, ...)
{
    va_list a;
    va_start(a, f);
    size_t room = sizeof M->log - M->nlog;
    int n = vsnprintf(M->log + M->nlog, room, f, a);
    va_end(a);
    if (n < 0 || (size_t)n >= room) { puts("the log is full"); abort(); }
    M->nlog += (size_t)n;
}
static void broken(const char *what) { printf("Mac %d: %s\n", (int)(M - macs), what); fflush(stdout); abort(); }

int mach_timebase_info(mach_timebase_info_data_t *tb) { *tb = mac_timebase; return 0; }
uint64_t mach_absolute_time(void) { return eta_driver_clock ? eta_driver_clock() : M->now; }

/* ---- CoreFoundation ---- */
struct cf_object { int refs; bool uuid; CFUUIDBytes b; char s[128]; };
CFStringRef mac_cfstr(const char *s)
{
    static struct cf_object all[64];
    static int n;
    for (int i = 0; i < n; i++) if (!strcmp(all[i].s, s)) return &all[i];
    if (n == 64) broken("too many constant strings");
    all[n].refs = 1 << 30;
    strcpy(all[n].s, s);
    return &all[n++];
}
static bool is_utf8(const unsigned char *s)
{
    while (*s) {
        int more = *s < 0x80 ? 0 : *s >= 0xC2 && *s < 0xE0 ? 1 : *s >= 0xE0 && *s < 0xF0 ? 2 : *s >= 0xF0 && *s < 0xF5 ? 3 : -1;
        if (more < 0) return false;
        for (s++; more; more--) if ((*s++ & 0xC0) != 0x80) return false;
    }
    return true;
}
CFStringRef CFStringCreateWithCString(CFAllocatorRef a, const char *s, uint32_t encoding)
{
    if (a || encoding != kCFStringEncodingUTF8) broken("a string with other arguments");
    if (!is_utf8((const unsigned char *)s)) return NULL;
    struct cf_object *o = calloc(1, sizeof *o);
    if (!o) abort();
    o->refs = 1;
    snprintf(o->s, sizeof o->s, "%s", s);
    M->strings++;
    return o;
}
long CFStringCompare(CFStringRef a, CFStringRef b, unsigned long how) { if (how) broken("CFStringCompare"); int c = strcmp(a->s, b->s); return c < 0 ? -1 : c > 0; }
unsigned char CFEqual(CFTypeRef a, CFTypeRef b) { return !memcmp(&a->b, &b->b, sizeof a->b); }
void CFRelease(CFTypeRef o)
{
    struct cf_object *m = (struct cf_object *)o;
    if (m->refs > 1 << 20) return;   /* a constant */
    if (m->refs != 1) broken("released twice");
    m->refs = 0;
    if (!m->uuid) M->strings--;
    free(m);
}
CFUUIDRef mac_uuid(const char *hex)
{
    static struct cf_object all[8];
    static int n;
    CFUUIDBytes b;
    for (int i = 0; i < 16; i++) { unsigned v; sscanf(hex + 2 * i, "%2x", &v); b.byte[i] = (uint8_t)v; }
    for (int i = 0; i < n; i++) if (!memcmp(&all[i].b, &b, sizeof b)) return &all[i];
    if (n == 8) broken("too many UUIDs");
    all[n] = (struct cf_object){ .refs = 1 << 30, .uuid = true, .b = b };
    return &all[n++];
}
CFUUIDRef CFUUIDCreateFromUUIDBytes(CFAllocatorRef a, CFUUIDBytes b)
{
    struct cf_object *o = calloc(1, sizeof *o);
    if (a || !o) abort();
    o->refs = 1; o->uuid = true; o->b = b;
    return o;
}
CFUUIDBytes CFUUIDGetUUIDBytes(CFUUIDRef u) { return u->b; }

/* ---- blocks: as the runtime of libSystem copies one ---- */
void *_NSConcreteStackBlock[32], *_NSConcreteGlobalBlock[32], *_NSConcreteMallocBlock[32];
typedef struct { void *isa; int flags, spare; void *run; struct { unsigned long zero, bytes; } *about; } literal;
static void *copy_block(const void *b)
{
    const literal *l = b;
    if (l->flags & (1 << 28)) return (void *)b;   /* it holds nothing */
    if (l->about->bytes < sizeof *l || l->about->bytes > 256 || l->flags & (1 << 25)) broken("a block that isn't one");
    literal *k = malloc(l->about->bytes);
    if (!k) abort();
    memcpy(k, l, l->about->bytes);
    k->isa = _NSConcreteMallocBlock;
    M->blocks++;
    return k;
}
static void free_block(void *b)
{
    if (!b || ((literal *)b)->flags & (1 << 28)) return;
    M->blocks--;
    memset(b, 0xDD, sizeof(literal));
    free(b);
}

/* ---- dispatch ---- */
struct mac_queue { char name[64]; };
struct mac_timer { void (^block)(void); void (*f)(void *); void *context; bool set, runs; };
const long _dispatch_source_type_timer = 1;
dispatch_queue_t dispatch_queue_create(const char *name, const void *how)
{
    static struct mac_queue q;
    if (how) broken("not a serial queue");
    say("queue %s\n", name);
    return &q;
}
dispatch_source_t dispatch_source_create(const void *kind, uintptr_t handle, uintptr_t mask, dispatch_queue_t q)
{
    if (kind != &_dispatch_source_type_timer || handle || mask || !q) broken("not a timer on the queue");
    if (!(M->timer = calloc(1, sizeof *M->timer))) abort();
    return M->timer;
}
uint64_t dispatch_time(uint64_t from, int64_t ns) { return from + (uint64_t)ns; }
void dispatch_source_set_timer(dispatch_source_t s, uint64_t start, uint64_t every, uint64_t leeway)
{
    say("timer %llu %llu %llu\n", (unsigned long long)start, (unsigned long long)every, (unsigned long long)leeway);
    s->set = true;
}
void dispatch_source_set_event_handler(dispatch_source_t s, void (^f)(void)) { s->block = (void (^)(void))copy_block((const void *)f); }
void dispatch_source_set_event_handler_f(dispatch_source_t s, void (*f)(void *)) { s->f = f; }
void dispatch_set_context(void *o, void *context) { ((dispatch_source_t)o)->context = context; }
void dispatch_resume(void *o) { dispatch_source_t s = o; if (!s->set || s->runs || (!s->f && !s->block)) broken("a timer that can't start"); s->runs = true; }

/* ---- XPC ---- */
const struct mac_kind _xpc_type_error = { 1 }, _xpc_type_dictionary = { 2 }, _xpc_type_shmem = { 3 }, other_kind = { 4 };
struct mac_xpc { xpc_type_t kind; int refs; bool runs, over, attach; void (^event)(xpc_object_t); xpc_object_t memory; int file; size_t bytes; };
static struct mac_xpc interrupted = { .kind = &_xpc_type_error, .refs = 1 << 30 }, invalid = { .kind = &_xpc_type_error, .refs = 1 << 30 };
static xpc_object_t object(xpc_type_t kind)
{
    xpc_object_t o = calloc(1, sizeof *o);
    if (!o) abort();
    o->kind = kind; o->refs = 1;
    M->objects++;
    return o;
}
static void later(void (^run)(xpc_object_t), xpc_object_t with, xpc_connection_t on)
{
    if (M->njobs == 64) broken("too much waits on the queue");
    if (on) on->refs++;
    M->jobs[M->njobs++] = (mac_job){ run, with, on };
}
void xpc_release(xpc_object_t o)
{
    if (o->refs > 1 << 20) return;
    if (o->refs <= 0) broken("an XPC object released twice");
    if (--o->refs) return;
    if (o->memory) xpc_release(o->memory);
    if (o->event) {
        if (!o->over) broken("a connection released that was never cancelled");
        free_block((void *)o->event);
        M->connections--;
    } else M->objects--;
    memset(o, 0xDD, sizeof *o);
    free(o);
}
xpc_connection_t xpc_connection_create_mach_service(const char *name, dispatch_queue_t q, uint64_t flags)
{
    if (!q || flags) broken("a connection with other arguments");
    say("connect %s\n", name);
    xpc_connection_t c = object(NULL);
    M->objects--; M->connections++;
    return c;
}
void xpc_connection_set_event_handler(xpc_connection_t c, void (^f)(xpc_object_t)) { c->event = (void (^)(xpc_object_t))copy_block((const void *)f); }
void xpc_connection_resume(xpc_connection_t c) { if (!c->event || c->runs) broken("resumed too early or twice"); c->runs = true; M->live = c; }
void xpc_connection_cancel(xpc_connection_t c)
{
    say("cancel\n");
    if (c->over || !c->runs) broken("cancelled twice");
    c->over = true;
    if (M->live == c) M->live = NULL;
    later(c->event, &invalid, c);   /* its last event */
}
xpc_object_t xpc_dictionary_create(const char *const *keys, const xpc_object_t *values, size_t n) { if (keys || values || n) broken("a dictionary with contents"); return object(XPC_TYPE_DICTIONARY); }
void xpc_dictionary_set_string(xpc_object_t d, const char *key, const char *s) { say("%s=%s\n", key, s); d->attach = !strcmp(key, "type") && !strcmp(s, "attach"); }
xpc_object_t xpc_dictionary_get_value(xpc_object_t d, const char *key) { return strcmp(key, "shmem") ? NULL : d->memory; }
xpc_type_t xpc_get_type(xpc_object_t o) { return o->kind; }
void xpc_connection_send_message_with_reply(xpc_connection_t c, xpc_object_t m, dispatch_queue_t q, void (^f)(xpc_object_t))
{
    if (!c->runs || !q || !m->attach) broken("an odd message");
    say("send\n");
    void (^k)(xpc_object_t) = (void (^)(xpc_object_t))copy_block((const void *)f);
    if (M->etad == ETAD_SILENT) { free_block((void *)k); return; }   /* ponytail: the real one keeps it until the connection ends */
    if (M->etad == ETAD_GONE) { later(k, &interrupted, NULL); return; }
    xpc_object_t r = object(M->etad == ETAD_OTHER_TYPE ? &other_kind : XPC_TYPE_DICTIONARY);
    if (M->etad != ETAD_NO_MEMORY) {
        r->memory = object(M->etad == ETAD_NOT_OURS ? &other_kind : XPC_TYPE_SHMEM);
        r->memory->file = M->file;
        r->memory->bytes = M->etad == ETAD_SMALL ? 4096 : M->bytes;
    }
    later(k, r, NULL);
}
size_t xpc_shmem_map(xpc_object_t o, void **at)
{
    if (M->lent) { *at = M->lent; return sizeof(eta_shm); }
    void *p = mmap(NULL, o->bytes, PROT_READ | PROT_WRITE, MAP_SHARED, o->file, 0);
    if (p == MAP_FAILED) abort();
    M->maps++;
    *at = p;
    return o->bytes;
}

/* ---- the machine ---- */
void mac_jobs(mac *m)
{
    M = m;
    for (int i = 0; i < m->njobs; i++) {   /* one may bring others */
        for (int k = i; m->replies_first && k < m->njobs; k++) if (!m->jobs[k].on) { mac_job j = m->jobs[k]; memmove(&m->jobs[i + 1], &m->jobs[i], (size_t)(k - i) * sizeof j); m->jobs[i] = j; break; }
        mac_job j = m->jobs[i];
        j.run(j.with);
        if (mac_after) mac_after();
        if (!j.on) free_block((void *)j.run);
        xpc_release(j.with);
        if (j.on) xpc_release(j.on);
    }
    m->njobs = 0;
}
void mac_tick(mac *m)
{
    M = m;
    if (!m->timer || !m->timer->runs) broken("no timer");
    if (m->timer->f) m->timer->f(m->timer->context); else m->timer->block();
    if (mac_after) mac_after();
    mac_jobs(m);
}
void mac_etad_starts(mac *m)
{
    M = m;
    if (m->shm) munmap(m->shm, m->bytes);
    if (m->file > 0) close(m->file);
    char name[] = "eta0";
    name[3] += (char)(m - macs);
    m->bytes = (sizeof(eta_shm) + 16383) & ~16383ul;
    m->file = memfd_create(name, 0);
    if (m->file < 0 || ftruncate(m->file, (off_t)m->bytes)) abort();
    m->shm = mmap(NULL, m->bytes, PROT_READ | PROT_WRITE, MAP_SHARED, m->file, 0);
    if (m->shm == MAP_FAILED) abort();
    m->shm->magic = ETA_SHM_MAGIC;
    m->shm->layout_version = ETA_SHM_LAYOUT_VERSION;
    m->shm->ring_bytes = ETA_SHM_RING_BYTES;
    m->etad = ETAD_THERE;
}
void mac_etad_ends(mac *m)
{
    M = m;
    m->etad = ETAD_GONE;
    if (m->live) later(m->live->event, &interrupted, m->live);
}
int mac_mapped(int number)
{
    char line[512], name[] = "memfd:eta0";
    name[9] += (char)number;
    int n = 0;
    FILE *f = fopen("/proc/self/maps", "r");
    while (f && fgets(line, sizeof line, f)) n += strstr(line, name) != NULL;
    if (f) fclose(f);
    return n - (macs[number].shm != NULL);
}

static OSStatus changed(AudioServerPlugInHostRef h, AudioObjectID o, UInt32 n, const AudioObjectPropertyAddress *a)
{
    if (h != M->host) broken("not its host");
    for (UInt32 i = 0; i < n; i++) {
        say("changed %u %08x %08x %u\n", o, a[i].mSelector, a[i].mScope, a[i].mElement);
        /* the real one asks at once */
        UInt32 size = 0, id = o;
        (*M->driver)->GetPropertyDataSize(M->driver, id, 0, &a[i], 0, NULL, &size);
        say("size %u\n", size);
    }
    return 0;
}
static OSStatus request(AudioServerPlugInHostRef h, AudioObjectID dev, UInt64 action, void *info)
{
    if (h != M->host || info) broken("not its host");
    say("ask %u %llx\n", dev, (unsigned long long)action);
    if (M->host_does == 0) return (*M->driver)->PerformDeviceConfigurationChange(M->driver, dev, action, info);
    if (M->host_does == 2) return (*M->driver)->AbortDeviceConfigurationChange(M->driver, dev, action, info);
    M->kept = true;
    M->change = action;
    return 0;
}
static const AudioServerPlugInHostInterface hosts[2] = { { changed, NULL, NULL, NULL, request }, { changed, NULL, NULL, NULL, request } };

/* what the driver before this one had mapped */
static void unmap_all(int number)
{
    char line[512], name[] = "memfd:eta0";
    name[9] += (char)number;
    static struct { void *at; size_t n; } found[4096];
    int n = 0;
    FILE *f = fopen("/proc/self/maps", "r");
    while (f && fgets(line, sizeof line, f)) {
        unsigned long a, b;
        if (strstr(line, name) && n < 4096 && sscanf(line, "%lx-%lx", &a, &b) == 2) { found[n].at = (void *)a; found[n++].n = b - a; }
    }
    if (f) fclose(f);
    while (n--) munmap(found[n].at, found[n].n);
}

void mac_begin(mac *m, AudioServerPlugInDriverRef d, int number)
{
    unmap_all(number);
    if (m->file > 0) close(m->file);
    memset(m, 0, sizeof *m);
    m->host = &hosts[number];
    m->driver = d;
    m->now = 1000000;
    M = m;
}
