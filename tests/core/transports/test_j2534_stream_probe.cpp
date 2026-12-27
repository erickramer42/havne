
#include "test_j2534_stream_support.h"
#include "../../test_paths.h"

#if ECUIO_HAVE_J2534

namespace {
TEST_F(J2534AdoptionTest, ProbeWalksTheChainBeforeTheRotation)
{
    char uri[512];
    snprintf(uri, sizeof(uri), "j2534://%s?identify=0&diagnose=0",
             FAKE_J2534_DLL_PATH);
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    wait_for_writes(get_write_count, 11, 200);
    expect_write(0, 0x01, 0x00);
    expect_write(1, 0x01, 0x20);
    expect_write(2, 0x01, 0x40);
    expect_write(3, 0x01, 0x60);
    expect_write(4, 0x01, 0x80);
    expect_write(5, 0x01, 0xA0);
    expect_write(6, 0x01, 0xC0);
    expect_write(7, 0x01, 0x13);
    expect_write(8, 0x01, 0x1D);
    expect_write(9, 0x01, 0x04);
    expect_write(10, 0x01, 0x0C);

    ecuio_channel_support_t s = {};
    EXPECT_TRUE(wait_for_support(session, s, [](const ecuio_channel_support_t& r) {
        return (r.flags & ECUIO_SUPPORT_COMPLETE) != 0;
    }, 2000)) << "flags " << s.flags;
    EXPECT_EQ(s.flags, ECUIO_SUPPORT_PROBED | ECUIO_SUPPORT_COMPLETE);
    EXPECT_EQ(s.rx_id, 0x7E8u);
    EXPECT_EQ(s.ranges, 0x7Fu);
    const uint8_t want[32] = {0xBF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                              0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x00, 0x0F,
                              0x00, 0x04, 0x00, 0x01, 0x44, 0x80, 0x00, 0x01,
                              0x01};
    EXPECT_EQ(memcmp(s.pid_bitmap, want, sizeof(want)), 0);
    EXPECT_EQ(s.pids_supported, 108u);
    EXPECT_EQ(s.pids_through, 0xE0u) << "C0's bitmap covers C1 to E0";
    EXPECT_EQ(s.requests, 105u);
    EXPECT_EQ(s.dropped, 0u);

    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    uint16_t sensor = 0;
    for (uint32_t i = 0; i < set->count; ++i) {
        if (strcmp(set->defs[i].name, "O2 S4 Voltage") == 0) {
            sensor = set->defs[i].id;
        }
    }
    char label[32] = "";
    uint32_t length = 0;
    for (int i = 0; i < 50; ++i) {
        ASSERT_EQ(ecuio_session_get_signal_label(session, sensor, label,
                                                 sizeof label, &length),
                  ECUIO_OK);
        ASSERT_STREQ(label, "O2 S4 Voltage")
            << "the fake answers both PID 13 and PID 1D, so the static name stays";
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

TEST_F(J2534AdoptionTest, PackedRequestsReachTheFakesEcu)
{
    const auto flags_when = [](ecuio_session_t* session, uint32_t want,
                               int budget_ms) {
        ecuio_channel_support_t s = {};
        (void)wait_for_support(session, s,
                               [want](const ecuio_channel_support_t& r) {
                                   return (r.flags & want) != 0;
                               },
                               budget_ms);
        return s.flags;
    };
    const auto open = [](const char* query) {
        char uri[700];
        snprintf(uri, sizeof(uri), "j2534://%s?identify=0&diagnose=0%s",
                 FAKE_J2534_DLL_PATH, query);
        ecuio_session_t* session = nullptr;
        EXPECT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
        EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);
        return session;
    };

    ecuio_session_t* session = open("");
    ASSERT_NE(session, nullptr);
    uint32_t flags = flags_when(session, ECUIO_SUPPORT_PACKED, 10000);
    EXPECT_TRUE(flags & ECUIO_SUPPORT_PACKED);
    EXPECT_FALSE(flags & ECUIO_SUPPORT_UNPACKED);
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);

    session = open("&pack=0");
    ASSERT_NE(session, nullptr);
    unsigned long before = 0;
    get_write_count(&before);
    wait_for_writes(get_write_count, before + 150, 1000);
    flags = flags_when(session, ECUIO_SUPPORT_PACKED, 0);
    EXPECT_FALSE(flags & (ECUIO_SUPPORT_PACKED | ECUIO_SUPPORT_UNPACKED));
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);

    KnobGuard first("ECUIO_FAKE_PACK_FIRST_ONLY", "1");
    session = open("");
    ASSERT_NE(session, nullptr);
    flags = flags_when(session, ECUIO_SUPPORT_UNPACKED, 10000);
    EXPECT_TRUE(flags & ECUIO_SUPPORT_UNPACKED);
    EXPECT_FALSE(flags & ECUIO_SUPPORT_PACKED);
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

} // namespace

#endif
