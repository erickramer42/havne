
#include "test_j2534_stream_support.h"
#include "test_paths.h"

#ifdef _WIN32

namespace {
uint32_t page_last_flow_id()
{
    const fake_control::Filter f = fake_control::last_filter(fake_page());
    return (uint32_t(f.flow[0]) << 24) | (uint32_t(f.flow[1]) << 16) |
           (uint32_t(f.flow[2]) << 8) | f.flow[3];
}

TEST_F(J2534AdoptionTest, Obd2SchedulerRotatesPidsInSetOrder)
{
    char uri[700];
    snprintf(
        uri, sizeof(uri),
        "j2534://%s?profile=obd2&filter=0x7E8&probe=0&identify=0&diagnose=0",
        FAKE_J2534_DLL_PATH);

    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);

    StreamCapture cap;
    ASSERT_EQ(ecuio_register_frame_callback(session, capture_cb, &cap),
              ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    wait_for_writes(get_write_count, 16, 250);
    const uint8_t want[16] = {0x04, 0x0C, 0x05, 0x0D, 0x11, 0x0F, 0x10, 0x06,
                              0x2F, 0x08, 0x0A, 0x42, 0x0B, 0x0E, 0x5C, 0x22};
    for (unsigned long i = 0; i < 16; ++i) {
        expect_write(i, 0x01, want[i]);
    }

    wait_for_count(cap, 3, 100);
    ASSERT_GE(cap.count.load(), 3);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(cap.arbitration_ids[i], 0x7E8u);
        EXPECT_EQ(cap.payloads[i][0], 0x41u);
    }
    EXPECT_EQ(cap.payloads[0][1], 0x04u);
    EXPECT_EQ(cap.payloads[1][1], 0x0Cu);
    EXPECT_EQ(cap.payloads[1][2], 0x1Fu);
    EXPECT_EQ(cap.payloads[1][3], 0x40u);
    EXPECT_EQ(cap.payloads[2][1], 0x05u);
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

TEST_F(J2534AdoptionTest, BareJ2534UriDerivesObd2ChannelAndStarts)
{
    char uri[512];
    snprintf(uri, sizeof(uri), "j2534://%s", FAKE_J2534_DLL_PATH);

    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
    EXPECT_EQ(ecuio_session_signal_set(session), ecuio_obd2_signal_set());
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    unsigned long fid = 0, ftype = 0, len = 0;
    unsigned char mask[12] = {}, pattern[12] = {};
    get_last_filter(&fid, &ftype, mask, pattern, &len);
    EXPECT_NE(fid, 0u);
    EXPECT_EQ(ftype, ECUIO_PT_FLOW_CONTROL_FILTER);
    EXPECT_EQ(len, 4u);
    EXPECT_EQ(mask[0], 0xFFu); EXPECT_EQ(mask[1], 0xFFu);
    EXPECT_EQ(mask[2], 0xFFu); EXPECT_EQ(mask[3], 0xFFu);
    EXPECT_EQ(pattern[0], 0x00u); EXPECT_EQ(pattern[1], 0x00u);
    EXPECT_EQ(pattern[2], 0x07u); EXPECT_EQ(pattern[3], 0xE8u);

    wait_for_writes(get_write_count, 3, 200);
    expect_request(0, 6u, 0x7E0, 0x01, 0x00);

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

TEST_F(J2534AdoptionTest, TxidOverrideRewritesDerivedTransmitTarget)
{
    char uri[512];
    snprintf(uri, sizeof(uri),
             "j2534://%s?txid=0x7DF", FAKE_J2534_DLL_PATH);

    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    unsigned long fid = 0, ftype = 0, len = 0;
    unsigned char mask[12] = {}, pattern[12] = {};
    get_last_filter(&fid, &ftype, mask, pattern, &len);
    EXPECT_NE(fid, 0u);
    EXPECT_EQ(len, 4u);
    EXPECT_EQ(pattern[3], 0xE8u);          /* rx stays derived 7E8 */

    wait_for_writes(get_write_count, 3, 200);
    const Sent first = write_at(0);
    ASSERT_EQ(first.len, 6u);
    EXPECT_EQ(first.b[2], 0x07u);
    EXPECT_EQ(first.b[3], 0xDFu); /* tx 7DF */

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

TEST_F(J2534AdoptionTest, AFunctionalRequestsFlowControlGoesToThePhysicalId)
{
    struct Case {
        const char* query;
        uint32_t flow;
        uint8_t tx_low;
    };
    for (const Case& k :
         {Case{"?txid=0x7DF", 0x7E0, 0xDF},
          Case{"?profile=raw&filter=0x7E9&poll=0x00&txid=0x7DF", 0x7E1, 0xDF},
          Case{"", 0x7E0, 0xE0}}) {
        SCOPED_TRACE(k.query);
        fake_control::reset(fake_page());
        char uri[700];
        snprintf(uri, sizeof(uri), "j2534://%s%s", FAKE_J2534_DLL_PATH,
                 k.query);
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
        unsigned long fid = 0, ftype = 0, len = 0;
        unsigned char mask[12] = {}, pattern[12] = {};
        get_last_filter(&fid, &ftype, mask, pattern, &len);
        EXPECT_EQ(ftype,
                  static_cast<unsigned long>(ECUIO_PT_FLOW_CONTROL_FILTER));
        EXPECT_EQ(page_last_flow_id(), k.flow);
        wait_for_writes(get_write_count, 1, 200);
        EXPECT_EQ(write_at(0).b[3], k.tx_low) << "the request's own ID";
        EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
        ecuio_session_destroy(session);
    }
}

TEST_F(J2534AdoptionTest, RequestsGoToTheirDefsChannel)
{
    static const ecuio_channel_decl_t kChannels[] = {
        {0x7E8u, 0x7E0u, 0, 0, {}}, {0x7E9u, 0x7E1u, 0, 0, {}}};
    static ecuio_signal_def_t defs[2] = {};
    defs[0].id = 1;
    defs[0].kind = ECUIO_VALUE_UINT;
    defs[0].start_byte = 3;
    defs[0].bit_length = 8;
    defs[0].scale = 1.0;
    defs[0].message_id = 0x7E9u;
    defs[0].mux_length = 3;
    defs[0].mux_key = 0x62120Cu;
    defs[1] = defs[0];
    defs[1].id = 2;
    defs[1].start_byte = 2;
    defs[1].message_id = 0x7E8u;
    defs[1].mux_length = 2;
    defs[1].mux_key = 0x410Cu;
    std::snprintf(defs[1].name, sizeof defs[1].name, "%s", "Engine RPM");
    static ecuio_signal_set_t set = {};
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = 2;
    set.defs = defs;
    set.channel_count = 2;
    set.channels = kChannels;
    ASSERT_EQ(ecuio_profile_register("test-mode01-routing", &set, nullptr), ECUIO_OK);

    char uri[700];
    snprintf(
        uri, sizeof(uri),
        "j2534://%s?profile=test-mode01-routing&probe=0&identify=0&diagnose=0",
        FAKE_J2534_DLL_PATH);
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    wait_for_writes(get_write_count, 4, 200);
    for (unsigned long i = 0; i < 4; i += 2) {
        expect_request(i, 6u, 0x7E0, 0x01, 0x0C);
        expect_request(i + 1, 7u, 0x7E1, 0x22, 0x12, 0x0C);
    }

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

} // namespace

#endif // _WIN32
