
#ifndef ECUIO_TESTS_NEW_COUNTER_H
#define ECUIO_TESTS_NEW_COUNTER_H

#include <cstddef>
#include <cstdlib>
#include <new>

namespace new_counter {
inline thread_local unsigned long t_news = 0;
inline thread_local unsigned long t_fail_at = 0;
inline thread_local std::size_t t_fail_size = 0;

inline unsigned long on_this_thread()
{
    return t_news;
}

inline void fail_new(unsigned long n)
{
    t_fail_at = n == 0 ? 0 : t_news + n;
}

inline std::size_t fail_new_of(std::size_t at_least)
{
    const std::size_t was = t_fail_size;
    t_fail_size = at_least;
    return was;
}
} // namespace new_counter

namespace new_counter {
inline void* counted(std::size_t size) noexcept
{
    ++t_news;
    if (t_fail_at != 0 && t_news == t_fail_at) {
        t_fail_at = 0;
        return nullptr;
    }
    if (t_fail_size != 0 && size >= t_fail_size) {
        t_fail_size = 0;
        return nullptr;
    }
    return std::malloc(size != 0 ? size : 1);
}
} // namespace new_counter

#ifdef __GNUC__
#define NEW_COUNTER_NOINLINE __attribute__((noinline))
#else
#define NEW_COUNTER_NOINLINE
#endif

NEW_COUNTER_NOINLINE void* operator new(std::size_t size)
{
    if (void* p = new_counter::counted(size)) {
        return p;
    }
    throw std::bad_alloc();
}
NEW_COUNTER_NOINLINE void* operator new[](std::size_t size)
{
    if (void* p = new_counter::counted(size)) {
        return p;
    }
    throw std::bad_alloc();
}
NEW_COUNTER_NOINLINE void* operator new(std::size_t size,
                                        const std::nothrow_t&) noexcept
{
    return new_counter::counted(size);
}
NEW_COUNTER_NOINLINE void* operator new[](std::size_t size,
                                          const std::nothrow_t&) noexcept
{
    return new_counter::counted(size);
}

NEW_COUNTER_NOINLINE void operator delete(void* p) noexcept
{
    std::free(p);
}
NEW_COUNTER_NOINLINE void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}
NEW_COUNTER_NOINLINE void operator delete(void* p,
                                          const std::nothrow_t&) noexcept
{
    std::free(p);
}
NEW_COUNTER_NOINLINE void operator delete[](void* p) noexcept
{
    std::free(p);
}
NEW_COUNTER_NOINLINE void operator delete[](void* p, std::size_t) noexcept
{
    std::free(p);
}
NEW_COUNTER_NOINLINE void operator delete[](void* p,
                                            const std::nothrow_t&) noexcept
{
    std::free(p);
}

#endif
