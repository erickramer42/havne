/* Runs a program with Windows hard-error and crash dialogs suppressed, so a
 * load failure (0xc0000142, missing DLL) ends the program with its exit code.
 * Usage: noerrdlg.exe <program> [args...]
 * Build: bash Testing/tools/build.sh  (cl /nologo /O2 /W4 noerrdlg.c /Fe:noerrdlg.exe)
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Appends one argument quoted by the MSVC argv rules */
static void put_arg(wchar_t *out, size_t *n, const wchar_t *a)
{
    int quote = 1; /* always: Git Bash globs an unquoted argument holding ( | or * and drops its backslashes */
    if (!quote) {
        for (; *a; ++a) out[(*n)++] = *a;
        return;
    }
    out[(*n)++] = L'"';
    for (;; ++a) {
        size_t bs = 0;
        while (*a == L'\\') { ++a; ++bs; }
        if (*a == 0) {
            while (bs--) { out[(*n)++] = L'\\'; out[(*n)++] = L'\\'; }
            break;
        }
        if (*a == L'"') {
            while (bs--) { out[(*n)++] = L'\\'; out[(*n)++] = L'\\'; }
            out[(*n)++] = L'\\'; out[(*n)++] = L'"';
        } else {
            while (bs--) out[(*n)++] = L'\\';
            out[(*n)++] = *a;
        }
    }
    out[(*n)++] = L'"';
}

int wmain(int argc, wchar_t **argv)
{
    if (argc < 2) { fputs("usage: noerrdlg <program> [args...]\n", stderr); return 2; }
    const UINT mode = SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX;
    SetErrorMode(mode);
    DWORD old;
    SetThreadErrorMode(mode, &old);

    size_t cap = 4;
    for (int i = 1; i < argc; ++i) cap += 2 * wcslen(argv[i]) + 3;
    wchar_t *cmd = (wchar_t *)malloc(cap * sizeof(wchar_t));
    if (!cmd) return 2;
    size_t n = 0;
    for (int i = 1; i < argc; ++i) {
        if (i > 1) cmd[n++] = L' ';
        put_arg(cmd, &n, argv[i]);
    }
    cmd[n] = 0;

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        fprintf(stderr, "noerrdlg: cannot start the program (error %lu)\n", GetLastError());
        return 127;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD rc = 1;
    GetExitCodeProcess(pi.hProcess, &rc);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)rc;
}
