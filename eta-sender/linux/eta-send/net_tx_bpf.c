/* macOS raw Ethernet via BPF (design: Transport, "BPF (preferred)"; M0 test a).
 * SPDX-License-Identifier: MIT
 * Same API as net_tx.c. One descriptor sends and receives; etad will use two. */
#include "net_tx.h"
#include "eta_proto.h"
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/bpf.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>


#define BUF_LEN 65536

static int fail(net_tx *n, const char *what)
{
    int e = errno;
    fprintf(stderr, "eta-send: %s: %s\n", what, strerror(e));
    if (n->fd >= 0) close(n->fd);
    return -e;
}

int net_raw_open(net_tx *n, const char *ifname)
{
    struct ifreq ifr = { 0 };
    if (strlen(ifname) >= sizeof ifr.ifr_name) return -ENAMETOOLONG;
    strcpy(ifr.ifr_name, ifname);

    n->fd = -1;
    for (int i = 0; i < 256 && n->fd < 0; i++) {
        char dev[16];
        snprintf(dev, sizeof dev, "/dev/bpf%d", i);
        n->fd = open(dev, O_RDWR);
        if (n->fd < 0 && errno != EBUSY) break;
    }
    if (n->fd < 0) {
        int e = errno;
        fprintf(stderr, "eta-send: /dev/bpf: %s%s\n", strerror(e), e == EACCES ? " (run with sudo)" : "");
        return -e;
    }
    u_int blen = BUF_LEN, one = 1, zero = 0;
    struct bpf_insn insn[] = {   /* accept only EtherType 0x88B5 */
        BPF_STMT(BPF_LD + BPF_H + BPF_ABS, 12),
        BPF_JUMP(BPF_JMP + BPF_JEQ + BPF_K, ETA_ETHERTYPE, 0, 1),
        BPF_STMT(BPF_RET + BPF_K, (u_int)-1),
        BPF_STMT(BPF_RET + BPF_K, 0),
    };
    struct bpf_program prog = { 4, insn };
    if (ioctl(n->fd, BIOCSBLEN, &blen) < 0) return fail(n, "BIOCSBLEN");   /* before BIOCSETIF */
    if (ioctl(n->fd, BIOCSETIF, &ifr) < 0) return fail(n, ifname);
    if (ioctl(n->fd, BIOCIMMEDIATE, &one) < 0) return fail(n, "BIOCIMMEDIATE");
    if (ioctl(n->fd, BIOCSHDRCMPLT, &one) < 0) return fail(n, "BIOCSHDRCMPLT");   /* we write the source MAC */
    if (ioctl(n->fd, BIOCSSEESENT, &zero) < 0) return fail(n, "BIOCSSEESENT");   /* don't read our own sends */
    if (ioctl(n->fd, BIOCSETF, &prog) < 0) return fail(n, "BIOCSETF");
    if (fcntl(n->fd, F_SETFL, O_NONBLOCK) < 0) return fail(n, "O_NONBLOCK");

    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0 || ioctl(s, SIOCGIFMTU, &ifr) < 0) return fail(n, "SIOCGIFMTU");
    close(s);
    n->mtu = (uint32_t)ifr.ifr_mtu;
    n->max_packet = n->mtu;

    struct ifaddrs *ifa, *a;
    bool found = false;
    if (getifaddrs(&ifa) == 0) {
        for (a = ifa; a; a = a->ifa_next) {
            if (a->ifa_addr && a->ifa_addr->sa_family == AF_LINK && !strcmp(a->ifa_name, ifname)) {
                const struct sockaddr_dl *dl = (const struct sockaddr_dl *)a->ifa_addr;
                if (dl->sdl_alen == 6) { memcpy(n->mac, LLADDR(dl), 6); found = true; }
            }
        }
        freeifaddrs(ifa);
    }
    if (!found) { errno = ENXIO; return fail(n, "interface MAC address"); }

    n->rcap = BUF_LEN;
    n->rbuf = malloc(n->rcap);
    n->rlen = n->roff = 0;
    return n->rbuf ? 0 : -ENOMEM;
}

int net_raw_send(net_tx *n, const uint8_t dst[6], const void *buf, size_t len)
{
    uint8_t f[14 + ETA_MAX_PACKET];
    if (len > ETA_MAX_PACKET) return -EMSGSIZE;
    memcpy(f, dst, 6);
    memcpy(f + 6, n->mac, 6);
    f[12] = ETA_ETHERTYPE >> 8;
    f[13] = ETA_ETHERTYPE & 0xff;
    memcpy(f + 14, buf, len);
    size_t flen = 14 + len;
    if (flen < 60) {   /* Ethernet minimum; the receiver finds the real length from the ETA header */
        memset(f + flen, 0, 60 - flen);
        flen = 60;
    }
    for (;;) {
        if (write(n->fd, f, flen) == (ssize_t)flen) return 0;
        if (errno != EINTR) return -errno;
    }
}

int net_raw_recv(net_tx *n, uint8_t *buf, size_t cap, uint8_t src[6])
{
    for (;;) {
        if (n->roff >= n->rlen) {
            ssize_t r = read(n->fd, n->rbuf, n->rcap);   /* BPF reads must use the full buffer size */
            if (r < 0) return errno == EAGAIN || errno == EINTR ? 0 : -errno;
            if (r == 0) return 0;
            n->rlen = (size_t)r;
            n->roff = 0;
        }
        const struct bpf_hdr *h = (const struct bpf_hdr *)(n->rbuf + n->roff);
        const uint8_t *f = n->rbuf + n->roff + h->bh_hdrlen;
        size_t caplen = h->bh_caplen;
        n->roff += BPF_WORDALIGN(h->bh_hdrlen + h->bh_caplen);
        if (caplen < 14 || !memcmp(f + 6, n->mac, 6)) continue;
        size_t len = caplen - 14 < cap ? caplen - 14 : cap;
        memcpy(src, f + 6, 6);
        memcpy(buf, f + 14, len);
        return (int)len;
    }
}
