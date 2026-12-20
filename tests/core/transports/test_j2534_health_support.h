
#pragma once

#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/j2534_ptypes.h"
#include "ecuio/profile.h"

#if ECUIO_HAVE_J2534
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "../../fakes/fake_diagnostics.h"
#include "j2534_health_fixture.h"

namespace {
using j2534_backends::wait_for;
using j2534_health::J2534HealthTest;

inline uint32_t writes_during(fake_control::Page* page, int ms)
{
    const uint32_t before = fake_control::writes(page);
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    return fake_control::writes(page) - before;
}

inline bool wait_for_state(ecuio_session_t* s, int32_t want, int budget_ms,
                    int32_t& le, uint32_t& ec)
{
    return j2534_backends::wait_for(
        [&] {
            (void)ecuio_session_get_error_state(s, &le, &ec);
            return le == want;
        },
        budget_ms, 10);
}

constexpr uint32_t kWriteReturnUs = 1000;

} // namespace

#endif
