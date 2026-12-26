/* Text between UTF-8 (files, eta-send) and UTF-16 (Windows). SPDX-License-Identifier: MIT */
#ifndef UTIL_H
#define UTIL_H
#include <windows.h>
#include <string.h>
enum { LONG_PATH = 1024 };   /* the manifest asks for paths beyond MAX_PATH */
static inline wchar_t *wide(const char *s, wchar_t *out, size_t cap) { if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, out, (int)cap)) out[cap - 1] = 0; return out; }
static inline char *utf8(const wchar_t *s, char *out, size_t cap) { if (!WideCharToMultiByte(CP_UTF8, 0, s, -1, out, (int)cap, NULL, NULL)) out[cap - 1] = 0; return out; }
/* The extension in small letters, without its dot. */
static inline char *ext_of(const char *path, char *out, size_t cap)
{
    const char *d = strrchr(path, '.');
    size_t n = 0;
    if (d && !strpbrk(d, "\\/")) for (d++; *d && n + 1 < cap; d++) out[n++] = (char)(*d >= 'A' && *d <= 'Z' ? *d + 32 : *d);
    out[n] = 0;
    return out;
}
#endif
