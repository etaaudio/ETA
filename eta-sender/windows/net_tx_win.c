/* IPv6 link-local UDP binding (SPEC 2.5) for eta-send on Windows: the Winsock
 * mirror of linux/eta-send/net_tx_udp.c. SPDX-License-Identifier: MIT
 * --iface takes the adapter's name as Windows shows it ("Ethernet", "Wi-Fi"),
 * or its interface index; --list-interfaces prints them. `auto` is main.c's. */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <mstcpip.h>
#include "net_tx.h"
#include "eta_proto.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

static int wsa_ready(void)
{
    static int ok;
    WSADATA d;
    if (!ok) ok = WSAStartup(MAKEWORD(2, 2), &d) == 0;
    return ok;
}

static int fail(net_tx *n, const char *what)
{
    fprintf(stderr, "eta-send: UDP %s: Winsock error %d\n", what, WSAGetLastError());
    if (n->fd >= 0) closesocket((SOCKET)n->fd);
    n->fd = -1;
    return -EIO;
}

static bool wifi;   /* the adapter net_udp_open found */
bool net_wifi(const char *ifname) { (void)ifname; return wifi; }

static IP_ADAPTER_ADDRESSES *all_adapters(void)   /* free() it; NULL: none */
{
    ULONG len = 32768;
    IP_ADAPTER_ADDRESSES *aa = NULL;
    for (int tries = 0; tries < 3; tries++) {
        free(aa);
        if (!(aa = malloc(len))) return NULL;
        ULONG r = GetAdaptersAddresses(AF_INET6, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, NULL, aa, &len);
        if (r == NO_ERROR) return aa;
        if (r != ERROR_BUFFER_OVERFLOW) break;
    }
    free(aa);
    return NULL;
}

static bool has_ll(const IP_ADAPTER_ADDRESSES *a)   /* a link-local IPv6 address */
{
    for (const IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u; u = u->Next) {
        const struct sockaddr_in6 *s6 = (const struct sockaddr_in6 *)u->Address.lpSockaddr;
        if (s6->sin6_family == AF_INET6 && s6->sin6_addr.s6_addr[0] == 0xfe && (s6->sin6_addr.s6_addr[1] & 0xc0) == 0x80) return true;
    }
    return false;
}

int net_list(net_if *out, int cap)
{
    if (!wsa_ready()) return 0;
    IP_ADAPTER_ADDRESSES *aa = all_adapters();
    DWORD usual = 0;
    if (GetBestInterface(htonl(0x08080808), &usual)) usual = 0;   /* only asks the route table: nothing is sent */
    int n = 0;
    for (IP_ADAPTER_ADDRESSES *a = aa; a && n < cap; a = a->Next) {
        bool w = a->IfType == IF_TYPE_IEEE80211;
        if ((!w && a->IfType != IF_TYPE_ETHERNET_CSMACD) || !a->Ipv6IfIndex) continue;
        net_if *i = &out[n];
        memset(i, 0, sizeof *i);
        /* a name or description that doesn't fit fails and is left out: half of one opens nothing */
        if (!WideCharToMultiByte(CP_UTF8, 0, a->FriendlyName, -1, i->name, sizeof i->name, NULL, NULL)) continue;
        if (!WideCharToMultiByte(CP_UTF8, 0, a->Description, -1, i->label, sizeof i->label, NULL, NULL)) snprintf(i->label, sizeof i->label, "%s", i->name);
        i->wifi = w;
        i->link = a->OperStatus == IfOperStatusUp && has_ll(a);
        i->usual = usual && a->IfIndex == usual;
        i->mtu = (uint32_t)a->Mtu;
        n++;
    }
    free(aa);
    return n;
}

void net_udp_close(net_tx *n)
{
    if (n->fd >= 0) closesocket((SOCKET)n->fd);
    n->fd = -1;
}

/* Walk the adapters; with list set, print them, else find `name`. Returns the adapter's IPv6 index or 0. */
static unsigned adapters(const char *name, uint32_t *mtu, int list)
{
    IP_ADAPTER_ADDRESSES *aa = all_adapters();
    unsigned found = 0;
    char want_idx[16];
    for (IP_ADAPTER_ADDRESSES *a = aa; a; a = a->Next) {
        char fn[256] = "";
        WideCharToMultiByte(CP_UTF8, 0, a->FriendlyName, -1, fn, sizeof fn, NULL, NULL);
        bool ll = has_ll(a);
        if (list) {
            if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            printf("  %-28s index %-3lu mtu %-5lu %-4s %s\n", fn, (unsigned long)a->Ipv6IfIndex, (unsigned long)a->Mtu,
                   a->OperStatus == IfOperStatusUp ? "up" : "down", ll ? "link-local IPv6" : "(no link-local IPv6)");
            continue;
        }
        snprintf(want_idx, sizeof want_idx, "%lu", (unsigned long)a->Ipv6IfIndex);
        if (!_stricmp(fn, name) || !strcmp(want_idx, name)) {
            found = (unsigned)a->Ipv6IfIndex;
            *mtu = (uint32_t)a->Mtu;
            wifi = a->IfType == IF_TYPE_IEEE80211;
            if (a->OperStatus != IfOperStatusUp) fprintf(stderr, "eta-send: warning: %s is not connected\n", fn);
            if (!ll) fprintf(stderr, "eta-send: warning: %s has no link-local IPv6 address (is IPv6 enabled on it?)\n", fn);
            break;
        }
    }
    free(aa);
    return found;
}

void net_win_list_interfaces(void)
{
    uint32_t m;
    printf("Interfaces (use the name or index with --iface):\n");
    adapters(NULL, &m, 1);
}

int net_udp_open(net_tx *n, const char *ifname)
{
    if (!wsa_ready()) { fprintf(stderr, "eta-send: Winsock didn't start\n"); return -EIO; }
    n->fd = -1;
    unsigned idx = adapters(ifname, &n->mtu, 0);
    if (!idx) {
        fprintf(stderr, "eta-send: no interface named \"%s\" (try --list-interfaces)\n", ifname);
        return -ENODEV;
    }
    n->ifindex = (int)idx;
    n->max_packet = n->mtu > NET_UDP_HEADERS ? n->mtu - NET_UDP_HEADERS : 0;
    SOCKET s = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return fail(n, "socket");
    n->fd = (int)s;
    DWORD one = 1, zero = 0, hops = 1, didx = idx;
    BOOL no = FALSE;
    DWORD got;
    WSAIoctl(s, SIO_UDP_CONNRESET, &no, sizeof no, NULL, 0, &got, NULL, NULL);   /* ICMP "port unreachable" must not error later reads */
    if (setsockopt(s, IPPROTO_IPV6, IPV6_MULTICAST_IF, (const char *)&didx, sizeof didx)) return fail(n, "IPV6_MULTICAST_IF");
    setsockopt(s, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, (const char *)&hops, sizeof hops);
    setsockopt(s, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, (const char *)&zero, sizeof zero);
    if (setsockopt(s, IPPROTO_IPV6, IPV6_DONTFRAG, (const char *)&one, sizeof one)) return fail(n, "IPV6_DONTFRAG");   /* SPEC 2.5 */
    struct sockaddr_in6 me = { .sin6_family = AF_INET6, .sin6_addr = IN6ADDR_ANY_INIT };   /* ephemeral port */
    if (bind(s, (struct sockaddr *)&me, sizeof me)) return fail(n, "bind");
    u_long nb = 1;
    if (ioctlsocket(s, FIONBIO, &nb)) return fail(n, "non-blocking");
    return 0;
}

int net_udp_send(net_tx *n, const net_addr *dst, const void *buf, size_t len)
{
    struct sockaddr_in6 to = { .sin6_family = AF_INET6, .sin6_port = htons(dst->port), .sin6_scope_id = dst->scope };
    memcpy(&to.sin6_addr, dst->ip6, 16);
    if (sendto((SOCKET)n->fd, buf, (int)len, 0, (struct sockaddr *)&to, sizeof to) == (int)len) return 0;
    int e = WSAGetLastError();
    return e == WSAEWOULDBLOCK || e == WSAENOBUFS ? 0 : -EIO;   /* a full queue drops this packet, as a wire would */
}

int net_udp_recv(net_tx *n, uint8_t *buf, size_t cap, net_addr *src)
{
    for (;;) {
        struct sockaddr_in6 from;
        int fl = sizeof from;
        int r = recvfrom((SOCKET)n->fd, (char *)buf, (int)cap, 0, (struct sockaddr *)&from, &fl);
        if (r < 0) {
            int e = WSAGetLastError();
            if (e == WSAEWOULDBLOCK) return 0;
            if (e == WSAECONNRESET || e == WSAEMSGSIZE) continue;   /* stray ICMP, or a datagram larger than cap */
            fprintf(stderr, "eta-send: UDP receive: Winsock error %d\n", e);
            return -EIO;
        }
        const uint8_t *a = from.sin6_addr.s6_addr;
        if (from.sin6_family != AF_INET6 || a[0] != 0xfe || (a[1] & 0xc0) != 0x80) continue;   /* link-local only */
        src->kind = NET_UDP;
        memcpy(src->ip6, a, 16);
        src->scope = from.sin6_scope_id ? from.sin6_scope_id : (uint32_t)n->ifindex;
        src->port = ntohs(from.sin6_port);
        return r;
    }
}
