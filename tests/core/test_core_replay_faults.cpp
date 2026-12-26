
#include "core_test_support.h"
#include "../test_paths.h"

using namespace core_test;

namespace {
struct FaultedRun {
    std::vector<ecuio_frame_t> frames;
    ecuio_replay_faults_t counts{};
    uint32_t info_flags = 0;
};
} // namespace

TEST(CoreTest, ReplayFaultsStallThePace)
{
    TempRecording rec(paced_rows(3, 10000));
    ReplayCapture capture;
    const auto t0 = std::chrono::steady_clock::now();
    ecuio_session_t* session =
        start_replay(rec.uri("?faults=stall:100:150"), &capture);
    ASSERT_NE(session, nullptr);
    ASSERT_TRUE(wait_for([&] { return capture.count() == 3; }, 5000));
    const auto spent = std::chrono::duration_cast<std::chrono::milliseconds>(
                           capture.arrived[2] - t0)
                           .count();
    EXPECT_GE(spent, 3 * 150 + 20) << "three stalls and the recording's 20 ms";
    EXPECT_EQ(capture.frames[2].timestamp_us, 3u * 150000u + 20000u);
    ecuio_session_close(session);
    ecuio_session_destroy(session);
}

TEST(CoreTest, ReplayRefusesATimeRunningPastTenYears)
{
    TempRecording rec(std::string(kFramesHeader) +
                      "0,0,0x7E8,0x0,01\n"
                      "1,9300000000000000,0x7E8,0x0,02\n");
    ecuio_session_t* session = nullptr;
    EXPECT_EQ(ecuio_session_create(rec.uri().c_str(), &session),
              ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(session, nullptr);
    EXPECT_NE(std::strstr(ecuio_last_error_detail(), "line 3"), nullptr)
        << ecuio_last_error_detail();
}

TEST(CoreTest, ReplayLoopDroppingEveryRowStillCloses)
{
    for (const char* q :
         {"?loop=1&faults=drop:100", "?loop=1&faults=overflow:100"}) {
        SCOPED_TRACE(q);
        TempRecording rec(paced_rows(3, 10000));
        ReplayCapture capture;
        ecuio_session_t* session = start_replay(rec.uri(q), &capture);
        ASSERT_NE(session, nullptr);
        ecuio_replay_faults_t counts{};
        EXPECT_TRUE(wait_for(
            [&] {
                return ecuio_session_get_replay_faults(session, &counts) ==
                           ECUIO_OK &&
                       counts.frames > 3;
            },
            5000))
            << "a second pass began";
        const auto t0 = std::chrono::steady_clock::now();
        ecuio_session_close(session);
        const auto spent =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0)
                .count();
        EXPECT_LT(spent, 1000) << "close stops a worker that sends nothing";
        EXPECT_EQ(capture.count(), 0u);
        ASSERT_EQ(ecuio_session_get_replay_faults(session, &counts), ECUIO_OK);
        EXPECT_LT(counts.frames, 40u) << "dropped rows keep their pace";
        ecuio_session_destroy(session);
    }
}

TEST(CoreTest, ReplayJudgesItsPathAndQuery)
{
    {
        SCOPED_TRACE("replay faults read their query");
        const auto parses = [](const char* q, replay_faults* f = nullptr) {
            replay_faults scratch;
            replay_faults* out = f != nullptr ? f : &scratch;
            return replay_parse_faults(q, std::strlen(q), out);
        };
        replay_faults f;
        ASSERT_TRUE(parses("drop:2,overflow:0.5,corrupt:100,truncate:12.125,"
                           "stall:1:250",
                           &f));
        EXPECT_TRUE(f.any);
        EXPECT_EQ(f.rate[REPLAY_FAULT_DROP], 2000u);
        EXPECT_EQ(f.rate[REPLAY_FAULT_OVERFLOW], 500u);
        EXPECT_EQ(f.rate[REPLAY_FAULT_CORRUPT], 100000u);
        EXPECT_EQ(f.rate[REPLAY_FAULT_TRUNCATE], 12125u);
        EXPECT_EQ(f.rate[REPLAY_FAULT_STALL], 1000u);
        EXPECT_EQ(f.stall_ms, 250u);
        EXPECT_TRUE(parses("stall:0.001:10000"));
        for (const char* bad :
             {"",           "drop",         "drop:",         "drop:0",
              "drop:0.000", "drop:100.001", "drop:101",      "drop:1.2345",
              "drop:-1",    "drop:1e2",     "drop: 1",       "drop:2,drop:3",
              "stall:5",    "stall:5:0",    "stall:5:10001", "drop:5:10",
              "nope:5",     "drop:5,",      ",drop:5",       "Drop:5"}) {
            EXPECT_FALSE(parses(bad)) << bad;
        }
        uint32_t seed = 0;
        EXPECT_TRUE(replay_parse_seed("4294967295", 10, &seed));
        EXPECT_EQ(seed, 4294967295u);
        for (const char* bad : {"0", "4294967296", "", "x", "-1", "1 "}) {
            EXPECT_FALSE(replay_parse_seed(bad, std::strlen(bad), &seed))
                << bad;
        }

        TempRecording rec(paced_rows(2));
        for (const char* q : {"?faults=drop:0", "?faults=", "?seed=0",
                              "?faults=drop:5&seed=x"}) {
            ecuio_session_t* session = nullptr;
            EXPECT_EQ(ecuio_session_create(rec.uri(q).c_str(), &session),
                      ECUIO_ERR_BAD_URI)
                << q;
            EXPECT_EQ(session, nullptr);
        }
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(
            ecuio_session_create(rec.uri("?faults=drop:5").c_str(), &session),
            ECUIO_OK);
        ecuio_session_info_t info{};
        ASSERT_EQ(ecuio_session_get_info(session, &info), ECUIO_OK);
        EXPECT_NE(info.flags & ECUIO_SESSION_INFO_REPLAY_FAULTS, 0u);
        ecuio_session_destroy(session);
    }
    {
        SCOPED_TRACE("replay judges its path and query");
        TempRecording folder(paced_rows(2), true);
        ASSERT_TRUE(folder.made_dir);
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create(folder.uri().c_str(), &session),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_session_destroy(session);
        session = nullptr;
        ASSERT_EQ(ecuio_session_create((folder.uri() + "/?speed=0.1").c_str(),
                                       &session),
                  ECUIO_OK)
            << "a trailing separator";
        ecuio_session_info_t info{};
        ASSERT_EQ(ecuio_session_get_info(session, &info), ECUIO_OK);
        EXPECT_EQ(info.replay_speed_milli, 100u);
        ecuio_session_destroy(session);

        for (const char* bad :
             {"replay://", "replay://?speed=1", "replay://recordings/x",
              "replay://frames.csv"}) {
            session = nullptr;
            EXPECT_EQ(ecuio_session_create(bad, &session), ECUIO_ERR_BAD_URI)
                << bad;
            EXPECT_EQ(session, nullptr);
        }
        for (const char* q :
             {"?speed=0", "?speed=0.05", "?speed=101", "?speed=1.2345",
              "?speed=1.", "?speed=.5", "?speed=fast", "?speed=", "?loop=2",
              "?loop=yes"}) {
            session = nullptr;
            EXPECT_EQ(ecuio_session_create(folder.uri(q).c_str(), &session),
                      ECUIO_ERR_BAD_URI)
                << q;
            EXPECT_EQ(session, nullptr);
        }
        for (const char* q : {"?speed=100", "?speed=2.5", "?speed=max",
                              "?loop=0", "?loop=1", "?speed=1&speed=3"}) {
            session = nullptr;
            EXPECT_EQ(ecuio_session_create(folder.uri(q).c_str(), &session),
                      ECUIO_OK)
                << q;
            ecuio_session_destroy(session);
        }
        session = nullptr;
        EXPECT_EQ(
            ecuio_session_create(folder.uri("?baud=500000").c_str(), &session),
            ECUIO_ERR_BAD_URI);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "replay:// takes no query key 'baud', only profile, did, "
                     "speed, loop, faults, seed, from and to");

        TempRecording empty_dir_marker("", true);
        std::remove(empty_dir_marker.csv.c_str());
        session = nullptr;
        EXPECT_EQ(
            ecuio_session_create(empty_dir_marker.uri().c_str(), &session),
            ECUIO_ERR_LOAD_FAILED)
            << "a folder with no frames.csv";
    }
}

