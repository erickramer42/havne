
#include "test_j2534_stream_support.h"
#include "test_paths.h"

#ifdef _WIN32

namespace {
TEST_F(J2534AdoptionTest, ProbeWalksTheChainBeforeTheRotation)
{
    char uri[512];
    snprintf(uri, sizeof(uri), "j2534://%s?identify=0&diagnose=0",
             FAKE_J2534_DLL_PATH);
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    wait_for_writes(get_write_count, 8, 200);
    expect_write(0, 0x01, 0x00);
    expect_write(1, 0x01, 0x20);
    expect_write(2, 0x01, 0x40);
    expect_write(3, 0x01, 0x60);
    expect_write(4, 0x01, 0x80);
    expect_write(5, 0x01, 0xA0);
    expect_write(6, 0x01, 0x04); /* the rotation: two fast, one slow */
    expect_write(7, 0x01, 0x0C);

    ecuio_channel_support_t s = {};
    EXPECT_TRUE(wait_for_support(session, s, [](const ecuio_channel_support_t& r) {
        return (r.flags & ECUIO_SUPPORT_COMPLETE) != 0;
    }, 2000)) << "flags " << s.flags;
    EXPECT_EQ(s.flags, ECUIO_SUPPORT_PROBED | ECUIO_SUPPORT_COMPLETE);
    EXPECT_EQ(s.rx_id, 0x7E8u);
    EXPECT_EQ(s.ranges, 0x3Fu);
    const uint8_t want[32] = {0x9F, 0xFF, 0x9F, 0xE3, 0xFF, 0xFF, 0xFF, 0xFF,
                              0xFF, 0xFF, 0x7F, 0xFD, 0xF7, 0x00, 0x00, 0x03,
                              0x00, 0x04, 0x00, 0x01, 0x44, 0x00, 0x00, 0x00};
    EXPECT_EQ(memcmp(s.pid_bitmap, want, sizeof(want)), 0);
    EXPECT_EQ(s.pids_supported, 95u);
    EXPECT_EQ(s.pids_through, 0xC0u) << "A0's bitmap covers A1 to C0";
    EXPECT_EQ(s.requests, 92u);
    EXPECT_EQ(s.dropped, 0u);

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

TEST_F(J2534AdoptionTest, UdsGenericPollsItsDidsAndDecodesTheReply)
{
    char uri[700];
    snprintf(uri, sizeof(uri), "j2534://%s?profile=uds-generic&did=1E1C:u16",
             FAKE_J2534_DLL_PATH);
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    ASSERT_NE(set, nullptr);
    ASSERT_EQ(set->count, 1u);
    EXPECT_STREQ(set->defs[0].name, "DID 1E1C");
    StreamCapture cap;
    ASSERT_EQ(ecuio_register_frame_callback(session, capture_cb, &cap),
              ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    wait_for_count(cap, 1, 100);

    expect_request(0, 7u, 0x7E0, 0x22, 0x1E, 0x1C);

    ASSERT_GE(cap.count.load(), 1);
    ecuio_frame_t f = {};
    f.arbitration_id = cap.arbitration_ids[0];
    memcpy(f.data, cap.payloads[0], cap.payload_lens[0]);
    f.data_length = cap.payload_lens[0];
    ASSERT_EQ(ecuio_def_applies_to_frame(&set->defs[0], &f), 1);
    double v = 0.0;
    ASSERT_EQ(ecuio_decode_signal(&set->defs[0], f.data, f.data_length, &v),
              ECUIO_DECODE_OK);
    EXPECT_EQ(v, double{(0x12 << 8) | 0x34});

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

} // namespace

#endif // _WIN32
