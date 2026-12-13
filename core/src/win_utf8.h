// File/layer: core/src/win_utf8.h | internal, Win32-only, C++17, Qt-free
// Testing: HARNESS: J2534SurrogateTest (test_j2534_surrogate);
//          J2534QueryParamTest (test_j2534_stream)
//
// Paths cross the C ABI as UTF-8 (j2534.h); Win32 takes them as UTF-16
// through the W APIs. The A APIs would read the same bytes in the ANSI
// code page and mangle any non-ASCII character.

#ifndef ECUIO_WIN_UTF8_H
#define ECUIO_WIN_UTF8_H

#ifdef _WIN32

#include "absolute_path.h" /* ecuio_is_absolute_path */

#include <windows.h>

#include <cstddef>
#include <cwchar>
#include <string>

/* UTF-8 to UTF-16, terminator included. False, with out empty, when the
 * input isn't valid UTF-8 or doesn't fit in cap wide characters. */
inline bool ecuio_utf8_to_wide(const char* in, wchar_t* out, size_t cap)
{
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in, -1,
                                      out, static_cast<int>(cap));
    if (n <= 0) {
        if (cap > 0) out[0] = L'\0';
        return false;
    }
    return true;
}

/* UTF-16 to UTF-8, terminator included. False, with out empty, when the
 * input has an unpaired surrogate or doesn't fit in cap bytes. */
inline bool ecuio_wide_to_utf8(const wchar_t* in, char* out, size_t cap)
{
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, in, -1,
                                      out, static_cast<int>(cap),
                                      nullptr, nullptr);
    if (n <= 0) {
        if (cap > 0) out[0] = '\0';
        return false;
    }
    return true;
}

inline std::wstring ecuio_utf8_wide(const std::string& utf8)
{
    std::wstring w(utf8.size() + 1, L'\0');
    if (!ecuio_utf8_to_wide(utf8.c_str(), &w[0], w.size())) {
        return std::wstring();
    }
    w.resize(wcslen(w.c_str()));
    return w;
}

#endif /* _WIN32 */

#endif /* ECUIO_WIN_UTF8_H */
