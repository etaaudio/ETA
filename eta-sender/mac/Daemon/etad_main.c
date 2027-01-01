/* etad: the ETA sender daemon (design item 38). SPDX-License-Identifier: MIT
 *
 * As root: open BPF, load state, create the shared memory. Then drop to _eta,
 * start the XPC listeners, the control queue and the sender thread. */
#include "etad.h"
#include "eta_conf.h"
#include "eta_xpc.h"
#include "etad_log.h"
#include <dispatch/dispatch.h>
#include <errno.h>
#include <getopt.h>
#include <grp.h>
#include <mach/mach_time.h>
#include <membership.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <unistd.h>
#include <xpc/xpc.h>

static bpf_if ifs[ETAD_MAX_IF];
static int nifs;

/* pair_reset / play_*: root or a member of admin (gid 80). */
static bool is_admin(xpc_connection_t p)
{
    uid_t u = xpc_connection_get_euid(p);
    if (u == 0) return true;
    uuid_t uu, gu;
    int member = 0;
    if (mbr_uid_to_uuid(u, uu) || mbr_gid_to_uuid(80, gu)) return false;
    return mbr_check_membership(uu, gu, &member) == 0 && member;
}

static void reply_error(xpc_connection_t p, xpc_object_t msg, const char *e)
{
    xpc_object_t r = xpc_dictionary_create_reply(msg);
    if (!r) return;
    xpc_dictionary_set_string(r, ETA_XPC_ERROR, e);
    xpc_connection_send_message(p, r);
    xpc_release(r);
}

/* The shared memory is the audio itself: only the HAL plug-in may have it. It runs as
 * _coreaudiod (in coreaudiod or Apple's driver-service helper); root may anyway. */
static uid_t coreaudiod_uid = (uid_t)-1;

static void on_plugin(xpc_connection_t p, xpc_object_t msg)
{
    uid_t euid = xpc_connection_get_euid(p);
    if (euid != 0 && euid != coreaudiod_uid) {
        fprintf(stderr, "etad: refused plug-in attach from pid %d (uid %u)\n", xpc_connection_get_pid(p), euid);
        xpc_connection_cancel(p);
        return;
    }
    const char *type = xpc_dictionary_get_string(msg, ETA_XPC_TYPE);
    if (!type || strcmp(type, ETA_XPC_ATTACH)) { reply_error(p, msg, "unknown request"); return; }
    xpc_object_t r = xpc_dictionary_create_reply(msg);
    if (!r) return;
    xpc_object_t sh = xpc_shmem_create(W.shm, W.shm_size);
    xpc_dictionary_set_value(r, ETA_XPC_SHMEM, sh);
    xpc_dictionary_set_uint64(r, ETA_XPC_LAYOUT, ETA_SHM_LAYOUT_VERSION);
    xpc_connection_send_message(p, r);
    xpc_release(sh);
    xpc_release(r);
    fprintf(stderr, "etad: plug-in attached (pid %d)\n", xpc_connection_get_pid(p));
}

static void on_cli(xpc_connection_t p, xpc_object_t msg)
{
    const char *type = xpc_dictionary_get_string(msg, ETA_XPC_TYPE);
    if (!type) { reply_error(p, msg, "no type"); return; }
    xpc_object_t r = xpc_dictionary_create_reply(msg);
    if (!r) return;
    if (!strcmp(type, ETA_XPC_STATUS)) {
        char *j = control_status_json();
        xpc_dictionary_set_string(r, "json", j ? j : "{}");
        free(j);
    } else if (!strcmp(type, ETA_XPC_HISTO_DUMP)) {
        char *csv = control_histo_csv();
        xpc_dictionary_set_string(r, "csv", csv ? csv : "");
        free(csv);
    } else if (!is_admin(p)) {
        xpc_dictionary_set_string(r, ETA_XPC_ERROR, "needs an administrator (try sudo)");
    } else if (control_updating()) {
        xpc_dictionary_set_string(r, ETA_XPC_ERROR, "the receiver is being updated: wait until that is done");
    } else if (!strcmp(type, ETA_XPC_UPDATE)) {   /* the file is read whole here: the caller may close or move it then */
        const char *err = "The file can't be read.";
        int fd = xpc_dictionary_dup_fd(msg, ETA_XPC_P_FD);
        off_t len = fd < 0 ? 0 : lseek(fd, 0, SEEK_END);
        size_t size;
        uint8_t *file = NULL;
        if (len > 256 << 20) err = "This isn't an update file.";
        else file = ram_load(fd, &size, NULL);
        if (fd >= 0) close(fd);
        eta_update what;
        bool ask = xpc_dictionary_get_bool(msg, ETA_XPC_P_ASK);
        if (file && !control_update(file, size, ask ? &what : NULL, &err)) err = NULL;
        if (!err && ask) xpc_dictionary_set_string(r, ETA_XPC_VERSION, what.version);
        if (err) xpc_dictionary_set_string(r, ETA_XPC_ERROR, err);
    } else if (!strcmp(type, ETA_XPC_SWITCH)) {
        const char *system = xpc_dictionary_get_string(msg, ETA_XPC_P_SYSTEM), *err;
        if (control_switch(system ? system : "", &err)) xpc_dictionary_set_string(r, ETA_XPC_ERROR, err);
    } else if (!strcmp(type, ETA_XPC_PAIR_RESET)) {
        if (control_pair_reset()) xpc_dictionary_set_string(r, ETA_XPC_ERROR, "could not remove the pairing file");
    } else if (!strcmp(type, ETA_XPC_PLAY_STOP)) {
        play_stop();
    } else if (!strcmp(type, ETA_XPC_PLAY_START)) {
        static play_req q;   /* 26 KB: not on the stack; this queue is serial */
        memset(&q, 0, sizeof q);
        const char *src = xpc_dictionary_get_string(msg, ETA_XPC_P_SOURCE), *err = NULL;
        q.seconds = xpc_dictionary_get_double(msg, ETA_XPC_P_SECONDS);
        xpc_object_t files = xpc_dictionary_get_value(msg, ETA_XPC_P_FILES);
        if (src && !strcmp(src, "file")) {
            q.file = true;
            if (files && xpc_get_type(files) == XPC_TYPE_ARRAY) {   /* the queue */
                size_t n = xpc_array_get_count(files);
                for (size_t i = 0; i < n && q.n < PLAY_MAX_TRACKS; i++) {
                    xpc_object_t f = xpc_array_get_value(files, i);
                    if (xpc_get_type(f) != XPC_TYPE_DICTIONARY) continue;
                    int fd = xpc_dictionary_dup_fd(f, ETA_XPC_P_FD);   /* -1: it keeps its place, or `start` would mean another song */
                    const char *name = xpc_dictionary_get_string(f, ETA_XPC_P_NAME);
                    q.fd[q.n] = fd;
                    snprintf(q.name[q.n], sizeof q.name[0], "%s", name ? name : "file");
                    q.n++;
                }
            } else {   /* one file (older eta) */
                const char *name = xpc_dictionary_get_string(msg, ETA_XPC_P_NAME);
                q.fd[0] = xpc_dictionary_dup_fd(msg, ETA_XPC_P_FD);
                snprintf(q.name[0], sizeof q.name[0], "%s", name ? name : "file");
                q.n = q.fd[0] >= 0;
            }
            q.start = (int)xpc_dictionary_get_uint64(msg, ETA_XPC_P_START);
            if (!q.n) err = "no file descriptor";
        } else {
            const char *f = xpc_dictionary_get_string(msg, ETA_XPC_P_FORMAT);
            q.seed = xpc_dictionary_get_uint64(msg, ETA_XPC_P_SEED);
            q.rate = (uint32_t)xpc_dictionary_get_uint64(msg, ETA_XPC_P_RATE);
            q.phys = !f ? 99 : !strcmp(f, "S16") ? ETA_SHM_PHYS_S16 : !strcmp(f, "S24") ? ETA_SHM_PHYS_S24_3
                   : !strcmp(f, "S32") ? ETA_SHM_PHYS_S32 : 99;
        }
        if (!err) play_start(&q, &err);
        if (err) xpc_dictionary_set_string(r, ETA_XPC_ERROR, err);
    } else {
        xpc_dictionary_set_string(r, ETA_XPC_ERROR, "unknown request");
    }
    xpc_connection_send_message(p, r);
    xpc_release(r);
}

static void listen_on(const char *name, void (*handler)(xpc_connection_t, xpc_object_t))
{
    dispatch_queue_t q = dispatch_queue_create(name, DISPATCH_QUEUE_SERIAL);
    xpc_connection_t l = xpc_connection_create_mach_service(name, q, XPC_CONNECTION_MACH_SERVICE_LISTENER);
    xpc_connection_set_event_handler(l, ^(xpc_object_t peer) {
        if (xpc_get_type(peer) != XPC_TYPE_CONNECTION) {
            char *d = xpc_copy_description(peer);
            fprintf(stderr, "etad: %s listener: %s (not started by launchd?)\n", name, d);
            free(d);
            return;
        }
        xpc_connection_set_target_queue(peer, q);
        xpc_connection_set_event_handler(peer, ^(xpc_object_t msg) {
            if (xpc_get_type(msg) == XPC_TYPE_DICTIONARY) handler(peer, msg);
        });
        xpc_connection_resume(peer);
    });
    xpc_connection_resume(l);
}

static void drop_privileges(void)
{
    struct passwd *pw = getpwnam("_eta");
    if (!pw) { fprintf(stderr, "etad: no _eta user; not running as root (reinstall ETA)\n"); exit(1); }
    gid_t g = pw->pw_gid;
    if (setgroups(1, &g) || setgid(g) || setuid(pw->pw_uid)) {
        fprintf(stderr, "etad: dropping to _eta failed: %s\n", strerror(errno));
        exit(1);
    }
}

int main(int argc, char **argv)
{
    log_start();
    static const struct option o[] = {
        { "config", 1, 0, 'c' }, { "state-dir", 1, 0, 's' }, { "interface", 1, 0, 'i' }, { "foreground", 0, 0, 'f' }, { 0, 0, 0, 0 },
    };
    const char *config = "/Library/Application Support/ETA/etad.conf";
    const char *state = "/Library/Application Support/ETA/state";
    const char *iface = NULL;
    int ch;
    while ((ch = getopt_long(argc, argv, "", o, NULL)) != -1) {
        switch (ch) {
        case 'c': config = optarg; break;
        case 's': state = optarg; break;
        case 'i': iface = optarg; break;
        case 'f': break;   /* always runs in the foreground; launchd supervises it */
        default:
            fprintf(stderr, "usage: etad [--config <path>] [--state-dir <dir>] [--interface auto|enX] [--foreground]\n");
            return 2;
        }
    }
    eta_conf_kv kv[] = { { "interface", "", "auto" } };
    int r = eta_conf_load(config, kv, 1);
    if (r && r != -ENOENT) { fprintf(stderr, "etad: config %s invalid\n", config); return 1; }
    if (!iface) iface = kv[0].value;

    /* Every wired and Wi-Fi interface, opened now while root, so the path can be switched
     * later as _eta. Which one is used: config/state (control.c); auto = wired only. */
    iface_info found[ETAD_MAX_IF];
    int n = iface_scan(found, ETAD_MAX_IF);
    /* At boot etad starts before Wi-Fi or Ethernet has a link; it would open what it finds, then restart
     * as soon as the adapter comes up, and the receiver dropped the first streams after that restart.
     * Wait for a link first. ponytail: polls once a second for up to 30 s, then starts as before. */
    for (int t = 0; t < 30; t++) {
        bool link = false;
        for (int i = 0; i < n; i++) link |= found[i].link;
        if (link) break;
        if (!t) fprintf(stderr, "etad: no network link yet; waiting up to 30 s\n");
        sleep(1);
        n = iface_scan(found, ETAD_MAX_IF);
    }
    for (int i = 0; i < n; i++) {
        if (bpf_open(found[i].name, &ifs[nifs])) continue;
        iface_label(found[i].name, ifs[nifs].label, sizeof ifs[nifs].label);
        ifs[nifs].wifi = found[i].wifi;
        fprintf(stderr, "etad: %s \"%s\" (%s, mtu %u, link %s)\n", ifs[nifs].name, ifs[nifs].label, found[i].wifi ? "Wi-Fi" : "Ethernet",
                ifs[nifs].mtu, found[i].link ? "up" : "down");
        nifs++;
    }
    if (!nifs) {   /* launchd restarts us; an adapter plugged in later is found then */
        fprintf(stderr, "etad: no usable network interface; retrying in 10 s\n");
        sleep(10);
        return 1;
    }

    W.shm_size = (sizeof(eta_shm) + (size_t)getpagesize() - 1) & ~((size_t)getpagesize() - 1);
    W.shm = mmap(NULL, W.shm_size, PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED, -1, 0);
    if (W.shm == MAP_FAILED) { perror("etad: shared memory"); return 1; }
    mach_timebase_info_data_t mtb;
    mach_timebase_info(&mtb);
    W.shm->magic = ETA_SHM_MAGIC;
    W.shm->layout_version = ETA_SHM_LAYOUT_VERSION;
    W.shm->ring_bytes = ETA_SHM_RING_BYTES;
    W.shm->timebase = (eta_timebase){ mtb.numer, mtb.denom };

    struct passwd *ca = getpwnam("_coreaudiod");
    if (ca) coreaudiod_uid = ca->pw_uid;
    if (status_sock_open()) fprintf(stderr, "etad: warning: no status socket (eta-tui and eta interfaces won't work)\n");
    struct rlimit most;   /* launchd's 256 are too few: a queue has up to 200 songs, and the next one comes before the last is closed */
    if (!getrlimit(RLIMIT_NOFILE, &most) && most.rlim_cur < 4096) {
        most.rlim_cur = most.rlim_max < 4096 ? most.rlim_max : 4096;
        if (setrlimit(RLIMIT_NOFILE, &most)) perror("etad: open files");
    }
    drop_privileges();
    etad_cfg cfg = { state, iface };
    control_start(&cfg, ifs, nifs);
    sender_start();
    listen_on(ETA_XPC_SERVICE, on_plugin);
    listen_on(ETA_XPC_CLI_SERVICE, on_cli);
    status_sock_start();

    signal(SIGTERM, SIG_IGN);
    dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, SIGTERM, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(s, ^{ control_stop_and_exit(); });
    dispatch_resume(s);
    signal(SIGINT, SIG_IGN);
    dispatch_source_t si = dispatch_source_create(DISPATCH_SOURCE_TYPE_SIGNAL, SIGINT, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(si, ^{ control_stop_and_exit(); });
    dispatch_resume(si);
    dispatch_main();
}
