
#include "test_j2534_health_support.h"

#if ECUIO_HAVE_J2534

namespace {
const char kPollRpm[] = "?profile=raw&filter=0x7E8&poll=0x0C";

uint32_t median_reply_latency_us(ecuio_session_t* session, uint64_t want)
{
    ecuio_session_timing_t t{};
    std::vector<ecuio_request_timing_t> rows(ECUIO_PROFILE_MAX_REQUESTS);
    uint32_t count = 0;
    uint64_t answered = 0;
    wait_for(
        [&] {
            if (ecuio_session_get_timing(session, &t, rows.data(),
                                         static_cast<uint32_t>(rows.size()),
                                         &count) != ECUIO_OK) {
                count = 0;
                return true;
            }
            answered = 0;
            for (uint32_t i = 0; i < count; ++i) {
                answered += rows[i].answered;
            }
            return answered >= want;
        },
        10000, 50);
    return (count == 1 && answered >= want) ? rows[0].latency_p50_us : 0;
}

TEST_F(J2534HealthTest, VxAReplyEndsTheReadThatWaitsForIt)
{
    struct Row {
        const char* reply_delay_ms;
        uint32_t floor_us;
        uint32_t ceiling_us;
        const char* why;
    };
    const Row rows[] = {
        {nullptr, 4000u, 10000u, "the read held its slice past the reply"},
        {"15", 15000u, 25000u, "a read waited 0 ms and the VX held it"},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.floor_us);
        ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_VX", "1"));
        if (r.reply_delay_ms != nullptr) {
            ASSERT_NO_FATAL_FAILURE(
                knob("ECUIO_FAKE_REPLY_DELAY_MS", r.reply_delay_ms));
        }
        ASSERT_NO_FATAL_FAILURE(start_session(kPollRpm));
        const uint32_t p50 = median_reply_latency_us(session, 50);
        RecordProperty("reply_p50_us_" + std::to_string(r.floor_us / 1000),
                       static_cast<int>(p50));
        ASSERT_GT(p50, 0u) << "replies timed";
        EXPECT_GE(p50, r.floor_us - kWriteReturnUs) << "the fake's reply delay";
        EXPECT_LT(p50, r.ceiling_us) << r.why;
        TearDown();
        SetUp();
    }
}

TEST_F(J2534HealthTest, AReplyInTheAdapterWhenItsWaitRunsOutAnswersIt)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_REPLY_DELAY_MS", "94"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_EMPTY_RETURN_DELAY_MS", "8"));
    ASSERT_NO_FATAL_FAILURE(start_session(kPollRpm));
    ecuio_session_timing_t t{};
    std::vector<ecuio_request_timing_t> rows(ECUIO_PROFILE_MAX_REQUESTS);
    uint32_t count = 0;
    wait_for(
        [&] {
            EXPECT_EQ(ecuio_session_get_timing(
                          session, &t, rows.data(),
                          static_cast<uint32_t>(rows.size()), &count),
                      ECUIO_OK);
            return count == 1 && rows[0].answered + rows[0].timeouts >= 8;
        },
        10000, 50);
    ASSERT_EQ(count, 1u);
    EXPECT_GE(rows[0].answered, 8u);
    EXPECT_EQ(rows[0].timeouts, 0u) << "a reply in the adapter was lost";
}

TEST_F(J2534HealthTest, AScannedDidsLateLongReplyIsFound)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_LONG_REPLY_DELAY_MS", "200"));
    ASSERT_NO_FATAL_FAILURE(start_session(
        "?profile=uds-generic&did=F19E-F1A0&identify=0&diagnose=0"));
    ecuio_channel_support_t s{};
    wait_for(
        [&] {
            return ecuio_session_get_channel_support(session, 0, &s) ==
                       ECUIO_OK &&
                   (s.flags & ECUIO_SUPPORT_SCAN_COMPLETE) != 0;
        },
        5000, 20);
    EXPECT_TRUE(s.flags & ECUIO_SUPPORT_SCAN_COMPLETE)
        << "the scan didn't end (done " << s.scan_done << ")";
    EXPECT_EQ(s.scan_found, 1u);
    EXPECT_EQ(s.scan_refused, 2u);
    EXPECT_EQ(s.scan_polled, 1u);
}

constexpr char kExtendedSession[] =
    "?profile=uds-generic&did=1E1C&session=03&identify=0&diagnose=0";

TEST_F(J2534HealthTest, TheClosesAnswerIsReadBeforeTheFilterStops)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_REPLY_DELAY_MS", "14"));
    ASSERT_NO_FATAL_FAILURE(start_session(kExtendedSession));
    ASSERT_TRUE(wait_for_frames(3, 3000)) << "nothing arrived";
    ASSERT_NO_FATAL_FAILURE(close_session());
    EXPECT_NE(fake_control::last_stopped(page), 0u) << "no filter stopped";
    EXPECT_EQ(fake_control::unread_at_stop(page), 0u)
        << "a reply was left unread when the filter stopped";
}

uint32_t fake_now_us()
{
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

bool wait_for_write(fake_control::Page* page, uint32_t after)
{
    return wait_for([&] { return fake_control::writes(page) > after; }, 3000,
                    1);
}

TEST_F(J2534HealthTest, TheCloseWaitsForTheRequestInFlight)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_REPLY_DELAY_MS", "80"));
    ASSERT_NO_FATAL_FAILURE(start_session(kExtendedSession));
    ASSERT_TRUE(wait_for_frames(2, 3000)) << "nothing arrived";
    ASSERT_TRUE(wait_for_write(page, fake_control::writes(page)));
    const uint32_t closed_at = fake_now_us();
    ASSERT_NO_FATAL_FAILURE(close_session());

    const uint32_t n = fake_control::writes(page);
    ASSERT_GE(n, 3u);
    ASSERT_LE(n, fake_control::kWriteDepth) << "the page keeps the first 16";
    fake_control::Write last{}, before{};
    ASSERT_TRUE(fake_control::recorded_write(page, n - 1, &last));
    ASSERT_TRUE(fake_control::recorded_write(page, n - 2, &before));
    const uint8_t leave[6] = {0x00, 0x00, 0x07, 0xE0, 0x10, 0x01};
    ASSERT_EQ(last.size, sizeof(leave));
    EXPECT_EQ(memcmp(last.data, leave, sizeof(leave)), 0) << "the last write";
    ASSERT_LT(closed_at - before.us, 80000u)
        << "the close came after the request's reply: nothing was in flight";
    EXPECT_GE(last.us - before.us, 80000u)
        << "10 01 went out before the reply to the request in flight";
}

TEST_F(J2534HealthTest, APendingAnswerHoldsTheCloseOnlyToItsCeiling)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_PENDING", "1"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_REPLY_DELAY_MS", "3000"));
    ASSERT_NO_FATAL_FAILURE(start_session(kExtendedSession));
    ASSERT_TRUE(
        wait_for([&] { return fake_control::writes(page) >= 2; }, 10000, 5))
        << "the read never went out";
    ASSERT_EQ(fake_control::writes(page), 2u);
    const long long closed_ms = close_ms();
    EXPECT_GE(closed_ms, 100) << "a 78 held the close for its answer";
    EXPECT_LT(closed_ms, 1000) << "a 78 held the close past its ceiling";
    ASSERT_EQ(fake_control::writes(page), 3u);
    fake_control::Write last{};
    ASSERT_TRUE(fake_control::recorded_write(page, 2, &last));
    const uint8_t leave[6] = {0x00, 0x00, 0x07, 0xE0, 0x10, 0x01};
    ASSERT_EQ(last.size, sizeof(leave));
    EXPECT_EQ(memcmp(last.data, leave, sizeof(leave)), 0) << "10 01";
}

TEST_F(J2534HealthTest, ACloseWithNoAnswerEndsWithinItsWaits)
{
    ASSERT_NO_FATAL_FAILURE(start_session(kExtendedSession));
    ASSERT_TRUE(wait_for_frames(3, 3000)) << "nothing arrived";
    const uint32_t before = fake_control::writes(page);
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_REPLY_DELAY_MS", "2000"));
    wait_for([&] { return fake_control::writes(page) >= before + 2; }, 3000);
    ASSERT_GE(fake_control::writes(page), before + 2) << "no write went out";
    EXPECT_LT(close_ms(), 1000)
        << "the close waited for a reply past its waits";
}

TEST_F(J2534HealthTest, ACloseOnADeadLinkEndsPromptly)
{
    ASSERT_NO_FATAL_FAILURE(start_session(kExtendedSession));
    ASSERT_TRUE(wait_for_frames(3, 3000)) << "nothing arrived";
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", "7"));
    int32_t le = 0;
    uint32_t ec = 0;
    ASSERT_TRUE(wait_for_state(session, ECUIO_ERR_TRANSPORT_HARD_FAILURE, 5000,
                               le, ec));
    EXPECT_LT(close_ms(), 1500) << "a dead link held the close";
}

} // namespace

#endif
