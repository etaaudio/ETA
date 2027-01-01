/* as-user <command>: runs it without an administrator's rights and ends with its exit code (99: it couldn't).
 * For tests/windows.sh. SPDX-License-Identifier: MIT */
#include <windows.h>
#include <winsafer.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    char cmd[2000] = "";
    for (int i = 1; i < argc; i++) { strncat(cmd, argv[i], sizeof cmd - strlen(cmd) - 2); strcat(cmd, " "); }
    SAFER_LEVEL_HANDLE level;
    HANDLE token;
    STARTUPINFOA si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = GetStdHandle(STD_INPUT_HANDLE),
                        .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE) };
    PROCESS_INFORMATION pi;
    DWORD code = 99;
    if (!SaferCreateLevel(SAFER_SCOPEID_USER, SAFER_LEVELID_NORMALUSER, SAFER_LEVEL_OPEN, &level, NULL) || !SaferComputeTokenFromLevel(level, NULL, &token, 0, NULL) ||
        !CreateProcessAsUserA(token, NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) { printf("as-user: can't start %s(%lu)\n", cmd, GetLastError()); return 99; }
    if (WaitForSingleObject(pi.hProcess, 30000)) TerminateProcess(pi.hProcess, 99);
    GetExitCodeProcess(pi.hProcess, &code);
    return (int)code;
}
