// File/layer: tests/test_bench_load_judge.cpp | GTest, UNIT tier, headless CI job
// Testing: UNIT: BenchLoadJudgeTest (test_core)

#include <gtest/gtest.h>

#include "bench_load_judge.h"

using bench_judge::best;
using bench_judge::kRecordedLoopShareLinux;
using bench_judge::kRecordedLoopShareOther;
using bench_judge::recordedShare;
using bench_judge::recordedShareHolds;

namespace {

// A typical Linux runner: about 330,000 frames a second unrecorded, the
// recorded run at the 0.86 median of CI's linux-build runs
const std::vector<double> kUnrecorded = {330000.0, 322000.0, 328000.0};

std::vector<double> recordedAt(double share)
{
    return {330000.0 * share, 322000.0 * share * 0.97, 328000.0 * share * 0.98};
}

}  // namespace

TEST(BenchLoadJudgeTest, EachSideTakesItsBestRunAndTheShareMeetsItsFloor)
{
    EXPECT_DOUBLE_EQ(kRecordedLoopShareLinux, 0.66);
    EXPECT_DOUBLE_EQ(kRecordedLoopShareOther, 0.6);
#if defined(__linux__) && !defined(__ANDROID__)
    EXPECT_DOUBLE_EQ(bench_judge::minRecordedLoopShare(), kRecordedLoopShareLinux);
#else
    EXPECT_DOUBLE_EQ(bench_judge::minRecordedLoopShare(), kRecordedLoopShareOther);
#endif
    EXPECT_DOUBLE_EQ(best({100.0, 300.0, 200.0}), 300.0);

    struct Row {
        const char* why;
        std::vector<double> recorded;
        std::vector<double> unrecorded;
        double floor;
        bool holds;
    };
    const Row rows[] = {
        {"a typical runner", recordedAt(0.86), kUnrecorded,
         kRecordedLoopShareLinux, true},
        {"the lowest single run CI has read", recordedAt(0.69), kUnrecorded,
         kRecordedLoopShareLinux, true},
        {"a loaded runner's 0.67 before its best of three",
         {0.67 * 330000.0, 0.69 * 330000.0, 0.68 * 330000.0},
         kUnrecorded,
         kRecordedLoopShareLinux,
         true},
        {"a quarter off the median, Linux", recordedAt(0.86 * 0.75),
         kUnrecorded, kRecordedLoopShareLinux, false},
        {"a quarter off the median, the other floor", recordedAt(0.86 * 0.75),
         kUnrecorded, kRecordedLoopShareOther, true},
        {"a fifth off the median", recordedAt(0.86 * 0.85), kUnrecorded,
         kRecordedLoopShareLinux, true},
        {"one slow recorded run of three",
         {150000.0, 290000.0, 140000.0},
         kUnrecorded,
         kRecordedLoopShareLinux,
         true},
        {"one slow unrecorded run lifts nothing",
         {150000.0, 160000.0, 140000.0},
         {330000.0, 150000.0, 150000.0},
         kRecordedLoopShareLinux,
         false},
        {"no unrecorded rate", {1.0}, {}, kRecordedLoopShareOther, false},
    };
    for (const Row& r : rows) {
        EXPECT_EQ(recordedShareHolds(recordedShare(r.recorded, r.unrecorded),
                                     r.floor),
                  r.holds)
            << r.why;
    }
    EXPECT_TRUE(recordedShareHolds(0.66, 0.66));
    EXPECT_FALSE(recordedShareHolds(0.6599, 0.66));
    EXPECT_DOUBLE_EQ(recordedShare({1.0}, {}), 0.0);
    EXPECT_DOUBLE_EQ(recordedShare({1.0}, {0.0}), 0.0);
}
