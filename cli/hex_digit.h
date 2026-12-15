#ifndef HAVNE_CLI_HEX_DIGIT_H
#define HAVNE_CLI_HEX_DIGIT_H

namespace cli {

constexpr char hex_digit(unsigned v, bool upper = false)
{
    return (upper ? "0123456789ABCDEF" : "0123456789abcdef")[v & 0xFu];
}

}

#endif
