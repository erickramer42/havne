// File/layer: tests/test_j2534_surrogate.cpp | GTest, HARNESS tier
// Testing: HARNESS: J2534SurrogateTest (test_j2534_surrogate)
//
// ARCH note: in the x64 configure this is all-x64 (CI-valid IPC test);
// the true cross-arch case (x64 test process -> x86 surrogate -> x86
// fake) runs when ECUIO_SURROGATE_EXE points at Win32-tree artifacts.
// The write/ioctl/filter assertions are deliberately observable
// through RETURN VALUES and frames read back over the pipe alone (no
// fake-instance hooks) so they hold in BOTH architectures unchanged:
// an x64 test cannot reach into the x86 child's fake instance.

#include "test_j2534_surrogate_support.h"
#ifdef _WIN32

#include "../core/src/j2534_surrogate_client.h"

namespace {

/* Flattened-SCONFIG helper: one (Parameter, Value) u32 pair, host
 * endianness (memcpy): valid because every participant in this
 * suite is x86 or x64, both little-endian, and both sides of the
 * wire use memcpy-based (un)flattening. */
void put_pair(unsigned char* buf, uint32_t param, uint32_t value)
{
    memcpy(buf + 0, &param, 4);
    memcpy(buf + 4, &value, 4);
}

} // namespace

TEST(J2534SurrogateTest, ReadPumpIsGatedOnConnect)
{
    /* Frame injected PRE-connect parks in the fake's FIFO; the child's
     * read gate (no channel connected yet) must hold it there. It
     * arrives only after CONNECT: the fake's InjectFrame and ReadMsgs
     * share one queue,
     * so parking is real, not an artifact of separate containers. */
    EnvArm lenient("ECUIO_FAKE_LENIENT_READ", "1");
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);

    SurCapture cap;
    const unsigned char f0[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    ASSERT_EQ(ecuio_j2534_sur_inject_test_frame(h, f0, 8, 500, 0), ECUIO_OK);

    /* Pre-connect: nothing may arrive. Predicate drains as it waits. */
    const bool early = wait_until(
        [&]() { drain_sur_frames(h, &cap); return cap.count.load() > 0; },
        1500, 50);
    EXPECT_FALSE(early) << "frame flowed before CONNECT: pump gating broken";
    EXPECT_EQ(cap.count.load(), 0);

    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

    /* Post-connect: the parked frame arrives. */
    const bool delivered = wait_until(
        [&]() { drain_sur_frames(h, &cap); return cap.count.load() >= 1; },
        10000, 50);
    ASSERT_TRUE(delivered);
    EXPECT_EQ(cap.count.load(), 1);
    EXPECT_EQ(memcmp(cap.payloads[0], f0, 8), 0);
    EXPECT_EQ(cap.timestamps[0], 500u);

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

/* J2534 doesn't reserve 0 as a device or channel ID, so the child
 * tracks both with presence flags. With a fake that hands out 0 for
 * each, a frame still flows once connected, and a close with no
 * disconnect first still has the child disconnect channel 0 and close
 * device 0 as it shuts down. */
TEST(J2534SurrogateTest, OpenConnectFilterAndWriteRoundTrip)
{
    EnvArm lenient_read("ECUIO_FAKE_LENIENT_READ", "1");
    EnvArm lenient_write("ECUIO_FAKE_LENIENT_WRITE", "1");
    {
        fake_control::Page* page = fake_control::create_for_this_process();
        ASSERT_NE(page, nullptr);
        fake_control::reset(page);
        struct PageReset {
            fake_control::Page* p;
            ~PageReset() { fake_control::reset(p); }
        } page_reset{page};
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
        /* Register a PASS filter for a 29-bit-style 4-byte pattern, stop
         * it, then stop it AGAIN: the strict-vendor stop-twice refusal
         * must surface as an error, proving vendor status isn't being
         * flattened into silent success anywhere on the relay. */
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

        /* Malformed shapes are refused client-side before the pipe. */
        unsigned long junk = 0;
        EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(
                      h, channel, ECUIO_PT_PASS_FILTER, mask, 4, pattern,
                      3, /* length mismatch */
                      nullptr, 0, 0, &junk),
                  ECUIO_ERR_INVALID_ARGUMENT);
        /* Flow control on a non-FC filter is also refused. */
        EXPECT_EQ(ecuio_j2534_sur_start_msg_filter(
                      h, channel, ECUIO_PT_PASS_FILTER, mask, 4, pattern, 4,
                      pattern, 4, 0, &junk),
                  ECUIO_ERR_INVALID_ARGUMENT);

        EXPECT_EQ(ecuio_j2534_sur_stop_msg_filter(h, channel, filter_id),
                  ECUIO_OK);
        EXPECT_EQ(
            ecuio_j2534_sur_stop_msg_filter(h, channel, filter_id),
            ECUIO_ERR_VENDOR_REFUSED); /* already stopped: strict vendor */

        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
    }
    {
        /* The full vendor request path minus a vehicle: WRITE crosses the
         * pipe, the surrogate materializes a PASSTHRU_MSG and calls
         * PassThruWriteMsgs, the fake records it and enqueues its
         * deterministic echo (byte 0 + 0x40), and our next OP_READ brings
         * it back over the pipe. Observable from EITHER architecture: no
         * fake-instance hooks involved. */
        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        unsigned long channel = 0;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

        /* A realistic Mode-01 request shape (service 0x01, PID 0x0C RPM). */
        const unsigned char req[3] = {0x01, 0x0C, 0x00};
        const unsigned char expect[3] = {0x41, 0x0C, 0x00}; /* +0x40 */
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
        fake_control::Page* page = fake_control::create_for_this_process();
        ASSERT_NE(page, nullptr);
        fake_control::reset(page);
        struct PageReset {
            fake_control::Page* p;
            ~PageReset() { fake_control::reset(p); }
        } page_reset{page};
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
        EXPECT_EQ(ecuio_j2534_sur_close(nullptr), ECUIO_OK); /* free(nullptr) */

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

        /* The child's: no channel is connected yet. */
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

        /* The client's: nothing crosses the pipe. */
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

        /* The child's, connected: 7 bytes are no whole SCONFIG pair. */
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
        /* Both ends must refuse an out-of-contract ioctl: the loader seam
         * returns NOT_IMPLEMENTED before the pipe; the CHILD whitelist
         * (patched into the OP_IOCTL handler) must independently fail it
         * if a request somehow arrives: it answers STATUS_FAILED, as a
         * strict vendor would, which crosses the pipe as
         * ECUIO_ERR_VENDOR_REFUSED. Driving the client directly (this
         * suite) exercises the child side. */
        ecuio_j2534_sur_handle_t* h = nullptr;
        ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h),
                  ECUIO_OK);
        unsigned long channel = 0;
        ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

        /* 0x05 = FIVE_BAUD_INIT: pointer-bearing, never shapable. */
        EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, 0x05, nullptr, 0, nullptr,
                                        0, nullptr),
                  ECUIO_ERR_VENDOR_REFUSED);

        EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
    }
}

/* ================= WRITE / IOCTL / FILTER relay ================= */

/* The caller's capacity bounds the copy, and out_len still reports
 * the whole result, so a cut shows: the loader passes callers' buffers
 * straight through (FakeFixture's twin, through the loader). */
TEST(J2534SurrogateTest, IoctlCopiesAtMostItsCapacity)
{
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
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

/* A mid-session vendor call that outlives the client's transact
 * timeout leaves its response in flight. The NEXT request must
 * recover (consume the stale response), not desync against it.
 * Without that, this second, valid ioctl fails on a request-ID
 * mismatch. Knob armed BEFORE open (the child snapshots the environment at
 * spawn; SetEnvironmentVariableA afterwards does not propagate) and
 * restored before any later test spawns. */
TEST(J2534SurrogateTest, TimedOutOpDoesNotDesyncNextRequest)
{
    SetEnvironmentVariableA("ECUIO_FAKE_IOCTL_DELAY_MS", "3000");
    ecuio_j2534_sur_handle_t* h = nullptr;
    ASSERT_EQ(ecuio_j2534_sur_open(fake_dll_path(), fake_dll_arch(), &h), ECUIO_OK);
    SetEnvironmentVariableA("ECUIO_FAKE_IOCTL_DELAY_MS", nullptr);
    ecuio_j2534_sur_set_transact_ms(h, 2000);

    unsigned long channel = 0;
    ASSERT_EQ(ecuio_j2534_sur_connect_channel(h, 0, 0, &channel), ECUIO_OK);

    /* The ioctl sleeps 3 s: the parent gives up at 2 s, the response lands
     * at 3 s. */
    unsigned char out[8] = {};
    uint32_t out_len = 0;
    EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_ERR_SURROGATE_FAILED);

    /* The differentiator: with the desync present this FAILS (reads
     * the stale response, ID mismatch); with recovery it succeeds. */
    out_len = 0;
    EXPECT_EQ(ecuio_j2534_sur_ioctl(h, channel, ECUIO_PT_IOCTL_READ_VBATT,
                                    nullptr, 0, out, sizeof(out), &out_len),
              ECUIO_OK);
    EXPECT_EQ(out_len, 4u);
    EXPECT_EQ(get_u32(out), 13800u);

    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

/* Sent past the loader, a filter of lengths the loader refuses is
 * refused by the child too, before the vendor sees it */
TEST(J2534SurrogateTest, TheChildRefusesTheFilterLengthsTheLoaderDoes)
{
    fake_control::Page* page = fake_control::create_for_this_process();
    ASSERT_NE(page, nullptr);
    fake_control::reset(page);
    struct PageReset {
        fake_control::Page* p;
        ~PageReset() { fake_control::reset(p); }
    } page_reset{page};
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
        EXPECT_EQ(
            ecuio_sur_filter_lengths_ok(s.type, s.mask, s.pattern, s.fc) != 0,
            s.ok);
        ecuio_sur_request_t req = {};
        req.request_id = h->next_request_id++;
        req.opcode = ECUIO_SUR_OP_START_FILTER;
        req.u.start_filter.channel_id = static_cast<uint32_t>(channel);
        req.u.start_filter.filter_type = s.type;
        req.u.start_filter.mask_len = s.mask;
        req.u.start_filter.pattern_len = s.pattern;
        req.u.start_filter.fc_len = s.fc;
        memset(req.u.start_filter.mask, 0xFF, sizeof req.u.start_filter.mask);
        const uint32_t before = fake_control::filters_started(page);
        ecuio_sur_response_t resp = {};
        ASSERT_TRUE(ecuio_sur_client::transact(h, req, &resp, h->transact_ms));
        EXPECT_EQ(resp.status == static_cast<int32_t>(ECUIO_PT_STATUS_NOERROR),
                  s.ok);
        EXPECT_EQ(fake_control::filters_started(page) - before, s.ok ? 1u : 0u)
            << "the vendor was handed the filter";
    }
    EXPECT_EQ(ecuio_j2534_sur_close(h), ECUIO_OK);
}

#endif // _WIN32
