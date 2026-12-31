/* See json.h. SPDX-License-Identifier: MIT */
#include "json.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

const char *jfind(const char *j, const char *key)
{
    char k[64];
    snprintf(k, sizeof k, "\"%s\":", key);
    const char *p = j ? strstr(j, k) : NULL;
    return p ? p + strlen(k) : NULL;
}

const char *jend(const char *p)
{
    int depth = 0;
    bool str = false;
    for (; *p; p++) {
        if (str) {
            if (*p == '\\' && p[1]) p++;
            else if (*p == '"') { str = false; if (!depth) return p + 1; }
        } else if (*p == '"') str = true;
        else if (*p == '{' || *p == '[') depth++;
        else if (*p == '}' || *p == ']') { if (!depth) return p; if (!--depth) return p + 1; }
        else if (*p == ',' && !depth) return p;
    }
    return p;
}

double jnum(const char *j, const char *key)
{
    const char *p = jfind(j, key);
    return p && (*p == '-' || (*p >= '0' && *p <= '9')) ? strtod(p, NULL) : NAN;
}

double jnum_or(const char *j, const char *key, double otherwise) { double v = jnum(j, key); return isfinite(v) ? v : otherwise; }

bool jbool(const char *j, const char *key)
{
    const char *p = jfind(j, key);
    return p && !strncmp(p, "true", 4);
}

bool jnext(const char **p, const char *end, char *out, size_t cap)
{
    const char *b = strchr(*p, '{');
    if (!b || b >= end) return false;
    const char *e = jend(b);
    size_t n = (size_t)(e - b) < cap ? (size_t)(e - b) : cap - 1;
    memcpy(out, b, n);
    out[n] = 0;
    *p = e;
    return true;
}

static bool hex4(const char *p, unsigned *c)
{
    *c = 0;
    for (int i = 0; i < 4; i++) {
        int d = p[i] >= '0' && p[i] <= '9' ? p[i] - '0' : (p[i] | 32) >= 'a' && (p[i] | 32) <= 'f' ? (p[i] | 32) - 'a' + 10 : -1;
        if (d < 0) return false;
        *c = *c << 4 | (unsigned)d;
    }
    return true;
}
static char *utf8_put(char *o, unsigned c)
{
    if (c < 0x80) *o++ = (char)c;
    else if (c < 0x800) { *o++ = (char)(0xC0 | c >> 6); *o++ = (char)(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { *o++ = (char)(0xE0 | c >> 12); *o++ = (char)(0x80 | (c >> 6 & 0x3F)); *o++ = (char)(0x80 | (c & 0x3F)); }
    else { *o++ = (char)(0xF0 | c >> 18); *o++ = (char)(0x80 | (c >> 12 & 0x3F)); *o++ = (char)(0x80 | (c >> 6 & 0x3F)); *o++ = (char)(0x80 | (c & 0x3F)); }
    return o;
}
char *jtext(const char *j, const char *key)
{
    const char *p = jfind(j, key);
    if (!p || *p != '"') return NULL;
    char *out = malloc((size_t)(jend(p) - p) + 1), *o = out;   /* it only gets shorter */
    if (!out) return NULL;
    for (p++; *p && *p != '"'; p++) {
        if (*p != '\\') { *o++ = *p; continue; }
        unsigned c, low;
        if (*++p == 'u' && hex4(p + 1, &c)) {
            p += 4;
            if (c >= 0xD800 && c < 0xDC00 && p[1] == '\\' && p[2] == 'u' && hex4(p + 3, &low) && low >= 0xDC00 && low < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00); p += 6; }
            o = utf8_put(o, !c || (c >= 0xD800 && c < 0xE000) ? 0xFFFD : c);
        } else if (*p) *o++ = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'r' ? '\r' : *p == 'b' ? '\b' : *p == 'f' ? '\f' : *p;
        else break;
    }
    *o = 0;
    return out;
}

/* How many bytes the character here has; 0: it isn't UTF-8. */
static int utf8_len(const uint8_t *s)
{
    int n = *s < 0x80 ? 1 : *s >= 0xC2 && *s < 0xE0 ? 2 : (*s & 0xF0) == 0xE0 ? 3 : *s >= 0xF0 && *s < 0xF5 ? 4 : 0;
    for (int i = 1; i < n; i++) if ((s[i] & 0xC0) != 0x80) return 0;
    if ((*s == 0xE0 && s[1] < 0xA0) || (*s == 0xED && s[1] > 0x9F) || (*s == 0xF0 && s[1] < 0x90) || (*s == 0xF4 && s[1] > 0x8F)) return 0;
    return n;
}
char *jquote(const char *text)
{
    char *out = malloc(6 * strlen(text) + 3), *o = out;
    if (!out) abort();
    *o++ = '"';
    for (const uint8_t *s = (const uint8_t *)text; *s;) {
        int n = utf8_len(s);
        if (!n) { memcpy(o, "\xEF\xBF\xBD", 3); o += 3; s++; continue; }
        if (*s < 0x20) o += snprintf(o, 7, "\\u%04x", *s);   /* a Mac refuses sprintf */
        else { if (*s == '"' || *s == '\\') *o++ = '\\'; memcpy(o, s, (size_t)n); o += n; }
        s += n;
    }
    *o++ = '"'; *o = 0;
    return out;
}
void jput(FILE *f, const char *text) { char *q = jquote(text); fputs(q, f); free(q); }
