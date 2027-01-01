/* Checks common/eta_update against docs/update.md. SPDX-License-Identifier: MIT
 * Built and run by tests/run.sh. The keys are thrown away: made at random at each run.
 * With arguments it checks a file as a receiver on version 1.2.0 would: test_update <public key> <file> <system> <board> */
#define _CRT_RAND_S   /* Windows: rand_s */
#include "eta_update.h"
#include "eta_proto.h"
#include "monocypher-ed25519.h"
#include "sha-256.h"
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { DATA = 5000, FILE_LEN = ETA_UPD_HDR + DATA };
static uint8_t sec[3][64], pub[3][ETA_UPD_KEY];   /* 0 and 1 are on the card, 2 isn't */
static uint8_t file[FILE_LEN + 1];

static void rnd(void *p, size_t n)
{
#ifdef _WIN32
    for (size_t i = 0; i < n; i++) { unsigned v; assert(!rand_s(&v)); ((uint8_t *)p)[i] = (uint8_t)v; }
#else
    static FILE *f;
    if (!f) f = fopen("/dev/urandom", "rb");
    assert(f && fread(p, 1, n, f) == n);
#endif
}

static size_t unhex(const char *s, uint8_t *out)
{
    size_t n = 0;
    unsigned v;
    for (; sscanf(s, "%2x", &v) == 1; s += 2) out[n++] = (uint8_t)v;
    return n;
}

static void make(int key, const char *system, const char *board, const char *version)
{
    eta_update u = { .length = DATA };
    strcpy(u.system, system); strcpy(u.board, board); strcpy(u.version, version);
    rnd(file + ETA_UPD_HDR, DATA);
    calc_sha_256(u.sha256, file + ETA_UPD_HDR, DATA);
    memcpy(u.key_id, pub[key], sizeof u.key_id);
    assert(eta_update_write(file, &u) == 0);
    crypto_ed25519_sign(file + ETA_UPD_SIGNED, sec[key], file, ETA_UPD_SIGNED);
}

/* Everything a receiver does with a file, in its order. */
static int receive(const uint8_t *f, size_t len, const uint8_t (*keys)[ETA_UPD_KEY], size_t nkeys,
                   const char *system, const char *board, const char *running)
{
    eta_update u;
    int r = eta_update_verify(f, len < ETA_UPD_HDR ? len : ETA_UPD_HDR, keys, nkeys, &u);
    if (!r) r = eta_update_allowed(&u, system, board, running, 1 << 24);
    if (!r) r = eta_update_data(&u, f + ETA_UPD_HDR, len - ETA_UPD_HDR);
    return r;
}
static int pi(size_t len) { return receive(file, len, pub, 2, "beta-os", "pi4", "1.2.0"); }

/* Published answers, so that the libraries are not only checked against themselves. */
static void known_answers(void)
{
    uint8_t k[32], s[64], m = 0x72, h[32], want[32];
    unhex("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", k);   /* RFC 8032, 7.1, TEST 2 */
    unhex("92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
          "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00", s);
    assert(crypto_ed25519_check(s, k, &m, 1) == 0);
    m ^= 1;
    assert(crypto_ed25519_check(s, k, &m, 1) != 0);
    unhex("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", want);   /* FIPS 180, "abc" */
    calc_sha_256(h, "abc", 3);
    assert(!memcmp(h, want, 32));
    printf("ok   published test vectors: Ed25519 and SHA-256\n");
}

static void files(void)
{
    eta_update u;
    make(0, "beta-os", "pi4", "1.3.0");
    assert(pi(FILE_LEN) == 0);
    assert(eta_update_parse(file, ETA_UPD_HDR, &u) == 0);
    assert(!strcmp(u.system, "beta-os") && !strcmp(u.board, "pi4") && !strcmp(u.version, "1.3.0") && u.length == DATA);
    assert(receive(file, FILE_LEN, pub, 2, "lyte-os", "pi4", "1.2.0") == -ETA_UPD_ESYSTEM);
    assert(receive(file, FILE_LEN, pub, 2, "beta-os", "pi5", "1.2.0") == -ETA_UPD_EBOARD);
    assert(receive(file, FILE_LEN, pub, 2, "beta-os", "pi4", "1.3.0") == -ETA_UPD_EOLDER);
    assert(receive(file, FILE_LEN, pub, 2, "beta-os", "pi4", "1.3.1-beta.1") == -ETA_UPD_EOLDER);
    assert(receive(file, FILE_LEN, pub, 2, "beta-os", "pi4", "1.3.0-beta.10") == 0);
    assert(receive(file, FILE_LEN, pub, 2, "beta-os", "pi4", "?") == -ETA_UPD_EOLDER);   /* can't tell: no */
    assert(eta_update_allowed(&u, "beta-os", "pi4", "1.2.0", DATA) == 0);
    assert(eta_update_allowed(&u, "beta-os", "pi4", "1.2.0", DATA - 1) == -ETA_UPD_ESIZE);
    assert(eta_update_allowed(&u, "beta-os", NULL, "1.2.0", 0) == 0);
    printf("ok   the right file; wrong system or board; older, same, newer; too large\n");

    for (size_t n = 0; n < FILE_LEN; n++) assert(pi(n) == (n < ETA_UPD_HDR ? -ETA_UPD_EHEADER : -ETA_UPD_EDATA));
    assert(pi(FILE_LEN + 1) == -ETA_UPD_EDATA);
    assert(eta_update_parse(file, ETA_UPD_HDR + 1, &u) == -ETA_UPD_EHEADER);
    file[FILE_LEN - 1] ^= 1; assert(pi(FILE_LEN) == -ETA_UPD_EDATA); file[FILE_LEN - 1] ^= 1;
    printf("ok   shortened to every length, lengthened, damaged data\n");

    int seen[ETA_UPD_EWRITE + 1] = { 0 };
    for (int i = 0; i < ETA_UPD_HDR * 8; i++) {
        file[i / 8] ^= (uint8_t)(1 << i % 8);
        int r = eta_update_verify(file, ETA_UPD_HDR, pub, 2, &u);
        assert(r < 0 && r >= -ETA_UPD_ESIGNATURE && !u.length && !u.system[0]);
        if (i / 8 >= ETA_UPD_SIGNED) assert(r == -ETA_UPD_ESIGNATURE);
        seen[-r]++;
        file[i / 8] ^= (uint8_t)(1 << i % 8);
    }
    assert(pi(FILE_LEN) == 0);
    printf("ok   every bit of the header flipped, all refused: %d by form, %d by key, %d by signature\n",
           seen[ETA_UPD_EHEADER], seen[ETA_UPD_EKEY], seen[ETA_UPD_ESIGNATURE]);
}

static void keys(void)
{
    eta_update u;
    make(1, "beta-os", "pi4", "1.3.0-beta.1");
    assert(pi(FILE_LEN) == 0);
    assert(receive(file, FILE_LEN, pub, 1, "beta-os", "pi4", "1.2.0") == -ETA_UPD_EKEY);
    assert(receive(file, FILE_LEN, pub, 0, "beta-os", "pi4", "1.2.0") == -ETA_UPD_EKEY);
    make(2, "beta-os", "pi4", "1.3.0");
    assert(pi(FILE_LEN) == -ETA_UPD_EKEY);
    /* An unknown key that claims to be a known one. */
    memcpy(file + 108, pub[0], 8);
    crypto_ed25519_sign(file + ETA_UPD_SIGNED, sec[2], file, ETA_UPD_SIGNED);
    assert(pi(FILE_LEN) == -ETA_UPD_ESIGNATURE);
    /* Two keys that start with the same 8 bytes: the right one is found. */
    uint8_t twins[2][ETA_UPD_KEY];
    memcpy(twins[0], pub[2], 32); twins[0][31] ^= 1;
    memcpy(twins[1], pub[2], 32);
    make(2, "beta-os", "pi4", "1.3.0");
    assert(eta_update_verify(file, ETA_UPD_HDR, twins, 2, &u) == 0);
    printf("ok   the second key; an unknown key, also under a known one's name\n");

    /* The same signature with the group order added to its second half: some libraries accept that. */
    uint8_t order[32];
    unhex("edd3f55c1a631258d69cf7a2def9de1400000000000000000000000000000010", order);
    make(0, "beta-os", "pi4", "1.3.0");
    unsigned carry = 0;
    for (int i = 0; i < 32; i++) {
        carry += file[ETA_UPD_SIGNED + 32 + i] + (unsigned)order[i];
        file[ETA_UPD_SIGNED + 32 + i] = (uint8_t)carry;
        carry >>= 8;
    }
    assert(pi(FILE_LEN) == -ETA_UPD_ESIGNATURE);

    /* An all-zero key is a point of small order: the library's check doesn't refuse it, and anyone can forge for it. */
    static const uint8_t zero[1][ETA_UPD_KEY];
    int forged = 0;
    make(0, "beta-os", "pi4", "1.3.0");
    memset(file + 108, 0, 8);
    memset(file + ETA_UPD_SIGNED, 0, 64);
    file[ETA_UPD_SIGNED] = 1;                      /* R = the neutral point, S = 0 */
    for (uint32_t i = 1; i <= 100; i++) {
        eta_put32(file + 72, i);
        forged += !crypto_ed25519_check(file + ETA_UPD_SIGNED, zero[0], file, ETA_UPD_SIGNED);
        assert(eta_update_verify(file, ETA_UPD_HDR, zero, 1, &u) == -ETA_UPD_EKEY);
    }
    assert(forged > 0);
    printf("ok   a changed copy of a right signature; forgeries for an empty key slot (%d of 100 would pass)\n", forged);
}

static void versions(void)
{
    static const char *up[] = { "0.0.0", "0.0.1", "0.9.0", "0.10.0", "1.2.0-alpha.7", "1.2.0-beta.0", "1.2.0-beta.9", "1.2.0-beta.10",
                                "1.2.0-rc.1", "1.2.0", "1.2.1-beta.1", "1.2.1", "1.3.0-beta.1", "1.3.0", "1.10.0", "2.0.0", "999999999.0.0" };
    enum { N = sizeof up / sizeof *up };
    int o;
    for (int i = 0; i < N; i++)
        for (int j = 0; j < N; j++) assert(eta_version_compare(up[i], up[j], &o) == 0 && o == (i > j) - (i < j));
    static const char *bad[] = { "", "1", "1.2", "1.2.", ".1.2", "1..2", "1.2.3.4", "v1.2.3", " 1.2.3", "1.2.3 ", "1.2.3\n", "01.2.3", "1.02.3", "1.2.00",
                                 "+1.2.3", "-1.2.3", "1.2.-3", "1.2.3-", "1.2.3-beta", "1.2.3-beta.", "1.2.3-beta.01", "1.2.3-beta.1.2", "1.2.3-.1",
                                 "1.2.3-Beta.1", "1.2.3-red-beta", "1.2.3-1", "1.2.3+build", "1000000000.0.0", "4294967296.0.0",
                                 "1.2.18446744073709551617", "1.2.3-beta.4294967297", "0x1.2.3",
                                 "1.2.3-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.1" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        assert(eta_version_compare(bad[i], "1.0.0", &o) == -1 && o == 0);
        assert(eta_version_compare("1.0.0", bad[i], &o) == -1 && o == 0);
    }
    printf("ok   versions: every pair of %d in order, %zu malformed ones refused\n", N, sizeof bad / sizeof *bad);
}

static int sys(const char *s, size_t n)
{
    char a[ETA_UPD_NAME], v[ETA_UPD_VER];
    int r = eta_system_parse((const uint8_t *)s, n, a, v);
    assert(r ? !a[0] && !v[0] : !strcmp(a, "beta-os") && !strcmp(v, "1.3.0-beta.1"));
    return r;
}

static void caps(void)
{
    assert(sys("beta-os 1.3.0-beta.1", 20) == 0 && sys("beta-os 1.3.0-beta.1XYZ", 20) == 0);
    assert(sys("beta-os 1.3.0\0", 14) && sys("beta-os", 7) && sys("beta-os ", 8) && sys(" 1.3.0", 6) && sys("", 0) && sys(NULL, 0));
    assert(sys("beta-os  1.3.0", 14) && sys("Beta-OS 1.3.0", 13) && sys("../beta 1.3.0", 13) && sys("a-name-of-16-chr 1.3.0", 22));
    printf("ok   SYSTEM in CAPS\n");
}

/* Texts that a signed header may never have, and random bytes, raw and behind a right magic. */
static void hostile(void)
{
    eta_update u, z = { .length = 1, .version = "1.0.0" };
    uint8_t h[ETA_UPD_HDR];
    static const char *bad[] = { "", "-a", "a-", "A", "a b", "../a", "a\"", "a\n", "\xc3\xa9" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        strcpy(z.system, "a"); strcpy(z.board, bad[i]);
        assert(eta_update_write(h, &z) < 0);
        strcpy(z.board, "a"); strcpy(z.system, bad[i]);
        assert(eta_update_write(h, &z) < 0);
    }
    make(0, "beta-os", "pi4", "1.3.0");
    memcpy(h, file, sizeof h);
    memset(h + 8, 'a', 16); assert(eta_update_parse(h, sizeof h, &u) == -ETA_UPD_EHEADER);   /* no NUL */
    memcpy(h, file, sizeof h);
    h[23] = 'x'; assert(eta_update_parse(h, sizeof h, &u) == -ETA_UPD_EHEADER);              /* something behind it */
    memcpy(h, file, sizeof h);
    memset(h + 72, 0, 4); assert(eta_update_parse(h, sizeof h, &u) == -ETA_UPD_EHEADER);     /* no system file */

    for (int i = 0; i < 200000; i++) {
        size_t n = (size_t)i % (ETA_UPD_HDR + 1);
        uint8_t *p = malloc(n ? n : 1);            /* its own block: a read past n is caught */
        char a[ETA_UPD_NAME], v[ETA_UPD_VER];
        assert(p);
        rnd(p, n);
        assert(eta_update_verify(p, n, pub, 2, &u) < 0);
        assert(eta_system_parse(p, n, a, v) < 0);
        free(p);
    }
    for (int i = 0; i < 200000; i++) {             /* a right header with 1 to 8 random bytes in it */
        uint8_t r[17];
        rnd(r, sizeof r);
        memcpy(h, file, sizeof h);
        for (int k = 0; k <= r[16] % 8; k++) h[r[k] % ETA_UPD_HDR] = r[8 + k];
        if (memcmp(h, file, sizeof h)) assert(eta_update_verify(h, sizeof h, pub, 2, &u) < 0);
    }
    printf("ok   bad names, unterminated text, 400,000 random headers\n");
}

int main(int argc, char **argv)
{
    if (argc == 5) {
        static uint8_t big[1 << 22];
        uint8_t k[1][ETA_UPD_KEY];
        FILE *f = fopen(argv[2], "rb");
        assert(f && strlen(argv[1]) == 64 && unhex(argv[1], k[0]) == 32);
        size_t n = fread(big, 1, sizeof big, f);
        fclose(f);
        int r = receive(big, n, k, 1, argv[3], argv[4], "1.2.0");
        printf("%d\n", -r);
        return r != 0;
    }
    for (int i = 0; i < 3; i++) {
        uint8_t seed[32];
        rnd(seed, sizeof seed);
        crypto_ed25519_key_pair(sec[i], pub[i], seed);
    }
    known_answers();
    files();
    keys();
    versions();
    caps();
    hostile();
    printf("all passed\n");
    return 0;
}
