
#include "test_cli_support.h"
#include "default_pick.h"
#include "log_lines.h"

#include "ecuio/profile.h"

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {
std::string why_of(std::vector<std::string> w)
{
    Args a(std::move(w));
    cli::LogArgs la;
    std::string why;
    EXPECT_FALSE(cli::parse_log(a.argc(), a.argv.data(), la, &why));
    return why;
}

struct Set {
    ecuio_signal_def_t defs[4];
    ecuio_signal_set_t set;
    Set()
    {
        std::memset(defs, 0, sizeof defs);
        std::memset(&set, 0, sizeof set);
        const char* names[] = {"RPM", "Vehicle Speed", "Coolant Temp", "VIN"};
        const uint32_t keys[] = {0x410C, 0x410D, 0x4105, 0x4902};
        const uint8_t bits[] = {16, 8, 8, 0};
        for (uint16_t i = 0; i < 4; ++i) {
            defs[i].id = static_cast<uint16_t>(10 + i);
            std::strncpy(defs[i].name, names[i], sizeof defs[i].name - 1);
            defs[i].kind = static_cast<uint8_t>(i == 3 ? ECUIO_VALUE_TEXT
                                                       : ECUIO_VALUE_UINT);
            defs[i].message_id = 0x7E8;
            defs[i].mux_length = 2;
            defs[i].mux_key = keys[i];
            defs[i].start_byte = 2;
            defs[i].bit_length = bits[i];
        }
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.defs = defs;
        set.count = 4;
    }
};

} // namespace

TEST(CliLogTest, AMinimumTimeBetweenSweepsIsTakenWithPicks)
{
    {
        Args a({"havne-cli", "log", "mock://x", "out", "--signal", "RPM",
                "--min-sweep", "250"});
        cli::LogArgs la;
        std::string why;
        ASSERT_TRUE(cli::parse_log(a.argc(), a.argv.data(), la, &why)) << why;
        EXPECT_EQ(la.min_sweep_ms, 250U);
    }
    {
        Args a({"havne-cli", "log", "mock://x", "out", "--signal", "RPM",
                "--min-sweep", "60000"});
        cli::LogArgs la;
        std::string why;
        ASSERT_TRUE(cli::parse_log(a.argc(), a.argv.data(), la, &why)) << why;
        EXPECT_EQ(la.min_sweep_ms, 60000U);
    }
    const std::string range =
        "--min-sweep takes a whole number of ms from 1 to 60000";
    for (const char* bad : {"0", "60001", "-1", "1.5", "x"}) {
        EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "out", "--signal",
                          "RPM", "--min-sweep", bad}),
                  range)
            << bad;
    }
    EXPECT_EQ(
        why_of({"havne-cli", "log", "mock://x", "out", "--min-sweep", "250"}),
        "--min-sweep goes with --signal or --pick ranked: it paces the "
        "picked signals");
    {
        Args a({"havne-cli", "log", "mock://x", "out", "--pick", "ranked",
                "--min-sweep", "250"});
        cli::LogArgs la;
        std::string why;
        ASSERT_TRUE(cli::parse_log(a.argc(), a.argv.data(), la, &why)) << why;
        EXPECT_EQ(la.min_sweep_ms, 250U);
    }
}

TEST(CliLogTest, BadArgumentsSayWhy)
{
    EXPECT_EQ(why_of({"havne-cli", "log"}),
              "log needs a URI and a folder for the recording");
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x"}),
              "log needs a URI and a folder for the recording");
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", ""}),
              "log takes a folder");
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "b"}),
              "log takes a URI and a folder");
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--signal", ""}),
              "--signal takes a signal's name");
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--signal"}),
              "unexpected '--signal'");
    const std::string seconds_why =
        "--seconds takes a whole number from 1 to 31622400";
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--seconds", "0"}),
              seconds_why);
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--seconds", "2s"}),
              seconds_why);
    EXPECT_EQ(
        why_of({"havne-cli", "log", "mock://x", "a", "--seconds", "31622401"}),
        seconds_why);
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--seconds",
                      "18446744073710"}),
              seconds_why);
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--layout", "wide"}),
              "unexpected '--layout'");
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--signals", "s",
                      "--plugin", "p"}),
              "--signals and --plugin each give the profile: one at a time");
    const std::string conditions_why = "--conditions takes one condition file";
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--conditions"}),
              conditions_why);
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--conditions", ""}),
              conditions_why);
    EXPECT_EQ(why_of({"havne-cli", "log", "mock://x", "a", "--conditions",
                      "c.json", "--conditions", "d.json"}),
              conditions_why);
}

TEST(CliLogTest, ThePicksResolveInOrderAndATypoOrARepeatIsRefused)
{
    Set s;
    std::vector<uint16_t> ids;
    std::string why;
    ASSERT_TRUE(cli::resolve_focus(&s.set, {"Coolant Temp", "RPM"}, ids, &why))
        << why;
    EXPECT_EQ(ids, (std::vector<uint16_t>{12, 10}));
    ASSERT_TRUE(cli::resolve_focus(&s.set, {}, ids, &why)) << why;
    EXPECT_TRUE(ids.empty());
    ASSERT_TRUE(cli::resolve_focus(&s.set, {"VIN"}, ids, &why)) << why;
    EXPECT_EQ(ids, (std::vector<uint16_t>{13}));

    EXPECT_FALSE(cli::resolve_focus(&s.set, {"RPM", "Rpm"}, ids, &why));
    EXPECT_EQ(why, "no signal with the key or name 'Rpm'");
    EXPECT_FALSE(
        cli::resolve_focus(&s.set, {"RPM", "Vehicle Speed", "RPM"}, ids, &why));
    EXPECT_EQ(why, "--signal names 'RPM' twice");
    EXPECT_FALSE(cli::resolve_focus(nullptr, {"RPM"}, ids, &why));
    EXPECT_EQ(why, "no signal with the key or name 'RPM'");
}

TEST(CliLogTest,
     TheLoopEndsOnAnInterruptAFailedRecordingAReplaysEndOrTheSeconds)
{
    EXPECT_EQ(cli::log_end_reason(false, false, false, false), nullptr);
    EXPECT_STREQ(cli::log_end_reason(true, false, false, false), "interrupted");
    EXPECT_STREQ(cli::log_end_reason(false, true, false, false),
                 "recording-failed");
    EXPECT_STREQ(cli::log_end_reason(false, false, true, false), "replay-end");
    EXPECT_STREQ(cli::log_end_reason(false, false, false, true), "seconds");
    EXPECT_STREQ(cli::log_end_reason(true, true, true, true), "interrupted");
    EXPECT_STREQ(cli::log_end_reason(false, true, true, true),
                 "recording-failed");
    EXPECT_STREQ(cli::log_end_reason(false, false, true, true), "replay-end");
}

TEST(CliLogTest, AnArmedLogSaysEachRiseInWindowsAndEachReturnToArmed)
{
    cli::ArmedSeen seen;
    cli::ArmedDue d = cli::armed_due(seen, ECUIO_RECORDING_ARMED, 0);
    EXPECT_TRUE(d.armed) << "armed at the start";
    EXPECT_FALSE(d.window);
    d = cli::armed_due(seen, ECUIO_RECORDING_ARMED, 0);
    EXPECT_FALSE(d.armed) << "said once";
    EXPECT_FALSE(d.window);
    d = cli::armed_due(seen, ECUIO_RECORDING_ACTIVE, 1);
    EXPECT_TRUE(d.window) << "a window opened";
    EXPECT_FALSE(d.armed);
    d = cli::armed_due(seen, ECUIO_RECORDING_ACTIVE, 1);
    EXPECT_FALSE(d.window);
    EXPECT_FALSE(d.armed);
    d = cli::armed_due(seen, ECUIO_RECORDING_ARMED, 1);
    EXPECT_TRUE(d.armed) << "the window closed";
    EXPECT_FALSE(d.window);
    d = cli::armed_due(seen, ECUIO_RECORDING_ARMED, 3);
    EXPECT_TRUE(d.window) << "two windows between reads: a jump";
    EXPECT_TRUE(d.armed) << "and armed again after them";
    EXPECT_EQ(seen.windows, 3u);
    d = cli::armed_due(seen, ECUIO_RECORDING_DETACHED, 3);
    EXPECT_FALSE(d.window);
    EXPECT_FALSE(d.armed);
}
