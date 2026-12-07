// File/layer: core/src/hex.h | internal, C++17, Qt-free, pure; one hex
//             digit read or written
// Testing: UNIT: CandumpTest (test_core)

#ifndef ECUIO_HEX_H
#define ECUIO_HEX_H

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

constexpr char digit(unsigned v, bool upper = true)
{
    return (upper ? "0123456789ABCDEF" : "0123456789abcdef")[v & 0xFu];
}

} // namespace ecuio_hex

#endif
