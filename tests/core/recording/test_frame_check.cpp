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

void quiet_then_both(map_detector& d, uint64_t slept)
{
    two_ids(d, 1000000, 1005000);
    d.frame(1900000, 0x100, 0, kByte, 1, slept);
    d.frame(1905000, 0x200, 0, kByte, 1);
    d.frame(1910000, 0x100, 0, kByte, 1);
    d.frame(1915000, 0x200, 0, kByte, 1);
}

}

TEST(LiveCheckTest, AFindingOpensAtItsDeadlineAndSettlesAtItsEnd)
{
    ecuio_check_options_t patient{};
    patient.gap_us = 10000000;
    const struct {
        const char* why;
        ecuio_check_options_t options;
        void (*feed)(map_detector&);
        std::vector<std::string> want;
    } rows[] = {
        {"a stopped id opens its drop",
         {},
         [](map_detector& d) {
             two_ids(d, 3000000, 1005000);
             ASSERT_TRUE(d.finish());
             EXPECT_EQ(d.summary().counts[ECUIO_CHECK_RATE_DROP], 1u);
         },
         {"2+ 512 1005000 0 0 @1105001", "2 512 1005000 1995000 0 @3000000"}},
        {"a gap voids the drops in it",
         {},
         [](map_detector& d) {
             two_ids(d, 1000000, 1005000);
             ASSERT_TRUE(d.advance(2200000));
             two_ids(d, 3000000, 3005000, 2500000);
         },
         {"1+ 0 1005000 0 0 @2005000", "1 0 1005000 1495000 0 @2500000"}},
        {"a drop under way settles at a gap's start",
         {},
         [](map_detector& d) {
             two_ids(d, 1500000, 1005000);
             two_ids(d, 3500000, 0, 3000000);
         },
         {"2+ 512 1005000 0 0 @1105001", "2 512 1005000 495000 0 @1500000",
          "1+ 0 1500000 0 0 @2500000", "1 0 1500000 1500000 0 @3000000"}},
        {"a quiet with no sleep in it",
         {},
         [](map_detector& d) { quiet_then_both(d, 0); },
         {"2+ 256 1000000 0 0 @1100001", "2+ 512 1005000 0 0 @1105001",
          "2 256 1000000 900000 1 @1910000",
          "2 512 1005000 900000 1 @1915000"}},
        {"a sleep voids the deadlines in its quiet",
         {},
         [](map_detector& d) { quiet_then_both(d, 900000); },
         {}},
        {"a restart starts settle and the medians over",
         patient,
         [](map_detector& d) {
             two_ids(d, 3000000, 0);
             ASSERT_TRUE(d.restart(3000000, 0));
             d.frame(3001000, 0x300, 0, kByte, 1);
             d.frame(3400000, 0x100, 0, kByte, 1);
             d.frame(5500000, 0x400, 0, kByte, 1);
         },
         {"3 1024 5500000 0 1 @5500000"}},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.why);
        Found found;
        map_detector d(row.options, false, {}, Found::keep, &found);
        row.feed(d);
        EXPECT_EQ(found.lines, row.want);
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
