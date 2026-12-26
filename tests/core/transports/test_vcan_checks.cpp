#include "ecuio/conditions.h"
#include "ecuio/core.h"
#include "ecuio/recording.h"
#include "ecuio/sim.h"
#include "test_vcan_fixture_support.h"
#include "vcan_session_support.h"
#include "vcan_sim.h"

#include <gtest/gtest.h>

#include <chrono>
#include <mutex>
#include <string>
#include <vector>

namespace {
using namespace std::chrono_literals;
using vcan_bus::Sim;
using vcan_bus::wait_for;

class Checked : public vcan_bus::SocketSession
{
public:
    Checked(const std::string& query, const std::string& when,
            const std::string& checks = "")
        : SocketSession(query)
    {
        if (status_ != ECUIO_OK) {
            return;
        }
        const std::string json =
            R"({"havne_conditions":1,)" + checks +
            R"("conditions":[{"key":"c0","name":"C0","when":)" + when + "}]}";
        ecuio_condition_set_t* set = nullptr;
        status_ = ecuio_condition_set_load(json.data(), json.size(), &set);
        if (status_ == ECUIO_OK) {
            status_ = ecuio_session_set_conditions(s_, set, nullptr);
        }
        ecuio_condition_set_free(set);
        if (status_ == ECUIO_OK) {
            status_ = ecuio_register_conditions_callback(s_, on_events, this);
        }
        if (status_ == ECUIO_OK) {
            status_ = ecuio_session_start(s_);
        }
        detail_ = ecuio_last_error_detail();
    }

    std::vector<uint32_t> fired()
    {
        std::lock_guard<std::mutex> lock(m_);
        return fired_;
    }

    ecuio_condition_state_t state()
    {
        ecuio_condition_state_t st{};
        uint32_t count = 0;
        EXPECT_EQ(ecuio_session_get_condition_states(s_, &st, 1, &count),
                  ECUIO_OK);
        return st;
    }

private:
    static void on_events(const ecuio_condition_event_t* e, uint32_t count,
                          void* user)
    {
        auto* self = static_cast<Checked*>(user);
        std::lock_guard<std::mutex> lock(self->m_);
        for (uint32_t i = 0; i < count; ++i) {
            if ((e[i].flags & ECUIO_CONDITION_FIRED) != 0) {
                self->fired_.push_back(e[i].arbitration_id);
            }
        }
    }

    std::mutex m_;
    std::vector<uint32_t> fired_;
};

class CheckTermBusTest : public vcan_bus::RequireBus
{};
}

TEST_F(CheckTermBusTest, ALateModulesDropsFireItsRateDropTerm)
{
    Sim sim("mock://sim?modules=2&values=canned&faults=late:20@7E9&seed=1");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    Checked s("?profile=uds-generic&did=7E9:D100:u8,7E9:D101:u8&identify=0"
              "&diagnose=0",
              R"({"check":"rate_drop"})", R"("checks":{"rate_drop":2},)");
    ASSERT_EQ(s.status(), ECUIO_OK) << s.detail();
    ASSERT_TRUE(wait_for([&] { return sim.stats().late >= 3; }, 20000ms))
        << "late " << sim.stats().late;
    ASSERT_TRUE(wait_for([&] { return s.fired().size() >= 2; }, 5000ms))
        << "fired " << s.fired().size() << " of late " << sim.stats().late;
    for (const uint32_t id : s.fired()) {
        EXPECT_EQ(id, 0x7E9u);
    }
    EXPECT_LE(s.fired().size(), sim.stats().late + 1);
    EXPECT_EQ(s.state().flags & ECUIO_CONDITION_UNAVAILABLE, 0u);
}

TEST_F(CheckTermBusTest, AListenerJudgesABrokenReplysSequence)
{
    Sim sim("mock://sim?modules=2&values=canned&faults=bad_sequence:2@7E9");
    ASSERT_EQ(sim.status(), ECUIO_OK) << sim.detail();
    Checked listener("", R"({"check":"isotp"})");
    ASSERT_EQ(listener.status(), ECUIO_OK) << listener.detail();
    EXPECT_EQ(listener.state().flags & ECUIO_CONDITION_UNAVAILABLE, 0u);
    Checked tester("?profile=uds-generic&did=7E9:D102:text",
                   R"({"check":"isotp"})");
    ASSERT_EQ(tester.status(), ECUIO_OK) << tester.detail();
    EXPECT_EQ(tester.state().why, ECUIO_CONDITION_WHY_NO_CHECK);
    ASSERT_TRUE(wait_for([&] { return !listener.fired().empty(); }, 10000ms))
        << "bad_sequence " << sim.stats().bad_sequence;
    EXPECT_EQ(listener.fired().front(), 0x7E9u);
    EXPECT_TRUE(tester.fired().empty());
}
