// File/layer: tests/goes_quiet.h | test-only, C++17, Qt-free

#ifndef ECUIO_TESTS_GOES_QUIET_H
#define ECUIO_TESTS_GOES_QUIET_H

#include <chrono>
#include <cstdint>
#include <thread>

template <typename Count>
inline bool goes_quiet(Count count, int64_t quiet_ms, int64_t limit_ms)
{
    const auto end =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(limit_ms);
    auto last = count();
    auto since = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        const auto seen = count();
        const auto now = std::chrono::steady_clock::now();
        if (seen != last) {
            last = seen;
            since = now;
        } else if (now - since >= std::chrono::milliseconds(quiet_ms)) {
            return true;
        }
    }
    return false;
}

#endif /* ECUIO_TESTS_GOES_QUIET_H */
