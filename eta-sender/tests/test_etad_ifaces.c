/* etad interface enumeration and JSON builders, no root and no BPF. SPDX-License-Identifier: MIT
 * Build: make -C mac test-etad */
#include "etad.h"
#include <poll.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <net/if.h>
#include <unistd.h>

static void escaping(void)
{
    char o[64];
    assert(json_str(o, sizeof o, "plain", false) == 7 && !strcmp(o, "\"plain\""));
    assert(json_str(o, sizeof o, "a\"b\\c", false) > 0 && !strcmp(o, "\"a\\\"b\\\\c\""));
    assert(json_str(o, sizeof o, "tab\there\n", false) > 0 && !strcmp(o, "\"tab\\u0009here\\u000a\""));
    assert(json_str(o, sizeof o, "Caf\xc3\xa9", false) > 0 && !strcmp(o, "\"Caf??\""));        /* network: ASCII only */
    assert(json_str(o, sizeof o, "Caf\xc3\xa9", true) > 0 && !strcmp(o, "\"Caf\xc3\xa9\""));    /* macOS label: UTF-8 kept */
    assert(json_str(o, 6, "toolong", false) == -1);                                            /* never truncates silently */
    printf("ok   JSON string escaping\n");
}

static void interfaces_json(void)
{
    iface_info f[2] = {
        { "en14", "USB 10/100/1000 LAN", false, true, 1500 },
        { "en0", "Wi-\"Fi\"\n", true, false, 1500 },
    };
    char *j = json_interfaces(f, 2, "auto", 0);
    assert(j);
    assert(!strncmp(j, "{\"ok\":true,\"mode\":\"auto\",\"interfaces\":[", 39));
    assert(strstr(j, "{\"name\":\"en14\",\"kind\":\"ethernet\",\"label\":\"USB 10/100/1000 LAN\",\"mtu\":1500,\"link\":true,\"selected\":true}"));
    assert(strstr(j, "{\"name\":\"en0\",\"kind\":\"wifi\",\"label\":\"Wi-\\\"Fi\\\"\\u000a\",\"mtu\":1500,\"link\":false,\"selected\":false}"));
    assert(j[strlen(j) - 1] == '\n' && !strchr(j, '\t'));
    free(j);
    j = json_interfaces(f, 0, "en0", -1);
    assert(j && !strcmp(j, "{\"ok\":true,\"mode\":\"en0\",\"interfaces\":[]}\n"));
    free(j);
    printf("ok   interfaces reply shape\n");
}

/* This Mac: whatever en* exist. Prints them, checks the invariants. */
static void scan(void)
{
    iface_info f[ETAD_MAX_IF];
    int n = iface_scan(f, ETAD_MAX_IF), wifi = 0;
    uint64_t best = UINT64_MAX;   /* it runs every 2 s while music plays: 27 ms and more until 1.1.13 */
    for (int i = 0; i < 5; i++) {
        iface_info g[ETAD_MAX_IF];
        uint64_t t = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        iface_scan(g, ETAD_MAX_IF);
        t = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t;
        if (t < best) best = t;
    }
    printf("     one scan takes %.2f ms\n", (double)best / 1e6);
    assert(best < 5000000);
    for (int i = 0; i < n; i++) {
        iface_label(f[i].name, f[i].label, sizeof f[i].label);
        printf("     %-6s %-8s link %-4s mtu %-5u \"%s\"\n", f[i].name, f[i].wifi ? "wifi" : "ethernet", f[i].link ? "up" : "down",
               f[i].mtu, f[i].label);
        assert(!strncmp(f[i].name, "en", 2) && f[i].label[0] && f[i].mtu >= 576);
        bool link;
        uint32_t mtu;
        iface_refresh(f[i].name, &link, &mtu);
        assert(link == f[i].link && mtu == f[i].mtu);
        wifi += f[i].wifi;
    }
    assert(wifi <= 1 || n > 1);
    char *j = json_interfaces(f, n, "auto", -1);
    assert(j);
    free(j);
    printf("ok   scanned %d interface(s), %d Wi-Fi\n", n, wifi);
}

/* The UDP binding over the loopback interface, against a socket standing in for a receiver. */
static void udp(void)
{
    struct in6_addr a;
    uint8_t k[6], k2[6];
    assert(inet_pton(AF_INET6, "fe80::211:22ff:fe33:4455", &a) == 1);
    udp_key(&a, k);
    assert(is_udp(k) && !memcmp(k + 1, "\x11\x22\x33\x44\x55", 5) && (k[0] & 0xfe) == 0);   /* a MAC's address */
    assert(inet_pton(AF_INET6, "fe80::a1b2:c3d4:e5f6:789", &a) == 1);
    udp_key(&a, k2);
    assert(is_udp(k2) && memcmp(k, k2, 6) && !is_udp((const uint8_t *)"\x02\x11\x22\x33\x44\x55"));

    bpf_if t = { .fd = -1, .ufd = -1, .name = "lo0" };
    int p[2];
    assert(!pipe(p) && !fcntl(p[0], F_SETFL, O_NONBLOCK));
    t.fd = p[0];   /* a raw side that never hears anything */
    t.rcap = 4096;
    t.rbuf = malloc(t.rcap);
    udp_open(&t);
    int rx = socket(AF_INET6, SOCK_DGRAM, 0);
    struct sockaddr_in6 me = { .sin6_len = sizeof me, .sin6_family = AF_INET6, .sin6_port = htons(47111), .sin6_scope_id = if_nametoindex("lo0") }, from;
    assert(t.rbuf && t.ufd >= 0 && inet_pton(AF_INET6, "fe80::1", &me.sin6_addr) == 1);
    if (bind(rx, (struct sockaddr *)&me, sizeof me)) { printf("skip UDP over loopback: port 47111 is taken\n"); return; }
    /* it says something first, as a receiver's CAPS answers a HELLO: from then on its key reaches it */
    socklen_t l = sizeof from;
    assert(!getsockname(t.ufd, (struct sockaddr *)&from, &l));
    from.sin6_addr = me.sin6_addr;
    from.sin6_scope_id = me.sin6_scope_id;
    assert(sendto(rx, "caps", 4, 0, (struct sockaddr *)&from, sizeof from) == 4);
    uint8_t b[64], src[6];
    struct pollfd in = { .fd = t.ufd, .events = POLLIN };   /* loopback delivers a moment later */
    assert(poll(&in, 1, 2000) == 1 && bpf_recv(&t, b, sizeof b, src) == 4 && !memcmp(b, "caps", 4) && is_udp(src));
    assert(!bpf_recv(&t, b, sizeof b, src));
    assert(!bpf_send(&t, src, "audio", 5) && recv(rx, b, sizeof b, 0) == 5 && !memcmp(b, "audio", 5));
    int other = socket(AF_INET6, SOCK_DGRAM, 0);   /* not from the ETA port: ignored */
    assert(sendto(other, "x", 1, 0, (struct sockaddr *)&from, sizeof from) == 1 && poll(&in, 1, 2000) == 1 && !bpf_recv(&t, b, sizeof b, src));
    close(other); close(rx); close(p[1]);
    bpf_close(&t);

    bpf_if w = { 0 };   /* raw Ethernet gets three tries, then UDP joins in; after a pause raw is first again */
    uint64_t s = 1000000000ull;
    assert(!udp_wanted(&w, 100 * s) && !udp_wanted(&w, 101 * s) && !udp_wanted(&w, 102 * s) && udp_wanted(&w, 103 * s));
    assert(udp_wanted(&w, 104 * s) && !udp_wanted(&w, 120 * s));
    printf("ok   UDP: keys, both ways over loopback, raw tried first\n");
}

int main(void)
{
    udp();
    escaping();
    interfaces_json();
    scan();
    printf("all passed\n");
    return 0;
}
