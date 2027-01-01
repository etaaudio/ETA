/* TLS 1.2 listener with the remote's pre-shared key, for a Linux or Pi session owner.
 * OpenSSL is the audited stack. Blood has no TLS 1.2 PSK of its own. SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <dns_sd.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define MOST 8
#define ETA_LINE_MAX 4096
#define READY_SEC 10

struct Line {
    uint32_t who;
    uint32_t n;
    char *s;
    struct Line *next;
};

struct Phone {
    int used;
    int ready;
    int fd;
    SSL *ssl;
    uint32_t id;
    time_t began;
    char rest[ETA_LINE_MAX + 2];
    size_t rest_n;
};

static pthread_mutex_t lock;
static pthread_once_t lock_once = PTHREAD_ONCE_INIT;
static void make_lock(void)
{
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&lock, &a);
    pthread_mutexattr_destroy(&a);
}
static pthread_t thread;
static int running;
static int listen_fd = -1;
static int bound_port;
static SSL_CTX *ctx;
static uint8_t key_bytes[32];
static uint8_t probe_key[32];
static struct Phone phones[MOST];
static uint32_t next_id = 1;
static struct Line *head, *tail;
static uint32_t fresh[MOST];
static int fresh_n;
static DNSServiceRef dns;
static pthread_t dns_thread;
static int dns_running;

static unsigned psk_server(SSL *ssl, const char *identity, unsigned char *psk, unsigned max_psk_len)
{
    (void)ssl;
    if (!identity || strcmp(identity, "eta-remote") != 0 || max_psk_len < 32) return 0;
    memcpy(psk, key_bytes, 32);
    return 32;
}

static unsigned psk_probe(SSL *ssl, const char *hint, char *id, unsigned max_id, unsigned char *psk, unsigned max)
{
    (void)ssl;
    (void)hint;
    if (max_id < 11 || max < 32) return 0;
    strcpy(id, "eta-remote");
    memcpy(psk, probe_key, 32);
    return 32;
}

static void push_line(uint32_t who, const char *s, uint32_t n)
{
    struct Line *l = calloc(1, sizeof *l);
    if (!l) return;
    l->who = who;
    l->n = n;
    if (n) {
        l->s = malloc(n);
        if (!l->s) {
            free(l);
            return;
        }
        memcpy(l->s, s, n);
    }
    pthread_mutex_lock(&lock);
    if (tail) tail->next = l;
    else head = l;
    tail = l;
    pthread_mutex_unlock(&lock);
}

static void drop_phone(int i)
{
    if (!phones[i].used) return;
    uint32_t id = phones[i].id;
    int was = phones[i].ready;
    if (phones[i].ssl) {
        SSL_shutdown(phones[i].ssl);
        SSL_free(phones[i].ssl);
    }
    if (phones[i].fd >= 0) close(phones[i].fd);
    memset(&phones[i], 0, sizeof phones[i]);
    phones[i].fd = -1;
    if (was) push_line(id, NULL, 0);
}

static int count_used(void)
{
    int n = 0;
    for (int i = 0; i < MOST; i++) if (phones[i].used) n++;
    return n;
}

static void take_bytes(int i, const char *p, size_t size)
{
    size_t at = 0;
    while (at < size) {
        if (phones[i].rest_n >= ETA_LINE_MAX && p[at] != '\n') {
            drop_phone(i);
            return;
        }
        size_t room = ETA_LINE_MAX - phones[i].rest_n;
        size_t n = size - at;
        if (n > room + 1) n = room + 1;
        memcpy(phones[i].rest + phones[i].rest_n, p + at, n);
        phones[i].rest_n += n;
        at += n;
        size_t from = 0;
        for (size_t j = 0; j < phones[i].rest_n; j++) {
            if (phones[i].rest[j] != '\n') continue;
            size_t len = j - from;
            if (len > ETA_LINE_MAX) {
                drop_phone(i);
                return;
            }
            push_line(phones[i].id, phones[i].rest + from, (uint32_t)len);
            from = j + 1;
        }
        if (from) {
            memmove(phones[i].rest, phones[i].rest + from, phones[i].rest_n - from);
            phones[i].rest_n -= from;
        }
        if (phones[i].rest_n > ETA_LINE_MAX) {
            drop_phone(i);
            return;
        }
    }
}

static void *dns_loop(void *arg)
{
    (void)arg;
    int fd = DNSServiceRefSockFD(dns);
    while (dns_running && fd >= 0) {
        fd_set r;
        FD_ZERO(&r);
        FD_SET(fd, &r);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
        if (select(fd + 1, &r, NULL, NULL, &tv) > 0) DNSServiceProcessResult(dns);
    }
    return NULL;
}

static void nonblock(int fd)
{
    int f = fcntl(fd, F_GETFL, 0);
    if (f >= 0) fcntl(fd, F_SETFL, f | O_NONBLOCK);
}

static void advertise(const char *name, int port)
{
    if (!name || !name[0] || port <= 0) return;
    if (DNSServiceRegister(&dns, 0, 0, name, "_eta-remote._tcp", NULL, NULL, htons((uint16_t)port), 0, NULL, NULL, NULL) == kDNSServiceErr_NoError) {
        dns_running = 1;
        pthread_create(&dns_thread, NULL, dns_loop, NULL);
    }
}

static void *loop(void *arg)
{
    (void)arg;
    while (running) {
        fd_set r;
        FD_ZERO(&r);
        int max = listen_fd;
        FD_SET(listen_fd, &r);
        time_t now = time(NULL);
        pthread_mutex_lock(&lock);
        for (int i = 0; i < MOST; i++) {
            if (!phones[i].used) continue;
            if (!phones[i].ready && now - phones[i].began >= READY_SEC) {
                drop_phone(i);
                continue;
            }
            FD_SET(phones[i].fd, &r);
            if (phones[i].fd > max) max = phones[i].fd;
        }
        pthread_mutex_unlock(&lock);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
        int got = select(max + 1, &r, NULL, NULL, &tv);
        if (got < 0) continue;
        if (FD_ISSET(listen_fd, &r)) {
            int c = accept(listen_fd, NULL, NULL);
            if (c >= 0) {
                nonblock(c);
                pthread_mutex_lock(&lock);
                int slot = -1;
                if (count_used() < MOST) {
                    for (int i = 0; i < MOST; i++) if (!phones[i].used) { slot = i; break; }
                }
                pthread_mutex_unlock(&lock);
                if (slot < 0) {
                    close(c);
                } else {
                    int on = 1;
                    setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
                    setsockopt(c, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);
                    int idle = 5, interval = 2, tries = 3;
                    setsockopt(c, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
                    setsockopt(c, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof interval);
                    setsockopt(c, IPPROTO_TCP, TCP_KEEPCNT, &tries, sizeof tries);
                    SSL *ssl = SSL_new(ctx);
                    SSL_set_fd(ssl, c);
                    pthread_mutex_lock(&lock);
                    phones[slot].used = 1;
                    phones[slot].ready = 0;
                    phones[slot].fd = c;
                    phones[slot].ssl = ssl;
                    phones[slot].id = next_id++;
                    phones[slot].began = time(NULL);
                    phones[slot].rest_n = 0;
                    pthread_mutex_unlock(&lock);
                }
            }
        }
        pthread_mutex_lock(&lock);
        for (int i = 0; i < MOST; i++) {
            if (!phones[i].used) continue;
            if (!phones[i].ready) {
                int a = SSL_accept(phones[i].ssl);
                if (a == 1) {
                    phones[i].ready = 1;
                    if (fresh_n < MOST) fresh[fresh_n++] = phones[i].id;
                }
                else {
                    int e = SSL_get_error(phones[i].ssl, a);
                    if (e != SSL_ERROR_WANT_READ && e != SSL_ERROR_WANT_WRITE) drop_phone(i);
                }
                continue;
            }
            if (!FD_ISSET(phones[i].fd, &r) && SSL_pending(phones[i].ssl) <= 0) continue;
            char buf[2048];
            int n = SSL_read(phones[i].ssl, buf, sizeof buf);
            if (n > 0) take_bytes(i, buf, (size_t)n);
            else {
                int e = SSL_get_error(phones[i].ssl, n);
                if (e != SSL_ERROR_WANT_READ && e != SSL_ERROR_WANT_WRITE) drop_phone(i);
            }
        }
        pthread_mutex_unlock(&lock);
    }
    return NULL;
}

int eta_remote_listen(const uint8_t *key, const char *name)
{
    pthread_once(&lock_once, make_lock);
    if (running) return 0;
    memcpy(key_bytes, key, 32);
    SSL_library_init();
    ctx = SSL_CTX_new(TLS_server_method());
    if (!ctx) return -1;
    SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);
    SSL_CTX_set_max_proto_version(ctx, TLS1_2_VERSION);
    SSL_CTX_set_options(ctx, SSL_OP_NO_TICKET | SSL_OP_NO_COMPRESSION);
    SSL_CTX_set_session_cache_mode(ctx, SSL_SESS_CACHE_OFF);
    SSL_CTX_set_psk_server_callback(ctx, psk_server);
    if (SSL_CTX_set_cipher_list(ctx, "PSK-AES128-GCM-SHA256") != 1) return -1;
    listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) return -1;
    int on = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = 0;
    nonblock(listen_fd);
    if (bind(listen_fd, (struct sockaddr *)&a, sizeof a) || listen(listen_fd, 8)) {
        close(listen_fd);
        listen_fd = -1;
        return -1;
    }
    socklen_t alen = sizeof a;
    getsockname(listen_fd, (struct sockaddr *)&a, &alen);
    bound_port = ntohs(a.sin_port);
    int flags_ok = 1;
    (void)flags_ok;
    running = 1;
    pthread_create(&thread, NULL, loop, NULL);
    advertise(name, bound_port);
    return 0;
}

int eta_remote_port(void) { return bound_port; }

void eta_remote_stop(void)
{
    pthread_once(&lock_once, make_lock);
    if (!running) return;
    fresh_n = 0;
    running = 0;
    pthread_join(thread, NULL);
    if (dns_running) {
        dns_running = 0;
        pthread_join(dns_thread, NULL);
        DNSServiceRefDeallocate(dns);
        dns = NULL;
    }
    pthread_mutex_lock(&lock);
    for (int i = 0; i < MOST; i++) drop_phone(i);
    while (head) {
        struct Line *n = head->next;
        free(head->s);
        free(head);
        head = n;
    }
    tail = NULL;
    pthread_mutex_unlock(&lock);
    if (listen_fd >= 0) close(listen_fd);
    listen_fd = -1;
    bound_port = 0;
    if (ctx) SSL_CTX_free(ctx);
    ctx = NULL;
}

int eta_remote_take(uint32_t *who, uint8_t *buf, uint32_t cap)
{
    pthread_once(&lock_once, make_lock);
    pthread_mutex_lock(&lock);
    struct Line *l = head;
    if (!l) {
        pthread_mutex_unlock(&lock);
        return 0;
    }
    head = l->next;
    if (!head) tail = NULL;
    pthread_mutex_unlock(&lock);
    if (who) *who = l->who;
    if (l->n == 0) {
        free(l);
        return -1;
    }
    uint32_t n = l->n;
    if (n > cap) n = cap;
    if (buf && n) memcpy(buf, l->s, n);
    free(l->s);
    free(l);
    return (int)n;
}

int eta_remote_fresh(void)
{
    pthread_once(&lock_once, make_lock);
    pthread_mutex_lock(&lock);
    int id = 0;
    if (fresh_n > 0) {
        id = (int)fresh[0];
        for (int i = 1; i < fresh_n; i++) fresh[i - 1] = fresh[i];
        fresh_n--;
    }
    pthread_mutex_unlock(&lock);
    return id;
}

int eta_remote_send(uint32_t who, const uint8_t *bytes, uint32_t n)
{
    pthread_once(&lock_once, make_lock);
    pthread_mutex_lock(&lock);
    int wrote = -1;
    for (int i = 0; i < MOST; i++) {
        if (phones[i].used && phones[i].ready && phones[i].id == who) {
            wrote = SSL_write(phones[i].ssl, bytes, (int)n);
            break;
        }
    }
    pthread_mutex_unlock(&lock);
    return wrote;
}

int eta_remote_count(void)
{
    pthread_once(&lock_once, make_lock);
    int n = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < MOST; i++) if (phones[i].used && phones[i].ready) n++;
    pthread_mutex_unlock(&lock);
    return n;
}

void eta_remote_ring(void) {}
void eta_remote_bell(int on, const char *name) { (void)on; (void)name; }
int eta_remote_to_eta(void) { return -1; }

int eta_remote_lzfse(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t cap)
{
    /* Stored blocks: a phone unpacks them, and a test needs no encoder. */
    uint32_t need = 12;
    uint32_t left = n;
    while (left) {
        uint32_t chunk = left > (1u << 30) ? (1u << 30) : left;
        need += 8 + chunk;
        left -= chunk;
    }
    if (!out || cap < need) return (int)need;
    uint32_t at = 0, from = 0;
    while (from < n) {
        uint32_t chunk = n - from > (1u << 30) ? (1u << 30) : n - from;
        memcpy(out + at, "bvx-", 4);
        at += 4;
        out[at++] = (uint8_t)chunk;
        out[at++] = (uint8_t)(chunk >> 8);
        out[at++] = (uint8_t)(chunk >> 16);
        out[at++] = (uint8_t)(chunk >> 24);
        memcpy(out + at, in + from, chunk);
        at += chunk;
        from += chunk;
    }
    memcpy(out + at, "bvx$$", 5);
    at += 5;
    return (int)at;
}

int eta_remote_unlzfse(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t cap)
{
    uint32_t at = 0, wrote = 0;
    while (at + 4 <= n) {
        if (at + 5 <= n && memcmp(in + at, "bvx$$", 5) == 0) return (int)wrote;
        if (memcmp(in + at, "bvx$", 4) == 0) return (int)wrote;
        if (memcmp(in + at, "bvx-", 4) != 0) return -1;
        at += 4;
        if (at + 4 > n) return -1;
        uint32_t chunk = (uint32_t)in[at] | (uint32_t)in[at + 1] << 8 | (uint32_t)in[at + 2] << 16 | (uint32_t)in[at + 3] << 24;
        at += 4;
        if (at + chunk > n || wrote + chunk > cap) return -1;
        memcpy(out + wrote, in + at, chunk);
        wrote += chunk;
        at += chunk;
    }
    return -1;
}

/* A phone for the tests: TLS 1.2 with this key, then one line. */
int eta_remote_probe(int port, const uint8_t *key, const char *line, char *out, int cap)
{
    SSL_CTX *cctx = SSL_CTX_new(TLS_client_method());
    if (!cctx) return -1;
    SSL_CTX_set_min_proto_version(cctx, TLS1_2_VERSION);
    SSL_CTX_set_max_proto_version(cctx, TLS1_2_VERSION);
    SSL_CTX_set_cipher_list(cctx, "PSK-AES128-GCM-SHA256");
    memcpy(probe_key, key, 32);
    SSL_CTX_set_psk_client_callback(cctx, psk_probe);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((uint16_t)port);
    struct timeval tv0 = { .tv_sec = 2, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv0, sizeof tv0);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv0, sizeof tv0);
    if (connect(fd, (struct sockaddr *)&a, sizeof a)) {
        close(fd);
        SSL_CTX_free(cctx);
        return -1;
    }
    SSL *ssl = SSL_new(cctx);
    SSL_set_fd(ssl, fd);
    if (SSL_connect(ssl) != 1) {
        SSL_free(ssl);
        close(fd);
        SSL_CTX_free(cctx);
        return -1;
    }
    if (line) SSL_write(ssl, line, (int)strlen(line));
    int n = 0;
    if (out && cap > 0) {
        struct timeval tv = { .tv_sec = 2, .tv_usec = 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        n = SSL_read(ssl, out, cap - 1);
        if (n > 0) out[n] = 0;
        else n = 0;
    }
    SSL_shutdown(ssl);
    SSL_free(ssl);
    close(fd);
    SSL_CTX_free(cctx);
    return n;
}

int eta_remote_plain(int port, const char *line)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((uint16_t)port);
    if (connect(fd, (struct sockaddr *)&a, sizeof a)) {
        close(fd);
        return -1;
    }
    if (line) send(fd, line, strlen(line), 0);
    char buf[64];
    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    int n = (int)recv(fd, buf, sizeof buf, 0);
    close(fd);
    return n;
}
