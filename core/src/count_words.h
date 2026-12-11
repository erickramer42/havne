#ifndef ECUIO_COUNT_WORDS_H
#define ECUIO_COUNT_WORDS_H

#include <cstdint>
#include <string>

inline std::string ecuio_counted(uint64_t n, const char* one, const char* many)
{
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

#endif
