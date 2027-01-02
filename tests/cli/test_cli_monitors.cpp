#include "test_cli_support.h"
#include "monitor_lines.h"

#include <gtest/gtest.h>

#include <cstring>
#include <string>

namespace {
std::string line_of(const ecuio_monitor_report_t& r)
{
    char buf[cli::kMonitorLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::monitors_line(l, 0x7E8, r);
    return std::string(l.data(), l.size());
}
}

TEST(CliMonitorsTest, EveryOutcomeAndVerdictHasItsWord)
{
    const struct {
        uint8_t outcome;
        const char* word;
    } outcomes[] = {{ECUIO_MONITOR_OK, "ok"},
                    {ECUIO_MONITOR_REFUSED, "refused"},
                    {ECUIO_MONITOR_UNANSWERED, "unanswered"},
                    {ECUIO_MONITOR_UNSENT, "unsent"},
                    {ECUIO_MONITOR_NOT_ALLOWED, "not_allowed"},
                    {ECUIO_MONITOR_NOT_PARSED, "not_parsed"},
                    {200, "none"}};
    for (const auto& o : outcomes) {
        EXPECT_STREQ(cli::monitor_outcome_word(ECUIO_MONITOR_READ_DONE,
                                               o.outcome),
                     o.word);
    }
    EXPECT_STREQ(cli::monitor_outcome_word(ECUIO_MONITOR_READ_WAITING,
                                           ECUIO_MONITOR_OK),
                 "no_answer_in_time");
    EXPECT_STREQ(cli::monitor_verdict_word(ECUIO_MONITOR_VERDICT_NONE), "none");
    EXPECT_STREQ(cli::monitor_verdict_word(ECUIO_MONITOR_VERDICT_FAIL), "fail");
}

TEST(CliMonitorsTest, ARefusedReadNamesTheCodeAndAWaitingOneAsksForMoreTime)
{
    ecuio_monitor_report_t r{};
    r.state = ECUIO_MONITOR_READ_DONE;
    r.outcome = ECUIO_MONITOR_REFUSED;
    r.nrc = 0x31;
    const std::string refused = line_of(r);
    EXPECT_NE(refused.find("\"outcome\":\"refused\""), std::string::npos);
    EXPECT_NE(refused.find("\"nrc\":\"0x31\""), std::string::npos);
    EXPECT_NE(refused.find("\"nrc_name\":"), std::string::npos);

    r.state = ECUIO_MONITOR_READ_WAITING;
    r.outcome = ECUIO_MONITOR_OK;
    const std::string waiting = line_of(r);
    EXPECT_NE(waiting.find("\"outcome\":\"no_answer_in_time\""),
              std::string::npos);
    EXPECT_EQ(waiting.find("\"nrc\""), std::string::npos);
}

TEST(CliMonitorsTest, AnOlderLayoutTestShowsItsRawNumbersAndOneLimit)
{
    ecuio_monitor_test_t t{};
    t.mid = 0x01;
    t.tid = 0x05;
    t.value = 256;
    t.min = 128;
    t.verdict = ECUIO_MONITOR_VERDICT_PASS;
    t.flags = ECUIO_MONITOR_TEST_OLDER | ECUIO_MONITOR_TEST_NO_MAX;
    std::strcpy(t.unit, "V");
    char buf[cli::kMonitorLineBytes];
    cli::Line l(buf, sizeof buf);
    cli::monitor_line(l, 0x7E8, 3, t);
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"type\":\"monitor\",\"rx\":\"0x7E8\",\"read\":3,"
              "\"layout\":\"older\",\"test\":\"0x01\",\"component\":\"0x05\","
              "\"value\":256,\"min\":128,\"max\":null,\"verdict\":\"pass\"}")
        << "no mid, tid, uas or unit";
    t.flags = ECUIO_MONITOR_TEST_OLDER | ECUIO_MONITOR_TEST_NO_MIN;
    t.max = 512;
    cli::Line m(buf, sizeof buf);
    cli::monitor_line(m, 0x7E8, 3, t);
    EXPECT_NE(std::string(m.data(), m.size())
                  .find("\"min\":null,\"max\":512,"),
              std::string::npos);
}
