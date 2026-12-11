#ifndef ECUIO_STATUS_GUARD_H
#define ECUIO_STATUS_GUARD_H

#include "ecuio/core.h"
#include "error_detail.h"

#include <new>
#include <utility>

inline ecuio_status_t ecuio_status_of_throw(ecuio_status_t other,
                                            const char* words) noexcept
{
    try {
        throw;
    } catch (const std::bad_alloc&) {
        if (words != nullptr) {
            ecuio_detail_set("out of memory");
        }
        return ECUIO_ERR_OUT_OF_MEMORY;
    } catch (...) {
        if (words != nullptr) {
            ecuio_detail_set("%s", words);
        }
        return other;
    }
}

template <typename Body>
ecuio_status_t ecuio_guard(ecuio_status_t other, const char* words,
                           Body&& body) noexcept
{
    try {
        return std::forward<Body>(body)();
    } catch (...) {
        return ecuio_status_of_throw(other, words);
    }
}

template <typename Body> ecuio_status_t ecuio_guard(Body&& body) noexcept
{
    return ecuio_guard(ECUIO_ERR_OUT_OF_MEMORY, nullptr,
                       std::forward<Body>(body));
}

#endif
