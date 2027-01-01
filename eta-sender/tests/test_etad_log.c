/* etad's log: a time on every line, and a file that doesn't grow without end. make -C mac test-etad */
#define LOG_MAX  20000
#define LOG_KEEP 5000
#include "../mac/Daemon/etad_log.h"
#define CK(x) do { if (!(x)) { printf("test_etad_log.c:%d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void)
{
    static char b[LOG_MAX * 2];
    char p[] = "/tmp/etad-log-XXXXXX";
    int fd = mkstemp(p), y, mo, d, h, mi, s, ms, end = 0;
    CK(fd >= 0 && fcntl(fd, F_SETFL, O_APPEND) != -1 && dup2(fd, 2) == 2);   /* as launchd opens it */
    log_start();
    fprintf(stderr, "etad: one\n");
    fprintf(stderr, "etad: "); fprintf(stderr, "two\netad: three\n");
    ssize_t n = pread(fd, b, sizeof b - 1, 0);
    CK(n > 0);
    char *l = b;
    for (int i = 0; i < 3; i++) {
        const char *want[] = { "etad: one\n", "etad: two\n", "etad: three\n" };
        CK(sscanf(l, "%4d-%2d-%2d %2d:%2d:%2d.%3d %n", &y, &mo, &d, &h, &mi, &s, &ms, &end) == 7 && end == 24);
        CK(!strncmp(l + end, want[i], strlen(want[i])));
        l = strchr(l, '\n') + 1;
    }
    CK(!*l);
    struct stat st;
    for (int i = 0; i < 5000; i++) { fprintf(stderr, "etad: line %d\n", i); CK(!fstat(fd, &st) && st.st_size < LOG_MAX + 100); }
    n = pread(fd, b, sizeof b - 1, 0);
    b[n] = 0;
    CK(n >= LOG_KEEP / 2 && b[0] == '2' && !strcmp(b + n - 16, "etad: line 4999\n"));   /* whole lines, the newest */
    int prev = -1, no;
    for (l = b; *l; l = strchr(l, '\n') + 1) { CK(sscanf(l + 24, "etad: line %d", &no) == 1 && (prev < 0 || no == prev + 1)); prev = no; }
    unlink(p);
    printf("ok   etad's log: a time on every line, and a size limit\n");
    return 0;
}
