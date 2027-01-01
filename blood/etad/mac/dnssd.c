/* DNS-SD browse for _eta._udp, with SockFD and ProcessResult so no dispatch and no blocks.
 * SPDX-License-Identifier: MIT */
#include <arpa/inet.h>
#include <dns_sd.h>
#include <net/if.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define DISC_MAX 16
#define ETA_DEVID_LEN 16

typedef struct {
    int used, have_txt, have_id, have_addr, udp, raw, v1;
    char name[64];
    uint32_t ifindex;
    char ifname[16];
    uint8_t id[ETA_DEVID_LEN];
    struct in6_addr addr;
    uint64_t last_ns;
} disc_rec;

static DNSServiceRef browse_ref;
static disc_rec tab[DISC_MAX];
static DNSServiceRef res_ref[DISC_MAX], gai_ref[DISC_MAX];
static char host[DISC_MAX][256];

static uint64_t now_ns(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }

static bool txt_flag(const void *txt, uint16_t len, const char *key, bool dflt)
{
    uint8_t n;
    const char *v = TXTRecordGetValuePtr(len, txt, key, &n);
    return v ? n == 1 && v[0] == '1' : dflt;
}

static bool parse_txt(const void *txt, uint16_t len, disc_rec *r)
{
    uint8_t n;
    const char *v = TXTRecordGetValuePtr(len, txt, "id", &n);
    r->have_id = 0;
    if (v && n == 2 * ETA_DEVID_LEN) {
        r->have_id = 1;
        for (int i = 0; i < 2 * ETA_DEVID_LEN && r->have_id; i++) {
            char ch = v[i];
            int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
            if (d < 0) r->have_id = 0;
            else if (i & 1) r->id[i / 2] |= (uint8_t)d;
            else r->id[i / 2] = (uint8_t)(d << 4);
        }
    }
    r->v1 = 0;
    v = TXTRecordGetValuePtr(len, txt, "v", &n);
    for (int i = 0; v && i < n; ) {
        int j = i, val = 0;
        while (j < n && v[j] != ',') { val = v[j] >= '0' && v[j] <= '9' ? val * 10 + v[j] - '0' : -1000; j++; }
        if (val == 1) r->v1 = 1;
        i = j + 1;
    }
    if (!v) r->v1 = 1;
    r->udp = txt_flag(txt, len, "udp", 0);
    r->raw = txt_flag(txt, len, "raw", 1);
    r->have_txt = 1;
    return r->have_id;
}

static int eui64_mac(const struct in6_addr *a, uint8_t mac[6])
{
    const uint8_t *b = a->s6_addr;
    if (b[11] != 0xff || b[12] != 0xfe) return 0;
    mac[0] = b[8] ^ 0x02;
    mac[1] = b[9];
    mac[2] = b[10];
    mac[3] = b[13];
    mac[4] = b[14];
    mac[5] = b[15];
    return 1;
}

static void drop(int i)
{
    if (gai_ref[i]) DNSServiceRefDeallocate(gai_ref[i]);
    if (res_ref[i]) DNSServiceRefDeallocate(res_ref[i]);
    gai_ref[i] = res_ref[i] = NULL;
    host[i][0] = 0;
    memset(&tab[i], 0, sizeof tab[i]);
}

static void DNSSD_API on_addr(DNSServiceRef ref, DNSServiceFlags flags, uint32_t ifindex, DNSServiceErrorType err,
                              const char *hostname, const struct sockaddr *addr, uint32_t ttl, void *ctx)
{
    (void)ref; (void)ifindex; (void)hostname; (void)ttl;
    int i = (int)(intptr_t)ctx;
    if (err || !addr || addr->sa_family != AF_INET6 || !(flags & kDNSServiceFlagsAdd)) return;
    const struct in6_addr *a = &((const struct sockaddr_in6 *)addr)->sin6_addr;
    if (tab[i].have_addr && !IN6_IS_ADDR_LINKLOCAL(a)) return;
    tab[i].addr = *a;
    tab[i].have_addr = 1;
    tab[i].last_ns = now_ns();
}

static void DNSSD_API on_resolve(DNSServiceRef ref, DNSServiceFlags flags, uint32_t ifindex, DNSServiceErrorType err,
                                 const char *fullname, const char *hosttarget, uint16_t port, uint16_t txtlen,
                                 const unsigned char *txt, void *ctx)
{
    (void)ref; (void)flags; (void)fullname; (void)port;
    int i = (int)(intptr_t)ctx;
    if (err) return;
    disc_rec *r = &tab[i];
    parse_txt(txt, txtlen, r);
    r->last_ns = now_ns();
    if (!hosttarget || !strcmp(host[i], hosttarget)) return;
    strlcpy(host[i], hosttarget, sizeof host[i]);
    if (gai_ref[i]) DNSServiceRefDeallocate(gai_ref[i]);
    gai_ref[i] = NULL;
    r->have_addr = 0;
    if (DNSServiceGetAddrInfo(&gai_ref[i], 0, ifindex, kDNSServiceProtocol_IPv6, hosttarget, on_addr, ctx) != kDNSServiceErr_NoError)
        gai_ref[i] = NULL;
}

static void DNSSD_API on_browse(DNSServiceRef ref, DNSServiceFlags flags, uint32_t ifindex, DNSServiceErrorType err,
                                const char *name, const char *type, const char *domain, void *ctx)
{
    (void)ref; (void)ctx;
    if (err) {
        fprintf(stderr, "etad: DNS-SD browse error %d\n", (int)err);
        return;
    }
    int at = -1, freei = -1;
    for (int i = 0; i < DISC_MAX; i++) {
        if (tab[i].used && tab[i].ifindex == ifindex && !strcmp(tab[i].name, name)) at = i;
        if (!tab[i].used && freei < 0) freei = i;
    }
    if (!(flags & kDNSServiceFlagsAdd)) {
        if (at >= 0) drop(at);
        return;
    }
    if (at >= 0) return;
    if (freei < 0) {
        freei = 0;
        for (int i = 1; i < DISC_MAX; i++)
            if (tab[i].last_ns < tab[freei].last_ns) freei = i;
        drop(freei);
    }
    disc_rec *r = &tab[freei];
    r->used = 1;
    strlcpy(r->name, name, sizeof r->name);
    r->ifindex = ifindex;
    if (!if_indextoname(ifindex, r->ifname)) r->ifname[0] = 0;
    r->last_ns = now_ns();
    if (DNSServiceResolve(&res_ref[freei], 0, ifindex, name, type, domain, on_resolve, (void *)(intptr_t)freei) != kDNSServiceErr_NoError)
        res_ref[freei] = NULL;
}

static void pump(DNSServiceRef r)
{
    if (!r) return;
    int fd = DNSServiceRefSockFD(r);
    if (fd < 0) return;
    struct pollfd p = { .fd = fd, .events = POLLIN };
    if (poll(&p, 1, 0) > 0) DNSServiceProcessResult(r);
}

int etad_dnssd_start(void)
{
    DNSServiceErrorType e = DNSServiceBrowse(&browse_ref, 0, kDNSServiceInterfaceIndexAny, "_eta._udp", "local.", on_browse, NULL);
    if (e != kDNSServiceErr_NoError) { browse_ref = NULL; return -1; }
    return 0;
}

void etad_dnssd_poll(void)
{
    pump(browse_ref);
    for (int i = 0; i < DISC_MAX; i++) {
        pump(res_ref[i]);
        pump(gai_ref[i]);
    }
}

void etad_dnssd_stop(void)
{
    for (int i = 0; i < DISC_MAX; i++) drop(i);
    if (browse_ref) DNSServiceRefDeallocate(browse_ref);
    browse_ref = NULL;
}

int etad_dnssd_used(int i) { return i >= 0 && i < DISC_MAX && tab[i].used && tab[i].have_id ? 1 : 0; }
void etad_dnssd_id(int i, uint8_t out[16]) { if (i >= 0 && i < DISC_MAX) memcpy(out, tab[i].id, 16); }
const char *etad_dnssd_name(int i) { return i >= 0 && i < DISC_MAX ? tab[i].name : ""; }
int etad_dnssd_raw(int i) { return i >= 0 && i < DISC_MAX ? tab[i].raw : 0; }
const char *etad_dnssd_ifname(int i) { return i >= 0 && i < DISC_MAX ? tab[i].ifname : ""; }
int etad_dnssd_mac(int i, uint8_t out[6])
{
    if (i < 0 || i >= DISC_MAX || !tab[i].have_addr) return 0;
    return eui64_mac(&tab[i].addr, out);
}
uint64_t etad_dnssd_last(int i) { return i >= 0 && i < DISC_MAX ? tab[i].last_ns : 0; }
