/* Design item 42: raw Ethernet through BPF, and the UDP binding beside it. SPDX-License-Identifier: MIT
 * From linux/eta-send/net_tx_bpf.c (tested Mac -> Pi). One descriptor per
 * interface does both directions: BPF writes are single syscalls, so the
 * sender thread and the control queue can both write to it.
 * ponytail: one descriptor, not the design's tx/rx pair; split it if M0 shows
 * reads delaying writes. */
#define __APPLE_USE_RFC_3542   /* IPV6_DONTFRAG */
#include "etad.h"
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/bpf.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_media.h>
#include <net/if_types.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/sockio.h>
#include <unistd.h>
#include <CoreFoundation/CoreFoundation.h>
#include <SystemConfiguration/SystemConfiguration.h>

const uint8_t etad_broadcast[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

#define BUF_LEN 32768   /* design: BIOCSBLEN 32 KiB */

static int fail(bpf_if *t, const char *what)
{
    int e = errno;
    fprintf(stderr, "etad: %s: %s: %s\n", t->name, what, strerror(e));
    if (t->fd >= 0) close(t->fd);
    t->fd = -1;
    return -e;
}

static int set_filter(bpf_if *t, const uint8_t *peer)
{
    /* EtherType 0x88B5, and after pairing, source MAC == peer (bytes 6-11). */
    uint32_t hi = peer ? (uint32_t)peer[0] << 24 | peer[1] << 16 | peer[2] << 8 | peer[3] : 0;
    uint32_t lo = peer ? (uint32_t)(peer[4] << 8 | peer[5]) : 0;
    struct bpf_insn any[] = {
        BPF_STMT(BPF_LD + BPF_H + BPF_ABS, 12),
        BPF_JUMP(BPF_JMP + BPF_JEQ + BPF_K, ETA_ETHERTYPE, 0, 1),
        BPF_STMT(BPF_RET + BPF_K, (u_int)-1),
        BPF_STMT(BPF_RET + BPF_K, 0),
    };
    struct bpf_insn one[] = {
        BPF_STMT(BPF_LD + BPF_H + BPF_ABS, 12),
        BPF_JUMP(BPF_JMP + BPF_JEQ + BPF_K, ETA_ETHERTYPE, 0, 5),
        BPF_STMT(BPF_LD + BPF_W + BPF_ABS, 6),
        BPF_JUMP(BPF_JMP + BPF_JEQ + BPF_K, hi, 0, 3),
        BPF_STMT(BPF_LD + BPF_H + BPF_ABS, 10),
        BPF_JUMP(BPF_JMP + BPF_JEQ + BPF_K, lo, 0, 1),
        BPF_STMT(BPF_RET + BPF_K, (u_int)-1),
        BPF_STMT(BPF_RET + BPF_K, 0),
    };
    struct bpf_program prog = peer ? (struct bpf_program){ 8, one } : (struct bpf_program){ 4, any };
    return ioctl(t->fd, BIOCSETF, &prog) < 0 ? fail(t, "BIOCSETF") : 0;
}

/* ---- UDP: IPv6 link-local, for receivers that don't take raw Ethernet (SPEC 2.5), such as Lyte OS ---- */
#define UDP_PORT 47111

void udp_key(const struct in6_addr *ip, uint8_t key[6])
{
    if (!eui64_mac(ip, key)) memcpy(key, ip->s6_addr + 10, 6);
    key[0] |= 1;
}

bool udp_wanted(bpf_if *t, uint64_t now)
{
    if (now - t->last_bcast > 3000000000ull) t->bcasts = 0;
    t->last_bcast = now;
    return ++t->bcasts > 3;   /* raw Ethernet had three tries */
}

void udp_open(bpf_if *t)   /* without it, raw Ethernet still works */
{
    int one = 1, zero = 0, hops = 1;
    t->ifindex = if_nametoindex(t->name);
    t->ufd = socket(AF_INET6, SOCK_DGRAM, 0);
    struct sockaddr_in6 me = { .sin6_len = sizeof me, .sin6_family = AF_INET6, .sin6_addr = IN6ADDR_ANY_INIT };   /* any free port */
    if (t->ufd >= 0 && t->ifindex &&
        !setsockopt(t->ufd, IPPROTO_IPV6, IPV6_V6ONLY, &one, sizeof one) &&
        !setsockopt(t->ufd, IPPROTO_IPV6, IPV6_BOUND_IF, &t->ifindex, sizeof t->ifindex) &&
        !setsockopt(t->ufd, IPPROTO_IPV6, IPV6_MULTICAST_IF, &t->ifindex, sizeof t->ifindex) &&
        !setsockopt(t->ufd, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, &hops, sizeof hops) &&
        !setsockopt(t->ufd, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, &zero, sizeof zero) &&
        !setsockopt(t->ufd, IPPROTO_IPV6, IPV6_DONTFRAG, &one, sizeof one) &&
        !bind(t->ufd, (struct sockaddr *)&me, sizeof me) && fcntl(t->ufd, F_SETFL, O_NONBLOCK) >= 0) return;
    fprintf(stderr, "etad: %s: no UDP: %s\n", t->name, strerror(errno));
    if (t->ufd >= 0) close(t->ufd);
    t->ufd = -1;
}

static int udp_send(bpf_if *t, const struct in6_addr *ip, const void *buf, size_t len)
{
    struct sockaddr_in6 to = { .sin6_len = sizeof to, .sin6_family = AF_INET6, .sin6_port = htons(UDP_PORT), .sin6_addr = *ip, .sin6_scope_id = t->ifindex };
    for (;;) {
        if (sendto(t->ufd, buf, len, 0, (struct sockaddr *)&to, sizeof to) == (ssize_t)len) return 0;
        if (errno != EINTR) return -errno;
    }
}

static int udp_send_key(bpf_if *t, const uint8_t key[6], const void *buf, size_t len)
{
    if (t->ufd < 0) return -ENETDOWN;
    unsigned n = t->udp_n < 8 ? t->udp_n : 8;
    for (unsigned i = 0; i < n; i++)
        if (!memcmp(t->udp[i].key, key, 6)) return udp_send(t, &t->udp[i].ip, buf, len);
    /* Saved from before a restart: its address, if that was made from its MAC, as Linux's are. Otherwise the broadcast finds it. */
    struct in6_addr ip = { .s6_addr = { 0xfe, 0x80, 0, 0, 0, 0, 0, 0, (uint8_t)((key[0] & 0xfe) ^ 2), key[1], key[2], 0xff, 0xfe, key[3], key[4], key[5] } };
    return udp_send(t, &ip, buf, len);
}

static int udp_recv(bpf_if *t, uint8_t *buf, size_t cap, uint8_t src[6])   /* >0 len, 0 none */
{
    while (t->ufd >= 0) {
        struct sockaddr_in6 a;
        socklen_t l = sizeof a;
        ssize_t r = recvfrom(t->ufd, buf, cap, 0, (struct sockaddr *)&a, &l);
        if (r < 0) return 0;   /* a lost interface shows on the raw side */
        if (!r || !IN6_IS_ADDR_LINKLOCAL(&a.sin6_addr) || ntohs(a.sin6_port) != UDP_PORT) continue;
        udp_key(&a.sin6_addr, src);
        unsigned n = t->udp_n < 8 ? t->udp_n : 8, i = 0;
        while (i < n && memcmp(t->udp[i].key, src, 6)) i++;
        if (i == n) {   /* ponytail: the sender thread reads this table unlocked; a slot is rewritten only for a 9th receiver on one cable */
            i = t->udp_n % 8;
            memcpy(t->udp[i].key, src, 6);
            t->udp[i].ip = a.sin6_addr;
            t->udp[i].ip.s6_addr[2] = t->udp[i].ip.s6_addr[3] = 0;   /* macOS may keep the interface number in there */
            t->udp_n++;
        }
        return (int)r;
    }
    return 0;
}

int bpf_open(const char *ifname, bpf_if *t)
{
    memset(t, 0, sizeof *t);
    t->fd = t->ufd = -1;
    struct ifreq ifr = { 0 };
    if (strlen(ifname) >= sizeof ifr.ifr_name) return -ENAMETOOLONG;
    strcpy(ifr.ifr_name, ifname);
    strcpy(t->name, ifname);
    for (int i = 0; i < 256 && t->fd < 0; i++) {
        char dev[16];
        snprintf(dev, sizeof dev, "/dev/bpf%d", i);
        t->fd = open(dev, O_RDWR);
        if (t->fd < 0 && errno != EBUSY) break;
    }
    if (t->fd < 0) return fail(t, "/dev/bpf (needs root)");
    u_int blen = BUF_LEN, one = 1, zero = 0;
    if (ioctl(t->fd, BIOCSBLEN, &blen) < 0) return fail(t, "BIOCSBLEN");   /* before BIOCSETIF */
    if (ioctl(t->fd, BIOCSETIF, &ifr) < 0) return fail(t, "BIOCSETIF");
    if (ioctl(t->fd, BIOCIMMEDIATE, &one) < 0) return fail(t, "BIOCIMMEDIATE");
    if (ioctl(t->fd, BIOCSHDRCMPLT, &one) < 0) return fail(t, "BIOCSHDRCMPLT");
    if (ioctl(t->fd, BIOCSSEESENT, &zero) < 0) return fail(t, "BIOCSSEESENT");
    if (set_filter(t, NULL)) return -EINVAL;
    if (fcntl(t->fd, F_SETFL, O_NONBLOCK) < 0) return fail(t, "O_NONBLOCK");
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0 || ioctl(s, SIOCGIFMTU, &ifr) < 0) { if (s >= 0) close(s); return fail(t, "SIOCGIFMTU"); }
    close(s);
    t->mtu = (uint32_t)ifr.ifr_mtu;
    struct ifaddrs *ifa;
    bool found = false;
    if (getifaddrs(&ifa) == 0) {
        for (struct ifaddrs *a = ifa; a; a = a->ifa_next) {
            if (!a->ifa_addr || a->ifa_addr->sa_family != AF_LINK || strcmp(a->ifa_name, ifname)) continue;
            const struct sockaddr_dl *dl = (const struct sockaddr_dl *)a->ifa_addr;
            if (dl->sdl_alen == 6) { memcpy(t->mac, LLADDR(dl), 6); found = true; }
        }
        freeifaddrs(ifa);
    }
    if (!found) { errno = ENXIO; return fail(t, "MAC address"); }
    t->rcap = BUF_LEN;
    t->rbuf = malloc(t->rcap);
    udp_open(t);
    return t->rbuf ? 0 : -ENOMEM;
}

int bpf_set_peer(bpf_if *t, const uint8_t mac[6]) { return set_filter(t, mac); }

int bpf_send(bpf_if *t, const uint8_t dst[6], const void *buf, size_t len)
{
    uint8_t f[14 + ETA_MAX_PACKET];
    if (len > ETA_MAX_PACKET) return -EMSGSIZE;
    if (!memcmp(dst, etad_broadcast, 6)) {
        static const struct in6_addr all = { .s6_addr = { 0xff, 0x02, [15] = 1 } };
        if (t->ufd >= 0 && udp_wanted(t, clock_gettime_nsec_np(CLOCK_UPTIME_RAW))) udp_send(t, &all, buf, len);
    } else if (is_udp(dst)) return udp_send_key(t, dst, buf, len);
    memcpy(f, dst, 6);
    memcpy(f + 6, t->mac, 6);
    f[12] = ETA_ETHERTYPE >> 8;
    f[13] = ETA_ETHERTYPE & 0xff;
    memcpy(f + 14, buf, len);
    size_t flen = 14 + len;
    if (flen < 60) { memset(f + flen, 0, 60 - flen); flen = 60; }
    for (;;) {
        if (write(t->fd, f, flen) == (ssize_t)flen) return 0;
        if (errno != EINTR) return -errno;
    }
}

int bpf_recv(bpf_if *t, uint8_t *buf, size_t cap, uint8_t src[6])
{
    for (;;) {
        if (t->roff >= t->rlen) {
            ssize_t r = read(t->fd, t->rbuf, t->rcap);   /* BPF reads use the full buffer size */
            if (r < 0 && errno != EAGAIN && errno != EINTR) return -errno;
            if (r <= 0) return udp_recv(t, buf, cap, src);
            t->rlen = (size_t)r;
            t->roff = 0;
        }
        const struct bpf_hdr *h = (const struct bpf_hdr *)(t->rbuf + t->roff);
        const uint8_t *f = t->rbuf + t->roff + h->bh_hdrlen;
        size_t caplen = h->bh_caplen;
        t->roff += BPF_WORDALIGN(h->bh_hdrlen + h->bh_caplen);
        if (caplen < 14 || !memcmp(f + 6, t->mac, 6)) continue;
        size_t len = caplen - 14 < cap ? caplen - 14 : cap;
        memcpy(src, f + 6, 6);
        memcpy(buf, f + 14, len);
        return (int)len;
    }
}

void bpf_close(bpf_if *t)
{
    if (t->fd >= 0) close(t->fd);
    if (t->ufd >= 0) close(t->ufd);
    free(t->rbuf);
    t->fd = t->ufd = -1;
    t->rbuf = NULL;
}

/* Link from the media status; interfaces that don't report media fall back to IFF_RUNNING. */
void iface_refresh(const char *name, bool *link, uint32_t *mtu)
{
    *link = false;
    *mtu = 0;
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return;
    struct ifmediareq m = { 0 };
    strlcpy(m.ifm_name, name, sizeof m.ifm_name);
    if (ioctl(s, SIOCGIFMEDIA, &m) == 0 && (m.ifm_status & IFM_AVALID)) {
        *link = (m.ifm_status & IFM_ACTIVE) != 0;
    } else {
        struct ifreq fl = { 0 };
        strlcpy(fl.ifr_name, name, sizeof fl.ifr_name);
        *link = ioctl(s, SIOCGIFFLAGS, &fl) == 0 && (fl.ifr_flags & IFF_RUNNING);
    }
    struct ifreq r = { 0 };
    strlcpy(r.ifr_name, name, sizeof r.ifr_name);
    if (ioctl(s, SIOCGIFMTU, &r) == 0) *mtu = (uint32_t)r.ifr_mtu;
    close(s);
}

/* User-visible names ("Wi-Fi", "USB 10/100/1000 LAN") from SystemConfiguration. */
void iface_label(const char *bsd, char *out, size_t cap)
{
    strlcpy(out, bsd, cap);
    CFArrayRef all = SCNetworkInterfaceCopyAll();
    if (!all) return;
    for (CFIndex i = 0; i < CFArrayGetCount(all); i++) {
        SCNetworkInterfaceRef ni = (SCNetworkInterfaceRef)CFArrayGetValueAtIndex(all, i);
        CFStringRef b = SCNetworkInterfaceGetBSDName(ni), l = SCNetworkInterfaceGetLocalizedDisplayName(ni);
        char nb[32];
        if (b && l && CFStringGetCString(b, nb, sizeof nb, kCFStringEncodingUTF8) && !strcmp(nb, bsd)) {
            if (!CFStringGetCString(l, out, (CFIndex)cap, kCFStringEncodingUTF8)) strlcpy(out, bsd, cap);
            break;
        }
    }
    CFRelease(all);
}

/* Every en* that is Ethernet-type (Wi-Fi is IFT_ETHER too), up, wired or Wi-Fi.
 * Without its label: that lookup takes about 5 ms each, and the control queue scans every 2 s while music plays.
 * kind: the functional type (wired / Wi-Fi infrastructure), else 802.11 media. */
int iface_scan(iface_info *out, int max)
{
    struct ifaddrs *ifa;
    int n = 0, s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0 || getifaddrs(&ifa)) { if (s >= 0) close(s); return 0; }
    for (struct ifaddrs *a = ifa; a && n < max; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_LINK || strncmp(a->ifa_name, "en", 2)) continue;
        if (strlen(a->ifa_name) >= 16 || !(a->ifa_flags & IFF_UP)) continue;
        const struct sockaddr_dl *dl = (const struct sockaddr_dl *)a->ifa_addr;
        if (dl->sdl_type != IFT_ETHER) continue;
        struct ifreq fr = { 0 };
        strlcpy(fr.ifr_name, a->ifa_name, sizeof fr.ifr_name);
        int ft = ioctl(s, SIOCGIFFUNCTIONALTYPE, &fr) == 0 ? (int)fr.ifr_ifru.ifru_functional_type : -1;
        bool wifi = ft == IFRTYPE_FUNCTIONAL_WIFI_INFRA;
        if (ft != IFRTYPE_FUNCTIONAL_WIRED && !wifi) {   /* unknown functional type: ask the media */
            struct ifmediareq m = { 0 };
            strlcpy(m.ifm_name, a->ifa_name, sizeof m.ifm_name);
            if (ioctl(s, SIOCGIFMEDIA, &m) < 0) continue;
            int t = IFM_TYPE(m.ifm_current ? m.ifm_current : m.ifm_active);
            if (t == IFM_IEEE80211) wifi = true;
            else if (t != IFM_ETHER) continue;
        }
        iface_info *f = &out[n++];
        memset(f, 0, sizeof *f);
        strcpy(f->name, a->ifa_name);
        f->wifi = wifi;
        iface_refresh(f->name, &f->link, &f->mtu);
    }
    freeifaddrs(ifa);
    close(s);
    return n;
}
