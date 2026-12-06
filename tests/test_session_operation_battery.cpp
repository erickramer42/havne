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

CASE_ROW(battery_read,
         a_low_or_high_battery_at_the_start_warns_and_the_run_goes_on, fixture)
{
    const struct {
        uint32_t mv;
        uint32_t warning;
    } cases[] = {
        {10900, ECUIO_OPERATION_CHECK_VOLTS_LOW},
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
        b.battery = [mv](uint32_t nth) { return nth == 1 ? mv : 12600u; };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << c.mv << ": " << v.words;
        EXPECT_EQ(v.checks, kSpeeds | kVolts | c.warning) << c.mv;
        EXPECT_EQ(v.volts_min_mv, std::min(c.mv, 12600u)) << c.mv;
        EXPECT_EQ(v.volts_mv, 12600u) << c.mv;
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

TEST(SessionOperationTest, TheBatteryIsReadAndAnyDropOnlyWarnsADump)
{
    CASE_ROWS_RUN(battery_read);
}
} // namespace
