#include "case_rows.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using engine_talk_test::Bytes;
using session_operation::Answer;
using session_operation::Bench;

constexpr uint32_t kVolts = ECUIO_OPERATION_CHECK_VOLTS;
constexpr uint32_t kSpeeds =
    ECUIO_OPERATION_CHECK_RPM | ECUIO_OPERATION_CHECK_KMH;

CASE_ROWS(battery_read, Bench);

CASE_ROW(battery_read, the_battery_is_read_at_the_start_and_through_the_run, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.battery = [](uint32_t nth) { return nth == 1 ? 12600u : 12350u; };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    b.until_phase(ECUIO_OPERATION_PHASE_PRECONDITIONS);
    EXPECT_EQ(b.state().phase, ECUIO_OPERATION_PHASE_PRECONDITIONS);
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(v.checks, kSpeeds | kVolts);
    EXPECT_EQ(v.rpm, 0u);
    EXPECT_EQ(v.kmh, 0u);
    EXPECT_EQ(v.volts_mv, 12350u);
    EXPECT_EQ(v.volts_min_mv, 12350u);
    EXPECT_GE(b.battery_reads, 3u) << "the start and each step's start";
    for (const Bytes& q : b.sent) {
        EXPECT_FALSE(q == (Bytes{0x01, 0x40}) || q == (Bytes{0x01, 0x42}))
            << "the adapter read it: the module isn't asked";
    }
}

CASE_ROW(battery_read,
         a_low_or_high_battery_at_the_start_warns_and_the_run_goes_on, fixture)
{
    const struct {
        uint32_t mv;
        uint32_t warning;
    } cases[] = {
        {11799, ECUIO_OPERATION_CHECK_VOLTS_LOW},
        {11800, 0},
        {15000, 0},
        {15001, ECUIO_OPERATION_CHECK_VOLTS_HIGH},
        {16400, ECUIO_OPERATION_CHECK_VOLTS_HIGH},
    };
    for (const auto& c : cases) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        const uint32_t mv = c.mv;
        b.battery = [mv](uint32_t) { return mv; };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << c.mv << ": " << v.words;
        EXPECT_EQ(v.checks, kSpeeds | kVolts | c.warning) << c.mv;
        EXPECT_EQ(v.volts_mv, c.mv);
    }
}

CASE_ROW(battery_read, a_drop_under_eleven_volts_warns_and_the_read_goes_on,
         fixture)
{
    for (const uint32_t low : {10999u, 11000u}) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        b.battery = [low](uint32_t nth) { return nth < 2 ? 12600u : low; };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << low << ": " << v.words;
        EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_VOLTS_SAG,
                  low < 11000u ? ECUIO_OPERATION_CHECK_VOLTS_SAG : 0u)
            << low;
        EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_VOLTS_LOW, 0u)
            << "the start's warning is its own";
        EXPECT_EQ(v.volts_min_mv, low);
        EXPECT_EQ(b.files().size(), 1u);
        std::vector<std::string> l;
        for (uint32_t i = 0; i < b.s->run_lines.count; ++i) {
            const std::string line = b.s->run_lines.text[i];
            if (line.rfind("run codes", 0) != 0) {
                l.push_back(line);
            }
        }
        ASSERT_GE(l.size(), 1u);
        EXPECT_EQ(l[0], "run envelope  7E8  battery 12600 mV  rpm 0  km/h 0  "
                        "checks " +
                            std::string(v.checks & 0x40u ? "47" : "7"));
        if (low < 11000u) {
            ASSERT_EQ(l.size(), 2u) << "the sag's line once";
            EXPECT_EQ(l[1], "run battery  10999 mV, under 11000 mV: "
                            "the read goes on");
        } else {
            EXPECT_EQ(l.size(), 1u);
        }
    }
}

CASE_ROW(battery_read, a_line_past_the_logs_room_is_lost, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.battery = [](uint32_t nth) { return nth < 2 ? 12600u : 10999u; };
    ecuio_run_lines& l = b.s->run_lines;
    l.count = ecuio_run_lines::kMost - 1;
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_VOLTS_SAG, 0u);
    EXPECT_EQ(l.count, ecuio_run_lines::kMost);
    EXPECT_EQ(std::string(l.text[ecuio_run_lines::kMost - 1])
                  .rfind("run envelope  7E8  ", 0),
              0u);
}

CASE_ROW(battery_read, a_start_under_the_floor_only_warns, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.battery = [](uint32_t nth) { return nth == 1 ? 10900u : 12600u; };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_VOLTS_LOW, 0u);
    EXPECT_EQ(v.volts_min_mv, 10900u);
}

CASE_ROW(battery_read, no_adapter_reading_asks_the_engine_modules_own, fixture)
{
    struct Row {
        bool source;
        int held;
    };
    for (const Row& row : {Row{true, 0}, Row{false, 0}, Row{true, 12}}) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start());
        b.battery_source = row.source;
        b.battery = [](uint32_t) { return 0u; };
        b.battery_held = row.held;
        const size_t from = b.sent.size();
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_EQ(v.checks,
                  kSpeeds | kVolts | ECUIO_OPERATION_CHECK_VOLTS_FROM_ECU);
        EXPECT_EQ(v.volts_mv, 12600u) << "the parked sim's 01 42";
        std::vector<Bytes> checks;
        for (size_t i = from; i < b.sent.size(); ++i) {
            if (b.sent[i][0] == 0x01 && b.sent[i].size() == 2) {
                checks.push_back(b.sent[i]);
            }
        }
        EXPECT_EQ(checks,
                  (std::vector<Bytes>{
                      {0x01, 0x0C}, {0x01, 0x0D}, {0x01, 0x40}, {0x01, 0x42}}));
    }
}

CASE_ROW(battery_read, no_reading_anywhere_lets_the_run_go_on, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start());
    b.battery_source = false;
    b.script = [](const Bytes& q, size_t, Answer* a) {
        if (q != Bytes{0x01, 0x40}) {
            return false;
        }
        a->frames = {Bytes{0x41, 0x40, 0x80, 0x00, 0x00, 0x00}};
        return true;
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(v.checks, kSpeeds);
    EXPECT_EQ(v.volts_mv, 0u);
    for (const Bytes& q : b.sent) {
        EXPECT_NE(q, (Bytes{0x01, 0x42}));
    }
}

TEST(SessionOperationTest, TheBatteryIsReadAndAnyDropOnlyWarnsADump)
{
    CASE_ROWS_RUN(battery_read);
}

} // namespace
