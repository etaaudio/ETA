/* Text between UTF-8 (files, eta-send) and UTF-16 (Windows). SPDX-License-Identifier: MIT */
#ifndef UTIL_H
#define UTIL_H
#include <windows.h>
#include <stdbool.h>
#include <string.h>
#include <stdlib.h>
#include <wchar.h>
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
/* Is this song in this folder, or in a disc's folder there? ETA Meta writes / where Windows has \. */
static inline bool in_album_folder(const char *song, const char *folder)
{
    int down = 0;
    for (; *folder; song++, folder++) {
        bool cut = *folder == '/' || *folder == '\\';
        if (cut && !folder[1]) break;
        if (cut ? *song != '\\' && *song != '/' : (*song | 32) != (*folder | 32) || !*song) return false;
    }
    if (*song != '\\' && *song != '/') return false;
    for (song++; *song; song++) down += *song == '\\' || *song == '/';
    return down < 2;
}
/* A file of ETA Player's own: %LOCALAPPDATA%\ETA\<name>. out: LONG_PATH. */
static inline wchar_t *app_file(const wchar_t *name, wchar_t *out)
{
    const wchar_t *base = _wgetenv(L"LOCALAPPDATA");
    swprintf(out, LONG_PATH, L"%ls\\ETA", base ? base : L".");
    CreateDirectoryW(out, NULL);
    swprintf(out, LONG_PATH, L"%ls\\ETA\\%ls", base ? base : L".", name);
    return out;
}
#endif
