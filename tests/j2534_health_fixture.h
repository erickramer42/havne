
#ifndef ECUIO_TESTS_J2534_HEALTH_FIXTURE_H
#define ECUIO_TESTS_J2534_HEALTH_FIXTURE_H

#include <gtest/gtest.h>

#include "ecuio/core.h"

#include <atomic>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>

#include "j2534_backend_fixture.h"

namespace j2534_health {
inline void count_cb(const ecuio_frame_t* /*frame*/, void* user_data)
{
    static_cast<std::atomic<int>*>(user_data)->fetch_add(1);
}

struct Delivery {
    std::atomic<int> count{0};
    uint8_t payloads[16][8] = {};
    uint64_t stamps[16] = {};
    uint32_t flags[16] = {};
};

inline void delivery_cb(const ecuio_frame_t* frame, void* user_data)
{
    auto* d = static_cast<Delivery*>(user_data);
    const int i = d->count.fetch_add(1);
    if (i < 16) {
        memcpy(d->payloads[i], frame->data, sizeof(d->payloads[i]));
        d->stamps[i] = frame->timestamp_us;
        d->flags[i] = frame->flags;
    }
}

class J2534HealthTest : public j2534_backends::BackendTest {
protected:
    ecuio_session_t* session = nullptr;
    std::atomic<int> frames{0};
    Delivery delivered;

    void SetUp() override
    {
        ASSERT_NO_FATAL_FAILURE(BackendTest::SetUp());
    }

    void TearDown() override
    {
        if (session != nullptr) {
            EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
            ecuio_session_destroy(session);
            session = nullptr;
        }
        BackendTest::TearDown();
    }

    void start_session(const char* query)
    {
        const std::string u = uri(query);
        ASSERT_EQ(ecuio_session_create(u.c_str(), &session), ECUIO_OK) << u;
        ASSERT_NO_FATAL_FAILURE(expect_opened_in_the_surrogate());
        ASSERT_EQ(ecuio_register_frame_callback(session, count_cb, &frames),
                  ECUIO_OK);
        ASSERT_EQ(ecuio_register_frame_callback(session, delivery_cb,
                                                &delivered),
                  ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    }

    bool wait_for_frames(int n, int budget_ms)
    {
        return j2534_backends::wait_for([&] { return frames.load() >= n; },
                                        budget_ms);
    }

    bool after_reads(uint32_t n, int budget_ms)
    {
        const uint32_t base = fake_control::reads(page);
        return j2534_backends::wait_for(
            [&] { return fake_control::reads(page) - base >= n; }, budget_ms,
            2);
    }

    int64_t close_ms()
    {
        const auto t0 = std::chrono::steady_clock::now();
        close_session();
        return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now() - t0)
            .count();
    }

    void close_session()
    {
        EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
        ecuio_session_destroy(session);
        session = nullptr;
    }
};

} // namespace j2534_health

#endif
