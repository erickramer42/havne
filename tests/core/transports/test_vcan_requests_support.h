
#pragma once

#include "ecuio/conditions.h"
#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "ecuio/signal_sets.h"
#include "ecuio/sim.h"
#include "../../car_sized_set.h"
#include "../../fakes/fake_diagnostics.h"
#include "../../fakes/fake_ecus.h"
#include "test_vcan_fixture_support.h"
#include "unpicked_support.h"
#include "vcan_session_support.h"
#include "vcan_sim.h"
#include "../../fakes/vcan_recording_ecu.h"

#include <gtest/gtest.h>

#include <linux/can/error.h>
#include <pthread.h>
#include <sched.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <utility>
#include <set>
#include <string>
#include <thread>
#include <time.h>
#include <vector>

namespace {
using namespace std::chrono_literals;
} // namespace

class Session : public vcan_bus::SocketSession
{
public:
    explicit Session(const std::string& query,
                     ecuio_frame_callback_t callback = nullptr,
                     void* user_data = nullptr)
        : SocketSession(query)
    {
        if (status_ == ECUIO_OK && callback != nullptr) {
            status_ = ecuio_register_frame_callback(s_, callback, user_data);
        }
        if (status_ == ECUIO_OK) {
            status_ = ecuio_session_start(s_);
        }
    }
};

namespace {
using vcan_bus::put;
using vcan_bus::state_of;
using vcan_bus::Unproven;
using vcan_bus::wait_for;

template <class Get, class T, class Done>
bool wait_report(Get get, ecuio_session_t* s, T& out, Done done,
                 std::chrono::milliseconds ms)
{
    return wait_for([&] { return get(s, 0, &out) == ECUIO_OK && done(out); },
                    ms);
}
} // namespace

class SocketCanRequestTest : public vcan_bus::RequireBus
{
protected:
    void SetUp() override
    {
        RequireBus::SetUp();
        fake_ecu::reset_diagnostics();
    }
    void TearDown() override { fake_ecu::reset_diagnostics(); }
};
