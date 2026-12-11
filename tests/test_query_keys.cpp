#include <gtest/gtest.h>
#include <ecuio/core.h>
#include <ecuio/internal.h>

#include <string>

namespace {

std::string joined(const char* const* keys)
{
    size_t n = 0;
    while (keys[n] != nullptr) {
        ++n;
    }
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        s += (i == 0) ? "" : (i + 1 == n) ? " and " : ", ";
        s += keys[i];
    }
    return s;
}

} // namespace
