/* JSON strings and the `interfaces` reply (docs/status-socket.md). SPDX-License-Identifier: MIT */
#include "etad.h"
#include <stdio.h>
#include <stdlib.h>

int json_str(char *out, size_t cap, const char *s, bool utf8)
{
    size_t n = 0;
    if (cap < 3) return -1;
    out[n++] = '"';
    for (; *s; s++) {
        unsigned char ch = (unsigned char)*s;
        char esc[8];
        size_t k;
        int u = 0;
        if (ch == '"' || ch == '\\') { esc[0] = '\\'; esc[1] = (char)ch; k = 2; }
        else if (ch < 0x20 || ch == 0x7f) k = (size_t)snprintf(esc, sizeof esc, "\\u%04x", ch);
        else if (ch >= 0x80 && (!utf8 || !(u = eta_utf8_len((const unsigned char *)s)))) { esc[0] = '?'; k = 1; }   /* invalid UTF-8 too */
        else if (ch >= 0x80) { memcpy(esc, s, (size_t)u); k = (size_t)u; s += u - 1; }
        else { esc[0] = (char)ch; k = 1; }
        if (n + k + 2 > cap) return -1;   /* room for the closing quote and NUL */
        for (size_t i = 0; i < k; i++) out[n++] = esc[i];
    }
    out[n++] = '"';
    out[n] = 0;
    return (int)n;
}

char *json_interfaces(const iface_info *f, int nf, const char *mode, int selected)
{
    size_t cap = 256 + (size_t)nf * 320, n = 0;
    char *o = malloc(cap), q[160];
    if (!o) return NULL;
#define PUT(...) do { int k_ = snprintf(o + n, cap - n, __VA_ARGS__); if (k_ < 0 || (size_t)k_ >= cap - n) { free(o); return NULL; } n += (size_t)k_; } while (0)
    if (json_str(q, sizeof q, mode, false) < 0) { free(o); return NULL; }
    PUT("{\"ok\":true,\"mode\":%s,\"interfaces\":[", q);
    for (int i = 0; i < nf; i++) {
        char nm[48], lb[160];
        if (json_str(nm, sizeof nm, f[i].name, false) < 0 || json_str(lb, sizeof lb, f[i].label, true) < 0) { free(o); return NULL; }
        PUT("%s{\"name\":%s,\"kind\":\"%s\",\"label\":%s,\"mtu\":%u,\"link\":%s,\"selected\":%s}", i ? "," : "", nm,
            f[i].wifi ? "wifi" : "ethernet", lb, f[i].mtu, f[i].link ? "true" : "false", i == selected ? "true" : "false");
    }
    PUT("]}\n");
#undef PUT
    return o;
}
