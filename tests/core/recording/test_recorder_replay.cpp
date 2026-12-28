
#include "test_recorder_support.h"

namespace {
constexpr uint32_t kFrameRecord = 65;
constexpr uint32_t kExactRing = 7 * kFrameRecord;

ecuio_request_timing_t published_row(uint8_t pid, uint32_t answered)
{
    ecuio_request_timing_t r{};
    r.length = 2;
    r.request[0] = 0x01;
    r.request[1] = pid;
    r.answered = answered;
    return r;
}

struct TimedRow {
    uint64_t ms;
    std::string rest;
};

TimedRow timed_row(const std::string& line)
{
    const size_t comma = line.find(',');
    const std::string secs = line.substr(0, comma);
    const size_t dot = secs.find('.');
    EXPECT_NE(dot, std::string::npos) << line;
    if (comma == std::string::npos || dot == std::string::npos)
        return TimedRow{0, line};
    return TimedRow{std::stoull(secs.substr(0, dot)) * 1000 +
                        std::stoull(secs.substr(dot + 1)),
                    line.substr(comma)};
}

void expect_between(const TimedRow& row, uint64_t before, uint64_t attached,
                    uint64_t from, uint64_t to)
{
    const uint64_t us = row.ms * 1000;
    EXPECT_LE(us, to - before + 500) << row.ms << " ms" << row.rest;
    if (from > attached + 500) {
        EXPECT_GE(us, from - attached - 500) << row.ms << " ms" << row.rest;
    }
}
} // namespace

TEST(RecorderTest, AReplayThatStopsEarlySaysSoInALinkLine)
{
    {
        SCOPED_TRACE("a replay that stops early says so in a link line");
        Root root;
        fs::create_directories(root.path);
        const fs::path csv = root.path / "source.csv";
        const auto write = [&](int rows, const char* tail) {
            std::string text = "host_us,timestamp_us,id,flags,data\n";
            for (int i = 0; i < rows; ++i) {
                const std::string t = std::to_string(5000000 + 100000 * i);
                text += t + "," + t + ",0x7E8,0x0,41 0C 1F 40\n";
            }
            text += tail;
            std::ofstream(csv, std::ios::binary) << text;
        };
        write(5, "");
        const std::string uri =
            "replay://" + csv.generic_u8string() + "?speed=max";
        Recording rec(root, uri.c_str());
        ASSERT_NE(rec.recorder, nullptr);
        write(3, "5300000,5300000,0x7E8,0x0,41 0");
        ASSERT_EQ(ecuio_session_start(rec.session), ECUIO_OK);
        int32_t last = ECUIO_OK;
        uint32_t episodes = 0;
        ASSERT_TRUE(eventually(
            [&] {
                ecuio_session_get_error_state(rec.session, &last, &episodes);
                return last != ECUIO_OK;
            },
            3000));
        ASSERT_EQ(rec.finish(), ECUIO_OK);
        const std::vector<EventLine> links =
            events_of(rec.file("events.log"), "link");
        ASSERT_EQ(links.size(), 1u);
        EXPECT_EQ(links[0].text,
                  "replay stopped: its recording changed after it "
                  "was opened (state 16, 1 episode)");
    }
    {
        SCOPED_TRACE("a state still carried at the end is written");
        register_profile();
        Root root;
        Recording rec(root, "mock://carried?profile=rec-test", kExactRing);
        ASSERT_NE(rec.recorder, nullptr);
        link_health h(rec.session->last_error, rec.session->error_count,
                      rec.session->record_link.get());
        ASSERT_NO_FATAL_FAILURE(hold_writer(rec.recorder));
        for (int i = 0; i < 100; ++i) {
            dispatch(rec.session, kNumberId,
                     std::string(1, static_cast<char>(i)));
        }
        link_on_write(h, false);
        ecuio_recorder_state_t st{};
        ASSERT_EQ(ecuio_recorder_get_state(rec.recorder, &st), ECUIO_OK);
        const uint64_t dropped = st.records_dropped;
        ASSERT_EQ(dropped, 93u) << "the ring full to its last byte";
        ASSERT_EQ(rec.finish(), ECUIO_OK);

        const std::string events = rec.file("events.log");
        const std::vector<EventLine> links = events_of(events, "link");
        ASSERT_EQ(links.size(), 1u) << events;
        EXPECT_EQ(links[0].text, "requests failing (state 10, 1 episode)");
        const size_t drop_at = events.find("  drop  the recording dropped " +
                                           std::to_string(dropped) + " frames");
        ASSERT_NE(drop_at, std::string::npos) << events;
        EXPECT_LT(drop_at, events.find("  end  ")) << events;
    }
}

TEST(RecorderTest, AReplayReadsAFlagsLineBehindAHeaderLineUpToItsCap)
{
    const auto flags_after = [](size_t line_bytes) {
        Root root;
        const fs::path source = root.path / "source";
        fs::create_directories(source);
        std::ofstream(source / "frames.csv", std::ios::binary)
            << "host_us,timestamp_us,id,flags,data\n"
               "5000000,5000000,0x7E8,0x0,41 0C 1F 40\n"
               "5100000,5100000,0x7E8,0x0,41 0C 1F 40\n";
        std::ofstream(source / "events.log", std::ios::binary)
            << "ecuio session recording, format 4 (ADR-0049)\n"
            << "uri  mock://" << std::string(line_bytes - 12, 'u') << "\n"
            << "frame flags  complete\n\n";
        const std::string uri = "replay://" +
                                (source / "frames.csv").generic_u8string() +
                                "?speed=max";
        Recording rec(root, uri.c_str());
        EXPECT_NE(rec.recorder, nullptr);
        EXPECT_EQ(rec.finish(), ECUIO_OK);
        return rec.file("events.log").find("\nframe flags  complete\n") !=
               std::string::npos;
    };
    EXPECT_TRUE(flags_after(1000)) << "a long line is read through";
    EXPECT_TRUE(flags_after(1086)) << "the longest line the reader holds";
    EXPECT_FALSE(flags_after(1087)) << "one byte more is no header line";
}

TEST(RecorderTest, ARingDropFlagsTheNextFrameAndEndsTheCompleteHeader)
{
    register_profile();
    Root root;
    Recording rec(root, "mock://carried?profile=rec-test", kExactRing);
    ASSERT_NE(rec.recorder, nullptr);
    ASSERT_NO_FATAL_FAILURE(hold_writer(rec.recorder));
    for (int i = 0; i < 10; ++i) {
        dispatch(rec.session, kNumberId, std::string(1, static_cast<char>(i)));
    }
    ecuio_recorder_state_t st{};
    ASSERT_EQ(ecuio_recorder_get_state(rec.recorder, &st), ECUIO_OK);
    ASSERT_EQ(st.records_dropped, 3u);
    ecuio_recorder_test_hold(rec.recorder, 0);
    ASSERT_TRUE(eventually(
        [&] {
            ecuio_recorder_get_state(rec.recorder, &st);
            return st.frame_rows == 7;
        },
        10000));
    const uint64_t woke = ecuio_recorder_test_wakes(rec.recorder);
    ASSERT_TRUE(eventually(
        [&] { return ecuio_recorder_test_wakes(rec.recorder) >= woke + 2; },
        10000))
        << "the writer's pass ended, the ring is free";
    dispatch(rec.session, kNumberId, std::string(1, 'x'));
    dispatch(rec.session, kNumberId, std::string(1, 'y'));
    ASSERT_EQ(rec.finish(), ECUIO_OK);

    const std::string events = rec.file("events.log");
    EXPECT_NE(events.find("\nframe flags  overflow\n"), std::string::npos)
        << events;
    EXPECT_EQ(events.find("frame flags  complete"), std::string::npos);
    EXPECT_NE(events.find("  drop  the recording dropped 3 frames"),
              std::string::npos)
        << events;
    std::vector<std::string> rows = lines_of(rec.file("frames.csv"));
    ASSERT_EQ(rows.size(), 10u) << "the header and nine frames";
    for (size_t i = 1; i < rows.size(); ++i) {
        const std::string flags = i == 8 ? ",0x80," : ",0x0,";
        EXPECT_NE(rows[i].find(flags), std::string::npos)
            << i << ": " << rows[i];
    }
}

TEST(RecorderTest, ReplyTimingGoesToLatencyCsvEveryTenSeconds)
{
    {
        SCOPED_TRACE("reply timing goes to latency csv every ten seconds");
        Root root;
        const uint64_t before = ecuio_clock_us();
        Recording rec(root, "mock://timing");
        const uint64_t attached = ecuio_clock_us();
        ASSERT_NE(rec.recorder, nullptr);
        ecuio_record_link* link = rec.session->record_link.get();
        ecuio_session_timing_t t{};
        t.interval_clock = ECUIO_TIMING_CLOCK_HOST;
        ecuio_request_timing_t rows[2] = {published_row(0x0C, 5),
                                          published_row(0x0D, 0)};
        rows[0].timeouts = 1;
        rows[0].flags = ECUIO_TIMING_LATENCY_P99;
        rows[0].latency_p50_us = 12000;
        rows[0].latency_p99_us = 14000;
        rows[0].latency_max_us = 15000;
        rows[0].intervals = 4;
        rows[0].interval_p50_us = 100000;
        rows[0].interval_max_us = 120000;

        uint64_t from[5], to[5];
        const auto publish = [&](int k, bool final) {
            from[k] = ecuio_clock_us();
            ecuio_record_timing(link, t, rows, 2, final);
            to[k] = ecuio_clock_us();
        };
        t.snapshot_us = 5000000;
        publish(0, false);
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        EXPECT_FALSE(fs::exists(fs::u8path(rec.folder) / "latency.csv"));
        t.snapshot_us = 10000000;
        publish(1, false);
        rows[0].answered = 6;
        t.snapshot_us = 12000000;
        publish(2, false);
        rows[1].refused = 1;
        t.snapshot_us = 20400000;
        publish(3, false);
        rows[1].refused = 2;
        t.snapshot_us = 21000000;
        publish(4, true);
        ASSERT_EQ(rec.finish(), ECUIO_OK);

        const std::vector<std::string> got = lines_of(rec.file("latency.csv"));
        ASSERT_EQ(got.size(), 5u) << rec.file("latency.csv");
        EXPECT_EQ(got[0], ECUIO_TIMING_COLUMNS);
        struct Want {
            int call;
            const char* rest;
        };
        const Want want[4] = {
            {1, ",0x7E8,01 "
                "0C,5,0,1,0,12000,14000,,15000,4,0,100000,,,120000,host"},
            {3, ",0x7E8,01 "
                "0C,6,0,1,0,12000,14000,,15000,4,0,100000,,,120000,host"},
            {3, ",0x7E8,01 0D,0,1,0,0,0,,,0,0,0,,,,,host"},
            {4, ",0x7E8,01 0D,0,2,0,0,0,,,0,0,0,,,,,host"},
        };
        uint64_t last_ms = 0;
        for (int i = 0; i < 4; ++i) {
            const TimedRow row = timed_row(got[i + 1]);
            EXPECT_EQ(row.rest, want[i].rest);
            expect_between(row, before, attached, from[want[i].call],
                           to[want[i].call]);
            EXPECT_GE(row.ms, last_ms) << got[i + 1];
            last_ms = row.ms;
        }
    }
    {
        SCOPED_TRACE("the final timing waits a second for room");
        register_profile();
        Root root;
        Recording rec(root, "mock://final?profile=rec-test", 512, nullptr, {},
                      0, false);
        ASSERT_NE(rec.recorder, nullptr);
        const uint64_t attach_from = ecuio_clock_us();
        rec.attach();
        const uint64_t attach_to = ecuio_clock_us();
        ecuio_record_link* link = rec.session->record_link.get();
        ecuio_session_timing_t t{};
        t.snapshot_us = 3000000;
        const ecuio_request_timing_t row = published_row(0x0C, 3);
        const auto fill = [&] {
            for (int i = 0; i < 100; ++i) {
                dispatch(rec.session, kNumberId,
                         std::string(1, static_cast<char>(i)));
            }
        };

        ASSERT_NO_FATAL_FAILURE(hold_writer(rec.recorder));
        fill();
        ecuio_recorder_state_t st{};
        ecuio_recorder_get_state(rec.recorder, &st);
        const uint64_t frames_dropped = st.records_dropped;
        uint64_t released_at = 0;
        std::thread release([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            released_at = ecuio_clock_us();
            ecuio_recorder_test_hold(rec.recorder, 0);
        });
        auto begun = std::chrono::steady_clock::now();
        const uint64_t called = ecuio_clock_us();
        ecuio_record_timing(link, t, &row, 1, true);
        const uint64_t returned = ecuio_clock_us();
        const auto waited = std::chrono::steady_clock::now() - begun;
        release.join();
        EXPECT_GE(waited, std::chrono::milliseconds(150));
        EXPECT_LT(waited, std::chrono::milliseconds(1000));
        ecuio_recorder_get_state(rec.recorder, &st);
        EXPECT_EQ(st.records_dropped, frames_dropped) << "the snapshot went in";

        ASSERT_TRUE(eventually(
            [&] {
                ecuio_recorder_get_state(rec.recorder, &st);
                return st.frame_rows == 100 - frames_dropped;
            },
            2000));
        ASSERT_NO_FATAL_FAILURE(hold_writer(rec.recorder));
        fill();
        ecuio_recorder_get_state(rec.recorder, &st);
        const uint64_t before = st.records_dropped;
        begun = std::chrono::steady_clock::now();
        ecuio_record_timing(link, t, &row, 1, true);
        EXPECT_GE(std::chrono::steady_clock::now() - begun,
                  std::chrono::milliseconds(950));
        ecuio_recorder_get_state(rec.recorder, &st);
        EXPECT_EQ(st.records_dropped, before + 1) << "no room came";
        ecuio_recorder_test_hold(rec.recorder, 0);
        ASSERT_EQ(rec.finish(), ECUIO_OK);
        const std::vector<std::string> got = lines_of(rec.file("latency.csv"));
        ASSERT_EQ(got.size(), 2u);
        const TimedRow timed = timed_row(got[1]);
        EXPECT_EQ(timed.rest.rfind(",0x7E8,01 0C,3,", 0), 0u) << got[1];
        expect_between(timed, attach_from, attach_to, called, returned);
        EXPECT_LT(timed.ms * 1000 + 500, released_at - attach_to) << got[1];
    }
}
