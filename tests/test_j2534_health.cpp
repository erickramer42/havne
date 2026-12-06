
#include "test_j2534_health_support.h"
#include "start_probe_seam.h"

#ifdef _WIN32

namespace {
[[maybe_unused]] ::testing::Environment* const kStartProbeOff =
    ::testing::AddGlobalTestEnvironment(new StartProbeOff);

TEST_F(J2534HealthTest, AVendorClockThatStaysFrozenIsCaughtUpToTheHost)
{
    struct LagScope {
        LagScope() { ecuio_set_j2534_clock_lag_us(300000); }
        ~LagScope() { ecuio_set_j2534_clock_lag_us(0); }
    } lag;
    ASSERT_NO_FATAL_FAILURE(start_session("?profile=raw"));
    const uint8_t a[5] = {0x00, 0x00, 0x07, 0xE8, 0xA1};
    const uint8_t b[5] = {0x00, 0x00, 0x07, 0xE8, 0xB2};
    ASSERT_TRUE(fake_control::post(page, a, sizeof(a), 5000u, 0));
    wait_for([&] { return delivered.count.load() >= 1; }, 5000, 10);
    ASSERT_EQ(delivered.count.load(), 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    ASSERT_TRUE(fake_control::post(page, b, sizeof(b), 5000u, 0));
    wait_for([&] { return delivered.count.load() >= 2; }, 5000, 10);
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
    session = nullptr;
    ASSERT_EQ(delivered.count.load(), 2);
    EXPECT_GE(delivered.stamps[1] - delivered.stamps[0], uint64_t{400000})
        << "the host's time stands in for a clock that stands still";
}

TEST_F(J2534HealthTest, AVendorDllThatCrashesEndsOnlyItsChild)
{
    ASSERT_NO_FATAL_FAILURE(start_session("?profile=raw"));
    const uint8_t reply[5] = {0x00, 0x00, 0x07, 0xE8, 0xA1};
    ASSERT_TRUE(fake_control::post(page, reply, sizeof(reply), 0, 0));
    ASSERT_TRUE(wait_for_frames(1, 5000)) << "no frame before the crash";

    const unsigned long child = fake_control::opener_pid(page);
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_EXIT_ON_READ", "1"));
    int32_t le = 0;
    uint32_t ec = 0;
    EXPECT_TRUE(wait_for_state(session, ECUIO_ERR_TRANSPORT_HARD_FAILURE,
                               5000, le, ec))
        << "the crash was never reported (was " << le << ")";
    EXPECT_EQ(ec, 1u);
    HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(child));
    if (p != nullptr) {
        EXPECT_EQ(WaitForSingleObject(p, 5000), WAIT_OBJECT_0)
            << "the surrogate is still running";
        CloseHandle(p);
    }
    close_session();

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_EXIT_ON_READ", nullptr));
    ASSERT_NO_FATAL_FAILURE(start_session("?profile=raw"));
    EXPECT_NE(fake_control::opener_pid(page), child) << "a new surrogate";
    ASSERT_TRUE(fake_control::post(page, reply, sizeof(reply), 0, 0));
    EXPECT_TRUE(wait_for_frames(2, 5000)) << "the next session got no frame";
}

TEST_F(J2534HealthTest, NothingLeftToAskGoesQuiet)
{
    ASSERT_NO_FATAL_FAILURE(
        start_session("?profile=uds-generic&did=1E00-1E01&identify=0"));
    ASSERT_TRUE(wait_for_frames(2, 2000)) << "the scan's refusals didn't arrive";

    int32_t le = 0;
    uint32_t ec = 0;
    EXPECT_TRUE(wait_for_state(session, ECUIO_ERR_VEHICLE_TIMEOUT, 5000,
                               le, ec))
        << "the link never went quiet (was " << le << ")";
    EXPECT_EQ(ec, 0u);
    EXPECT_EQ(writes_during(page, 300), 0u) << "something was still asked";

    const uint8_t msg[7] = {0x00, 0x00, 0x07, 0xE8, 0x7F, 0x22, 0x31};
    ASSERT_TRUE(fake_control::post(page, msg, sizeof(msg), 1000u, 0));
    EXPECT_TRUE(wait_for_state(session, ECUIO_OK, 2000, le, ec))
        << "the ECU's frame didn't end the quiet (was " << le << ")";
}

TEST_F(J2534HealthTest, WriteFailureLatchesRequestFailedAndClears)
{
    ASSERT_NO_FATAL_FAILURE(start_session(""));

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_STATUS", "7"));   /* reads clean */

    int32_t le = 0;
    uint32_t ec = 0;
    EXPECT_TRUE(wait_for_state(session, ECUIO_ERR_REQUEST_FAILED, 5000,
                               le, ec))
        << "failed write never latched (was " << le << ")";
    EXPECT_EQ(ec, 1u) << "write failure flapped episodes";

    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    (void)ecuio_session_get_error_state(session, &le, &ec);
    EXPECT_EQ(le, ECUIO_ERR_REQUEST_FAILED)
        << "quiet reads overrode the latched write failure";
    EXPECT_EQ(ec, 1u);

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", "9"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_STATUS", nullptr));
    EXPECT_TRUE(wait_for_state(session, ECUIO_OK, 12000, le, ec))
        << "successful write never cleared (was " << le << ")";
    EXPECT_EQ(ec, 1u) << "recovery added an episode";
}

TEST_F(J2534HealthTest, ZeroWrittenCountIsAFailedWrite)
{
    ASSERT_NO_FATAL_FAILURE(start_session(""));

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_ZERO_COUNT", "1"));

    int32_t le = 0;
    uint32_t ec = 0;
    EXPECT_TRUE(wait_for_state(session, ECUIO_ERR_REQUEST_FAILED, 5000,
                               le, ec))
        << "an unsent write passed as sent (was " << le << ")";
    EXPECT_EQ(ec, 1u);

    const uint32_t wc0 = fake_control::writes(page);
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    (void)ecuio_session_get_error_state(session, &le, &ec);
    EXPECT_EQ(le, ECUIO_ERR_REQUEST_FAILED);
    EXPECT_EQ(ec, 1u);
    EXPECT_EQ(fake_control::writes(page), wc0);

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_ZERO_COUNT", nullptr));
    EXPECT_TRUE(wait_for_state(session, ECUIO_OK, 12000, le, ec))
        << "a sent write never cleared it (was " << le << ")";
    EXPECT_EQ(ec, 1u) << "recovery added an episode";
}

TEST_F(J2534HealthTest, CleanReadsWhileWritesFailStepDownToRequestsFailing)
{
    ASSERT_NO_FATAL_FAILURE(start_session(""));

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_STATUS", "7"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", "7"));
    int32_t le = 0;
    uint32_t ec = 0;
    ASSERT_TRUE(wait_for_state(session, ECUIO_ERR_TRANSPORT_HARD_FAILURE,
                               5000, le, ec))
        << "hard read failure never reported (was " << le << ")";
    ASSERT_EQ(ec, 2u);

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", nullptr));
    EXPECT_TRUE(wait_for_state(session, ECUIO_ERR_REQUEST_FAILED, 10000,
                               le, ec))
        << "adapter fault stuck while reads were clean (was " << le << ")";
    EXPECT_EQ(ec, 2u) << "the step down added an episode";

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_STATUS", nullptr));
    EXPECT_TRUE(wait_for_state(session, ECUIO_OK, 12000, le, ec))
        << "a sent write never cleared it (was " << le << ")";
    EXPECT_EQ(ec, 2u);
}

TEST_F(J2534HealthTest, BackoffRestartsWhenHardReadsResume)
{
    ASSERT_NO_FATAL_FAILURE(start_session(""));

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", "7"));
    int32_t le = 0;
    uint32_t ec = 0;
    ASSERT_TRUE(wait_for_state(session, ECUIO_ERR_TRANSPORT_HARD_FAILURE,
                               5000, le, ec))
        << "hard failure never reported";
    std::this_thread::sleep_for(std::chrono::milliseconds(800));

    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", "9"));
    const uint32_t at_switch = fake_control::writes(page);
    wait_for([&] { return fake_control::writes(page) >= at_switch + 3; }, 6000);
    ASSERT_GE(fake_control::writes(page), at_switch + 3)
        << "no cycle ran with clean reads";
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", "7"));
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    const uint32_t wc0 = fake_control::writes(page);
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    const uint32_t wc1 = fake_control::writes(page);
    (void)ecuio_session_get_error_state(session, &le, &ec);
    EXPECT_EQ(le, ECUIO_ERR_TRANSPORT_HARD_FAILURE);
    EXPECT_EQ(ec, 1u) << "one outage, one episode";
    EXPECT_GE(wc1 - wc0, 1u) << "probe writes stopped entirely";
    EXPECT_LE(wc1 - wc0, 8u) << "a dead adapter was probed at full cadence";
}

} // namespace

#endif // _WIN32
