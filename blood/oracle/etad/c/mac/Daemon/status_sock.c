/* The sender's status socket (docs/status-socket.md). SPDX-License-Identifier: MIT
 *
 * Created as root before etad drops to _eta: /var/run/eta (root:admin
 * 0750) holding etad.sock (root:admin 0660), so administrators can connect.
 * One command line in, one JSON line out, then close. Served on its own serial
 * queue; commands hop onto the control queue only briefly. */
#include "etad.h"
#include <dispatch/dispatch.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#ifndef SOCK_DIR
#define SOCK_DIR  "/var/run/eta"   /* tests override it */
#endif
#define SOCK_PATH SOCK_DIR "/etad.sock"
#define ADMIN_GID 80

static int lfd = -1;

int status_sock_open(void)
{
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strlcpy(a.sun_path, SOCK_PATH, sizeof a.sun_path);
    if (mkdir(SOCK_DIR, 0750) && errno != EEXIST) { perror("etad: " SOCK_DIR); return -1; }
    if (chown(SOCK_DIR, 0, ADMIN_GID)) perror("etad: " SOCK_DIR " owner");
    if (chmod(SOCK_DIR, 0750)) perror("etad: " SOCK_DIR " mode");
    unlink(SOCK_PATH);   /* a stale socket from a previous run */
    lfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (lfd < 0 || bind(lfd, (struct sockaddr *)&a, sizeof a) || listen(lfd, 8)) {
        perror("etad: " SOCK_PATH);
        if (lfd >= 0) close(lfd);
        lfd = -1;
        return -1;
    }
    fcntl(lfd, F_SETFD, FD_CLOEXEC);
    fcntl(lfd, F_SETFL, O_NONBLOCK);
    if (chown(SOCK_PATH, 0, ADMIN_GID)) perror("etad: " SOCK_PATH " owner");
    if (chmod(SOCK_PATH, 0660)) perror("etad: " SOCK_PATH " mode");
    return 0;
}

static char *reply_for(char *cmd)
{
    char *o;
    const char *err = NULL;
    cmd[strcspn(cmd, "\r\n")] = 0;
    if (!strcmp(cmd, "status")) {
        if ((o = control_status_json())) return o;
        err = "status unavailable";
    } else if (!strcmp(cmd, "interfaces")) {
        if ((o = control_interfaces_json())) return o;
        err = "interfaces unavailable";
    } else if (control_updating() && strcmp(cmd, "peers")) {
        err = "the receiver is being updated: wait until that is done";
    } else if (!strncmp(cmd, "interface ", 10)) {
        if (control_set_interface(cmd + 10, &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strcmp(cmd, "peers")) {
        if ((o = control_peers_json())) return o;
        err = "peers unavailable";
    } else if (!strncmp(cmd, "pair ", 5)) {
        if (control_pair(cmd + 5, &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strcmp(cmd, "failover on") || !strcmp(cmd, "failover off")) {
        if (control_set_failover(cmd[10] == 'n') == 0) return strdup("{\"ok\":true}\n");
        err = "could not save the failover setting";
    } else if (!strncmp(cmd, "dsd ", 4)) {
        int m = dsd_parse(cmd + 4);
        if (m < 0 || strlen(cmd + 4) != strlen(dsd_names[m])) err = "dsd takes auto, native, dop or pcm";
        else if (control_set_dsd(m) == 0) return strdup("{\"ok\":true}\n");
        else err = "could not save the dsd setting";
    } else if (!strcmp(cmd, "play pause") || !strcmp(cmd, "play resume") || !strcmp(cmd, "play next") ||
               !strcmp(cmd, "play prev") || !strcmp(cmd, "play stop") || !strcmp(cmd, "play toggle")) {
        const char *w = cmd + 5;   /* eta play's controls (the socket is for administrators only) */
        if (!play_active()) err = "nothing is playing (eta play <files>)";
        else {
            if (!strcmp(w, "pause")) play_pause();
            else if (!strcmp(w, "resume")) play_resume();
            else if (!strcmp(w, "toggle")) play_toggle();
            else if (!strcmp(w, "next")) play_skip(1);
            else if (!strcmp(w, "prev")) play_skip(-1);
            else play_stop();
            return strdup("{\"ok\":true}\n");
        }
    } else if (!strncmp(cmd, "play seek ", 10)) {   /* seconds into the current track */
        if (!play_active()) err = "nothing is playing (eta play <files>)";
        else { play_seek(strtod(cmd + 10, NULL)); return strdup("{\"ok\":true}\n"); }
    } else if (!strncmp(cmd, "rx buffer ", 10) || !strncmp(cmd, "rx output ", 10)) {   /* SPEC 7.4: the receiver's settings */
        bool buf = cmd[3] == 'b';
        uint32_t us = buf ? eta_buffer_parse(cmd + 10) : 0;
        if (buf && !us) err = "buffer must be 10..500 ms, or less if the receiver can (1.5)";
        else if (control_rx_set(us, buf ? NULL : cmd + 10, &err) == 0)
            return strdup("{\"ok\":true}\n");
    } else if (!strncmp(cmd, "rx usb ", 7)) {   /* revision 1.13, for tests: the receiver's USB block */
        int us = eta_block_parse(cmd + 7);
        if (us < 0) err = "rx usb takes auto, 0.125, 0.25, 0.5, 1, 2, 5 or 10 (ms)";
        else if (control_rx_block((uint32_t)us, &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strncmp(cmd, "rx pair ", 8)) {   /* revision 1.8: let a waiting sender in */
        if (control_rx_pair(cmd + 8, &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strncmp(cmd, "rx switch ", 10)) {   /* the other system on its card */
        if (control_switch(cmd + 10, &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strncmp(cmd, "cycle ", 6)) {   /* SPEC 1.6: the send cycle */
        if (control_set_cycle((uint32_t)strtoul(cmd + 6, NULL, 10), &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strcmp(cmd, "ahead on") || !strcmp(cmd, "ahead off")) {   /* songs sent ahead (SPEC 10.4) */
        if (control_set_ahead(cmd[7] == 'n') == 0) return strdup("{\"ok\":true}\n");
        err = "could not save the setting";
    } else if (!strcmp(cmd, "group") || !strncmp(cmd, "group ", 6)) {   /* revision 1.9: the receivers to play to; bare: one */
        if (control_set_group(cmd[5] ? cmd + 6 : "", &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strncmp(cmd, "sender ", 7)) {   /* priority, normal or standby */
        if (control_set_sender_mode(cmd + 7, &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strncmp(cmd, "autoswitch ", 11)) {   /* SPEC 11.5: on or off */
        if (control_set_autoswitch(cmd + 11, &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strncmp(cmd, "dither ", 7)) {   /* auto, on or off */
        if (control_set_dither(cmd + 7, &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strncmp(cmd, "play feed ", 10)) {   /* crossfeed: off, or its dB, Hz and us; as for the player's own outputs */
        if (control_set_feed(cmd + 10, &err) == 0) return strdup("{\"ok\":true}\n");
    } else if (!strcmp(cmd, "play album-queue on") || !strcmp(cmd, "play album-queue off")) {   /* as for the player's own outputs */
        if (control_set_album_queue(cmd[18] == 'n') == 0) return strdup("{\"ok\":true}\n");
        err = "could not save the setting";
    } else if (!strcmp(cmd, "unpair")) {
        if (control_pair_reset() == 0) return strdup("{\"ok\":true}\n");
        err = "could not remove the pairing file";
    } else {
        err = "unknown command";
    }
    char q[256];
    if (json_str(q, sizeof q, err ? err : "failed", false) < 0) strcpy(q, "\"failed\"");
    size_t cap = strlen(q) + 32;
    if ((o = malloc(cap))) snprintf(o, cap, "{\"ok\":false,\"error\":%s}\n", q);
    return o;
}

static void serve_one(int fd)
{
    struct timeval tv = { 0, 200000 };   /* a slow or silent client can't hold the queue */
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    int nosig = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &nosig, sizeof nosig);
    char cmd[640] = { 0 };   /* `group` takes up to 8 names of 64 bytes */
    size_t n = 0;
    ssize_t r;
    while (n < sizeof cmd - 1 && !memchr(cmd, '\n', n) && (r = read(fd, cmd + n, sizeof cmd - 1 - n)) > 0) n += (size_t)r;
    char *o = reply_for(cmd);
    if (o) {
        size_t len = strlen(o), off = 0;
        while (off < len && (r = write(fd, o + off, len - off)) > 0) off += (size_t)r;
        free(o);
    }
    close(fd);
}

void status_sock_start(void)
{
    if (lfd < 0) return;
    dispatch_queue_t q = dispatch_queue_create("com.etaaudio.etad.status", DISPATCH_QUEUE_SERIAL);
    dispatch_source_t s = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)lfd, 0, q);
    dispatch_source_set_event_handler(s, ^{
        int fd;
        while ((fd = accept(lfd, NULL, NULL)) >= 0) {
            int fl = fcntl(fd, F_GETFL);
            if (fl >= 0) fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);   /* reads are bounded by SO_RCVTIMEO */
            serve_one(fd);
        }
    });
    dispatch_resume(s);
}
