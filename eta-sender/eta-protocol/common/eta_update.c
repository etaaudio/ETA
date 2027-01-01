/* SPDX-License-Identifier: MIT */
#include "eta_update.h"
#include "eta_proto.h"
#include "monocypher-ed25519.h"
#include "sha-256.h"
#include <string.h>

/* Where each field of the header starts (docs/update.md). */
enum { O_SYSTEM = 8, O_BOARD = 24, O_VERSION = 40, O_LENGTH = 72, O_SHA = 76, O_KEY = 108 };
_Static_assert(O_KEY + 8 == ETA_UPD_SIGNED && ETA_UPD_SIGNED + 64 == ETA_UPD_HDR, "header layout");

typedef struct { uint32_t n[4]; char word[ETA_UPD_VER]; } version;   /* word "": a release */

/* A number without leading zeros, at most 9 digits. Returns what follows it, or NULL. */
static const char *number(const char *s, uint32_t *n)
{
    int digits = 0;
    *n = 0;
    for (; *s >= '0' && *s <= '9'; s++) {
        if (++digits > 9 || (digits == 2 && *n == 0)) return NULL;
        *n = *n * 10 + (uint32_t)(*s - '0');
    }
    return digits ? s : NULL;
}

static int version_read(const char *s, version *v)
{
    memset(v, 0, sizeof *v);
    for (int i = 0; i < 3; i++) {
        if (i && *s++ != '.') return -1;
        if (!(s = number(s, &v->n[i]))) return -1;
    }
    if (!*s) return 0;
    if (*s++ != '-') return -1;
    size_t w = 0;
    for (; *s >= 'a' && *s <= 'z'; s++) {
        if (w == sizeof v->word - 1) return -1;
        v->word[w++] = *s;
    }
    if (!w || *s++ != '.' || !(s = number(s, &v->n[3])) || *s) return -1;
    return 0;
}

int eta_version_compare(const char *a, const char *b, int *order)
{
    version x, y;
    *order = 0;
    if (version_read(a, &x) || version_read(b, &y)) return -1;
    int d = 0;
    for (int i = 0; i < 3 && !d; i++) d = (x.n[i] > y.n[i]) - (x.n[i] < y.n[i]);
    if (!d && (!x.word[0] || !y.word[0])) d = !x.word[0] - !y.word[0];
    else if (!d) {
        d = strcmp(x.word, y.word);
        if (!d) d = (x.n[3] > y.n[3]) - (x.n[3] < y.n[3]);
    }
    *order = (d > 0) - (d < 0);
    return 0;
}

/* a-z, 0-9 and '-' inside: such a name is safe in a path, a log or JSON. */
static int name_ok(const char *s)
{
    if (!*s || *s == '-') return 0;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-')) return 0;
    return s[-1] != '-';
}

/* A NUL-padded field: it must end inside the field, with only zeros behind it. */
static int text(char *out, const uint8_t *in, size_t size)
{
    size_t n = 0;
    while (n < size && in[n]) n++;
    if (n == size) return -1;
    for (size_t i = n; i < size; i++) if (in[i]) return -1;
    memcpy(out, in, size);
    return 0;
}

static int form_ok(const eta_update *u)
{
    version v;
    return name_ok(u->system) && name_ok(u->board) && !version_read(u->version, &v) && u->length;
}

int eta_update_parse(const uint8_t *buf, size_t len, eta_update *u)
{
    memset(u, 0, sizeof *u);
    if (len != ETA_UPD_HDR || memcmp(buf, ETA_UPD_MAGIC, 8)) return -ETA_UPD_EHEADER;
    u->length = eta_get32(buf + O_LENGTH);
    memcpy(u->sha256, buf + O_SHA, sizeof u->sha256);
    memcpy(u->key_id, buf + O_KEY, sizeof u->key_id);
    if (text(u->system, buf + O_SYSTEM, sizeof u->system) || text(u->board, buf + O_BOARD, sizeof u->board) ||
        text(u->version, buf + O_VERSION, sizeof u->version) || !form_ok(u)) {
        memset(u, 0, sizeof *u);
        return -ETA_UPD_EHEADER;
    }
    return 0;
}

int eta_update_verify(const uint8_t *buf, size_t len, const uint8_t (*keys)[ETA_UPD_KEY], size_t nkeys, eta_update *u)
{
    static const uint8_t none[ETA_UPD_KEY];
    uint8_t h[ETA_UPD_HDR];
    memset(u, 0, sizeof *u);
    if (len != sizeof h) return -ETA_UPD_EHEADER;
    memcpy(h, buf, sizeof h);
    int r = eta_update_parse(h, sizeof h, u);
    if (r) return r;
    r = -ETA_UPD_EKEY;
    for (size_t i = 0; i < nkeys; i++) {
        if (!memcmp(keys[i], none, sizeof none) || memcmp(keys[i], u->key_id, sizeof u->key_id)) continue;
        if (!crypto_ed25519_check(h + ETA_UPD_SIGNED, keys[i], h, ETA_UPD_SIGNED)) return 0;
        r = -ETA_UPD_ESIGNATURE;
    }
    memset(u, 0, sizeof *u);
    return r;
}

int eta_update_allowed(const eta_update *u, const char *system, const char *board, const char *running, uint32_t max)
{
    int order;
    if (strcmp(u->system, system)) return -ETA_UPD_ESYSTEM;
    if (board && strcmp(u->board, board)) return -ETA_UPD_EBOARD;
    if (eta_version_compare(u->version, running, &order) || order <= 0) return -ETA_UPD_EOLDER;
    if (max && u->length > max) return -ETA_UPD_ESIZE;
    return 0;
}

int eta_update_data(const eta_update *u, const uint8_t *data, size_t len)
{
    uint8_t sum[32];
    if (len != u->length) return -ETA_UPD_EDATA;
    calc_sha_256(sum, data, len);
    return memcmp(sum, u->sha256, sizeof sum) ? -ETA_UPD_EDATA : 0;
}

int eta_system_parse(const uint8_t *val, size_t len, char system[ETA_UPD_NAME], char ver[ETA_UPD_VER])
{
    version v;
    memset(system, 0, ETA_UPD_NAME);
    memset(ver, 0, ETA_UPD_VER);
    const uint8_t *sp = len ? memchr(val, ' ', len) : NULL;
    if (!sp || memchr(val, 0, len)) return -1;
    size_t a = (size_t)(sp - val), b = len - a - 1;
    if (a >= ETA_UPD_NAME || b >= ETA_UPD_VER) return -1;
    memcpy(system, val, a);
    memcpy(ver, sp + 1, b);
    if (name_ok(system) && !version_read(ver, &v)) return 0;
    system[0] = ver[0] = 0;
    return -1;
}

int eta_update_write(uint8_t buf[ETA_UPD_HDR], const eta_update *u)
{
    if (!form_ok(u)) return -ETA_UPD_EHEADER;
    memset(buf, 0, ETA_UPD_HDR);
    memcpy(buf, ETA_UPD_MAGIC, 8);
    memcpy(buf + O_SYSTEM, u->system, strlen(u->system));
    memcpy(buf + O_BOARD, u->board, strlen(u->board));
    memcpy(buf + O_VERSION, u->version, strlen(u->version));
    eta_put32(buf + O_LENGTH, u->length);
    memcpy(buf + O_SHA, u->sha256, sizeof u->sha256);
    memcpy(buf + O_KEY, u->key_id, sizeof u->key_id);
    return 0;
}
