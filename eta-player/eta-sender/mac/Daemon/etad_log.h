/* etad's log: launchd points stderr at /Library/Logs/ETA/etad.log. Here every line gets its time, and the file stays
 * under LOG_MAX: the newest LOG_KEEP are kept. etad can write to that file but, no longer root, not rename it or make
 * another, so it is cut in place.
 * SPDX-License-Identifier: MIT */
#ifndef ETAD_LOG_H
#define ETAD_LOG_H
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef LOG_MAX
#define LOG_MAX  (4 << 20)
#define LOG_KEEP (1 << 20)
#endif

static void log_trim(void)
{
    struct stat st;
    char p[MAXPATHLEN];
    if (fstat(2, &st) || !S_ISREG(st.st_mode) || st.st_size < LOG_MAX || fcntl(2, F_GETPATH, p)) return;
    int fd = open(p, O_RDONLY);
    char *b = malloc(LOG_KEEP);
    ssize_t n = fd >= 0 && b ? pread(fd, b, LOG_KEEP, st.st_size - LOG_KEEP) : -1;
    char *nl = n > 0 ? memchr(b, '\n', (size_t)n) : NULL;   /* from the first whole line */
    if (!ftruncate(2, 0) && lseek(2, 0, SEEK_SET) == 0 && nl) (void)!write(2, nl + 1, (size_t)(b + n - nl - 1));
    free(b);
    if (fd >= 0) close(fd);
}

/* stdio calls it with stderr locked, a line at a time. */
static int log_write(void *x, const char *s, int len)
{
    static bool mid;   /* the last write ended inside a line */
    (void)x;
    for (int i = 0; i < len;) {
        const char *nl = memchr(s + i, '\n', (size_t)(len - i));
        int n = nl ? (int)(nl - s) + 1 - i : len - i;
        if (!mid) {
            char t[40];
            struct timespec now;
            struct tm tm;
            log_trim();
            clock_gettime(CLOCK_REALTIME, &now);
            size_t k = strftime(t, sizeof t, "%Y-%m-%d %H:%M:%S", localtime_r(&now.tv_sec, &tm));
            k += (size_t)snprintf(t + k, sizeof t - k, ".%03ld ", now.tv_nsec / 1000000);
            (void)!write(2, t, k);
        }
        (void)!write(2, s + i, (size_t)n);
        mid = !nl;
        i += n;
    }
    return len;   /* a full disk is no reason to stop */
}

static void log_start(void)
{
    FILE *f = fwopen(NULL, log_write);
    if (!f) return;
    setvbuf(f, NULL, _IOLBF, 1024);
    stderr = f;
}
#endif
