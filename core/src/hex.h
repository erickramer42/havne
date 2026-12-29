// File/layer: core/src/hex.h | internal, C++17, Qt-free, pure; one hex
//             digit read or written
// Testing: UNIT: CandumpTest (test_core)

#ifndef ECUIO_HEX_H
#define ECUIO_HEX_H

#include <cstddef>

namespace ecuio_hex {

constexpr int value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

constexpr int value(char c, bool upper)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    const char a = upper ? 'A' : 'a';
    return c >= a && c <= a + 5 ? c - a + 10 : -1;
}

constexpr int value_in(char c, unsigned base)
{
    const int d = value(c);
    return d < static_cast<int>(base) ? d : -1;
}

constexpr bool all_lower(const char* s, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        if (value(s[i], false) < 0) {
            return false;
        }
    }
    return true;
}

constexpr char digit(unsigned v, bool upper = true)
{
    return (upper ? "0123456789ABCDEF" : "0123456789abcdef")[v & 0xFu];
}

static_assert(value_in('9', 10) == 9 && value_in('a', 10) < 0 &&
              value_in('F', 16) == 15);
static_assert(all_lower("09af", 4) && !all_lower("0A", 2));

} // namespace ecuio_hex

#endif
