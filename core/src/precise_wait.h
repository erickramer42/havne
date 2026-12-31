// File/layer: core/src/precise_wait.h | C++17, Qt-free, Win32-guarded
// Testing: UNIT: CoreTest (test_core); HARNESS: J2534HealthTest (test_j2534_health), Elm327SessionTest (test_elm327)

// trap: Windows 11 ignores timeBeginPeriod while the app is minimized

#ifndef ECUIO_PRECISE_WAIT_H
#define ECUIO_PRECISE_WAIT_H

#include <chrono>

#include "stop_signal.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

class ecuio_precise_wait
{
public:
    explicit ecuio_precise_wait(bool ask = true)
    {
#ifdef _WIN32
        if (ask) {
            m_timer = CreateWaitableTimerExW(
                nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                TIMER_ALL_ACCESS);
        }
#else
        (void)ask;
#endif
    }
    ~ecuio_precise_wait()
    {
#ifdef _WIN32
        if (m_timer != nullptr) {
            CloseHandle(m_timer);
        }
#endif
    }
    ecuio_precise_wait(const ecuio_precise_wait&) = delete;
    ecuio_precise_wait& operator=(const ecuio_precise_wait&) = delete;

    bool sleep_until(std::chrono::steady_clock::time_point until,
                     ecuio_stop_signal& stop)
    {
#ifdef _WIN32
        if (m_timer != nullptr && stop.event() != nullptr) {
            for (;;) {
                if (stop.requested()) {
                    return true;
                }
                const auto left = until - std::chrono::steady_clock::now();
                if (left <= std::chrono::steady_clock::duration::zero()) {
                    return false;
                }
                LARGE_INTEGER due;
                due.QuadPart =
                    -10LL *
                    std::chrono::ceil<std::chrono::microseconds>(left).count();
                if (!SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr,
                                      FALSE)) {
                    break;
                }
                const HANDLE both[2] = {m_timer, stop.event()};
                if (WaitForMultipleObjects(2, both, FALSE, INFINITE) ==
                    WAIT_FAILED) {
                    break;
                }
            }
        }
#endif
        return stop.wait_until(until);
    }

private:
#ifdef _WIN32
    HANDLE m_timer = nullptr;
#endif
};

#endif /* ECUIO_PRECISE_WAIT_H */
