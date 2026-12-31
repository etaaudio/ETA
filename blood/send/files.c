/* Opens a file for the user who asked, and gives the status socket to the group eta. In C because the user and group databases (struct passwd,
 * struct group) and the numbers of the raw system calls below differ between systems, and a mistake here lets anyone read root's files.
 * SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <pwd.h>
#include <stdbool.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

enum { OTHER_USER = -4096, NO_IDENTITY = -4097 };

/* The file, or -errno, or one of the above. eta-send runs as root (raw Ethernet, real-time priority), so this thread takes the user's
 * file-system identity and groups for the open: the kernel checks it as theirs and root can't be used to read what they can't. These raw
 * system calls change only the calling thread (glibc's wrappers would change every thread). known 0: whoever eta-send runs as. */
int eta_send_open_as(const char *path, int known, uint32_t uid, uint32_t gid)
{
    if (!known || uid == (uint32_t)geteuid()) {
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        return fd < 0 ? -errno : fd;
    }
    if (geteuid() != 0) return OTHER_USER;
    gid_t groups[64], saved[64];
    int ng = 64, ns = getgroups(64, saved);
    struct passwd pw, *pp = NULL;
    char buf[4096];
    groups[0] = gid;
    if (getpwuid_r(uid, &pw, buf, sizeof buf, &pp) || !pp) ng = 1;
    else if (getgrouplist(pp->pw_name, gid, groups, &ng) < 0) ng = 64;   /* more than 64: the first 64 */
    if (ns < 0) ns = 0;
    bool as_user = !syscall(SYS_setgroups, (size_t)ng, groups);
    syscall(SYS_setfsgid, gid);
    syscall(SYS_setfsuid, uid);
    /* setfsuid reports the old value even when it changes nothing: ask again to be sure it took */
    as_user = as_user && (uint32_t)syscall(SYS_setfsuid, -1) == uid && (uint32_t)syscall(SYS_setfsgid, -1) == gid;
    int fd = as_user ? open(path, O_RDONLY | O_CLOEXEC) : -1, e = errno;
    syscall(SYS_setfsuid, 0);
    syscall(SYS_setfsgid, 0);
    syscall(SYS_setgroups, (size_t)ns, saved);
    if (!as_user) return NO_IDENTITY;
    return fd < 0 ? -e : fd;
}

/* Who may use the status socket: root and the group eta if eta-send runs as root, like eta-rx's; else its own user. 0, or an errno of chown. */
int eta_send_socket_mode(const char *path)
{
    if (geteuid() != 0) { chmod(path, 0600); return 0; }
    struct group *g = getgrnam("eta");
    int e = g && chown(path, (uid_t)-1, g->gr_gid) ? errno : 0;
    chmod(path, 0660);
    return e;
}
