#include "ecuio/conditions.h"
#include "frame_check.h"
#include "recording/recording_check.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace check = ecuio_check;

namespace {

struct Found {
    std::vector<std::string> lines;

    static bool keep(const ecuio_check_finding_t& f, uint64_t term, void* user)
    {
        const bool open = (f.flags & ECUIO_CHECK_FINDING_OPEN) != 0;
        static_cast<Found*>(user)->lines.push_back(
            std::to_string(f.kind) + (open ? "+ " : " ") +
            std::to_string(f.arbitration_id) + " " + std::to_string(f.at_us) +
            " " + std::to_string(f.length_us) + " " + std::to_string(f.count) +
            " @" + std::to_string(term));
        return true;
    }
};

using map_detector = check::detector<check::map_store>;

const uint8_t kByte[1] = {0};

void two_ids(map_detector& d, uint64_t a_end, uint64_t b_end, uint64_t from = 0)
{
    for (uint64_t t = from; t <= (std::max)(a_end, b_end); t += 10000) {
        if (t <= a_end) {
            d.frame(t, 0x100, 0, kByte, 1);
        }
        if (t + 5000 <= b_end) {
            d.frame(t + 5000, 0x200, 0, kByte, 1);
        }
    }
}

}

TEST(LiveCheckTest, AStoppedIdOpensItsDropAtItsDeadline)
{
    Found found;
    map_detector d(ecuio_check_options_t{}, false, {}, Found::keep, &found);
    two_ids(d, 3000000, 1005000);
    ASSERT_TRUE(d.finish());
    const std::vector<std::string> want = {
        "2+ 512 1005000 0 0 @1105001",
        "2 512 1005000 1995000 0 @3000000",
    };
    EXPECT_EQ(found.lines, want);
    EXPECT_EQ(d.summary().counts[ECUIO_CHECK_RATE_DROP], 1u);
}

TEST(LiveCheckTest, AGapOpensAtItsDeadlineAndVoidsTheDropsInIt)
{
    Found found;
    map_detector d(ecuio_check_options_t{}, false, {}, Found::keep, &found);
    two_ids(d, 1000000, 1005000);
    ASSERT_TRUE(d.advance(2200000));
    two_ids(d, 3000000, 3005000, 2500000);
    const std::vector<std::string> want = {
        "1+ 0 1005000 0 0 @2005000",
        "1 0 1005000 1495000 0 @2500000",
    };
    EXPECT_EQ(found.lines, want);
}

TEST(LiveCheckTest, ADropUnderWaySettlesAtAGapsStart)
{
    Found found;
    map_detector d(ecuio_check_options_t{}, false, {}, Found::keep, &found);
    two_ids(d, 1500000, 1005000);
    two_ids(d, 3500000, 0, 3000000);
    const std::vector<std::string> want = {
        "2+ 512 1005000 0 0 @1105001",
        "2 512 1005000 495000 0 @1500000",
        "1+ 0 1500000 0 0 @2500000",
        "1 0 1500000 1500000 0 @3000000",
    };
    EXPECT_EQ(found.lines, want);
}

TEST(LiveCheckTest, ASleepVoidsTheDeadlinesInItsQuiet)
{
    for (const uint64_t slept : {uint64_t{0}, uint64_t{900000}}) {
        Found found;
        map_detector d(ecuio_check_options_t{}, false, {}, Found::keep, &found);
        two_ids(d, 1000000, 1005000);
        d.frame(1900000, 0x100, 0, kByte, 1, slept);
        d.frame(1905000, 0x200, 0, kByte, 1);
        d.frame(1910000, 0x100, 0, kByte, 1);
        d.frame(1915000, 0x200, 0, kByte, 1);
        if (slept == 0) {
            const std::vector<std::string> want = {
                "2+ 256 1000000 0 0 @1100001",
                "2+ 512 1005000 0 0 @1105001",
                "2 256 1000000 900000 1 @1910000",
                "2 512 1005000 900000 1 @1915000",
            };
            EXPECT_EQ(found.lines, want);
        } else {
            EXPECT_TRUE(found.lines.empty()) << found.lines.front();
        }
    }
}

TEST(LiveCheckTest, AnIdPastTheTableIsCountedNotJudged)
{
    Found found;
    ecuio_check_options_t o{};
    o.gap_us = 10000000;
    check::detector<check::table_store> d(o, false, {}, Found::keep, &found);
    for (uint32_t id = 0; id <= ECUIO_CHECK_SESSION_IDS; ++id) {
        d.frame(1000 + id, id, 0, kByte, 1);
    }
    EXPECT_EQ(d.summary().ids, ECUIO_CHECK_SESSION_IDS);
    EXPECT_NE(d.summary().flags & ECUIO_CHECK_IDS_FULL, 0u);
    d.frame(3000000, 0x7FF, 0, kByte, 1);
    EXPECT_TRUE(found.lines.empty()) << found.lines.front();
}

TEST(LiveCheckTest, ARestartStartsSettleAndTheMediansOver)
{
    Found found;
    ecuio_check_options_t o{};
    o.gap_us = 10000000;
    map_detector d(o, false, {}, Found::keep, &found);
    two_ids(d, 3000000, 0);
    ASSERT_TRUE(d.restart(3000000, 0));
    d.frame(3001000, 0x300, 0, kByte, 1);
    d.frame(3400000, 0x100, 0, kByte, 1);
    EXPECT_TRUE(found.lines.empty()) << found.lines.front();
    d.frame(5500000, 0x400, 0, kByte, 1);
    ASSERT_EQ(found.lines.size(), 1u);
    EXPECT_EQ(found.lines[0], "3 1024 5500000 0 1 @5500000");
}

TEST(LiveCheckTest, TheRecordingCheckPassesOnSettledFindingsAlone)
{
    std::vector<std::string> got;
    const auto keep = [](const ecuio_check_finding_t& f, void* user) {
        static_cast<std::vector<std::string>*>(user)->push_back(
            std::to_string(f.kind) + " " + std::to_string(f.flags));
        return true;
    };
    check::checker c(ecuio_check_options_t{}, {}, false, keep, &got);
    for (uint64_t t = 0; t <= 3000000; t += 10000) {
        c.frame(t, 0x100, 0, kByte, 1);
        if (t <= 1000000) {
            c.frame(t + 5000, 0x200, 0, kByte, 1);
        }
    }
    ASSERT_TRUE(c.finish());
    const std::vector<std::string> want = {"2 0"};
    EXPECT_EQ(got, want);
}
