/* etad DNS-SD browse (SPEC 2.6): TXT parsing, EUI-64, and a live round trip through
 * this Mac's mDNSResponder. SPDX-License-Identifier: MIT
 * Build: make -C mac test-etad
 *
 * The live part registers a fake _eta._udp receiver on the local-only
 * interface (nothing goes on the network) and waits up to 3 s for the browser to
 * find and resolve it. Skipped if mDNSResponder can't be reached. */
#include "etad.h"
#include <arpa/inet.h>
#include <assert.h>
#include <dns_sd.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static void txt(void)
{
    TXTRecordRef t;
    TXTRecordCreate(&t, 0, NULL);
    TXTRecordSetValue(&t, "txtvers", 1, "1");
    TXTRecordSetValue(&t, "id", 32, "00112233445566778899AABBccddeeff");
    TXTRecordSetValue(&t, "v", 4, "2,1,");
    TXTRecordSetValue(&t, "udp", 1, "1");
    TXTRecordSetValue(&t, "raw", 1, "0");
    TXTRecordSetValue(&t, "future", 3, "yes");
    disc_rec r = { 0 };
    assert(dnssd_parse_txt(TXTRecordGetBytesPtr(&t), TXTRecordGetLength(&t), &r));
    static const uint8_t want[16] = { 0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff };
    assert(r.have_txt && r.have_id && !memcmp(r.id, want, 16) && r.v1 && r.udp && !r.raw);
    TXTRecordDeallocate(&t);
    /* bad id (short, or not hex), versions without 1, flags missing */
    TXTRecordCreate(&t, 0, NULL);
    TXTRecordSetValue(&t, "id", 31, "00112233445566778899aabbccddeef");
    TXTRecordSetValue(&t, "v", 2, "12");
    memset(&r, 0, sizeof r);
    assert(!dnssd_parse_txt(TXTRecordGetBytesPtr(&t), TXTRecordGetLength(&t), &r));
    assert(!r.have_id && !r.v1 && !r.udp && r.raw);   /* raw Ethernet is assumed; UDP is not */
    TXTRecordSetValue(&t, "id", 32, "0011223344556677889zaabbccddeeff");
    assert(!dnssd_parse_txt(TXTRecordGetBytesPtr(&t), TXTRecordGetLength(&t), &r));
    TXTRecordDeallocate(&t);
    printf("ok   TXT: id hex (any case), v list, udp/raw flags, unknown keys, bad ids refused\n");
}

static void eui64(void)
{
    struct in6_addr a;
    uint8_t m[6];
    inet_pton(AF_INET6, "fe80::5054:ff:fe12:343e", &a);
    assert(eui64_mac(&a, m));
    static const uint8_t want[6] = { 0x52, 0x54, 0x00, 0x12, 0x34, 0x3e };
    assert(!memcmp(m, want, 6));
    inet_pton(AF_INET6, "fe80::1c2b:5a9e:8d01:44c7", &a);   /* stable-privacy: no MAC in it */
    assert(!eui64_mac(&a, m));
    printf("ok   EUI-64 link-local -> MAC; privacy addresses give none\n");
}

static void DNSSD_API on_reg(DNSServiceRef r, DNSServiceFlags f, DNSServiceErrorType e, const char *n, const char *t, const char *d, void *c)
{
    (void)r; (void)f; (void)n; (void)t; (void)d;
    *(int *)c = e ? -1 : 1;
}

static void live(void)
{
    char nbuf[64];
    snprintf(nbuf, sizeof nbuf, "etad-test-%d", (int)getpid());
    const char *name = nbuf;
    TXTRecordRef t;
    TXTRecordCreate(&t, 0, NULL);
    TXTRecordSetValue(&t, "txtvers", 1, "1");
    TXTRecordSetValue(&t, "id", 32, "f00dfeedf00dfeedf00dfeedf00dfeed");
    TXTRecordSetValue(&t, "v", 1, "1");
    TXTRecordSetValue(&t, "udp", 1, "0");
    TXTRecordSetValue(&t, "raw", 1, "1");
    dispatch_queue_t q = dispatch_queue_create("test.dnssd", DISPATCH_QUEUE_SERIAL);
    DNSServiceRef reg = NULL;
    __block int registered = 0;
    if (DNSServiceRegister(&reg, 0, kDNSServiceInterfaceIndexLocalOnly, name, "_eta._udp", "local.", NULL, htons(47111),
                           TXTRecordGetLength(&t), TXTRecordGetBytesPtr(&t), on_reg, (void *)&registered) != kDNSServiceErr_NoError) {
        printf("skip live DNS-SD: mDNSResponder unavailable\n");
        TXTRecordDeallocate(&t);
        return;
    }
    TXTRecordDeallocate(&t);
    DNSServiceSetDispatchQueue(reg, q);
    if (dnssd_start(q)) {
        printf("skip live DNS-SD: browse refused\n");
        dispatch_sync(q, ^{ DNSServiceRefDeallocate(reg); });
        return;
    }
    __block bool found = false;
    __block disc_rec got;
    for (int i = 0; i < 300 && !found; i++) {   /* 3 s */
        usleep(10000);
        dispatch_sync(q, ^{
            const disc_rec *d = dnssd_table();
            for (int k = 0; k < DISC_MAX; k++)
                if (d[k].used && d[k].have_txt && !strcmp(d[k].name, name)) { found = true; got = d[k]; }
        });
    }
    if (!found && registered < 0) {
        printf("skip live DNS-SD: registration failed\n");
    } else {
        assert(found);
        static const uint8_t want[16] = { 0xf0, 0x0d, 0xfe, 0xed, 0xf0, 0x0d, 0xfe, 0xed, 0xf0, 0x0d, 0xfe, 0xed, 0xf0, 0x0d, 0xfe, 0xed };
        assert(got.have_id && !memcmp(got.id, want, 16) && got.raw && !got.udp && got.v1);
        printf("ok   live DNS-SD: registered %s, browsed and resolved (interface %s)\n", name, got.ifindex == kDNSServiceInterfaceIndexLocalOnly ? "local-only" : got.ifname);
    }
    /* withdrawal: the entry goes */
    dispatch_sync(q, ^{ DNSServiceRefDeallocate(reg); });
    bool gone = false;
    for (int i = 0; i < 300 && found && !gone; i++) {
        usleep(10000);
        __block bool still = false;
        dispatch_sync(q, ^{
            const disc_rec *d = dnssd_table();
            for (int k = 0; k < DISC_MAX; k++)
                if (d[k].used && !strcmp(d[k].name, name)) still = true;
        });
        gone = !still;
    }
    if (found) {
        assert(gone);
        printf("ok   live DNS-SD: withdrawn service leaves the table\n");
    }
    dnssd_stop();
}

int main(void)
{
    txt();
    eui64();
    live();
    printf("all passed\n");
    return 0;
}
