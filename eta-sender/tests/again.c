/* again <program> [arguments]: runs a test that needs real time. One that fails while this machine kept us waiting is run again,
 * up to 8 times, as test_ahead_mac does with its scenes: GitHub's Macs are virtual and stand still for up to 180 ms now and then.
 * One thread for each core watches for that: a stop of one core doesn't hold up a thread on another.
 * One that fails on a machine that kept up has failed, and so has one that crashed or that a sanitizer stopped: no wait excuses that.
 * An assert ends in SIGABRT and counts as a failure, so the sanitizers are told to exit with CRASHED, not to abort as they do on a Mac.
 * tests/again_test.sh tests it. SPDX-License-Identifier: MIT */
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifndef LATE
#define LATE 5   /* ms beyond a sleep of 2 ms. These tests allow 1 to 20 ms; a Mac that kept a core waiting for 9 ms has failed one */
#endif
#define CRASHED 86

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

static _Atomic double late;   /* the longest wait so far */
static void *watch(void *x)
{
    for (;;) {
        double t = now();
        usleep(2000);
        t = now() - t - 2;
        double was = late;
        while (t > was && !atomic_compare_exchange_weak(&late, &was, t)) {}
    }
    return x;
}

static void sanitizer(const char *name)
{
    const char *o = getenv(name);
    char s[1000];
    snprintf(s, sizeof s, "%s%sabort_on_error=0:exitcode=%d", o ? o : "", o && *o ? ":" : "", CRASHED);
    setenv(name, s, 1);
}

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    sanitizer("ASAN_OPTIONS");
    sanitizer("UBSAN_OPTIONS");
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    for (long i = 0; i < (cores < 1 ? 1 : cores > 16 ? 16 : cores); i++) { pthread_t t; if (pthread_create(&t, NULL, watch, NULL)) { perror("again: a thread"); return 2; } }
    for (int n = 0;; n++) {
        fflush(stdout);
        late = 0;
        pid_t p = fork();
        if (p < 0) { perror("again: fork"); return 2; }
        if (!p) { execv(argv[1], argv + 1); perror(argv[1]); _exit(127); }
        int st;
        if (waitpid(p, &st, 0) != p) { perror("again: waitpid"); return 2; }
        double most = late;
        if (WIFEXITED(st) && !WEXITSTATUS(st)) return 0;
        if (WIFSIGNALED(st) && WTERMSIG(st) != SIGABRT) { printf("%s crashed: signal %d\n", argv[1], WTERMSIG(st)); return 1; }
        if (WIFEXITED(st) && WEXITSTATUS(st) == CRASHED) { printf("%s crashed: see the sanitizer's report\n", argv[1]); return 1; }
        printf("%s failed; this machine kept us waiting for %.0f ms at most\n", argv[1], most);
        if (most < LATE || n == 8) return 1;
        printf("again, this machine was busy: %s\n", argv[1]);
    }
}
