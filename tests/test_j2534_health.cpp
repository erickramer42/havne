// File/layer: tests/test_j2534_health.cpp | GTest, HARNESS tier
// Testing: HARNESS: J2534HealthTest (test_j2534_health); Cross-arch

#include "test_j2534_health_support.h"
#include "start_probe_seam.h"

#ifdef _WIN32

namespace {

/* These cases pin the fake's first writes and filters: the start's probe
 * is off, and on in J2534ProbeTest's own cases */
[[maybe_unused]] ::testing::Environment* const kStartProbeOff =
    ::testing::AddGlobalTestEnvironment(new StartProbeOff);

/* A vendor clock that never moves: two frames with one stamp, the second
 * sent past the lag after the first (the seam sets 300 ms in place of
 * J2534_CLOCK_LAG_US's 10 s), are that far apart in session time: the
 * host's clock stands in for the vendor's from the catch-up on. */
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
    const auto first_by =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (delivered.count.load() < 1 &&
           std::chrono::steady_clock::now() < first_by) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ASSERT_EQ(delivered.count.load(), 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    ASSERT_TRUE(fake_control::post(page, b, sizeof(b), 5000u, 0));
    const auto second_by =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (delivered.count.load() < 2 &&
           std::chrono::steady_clock::now() < second_by) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
    session = nullptr;
    ASSERT_EQ(delivered.count.load(), 2);
    EXPECT_GE(delivered.stamps[1] - delivered.stamps[0], uint64_t{400000})
        << "the host's time stands in for a clock that stands still";
}

/* A vendor DLL that crashes mid-session ends its surrogate, not the
 * app (ADR-0025): the session reports a hard failure, closes, and the
 * next session connects. */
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

/* A uds-generic scan of two DIDs the fake's ECU refuses (7F 22 31),
 * with identification off, leaves nothing to ask: no request can time
 * out, so the session reads as a passive one does, and its empty reads
 * go quiet about a second after the scan ends, with no episode. A frame
 * from the ECU then shows it's there again. Counting only timed-out
 * requests would keep the link ok for good. */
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

/* A failed write latches REQUEST_FAILED with ONE episode; a later
 * successful write clears it at once, without a matched read (pinned
 * by holding reads quiet during recovery: only the write can produce
 * OK). The knob leaves the write count untouched, the VX's "status 7,
 * written 1". */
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

    /* Latch discipline: past the ~1.2 s quiet debounce, clean but empty
     * reads must NOT have moved the state to VEHICLE_TIMEOUT; only a
     * write result moves it. */
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    (void)ecuio_session_get_error_state(session, &le, &ec);
    EXPECT_EQ(le, ECUIO_ERR_REQUEST_FAILED)
        << "quiet reads overrode the latched write failure";
    EXPECT_EQ(ec, 1u);

    /* Recovery with reads held QUIET (0x09): no frame can be delivered,
     * so OK can only come from the write succeeding. The backoff may
     * sit near its 5 s cap; budget 12 s. */
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", "9"));
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_WRITE_STATUS", nullptr));
    EXPECT_TRUE(wait_for_state(session, ECUIO_OK, 12000, le, ec))
        << "successful write never cleared (was " << le << ")";
    EXPECT_EQ(ec, 1u) << "recovery added an episode";
}

/* A write the vendor calls a success but reports no message written for
 * sent nothing, so it's a failed write: one "requests failing" episode,
 * held while the knob holds, and cleared by the first write that really
 * goes out. Nothing answers the unsent writes, so without the count the
 * session would read as a quiet bus instead. */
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

    /* Past the ~1.2 s quiet debounce, still failing, no new episode,
     * and none of those writes reached the bus. */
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

/* With writes AND reads failing, then reads recovering while writes
 * still fail: the state steps down from adapter fault to requests
 * failing, with no new episode, because the adapter reads cleanly again
 * and what fails is the requests. The write that goes out at last
 * returns it to ok. */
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

    /* The backoff may be sleeping toward its 5 s cap; budget 10 s. */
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

/* A clean read in the middle of a hard failure ends the backoff, but
 * when the hard reads resume the backoff starts again: about 5 probes in
 * 1.5 s, against about 15 if a dead adapter were probed at the request
 * cadence. */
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

    /* A few clean reads, short of the quiet debounce, then dead again.
     * Each cycle writes, then reads, so three writes after the switch
     * mean at least two clean reads have run. */
    ASSERT_NO_FATAL_FAILURE(knob("ECUIO_FAKE_READ_STATUS", "9"));
    const uint32_t at_switch = fake_control::writes(page);
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::seconds(6);
    while (fake_control::writes(page) < at_switch + 3 &&
           std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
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
