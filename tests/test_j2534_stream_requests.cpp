
#include "test_j2534_stream_support.h"
#include "test_paths.h"

#ifdef _WIN32

namespace {
TEST_F(J2534AdoptionTest, RequestLoopWritesMode01AndReceivesStrippedEcho)
{
    char uri[700];
    snprintf(uri, sizeof(uri),
             "j2534://%s?profile=raw&filter=0x7E8&poll=0x0C",
             FAKE_J2534_DLL_PATH);

    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);

    StreamCapture cap;
    ASSERT_EQ(ecuio_register_frame_callback(session, capture_cb, &cap),
              ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

    wait_for_count(cap, 3, 100);   /* ~1 s budget for 3 requests */

    const int received = cap.count.load();
    unsigned long wc = 0;
    get_write_count(&wc);

    EXPECT_GE(received, 3);
    EXPECT_GE(wc, 3u);
    if (wc >= static_cast<unsigned long>(received)) {
        EXPECT_LE(wc - static_cast<unsigned long>(received), 2u);
    } else {
        ADD_FAILURE() << "received more echoes than writes: "
                      << received << " > " << wc;
    }

    const Sent w = write_at(0);
    expect_request(0, 6u, 0x7E0, 0x01, 0x0C); /* Mode 01, PID, no PCI */
    EXPECT_EQ(w.b[0] | w.b[1], 0x00u);
    EXPECT_NE(w.flags & ECUIO_PT_TX_ISO15765_FRAME_PAD, 0u); /* adapter pads */

    EXPECT_EQ(cap.arbitration_ids[0], 0x7E8u);
    EXPECT_EQ(cap.payloads[0][0], 0x41u);    /* mode echo at offset 0 */
    EXPECT_EQ(cap.payloads[0][1], 0x0Cu);
    EXPECT_EQ(cap.payloads[0][2], 0x1Fu);
    EXPECT_EQ(cap.payloads[0][3], 0x40u);
    EXPECT_EQ(static_cast<unsigned>(cap.payload_lens[0]), 4u);

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
}

TEST_F(J2534AdoptionTest, RawListensToTheEngineEcu)
{
    char uri[700];
    snprintf(uri, sizeof(uri), "j2534://%s?profile=raw", FAKE_J2534_DLL_PATH);
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(session, &info), ECUIO_OK);
    ASSERT_EQ(info.channel_count, 1u);
    EXPECT_EQ(info.rx_ids[0], 0x7E8u);
    StreamCapture cap;
    ASSERT_EQ(ecuio_register_frame_callback(session, capture_cb, &cap), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    unsigned long fid = 0, ftype = 0, len = 0;
    unsigned char mask[12] = {}, pattern[12] = {};
    get_last_filter(&fid, &ftype, mask, pattern, &len);
    EXPECT_NE(fid, 0u) << "a filter, for the engine ECU";
    EXPECT_EQ(pattern[2], 0x07);
    EXPECT_EQ(pattern[3], 0xE8);
    const unsigned char other[7] = {0x00, 0x00, 0x07, 0xE9, 0x41, 0x0C, 0x01};
    const unsigned char reply[8] = {0x00, 0x00, 0x07, 0xE8, 0x41, 0x0C, 0x1F, 0x40};
    inject(other, sizeof(other), 1000, 0, 1);
    inject(reply, sizeof(reply), 2000, 0, 1);
    wait_for_count(cap, 1, 200);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
    ASSERT_EQ(cap.count.load(), 1) << "the 0x7E9 frame isn't the engine ECU's";
    EXPECT_EQ(cap.arbitration_ids[0], 0x7E8u);
    EXPECT_EQ(cap.payload_lens[0], 4u);
    EXPECT_EQ(cap.payloads[0][0], 0x41);
    EXPECT_EQ(cap.payloads[0][3], 0x40);

    snprintf(uri, sizeof(uri), "j2534://%s?profile=raw&poll=0x0C",
             FAKE_J2534_DLL_PATH);
    ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);
    wait_for_writes(get_write_count, 1, 300);
    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    ecuio_session_destroy(session);
    expect_request(0, 6u, 0x7E0, 0x01, 0x0C);
}

} // namespace

#endif // _WIN32
