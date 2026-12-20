
#include "test_j2534_stream_support.h"
#include "../../start_probe_seam.h"
#include "session_log_dir.h"
#include "../../test_paths.h"

#if ECUIO_HAVE_J2534

namespace {
class J2534ProbeTest : public J2534AdoptionTest
{
protected:
    StartProbe probe_;
    ecuio_session_t* session = nullptr;

    void TearDown() override
    {
        if (session != nullptr) {
            EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
            ecuio_session_destroy(session);
            session = nullptr;
        }
        J2534AdoptionTest::TearDown();
    }

    void create(const char* query)
    {
        char uri[512];
        snprintf(uri, sizeof uri, "j2534://%s%s", FAKE_J2534_DLL_PATH, query);
        ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK)
            << uri << ": " << ecuio_last_error_detail();
    }

    uint32_t reasons(uint32_t c) const
    {
        ecuio_channel_support_t sup{};
        EXPECT_EQ(ecuio_session_get_channel_support(session, c, &sup),
                  ECUIO_OK);
        return sup.open_reasons;
    }
};

} // namespace

TEST_F(J2534ProbeTest, TheProbeIsOneFunctionalWriteAtTheStart)
{
    SessionLogDir logs;
    ASSERT_NO_FATAL_FAILURE(create("?identify=0&diagnose=0"));
    unsigned long writes = 0;
    get_write_count(&writes);
    EXPECT_EQ(writes, 1u) << "one request, written before the start";
    unsigned char wbuf[64] = {};
    unsigned long wlen = 0;
    unsigned long wflags = 0;
    get_recorded_write(0, wbuf, &wlen, &wflags);
    ASSERT_EQ(wlen, 6u);
    EXPECT_EQ(wbuf[2], 0x07u);
    EXPECT_EQ(wbuf[3], 0xDFu);
    EXPECT_EQ(wbuf[4], 0x01u);
    EXPECT_EQ(wbuf[5], 0x00u);
    EXPECT_NE(reasons(0) & ECUIO_MODULE_REASON_RANGE, 0u);
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
    session = nullptr;
    const std::string log = logs.text();
    EXPECT_NE(log.find("emissions probe: 1 functional 01 00 in "),
              std::string::npos)
        << log;
    EXPECT_NE(log.find("answered by 7E8"), std::string::npos) << log;
}

TEST_F(J2534ProbeTest, AnUndeclaredAnswererJoinsTheTable)
{
    ASSERT_NO_FATAL_FAILURE(
        create("?profile=uds-generic&did=7B8:D801&identify=0&diagnose=0"));
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(session, &info), ECUIO_OK);
    ASSERT_EQ(info.module_count, 2u);
    ecuio_channel_decl_t m{};
    ASSERT_EQ(ecuio_session_get_module(session, 1, &m), ECUIO_OK);
    EXPECT_EQ(m.rx_id, 0x7E8u);
    EXPECT_EQ(m.tx_id, 0x7E0u);
    EXPECT_NE(reasons(1) & ECUIO_MODULE_REASON_RANGE, 0u);
    EXPECT_EQ(reasons(0) & ECUIO_MODULE_REASON_RANGE, 0u);
    ecuio_session_destroy(session);
    session = nullptr;

    ASSERT_NO_FATAL_FAILURE(create("?filter=0x7B8&identify=0&diagnose=0"));
    ASSERT_EQ(ecuio_session_get_info(session, &info), ECUIO_OK);
    EXPECT_EQ(info.module_count, 1u);
}

TEST_F(J2534ProbeTest, ASilentProbeLeavesTheEngineModuleInRange)
{
    KnobGuard absent("ECUIO_FAKE_ABSENT_ECU", "7E8");
    ASSERT_NO_FATAL_FAILURE(create("?identify=0&diagnose=0"));
    EXPECT_NE(reasons(0) & ECUIO_MODULE_REASON_RANGE, 0u);
    unsigned long writes = 0;
    get_write_count(&writes);
    EXPECT_EQ(writes, 4u)
        << "a silent probe asks again, each after its wait, to its bound";
}

TEST_F(J2534ProbeTest, ABusNothingAcknowledgesStopsTheConnectInWords)
{
    KnobGuard vx("ECUIO_FAKE_VX", "1");
    KnobGuard no_ack("ECUIO_FAKE_NO_ACK", "1");
    char uri[512];
    snprintf(uri, sizeof uri, "j2534://%s?identify=0&diagnose=0",
             FAKE_J2534_DLL_PATH);
    EXPECT_EQ(ecuio_session_create(uri, &session), ECUIO_ERR_REQUEST_FAILED);
    EXPECT_EQ(session, nullptr);
    EXPECT_NE(std::string(ecuio_last_error_detail())
                  .find("no module answers: is the key ON?"),
              std::string::npos)
        << ecuio_last_error_detail();
    unsigned long writes = 0;
    get_write_count(&writes);
    EXPECT_EQ(writes, 3u) << "three taken unacknowledged, the fourth refused";
    EXPECT_EQ(fake_control::disconnects(fake_page()), 1u);
    EXPECT_EQ(fake_control::closes(fake_page()), 1u);
}

#endif
