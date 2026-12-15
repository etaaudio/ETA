/* SPDX-License-Identifier: MIT */
#include "net_tx.h"
#include "eta_proto.h"
#include <arpa/inet.h>
#include <errno.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

int net_raw_open(net_tx *n, const char *ifname)
{
    struct ifreq ifr = { 0 };
    if (strlen(ifname) >= sizeof ifr.ifr_name) return -ENAMETOOLONG;
    strcpy(ifr.ifr_name, ifname);

    n->fd = socket(AF_PACKET, SOCK_DGRAM | SOCK_CLOEXEC, htons(ETA_ETHERTYPE));
    if (n->fd < 0) {
        int e = errno;
        fprintf(stderr, "eta-send: raw socket: %s%s\n", strerror(e), e == EPERM ? " (run as root or give CAP_NET_RAW)" : "");
        return -e;
    }
    if (ioctl(n->fd, SIOCGIFINDEX, &ifr) < 0 || (n->ifindex = ifr.ifr_ifindex, ioctl(n->fd, SIOCGIFMTU, &ifr) < 0)) {
        int e = errno;
        fprintf(stderr, "eta-send: interface %s: %s\n", ifname, strerror(e));
        close(n->fd);
        return -e;
    }
    n->mtu = (uint32_t)ifr.ifr_mtu;
    n->max_packet = n->mtu;
    struct sockaddr_ll sll = { .sll_family = AF_PACKET, .sll_protocol = htons(ETA_ETHERTYPE), .sll_ifindex = n->ifindex };
    if (bind(n->fd, (struct sockaddr *)&sll, sizeof sll) < 0) {
        int e = errno;
        fprintf(stderr, "eta-send: bind %s: %s\n", ifname, strerror(e));
        close(n->fd);
        return -e;
    }
    return 0;
}

int net_raw_send(net_tx *n, const uint8_t dst[6], const void *buf, size_t len)
{
    struct sockaddr_ll sll = { .sll_family = AF_PACKET, .sll_protocol = htons(ETA_ETHERTYPE),
                               .sll_ifindex = n->ifindex, .sll_halen = 6 };
    memcpy(sll.sll_addr, dst, 6);
    for (;;) {
        if (sendto(n->fd, buf, len, 0, (struct sockaddr *)&sll, sizeof sll) == (ssize_t)len) return 0;
        if (errno != EINTR) return -errno;
    }
}

int net_raw_recv(net_tx *n, uint8_t *buf, size_t cap, uint8_t src[6])
{
    for (;;) {
        struct sockaddr_ll sll;
        socklen_t sl = sizeof sll;
        ssize_t r = recvfrom(n->fd, buf, cap, MSG_DONTWAIT, (struct sockaddr *)&sll, &sl);
        if (r < 0) {
            if (errno == EINTR) continue;
            return errno == EAGAIN || errno == EWOULDBLOCK ? 0 : -errno;
        }
        if (sll.sll_pkttype == PACKET_OUTGOING) continue;   /* our own packets loop back to packet sockets */
        if (sll.sll_pkttype == PACKET_OTHERHOST) continue;  /* for another MAC on this link (another sender, promiscuous mode) */
        if (sll.sll_ifindex != n->ifindex) continue;        /* for a macvlan on our interface: the kernel passes us those too */
        memcpy(src, sll.sll_addr, 6);
        return (int)r;
    }
}
