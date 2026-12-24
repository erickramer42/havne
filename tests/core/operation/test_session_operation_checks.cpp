#include "../case_rows.h"
#include "session_operation_support.h"

#include <ecuio/internal.h>

#include <gtest/gtest.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {
using engine_talk_test::Bytes;
using session_operation::Answer;
using session_operation::Bench;

const Bytes kRpm = {0x01, 0x0C};
const Bytes kKmh = {0x01, 0x0D};
constexpr uint32_t kSpeeds =
    ECUIO_OPERATION_CHECK_RPM | ECUIO_OPERATION_CHECK_KMH;

std::vector<Bytes> run_sent(const Bench& b, size_t from)
{
    std::vector<Bytes> out;
    for (size_t i = from; i < b.sent.size(); ++i) {
        if (b.sent[i] != engine_talk_test::kRow &&
            b.sent[i] != engine_talk_test::kKeep) {
            out.push_back(b.sent[i]);
        }
    }
    return out;
}

Bench::Script answering(const Bytes& q, const Bytes& reply)
{
    return [q, reply](const Bytes& asked, size_t, Answer* a) {
        if (asked != q) {
            return false;
        }
        if (!reply.empty()) {
            a->frames = {reply};
        }
        return true;
    };
}

CASE_ROWS(checks_judge, Bench);

CASE_ROW(checks_judge, an_engine_running_ends_the_run_with_only_its_speed_asked,
         b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.script = answering(kRpm, {0x41, 0x0C, 0x0D, 0x48});
    const size_t from = b.sent.size();
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_ENGINE_RUNNING) << v.words;
    EXPECT_STREQ(v.words, "the engine is running (850 rpm): switch it off by "
                          "the key; nothing was read");
    EXPECT_EQ(v.rpm, 850u);
    EXPECT_EQ(v.checks & kSpeeds, ECUIO_OPERATION_CHECK_RPM);
    EXPECT_EQ(run_sent(b, from), std::vector<Bytes>{kRpm});
    EXPECT_TRUE(b.files().empty());
}

CASE_ROW(checks_judge, a_moving_dump_warns_and_reads_on, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.script = answering(kKmh, {0x41, 0x0D, 0x0C});
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_MOVING, 0u);
    EXPECT_EQ(v.kmh, 12u);
}

CASE_ROW(checks_judge, a_moving_vehicle_ends_a_write_before_the_unlock, b)
{
    ecuio_test_operation_write_class(1);
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.script = answering(kKmh, {0x41, 0x0D, 0x0C});
    const size_t from = b.sent.size();
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ecuio_test_operation_write_class(0);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_MOVING) << v.words;
    EXPECT_STREQ(v.words,
                 "the vehicle is moving (12 km/h): nothing was written");
    EXPECT_EQ(v.kmh, 12u);
    EXPECT_EQ(v.rpm, 0u);
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_MOVING, 0u);
    EXPECT_EQ(v.checks & kSpeeds,
              ECUIO_OPERATION_CHECK_RPM | ECUIO_OPERATION_CHECK_KMH);
    EXPECT_EQ(run_sent(b, from), (std::vector<Bytes>{kRpm, kKmh}));
    EXPECT_TRUE(b.files().empty());
}

CASE_ROW(checks_judge, a_speed_unread_asked_twice_ends_the_run_unsent, fixture)
{
    struct Row {
        bool write;
        Bytes unread;
        Bytes reply;
        bool unsent;
        uint32_t end;
        std::vector<Bytes> sent;
    };
    const Row rows[] = {
        {false,
         kRpm,
         {},
         false,
         ECUIO_OPERATION_END_NO_ENGINE_SPEED,
         {kRpm, kRpm}},
        {false,
         kRpm,
         {0x7F, 0x01, 0x12},
         false,
         ECUIO_OPERATION_END_NO_ENGINE_SPEED,
         {kRpm, kRpm}},
        {true,
         kRpm,
         {},
         true,
         ECUIO_OPERATION_END_NO_ENGINE_SPEED,
         {kRpm, kRpm}},
        {true,
         kKmh,
         {0x7F, 0x01, 0x12},
         false,
         ECUIO_OPERATION_END_NO_VEHICLE_SPEED,
         {kRpm, kKmh, kKmh}},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.end);
        ecuio_test_operation_write_class(row.write ? 1 : 0);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        b.script = answering(row.unread, row.reply);
        if (row.unsent) {
            b.unsent = [](const Bytes& q) { return q == kRpm; };
        }
        const size_t from = b.sent.size();
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        ecuio_test_operation_write_class(0);
        EXPECT_EQ(v.end, row.end) << v.words;
        EXPECT_NE(std::string(v.words).find(row.unsent ? "01 0C, never sent"
                                            : row.unread == kRpm
                                                ? "01 0C, sent 2 times"
                                                : "01 0D, sent 2 times"),
                  std::string::npos)
            << v.words;
        EXPECT_EQ(run_sent(b, from), row.sent);
        EXPECT_TRUE(b.files().empty());
    }
}

CASE_ROW(checks_judge, an_unpaired_module_gets_no_run_and_no_unlock, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    const uint32_t tx = b.s->module_tx[0];
    uint32_t& plan_tx = const_cast<ecuio_conversation_part&>(*b.s->conversation)
                            .operations[0]
                            .tx_id;
    ASSERT_EQ(plan_tx, tx);
    for (const uint32_t other : {0x7DFu, 0x18DBE0F1u, 0x7E1u}) {
        b.s->module_tx[0] = other;
        plan_tx = other;
        const size_t from = b.sent.size();
        EXPECT_EQ(b.begin(), ECUIO_ERR_INVALID_ARGUMENT) << other;
        EXPECT_NE(std::string(ecuio_last_error_detail()).find("one module's"),
                  std::string::npos)
            << ecuio_last_error_detail();
        uint32_t wait_ms = 0;
        EXPECT_EQ(ecuio_session_security_unlock(b.s, 0, 0x01, 0, &wait_ms),
                  ECUIO_ERR_INVALID_ARGUMENT)
            << other;
        b.passes(8);
        EXPECT_EQ(b.count(0x01, from) + b.count(0x27, from), 0u);
    }
    b.s->module_tx[0] = tx;
    plan_tx = tx;
}

CASE_ROW(checks_judge, an_envelope_with_nothing_read_logs_a_dash_for_each, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.battery_source = false;
    b.script = [](const Bytes& q, size_t, Answer*) {
        return q.size() == 2 && q[0] == 0x01 &&
               (q[1] == 0x0C || q[1] == 0x0D || q[1] == 0x40 || q[1] == 0x42);
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_NO_ENGINE_SPEED) << v.words;
    const ecuio_run_lines& l = b.s->run_lines;
    ASSERT_GE(l.count, 1u);
    char want[128];
    std::snprintf(want, sizeof want,
                  "run envelope  7E8  battery - mV  rpm -  km/h -  checks %X",
                  static_cast<unsigned>(v.checks));
    EXPECT_STREQ(l.text[0], want);
}

CASE_ROW(checks_judge,
         a_checks_talk_that_never_goes_out_is_given_up_at_the_bound, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    ecuio_engine_session_step(b.e->chans[0], ECUIO_SESSION_STATE_ENTERING);
    const int32_t entry = ecuio_engine_due(b.e.get(), 0, b.now);
    ASSERT_EQ(engine_talk_test::wire(b.e.get(), 0, entry), (Bytes{0x10, 0x03}));
    ecuio_engine_sent(b.e.get(), 0, entry, true, b.now);
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const size_t from = b.sent.size();
    b.pending_entry(24, ECUIO_OPERATION_PHASE_PRECONDITIONS);
    const ecuio_operation_state_t v = b.until_ended(1000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_NO_ENGINE_SPEED) << v.words;
    EXPECT_NE(std::string(v.words).find("never sent"), std::string::npos)
        << v.words;
    EXPECT_EQ(v.checks & kSpeeds, 0u);
    EXPECT_EQ(b.count(0x01, from), 0u);
    EXPECT_EQ(b.count(0x27, from) + b.count(0x23, from), 0u);
    EXPECT_TRUE(b.files().empty());
}

TEST(SessionOperationTest, TheChecksJudgeTheSpeedsBeforeAnythingIsRead)
{
    CASE_ROWS_RUN(checks_judge);
}
} // namespace
