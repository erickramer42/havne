#ifndef HAVNE_CLI_HEX_DIGIT_H
#define HAVNE_CLI_HEX_DIGIT_H

namespace cli {

constexpr char hex_digit(unsigned v, bool upper = false)
{
    return (upper ? "0123456789ABCDEF" : "0123456789abcdef")[v & 0xFu];
}

constexpr int hex_value(char c)
{
    return (c >= '0' && c <= '9')   ? c - '0'
           : (c >= 'a' && c <= 'f') ? c - 'a' + 10
           : (c >= 'A' && c <= 'F') ? c - 'A' + 10
                                    : -1;
}
}

#endif
