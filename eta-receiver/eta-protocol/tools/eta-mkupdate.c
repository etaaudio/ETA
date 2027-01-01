/* eta-mkupdate: makes a signed update file from a system file (docs/update.md). SPDX-License-Identifier: MIT
 *
 *   eta-mkupdate --system beta-os --board pi4 --version 1.3.0 --previous 1.2.4 [--key-fd N] <system file> <new .update file>
 *   eta-mkupdate --public [--key-fd N]        prints the public key, for the receivers' list
 *
 * --previous is the version published before this one. A version that isn't newer, another first number or a second number more than
 * one higher is refused: a version far too high would lock every receiver out of later updates. --any-version instead says it is meant.
 *
 * The private key is 32 random bytes as 64 hex digits, in the environment variable ETA_UPDATE_KEY or, better
 * (other programs of the same user can read an environment), from the file descriptor N. It is never an
 * argument and never printed.
 *
 * Build: cc -std=c11 -I common -I third_party/monocypher -I third_party/sha-2 common/eta_update.c
 *        third_party/monocypher/monocypher.c third_party/monocypher/monocypher-ed25519.c
 *        third_party/sha-2/sha-256.c tools/eta-mkupdate.c -o eta-mkupdate */
#define _POSIX_C_SOURCE 200809L
#include "eta_update.h"
#include "monocypher-ed25519.h"
#include "sha-256.h"
#include <errno.h>
#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static FILE *out;
static const char *path;
static uint8_t secret[64];

static void die(const char *why)
{
    crypto_wipe(secret, sizeof secret);
    fprintf(stderr, "eta-mkupdate: %s\n", why);
    if (out) { fclose(out); remove(path); }   /* never leave a partial file */
    exit(1);
}

static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static void read_key(int fd, uint8_t public[ETA_UPD_KEY])
{
    char s[66] = { 0 };   /* 64 digits and a line end; one byte more is too long */
    size_t n = 0;
    if (fd >= 0) {
        ssize_t r;
        while (n < sizeof s && (r = read(fd, s + n, sizeof s - n)) != 0) {
            if (r > 0) n += (size_t)r;
            else if (errno != EINTR) die("can't read the key's file descriptor");
        }
    } else {
        char *e = getenv("ETA_UPDATE_KEY");
        if (!e) die("no key: set ETA_UPDATE_KEY or use --key-fd");
        n = strlen(e);
        if (n <= sizeof s) memcpy(s, e, n);
        crypto_wipe(e, n);
    }
    if (n == 65 && s[64] == '\n') n = 64;
    uint8_t seed[32];
    int bad = n != 64;
    for (int i = 0; i < 32 && !bad; i++) {
        int a = hex(s[2 * i]), b = hex(s[2 * i + 1]);
        bad = a < 0 || b < 0;
        seed[i] = (uint8_t)(a * 16 + b);
    }
    crypto_wipe(s, sizeof s);
    if (bad) { crypto_wipe(seed, sizeof seed); die("the key isn't 64 hex digits"); }
    crypto_ed25519_key_pair(secret, public, seed);   /* wipes seed */
}

static void check_step(const char *was, const char *now)
{
    int order;
    unsigned a[2], b[2];
    if (eta_version_compare(now, was, &order)) die("a version isn't like 1.3.0 or 1.3.0-beta.1");
    if (order <= 0) die("the version isn't newer than the previous one");
    if (sscanf(was, "%u.%u", a, a + 1) != 2 || sscanf(now, "%u.%u", b, b + 1) != 2 || a[0] != b[0] || b[1] > a[1] + 1)
        die("the version jumps too far from the previous one; if that is meant: --any-version");
}

static void field(char *to, size_t size, const char *s)
{
    if (!s || strlen(s) >= size) die("--system, --board (at most 15 characters) and --version (at most 31) are needed");
    memcpy(to, s, strlen(s));
}

int main(int argc, char **argv)
{
    static const struct option opts[] = { { "system", 1, 0, 's' }, { "board", 1, 0, 'b' }, { "version", 1, 0, 'v' },
                                          { "key-fd", 1, 0, 'k' }, { "previous", 1, 0, 'l' }, { "any-version", 0, 0, 'a' }, { "public", 0, 0, 'p' }, { 0, 0, 0, 0 } };
    const char *system = NULL, *board = NULL, *version = NULL, *previous = NULL;
    int any = 0, fd = -1, public_only = 0, c;
    while ((c = getopt_long(argc, argv, "", opts, NULL)) != -1) {
        if (c == 's') system = optarg;
        else if (c == 'b') board = optarg;
        else if (c == 'v') version = optarg;
        else if (c == 'l') previous = optarg;
        else if (c == 'a') any = 1;
        else if (c == 'p') public_only = 1;
        else if (c == 'k') {
            char *end;
            long n = strtol(optarg, &end, 10);
            if (end == optarg || *end || n < 0 || n > 1023) die("--key-fd needs a number");
            fd = (int)n;
        } else die("see the top of tools/eta-mkupdate.c for how to use it");
    }

    uint8_t public[1][ETA_UPD_KEY];
    if (public_only) {
        if (argc != optind) die("--public takes no files");
        read_key(fd, public[0]);
        crypto_wipe(secret, sizeof secret);
        for (int i = 0; i < ETA_UPD_KEY; i++) printf("%02x", public[0][i]);
        return printf("\n") < 0 || fflush(stdout);
    }
    if (argc - optind != 2) die("needs a system file and the name of the new update file");

    eta_update u = { 0 }, back;
    field(u.system, sizeof u.system, system);
    field(u.board, sizeof u.board, board);
    field(u.version, sizeof u.version, version);
    if (!previous == !any) die("--previous <version>, or --any-version, is needed");
    if (previous) check_step(previous, u.version);
    read_key(fd, public[0]);
    memcpy(u.key_id, public[0], sizeof u.key_id);

    FILE *in = fopen(argv[optind], "rb");
    if (!in) die("can't open the system file");
    path = argv[optind + 1];
    if (!(out = fopen(path, "wbx"))) die("can't make the update file, or it is already there");

    /* An empty header first: a file cut short here is never taken for an update. */
    static uint8_t buf[65536];
    uint8_t head[ETA_UPD_HDR] = { 0 };
    struct Sha_256 sha;
    uint64_t length = 0;
    size_t n;
    sha_256_init(&sha, u.sha256);
    if (fwrite(head, 1, sizeof head, out) != sizeof head) die("can't write the update file");
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if ((length += n) > UINT32_MAX) die("the system file is too large");
        sha_256_write(&sha, buf, n);
        if (fwrite(buf, 1, n, out) != n) die("can't write the update file");
    }
    if (ferror(in)) die("can't read the system file");
    sha_256_close(&sha);
    u.length = (uint32_t)length;
    if (eta_update_write(head, &u)) die("system or board isn't a-z, 0-9 and '-', the version isn't like 1.3.0 or 1.3.0-beta.1, or the system file is empty");
    crypto_ed25519_sign(head + ETA_UPD_SIGNED, secret, head, ETA_UPD_SIGNED);
    crypto_wipe(secret, sizeof secret);
    if (eta_update_verify(head, sizeof head, public, 1, &back)) die("the new signature doesn't check");
    if (fseek(out, 0, SEEK_SET) || fwrite(head, 1, sizeof head, out) != sizeof head) die("can't write the update file");
    fclose(in);
    n = (size_t)fclose(out);
    out = NULL;
    if (n) { remove(path); die("can't write the update file"); }
    return 0;
}
