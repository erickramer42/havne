#ifndef ECUIO_STOP_SIGNAL_H
#define ECUIO_STOP_SIGNAL_H

#include <atomic>
#include <chrono>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <condition_variable>
#include <mutex>
#endif

class ecuio_stop_signal
{
public:
    ecuio_stop_signal()
    {
#ifdef _WIN32
        m_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
#endif
    }
    ~ecuio_stop_signal()
    {
#ifdef _WIN32
        if (m_event != nullptr) {
            CloseHandle(m_event);
        }
#endif
    }
    ecuio_stop_signal(const ecuio_stop_signal&) = delete;
    ecuio_stop_signal& operator=(const ecuio_stop_signal&) = delete;

    bool requested() const { return m_flag.load(); }

    const std::atomic<bool>& flag() const { return m_flag; }

    void request()
    {
#ifdef _WIN32
        m_flag.store(true);
        if (m_event != nullptr) {
            SetEvent(m_event);
        }
#else
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_flag.store(true);
        }
        m_cv.notify_all();
#endif
    }

    void reset()
    {
#ifdef _WIN32
        if (m_event != nullptr) {
            ResetEvent(m_event);
        }
        m_flag.store(false);
#else
        std::lock_guard<std::mutex> lock(m_mutex);
        m_flag.store(false);
#endif
    }

#ifdef _WIN32
    HANDLE event() const { return m_event; }
#endif

    bool wait_until(std::chrono::steady_clock::time_point until)
    {
#ifdef _WIN32
        for (;;) {
            if (m_flag.load()) {
                return true;
            }
            const auto left = until - std::chrono::steady_clock::now();
            if (left <= std::chrono::steady_clock::duration::zero()) {
                return false;
            }
            const auto ms =
                std::chrono::ceil<std::chrono::milliseconds>(left).count();
            if (m_event != nullptr) {
                (void)WaitForSingleObject(m_event, static_cast<DWORD>(ms));
            } else {
                Sleep(static_cast<DWORD>(ms < kNoEventMs ? ms : kNoEventMs));
            }
        }
#else
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_cv.wait_until(lock, until, [this] { return m_flag.load(); });
#endif
    }

private:
    std::atomic<bool> m_flag{false};
#ifdef _WIN32
    static constexpr long long kNoEventMs = 20;
    HANDLE m_event = nullptr;
#else
    std::mutex m_mutex;
    std::condition_variable m_cv;
#endif
};

#endif
