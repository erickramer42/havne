#include "plugin_kernel_support.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using engine_talk_test::Bytes;
using session_operation::Bench;
using session_operation::sim_kernel;

const Bytes kWake = {0x10, 0x01};
const Bytes kReset = {0x11, 0x01};
const Bytes kRoutine = {0x31, 0x01, 0x02, 0x00};
constexpr uint32_t kMayClear =
    ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR;
constexpr int64_t kMs = engine_talk_test::kMs;
const char* const kRoutineThenModules =
    R"([{"request": "31 01 02 00"}, {"request": "14 FF FF FF", "modules": "all"}])";

conversation_test::Made made_of(uint32_t beside, const std::string& closing,
                                const char* leave)
{
    kernel_test::Kernel k = sim_kernel();
    k.plan_extra =
        R"(, "closing": )" + closing +
        (leave == nullptr ? std::string()
                          : R"(, "leave": ")" + std::string(leave) + "\"");
    conversation_test::Made m = session_operation::kernel_made(k);
    std::string ecus = R"([{"id": "pcm", "rx": "7E8"})";
    for (uint32_t i = 0; i < beside; ++i) {
        char rx[8], tx[8];
        std::snprintf(rx, sizeof rx, "%X", 0x608u + 0x10u * i);
        std::snprintf(tx, sizeof tx, "%X", 0x600u + 0x10u * i);
        ecus += R"(, {"id": "m)" + std::to_string(i) + R"(", "rx": ")" + rx +
                R"(", "tx": ")" + tx + "\"}";
    }
    m.ecus = ecus + "]";
    return m;
}

size_t routine_at(const Bench& b)
{
    return static_cast<size_t>(
        std::find(b.sent.begin(), b.sent.end(), kRoutine) - b.sent.begin());
}

std::vector<int64_t> wakes_after_routine(const Bench& b)
{
    std::vector<int64_t> out;
    for (size_t i = routine_at(b) + 1; i < b.sent.size(); ++i) {
        if (b.sent[i] == kWake) {
            out.push_back(b.sent_at[i]);
        }
    }
    return out;
}

TEST(SessionOperationTest, TheDefaultAndResetLeavesFollowARoutineAtOnce)
{
    struct Row {
        const char* leave;
        Bytes sent;
    };
    const Row rows[] = {
        {nullptr, kWake}, {"default", kWake}, {"reset", kReset}};
    for (const Row& row : rows) {
        SCOPED_TRACE(row.leave == nullptr ? "(none)" : row.leave);
        Bench b;
        b.node.s.kernel.on = true;
        b.node.s.boot.restart.on = true;
        b.node.s.boot.restart.never = true;
        ASSERT_NO_FATAL_FAILURE(
            b.start(made_of(0, R"([{"request": "31 01 02 00"}])", row.leave)));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
        const size_t at = routine_at(b);
        ASSERT_LT(at + 1, b.sent.size());
        EXPECT_GE(b.node.s.boot.restart.answered_us, 0) << "answered 71";
        EXPECT_EQ(b.sent[at + 1], row.sent);
        EXPECT_LT(b.sent_at[at + 1] - b.node.s.boot.restart.answered_us,
                  100 * kMs);
    }
}

TEST(SessionOperationTest, TheFirstAnswerWakesADefaultLeave)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.node.s.boot.restart.on = true;
    b.node.s.boot.restart.never = true;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, kRoutineThenModules, nullptr)));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    size_t polls_at_back = 0;
    for (int i = 0; i < 20000 && b.state().end == ECUIO_OPERATION_END_NONE;
         ++i) {
        b.pass();
        const ecuio_operation::session_run& o = *b.s->operation;
        if (polls_at_back == 0 && o.closing_left_us != 0 &&
            o.mods[o.channel].back) {
            polls_at_back = wakes_after_routine(b).size();
        }
    }
    EXPECT_EQ(b.state().end, ECUIO_OPERATION_END_SAVED);
    EXPECT_EQ(polls_at_back, 2u) << "the leave, then its first poll";
    EXPECT_EQ(b.node.s.boot.restart.restarts, 0u);
}

} // namespace
