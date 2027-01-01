/* eta: talk to etad (design item 49). SPDX-License-Identifier: MIT */
#include "eta_xpc.h"
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <xpc/xpc.h>

static void usage(void)
{
    fprintf(stderr,
        "usage: eta status\n"
        "       eta interfaces\n"
        "       eta interface <name|auto>        (choose the path to the receiver; Wi-Fi is experimental)\n"
        "       eta failover on|off               (with interface auto: switch to another wired path if this one dies)\n"
        "       eta dsd auto|native|dop|pcm       (DSD files, beta: native DSD, DoP, PCM, or auto: native if the DAC takes it, else PCM)\n"
        "       eta dither auto|on|off            (auto: only where ETA changes the sound; on: also when other apps' sound is rounded; off: never)\n"
        "       eta crossfeed off|light|medium|strong|mono|<dB> <Hz> <us>   (for headphones; not for DSD)\n"
        "       eta album-queue on|off            (load long DSD songs that don't fit in memory while they play; default on)\n"
        "       eta ahead <on|off>                (send whole songs ahead; the receiver stores them)\n"
        "       eta cycle <us>                    (send cycle 125..4000 us, default 500: longer = fewer, bigger packets)\n"
        "       eta autoswitch on|off             (play to another receiver when yours is gone; default on)\n"
        "       eta rx output                     (the receiver's DACs; * in use, L the leader)\n"
        "       eta rx output <id> [<id>...]      (play on these DACs, up to 4, in sync; the first leads)\n"
        "       eta rx usb [auto|<ms>]            (for tests: the receiver's USB block, 0.125 to 10 ms; alone: what it is now)\n"
        "       eta rx update <file.update>       (give the receiver this system; music stops, and it restarts)\n"
        "       eta histo --dump <file.csv>\n"
        "       eta peers                         (receivers heard recently)\n"
        "       eta pair <id>                     (pair with one of them)\n"
        "       sudo eta pair --reset\n"
        "       eta group                         (the receivers played to together: role and sync error)\n"
        "       eta group <name|id>,<name|id>...  (play to several at once; the first leads the clock)\n"
        "       eta group --clear                 (one receiver again)\n"
        "       eta play <files or folders>...   (bit-perfect: FLAC, ALAC, WAV, AIFF, CAF; DSF, DFF in beta; also MP3 and AAC; skips macOS's mixer)\n"
        "       eta pause | resume | next | prev | stop\n"
        "       eta play --testsignal <seed> --format S16|S24|S32 --rate <Hz> [--seconds n]\n"
        "  (play and its controls: administrators; folders play in name order, up to 200 tracks)\n");
    exit(2);
}

/* Send one request; returns the reply, or exits with the error. */
static xpc_object_t request(xpc_object_t msg)
{
    xpc_connection_t c = xpc_connection_create_mach_service(ETA_XPC_CLI_SERVICE, NULL, 0);
    xpc_connection_set_event_handler(c, ^(xpc_object_t e) { (void)e; });
    xpc_connection_resume(c);
    xpc_object_t r = xpc_connection_send_message_with_reply_sync(c, msg);
    if (xpc_get_type(r) != XPC_TYPE_DICTIONARY) {
        fprintf(stderr, "eta: can't reach etad (%s). Is it installed? sudo launchctl print system/com.etaaudio.etad\n",
                r == XPC_ERROR_CONNECTION_INVALID ? "service not found" : "connection interrupted");
        exit(1);
    }
    const char *err = xpc_dictionary_get_string(r, ETA_XPC_ERROR);
    if (err) { fprintf(stderr, "eta: %s\n", err); exit(1); }
    return r;
}

/* The status socket (docs/status-socket.md): one command line, one JSON line back. */
/* ---- eta play: gather the queue ---- */
static bool audio_ext(const char *name)
{
    static const char *const ok[] = { ".flac", ".m4a", ".alac", ".wav", ".wave", ".aif", ".aiff", ".aifc", ".caf", ".dsf", ".dff", ".mp3", ".aac", ".wma" };
    const char *dot = strrchr(name, '.');
    for (size_t i = 0; dot && i < sizeof ok / sizeof ok[0]; i++)
        if (!strcasecmp(dot, ok[i])) return true;
    return false;
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* Files go in as given; folders contribute their audio files, recursively, in name order. */
static void gather(const char *path, char **out, int *n, int max)
{
    struct stat st;
    if (*n >= max || stat(path, &st)) return;
    if (!S_ISDIR(st.st_mode)) { out[(*n)++] = strdup(path); return; }
    DIR *d = opendir(path);
    if (!d) return;
    char *names[4096];
    int k = 0;
    struct dirent *e;
    while ((e = readdir(d)) && k < 4096) {
        if (e->d_name[0] == '.') continue;   /* hidden files, and macOS's ._ resource forks */
        char p[2048];
        snprintf(p, sizeof p, "%s/%s", path, e->d_name);
        struct stat es;
        if (stat(p, &es)) continue;
        if (S_ISDIR(es.st_mode) || audio_ext(e->d_name)) names[k++] = strdup(p);
    }
    closedir(d);
    qsort(names, (size_t)k, sizeof names[0], by_name);
    for (int i = 0; i < k; i++) {
        gather(names[i], out, n, max);
        free(names[i]);
    }
}

static char *sock_cmd(const char *cmd)
{
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    strlcpy(a.sun_path, "/var/run/eta/etad.sock", sizeof a.sun_path);
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0 || connect(fd, (struct sockaddr *)&a, sizeof a)) {
        fprintf(stderr, "eta: can't reach %s: %s%s\n", a.sun_path, strerror(errno),
                errno == EACCES ? " (administrators only)" : " (is etad running?)");
        exit(1);
    }
    if (write(fd, cmd, strlen(cmd)) < 0 || write(fd, "\n", 1) < 0) { perror("eta"); exit(1); }
    size_t cap = 8192, n = 0;
    char *o = malloc(cap);
    ssize_t r;
    while (o && n < cap - 1 && (r = read(fd, o + n, cap - 1 - n)) > 0) n += (size_t)r;
    close(fd);
    if (!o) exit(1);
    o[n] = 0;
    return o;
}

/* Value after "key": in a flat JSON object (strings unquoted, escapes kept as is). */
static void field(const char *obj, const char *key, char *out, size_t cap)
{
    char k[32];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = strstr(obj, k);
    out[0] = 0;
    if (!p) return;
    p += strlen(k);
    size_t n = 0;
    if (*p == '"') {
        for (p++; *p && *p != '"' && n < cap - 1; p++) {
            if (*p == '\\' && p[1]) p++;
            out[n++] = *p;
        }
    } else {
        while (*p && *p != ',' && *p != '}' && *p != ']' && n < cap - 1) out[n++] = *p++;
    }
    out[n] = 0;
}

static int print_reply_error(const char *j)
{
    if (strstr(j, "\"ok\":true")) return 0;
    char e[256];
    field(j, "error", e, sizeof e);
    fprintf(stderr, "eta: %s\n", e[0] ? e : j);
    return 1;
}

static xpc_object_t msg(const char *type)
{
    xpc_object_t m = xpc_dictionary_create(NULL, NULL, 0);
    xpc_dictionary_set_string(m, ETA_XPC_TYPE, type);
    return m;
}

/* Indent a one-line JSON object, one key per line. */
static void pretty(const char *j)
{
    int depth = 0;
    bool str = false;
    for (const char *p = j; *p; p++) {
        char ch = *p;
        if (str) {
            putchar(ch);
            if (ch == '\\' && p[1]) putchar(*++p);
            else if (ch == '"') str = false;
            continue;
        }
        switch (ch) {
        case '"': str = true; putchar(ch); break;
        case '{': printf("{\n%*s", (depth + 1) * 2, ""); depth++; break;
        case '}': depth--; printf("\n%*s}", depth * 2, ""); break;
        case ',': printf(",\n%*s", depth * 2, ""); break;
        case ':': printf(": "); break;
        default: putchar(ch);
        }
    }
    putchar('\n');
}

int main(int argc, char **argv)
{
    if (argc < 2) usage();
    const char *cmd = argv[1];
    if (!strcmp(cmd, "status") && argc == 2) {
        xpc_object_t r = request(msg(ETA_XPC_STATUS));
        pretty(xpc_dictionary_get_string(r, "json"));
        return 0;
    }
    if (!strcmp(cmd, "interfaces") && argc == 2) {
        char *j = sock_cmd("interfaces"), mode[32];
        if (print_reply_error(j)) return 1;
        field(j, "mode", mode, sizeof mode);
        printf("path: %s\n\n  %-7s %-9s %-5s %-6s %s\n", strcmp(mode, "auto") ? mode : "auto (wired Ethernet only)", "NAME", "KIND", "LINK",
               "MTU", "LABEL");
        for (const char *p = strstr(j, "{\"name\""); p; p = strstr(p + 1, "{\"name\"")) {
            char name[16], kind[16], link[8], mtu[8], label[96], sel[8];
            field(p, "name", name, sizeof name);
            field(p, "kind", kind, sizeof kind);
            field(p, "link", link, sizeof link);
            field(p, "mtu", mtu, sizeof mtu);
            field(p, "label", label, sizeof label);
            field(p, "selected", sel, sizeof sel);
            printf("%s %-7s %-9s %-5s %-6s %s%s\n", strcmp(sel, "true") ? " " : "*", name, kind, strcmp(link, "true") ? "down" : "up", mtu,
                   label, strcmp(kind, "wifi") ? "" : "  (experimental)");
        }
        free(j);
        return 0;
    }
    if (!strcmp(cmd, "interface") && argc == 3) {
        char c[64];
        snprintf(c, sizeof c, "interface %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        printf("path set to %s; etad is looking for the receiver there (eta status to watch)\n", argv[2]);
        if (strcmp(argv[2], "auto"))
            printf("note: a receiver that sends a DEVICE_ID (revision 1.3) keeps its pairing on any interface. An older one\n"
                   "      pairs by MAC address: if status shows a pairing error, run eta pair --reset here and eta-rx --unpair there.\n");
        free(j);
        return 0;
    }
    if (!strcmp(cmd, "dsd") && argc == 3 && (!strcmp(argv[2], "auto") || !strcmp(argv[2], "native") || !strcmp(argv[2], "dop") || !strcmp(argv[2], "pcm"))) {
        char c[32];
        snprintf(c, sizeof c, "dsd %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        printf("dsd %s (from the next track)\n", argv[2]);
        free(j);
        return 0;
    }
    if (!strcmp(cmd, "failover") && argc == 3 && (!strcmp(argv[2], "on") || !strcmp(argv[2], "off"))) {
        char c[32];
        snprintf(c, sizeof c, "failover %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        printf("failover %s%s\n", argv[2], strcmp(argv[2], "on") ? "" : ": a path change restarts the stream (eta status shows the paths)");
        free(j);
        return 0;
    }
    if (!strcmp(cmd, "histo") && argc == 4 && !strcmp(argv[2], "--dump")) {
        xpc_object_t r = request(msg(ETA_XPC_HISTO_DUMP));
        FILE *f = fopen(argv[3], "w");
        if (!f || fputs(xpc_dictionary_get_string(r, "csv"), f) < 0 || fclose(f)) { perror(argv[3]); return 1; }
        printf("wrote %s\n", argv[3]);
        return 0;
    }
    if (!strcmp(cmd, "pair") && argc == 3 && !strcmp(argv[2], "--reset")) {
        request(msg(ETA_XPC_PAIR_RESET));
        printf("pairing cleared on the Mac; also run eta-rx --unpair on the receiver\n");
        return 0;
    }
    if (!strcmp(cmd, "peers") && argc == 2) {
        char *j = sock_cmd("peers");
        if (print_reply_error(j)) return 1;
        const char *pd = strstr(j, "\"paired\":{");
        if (pd) {
            char id[64], name[96];
            field(pd, "id", id, sizeof id);
            field(pd, "name", name, sizeof name);
            printf("paired: %s  %s\n\n", id, name);
        } else {
            printf("paired: none\n\n");
        }
        const char *p = strstr(j, "\"seen\":[");
        int n = 0;
        if (p) {
            printf("  %-32s %-10s %-8s %-24s %s\n", "ID", "STATUS", "SEEN", "NAME", "DAC");
            for (p = strstr(p, "{\"id\""); p; p = strstr(p + 1, "{\"id\"")) {
                char id[64], st[16], ago[16], name[96], dac[96];
                field(p, "id", id, sizeof id);
                field(p, "status", st, sizeof st);
                field(p, "last_seen_s", ago, sizeof ago);
                field(p, "name", name, sizeof name);
                field(p, "detail", dac, sizeof dac);
                printf("  %-32s %-10s %-8s %-24s %s\n", id, st, strcat(ago, " s"), name[0] ? name : "-", dac[0] ? dac : "-");
                n++;
            }
        }
        if (!n) printf("  no receivers heard in the last 60 s\n");
        free(j);
        return 0;
    }
    if (!strcmp(cmd, "pair") && argc == 3 && strcmp(argv[2], "--reset")) {
        char c[96];
        snprintf(c, sizeof c, "pair %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        printf("paired with %s; etad is opening the link (eta status to watch)\n", argv[2]);
        printf("note: if that receiver is paired with another sender, run eta-rx --unpair on it\n");
        free(j);
        return 0;
    }
    if (!strcmp(cmd, "group") && argc == 2) {   /* revision 1.9: SPEC 11.4 */
        xpc_object_t r = request(msg(ETA_XPC_STATUS));
        const char *j = xpc_dictionary_get_string(r, "json"), *p = j ? strstr(j, "\"group\":[") : NULL;
        if (!p) { printf("one receiver (no group); eta group <name>,<name> plays to several\n"); return 0; }
        printf("  %-24s %-24s %-12s %-9s %-14s %s\n", "SELECTED AS", "NAME", "STATE", "ROLE", "SYNC ERROR", "SLIPS");
        for (p = strstr(p, "{\"select\""); p; p = strstr(p + 1, "{\"select\"")) {
            char sel[96], name[96], st[16], role[16], err[32], slips[16];
            field(p, "select", sel, sizeof sel);
            field(p, "name", name, sizeof name);
            field(p, "state", st, sizeof st);
            field(p, "role", role, sizeof role);
            field(p, "sync_error_us", err, sizeof err);
            field(p, "slips", slips, sizeof slips);
            if (strcmp(err, "null")) strlcat(err, " us", sizeof err);
            printf("  %-24s %-24s %-12s %-9s %-14s %s\n", sel[0] ? sel : "(first to answer)", name[0] ? name : "-", st, role,
                   strcmp(err, "null") ? err : "-", slips);
        }
        return 0;
    }
    if (!strcmp(cmd, "group") && argc == 3) {
        char c[640];
        bool clear = !strcmp(argv[2], "--clear");
        if (!clear && (argv[2][0] == '-' || strlen(argv[2]) > sizeof c - 8)) usage();
        snprintf(c, sizeof c, clear ? "group" : "group %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        if (clear) printf("one receiver again (the paired one)\n");
        else printf("group set: %s (the first leads the clock); eta group to watch\n", argv[2]);
        return 0;
    }
    if (!strcmp(cmd, "rx") && argc == 3 && !strcmp(argv[2], "output")) {   /* SPEC 1.5; leader: revision 1.10 */
        xpc_object_t r = request(msg(ETA_XPC_STATUS));
        const char *j = xpc_dictionary_get_string(r, "json"), *p = j ? strstr(j, "\"rx_outputs\":[") : NULL;
        const char *end = p ? strchr(p, ']') : NULL;
        if (!p || p[14] == ']') { printf("the receiver listed no DACs (not connected, or before revision 1.5)\n"); return 0; }
        for (p = strstr(p, "{\"id\""); p && p < end; p = strstr(p + 1, "{\"id\"")) {
            char id[96], name[96], cur[8], lead[8];
            field(p, "id", id, sizeof id);
            field(p, "name", name, sizeof name);
            field(p, "current", cur, sizeof cur);
            field(p, "leader", lead, sizeof lead);
            printf("%s%s %-28s %s\n", strcmp(cur, "true") ? " " : "*", strcmp(lead, "true") ? " " : "L", id, name);
        }
        return 0;
    }
    if (!strcmp(cmd, "rx") && argc == 3 && !strcmp(argv[2], "usb")) {   /* revision 1.13 */
        xpc_object_t r = request(msg(ETA_XPC_STATUS));
        const char *j = xpc_dictionary_get_string(r, "json"), *p = j ? strstr(j, "\"usb_block_ms\":") : NULL;
        char ms[16] = "", au[8] = "";
        if (p) { field(p, "usb_block_ms", ms, sizeof ms); field(p, "usb_block_auto", au, sizeof au); }
        if (strtod(ms, NULL) > 0) printf("USB blocks of %s ms (%s)\n", ms, strcmp(au, "true") ? "set by hand" : "automatic");
        else printf("this receiver doesn't say how big its USB blocks are\n");
        return 0;
    }
    if (!strcmp(cmd, "rx") && argc == 4 && !strcmp(argv[2], "usb")) {
        if (strlen(argv[3]) > 8) usage();   /* etad checks it */
        char c[32];
        snprintf(c, sizeof c, "rx usb %s", argv[3]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        printf("asked the receiver for %s%s (a short break in the music; eta rx usb to check)\n", argv[3], strcmp(argv[3], "auto") ? " ms USB blocks" : "matic USB blocks");
        return 0;
    }
    if (!strcmp(cmd, "rx") && argc >= 4 && argc <= 7 && !strcmp(argv[2], "output")) {   /* revision 1.10: several DACs */
        char c[320] = "rx output";
        for (int i = 3; i < argc; i++) {
            if (strlen(argv[i]) > 64 || strchr(argv[i], ' ')) usage();
            strlcat(c, " ", sizeof c);
            strlcat(c, argv[i], sizeof c);
        }
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        printf("asked the receiver for %s%s (eta rx output to check)\n", argc > 4 ? "these DACs, the first leading: " : "", c + 10);
        return 0;
    }
    if (!strcmp(cmd, "rx") && argc == 4 && !strcmp(argv[2], "update")) {   /* SPEC 7.5 */
        int fd = open(argv[3], O_RDONLY);
        if (fd < 0) { fprintf(stderr, "eta: %s: %s\n", argv[3], strerror(errno)); return 1; }
        xpc_object_t m = msg(ETA_XPC_UPDATE);
        xpc_dictionary_set_fd(m, ETA_XPC_P_FD, fd);
        close(fd);
        request(m);
        for (char last[64] = "";; usleep(300000)) {   /* stopping this command doesn't stop the update */
            char *j = sock_cmd("status"), *u = strstr(j, "\"update\":{"), st[16], pc[8], ver[40], e[200], line[64];
            if (!u) { fprintf(stderr, "eta: etad restarted; the receiver keeps its old version\n"); return 1; }
            field(u, "state", st, sizeof st);
            field(u, "percent", pc, sizeof pc);
            field(u, "version", ver, sizeof ver);
            field(u, "error", e, sizeof e);
            free(j);
            snprintf(line, sizeof line, strcmp(st, "sending") ? "%s" : "%s %s%%", st, pc);
            if (strcmp(line, last)) printf("%s\n", line), fflush(stdout);
            strcpy(last, line);
            if (!strcmp(st, "failed")) { fprintf(stderr, "eta: %s\n", e); return 1; }
            if (!strcmp(st, "done")) { printf("the receiver runs %s\n", ver); return 0; }
        }
    }
    if (!strcmp(cmd, "dither") && argc == 3) {
        char c[32];
        snprintf(c, sizeof c, "dither %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        printf("dither %s\n", argv[2]);
        return 0;
    }
    if (!strcmp(cmd, "crossfeed") && (argc == 3 || argc == 5)) {
        static const char *const KIND[][2] = { { "light", "9.5 700 280" }, { "medium", "6 700 280" }, { "strong", "4.5 700 280" }, { "mono", "0 0 0" } };   /* BAE's */
        char c[120];
        snprintf(c, sizeof c, argc == 3 ? "play feed %s" : "play feed %s %s %s", argv[2], argc == 5 ? argv[3] : "", argc == 5 ? argv[4] : "");
        for (int i = 0; i < 4; i++) if (argc == 3 && !strcmp(argv[2], KIND[i][0])) snprintf(c, sizeof c, "play feed %s", KIND[i][1]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        printf("crossfeed %s\n", c + 10);
        return 0;
    }
    if (!strcmp(cmd, "album-queue") && argc == 3) {
        char c[40];
        snprintf(c, sizeof c, "play album-queue %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        printf("%s\n", !strcmp(argv[2], "on") ? "long DSD songs that don't fit in memory load while they play" : "every song is loaded whole");
        return 0;
    }
    if (!strcmp(cmd, "autoswitch") && argc == 3) {   /* SPEC 11.5 */
        char c[32];
        snprintf(c, sizeof c, "autoswitch %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        printf("%s\n", !strcmp(argv[2], "on") ? "plays to another receiver by itself when yours is gone" : "stays with your receiver, also when it is gone");
        return 0;
    }
    if (!strcmp(cmd, "cycle") && argc == 3) {   /* SPEC 1.6 */
        char c[32];
        snprintf(c, sizeof c, "cycle %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        printf("send cycle %s us (a playing stream restarts at it)\n", argv[2]);
        return 0;
    }
    if (!strcmp(cmd, "ahead") && argc == 3) {   /* SPEC 10.4 */
        char c[32];
        snprintf(c, sizeof c, "ahead %s", argv[2]);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        printf("%s\n", !strcmp(argv[2], "on") ? "whole songs are sent ahead, if the receiver can store them" : "songs are sent as they play");
        return 0;
    }
    if (!strcmp(cmd, "pause") || !strcmp(cmd, "resume") || !strcmp(cmd, "next") || !strcmp(cmd, "prev") ||
        (!strcmp(cmd, "stop") && argc == 2)) {
        char c[32];
        snprintf(c, sizeof c, "play %s", cmd);
        char *j = sock_cmd(c);
        if (print_reply_error(j)) return 1;
        free(j);
        return 0;
    }
    if (!strcmp(cmd, "play") && argc >= 3 && argv[2][0] != '-') {   /* eta play <files or folders>... */
        static char *paths[200];
        int n = 0;
        for (int i = 2; i < argc; i++) gather(argv[i], paths, &n, 200);
        if (!n) { fprintf(stderr, "eta: no audio files (FLAC, ALAC, WAV, AIFF, CAF, DSF, DFF) in %s\n", argv[2]); return 1; }
        xpc_object_t m = msg(ETA_XPC_PLAY_START), files = xpc_array_create(NULL, 0);
        xpc_dictionary_set_string(m, ETA_XPC_P_SOURCE, "file");
        int ok = 0;
        for (int i = 0; i < n; i++) {   /* opened here, as you: etad runs as _eta and can't see your files */
            int fd = open(paths[i], O_RDONLY);
            if (fd < 0) { perror(paths[i]); continue; }
            const char *base = strrchr(paths[i], '/');
            xpc_object_t f = xpc_dictionary_create(NULL, NULL, 0);
            xpc_dictionary_set_fd(f, ETA_XPC_P_FD, fd);
            xpc_dictionary_set_string(f, ETA_XPC_P_NAME, base ? base + 1 : paths[i]);
            xpc_array_append_value(files, f);
            xpc_release(f);
            close(fd);
            ok++;
        }
        if (!ok) return 1;
        xpc_dictionary_set_value(m, ETA_XPC_P_FILES, files);
        request(m);
        printf("playing %d track%s; eta pause | next | prev | stop, eta status or eta-tui to watch\n", ok, ok == 1 ? "" : "s");
        return 0;
    }
    if (!strcmp(cmd, "play")) {
        if (argc == 3 && !strcmp(argv[2], "--stop")) {
            request(msg(ETA_XPC_PLAY_STOP));
            return 0;
        }
        xpc_object_t m = msg(ETA_XPC_PLAY_START);
        const char *file = NULL, *fmt = NULL;
        bool ts = false;
        for (int i = 2; i < argc; i += 2) {
            const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
            if (!v) usage();
            if (!strcmp(a, "--file")) file = v;
            else if (!strcmp(a, "--testsignal")) { ts = true; xpc_dictionary_set_uint64(m, ETA_XPC_P_SEED, strtoull(v, NULL, 0)); }
            else if (!strcmp(a, "--format")) fmt = v;
            else if (!strcmp(a, "--rate")) xpc_dictionary_set_uint64(m, ETA_XPC_P_RATE, strtoull(v, NULL, 10));
            else if (!strcmp(a, "--seconds")) xpc_dictionary_set_double(m, ETA_XPC_P_SECONDS, strtod(v, NULL));
            else usage();
        }
        if (!file == !ts) usage();
        if (file) {   /* opened here, as you: etad runs as _eta and can't see your files */
            int fd = open(file, O_RDONLY);
            if (fd < 0) { perror(file); return 1; }
            const char *base = strrchr(file, '/');
            xpc_dictionary_set_string(m, ETA_XPC_P_SOURCE, "file");
            xpc_dictionary_set_fd(m, ETA_XPC_P_FD, fd);
            xpc_dictionary_set_string(m, ETA_XPC_P_NAME, base ? base + 1 : file);
            close(fd);
        } else {
            if (!fmt) usage();
            xpc_dictionary_set_string(m, ETA_XPC_P_SOURCE, "testsignal");
            xpc_dictionary_set_string(m, ETA_XPC_P_FORMAT, fmt);
        }
        request(m);
        printf("playing; eta status to watch, eta stop to stop\n");
        return 0;
    }
    usage();
}
