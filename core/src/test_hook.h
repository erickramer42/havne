#ifndef ECUIO_TEST_HOOK_H
#define ECUIO_TEST_HOOK_H

#include <atomic>
#include <mutex>

namespace ecuio_seam {

class hook {
public:
    void set(void (*fn)(void*), void* user)
    {
        std::lock_guard<std::mutex> g(m_);
        fn_ = fn;
        user_ = user;
        armed_.store(fn != nullptr, std::memory_order_release);
    }

    void call()
    {
        if (!armed_.load(std::memory_order_acquire)) {
            return;
        }
        void (*fn)(void*) = nullptr;
        void* user = nullptr;
        {
            std::lock_guard<std::mutex> g(m_);
            fn = fn_;
            user = user_;
        }
        if (fn != nullptr) {
            fn(user);
        }
    }

private:
    std::mutex m_;
    std::atomic<bool> armed_{false};
    void (*fn_)(void*) = nullptr;
    void* user_ = nullptr;
};

}

#endif
