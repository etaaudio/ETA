/* DNS-SD browse for receivers (SPEC 2.6). SPDX-License-Identifier: MIT
 *
 * DNSServiceBrowse for _eta._udp on every interface; for each instance on
 * each interface a DNSServiceResolve (TXT: id, udp, raw, v) and then a
 * DNSServiceGetAddrInfo for its IPv6 link-local address. Every DNSServiceRef
 * runs on the queue given to dnssd_start (etad: the control queue), so the table
 * is only touched there. Announcements never pair (SPEC 2.6): control.c uses the
 * table to find paths to its paired receiver and lists the rest under `peers`. */
#include "etad.h"
#include <arpa/inet.h>
#include <dns_sd.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static dispatch_queue_t dq;
static DNSServiceRef browse_ref;
static disc_rec tab[DISC_MAX];
static DNSServiceRef res_ref[DISC_MAX], gai_ref[DISC_MAX];
static char host[DISC_MAX][256];

static uint64_t now_ns(void) { return clock_gettime_nsec_np(CLOCK_UPTIME_RAW); }   /* etad_now_ns's clock */

static bool txt_flag(const void *txt, uint16_t len, const char *key, bool dflt)
{
    uint8_t n;
    const char *v = TXTRecordGetValuePtr(len, txt, key, &n);
    return v ? n == 1 && v[0] == '1' : dflt;
}

bool dnssd_parse_txt(const void *txt, uint16_t len, disc_rec *r)
{
    uint8_t n;
    const char *v = TXTRecordGetValuePtr(len, txt, "id", &n);
    r->have_id = false;
    if (v && n == 2 * ETA_DEVID_LEN) {
        r->have_id = true;
        for (int i = 0; i < 2 * ETA_DEVID_LEN && r->have_id; i++) {
            char ch = v[i];
            int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
            if (d < 0) r->have_id = false;
            else if (i & 1) r->id[i / 2] |= (uint8_t)d;
            else r->id[i / 2] = (uint8_t)(d << 4);
        }
    }
    r->v1 = false;
    v = TXTRecordGetValuePtr(len, txt, "v", &n);
    for (int i = 0; v && i < n; ) {   /* comma-separated versions */
        int j = i, val = 0;
        while (j < n && v[j] != ',') { val = v[j] >= '0' && v[j] <= '9' ? val * 10 + v[j] - '0' : -1000; j++; }
        if (val == ETA_VERSION) r->v1 = true;
        i = j + 1;
    }
    if (!v) r->v1 = true;            /* no `v`: assume version 1 (unknown keys and gaps are tolerated) */
    r->udp = txt_flag(txt, len, "udp", false);
    r->raw = txt_flag(txt, len, "raw", true);   /* raw Ethernet is the base binding */
    r->have_txt = true;
    return r->have_id;
}

bool eui64_mac(const struct in6_addr *a, uint8_t mac[6])
{
    const uint8_t *b = a->s6_addr;
    if (b[11] != 0xff || b[12] != 0xfe) return false;   /* privacy / stable-privacy addresses say nothing */
    mac[0] = b[8] ^ 0x02;
    mac[1] = b[9];
    mac[2] = b[10];
    mac[3] = b[13];
    mac[4] = b[14];
    mac[5] = b[15];
    return true;
}

const disc_rec *dnssd_table(void) { return tab; }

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
    if (tab[i].have_addr && !IN6_IS_ADDR_LINKLOCAL(a)) return;   /* SPEC 2.5: link-local wins */
    tab[i].addr = *a;
    tab[i].have_addr = true;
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
    dnssd_parse_txt(txt, txtlen, r);
    r->last_ns = now_ns();
    if (!hosttarget || !strcmp(host[i], hosttarget)) return;
    strlcpy(host[i], hosttarget, sizeof host[i]);
    if (gai_ref[i]) DNSServiceRefDeallocate(gai_ref[i]);
    gai_ref[i] = NULL;
    r->have_addr = false;
    if (DNSServiceGetAddrInfo(&gai_ref[i], 0, ifindex, kDNSServiceProtocol_IPv6, hosttarget, on_addr, ctx) == kDNSServiceErr_NoError)
        DNSServiceSetDispatchQueue(gai_ref[i], dq);
    else
        gai_ref[i] = NULL;
}

static void restart(void);

static void DNSSD_API on_browse(DNSServiceRef ref, DNSServiceFlags flags, uint32_t ifindex, DNSServiceErrorType err,
                                const char *name, const char *type, const char *domain, void *ctx)
{
    (void)ref; (void)ctx;
    if (err) {   /* e.g. mDNSResponder restarted: start over in a moment */
        fprintf(stderr, "etad: DNS-SD browse error %d; retrying in 5 s\n", (int)err);
        restart();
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
    if (freei < 0) {   /* full: the stalest goes */
        freei = 0;
        for (int i = 1; i < DISC_MAX; i++)
            if (tab[i].last_ns < tab[freei].last_ns) freei = i;
        drop(freei);
    }
    disc_rec *r = &tab[freei];
    r->used = true;
    strlcpy(r->name, name, sizeof r->name);
    r->ifindex = ifindex;
    if (!if_indextoname(ifindex, r->ifname)) r->ifname[0] = 0;   /* kDNSServiceInterfaceIndexLocalOnly: no name */
    r->last_ns = now_ns();
    if (DNSServiceResolve(&res_ref[freei], 0, ifindex, name, type, domain, on_resolve, (void *)(intptr_t)freei) == kDNSServiceErr_NoError)
        DNSServiceSetDispatchQueue(res_ref[freei], dq);
    else
        res_ref[freei] = NULL;
}

static int start_browse(void)
{
    DNSServiceErrorType e = DNSServiceBrowse(&browse_ref, 0, kDNSServiceInterfaceIndexAny, "_eta._udp", "local.", on_browse, NULL);
    if (e != kDNSServiceErr_NoError) { browse_ref = NULL; return -1; }
    if (DNSServiceSetDispatchQueue(browse_ref, dq) != kDNSServiceErr_NoError) {
        DNSServiceRefDeallocate(browse_ref);
        browse_ref = NULL;
        return -1;
    }
    return 0;
}

static void restart(void)
{
    for (int i = 0; i < DISC_MAX; i++) drop(i);
    if (browse_ref) DNSServiceRefDeallocate(browse_ref);
    browse_ref = NULL;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC), dq, ^{
        if (!browse_ref && start_browse()) restart();
    });
}

int dnssd_start(dispatch_queue_t q)
{
    dq = q;
    __block int r = 0;
    dispatch_sync(q, ^{ r = start_browse(); });
    return r;
}

void dnssd_stop(void)
{
    dispatch_sync(dq, ^{
        for (int i = 0; i < DISC_MAX; i++) drop(i);
        if (browse_ref) DNSServiceRefDeallocate(browse_ref);
        browse_ref = NULL;
    });
}
