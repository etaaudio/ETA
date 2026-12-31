/* What needs Linux's own C structs, macros or shared memory, so it can't be Blood: the packet ring (TPACKET_V2, which the kernel fills while
 * we read), arrival stamps in recvmsg's control data, busy polling, capabilities, and a thread's CPU and real-time priority. Only that; what
 * is in the packets is Blood's. 2.8.1's net.c, but for one thing: a packet is copied out and its slot given back at once.
 * SPDX-License-Identifier: MIT */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <linux/capability.h>
#include <linux/if_packet.h>
#include <linux/net_tstamp.h>
#include <net/if.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define ETHERTYPE  0x88B5
#define UDP_PORT   47111   /* SPEC 2.5, until registered */
#define FRAME_SIZE 16384
#define BLOCK_SIZE 65536
#define BLOCK_NR   128
#define FRAME_NR   (BLOCK_SIZE / FRAME_SIZE * BLOCK_NR)

/* As rx.Arrived and rx.To in linux.blood. */
struct etarx_arrived { uint64_t at; uint32_t len, scope; uint16_t port; uint8_t udp, hardware; uint8_t addr[16]; };
struct etarx_to { uint32_t scope; uint16_t port; uint8_t udp, unused; uint8_t addr[16]; };

static struct {
    int fd, udp;        /* -1: closed */
    int ifindex;
    uint32_t mtu, next;
    uint8_t *map;
} net = { .fd = -1, .udp = -1 };

static int fail(const char *what)
{
    int e = errno;
    fprintf(stderr, "eta-rx: %s: %s%s\n", what, strerror(e), e == EPERM ? " (needs CAP_NET_RAW)" : "");
    if (net.fd >= 0) close(net.fd);
    net.fd = -1;
    return e;
}

/* UDP [::]:47111 on this interface (SPEC 2.5). Best effort: without it the receiver still works on raw Ethernet. */
static int udp_open(const char *ifname)
{
    int fd = socket(AF_INET6, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0), one = 1, zero = 0, hops = 1;
    unsigned idx = (unsigned)net.ifindex;
    struct sockaddr_in6 me = { .sin6_family = AF_INET6, .sin6_port = htons(UDP_PORT), .sin6_addr = IN6ADDR_ANY_INIT };
    struct ipv6_mreq all = { .ipv6mr_interface = idx };
    all.ipv6mr_multiaddr.s6_addr[0] = 0xff; all.ipv6mr_multiaddr.s6_addr[1] = 0x02; all.ipv6mr_multiaddr.s6_addr[15] = 0x01;
    if (fd < 0) goto fail;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, ifname, (socklen_t)strlen(ifname)))
        fprintf(stderr, "eta-rx: UDP: not bound to %s (%s); accepting link-local packets for its scope only\n", ifname, strerror(errno));
    if (bind(fd, (struct sockaddr *)&me, sizeof me)) goto fail;
    setsockopt(fd, IPPROTO_IPV6, IPV6_JOIN_GROUP, &all, sizeof all);   /* ff02::1: HELLO (hosts are members anyway) */
    setsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_IF, &idx, sizeof idx);
    setsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_HOPS, &hops, sizeof hops);
    setsockopt(fd, IPPROTO_IPV6, IPV6_MULTICAST_LOOP, &zero, sizeof zero);
    setsockopt(fd, IPPROTO_IPV6, IPV6_DONTFRAG, &one, sizeof one);
    setsockopt(fd, SOL_SOCKET, SO_TIMESTAMPNS, &one, sizeof one);        /* software arrival stamps */
    return fd;
fail:
    fprintf(stderr, "eta-rx: warning: no UDP binding on port %d (%s); raw Ethernet only\n", UDP_PORT, strerror(errno));
    if (fd >= 0) close(fd);
    return -1;
}

/* 0, or why not, which it has already said. */
int etarx_net_open(const char *ifname)
{
    struct ifreq ifr = { 0 };
    if (strlen(ifname) >= sizeof ifr.ifr_name) return ENAMETOOLONG;
    strcpy(ifr.ifr_name, ifname);
    /* a datagram socket: the kernel strips the Ethernet header, gives the source address in sockaddr_ll, and builds the header when we send */
    net.fd = socket(AF_PACKET, SOCK_DGRAM | SOCK_CLOEXEC, htons(ETHERTYPE));
    if (net.fd < 0) return fail("raw socket");
    if (ioctl(net.fd, SIOCGIFINDEX, &ifr) < 0) return fail(ifname);
    net.ifindex = ifr.ifr_ifindex;
    if (ioctl(net.fd, SIOCGIFMTU, &ifr) < 0) return fail(ifname);
    net.mtu = (uint32_t)ifr.ifr_mtu;
    int v = TPACKET_V2, one = 1, ts = SOF_TIMESTAMPING_RAW_HARDWARE;
    if (setsockopt(net.fd, SOL_PACKET, PACKET_VERSION, &v, sizeof v)) return fail("TPACKET_V2");
    setsockopt(net.fd, SOL_PACKET, PACKET_IGNORE_OUTGOING, &one, sizeof one);   /* best effort; also filtered below */
    setsockopt(net.fd, SOL_PACKET, PACKET_TIMESTAMP, &ts, sizeof ts);           /* falls back to software stamps */
    struct tpacket_req req = { .tp_block_size = BLOCK_SIZE, .tp_block_nr = BLOCK_NR, .tp_frame_size = FRAME_SIZE, .tp_frame_nr = FRAME_NR };
    if (setsockopt(net.fd, SOL_PACKET, PACKET_RX_RING, &req, sizeof req)) return fail("packet ring");
    net.map = mmap(NULL, (size_t)BLOCK_SIZE * BLOCK_NR, PROT_READ | PROT_WRITE, MAP_SHARED, net.fd, 0);
    if (net.map == MAP_FAILED) return fail("mmap packet ring");
    struct sockaddr_ll sll = { .sll_family = AF_PACKET, .sll_protocol = htons(ETHERTYPE), .sll_ifindex = net.ifindex };
    if (bind(net.fd, (struct sockaddr *)&sll, sizeof sll)) return fail("bind");
    net.udp = udp_open(ifname);
    return 0;
}

uint32_t etarx_net_mtu(void) { return net.mtu; }
uint32_t etarx_net_index(void) { return (uint32_t)net.ifindex; }
int etarx_net_udp(void) { return net.udp >= 0; }

static uint64_t ns(int64_t sec, int64_t nsec) { return (uint64_t)sec * 1000000000ull + (uint64_t)nsec; }
static uint64_t mono(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return ns(t.tv_sec, t.tv_nsec);
}

/* One UDP datagram, if one waits. */
static int udp_next(uint8_t *b, size_t cap, struct etarx_arrived *p)
{
    while (net.udp >= 0) {
        struct sockaddr_in6 from;
        char ctl[64];
        struct iovec iov = { b, cap };
        struct msghdr m = { .msg_name = &from, .msg_namelen = sizeof from, .msg_iov = &iov, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl };
        ssize_t r = recvmsg(net.udp, &m, MSG_DONTWAIT);
        if (r < 0) return 0;   /* EAGAIN, or nothing usable */
        const uint8_t *a = from.sin6_addr.s6_addr;
        if (from.sin6_family != AF_INET6 || a[0] != 0xfe || (a[1] & 0xc0) != 0x80) continue;   /* link-local only */
        *p = (struct etarx_arrived){ .at = mono(), .len = (uint32_t)r, .scope = from.sin6_scope_id ? from.sin6_scope_id : (uint32_t)net.ifindex,
                                     .port = ntohs(from.sin6_port), .udp = 1 };
        memcpy(p->addr, a, 16);
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_TIMESTAMPNS) {
                struct timespec t;
                memcpy(&t, CMSG_DATA(c), sizeof t);
                p->at = ns(t.tv_sec, t.tv_nsec);
            }
        return 1;
    }
    return 0;
}

static struct tpacket2_hdr *slot(void) { return (struct tpacket2_hdr *)(net.map + (size_t)net.next * FRAME_SIZE); }
static bool waits(void) { return __atomic_load_n(&slot()->tp_status, __ATOMIC_ACQUIRE) & TP_STATUS_USER; }

/* The next packet into b: 1, or 0 for none. Raw Ethernet first: no system call. */
int etarx_net_next(uint8_t *b, size_t cap, struct etarx_arrived *p)
{
    while (waits()) {
        struct tpacket2_hdr *h = slot();
        const struct sockaddr_ll *sll = (const void *)((uint8_t *)h + TPACKET_ALIGN(sizeof *h));
        bool ours = sll->sll_pkttype != PACKET_OUTGOING;
        if (ours) {
            *p = (struct etarx_arrived){ .at = ns(h->tp_sec, h->tp_nsec), .len = h->tp_snaplen < cap ? h->tp_snaplen : (uint32_t)cap,
                                         .hardware = (h->tp_status & TP_STATUS_TS_RAW_HARDWARE) != 0 };
            memcpy(p->addr, sll->sll_addr, 6);
            memcpy(b, (uint8_t *)h + h->tp_net, p->len);
        }
        __atomic_store_n(&h->tp_status, TP_STATUS_KERNEL, __ATOMIC_RELEASE);
        net.next = (net.next + 1) % FRAME_NR;
        if (ours) return 1;
    }
    return udp_next(b, cap, p);
}

/* Sleep mode: until a packet or until then, CLOCK_MONOTONIC. */
void etarx_net_wait(uint64_t until)
{
    uint64_t now = mono();
    if (now >= until || waits()) return;
    struct timespec t = { (time_t)((until - now) / 1000000000ull), (long)((until - now) % 1000000000ull) };
    struct pollfd pfd[2] = { { .fd = net.fd, .events = POLLIN }, { .fd = net.udp, .events = POLLIN } };
    if (ppoll(pfd, net.udp >= 0 ? 2 : 1, &t, NULL) <= 0) return;
    for (int i = 0, e; i < 2; i++)   /* the port went down: until that is read, every wait ends at once and this thread takes a whole core */
        if (pfd[i].revents & POLLERR) getsockopt(pfd[i].fd, SOL_SOCKET, SO_ERROR, &e, &(socklen_t){ sizeof e });
}

/* 0 or an errno. */
int etarx_net_send(const struct etarx_to *to, const uint8_t *b, size_t n)
{
    struct sockaddr_ll sll = { .sll_family = AF_PACKET, .sll_protocol = htons(ETHERTYPE), .sll_ifindex = net.ifindex, .sll_halen = 6 };
    struct sockaddr_in6 in6 = { .sin6_family = AF_INET6, .sin6_port = htons(to->port), .sin6_scope_id = to->scope };
    if (to->udp && (net.udp < 0 || !to->port)) return 0;   /* port not learned yet (after a restart): wait for its next packet */
    memcpy(sll.sll_addr, to->addr, 6);
    memcpy(in6.sin6_addr.s6_addr, to->addr, 16);
    for (;;) {
        ssize_t r = to->udp ? sendto(net.udp, b, n, 0, (struct sockaddr *)&in6, sizeof in6) : sendto(net.fd, b, n, 0, (struct sockaddr *)&sll, sizeof sll);
        if (r == (ssize_t)n) return 0;
        if (errno != EINTR) return errno;
    }
}

/* ---- net_collect: the polling thread empties the network adapter itself, so its interrupts can stay off ---- */

/* After each read the adapter's interrupts wait this long for the next one: far more than the polling thread takes, and the most that other
 * traffic is delayed if it stops. eta-tune gives user eta these two files. */
static bool irqs_wait(const char *ifname, bool on)
{
    static const char *const f[2][2] = { { "gro_flush_timeout", "2000000" }, { "napi_defer_hard_irqs", "1" } };   /* ns; times */
    for (int i = 0; i < 2; i++) {
        char path[128];
        snprintf(path, sizeof path, "/sys/class/net/%s/%s", ifname, f[i][0]);
        int fd = open(path, O_WRONLY | O_CLOEXEC);
        const char *v = on ? f[i][1] : "0";
        bool ok = fd >= 0 && write(fd, v, strlen(v)) == (ssize_t)strlen(v);
        int e = errno;
        if (fd >= 0) close(fd);
        errno = e;
        if (!ok) return false;
    }
    return true;
}

static struct { pthread_t t; bool on, later; char ifname[IFNAMSIZ]; atomic_bool quit, works; } co;

/* Every read of the UDP socket empties the adapter, for the raw ring's packets too: one adapter queue feeds both. Linux tells the socket
 * which queue with the first UDP packet it gets; a sender on raw Ethernet never sends one, so this asks for one: a DNS-SD question that Macs,
 * printers and routers answer to the asking port. Only then do the interrupts wait: with a thread that doesn't collect, waiting makes the
 * sound break up. Linux's Documentation/networking/napi.rst. A thread of its own: it alone keeps CAP_NET_ADMIN, until it is done.
 * ponytail: an adapter taken down and up again while this runs may get a new queue number: restart eta-rx then. */
static void *collect_main(void *unused)
{
    (void)unused;
#ifndef SO_PREFER_BUSY_POLL
#define SO_PREFER_BUSY_POLL 69
#define SO_BUSY_POLL_BUDGET 70
#endif
    static const char q[] = "\0\0\0\0\0\1\0\0\0\0\0\0\x09_services\x07_dns-sd\x04_udp\x05local\0\0\x0c\0\1";   /* type PTR, class IN */
    struct sockaddr_in6 all = { .sin6_family = AF_INET6, .sin6_port = htons(5353), .sin6_scope_id = (uint32_t)net.ifindex };
    all.sin6_addr.s6_addr[0] = 0xff; all.sin6_addr.s6_addr[1] = 0x02; all.sin6_addr.s6_addr[15] = 0xfb;
    int on = 1, off = 0, us = 50, budget = 64;
    unsigned id = 0;
    socklen_t l = sizeof id;
    char path[128];
    snprintf(path, sizeof path, "/sys/class/net/%s/gro_flush_timeout", co.ifname);   /* the second of the two to be given */
    irqs_wait(co.ifname, false);   /* restarted after a crash, without eta-tune: they may still wait. Not ours yet: nothing to undo */
    if (co.later) fprintf(stderr, "eta-rx: net_collect: later, once %s is user eta's\n", path);
    while (co.later && access(path, W_OK)) {
        if (atomic_load(&co.quit)) return NULL;
        nanosleep(&(struct timespec){ .tv_nsec = 100000000 }, NULL);
    }
    if (setsockopt(net.udp, SOL_SOCKET, SO_PREFER_BUSY_POLL, &on, sizeof on) || setsockopt(net.udp, SOL_SOCKET, SO_BUSY_POLL, &us, sizeof us) ||
        setsockopt(net.udp, SOL_SOCKET, SO_BUSY_POLL_BUDGET, &budget, sizeof budget)) goto fail;
    for (unsigned i = 0, next = 0, gap = 10; !atomic_load(&co.quit); i++) {   /* every 0.1 s; asks after 0, 1, 3, 7... s, then each minute */
        if (getsockopt(net.udp, SOL_SOCKET, SO_INCOMING_NAPI_ID, &id, &l)) goto fail;
        if (id) {
            if (!irqs_wait(co.ifname, true)) goto fail;
            atomic_store(&co.works, true);
            fprintf(stderr, "eta-rx: net_collect: the polling thread collects the packets; %s's interrupts wait\n", co.ifname);
            return NULL;
        }
        if (i == next) {
            if (sendto(net.udp, q, sizeof q - 1, MSG_DONTWAIT, (struct sockaddr *)&all, sizeof all) < 0) {}   /* asked again later */
            next += gap;
            gap = gap < 300 ? gap * 2 : 600;
        }
        nanosleep(&(struct timespec){ .tv_nsec = 100000000 }, NULL);
    }
    return NULL;
fail:
    fprintf(stderr, "eta-rx: net_collect: %s%s; the network keeps its interrupts\n", strerror(errno),
            errno == EPERM || errno == EACCES ? " (needs CAP_NET_ADMIN, and eta-tune run first)" : errno == ENOPROTOOPT ? " (this kernel has no busy polling)" : "");
    irqs_wait(co.ifname, false);
    setsockopt(net.udp, SOL_SOCKET, SO_PREFER_BUSY_POLL, &off, sizeof off);
    setsockopt(net.udp, SOL_SOCKET, SO_BUSY_POLL, &off, sizeof off);
    return NULL;
}

/* True: it tries. */
int etarx_collect(const char *ifname, int later)
{
    snprintf(co.ifname, sizeof co.ifname, "%s", ifname);
    co.later = later;
    return co.on = net.udp >= 0 && !pthread_create(&co.t, NULL, collect_main, NULL);
}
int etarx_collects(void) { return atomic_load(&co.works); }
void etarx_collect_end(void)
{
    atomic_store(&co.quit, true);
    if (co.on) pthread_join(co.t, NULL);
    co.on = false;
}

/* Only net_collect needs CAP_NET_ADMIN: a thread drops its own, and the threads it starts from then on have none. */
void etarx_drop_admin(void)
{
    struct __user_cap_header_struct h = { .version = _LINUX_CAPABILITY_VERSION_3 };
    struct __user_cap_data_struct d[2];
    if (syscall(SYS_capget, &h, d)) return;
    d[0].effective &= ~(1u << CAP_NET_ADMIN);
    d[0].permitted &= ~(1u << CAP_NET_ADMIN);
    d[0].inheritable &= ~(1u << CAP_NET_ADMIN);
    if (syscall(SYS_capset, &h, d)) fprintf(stderr, "eta-rx: warning: CAP_NET_ADMIN kept: %s\n", strerror(errno));
}

/* ---- the calling thread's place ---- */

/* SCHED_FIFO 80 on that core alone. 0 or an errno. */
int etarx_realtime(int cpu)
{
    cpu_set_t set;
    CPU_ZERO(&set);
    if (cpu < 0 || cpu >= CPU_SETSIZE) return EINVAL;
    CPU_SET(cpu, &set);
    struct sched_param sp = { .sched_priority = 80 };
    if (sched_setaffinity(0, sizeof set, &set)) return errno;
    return sched_setscheduler(0, SCHED_FIFO, &sp) ? errno : 0;
}

/* Could a thread be that? Then this one, and those it starts, stay off the core. */
int etarx_beside(int cpu)
{
    cpu_set_t all, rest;
    sched_getaffinity(0, sizeof all, &all);
    int e = etarx_realtime(cpu);
    sched_setscheduler(0, SCHED_OTHER, &(struct sched_param){ 0 });
    rest = all;
    if (!e) CPU_CLR(cpu, &rest);
    sched_setaffinity(0, sizeof rest, &rest);
    return e;
}

/* ---- the status socket ---- */

/* Readable by group eta. */
void etarx_give_to_group(const char *path)
{
    struct group *g = getgrnam("eta");
    if (g && chown(path, (uid_t)-1, g->gr_gid) && errno != EINVAL) perror("chown status socket");   /* EINVAL: group not mapped in a test namespace */
}

/* A slow client can't stall the helper for long. */
void etarx_client_timeout(int fd, uint64_t us)
{
    struct timeval tv = { (time_t)(us / 1000000), (suseconds_t)(us % 1000000) };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
}

/* All memory, now and later: the polling thread never faults. 0 or an errno. */
int etarx_lock_memory(void) { return mlockall(MCL_CURRENT | MCL_FUTURE) ? errno : 0; }

/* ---- updates ---- */

/* A new file for us alone, never one that is there or that a link names: its descriptor, or -errno. */
int etarx_create(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    return fd < 0 ? -errno : fd;
}

/* sh -c `command`, in a process group of its own so that all of it can be ended, and with no signal blocked: we block SIGTERM for the
 * signalfd, and the command would inherit that. 0 or an errno. */
int etarx_start(const char *command, int *pid)
{
    char *argv[] = { "sh", "-c", (char *)(uintptr_t)command, NULL };
    posix_spawnattr_t own;
    sigset_t none;
    int e = posix_spawnattr_init(&own);
    if (e) return e;
    sigemptyset(&none);
    posix_spawnattr_setsigmask(&own, &none);
    posix_spawnattr_setflags(&own, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGMASK);
    e = posix_spawn(pid, "/bin/sh", NULL, &own, argv, environ);
    posix_spawnattr_destroy(&own);
    return e;
}

/* Has it ended? Then its exit status, or -2 if it was killed; else -1. */
int etarx_ended(int pid)
{
    int st;
    if (waitpid(pid, &st, WNOHANG) != pid) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -2;
}

/* 0: every process of the group is gone. EPERM: one is left that has other rights (sudo). */
int etarx_group_left(int group) { return !(kill(-group, 0) && errno == ESRCH); }
