#ifndef ECUIO_BOUNDED_TEXT_H
#define ECUIO_BOUNDED_TEXT_H

#include <algorithm>
#include <cstdarg>
#include <cstddef>
#include <cstdio>

#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 4, 5)))
#endif
inline void ecuio_append_text(char* out, size_t cap, size_t& at,
                              const char* format, ...)
{
    if (cap == 0) {
        return;
    }
    if (at >= cap - 1) {
        at = cap - 1;
        out[at] = '\0';
        return;
    }
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(out + at, cap - at, format, args);
    va_end(args);
    if (n < 0) {
        out[at] = '\0';
        return;
    }
    const size_t room = cap - 1 - at;
    at += (std::min)(static_cast<size_t>(n), room);
}

inline void ecuio_copy_text(char* dst, size_t cap, const char* src)
{
    if (cap == 0) {
        return;
    }
    size_t n = 0;
    for (; src[n] != '\0' && n + 1 < cap; ++n) {
        dst[n] = src[n];
    }
    dst[n] = '\0';
}

#endif /* ECUIO_BOUNDED_TEXT_H */
