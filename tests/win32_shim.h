#ifndef ECUIO_TESTS_WIN32_SHIM_H
#define ECUIO_TESTS_WIN32_SHIM_H

#ifdef _WIN32
#include <windows.h>
#else

#include <sched.h>
#include <signal.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <cstring>

typedef uint32_t DWORD;
typedef int32_t LONG;

#define MAX_PATH 4096
#define __stdcall
#define __declspec(x)     __attribute__((visibility("default")))
#define _strnicmp         strncasecmp
#define _TRUNCATE         (static_cast<size_t>(-1))

inline int strncpy_s(char* dst, size_t cap, const char* src, size_t)
{
    const size_t n = strnlen(src, cap - 1);
    memcpy(dst, src, n);
    dst[n] = '\0';
    return 0;
}

inline void Sleep(DWORD ms)
{
    timespec ts{static_cast<time_t>(ms / 1000),
                static_cast<long>(ms % 1000) * 1000000L};
    while (nanosleep(&ts, &ts) != 0) {
    }
}

inline LONG InterlockedIncrement(volatile LONG* p)
{
    return __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedDecrement(volatile LONG* p)
{
    return __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedExchangeAdd(volatile LONG* p, LONG v)
{
    return __atomic_fetch_add(p, v, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedExchange(volatile LONG* p, LONG v)
{
    return __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST);
}

inline LONG InterlockedCompareExchange(volatile LONG* p, LONG v, LONG want)
{
    LONG seen = want;
    __atomic_compare_exchange_n(p, &seen, v, false, __ATOMIC_SEQ_CST,
                                __ATOMIC_SEQ_CST);
    return seen;
}

inline DWORD GetEnvironmentVariableA(const char* name, char* buf, DWORD cap)
{
    const char* v = getenv(name);
    if (v == nullptr) {
        return 0;
    }
    const size_t n = strlen(v);
    if (n >= cap) {
        return static_cast<DWORD>(n + 1);
    }
    memcpy(buf, v, n + 1);
    return static_cast<DWORD>(n);
}

inline int SetEnvironmentVariableA(const char* name, const char* value)
{
    return (value != nullptr ? setenv(name, value, 1) : unsetenv(name)) == 0;
}

inline DWORD GetCurrentProcessId()
{
    return static_cast<DWORD>(getpid());
}

typedef void* HANDLE;
#define FALSE             0
#define SYNCHRONIZE       0x00100000u
#define PROCESS_TERMINATE 0x0001u
#define WAIT_OBJECT_0     0u
#define WAIT_TIMEOUT      258u

inline HANDLE GetCurrentProcess()
{
    return nullptr;
}

inline HANDLE OpenProcess(unsigned, int, DWORD pid)
{
    if (pid == 0 || kill(static_cast<pid_t>(pid), 0) != 0) {
        return nullptr;
    }
    return reinterpret_cast<HANDLE>(static_cast<intptr_t>(pid));
}

inline int TerminateProcess(HANDLE process, unsigned code)
{
    if (process == nullptr) {
        _exit(static_cast<int>(code));
    }
    return kill(static_cast<pid_t>(reinterpret_cast<intptr_t>(process)),
                SIGKILL) == 0;
}

inline DWORD WaitForSingleObject(HANDLE process, DWORD ms)
{
    const pid_t pid = static_cast<pid_t>(reinterpret_cast<intptr_t>(process));
    for (DWORD waited = 0;; waited += 5) {
        if (kill(pid, 0) != 0) {
            return WAIT_OBJECT_0;
        }
        if (waited >= ms) {
            return WAIT_TIMEOUT;
        }
        Sleep(5);
    }
}

inline int CloseHandle(HANDLE)
{
    return 1;
}

inline void SwitchToThread()
{
    sched_yield();
}

inline DWORD GetModuleFileNameA(void*, char* buf, DWORD cap)
{
    const ssize_t n = readlink("/proc/self/exe", buf, cap - 1);
    if (n <= 0) {
        return 0;
    }
    buf[n] = '\0';
    return static_cast<DWORD>(n);
}

#endif

#endif
