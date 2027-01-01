/* See engine.h. SPDX-License-Identifier: MIT */
#include "engine.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

enum { LINE = 65536, FIELDS = 16, PICTURE = 32 << 20 };
struct engine { HANDLE to, from, thread, process; engine_hears *hears; void *with; char b[65536]; DWORD at, n; };

static bool next(engine *e, char *c)
{
    if (e->at == e->n) { e->at = 0; if (!ReadFile(e->from, e->b, sizeof e->b, &e->n, NULL) || !e->n) { e->n = 0; return false; } }
    *c = e->b[e->at++];
    return true;
}
static DWORD WINAPI listen_to(void *p)
{
    engine *e = p;
    char *l = malloc(LINE), c;
    size_t n = 0;
    while (l && next(e, &c)) {
        if (c != '\n') { if (n == LINE - 1) break; l[n++] = c; continue; }
        char *f[FIELDS], *o = l, *start = l;
        int k = 0;
        l[n] = 0;
        for (char *s = l;; s++) {   /* undo \t, \n, \r and \\ in place; a real tab ends a field */
            if (*s == '\t' || !*s) { bool end = !*s; *o++ = 0; if (k < FIELDS) f[k++] = start; start = o; if (end) break; }
            else if (*s == '\\' && s[1]) { s++; *o++ = *s == 't' ? '\t' : *s == 'n' ? '\n' : *s == 'r' ? '\r' : *s; }
            else *o++ = *s;
        }
        n = 0;
        size_t size = 0;
        uint8_t *body = NULL;
        if ((!strcmp(f[0], "found") && k > 3) || (!strcmp(f[0], "option") && k > 6)) {   /* more fields may follow the size */
            size = strtoul(f[f[0][0] == 'f' ? 3 : 6], NULL, 10);
            if (!size || size > PICTURE || !(body = malloc(size))) break;
            size_t i = 0;
            while (i < size && next(e, &c)) body[i++] = (uint8_t)c;
            if (i < size || !next(e, &c)) { free(body); break; }   /* and the end of the line */
        }
        e->hears(e->with, f, k, body, size);
        free(body);
    }
    free(l);
    e->hears(e->with, NULL, 0, NULL, 0);
    return 0;
}
engine *engine_start(const wchar_t *exe, engine_hears *hears, void *with)
{
    SECURITY_ATTRIBUTES on = { sizeof on, NULL, TRUE };
    HANDLE in = NULL, out = NULL, nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &on, OPEN_EXISTING, 0, NULL);
    STARTUPINFOEXW s = { .StartupInfo = { .cb = sizeof s, .dwFlags = STARTF_USESTDHANDLES } };
    PROCESS_INFORMATION p = { 0 };
    wchar_t cmd[] = L"eta-meta player";
    SIZE_T size = 0;
    bool ok = false;
    engine *e = calloc(1, sizeof *e);
    if (!e) { if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul); return NULL; }
    e->hears = hears; e->with = with;
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    s.lpAttributeList = calloc(1, size);
    if (nul != INVALID_HANDLE_VALUE && s.lpAttributeList && CreatePipe(&in, &e->to, &on, 0) && CreatePipe(&e->from, &out, &on, 1 << 16)
        && SetHandleInformation(e->to, HANDLE_FLAG_INHERIT, 0) && SetHandleInformation(e->from, HANDLE_FLAG_INHERIT, 0) && InitializeProcThreadAttributeList(s.lpAttributeList, 1, 0, &size)) {
        HANDLE only[] = { in, out, nul };   /* none of the player's other files */
        s.StartupInfo.hStdInput = in; s.StartupInfo.hStdOutput = out; s.StartupInfo.hStdError = nul;
        ok = UpdateProcThreadAttribute(s.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, only, sizeof only, NULL, NULL)
             && CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &s.StartupInfo, &p);
        DeleteProcThreadAttributeList(s.lpAttributeList);
    }
    free(s.lpAttributeList);
    if (in) CloseHandle(in);
    if (out) CloseHandle(out);   /* else its end would never be heard */
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (ok) { CloseHandle(p.hThread); e->process = p.hProcess; e->thread = CreateThread(NULL, 0, listen_to, e, 0, NULL); }
    if (!e->thread) { HANDLE h = engine_end(e); if (h) CloseHandle(h); return NULL; }
    return e;
}
bool engine_send(engine *e, ...)
{
    char l[1 << 17];
    size_t n = 0;
    va_list a;
    const char *f;
    DWORD k;
    va_start(a, e);
    for (bool first = true; (f = va_arg(a, const char *)); first = false) {
        if (n < sizeof l && !first) l[n++] = '\t';
        for (; *f && n < sizeof l - 3; f++) {
            char is = *f == '\t' ? 't' : *f == '\n' ? 'n' : *f == '\r' ? 'r' : *f == '\\' ? '\\' : 0;
            if (is) { l[n++] = '\\'; l[n++] = is; } else l[n++] = *f;
        }
        if (*f) { va_end(a); return false; }
    }
    va_end(a);
    l[n++] = '\n';
    bool ok = WriteFile(e->to, l, (DWORD)n, &k, NULL) && k == n;   /* in one piece, so any thread may send */
    SecureZeroMemory(l, n);   /* it may have been a key */
    return ok;
}
void *engine_end(engine *e)
{
    if (!e) return NULL;
    if (e->to) CloseHandle(e->to);   /* it stops then, and ends by itself; it isn't killed, as it may be moving a file */
    if (e->thread) { while (WaitForSingleObject(e->thread, 50) == WAIT_TIMEOUT) CancelSynchronousIo(e->thread); CloseHandle(e->thread); }
    if (e->from) CloseHandle(e->from);
    HANDLE p = e->process;
    free(e);
    return p;
}
