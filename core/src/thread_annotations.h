#ifndef ECUIO_THREAD_ANNOTATIONS_H
#define ECUIO_THREAD_ANNOTATIONS_H

#include <mutex>

#if defined(__clang__)
#define ECUIO_TSA(...) __attribute__((__VA_ARGS__))
#else
#define ECUIO_TSA(...)
#endif

#define ECUIO_CAPABILITY(name)    ECUIO_TSA(capability(name))
#define ECUIO_SCOPED_CAPABILITY   ECUIO_TSA(scoped_lockable)
#define ECUIO_GUARDED_BY(m)       ECUIO_TSA(guarded_by(m))
#define ECUIO_REQUIRES(...)       ECUIO_TSA(requires_capability(__VA_ARGS__))
#define ECUIO_ACQUIRE(...)        ECUIO_TSA(acquire_capability(__VA_ARGS__))
#define ECUIO_RELEASE(...)        ECUIO_TSA(release_capability(__VA_ARGS__))
#define ECUIO_EXCLUDES(...)       ECUIO_TSA(locks_excluded(__VA_ARGS__))

namespace ecuio_sync {

class ECUIO_CAPABILITY("mutex") mutex
{
public:
    void lock() ECUIO_ACQUIRE() { m_.lock(); }
    void unlock() ECUIO_RELEASE() { m_.unlock(); }

private:
    std::mutex m_;
};

class ECUIO_SCOPED_CAPABILITY lock
{
public:
    explicit lock(mutex& m) ECUIO_ACQUIRE(m) : m_(m) { m_.lock(); }
    ~lock() ECUIO_RELEASE() { m_.unlock(); }
    lock(const lock&) = delete;
    lock& operator=(const lock&) = delete;

private:
    mutex& m_;
};

}

#endif
