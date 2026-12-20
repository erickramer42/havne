#include "test_j2534_health_support.h"

#if ECUIO_HAVE_J2534

namespace {

TEST_F(J2534HealthTest, VxNoAckBusAcceptsThreeWritesThenRequestsFail)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_VX", "1"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_NO_ACK", "1"));
    ASSERT_NO_FATAL_FAILURE(start_session(""));

    int32_t le = 0;
    uint32_t ec = 0;
    ASSERT_TRUE(wait_for_state(session, ECUIO_ERR_REQUEST_FAILED, 5000,
                               le, ec))
        << "requests never failed (was " << le << ")";
    EXPECT_EQ(ec, 1u);
    EXPECT_EQ(fake_control::writes(page), 3u);

    std::this_thread::sleep_for(std::chrono::milliseconds(1200));
    (void)ecuio_session_get_error_state(session, &le, &ec);
    EXPECT_EQ(le, ECUIO_ERR_REQUEST_FAILED);
    EXPECT_EQ(ec, 1u);
    EXPECT_EQ(fake_control::writes(page), 3u);
    EXPECT_EQ(frames.load(), 0);

    const auto t0 = std::chrono::steady_clock::now();
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    EXPECT_LT(took, 2000) << "close waited past the blocked write";
    ecuio_session_destroy(session);
    session = nullptr;
}

TEST_F(J2534HealthTest, VxRepliesAreSeenWhenTheSliceEndsNotTheTimersStep)
{
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_VX", "1"));
    ASSERT_NO_FATAL_FAILURE(start_session("?identify=0&diagnose=0"));
    ecuio_session_timing_t t{};
    std::vector<ecuio_request_timing_t> rows(ECUIO_PROFILE_MAX_REQUESTS);
    uint32_t count = 0;
    uint64_t answered = 0;
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
        ASSERT_EQ(ecuio_session_get_timing(session, &t, rows.data(),
                                           static_cast<uint32_t>(rows.size()),
                                           &count),
                  ECUIO_OK);
        answered = 0;
        for (uint32_t i = 0; i < count; ++i) {
            answered += rows[i].answered;
        }
        if (answered >= 200) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    ASSERT_GE(answered, 200u) << "replies timed";
    std::vector<uint32_t> medians;
    for (uint32_t i = 0; i < count; ++i) {
        if (rows[i].answered >= 5) {
            medians.push_back(rows[i].latency_p50_us);
        }
    }
    ASSERT_GE(medians.size(), 3u) << "requests with five replies or more";
    std::sort(medians.begin(), medians.end());
    EXPECT_LT(medians[medians.size() / 2], 14000u)
        << "reads held to the timer's 15.6 ms step";
}

TEST_F(J2534HealthTest, ReadPastAnIndicationReturnsTheReplyBehindIt)
{
    struct HandleGuard {
        ecuio_j2534_handle_t* h = nullptr;
        ~HandleGuard() { (void)ecuio_j2534_close(h); }
    } guard;
    ecuio_j2534_device_t dev = {};
    strncpy_s(dev.dll_path, sizeof(dev.dll_path), dll.c_str(), _TRUNCATE);
    ASSERT_EQ(ecuio_j2534_open(&dev, &guard.h), ECUIO_OK);
    ASSERT_NO_FATAL_FAILURE(expect_opened_in_the_surrogate());
    unsigned long ch = 0;
    ASSERT_EQ(ecuio_j2534_connect_channel(guard.h, 0, 0, &ch), ECUIO_OK);

    ASSERT_TRUE(fake_control::set(page, "ECUIO_FAKE_LENIENT_READ", "1"));
    const uint8_t tx_done[4] = {0x00, 0x00, 0x07, 0xE0};
    const uint8_t reply[8] = {0x00, 0x00, 0x07, 0xE8, 0x41, 0x0C, 0x1F, 0x40};
    ASSERT_TRUE(fake_control::post(page, tx_done, sizeof(tx_done), 100,
                                   ECUIO_PT_TX_MSG_TYPE |
                                       ECUIO_PT_TX_INDICATION));
    ASSERT_TRUE(fake_control::post(page, reply, sizeof(reply), 101, 0));

    ecuio_pt_rx_t f = {};
    bool got = false;
    EXPECT_EQ(ecuio_j2534_read_msg(guard.h, ch, &f, 500, &got), ECUIO_OK);
    ASSERT_TRUE(got) << "the read stopped at the indication";
    ASSERT_EQ(f.data_size, sizeof(reply));
    EXPECT_EQ(memcmp(f.data, reply, sizeof(reply)), 0);

    for (uint32_t i = 0; i < ECUIO_PT_MAX_SKIPPED_PER_READ; ++i) {
        ASSERT_TRUE(fake_control::post(page, tx_done, sizeof(tx_done), 200 + i,
                                       ECUIO_PT_TX_INDICATION));
    }
    ASSERT_TRUE(fake_control::post(page, reply, sizeof(reply), 300, 0));
    got = true;
    EXPECT_EQ(ecuio_j2534_read_msg(guard.h, ch, &f, 500, &got), ECUIO_OK);
    EXPECT_FALSE(got) << "read past the cap";
    EXPECT_EQ(ecuio_j2534_read_msg(guard.h, ch, &f, 500, &got), ECUIO_OK);
    ASSERT_TRUE(got) << "the reply behind the indications was lost";
    EXPECT_EQ(memcmp(f.data, reply, sizeof(reply)), 0);
    EXPECT_EQ(ecuio_j2534_disconnect_channel(guard.h, ch), ECUIO_OK);
}

TEST_F(J2534HealthTest, AnIntervalIsTheDifferenceOfTheRepliesOwnStamps)
{
    ASSERT_TRUE(fake_control::set(page, "ECUIO_FAKE_ABSENT_ECU", "FFFFFFFF"));
    ASSERT_NO_FATAL_FAILURE(start_session(
        "?profile=uds-generic&did=7E8:F190:u8&probe=0&identify=0&diagnose=0"));
    const uint8_t reply[8] = {0x00, 0x00, 0x07, 0xE8, 0x62, 0xF1, 0x90, 0x05};
    const uint32_t kBase = 2000000u;
    const uint32_t kStepUs = 50000u;
    for (uint32_t k = 0; k < 2; ++k) {
        const auto by =
            std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (fake_control::writes(page) <= k &&
               std::chrono::steady_clock::now() < by) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ASSERT_GT(fake_control::writes(page), k) << "request " << k;
        ASSERT_TRUE(fake_control::post(page, reply, sizeof(reply),
                                       kBase + k * kStepUs, 0));
        ASSERT_TRUE(wait_for_frames(static_cast<int>(k) + 1, 5000))
            << "reply " << k;
    }
    ecuio_session_timing_t t{};
    std::vector<ecuio_request_timing_t> rows(ECUIO_PROFILE_MAX_REQUESTS);
    uint32_t count = 0;
    ASSERT_EQ(ecuio_session_get_timing(session, &t, rows.data(),
                                       static_cast<uint32_t>(rows.size()),
                                       &count),
              ECUIO_OK);
    const auto by = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < by) {
        ASSERT_EQ(ecuio_session_get_timing(session, &t, rows.data(),
                                           static_cast<uint32_t>(rows.size()),
                                           &count),
                  ECUIO_OK);
        if (count > 0 && rows[0].answered >= 2) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    ASSERT_EQ(count, 1u);
    EXPECT_EQ(rows[0].answered, 2u);
    EXPECT_EQ(rows[0].intervals_mixed, 0u);
    EXPECT_EQ(rows[0].intervals, 1u);
    EXPECT_GE(rows[0].interval_max_us, kStepUs - 1000u);
    EXPECT_LE(rows[0].interval_max_us, kStepUs + 1000u);
}

} // namespace

#endif
