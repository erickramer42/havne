#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <timeapi.h>

#include <cstdio>

#include "surrogate_host.h"

HMODULE g_module = nullptr;
HANDLE g_pipe = INVALID_HANDLE_VALUE;
bool g_fine_timer = false;

bool host_read(void* buf, size_t len, size_t* got)
{
    DWORD rd = 0;
    if (!ReadFile(g_pipe, buf, static_cast<DWORD>(len), &rd, nullptr) ||
        rd == 0) {
        return false;
    }
    *got = rd;
    return true;
}

bool host_write(const void* buf, size_t len)
{
    DWORD wr = 0;
    return WriteFile(g_pipe, buf, static_cast<DWORD>(len), &wr, nullptr) &&
           wr == len;
}

void host_line(const char* line, size_t len)
{
    DWORD written = 0;
    (void)WriteFile(GetStdHandle(STD_ERROR_HANDLE), line,
                    static_cast<DWORD>(len), &written, nullptr);
}

void host_stamp(char* out, size_t cap)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    (void)snprintf(
        out, cap, "%02u:%02u:%02u.%03u", static_cast<unsigned>(t.wHour),
        static_cast<unsigned>(t.wMinute), static_cast<unsigned>(t.wSecond),
        static_cast<unsigned>(t.wMilliseconds));
}

bool host_env(const char* name, char* buf, size_t cap)
{
    const DWORD n = GetEnvironmentVariableA(name, buf, static_cast<DWORD>(cap));
    return n > 0 && n < cap;
}

void* host_symbol(const char* name)
{
    return reinterpret_cast<void*>(GetProcAddress(g_module, name));
}

void host_unload()
{
    FreeLibrary(g_module);
    if (g_pipe != INVALID_HANDLE_VALUE) {
        CloseHandle(g_pipe);
    }
    if (g_fine_timer) {
        timeEndPeriod(1);
    }
}
