// File/layer: tests/test_recording_stats.cpp | test_core, Qt-free, C++17
// Testing: UNIT: RecordingStatsTest (test_core)

#include "test_recording_support.h"

// ---- The span's statistics and the step (ADR-0049 section 5) --------------

namespace {

constexpr uint64_t kNone = ECUIO_RECORDING_NONE;

ecuio_recording_stats_t stats_of(const Reader& r, uint32_t signal, uint64_t t0,
                                 uint64_t t1)
{
    ecuio_recording_stats_t st{};
    EXPECT_EQ(ecuio_recording_stats(r.r, &signal, 1, t0, t1, &st), ECUIO_OK);
    return st;
}

uint64_t step_of(const Reader& r, uint32_t signal, uint64_t t,
                 uint32_t direction)
{
    uint64_t at = 0;
    EXPECT_EQ(ecuio_recording_step(r.r, signal, t, direction, &at), ECUIO_OK);
    return at;
}

/* A raw pass over the hour's samples: what ecuio_recording_stats owes */
struct RawStats {
    uint64_t samples = 0;
    uint64_t valued = 0;
    double sum = 0.0;
    double magnitude = 0.0; /* the sum of |x|, for the mean's bound */
    double lowest = NAN;
    double highest = NAN;
    uint64_t lowest_us = kNone;
    uint64_t highest_us = kNone;
    double first = NAN;
    double last = NAN;
};

} // namespace

TEST(RecordingStatsTest, TheMeanLeavesANaNOutAndTakesAnInf)
{
    Folder f;
    f.write("events.log", events_v2({"RPM,number,rpm,0,1"}));
    f.write("signals.csv", std::string(kBom) + rows::kSignalsHeader +
                               "\n"
                               "1100000,RPM,10,rpm\n"
                               "1200000,RPM,nan,rpm\n"
                               "1300000,RPM,30,rpm\n"
                               "2100000,RPM,inf,rpm\n"
                               "2200000,RPM,-inf,rpm\n"
                               "3100000,RPM,5,rpm\n"
                               "3200000,RPM,inf,rpm\n");
    Reader r(f.utf8());
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t rpm = r.index_of("RPM");

    /* A whole second holding a NaN: its rows read again for the mean */
    const ecuio_recording_stats_t nan_second =
        stats_of(r, rpm, 1000000, 1999999);
    EXPECT_EQ(nan_second.samples, 3u) << "the NaN is a sample";
    EXPECT_EQ(nan_second.mean, 20.0) << "and not in the mean";
    EXPECT_EQ(nan_second.lowest, 10.0);
    EXPECT_EQ(nan_second.highest, 30.0);
    EXPECT_EQ(nan_second.highest_us, 1300000u);

    /* An inf and a -inf, no NaN: the second's sum is NaN, so it's read
     * again, and the mean is NaN */
    const ecuio_recording_stats_t both = stats_of(r, rpm, 2000000, 2999999);
    EXPECT_EQ(both.samples, 2u);
    EXPECT_TRUE(std::isnan(both.mean));
    EXPECT_EQ(both.lowest, -HUGE_VAL);
    EXPECT_EQ(both.highest, HUGE_VAL);

    /* An inf alone: the summary's sum is inf, and so is the mean */
    const ecuio_recording_stats_t inf = stats_of(r, rpm, 3000000, 3999999);
    EXPECT_EQ(inf.samples, 2u);
    EXPECT_EQ(inf.mean, HUGE_VAL);
    EXPECT_EQ(inf.highest, HUGE_VAL);
    EXPECT_EQ(inf.highest_us, 3200000u);
    EXPECT_EQ(inf.lowest, 5.0);
}

TEST(RecordingStatsTest, ATextSignalCountsItsSamplesAlone)
{
    Folder f;
    write_span_folder(f);
    Reader r(f.utf8());
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t vin = r.index_of("VIN");
    const uint32_t rpm = r.index_of("RPM");
    const uint32_t both[] = {vin, rpm};
    ecuio_recording_stats_t st[2];
    std::memset(st, 0xAB, sizeof st);
    ASSERT_EQ(ecuio_recording_stats(r.r, both, 2, 0, 6000000, st), ECUIO_OK);
    EXPECT_EQ(st[0].samples, 2u);
    EXPECT_TRUE(std::isnan(st[0].first));
    EXPECT_TRUE(std::isnan(st[0].last));
    EXPECT_TRUE(std::isnan(st[0].lowest));
    EXPECT_TRUE(std::isnan(st[0].highest));
    EXPECT_TRUE(std::isnan(st[0].mean));
    EXPECT_EQ(st[0].lowest_us, kNone);
    EXPECT_EQ(st[0].highest_us, kNone);
    EXPECT_EQ(st[0].flags, 0u);
    EXPECT_EQ(st[0].reserved[2], 0u);
    EXPECT_EQ(st[1].samples, 10u) << "each entry its own signal's";
    EXPECT_EQ(stats_of(r, vin, 600000, 2500000).samples, 1u)
        << "a partial second's text rows read raw";
}

TEST(RecordingStatsTest, StatsRefuseWhatTheyCantAnswer)
{
    Folder f;
    write_span_folder(f);
    Reader r(f.utf8());
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t rpm = r.index_of("RPM");
    const uint32_t past = r.info().signal_count;
    ecuio_recording_stats_t st{};
    EXPECT_EQ(ecuio_recording_stats(nullptr, &rpm, 1, 0, 1, &st),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stats(r.r, nullptr, 1, 0, 1, &st),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stats(r.r, &rpm, 1, 0, 1, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stats(r.r, &rpm, 0, 0, 1, &st),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stats(r.r, &rpm, 1, 5, 5, &st),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stats(r.r, &rpm, 1, 6, 5, &st),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_recording_stats(r.r, &past, 1, 0, 1, &st),
              ECUIO_ERR_INVALID_ARGUMENT);
}

TEST(RecordingStatsTest, AStepFindsTheNextOrTheLastSample)
{
    Folder f;
    write_span_folder(f);
    Reader r(f.utf8());
    ASSERT_EQ(r.rc, ECUIO_OK) << ecuio_last_error_detail();
    const uint32_t rpm = r.index_of("RPM");
    const uint32_t vin = r.index_of("VIN");
    constexpr uint32_t fwd = ECUIO_RECORDING_STEP_FORWARD;
    constexpr uint32_t back = ECUIO_RECORDING_STEP_BACKWARD;
    EXPECT_EQ(step_of(r, rpm, 0, fwd), 500000u);
    EXPECT_EQ(step_of(r, rpm, 500000, fwd), 1000000u) << "strictly after";
    EXPECT_EQ(step_of(r, rpm, 1450000, fwd), 1900000u);
    EXPECT_EQ(step_of(r, rpm, 1900000, fwd), 2000000u)
        << "into the next second";
    EXPECT_EQ(step_of(r, rpm, 4000000, fwd), 5500000u)
        << "past an empty second";
    EXPECT_EQ(step_of(r, rpm, 5500000, fwd), kNone);
    EXPECT_EQ(step_of(r, rpm, 5500000, back), 4000000u);
    EXPECT_EQ(step_of(r, rpm, 5200000, back), 4000000u)
        << "t's second holds only a later sample";
    EXPECT_EQ(step_of(r, rpm, 1000000, back), 500000u) << "strictly before";
    EXPECT_EQ(step_of(r, rpm, 1400000, back), 1000000u);
    EXPECT_EQ(step_of(r, rpm, 500000, back), kNone);
    EXPECT_EQ(step_of(r, rpm, 99000000, back), 5500000u);
    EXPECT_EQ(step_of(r, vin, 700000, fwd), 2600000u) << "a text signal's";
    EXPECT_EQ(step_of(r, vin, 2600000, back), 700000u);

    uint64_t at = 0;
    EXPECT_EQ(ecuio_recording_step(nullptr, rpm, 0, fwd, &at),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_step(r.r, rpm, 0, fwd, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_step(r.r, rpm, 0, 0, &at),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_recording_step(r.r, rpm, 0, 3, &at),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_recording_step(r.r, r.info().signal_count, 0, fwd, &at),
              ECUIO_ERR_INVALID_ARGUMENT);
}
