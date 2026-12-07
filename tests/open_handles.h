
#ifndef ECUIO_TESTS_OPEN_HANDLES_H
#define ECUIO_TESTS_OPEN_HANDLES_H

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#endif

inline unsigned long open_handles()
{
#ifdef _WIN32
    DWORD n = 0;
    GetProcessHandleCount(GetCurrentProcess(), &n);
    return n;
#else
    unsigned long n = 0;
    DIR* d = opendir("/dev/fd");
    if (d == nullptr) {
        return 0;
    }
    while (readdir(d) != nullptr) {
        ++n;
    }
    closedir(d);
    return n;
#endif
}

#endif /* ECUIO_TESTS_OPEN_HANDLES_H */
