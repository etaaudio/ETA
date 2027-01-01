/* Runs the suggestions add-on: the one that came with ETA Player or the user's own, whichever is newer, and only if ETA signed it (addon/addon_check.h). It is `eta-suggest.exe radio`, gets its question on
 * stdin and answers on stdout, as mix.h says. tests/suggest_windows.sh. SPDX-License-Identifier: MIT */
#ifndef SUGGEST_RUN_H
#define SUGGEST_RUN_H
#include "../addon/addon_check.h"
#include "mix.h"

#define SUGGEST_EXE "eta-suggest.exe"
enum { SUGGEST_LONGEST = 4 << 20 };   /* bytes of an answer */

/* What it says to this question, to free; NULL: none came within ms, or too much. code: how it ended. Not on the window's thread. */
static inline char *suggest_talk(const wchar_t *exe, const char *question, size_t n, DWORD ms, DWORD *code)
{
    SECURITY_ATTRIBUTES mine = { sizeof mine, NULL, TRUE };
    HANDLE in = NULL, to = NULL, from = NULL, out = NULL, job = CreateJobObjectW(NULL, NULL);
    PROCESS_INFORMATION p = { 0 };
    wchar_t cmd[LONG_PATH + 20];
    ULONGLONG end = GetTickCount64() + ms;
    size_t got = 0, cap = 1 << 16;
    char *a = malloc(cap + 1);
    bool ok = false;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION ends = { .BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE };   /* with what it started, also if this player crashes */
    *code = (DWORD)-1;
    if (job) SetInformationJobObject(job, JobObjectExtendedLimitInformation, &ends, sizeof ends);
    if (a && job && CreatePipe(&in, &to, &mine, (DWORD)n + 1) && CreatePipe(&from, &out, &mine, 1 << 16) && SetHandleInformation(to, HANDLE_FLAG_INHERIT, 0) && SetHandleInformation(from, HANDLE_FLAG_INHERIT, 0)) {
        /* Only these two handles go to it, and none of theirs to another process that this player starts meanwhile is waited for: the end of the process is, not that of the pipe. */
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(NULL, 1, 0, &size);
        LPPROC_THREAD_ATTRIBUTE_LIST list = malloc(size);
        HANDLE theirs[] = { in, out };
        STARTUPINFOEXW s = { .StartupInfo = { .cb = sizeof s, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in, .hStdOutput = out, .hStdError = NULL }, .lpAttributeList = list };
        swprintf(cmd, LONG_PATH + 20, L"\"%ls\" radio", exe);
        if (list && InitializeProcThreadAttributeList(list, 1, 0, &size)) {
            if (UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, theirs, sizeof theirs, NULL, NULL))
                ok = CreateProcessW(exe, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL, &s.StartupInfo, &p);
            DeleteProcThreadAttributeList(list);
        }
        free(list);
    }
    if (in) CloseHandle(in);
    if (out) CloseHandle(out);
    if (ok) {
        AssignProcessToJobObject(job, p.hProcess);
        ResumeThread(p.hThread);
        DWORD k;
        for (size_t at = 0; at < n && WriteFile(to, question + at, (DWORD)(n - at), &k, NULL) && k; at += k) {}   /* the pipe has room for all of it: this never waits */
        CloseHandle(to); to = NULL;
        for (bool over = false;;) {
            DWORD there = 0;
            if (PeekNamedPipe(from, NULL, 0, NULL, &there, NULL) && there) {
                if (got + there > cap && !(got + there <= SUGGEST_LONGEST && (a = realloc(a, (cap = 2 * (got + there)) + 1)))) { ok = false; break; }
                if (!ReadFile(from, a + got, there, &k, NULL)) { ok = false; break; }
                got += k;
                continue;
            }
            if (over) break;   /* it ended, and all it said is read */
            if (GetTickCount64() >= end) { ok = false; break; }
            over = WaitForSingleObject(p.hProcess, 10) == WAIT_OBJECT_0;
        }
        if (ok) ok = GetExitCodeProcess(p.hProcess, code);
        CloseHandle(p.hThread); CloseHandle(p.hProcess);
    }
    if (to) CloseHandle(to);
    if (from) CloseHandle(from);
    if (job) CloseHandle(job);
    if (!ok) { free(a); return NULL; }
    a[got] = 0;
    return a;
}

/* Asks the one that goes first, or the other if that isn't there or isn't ETA's. by NULL: ETA. SUGGEST_OK: it answered, with code and *answer, to free. */
static inline suggest_says suggest_ask(const addon_folders *w, const addon_signer *by, const char *question, size_t n, DWORD ms, char **answer, DWORD *code)
{
    bool own = addon_own_first(w->own, w->bundled, SUGGEST_EXE, by);
    suggest_says says = SUGGEST_MISSING;
    for (int i = 0; i < 2; i++) {
        const char *folder = (i == 0) == own ? w->own : w->bundled;
        char p[PATH];
        wchar_t exe[LONG_PATH];
        FILE *f = NULL;
        const char *bad = addon_check(folder, SUGGEST_EXE, by, &f);
        if (!bad) {
            in_folder(folder, SUGGEST_EXE, p);
            wide(p, exe, LONG_PATH);
            for (wchar_t *c = exe; *c; c++) if (*c == L'/') *c = L'\\';
            *answer = suggest_talk(exe, question, n, ms, code);   /* f is still open: the one that runs is the one that was checked */
            fclose(f);
            return *answer ? SUGGEST_OK : SUGGEST_FAILED;
        }
        if (f) { fclose(f); says = SUGGEST_UNSIGNED; }   /* there, but not ETA's or not whole */
    }
    return says;
}
#endif
