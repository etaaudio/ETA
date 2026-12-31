/* Avahi's libdns_sd.so.1, for dnssd.blood. SPDX-License-Identifier: MIT
 *
 * C, because it is loaded at run time, so that one binary runs on every distribution, and because it calls us back: Blood can call neither
 * through a pointer outside a test or main. The helper thread only. */
#include <arpa/inet.h>
#include <dlfcn.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The few dns_sd.h declarations used (a stable C ABI since 2002), so no headers are needed to build. */
typedef struct DNSServiceRef_t *DNSServiceRef;
typedef uint32_t DNSServiceFlags;
typedef int32_t DNSServiceErrorType;
typedef void (*DNSServiceRegisterReply)(DNSServiceRef, DNSServiceFlags, DNSServiceErrorType, const char *, const char *, const char *, void *);
static struct {
    DNSServiceErrorType (*reg)(DNSServiceRef *, DNSServiceFlags, uint32_t, const char *, const char *, const char *, const char *, uint16_t,
                               uint16_t, const void *, DNSServiceRegisterReply, void *);
    int (*sockfd)(DNSServiceRef);
    DNSServiceErrorType (*process)(DNSServiceRef);
    void (*dealloc)(DNSServiceRef);
} L;
static DNSServiceRef ref;
static char interface[16];
static int announced;                 /* since the last look */
static DNSServiceErrorType refused;

/* 0: there is no such library. */
int etarx_dnssd_load(void)
{
    static const char *const names[] = { "DNSServiceRegister", "DNSServiceRefSockFD", "DNSServiceProcessResult", "DNSServiceRefDeallocate" };
    setenv("AVAHI_COMPAT_NOWARN", "1", 0);   /* Avahi's layer otherwise warns on every start */
    void *h = dlopen("libdns_sd.so.1", RTLD_NOW), **slots = (void **)&L;
    if (!h) h = dlopen("libdns_sd.so", RTLD_NOW);
    for (size_t i = 0; h && i < sizeof names / sizeof names[0]; i++) if (!(slots[i] = dlsym(h, names[i]))) h = NULL;
    return h != NULL;
}

static void on_reg(DNSServiceRef r, DNSServiceFlags flags, DNSServiceErrorType err, const char *name, const char *type, const char *domain, void *ctx)
{
    (void)r; (void)flags; (void)type; (void)ctx;
    if (err) { refused = err; return; }   /* let go of by the caller, not from inside the callback */
    announced = 1;
    fprintf(stderr, "eta-rx: DNS-SD: announcing \"%s\" as _eta._udp.%s on %s\n", name, domain, interface);
}

void etarx_dnssd_stop(void)   /* withdraws the announcement */
{
    if (ref) L.dealloc(ref);
    ref = NULL;
}

/* txt: a TXT record as it goes on the wire. 0 or an error. */
int etarx_dnssd_register(const char *ifname, uint32_t index, const char *name, uint16_t port, const uint8_t *txt, size_t n)
{
    etarx_dnssd_stop();
    snprintf(interface, sizeof interface, "%s", ifname);
    int err = L.reg(&ref, 0, index, name, "_eta._udp", NULL, NULL, htons(port), (uint16_t)n, txt, on_reg, NULL);
    if (err) ref = NULL;
    return err;
}

/* What the daemon said: 0 nothing, 1 it is announced; -1 the daemon is gone, -2 it refused: *err. */
int etarx_dnssd_poll(int *err)
{
    struct pollfd p = { .fd = ref ? L.sockfd(ref) : -1, .events = POLLIN };
    if (p.fd < 0 || poll(&p, 1, 0) <= 0) return 0;
    refused = 0;
    announced = 0;
    *err = L.process(ref);   /* calls on_reg */
    if (*err) return -1;
    *err = refused;
    return refused ? -2 : announced;
}
