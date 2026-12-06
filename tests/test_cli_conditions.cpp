
#include "test_cli_support.h"
#include "condition_lines.h"
#include "line_ring.h"
#include "temp_name.h"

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
std::string why_of(std::vector<std::string> w)
{
    Args a(std::move(w));
    cli::ConditionsCheckArgs args;
    std::string why;
    EXPECT_FALSE(
        cli::parse_conditions_check(a.argc(), a.argv.data(), &args, &why));
    return why;
}

struct Loaded {
    ecuio_condition_set_t* set = nullptr;
    explicit Loaded(const std::string& json)
    {
        EXPECT_EQ(ecuio_condition_set_load(json.data(), json.size(), &set),
                  ECUIO_OK)
            << ecuio_last_error_detail();
    }
    ~Loaded() { ecuio_condition_set_free(set); }
    Loaded(const Loaded&) = delete;
    Loaded& operator=(const Loaded&) = delete;
};

const ecuio_signal_set_t* obd2()
{
    const ecuio_signal_set_t* set = nullptr;
    EXPECT_EQ(ecuio_profile_lookup("obd2", &set), ECUIO_OK);
    return set;
}

} // namespace

TEST(CliConditionTest, ChecksBadFormsAreUsage)
{
    EXPECT_EQ(why_of({}), "conditions check takes a condition file");
    EXPECT_EQ(why_of({""}), "conditions check takes a condition file");
    EXPECT_EQ(why_of({"--profile", "obd2"}),
              "conditions check takes a condition file");
    EXPECT_EQ(why_of({"a.json", "b.json"}), "conditions check takes one file");
    EXPECT_EQ(why_of({"a.json", "--signals"}),
              "--signals takes one signal file");
    EXPECT_EQ(why_of({"a.json", "--signals", ""}),
              "--signals takes one signal file");
    EXPECT_EQ(why_of({"a.json", "--signals", "s.json", "--signals", "t.json"}),
              "--signals takes one signal file");
    EXPECT_EQ(why_of({"a.json", "--profile"}),
              "--profile takes one profile name");
    EXPECT_EQ(why_of({"a.json", "--profile", "obd2", "--profile", "mock"}),
              "--profile takes one profile name");
    EXPECT_EQ(
        why_of({"a.json", "--signals", "s.json", "--profile", "obd2"}),
        "conditions check takes one of --signals, --profile and --plugin");
    EXPECT_EQ(
        why_of({"a.json", "--plugin", "p", "--profile", "obd2"}),
        "conditions check takes one of --signals, --profile and --plugin");
    EXPECT_EQ(
        why_of({"a.json", "--plugin", "p", "--signals", "s.json"}),
        "conditions check takes one of --signals, --profile and --plugin");
    EXPECT_EQ(why_of({"a.json", "--plugin"}), "--plugin takes one package");
    EXPECT_EQ(why_of({"a.json", "--plugin", "p", "--plugin", "q"}),
              "--plugin takes one package");
    EXPECT_EQ(why_of({"a.json", "--plugin", "p", "--variant"}),
              "--variant takes one variant's id");
    EXPECT_EQ(why_of({"a.json", "--variant", "base"}),
              "--variant names a --plugin's variant");
    EXPECT_EQ(why_of({"a.json", "--profile", "obd2", "--variant", "base"}),
              "--variant names a --plugin's variant");
    EXPECT_EQ(why_of({"a.json", "--package", "p"}), "unexpected '--package'");
    EXPECT_EQ(why_of({"--", "a.json"}), "unexpected '--'");
}

TEST(CliConditionTest, AFramesEventsAreWrittenOrCounted)
{
    ecuio_condition_event_t events[3] = {};
    events[0].condition = 1;
    events[0].state = ECUIO_CONDITION_ON;
    events[0].flags = ECUIO_CONDITION_FIRED;
    events[1].condition = 0;
    events[2].condition = 1;
    const std::vector<std::string> keys = {"hot", "revs"};
    std::vector<std::string> lines;
    int refuse = -1; /* the push to refuse, counted from 0 */
    const auto push = [&lines, &refuse](const char* line, size_t n) {
        if (static_cast<int>(lines.size()) == refuse) {
            refuse = -2;
            return false;
        }
        lines.emplace_back(line, n);
        return true;
    };
    const auto keys_written = [&lines] {
        std::string out;
        for (const std::string& l : lines) {
            const size_t at = l.find("\"key\":\"") + 7;
            out += l.substr(at, l.find('"', at) - at) + " ";
        }
        lines.clear();
        return out;
    };

    EXPECT_EQ(cli::write_condition_events(events, 3, keys, true, false, push),
              0u);
    EXPECT_EQ(keys_written(), "revs hot revs ");
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, false, false, push),
              3u);
    EXPECT_EQ(keys_written(), "");
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, false, true, push),
              0u);
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, true, true, push),
              0u);
    EXPECT_EQ(keys_written(), "");
    refuse = 1;
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, true, false, push),
              1u);
    EXPECT_EQ(keys_written(), "revs revs ");
    events[1].condition = 2;
    EXPECT_EQ(cli::write_condition_events(events, 3, keys, true, false, push),
              1u);
    EXPECT_EQ(keys_written(), "revs revs ");
    EXPECT_EQ(cli::write_condition_events(events, 0, keys, false, false, push),
              0u);
}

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

namespace {
} // namespace
