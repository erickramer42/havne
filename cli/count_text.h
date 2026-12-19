#ifndef HAVNE_CLI_COUNT_TEXT_H
#define HAVNE_CLI_COUNT_TEXT_H

#include <cstdint>
#include <string>

namespace cli {

inline std::string count_of(uint64_t n, const char* one, const char* many)
{
    return std::to_string(n) + " " + (n == 1 ? one : many);
}
}

#endif
