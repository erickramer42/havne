
#ifndef ECUIO_TESTS_J2534_BACKEND_FIXTURE_H
#define ECUIO_TESTS_J2534_BACKEND_FIXTURE_H

#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/internal.h"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <thread>

#include "fake_control.h"
#include "test_paths.h"

namespace j2534_backends {
template <typename Done> bool wait_for(Done done, int ms, int step_ms = 5)
{
    const auto until =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (!done()) {
        if (std::chrono::steady_clock::now() >= until) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(step_ms));
    }
    return true;
}

struct EnvSwap {
    const char* name;
    bool had = false;
    char old[1024] = {};
    EnvSwap(const char* n, const char* v) : name(n)
    {
        const DWORD k = GetEnvironmentVariableA(n, old, sizeof(old));
        had = k > 0 && k < sizeof(old);
        SetEnvironmentVariableA(n, v);
    }
    ~EnvSwap() { SetEnvironmentVariableA(name, had ? old : nullptr); }
    EnvSwap(const EnvSwap&) = delete;
    EnvSwap& operator=(const EnvSwap&) = delete;
};

class BackendTest : public ::testing::Test {
protected:
    fake_control::Page* page = nullptr;
    std::string dll;

    void SetUp() override
    {
        page = fake_control::create_for_this_process();
        ASSERT_NE(page, nullptr);
        fake_control::reset(page);

        const char* cross = std::getenv("ECUIO_FAKE_DLL");
        dll = (cross != nullptr && cross[0] != '\0') ? cross
                                                     : FAKE_J2534_DLL_PATH;
    }

    void TearDown() override
    {
        if (page != nullptr) {
            fake_control::reset(page);   /* no knob reaches the next case */
        }
    }

    void knob(const char* name, const char* value)
    {
        ASSERT_TRUE(fake_control::set(page, name, value)) << name;
    }

    std::string uri(const char* query) const
    {
        return "j2534://" + dll + query;
    }

    void expect_opened_in_the_surrogate() const
    {
        const unsigned long opener = fake_control::opener_pid(page);
        ASSERT_NE(opener, 0ul) << "the fake never opened";
        ASSERT_NE(opener, GetCurrentProcessId())
            << "the fake opened in this process, not in the surrogate";
    }
};

} // namespace j2534_backends

#endif /* ECUIO_TESTS_J2534_BACKEND_FIXTURE_H */
