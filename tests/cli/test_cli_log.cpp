
#include "test_cli_support.h"
#include "default_pick.h"
#include "log/log_lines.h"

#include "ecuio/profile.h"

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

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
    const std::pair<const char*, const char*> picks[] = {{"--signal", "RPM"},
                                                         {"--pick", "ranked"}};
    for (const auto& pick : picks) {
        Args a({"havne-cli", "log", "mock://x", "out", pick.first, pick.second,
                "--min-sweep", "60000"});
        cli::LogArgs la;
        std::string why;
        ASSERT_TRUE(cli::parse_log(a.argc(), a.argv.data(), la, &why)) << why;
        EXPECT_EQ(la.min_sweep_ms, 60000U);
    }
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
