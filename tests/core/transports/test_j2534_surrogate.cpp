#include "test_j2534_surrogate_support.h"
#if ECUIO_HAVE_J2534

#include "../../../core/src/transports/j2534_surrogate_client.h"

namespace {

void put_pair(unsigned char* buf, uint32_t param, uint32_t value)
{
    memcpy(buf + 0, &param, 4);
    memcpy(buf + 4, &value, 4);
}

} // namespace

TEST(J2534SurrogateTest, ReadPumpIsGatedOnConnect)
{
    EnvArm lenient("ECUIO_FAKE_LENIENT_READ", "1");
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);

    SurCapture cap;
    const unsigned char f0[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, f0, 8, 500, 0), ECUIO_OK);

    const bool early = wait_until(
        [&]() { drain_sur_frames(h, &cap); return cap.count.load() > 0; },
        1500, 50);
    EXPECT_FALSE(early) << "frame flowed before CONNECT: pump gating broken";
    EXPECT_EQ(cap.count.load(), 0);

    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

    const bool delivered = wait_until(
        [&]() { drain_sur_frames(h, &cap); return cap.count.load() >= 1; },
        10000, 50);
    ASSERT_TRUE(delivered);
    EXPECT_EQ(cap.count.load(), 1);
    EXPECT_EQ(memcmp(cap.payloads[0], f0, 8), 0);
    EXPECT_EQ(cap.timestamps[0], 500u);

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

TEST(J2534SurrogateTest, RequestIdsSkipZeroOnWrap)
{
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
              ECUIO_OK);
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
    h->next_request_id = 0xFFFFFFFFu;
    for (int i = 0; i < 2; ++i) {
        unsigned char out[8] = {};
        uint32_t out_len = 0;
        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                        nullptr, 0, out, sizeof(out), &out_len),
                  ECUIO_OK)
            << i;
    }
    EXPECT_EQ(h->next_request_id, 2u);
    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

TEST(J2534SurrogateTest, ASegmentedWriteGetsADeadlineByItsLength)
{
    using ecuio_sur_client::write_deadline_ms;
    EXPECT_EQ(write_deadline_ms(3000, 4 + 7, 1000), 3000u);
    EXPECT_EQ(write_deadline_ms(3000, 4 + 8, 1000),
              3000u + 1000u + ecuio_sur_client::kWriteMsPerConsecutiveFrame);
    EXPECT_EQ(write_deadline_ms(3000, ECUIO_SUR_MSG_MAX, 1000),
              3000u + 1000u +
                  ((ECUIO_SUR_MSG_MAX - 4 - 6 + 6) / 7) *
                      ecuio_sur_client::kWriteMsPerConsecutiveFrame);
    EXPECT_EQ(write_deadline_ms(3000, ECUIO_SUR_LONG_MSG_MAX, UINT32_MAX),
              UINT32_MAX);
    const uint32_t frames = (4095 - 6 + 6) / 7;
    EXPECT_EQ(write_deadline_ms(3000, ECUIO_SUR_LONG_MSG_MAX, 1000),
              3000u + 1000u +
                  frames * ecuio_sur_client::kWriteMsPerConsecutiveFrame);
    EXPECT_LT(write_deadline_ms(3000, 100, 1000),
              write_deadline_ms(3000, ECUIO_SUR_LONG_MSG_MAX, 1000));
}

TEST(J2534SurrogateTest, OpenConnectFilterAndWriteRoundTrip)
{
    EnvArm lenient_read("ECUIO_FAKE_LENIENT_READ", "1");
    EnvArm lenient_write("ECUIO_FAKE_LENIENT_WRITE", "1");
    {
        PageScope scope;
        fake_control::Page* page = scope.page;
        ASSERT_NE(page, nullptr);
        ASSERT_TRUE(fake_control::set(page, "ECUIO_FAKE_ZERO_IDS", "1"));
        ASSERT_TRUE(fake_control::set(page, "ECUIO_FAKE_LENIENT_READ", "1"));

        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        unsigned long channel = 0x55;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
        EXPECT_EQ(channel, 0ul);

        const unsigned char f0[8] = {0, 0, 0x07, 0xE8, 0x41, 0x0C, 0x1F, 0x40};
        ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, f0, 8, 700, 0),
                  ECUIO_OK);
        SurCapture cap;
        ASSERT_TRUE(wait_until(
            [&]() {
                drain_sur_frames(h, &cap);
                return cap.count.load() >= 1;
            },
            10000, 50))
            << "channel 0 read as no channel";
        EXPECT_EQ(memcmp(cap.payloads[0], f0, 8), 0);

        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
        EXPECT_EQ(fake_control::disconnects(page), 1u)
            << "channel 0 left connected";
        EXPECT_EQ(fake_control::closes(page), 1u) << "device 0 left open";
    }
    {
        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        unsigned long channel = 0;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

        const unsigned char mask[4] = {0x00, 0x00, 0x07, 0xFF};
        const unsigned char pattern[4] = {0x00, 0x00, 0x07, 0xE8};

        unsigned long filter_id = 0;
        ASSERT_EQ(ecuio_j2534_sur_start_msg_filter(
                      h, channel, ECUIO_PT_PASS_FILTER, mask, 4, pattern, 4,
                      nullptr, 0, 0, &filter_id),
                  ECUIO_OK);
        EXPECT_GE(filter_id, 1ul);

        unsigned long junk = 0;
        EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(
                      h, channel, ECUIO_PT_PASS_FILTER, mask, 4, pattern, 3,
                      nullptr, 0, 0, &junk),
                  ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(
                      h, channel, ECUIO_PT_PASS_FILTER, mask, 4, pattern, 4,
                      pattern, 4, 0, &junk),
                  ECUIO_ERR_INVALID_ARGUMENT);

        EXPECT_EQ(ecuio_j2534_sur_stop_msg_filter(h, channel, filter_id),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_j2534_sur_stop_msg_filter(h, channel, filter_id),
                  ECUIO_ERR_VENDOR_REFUSED);

        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
    }
    {
        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        unsigned long channel = 0;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

        const unsigned char req[3] = {0x01, 0x0C, 0x00};
        const unsigned char expect[3] = {0x41, 0x0C, 0x00};
        uint32_t num_written = 0;
        ASSERT_EQ(ecuio_j2534_sur_write_frame(h, channel, req, 3, 0, 1000,
                                              &num_written),
                  ECUIO_OK);
        EXPECT_EQ(num_written, 1u);

        SurCapture cap;
        const bool delivered = wait_until(
            [&]() {
                drain_sur_frames(h, &cap);
                return cap.count.load() >= 1;
            },
            10000, 50);
        ASSERT_TRUE(delivered);
        ASSERT_EQ(cap.count.load(), 1);
        EXPECT_EQ(cap.payloads[0][0], expect[0]);
        EXPECT_EQ(memcmp(cap.payloads[0], expect, 3), 0);

        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
    }
    {
        PageScope scope;
        fake_control::Page* page = scope.page;
        ASSERT_NE(page, nullptr);
        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        unsigned long channel = 0;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

        for (const uint32_t len :
             {uint32_t{ECUIO_SUR_MSG_MAX}, uint32_t{ECUIO_SUR_MSG_MAX + 1},
              uint32_t{ECUIO_SUR_LONG_MSG_MAX}}) {
            std::vector<unsigned char> msg(len);
            for (uint32_t i = 0; i < len; ++i) {
                msg[i] = static_cast<unsigned char>(i * 7 + len);
            }
            const uint32_t before = fake_control::writes(page);
            uint32_t written = 0;
            ASSERT_EQ(ecuio_j2534_sur_write_frame(h, channel, msg.data(), len,
                                                  0, 1000, &written),
                      ECUIO_OK)
                << len;
            EXPECT_EQ(written, 1u);
            fake_control::Write w;
            ASSERT_TRUE(fake_control::recorded_write(page, before, &w)) << len;
            EXPECT_EQ(w.whole, len);
            EXPECT_EQ(w.sum, fake_control::write_sum(msg.data(), len)) << len;
        }
        const unsigned char req[3] = {0x01, 0x0C, 0x00};
        EXPECT_EQ(
            ecuio_j2534_sur_write_frame(h, channel, req, 3, 0, 1000, nullptr),
            ECUIO_OK)
            << "the pipe is in step after the long ones";
        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
    }
}

TEST(J2534SurrogateTest, MalformedRequestsAreRefusedAtBothEnds)
{
    {
        ecuio_j2534_sur_handle_t* h = nullptr;
        EXPECT_EQ(ecuio_j2534_sur_open(nullptr, fake_dll_arch(), &h),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(
            ecuio_j2534_sur_open(FAKE_J2534_DLL_PATH, fake_dll_arch(), nullptr),
            ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_close(nullptr), ECUIO_OK);

        const unsigned char req[6] = {0x00, 0x00, 0x07, 0xE0, 0x01, 0x0C};
        const unsigned char id[4] = {0x00, 0x00, 0x07, 0xE8};
        unsigned long filter = 0;
        ecuio_pt_rx_t rx = {};
        bool got = false;
        char fw[ECUIO_SUR_TEXT_MAX], dll[ECUIO_SUR_TEXT_MAX],
            api[ECUIO_SUR_TEXT_MAX];
        EXPECT_EQ(
            ecuio_j2534_sur_write_frame(nullptr, 0, req, 6, 0, 0, nullptr),
            ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_ioctl(nullptr, 0,
                                        ECUIO_PT_IOCTL_CLEAR_RX_BUFFER, nullptr,
                                        0, nullptr, 0, nullptr),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_read_version(nullptr, fw, dll, api),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(
                      nullptr, 0, ECUIO_PT_PASS_FILTER, id, 4, id, 4, nullptr,
                      0, 0, &filter),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_read_msg(nullptr, 0, &rx, 0, &got),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_inject_test_frame(nullptr, req, 6, 0, 0),
                  ECUIO_ERR_NULL_ARGUMENT);
    }
    {
        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        struct Closer {
            ecuio_j2534_sur_handle_t* h;
            ~Closer() { (void)ecuio_j2534_sur_close(h); }
        } closer{h};

        const unsigned char req[6] = {0x00, 0x00, 0x07, 0xE0, 0x01, 0x0C};
        const unsigned char big[65] = {};
        const unsigned char mask[4] = {0xFF, 0xFF, 0xFF, 0xFF};
        const unsigned char id[4] = {0x00, 0x00, 0x07, 0xE8};
        unsigned long filter = 0;

        EXPECT_EQ(ecuio_j2534_sur_write_frame(h, 0, req, 6, 0, 0, nullptr),
                  ECUIO_ERR_VENDOR_REFUSED);
        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, 0, ECUIO_PT_IOCTL_CLEAR_RX_BUFFER,
                                        nullptr, 0, nullptr, 0, nullptr),
                  ECUIO_ERR_VENDOR_REFUSED);
        EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(h, 0, ECUIO_PT_PASS_FILTER,
                                                   mask, 4, id, 4, nullptr, 0,
                                                   0, &filter),
                  ECUIO_ERR_VENDOR_REFUSED);
        EXPECT_EQ(ecuio_j2534_sur_stop_msg_filter(h, 0, 0),
                  ECUIO_ERR_VENDOR_REFUSED);
        EXPECT_EQ(ecuio_j2534_sur_disconnect_channel(h, 0), ECUIO_OK)
            << "the child refuses it too, but a disconnect's status is ignored";

        EXPECT_EQ(ecuio_j2534_sur_write_frame(h, 0, req, 0, 0, 0, nullptr),
                  ECUIO_ERR_INVALID_ARGUMENT);
        const std::vector<unsigned char> past(ECUIO_SUR_LONG_MSG_MAX + 1);
        EXPECT_EQ(ecuio_j2534_sur_write_frame(h, 0, past.data(),
                                              ECUIO_SUR_LONG_MSG_MAX + 1, 0, 0,
                                              nullptr),
                  ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, 0, ECUIO_PT_IOCTL_SET_CONFIG, big,
                                        65, nullptr, 0, nullptr),
                  ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, 0, ECUIO_PT_IOCTL_SET_CONFIG,
                                        nullptr, 8, nullptr, 0, nullptr),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(
                      h, 0, ECUIO_PT_FLOW_CONTROL_FILTER, mask, 4, id, 4,
                      nullptr, 4, 0, &filter),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(h, 0, ECUIO_PT_PASS_FILTER,
                                                   mask, 4, id, 4, big, 13, 0,
                                                   &filter),
                  ECUIO_ERR_INVALID_ARGUMENT)
            << "flow control past 12 bytes";
        EXPECT_EQ(
            ecuio_j2534_sur_start_msg_filter(h, 0, ECUIO_PT_FLOW_CONTROL_FILTER,
                                             mask, 4, id, 4, id, 3, 0, &filter),
            ECUIO_ERR_INVALID_ARGUMENT)
            << "flow control a byte short";
        EXPECT_EQ(ecuio_j2534_sur_inject_test_frame(h, req, 0, 0, 0),
                  ECUIO_ERR_INVALID_ARGUMENT);

        unsigned long channel = 0;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);
        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_SET_CONFIG,
                                        big, 7, nullptr, 0, nullptr),
                  ECUIO_ERR_VENDOR_REFUSED);
        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel,
                                        ECUIO_PT_IOCTL_CLEAR_RX_BUFFER, nullptr,
                                        0, nullptr, 0, nullptr),
                  ECUIO_OK);
    }
    {
        PageScope scope;
        fake_control::Page* page = scope.page;
        ASSERT_NE(page, nullptr);
        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        unsigned long channel = 0;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

        struct Shape {
            uint32_t type, mask, pattern, fc;
            bool ok;
        };
        const uint32_t pass = ECUIO_PT_PASS_FILTER;
        const uint32_t block = ECUIO_PT_BLOCK_FILTER;
        const uint32_t flow = ECUIO_PT_FLOW_CONTROL_FILTER;
        const Shape shapes[] = {
            {pass, 0, 0, 0, false},   {pass, 4, 3, 0, false},
            {pass, 4, 4, 4, false},   {block, 4, 4, 2, false},
            {flow, 4, 4, 2, false},   {flow, 4, 4, 0, false},
            {pass, 13, 13, 0, false}, {pass, 4, 4, 0, true},
            {flow, 4, 4, 4, true},
        };
        for (const Shape& s : shapes) {
            SCOPED_TRACE(::testing::Message()
                         << "type " << s.type << ", lengths " << s.mask << "/"
                         << s.pattern << "/" << s.fc);
            EXPECT_EQ(ecuio_sur_filter_lengths_ok(s.type, s.mask, s.pattern,
                                                  s.fc) != 0,
                      s.ok);
            ecuio_sur_request_t req = {};
            req.request_id = h->next_request_id++;
            req.opcode = ECUIO_SUR_OP_START_FILTER;
            req.u.start_filter.channel_id = static_cast<uint32_t>(channel);
            req.u.start_filter.filter_type = s.type;
            req.u.start_filter.mask_len = s.mask;
            req.u.start_filter.pattern_len = s.pattern;
            req.u.start_filter.fc_len = s.fc;
            memset(req.u.start_filter.mask, 0xFF,
                   sizeof req.u.start_filter.mask);
            const uint32_t before = fake_control::filters_started(page);
            ecuio_sur_response_t resp = {};
            ASSERT_TRUE(
                ecuio_sur_client::transact(h, req, &resp, h->transact_ms));
            EXPECT_EQ(resp.status ==
                          static_cast<int32_t>(ECUIO_PT_STATUS_NOERROR),
                      s.ok);
            EXPECT_EQ(fake_control::filters_started(page) - before,
                      s.ok ? 1u : 0u)
                << "the vendor was handed the filter";
        }

        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, 0x05, nullptr, 0, nullptr,
                                        0, nullptr),
                  ECUIO_ERR_VENDOR_REFUSED);

        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
    }
}


TEST(J2534SurrogateTest, IoctlCopiesAtMostItsCapacity)
{
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
    EXPECT_EQ(ecuio_j2534_sur_get_transact_ms(h), 3000u);
    ecuio_j2534_sur_set_transact_ms(h, 200);
    EXPECT_EQ(ecuio_j2534_sur_get_transact_ms(h), 200u);
    ecuio_j2534_sur_set_transact_ms(h, 0);
    EXPECT_EQ(ecuio_j2534_sur_get_transact_ms(h), 3000u);
    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

    unsigned char out[24];
    memset(out, 0xAA, sizeof(out));
    uint32_t out_len = 0;
    ASSERT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, 2, &out_len),
              ECUIO_OK);
    EXPECT_EQ(out_len, 4u);
    const uint32_t mv = 13800;
    EXPECT_EQ(memcmp(out, &mv, 2), 0);
    EXPECT_EQ(out[2], 0xAA) << "wrote past the capacity";

    unsigned char q[16];
    put_pair(q, 0x10, 0);
    put_pair(q + 8, 0x11, 0);
    memset(out, 0xAA, sizeof(out));
    ASSERT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_GET_CONFIG,
                                    q, 16, out, 12, &out_len),
              ECUIO_OK);
    EXPECT_EQ(out_len, 16u);
    EXPECT_EQ(get_u32(out), 0x10u);
    EXPECT_EQ(get_u32(out + 8), 0x11u);
    EXPECT_EQ(out[12], 0xAA) << "wrote past the capacity";

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

TEST(J2534SurrogateTest, TimedOutOpDoesNotDesyncNextRequest)
{
    SetEnvironmentVariableA("ECUIO_FAKE_IOCTL_DELAY_MS", "3000");
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
    SetEnvironmentVariableA("ECUIO_FAKE_IOCTL_DELAY_MS", nullptr);
    ecuio_j2534_sur_set_transact_ms(h, 2000);

    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

    unsigned char out[8] = {};
    uint32_t out_len = 0;
    EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_ERR_SURROGATE_FAILED);

    out_len = 0;
    EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_OK);
    EXPECT_EQ(out_len, 4u);
    EXPECT_EQ(get_u32(out), 13800u);

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

#endif
