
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
    EXPECT_TRUE(has(line, "\"signals\":2,")) << line;
    EXPECT_TRUE(has(line, "\"values\":6,\"values_per_s\":15,"
                          "\"sweeps_per_s\":7.5,\"frames_per_s\":15,"))
        << line;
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

