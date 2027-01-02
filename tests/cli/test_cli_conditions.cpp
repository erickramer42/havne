
#include "test_cli_support.h"
#include "condition_lines.h"
#include "stream/anomaly_lines.h"
#include "stream/line_ring.h"
#include "../temp_name.h"

#include <gtest/gtest.h>

#include <ecuio/internal.h>
#include <ecuio/profile.h>
#include <ecuio/recording.h>

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

} // namespace

TEST(CliConditionTest, TheLinksStateIsWordedAsALinkTermNamesIt)
{
    EXPECT_STREQ(cli::link_state_word(ECUIO_OK), "ok");
    EXPECT_STREQ(cli::link_state_word(ECUIO_ERR_VEHICLE_TIMEOUT), "timeout");
    EXPECT_STREQ(cli::link_state_word(ECUIO_ERR_REQUEST_FAILED),
                 "request_failed");
    EXPECT_STREQ(cli::link_state_word(ECUIO_ERR_TRANSPORT_HARD_FAILURE),
                 "hard_failure");
    EXPECT_STREQ(cli::link_state_word(ECUIO_ERR_RECORDING_CHANGED), "not_ok");
    ecuio_condition_event_t e{};
    e.code = ECUIO_ERR_TRANSPORT_HARD_FAILURE;
    char one[cli::kConditionLineBytes];
    cli::Line line(one, sizeof one);
    cli::condition_event_line(line, e, "k", true);
    const std::string text(line.data(), line.size());
    EXPECT_NE(text.find(",\"term\":0,\"link\":\"hard_failure\"}"),
              std::string::npos)
        << text;
}

TEST(CliConditionTest,
     TheClosedLineCountsLostEventsAndAnArmedOnesWindowsOnlyWhenSome)
{
    {
        char buf[128];
        cli::Line a(buf, sizeof buf);
        cli::recording_closed_line(a, true, 0);
        EXPECT_EQ(std::string(a.data(), a.size()),
                  R"({"type":"recording","state":"closed","whole":true})");
        cli::Line b(buf, sizeof buf);
        cli::recording_closed_line(b, false, UINT64_MAX);
        EXPECT_EQ(std::string(b.data(), b.size()),
                  R"({"type":"recording","state":"closed","whole":false,)"
                  R"("conditions_lost":18446744073709551615})");
    }
    {
        char buf[192];
        ecuio_recorder_state_t st{};
        st.windows = 3;
        cli::Line a(buf, sizeof buf);
        cli::recording_closed_line(a, true, 0, &st);
        EXPECT_EQ(std::string(a.data(), a.size()),
                  R"({"type":"recording","state":"closed","whole":true,)"
                  R"("windows":3})");
        st.preroll_short = 1;
        cli::Line b(buf, sizeof buf);
        cli::recording_closed_line(b, true, 0, &st);
        EXPECT_EQ(std::string(b.data(), b.size()),
                  R"({"type":"recording","state":"closed","whole":true,)"
                  R"("windows":3,"preroll_short":1})");
    }
}

TEST(CliConditionTest, AFullIdTableIsSaidOnTheEndLineAndOnStderr)
{
    char buf[256];
    const auto keys = [&](bool anomalies, bool full, bool judging,
                          uint32_t conditions) {
        cli::Line l(buf, sizeof buf);
        l.raw("{");
        cli::ids_full_keys(l, anomalies, full, judging, conditions);
        return std::string(l.data(), l.size());
    };
    EXPECT_EQ(keys(false, true, false, 3), "{");
    EXPECT_EQ(keys(true, false, false, 0), "{\"check_ids_full\":false");
    EXPECT_EQ(keys(true, true, true, 2),
              "{\"check_ids_full\":true,\"conditions_ids_full\":2");
    EXPECT_EQ(keys(false, false, true, 0), "{\"conditions_ids_full\":0");

    EXPECT_EQ(cli::ids_full_words(false, 0), "");
    EXPECT_EQ(cli::ids_full_words(true, 0),
              "havne-cli: the check's table of 512 IDs is full: frames of new "
              "IDs are counted, not judged");
    EXPECT_EQ(cli::ids_full_words(true, 1),
              "havne-cli: the check's table of 512 IDs is full: frames of new "
              "IDs are counted, not judged; 1 condition reads that table");
    EXPECT_NE(cli::ids_full_words(false, 2).find("2 conditions read"),
              std::string::npos);

    ecuio_condition_state_t states[3] = {};
    states[0].flags = ECUIO_CONDITION_IDS_FULL | ECUIO_CONDITION_UNAVAILABLE;
    states[2].flags = ECUIO_CONDITION_IDS_FULL;
    EXPECT_EQ(cli::conditions_ids_full(states, 3), 2u);
    EXPECT_EQ(cli::conditions_ids_full(states, 0), 0u);
}

namespace {
} // namespace
