// File/layer: tests/test_cli_summary.cpp | test_cli, Qt-free, C++17
// Testing: UNIT: CliSummaryTest (test_cli)
//
// cli/summary_lines.h: log's tally of values and intervals, its window,
// the interval buckets and the interval and summary lines.

#include "summary_lines.h"

#include "new_counter.h"

#include "ecuio/core.h"
#include "ecuio/profile.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

/* A session's worker feeding a tally, as log's callbacks do, with the
 * worker's own operator new count read at two frames past its start-up */
struct WorkerRun {
    cli::SummaryTally* tally = nullptr;
    std::atomic<int> frames{0};
    std::atomic<unsigned long> at_from{0};
    std::atomic<unsigned long> at_to{0};
};

/* Three number signals at sparse ids, as a file's own and a base's are */
struct Set {
    ecuio_signal_def_t defs[3];
    ecuio_signal_set_t set;
    Set()
    {
        std::memset(defs, 0, sizeof defs);
        std::memset(&set, 0, sizeof set);
        const char* names[] = {"RPM", "Vehicle Speed", "Boost"};
        const uint16_t ids[] = {12, 40001, 7};
        for (size_t i = 0; i < 3; ++i) {
            defs[i].id = ids[i];
            std::strncpy(defs[i].name, names[i], sizeof defs[i].name - 1);
            defs[i].kind = ECUIO_VALUE_UINT;
            defs[i].message_id = 0x7E8;
        }
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.defs = defs;
        set.count = 3;
    }
};

constexpr uint16_t kRpm = 12;
constexpr uint16_t kSpeed = 40001;
constexpr uint16_t kBoost = 7;

/* One batch at ts_us holding the values of ids */
void feed(cli::SummaryTally& s, uint64_t ts_us, std::vector<uint16_t> ids)
{
    std::vector<ecuio_value_t> v(ids.size());
    for (size_t i = 0; i < ids.size(); ++i) {
        std::memset(&v[i], 0, sizeof v[i]);
        v[i].signal_id = ids[i];
        v[i].kind = ECUIO_VALUE_UINT;
    }
    ecuio_value_batch_t b;
    std::memset(&b, 0, sizeof b);
    b.timestamp_us = ts_us;
    b.count = static_cast<uint32_t>(v.size());
    b.values = v.data();
    s.on_frame();
    s.on_batch(b);
}

constexpr uint64_t ms(uint64_t n)
{
    return n * 1000;
}

template <typename F> std::string text(F fill)
{
    char buf[4096];
    cli::Line l(buf, sizeof buf);
    fill(l);
    EXPECT_TRUE(l.finish());
    return std::string(l.data(), l.size() - 1);
}

bool has(const std::string& s, const char* part)
{
    return s.find(part) != std::string::npos;
}

} // namespace

/* A signal that answered before the window and not since is out of it,
 * and its counts make no part of the summary */
TEST(CliSummaryTest, ASignalQuietSinceTheWindowsStartIsLeftOut)
{
    Set s;
    cli::SummaryTally t(&s.set);
    feed(t, ms(0), {kRpm});
    feed(t, ms(100), {kRpm});
    feed(t, ms(200), {kSpeed});
    feed(t, ms(300), {kSpeed});
    EXPECT_FALSE(cli::in_window(*t.tally_of(kRpm), t.epoch()));
    EXPECT_EQ(t.window_values(), 2u);
    const std::vector<ecuio_signal_key_t> keys;
    const std::string line =
        text([&](cli::Line& l) { cli::summary_line(l, &s.set, keys, {}, t); });
    EXPECT_TRUE(has(line, "\"signals\":1,")) << line;
    EXPECT_TRUE(has(line, "\"values\":2,")) << line;
}

/* With picks only they are counted: a signal decoded beside them (the
 * mock's, a passive bus's) neither counts nor moves the window */
TEST(CliSummaryTest, WithPicksOnlyThePicksAreCounted)
{
    Set s;
    cli::SummaryTally t(&s.set, {kRpm});
    feed(t, ms(0), {kRpm, kSpeed});
    feed(t, ms(100), {kRpm, kSpeed});
    feed(t, ms(150), {kBoost});
    feed(t, ms(200), {kRpm});
    EXPECT_EQ(t.tally_of(kSpeed), nullptr);
    EXPECT_EQ(t.from_us(), ms(0));
    EXPECT_EQ(t.window_values(), 3u);
    EXPECT_EQ(t.tally_of(kRpm)->intervals, 2u);
}

/* The summary's figures: the rates over the window's span, the worst
 * signal by its P50, short_window only under half the span */
TEST(CliSummaryTest, TheSummaryNamesTheWorstSignalAndAShortWindow)
{
    Set s;
    cli::SummaryTally t(&s.set);
    for (uint64_t i = 0; i <= 10; ++i) {
        feed(t, ms(100 * i), {kRpm});
        if (i == 6 || i == 10) {
            feed(t, ms(100 * i), {kSpeed}); /* the window: 600 to 1,000 ms */
        }
    }
    std::vector<ecuio_signal_key_t> keys(3);
    std::memset(keys.data(), 0, keys.size() * sizeof keys[0]);
    std::strncpy(keys[1].text, "car.speed", sizeof keys[1].text - 1);
    const std::string line =
        text([&](cli::Line& l) { cli::summary_line(l, &s.set, keys, {}, t); });
    EXPECT_TRUE(has(line, "\"from_s\":0.6,\"span_s\":0.4,")) << line;
    EXPECT_TRUE(has(line, "\"from_us\":600000,\"to_us\":1000000,")) << line;
    EXPECT_TRUE(has(line, "\"short_window\":true")) << line;
    /* 6 values in 0.4 s (Speed's two, RPM's from 700 ms), 2 signals;
     * RPM's 600 ms came before Speed's first */
    EXPECT_TRUE(has(line, "\"signals\":2,")) << line;
    EXPECT_TRUE(has(line, "\"values\":6,\"values_per_s\":15,"
                          "\"sweeps_per_s\":7.5,\"frames_per_s\":15,"))
        << line;
    /* The median of RPM's 100 and Speed's 400 is the lower; each bucket's
     * top (106.496, 425.984) is held to its signal's maximum */
    EXPECT_TRUE(has(line, "\"p50_ms\":100,\"worst_p50_ms\":400,"
                          "\"worst\":{\"signal\":\"Vehicle Speed\","
                          "\"key\":\"car.speed\"},\"worst_p99_ms\":400}"))
        << line;

    cli::SummaryTally half(&s.set);
    feed(half, ms(0), {kRpm});
    feed(half, ms(500), {kSpeed});
    feed(half, ms(1000), {kSpeed, kRpm});
    const std::string even = text(
        [&](cli::Line& l) { cli::summary_line(l, &s.set, keys, {}, half); });
    EXPECT_FALSE(has(even, "short_window")) << even;
}

/* An interval line: its figures, and null times for one value; two
 * first values in one frame both start the window */
TEST(CliSummaryTest, AnIntervalLineGivesItsSignalsFigures)
{
    Set s;
    cli::SummaryTally t(&s.set);
    feed(t, ms(0), {kRpm, kSpeed});
    feed(t, ms(20), {kRpm});
    feed(t, ms(50), {kRpm});
    const std::string two = text([&](cli::Line& l) {
        cli::interval_line(l, s.defs[0], "obd2.rpm", 32, *t.tally_of(kRpm));
    });
    EXPECT_EQ(two, "{\"type\":\"interval\",\"signal\":\"RPM\",\"key\":"
                   "\"obd2.rpm\",\"values\":3,\"p50_ms\":20.48,\"p99_ms\":30,"
                   "\"min_ms\":20,\"max_ms\":30}");
    const std::string one = text([&](cli::Line& l) {
        cli::interval_line(l, s.defs[1], nullptr, 0, *t.tally_of(kSpeed));
    });
    EXPECT_EQ(one, "{\"type\":\"interval\",\"signal\":\"Vehicle Speed\","
                   "\"key\":null,\"values\":1,\"p50_ms\":null,"
                   "\"p99_ms\":null,\"min_ms\":null,\"max_ms\":null}");

    /* The worker's calls allocate nothing: the table and tallies are made
     * before the start, so a lookup or a restart takes no memory */
    {
        Set wset;
        cli::SummaryTally wt(&wset.set);
        ecuio_value_t v[3];
        std::memset(v, 0, sizeof v);
        v[0].signal_id = kRpm;
        v[1].signal_id = kSpeed;
        v[2].signal_id = 999; /* not in the set */
        ecuio_value_batch_t b;
        std::memset(&b, 0, sizeof b);
        b.count = 3;
        b.values = v;
        const unsigned long before = new_counter::on_this_thread();
        for (uint64_t i = 0; i < 100; ++i) {
            b.timestamp_us = ms(10 * i);
            b.count = i == 50 ? 3 : 1; /* Speed's first value: a restart */
            wt.on_frame();
            wt.on_batch(b);
        }
        EXPECT_EQ(new_counter::on_this_thread(), before);
        EXPECT_EQ(wt.epoch(), 2u);
    }
}
