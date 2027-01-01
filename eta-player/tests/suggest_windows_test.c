// SPDX-License-Identifier: MIT
/* How ETA Player on Windows finds and runs the suggestions add-on (windows/suggest_run.h). tests/suggest_windows.sh builds it, twice: with -DSTANDIN it is the add-on, and does what the question's seed says. */
#ifdef STANDIN
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#ifndef NAME
#define NAME "?"
#endif
int main(int argc, char **argv)
{
    static char q[1 << 21];
    _setmode(_fileno(stdin), _O_BINARY); _setmode(_fileno(stdout), _O_BINARY);
    if (argc != 2 || strcmp(argv[1], "radio")) return 9;
    size_t n = fread(q, 1, sizeof q - 1, stdin);
    if (strstr(q, "\"seed\":\"length\"")) { printf("%u", (unsigned)n); return 0; }
    if (strstr(q, "\"seed\":\"hang\"")) { STARTUPINFOA s = { .cb = sizeof s }; PROCESS_INFORMATION p; char c[] = "ping -n 60 127.0.0.1"; CreateProcessA(NULL, c, NULL, NULL, TRUE, 0, NULL, NULL, &s, &p); printf("half"); fflush(stdout); Sleep(60000); }
    if (strstr(q, "\"seed\":\"much\"")) for (;;) puts("0123456789012345678901234567890123456789");
    if (strstr(q, "\"seed\":\"long\"")) { for (int i = 0; i < 100000; i++) printf("0123456789"); return 0; }
    if (strstr(q, "\"seed\":\"four\"")) return 4;
    if (strstr(q, "\"seed\":\"crash\"")) { SetErrorMode(SEM_NOGPFAULTERRORBOX); TerminateProcess(GetCurrentProcess(), 0xC0000005); }
    printf(NAME);
    return 0;
}
#else
#include "../windows/suggest_run.h"
static const char *ask(const addon_signer *by, const char *seed, DWORD ms, DWORD *code)   /* what came of it: its answer, or a word */
{
    static char *a;
    static const char *const SAYS[] = { "", "missing", "unsigned", "", "", "", "failed" };
    char q[200];
    addon_folders w = addon_where("eta-suggest");
    free(a); a = NULL;
    snprintf(q, sizeof q, "{\"seed\":\"%s\"}", seed);
    suggest_says s = suggest_ask(&w, by, q, strlen(q), ms, &a, code);
    return s == SUGGEST_OK ? a : SAYS[s];
}
static int bad;
static void check(bool ok, const char *what) { printf("%s suggestions add-on: %s\n", ok ? "ok  " : "FAIL", what); bad += !ok; }
int main(int argc, char **argv)   /* <the certificate's SHA-256, hex> <what is to answer> <what this is>, or <..> run */
{
    addon_signer by = { { 0 }, NULL };
    DWORD code = 0;
    if (argc < 3 || !getenv("ETA_TEST_HOME") || _putenv_s("LOCALAPPDATA", getenv("ETA_TEST_HOME"))) return 2;
    for (int i = 0; i < 32; i++) { unsigned x; if (sscanf(argv[1] + 2 * i, "%2x", &x) != 1) return 2; by.sha256[i] = (uint8_t)x; }
    if (argc == 4) {
        const char *says = ask(&by, "name", 10000, &code);
        check(!strcmp(says, argv[2]), argv[3]);
        if (bad) printf("     %s\n", says);
        return bad;
    }
    ULONGLONG t = GetTickCount64();
    check(!strcmp(ask(&by, "hang", 700, &code), "failed") && GetTickCount64() - t < 4000, "one that hangs, and what it started, is ended in time");
    t = GetTickCount64();
    check(!strcmp(ask(&by, "much", 20000, &code), "failed") && GetTickCount64() - t < 15000, "one that never stops talking, too");
    check(strlen(ask(&by, "long", 20000, &code)) == 1000000, "a long answer comes whole");
    check(!strcmp(ask(&by, "four", 10000, &code), "") && code == 4, "nothing to play has its number");
    check(!strcmp(ask(&by, "crash", 10000, &code), "") && code == 0xC0000005, "a crash, too");
    size_t n = 700000;
    char *q = malloc(n + 1), *a = NULL;
    memset(q, ' ', n); q[n] = 0; memcpy(q, "{\"seed\":\"length\"", 16);
    addon_folders w = addon_where("eta-suggest");
    check(suggest_ask(&w, &by, q, n, 10000, &a, &code) == SUGGEST_OK && !strcmp(a, "700000"), "a long question arrives whole");
    free(a);
    check(suggest_ask(&w, NULL, q, n, 10000, &a, &code) == SUGGEST_UNSIGNED, "the test's own certificate isn't ETA's");
    free(q);
    return bad;
}
#endif
