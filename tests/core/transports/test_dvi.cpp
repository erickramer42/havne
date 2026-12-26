#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "transports/dvi_wire.h"
#include "../../fakes/fake_dvi.h"
#include "../../temp_name.h"
#include "goes_quiet.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace ecuio_dvi;

namespace fs = std::filesystem;

namespace {

std::string hex_of(const uint8_t* d, size_t n)
{
    static const char digits[] = "0123456789ABCDEF";
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        if (i > 0) {
            s += ' ';
        }
        s += digits[d[i] >> 4];
        s += digits[d[i] & 0x0F];
    }
    return s;
}

std::string hex_of(const std::vector<uint8_t>& v)
{
    return hex_of(v.data(), v.size());
}

bool wait_for(const std::function<bool()>& pred, int timeout_ms)
{
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (pred()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return pred();
}

#ifdef _WIN32
constexpr char kPort[] = "COM7";
#else
constexpr char kPort[] = "/dev/fake-dvi";
#endif

std::string uri(const std::string& query = "")
{
    return std::string("dvi://") + kPort + query;
}

fs::path g_log_root;

class LogDir
{
public:
    explicit LogDir(const char* name) : dir_(g_log_root / name)
    {
        fs::create_directories(dir_);
        ecuio_elm327_set_log_dir(dir_.u8string().c_str());
    }
    ~LogDir() { ecuio_elm327_set_log_dir(g_log_root.u8string().c_str()); }
    LogDir(const LogDir&) = delete;
    LogDir& operator=(const LogDir&) = delete;

    std::string text() const
    {
        std::string all;
        for (const auto& e : fs::directory_iterator(dir_)) {
            std::ifstream in(e.path(), std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            all += ss.str();
        }
        return all;
    }

private:
    fs::path dir_;
};

class LogRootEnvironment : public ::testing::Environment
{
public:
    void SetUp() override
    {
        g_log_root =
            fs::temp_directory_path() /
            (temp_name("havne-dvi-logs") + "-" +
             std::to_string(
                 std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(g_log_root);
        ecuio_elm327_set_log_dir(g_log_root.u8string().c_str());
    }
    void TearDown() override
    {
        ecuio_elm327_set_log_dir(nullptr);
        std::error_code ec;
        fs::remove_all(g_log_root, ec);
    }
};

[[maybe_unused]] ::testing::Environment* const kLogRoot =
    ::testing::AddGlobalTestEnvironment(new LogRootEnvironment);

}

TEST(DviWireTest, ACommandsChecksumIsTheComplementOfTheSum)
{
    uint8_t f[16];

    EXPECT_EQ(hex_of(f, dvi_reboot(f, sizeof f)), "25 00 DA");
    EXPECT_EQ(hex_of(f, dvi_set(DVI_GENERIC, 0x05, 1, f, sizeof f)),
              "24 02 05 01 D3");
    EXPECT_EQ(hex_of(f, dvi_set(DVI_CAN, 0x18, 1, f, sizeof f)),
              "34 02 18 01 B0");
    const uint8_t ack[3] = {0x20, 0x01, 0x00};
    EXPECT_EQ(dvi_checksum(ack, sizeof ack), 0xDE);
    EXPECT_EQ(dvi_get(DVI_CAN, DVI_SUB_CLEAR_FILTERS, f, sizeof f), 4u);
    EXPECT_EQ(hex_of(f, 4), "34 01 24 A6");
}

TEST(DviWireTest, AWriteIsOneFrameWithTheIdAndTheRequestsOwnBytes)
{
    uint8_t f[320];
    const uint8_t req[2] = {0x01, 0x00};
    const size_t n = dvi_write_frame(0x7E0, req, sizeof req, f, sizeof f);
    EXPECT_EQ(hex_of(f, n), "10 06 00 00 07 E0 01 00 01")
        << "the reference's example: the adapter adds the PCI byte";
    uint32_t sum = 0;
    for (size_t i = 0; i < n; ++i) {
        sum += f[i];
    }
    EXPECT_EQ(sum & 0xFF, 0xFFu) << "a whole frame sums to all ones";
}

TEST(DviWireTest, ALongWriteTakesTheLongCommandAndTwoLengthBytes)
{
    std::vector<uint8_t> big(300, 0x5A);
    std::vector<uint8_t> f(400);
    const size_t n =
        dvi_write_frame(0x7E0, big.data(), big.size(), f.data(), f.size());
    ASSERT_EQ(n, 1u + 2 + 4 + 300 + 1);
    EXPECT_EQ(hex_of(f.data(), 7), "11 01 30 00 00 07 E0");
    EXPECT_EQ(dvi_write_frame(0x7E0, big.data(), big.size(), f.data(), 100),
              0u)
        << "a buffer too small writes nothing";
}

TEST(DviWireTest, AFilterIsTheEntryTheReferenceDescribes)
{
    dvi_filter df;
    df.number = 2;
    df.kind = DVI_FILTER_FLOW;
    df.id = 0x7E8;
    df.mask = 0x7FF;
    df.flow = 0x7E0;
    uint8_t f[40];
    const size_t n = dvi_filter_command(df, f, sizeof f);
    ASSERT_EQ(n, 20u);
    EXPECT_EQ(hex_of(f, n - 1),
              "34 11 00 02 00 01 01 00 00 07 E8 00 00 07 FF 00 00 07 E0");
    EXPECT_EQ(dvi_checksum(f, n - 1), f[n - 1]);
}

TEST(DviWireTest, TheReaderFramesAStreamAndSkipsWhatIsNotAFrame)
{
    uint8_t a[16];
    uint8_t b[16];
    const uint8_t rx[] = {0x00, 0x00, 0x07, 0xE8, 0x04, 0x41, 0x0C, 0x09, 0xC4};
    const size_t na = dvi_command(DVI_RX, rx, sizeof rx, a, sizeof a);
    const uint8_t ack[1] = {0x00};
    const size_t nb = dvi_command(0x20, ack, sizeof ack, b, sizeof b);
    EXPECT_EQ(hex_of(a, 5), "08 09 00 00 07")
        << "the reference's example of a received CAN frame";

    dvi_reader r;
    const uint8_t junk[] = {'O', 'K', '\r', 0x00};
    r.put(junk, sizeof junk);
    r.put(a, 4);
    dvi_message m;
    EXPECT_FALSE(r.take(&m));
    r.put(a + 4, na - 4);
    r.put(b, nb);
    ASSERT_TRUE(r.take(&m));
    EXPECT_EQ(m.cmd, DVI_RX);
    dvi_can_frame can;
    ASSERT_TRUE(dvi_can_read(m, &can));
    EXPECT_EQ(can.id, 0x7E8u);
    EXPECT_FALSE(can.ext29);
    EXPECT_EQ(hex_of(can.data, can.len), "04 41 0C 09 C4")
        << "the PCI byte kept";
    ASSERT_TRUE(r.take(&m));
    EXPECT_EQ(m.cmd, 0x20);
    EXPECT_FALSE(r.take(&m));
    EXPECT_EQ(r.skipped, 4u);
    EXPECT_EQ(r.bad, 0u);
}

TEST(DviWireTest, AWrongChecksumIsCountedAndTheScanGoesOn)
{
    uint8_t a[16];
    const uint8_t rx[] = {0x00, 0x00, 0x07, 0xE8, 0x03, 0x41, 0x05, 0x40};
    size_t n = dvi_command(DVI_RX, rx, sizeof rx, a, sizeof a);
    uint8_t bad[16];
    memcpy(bad, a, n);
    bad[n - 1] ^= 0x01;
    dvi_reader r;
    r.put(bad, n);
    r.put(a, n);
    dvi_message m;
    ASSERT_TRUE(r.take(&m));
    EXPECT_EQ(m.len, sizeof rx);
    EXPECT_GE(r.bad, 1u);
    EXPECT_FALSE(r.take(&m));
}

TEST(DviWireTest, AFalseFrameStartHeldPastTheStallIsDroppedAndTheScanGoesOn)
{
    uint8_t a[16];
    const uint8_t rx[] = {0x00, 0x00, 0x07, 0xE8, 0x03, 0x41, 0x05, 0x40};
    const size_t n = dvi_command(DVI_RX, rx, sizeof rx, a, sizeof a);
    const uint8_t false_start[2] = {DVI_RX, 0x3C};
    dvi_reader r;
    r.put(false_start, sizeof false_start);
    r.put(a, n);
    dvi_message m;
    EXPECT_FALSE(r.take(&m)) << "the false start waits for its 63 bytes";
    r.idle(DVI_STALL_MS - 1);
    EXPECT_FALSE(r.take(&m));
    r.idle(1);
    ASSERT_TRUE(r.take(&m)) << "nothing came for the stall";
    EXPECT_EQ(m.len, sizeof rx);
    EXPECT_GE(r.bad, 1u);
    r.put(a, 4);
    EXPECT_FALSE(r.take(&m)) << "a frame still arriving is kept";
    r.put(a + 4, n - 4);
    ASSERT_TRUE(r.take(&m));
    EXPECT_EQ(m.len, sizeof rx);
}

TEST(DviWireTest, ALongReceiveFrameHasTwoLengthBytes)
{
    const uint8_t body[] = {0x00, 0x00, 0x07, 0xE8, 0x10, 0x0C, 1, 2, 3, 4, 5, 6};
    uint8_t f[24];
    f[0] = DVI_RX_LONG;
    f[1] = 0x00;
    f[2] = sizeof body;
    memcpy(f + 3, body, sizeof body);
    f[3 + sizeof body] = dvi_checksum(f, 3 + sizeof body);
    dvi_reader r;
    r.put(f, 4 + sizeof body);
    dvi_message m;
    ASSERT_TRUE(r.take(&m));
    dvi_can_frame can;
    ASSERT_TRUE(dvi_can_read(m, &can));
    EXPECT_EQ(can.len, 8u);
}

TEST(DviWireTest, AnErrorAnswersTheCommandItNamesAndAnEchoItsOwn)
{
    uint8_t f[16];
    const uint8_t err[2] = {0x34, 0x07};
    const size_t n = dvi_command(DVI_ERROR, err, sizeof err, f, sizeof f);
    EXPECT_EQ(hex_of(f, n), "7F 02 34 07 43")
        << "the reference's 7F 02 34 07 43";
    dvi_reader r;
    r.put(f, n);
    dvi_message m;
    ASSERT_TRUE(r.take(&m));
    uint8_t code = 0;
    EXPECT_EQ(dvi_answers(m, 0x34, &code), dvi_answer::error);
    EXPECT_EQ(code, 0x07);
    EXPECT_EQ(dvi_answers(m, 0x31, &code), dvi_answer::none);
    const size_t e = dvi_set(0x41, 0x02, 1, f, sizeof f);
    r.put(f, e);
    ASSERT_TRUE(r.take(&m));
    EXPECT_EQ(dvi_answers(m, DVI_NETWORK, &code), dvi_answer::echo);
}

namespace {

struct Capture {
    struct Frame {
        uint32_t id;
        uint32_t flags;
        std::vector<uint8_t> data;
    };
    std::mutex m;
    std::vector<Frame> frames;

    static void cb(const ecuio_frame_t* f, void* user)
    {
        auto* c = static_cast<Capture*>(user);
        std::lock_guard<std::mutex> g(c->m);
        c->frames.push_back(
            {f->arbitration_id, f->flags,
             std::vector<uint8_t>(f->data, f->data + f->data_length)});
    }

    size_t count(const std::string& prefix)
    {
        std::lock_guard<std::mutex> g(m);
        size_t n = 0;
        for (const Frame& f : frames) {
            n += hex_of(f.data).rfind(prefix, 0) == 0;
        }
        return n;
    }

    bool find(const std::string& prefix, Frame* out)
    {
        std::lock_guard<std::mutex> g(m);
        for (const Frame& f : frames) {
            if (hex_of(f.data).rfind(prefix, 0) == 0) {
                *out = f;
                return true;
            }
        }
        return false;
    }
};

struct Session {
    ecuio_session_t* s = nullptr;
    Capture cap;

    ecuio_status_t create(const std::string& u)
    {
        return ecuio_session_create(u.c_str(), &s);
    }
    void start()
    {
        ASSERT_NE(s, nullptr);
        ASSERT_EQ(ecuio_register_frame_callback(s, Capture::cb, &cap),
                  ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    }
    int32_t state()
    {
        int32_t last = -1;
        uint32_t count = 0;
        EXPECT_EQ(ecuio_session_get_error_state(s, &last, &count), ECUIO_OK);
        return last;
    }
    ~Session() { ecuio_session_destroy(s); }
};

template <typename Fn> auto fake(Fn&& fn)
{
    return fake_dvi::with(std::forward<Fn>(fn));
}

std::vector<std::string> sent()
{
    return fake([](fake_dvi::adapter& a) { return a.sent; });
}

class DviSessionTest : public ::testing::Test
{
protected:
    fake_dvi::installed fresh_;
};

}

TEST_F(DviSessionTest, TheEntryAndTheSetupGoInOrder)
{
    Session s;
    ASSERT_EQ(s.create(uri()), ECUIO_OK) << ecuio_last_error_detail();
    const std::vector<std::string> all = sent();
    ASSERT_GE(all.size(), 17u);
    EXPECT_EQ(all[0].substr(0, 1), "?") << "the reboot, read as an unknown line";
    EXPECT_EQ(all[1], "ATZ");
    EXPECT_EQ(all[2], "DXDP1");
    EXPECT_EQ(all[3], "31 02 01 02") << "the CAN protocol";
    EXPECT_EQ(all[4], "34 02 15 06") << "500 kbit/s";
    EXPECT_EQ(all[5], "34 01 24") << "the filters cleared";
    EXPECT_EQ(all[6].substr(0, 11), "34 11 00 00");
    EXPECT_EQ(all[7], "34 02 0F 01") << "the adapter frames what is written";
    EXPECT_EQ(all[8], "34 02 0B 00") << "received frames left whole";
    EXPECT_EQ(all[9], "31 02 02 01") << "the network on";
    EXPECT_EQ(all[10], "22 01 01") << "the firmware";
    EXPECT_EQ(all[11], "34 01 24");
    EXPECT_EQ(all[12], "34 11 00 00 00 00 01 00 00 07 E8 00 00 07")
        << "the probe hears 7E8-7EF";
    EXPECT_EQ(all[13], "10 06 00 00 07 DF 01 00") << "the emissions probe";
    EXPECT_EQ(all[14], "34 01 24");
    EXPECT_EQ(all[15].substr(0, 11), "34 11 00 00") << "the channel's again";
    EXPECT_EQ(all[16], "3A 02 00 FE") << "the supply voltage";
    fake([](fake_dvi::adapter& a) {
        EXPECT_TRUE(a.in_dvi);
        EXPECT_EQ(a.protocol, DVI_PROTOCOL_HSCAN);
        EXPECT_EQ(a.baud_index, 6);
        EXPECT_EQ(a.net_mode, DVI_MODE_ON);
        EXPECT_TRUE(a.filters[0].used);
        EXPECT_EQ(a.filters[0].f.kind, DVI_FILTER_FLOW);
        EXPECT_EQ(a.filters[0].f.id, 0x7E8u);
        EXPECT_EQ(a.filters[0].f.flow, 0x7E0u)
            << "the flow control goes to the module's request ID";
        EXPECT_EQ(a.writes, 1u) << "attach asks the bus the probe alone";
    });
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
    EXPECT_EQ(info.backend, ECUIO_BACKEND_DVI);
    EXPECT_EQ(info.baud, 500000u);
    EXPECT_STREQ(info.firmware_version, "v01.01.10.00");
    EXPECT_NE(info.flags & ECUIO_SESSION_INFO_VERSIONS, 0u);
    EXPECT_NE(info.flags & ECUIO_SESSION_INFO_VBATT, 0u);
    EXPECT_EQ(info.vbatt_mv, fake_dvi::kVbattMv);
    EXPECT_NE(info.flags & ECUIO_SESSION_INFO_REQUESTS, 0u)
        << "a session that asks is marked, as every transport's is";
}

TEST_F(DviSessionTest, ARequestAndItsReplyCrossTheAdapter)
{
    Session s;
    ASSERT_EQ(s.create(uri("?pack=0")), ECUIO_OK) << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 2; }, 10000));
    Capture::Frame f{};
    ASSERT_TRUE(s.cap.find("41 0C", &f));
    EXPECT_EQ(f.id, 0x7E8u);
    EXPECT_EQ(f.flags, uint32_t{ECUIO_FRAME_FLAG_REASSEMBLED})
        << "a message's payload, as for the ELM327";
    EXPECT_EQ(hex_of(f.data).substr(0, 8), "41 0C 1F")
        << "the PCI byte and the padding are gone";
    EXPECT_EQ(s.state(), ECUIO_OK);
    EXPECT_GT(fake([](fake_dvi::adapter& a) { return a.writes; }), 0u);
}

TEST_F(DviSessionTest, AMultiFrameReplyIsReassembledFromTheAdaptersFrames)
{
    ASSERT_TRUE(fake_ecu::set_module_dids(
        "7E8:F190=31 32 33 34 35 36 37 38 39 41 42 43"));
    struct Reset {
        ~Reset() { fake_ecu::set_module_dids(nullptr); }
    } reset;
    Session s;
    ASSERT_EQ(s.create(uri("?profile=uds-generic&did=F190&identify=0&"
                           "diagnose=0")),
              ECUIO_OK)
        << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("62 F1 90") >= 1; }, 10000));
    Capture::Frame f{};
    ASSERT_TRUE(s.cap.find("62 F1 90", &f));
    EXPECT_EQ(f.data.size(), 15u);
    EXPECT_EQ(hex_of(f.data.data() + 3, 4), "31 32 33 34");
    EXPECT_GE(fake([](fake_dvi::adapter& a) { return a.flow_controls; }), 1u);
}

TEST_F(DviSessionTest, ASessionThatAsksNothingListensAndWritesNothing)
{
    Session s;
    ASSERT_EQ(s.create(uri("?profile=raw&filter=0x7E9")), ECUIO_OK)
        << ecuio_last_error_detail();
    fake([](fake_dvi::adapter& a) {
        EXPECT_EQ(a.net_mode, DVI_MODE_LISTEN) << "never transmits";
        EXPECT_EQ(a.filters[0].f.kind, DVI_FILTER_PASS);
        EXPECT_EQ(a.filters[0].f.id, 0x7E9u);
    });
    s.start();
    const uint8_t other[8] = {0x03, 0x41, 0x0C, 0x1A, 0xAA, 0xAA, 0xAA, 0xAA};
    const uint8_t mine[8] = {0x03, 0x41, 0x0D, 0x20, 0xAA, 0xAA, 0xAA, 0xAA};
    fake([&](fake_dvi::adapter& a) {
        a.bus(0x7E8, other, sizeof other);
        a.bus(0x7E9, mine, sizeof mine);
    });
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0D 20") == 1; }, 3000));
    EXPECT_EQ(s.cap.count("41 0C"), 0u);
    EXPECT_EQ(fake([](fake_dvi::adapter& a) { return a.writes; }), 0u);
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
    EXPECT_EQ(info.flags & ECUIO_SESSION_INFO_REQUESTS, 0u);
    EXPECT_NE(info.flags & ECUIO_SESSION_INFO_LISTEN_ONLY, 0u);
}

TEST_F(DviSessionTest, RawWithPollAsksTheEngineEcu)
{
    Session s;
    ASSERT_EQ(s.create(uri("?profile=raw&poll=0x0C")), ECUIO_OK)
        << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 3; }, 10000));
    EXPECT_EQ(s.cap.count("41 0D"), 0u) << "only ?poll='s request";
    EXPECT_GT(fake([](fake_dvi::adapter& a) { return a.writes; }), 0u);
}

TEST_F(DviSessionTest, ABurstPastTheReadersFrameSizeLosesNoFrame)
{
    constexpr size_t kFrames = 12;
    static_assert(kFrames * 15 > DVI_READ_MAX * 2,
                  "one read holds several times a frame's most");
    Session s;
    ASSERT_EQ(s.create(uri("?profile=raw&filter=0x7E9")), ECUIO_OK)
        << ecuio_last_error_detail();
    s.start();
    fake([&](fake_dvi::adapter& a) {
        for (size_t i = 0; i < kFrames; ++i) {
            const uint8_t f[8] = {0x03, 0x41, 0x0D, static_cast<uint8_t>(i),
                                  0xAA, 0xAA, 0xAA, 0xAA};
            a.bus(0x7E9, f, sizeof f);
        }
    });
    ASSERT_TRUE(
        wait_for([&] { return s.cap.count("41 0D") == kFrames; }, 3000))
        << s.cap.count("41 0D") << " of " << kFrames << " frames";
}

TEST_F(DviSessionTest, MoreChannelsThanTheAdaptersFiltersAreRefusedBeforeThePortOpens)
{
    constexpr uint32_t kChannels = DVI_FILTERS_MAX + 1;
    static ecuio_channel_decl_t channels[kChannels];
    static ecuio_signal_def_t defs[kChannels];
    for (uint32_t i = 0; i < kChannels; ++i) {
        channels[i] = {0x7E8 + i, 0x7E0 + i, 0, 0, {}};
        defs[i] = ecuio_signal_def_t{};
        defs[i].id = static_cast<uint16_t>(100 + i);
        defs[i].message_id = channels[i].rx_id;
        defs[i].mux_length = 3;
        defs[i].mux_key = 0x620000u | (0x1000u + i);
        defs[i].kind = ECUIO_VALUE_UINT;
        defs[i].byte_order = ECUIO_BYTE_ORDER_BE;
        defs[i].start_byte = 3;
        defs[i].bit_length = 8;
        defs[i].scale = 1.0;
        snprintf(defs[i].name, sizeof defs[i].name, "Signal %u", i);
    }
    static ecuio_signal_set_t wide = {};
    wide.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    wide.count = kChannels;
    wide.defs = defs;
    wide.channel_count = kChannels;
    wide.channels = channels;
    ecuio_validation_t v{};
    ASSERT_EQ(ecuio_profile_register("dvi-nine-channels", &wide, &v), ECUIO_OK)
        << v.code << " at " << v.index;
    {
        Session s;
        EXPECT_EQ(s.create(uri("?profile=dvi-nine-channels")),
                  ECUIO_ERR_BAD_URI);
        EXPECT_EQ(std::string(ecuio_last_error_detail()),
                  "dvi:// holds one adapter filter per channel, at most 8, "
                  "and this session has 9 channels");
        EXPECT_EQ(fake_dvi::state().opens, 0u);
    }
    EXPECT_EQ(ecuio_profile_unregister("dvi-nine-channels"), ECUIO_OK);
}

TEST_F(DviSessionTest, AnAdapterThatTakesNoDxdp1IsRefusedInWords)
{
    fake([](fake_dvi::adapter& a) { a.k.no_dvi = true; });
    Session s;
    EXPECT_EQ(s.create(uri()), ECUIO_ERR_VENDOR_REFUSED);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("DXDP1"),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("elm327://"),
              std::string::npos);
    EXPECT_FALSE(fake_dvi::state().open) << "the port is closed again";
}

TEST_F(DviSessionTest, AnAdapterLeftInDviIsRebootedIntoTheEntry)
{
    fake([](fake_dvi::adapter& a) { a.k.starts_in_dvi = true; });
    Session s;
    ASSERT_EQ(s.create(uri()), ECUIO_OK) << ecuio_last_error_detail();
    fake([](fake_dvi::adapter& a) {
        EXPECT_EQ(a.resets, 1u) << "25 00 DA took it out of DVI";
        EXPECT_EQ(a.entries, 1u);
        EXPECT_TRUE(a.in_dvi);
    });
    EXPECT_EQ(sent()[0], "25 00");
}

TEST_F(DviSessionTest, AResetAnsweredStoppedIsSentOnceMoreBeforeDxdp1)
{
    fake([](fake_dvi::adapter& a) { a.k.stopped_atz = 1; });
    {
        Session s;
        ASSERT_EQ(s.create(uri()), ECUIO_OK) << ecuio_last_error_detail();
        const std::vector<std::string> all = sent();
        ASSERT_GE(all.size(), 4u);
        EXPECT_EQ(all[1], "ATZ");
        EXPECT_EQ(all[2], "ATZ") << "STOPPED is no banner";
        EXPECT_EQ(all[3], "DXDP1");
    }
    fake([](fake_dvi::adapter& a) {
        a.clear();
        a.k.stopped_atz = 2;
    });
    Session s;
    EXPECT_EQ(s.create(uri()), ECUIO_ERR_VENDOR_REFUSED);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              std::string("the adapter on ") + kPort +
                  " answered ATZ with 'STOPPED', not its banner");
    EXPECT_EQ(fake([](fake_dvi::adapter& a) { return a.count("ATZ"); }), 2u);
    EXPECT_EQ(fake([](fake_dvi::adapter& a) { return a.count("DXDP1"); }), 0u);
}

TEST_F(DviSessionTest, TheProbeJoinsEveryModuleThatAnswers)
{
    fake([](fake_dvi::adapter& a) { a.k.also_answers = 0x7E9; });
    Session s;
    ASSERT_EQ(s.create(uri()), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
    ASSERT_EQ(info.module_count, 2u);
    ecuio_channel_decl_t m{};
    ASSERT_EQ(ecuio_session_get_module(s.s, 1, &m), ECUIO_OK);
    EXPECT_EQ(m.rx_id, 0x7E9u);
    EXPECT_EQ(m.tx_id, 0x7E1u);
    fake([](fake_dvi::adapter& a) {
        EXPECT_EQ(a.filters[1].f.kind, DVI_FILTER_FLOW);
        EXPECT_EQ(a.filters[1].f.id, 0x7E9u);
        EXPECT_EQ(a.filters[1].f.flow, 0x7E1u);
    });
}

TEST_F(DviSessionTest, AFunctionalChannelsFlowControlGoesOnThePairedPhysicalId)
{
    Session s;
    ASSERT_EQ(s.create(uri("?txid=0x7DF")), ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_channel_decl_t m{};
    ASSERT_EQ(ecuio_session_get_module(s.s, 0, &m), ECUIO_OK);
    ASSERT_EQ(m.tx_id, 0x7DFu);
    fake([](fake_dvi::adapter& a) {
        EXPECT_EQ(a.filters[0].f.kind, DVI_FILTER_FLOW);
        EXPECT_EQ(a.filters[0].f.id, 0x7E8u);
        EXPECT_EQ(a.filters[0].f.flow, 0x7E0u);
    });
}

TEST_F(DviSessionTest, AFrameHeardDuringTheSetupLeavesASilentModuleToGoQuiet)
{
    fake([](fake_dvi::adapter& a) {
        a.k.also_answers = 0x7E9;
        a.k.frame_at_adc = 0x7E9;
    });
    struct Reset {
        ~Reset() { fake_ecu::absent_ecu() = 0; }
    } reset;
    Session s;
    ASSERT_EQ(s.create(uri("?pack=0")), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_session_info_t info{};
    ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
    ASSERT_EQ(info.module_count, 2u);
    fake_ecu::absent_ecu() = 0x7E9;
    s.start();
    const auto asked = [] {
        return fake([](fake_dvi::adapter& a) {
            size_t n = 0;
            for (const std::string& w : a.sent) {
                n += w.rfind("10 ", 0) == 0 && w.size() > 17 &&
                     w.compare(6, 11, "00 00 07 E1") == 0;
            }
            return n;
        });
    };
    EXPECT_TRUE(goes_quiet(asked, 900, 8000))
        << "the setup's frame set no heard time in another clock";
}

TEST_F(DviSessionTest, AnEntryRefusalQuotesTheAnswerNotTheEcho)
{
    fake([](fake_dvi::adapter& a) { a.k.dx_says = "BUSY"; });
    Session s;
    EXPECT_EQ(s.create(uri()), ECUIO_ERR_VENDOR_REFUSED);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              std::string("the adapter on ") + kPort +
                  " answered DXDP1 with 'BUSY', not OK");
}

TEST_F(DviSessionTest,
       AResetAnsweredWithAQuestionMarkIsAskedTwiceMoreAndRefused)
{
    fake([](fake_dvi::adapter& a) { a.k.atz_question = true; });
    Session s;
    EXPECT_EQ(s.create(uri()), ECUIO_ERR_VENDOR_REFUSED);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("speaks no DVI"),
              std::string::npos)
        << ecuio_last_error_detail();
    EXPECT_EQ(fake([](fake_dvi::adapter& a) { return a.count("ATZ"); }), 3u);
}

TEST_F(DviSessionTest, AProbeWriteTheAdapterRefusesIsLoggedAndTheSessionOpens)
{
    fake([](fake_dvi::adapter& a) { a.k.write_error = true; });
    const LogDir logs("probe-refused");
    {
        Session s;
        ASSERT_EQ(s.create(uri()), ECUIO_OK) << ecuio_last_error_detail();
    }
    const std::string text = logs.text();
    EXPECT_NE(text.find("the probe's write was refused (7F, code 05)"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("no answer, a write refused"), std::string::npos)
        << text;
}

TEST_F(DviSessionTest, AProbeWriteRefusedAfterModulesAnsweredIsNotASilentBus)
{
    fake([](fake_dvi::adapter& a) {
        a.k.write_error = true;
        a.k.answers_despite_error = true;
    });
    const LogDir logs("probe-refused-heard");
    {
        Session s;
        ASSERT_EQ(s.create(uri()), ECUIO_OK) << ecuio_last_error_detail();
        ecuio_session_info_t info{};
        ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
        EXPECT_EQ(info.module_count, 1u);
    }
    const std::string text = logs.text();
    EXPECT_NE(text.find("the probe's write was refused (7F, code 05)"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("answered by 7E8"), std::string::npos) << text;
    EXPECT_EQ(text.find("no answer"), std::string::npos) << text;
}

TEST_F(DviSessionTest, ARefusedSetupCommandNamesItself)
{
    fake([](fake_dvi::adapter& a) { a.k.refuse_sub = DVI_SUB_BAUD; });
    Session s;
    EXPECT_EQ(s.create(uri()), ECUIO_ERR_VENDOR_REFUSED);
    const std::string why = ecuio_last_error_detail();
    EXPECT_NE(why.find("34 02 15"), std::string::npos) << why;
    EXPECT_NE(why.find("07"), std::string::npos) << why;
    EXPECT_FALSE(fake_dvi::state().open);
    fake([](fake_dvi::adapter& a) {
        EXPECT_FALSE(a.in_dvi) << "left in binary frames, ELM327's ATZ fails";
    });
}

TEST_F(DviSessionTest, ASilentAdapterIsRefusedWithinTheReplyWait)
{
    fake([](fake_dvi::adapter& a) { a.k.no_answer_to_settings = true; });
    Session s;
    EXPECT_EQ(s.create(uri()), ECUIO_ERR_VENDOR_REFUSED);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("didn't answer"),
              std::string::npos)
        << ecuio_last_error_detail();
}

TEST_F(DviSessionTest, TheCloseTurnsTheNetworkOffAndLeavesDvi)
{
    {
        Session s;
        ASSERT_EQ(s.create(uri()), ECUIO_OK) << ecuio_last_error_detail();
        s.start();
        ASSERT_TRUE(wait_for(
            [&] {
                return fake([](fake_dvi::adapter& a) { return a.writes; }) > 1;
            },
            10000));
    }
    fake([](fake_dvi::adapter& a) {
        EXPECT_EQ(a.net_mode, DVI_MODE_OFF);
        EXPECT_FALSE(a.in_dvi) << "back in ELM327 mode";
    });
    const std::vector<std::string> all = sent();
    ASSERT_GE(all.size(), 2u);
    EXPECT_EQ(all[all.size() - 2], "31 02 02 00");
    EXPECT_EQ(all[all.size() - 1], "31 02 06 00");
    EXPECT_FALSE(fake_dvi::state().open);
}

TEST_F(DviSessionTest, TheCloseReadsAPendingRequestsAnswerBeforeIts1001)
{
    {
        Session s;
        ASSERT_EQ(s.create(uri("?profile=uds-generic&did=1E1C&session=03&"
                               "identify=0&diagnose=0")),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        fake([](fake_dvi::adapter& a) {
            a.k.pending_sid = 0x22;
            a.k.pending_ms = 400;
        });
        s.start();
        ASSERT_TRUE(wait_for(
            [&] { return fake([](fake_dvi::adapter& a) { return a.held; }); },
            10000))
            << "the read never went out";
    }
    fake([](fake_dvi::adapter& a) {
        EXPECT_TRUE(a.held_answered);
        EXPECT_EQ(a.leaves, 1u);
        EXPECT_FALSE(a.left_while_held)
            << "10 01 went out before the answer to the request answered 78";
    });
}

TEST_F(DviSessionTest, AWriteTheAdapterRefusesFailsTheLinkUntilOneIsTaken)
{
    Session s;
    ASSERT_EQ(s.create(uri("?pack=0")), ECUIO_OK) << ecuio_last_error_detail();
    fake([](fake_dvi::adapter& a) { a.k.write_error = true; });
    s.start();
    ASSERT_TRUE(
        wait_for([&] { return s.state() == ECUIO_ERR_REQUEST_FAILED; }, 5000));
    fake([](fake_dvi::adapter& a) { a.k.write_error = false; });
    ASSERT_TRUE(wait_for([&] { return s.state() == ECUIO_OK; }, 10000));
    EXPECT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 10000));
}

TEST_F(DviSessionTest, ADroppedPortIsReopenedAndEnteredAgain)
{
    Session s;
    ASSERT_EQ(s.create(uri("?pack=0")), ECUIO_OK) << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 10000));
    fake([](fake_dvi::adapter& a) { a.k.dropped = true; });
    ASSERT_TRUE(wait_for(
        [&] { return s.state() == ECUIO_ERR_TRANSPORT_HARD_FAILURE; }, 10000));
    const size_t before = s.cap.count("41 0C");
    fake([](fake_dvi::adapter& a) { a.k.dropped = false; });
    ASSERT_TRUE(wait_for([&] { return s.state() == ECUIO_OK; }, 10000));
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") > before; }, 10000));
    EXPECT_EQ(fake([](fake_dvi::adapter& a) { return a.entries; }), 2u)
        << "the entry and the setup ran again on the reopened port";
}

TEST_F(DviSessionTest, AReopenedPortWhoseSetupFailsLeavesDviBeforeItCloses)
{
    Session s;
    ASSERT_EQ(s.create(uri("?pack=0")), ECUIO_OK) << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 10000));
    fake([](fake_dvi::adapter& a) { a.k.dropped = true; });
    ASSERT_TRUE(wait_for(
        [&] { return s.state() == ECUIO_ERR_TRANSPORT_HARD_FAILURE; }, 10000));
    const uint32_t before =
        fake([](fake_dvi::adapter& a) { return a.closed_in_dvi; });
    fake([](fake_dvi::adapter& a) {
        a.k.refuse_sub = DVI_SUB_BAUD;
        a.k.dropped = false;
    });
    ASSERT_TRUE(wait_for(
        [&] {
            return fake([](fake_dvi::adapter& a) { return a.entries; }) >= 3;
        },
        20000))
        << "the worker never retried the refused setup";
    EXPECT_EQ(fake([](fake_dvi::adapter& a) { return a.closed_in_dvi; }),
              before)
        << "a failed reconnect closed the port in binary frames";
}

TEST_F(DviSessionTest, ACloseDuringAFailedReconnectsLeaveStillLeavesDvi)
{
    Session s;
    ASSERT_EQ(s.create(uri("?pack=0")), ECUIO_OK) << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 10000));
    fake([](fake_dvi::adapter& a) { a.k.dropped = true; });
    ASSERT_TRUE(wait_for(
        [&] { return s.state() == ECUIO_ERR_TRANSPORT_HARD_FAILURE; }, 10000));
    const uint32_t before =
        fake([](fake_dvi::adapter& a) { return a.closed_in_dvi; });
    fake([](fake_dvi::adapter& a) {
        a.k.refuse_sub = DVI_SUB_BAUD;
        a.k.mute_exits = 1;
        a.k.dropped = false;
    });
    ASSERT_TRUE(wait_for(
        [&] {
            return fake([](fake_dvi::adapter& a) { return a.muted_exits; }) >=
                   1;
        },
        20000))
        << "the worker never left DVI after the refused setup";
    ecuio_session_destroy(s.s);
    s.s = nullptr;
    EXPECT_EQ(fake([](fake_dvi::adapter& a) { return a.closed_in_dvi; }),
              before)
        << "a close that cut the worker's leave short left the adapter in "
           "binary frames";
}

TEST_F(DviSessionTest, ACloseAfterTheAdapterLeftDviSendsNoFramesToItsText)
{
    Session s;
    ASSERT_EQ(s.create(uri("?pack=0")), ECUIO_OK) << ecuio_last_error_detail();
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 10000));
    fake([](fake_dvi::adapter& a) { a.k.dropped = true; });
    ASSERT_TRUE(wait_for(
        [&] { return s.state() == ECUIO_ERR_TRANSPORT_HARD_FAILURE; }, 10000));
    fake([](fake_dvi::adapter& a) {
        a.k.refuse_sub = DVI_SUB_BAUD;
        a.k.exit_echo_ms = 200;
        a.k.dropped = false;
    });
    ASSERT_TRUE(wait_for(
        [&] {
            return fake([](fake_dvi::adapter& a) { return a.delayed_exits; }) >=
                   1;
        },
        20000))
        << "the worker never left DVI after the refused setup";
    const uint32_t before =
        fake([](fake_dvi::adapter& a) { return a.text_bytes; });
    ecuio_session_destroy(s.s);
    s.s = nullptr;
    EXPECT_EQ(fake([](fake_dvi::adapter& a) { return a.text_bytes; }), before)
        << "the close sent binary frames to an adapter already in text mode";
}

TEST_F(DviSessionTest, AFrameWithAWrongChecksumIsSkippedNotBelieved)
{
    fake([](fake_dvi::adapter& a) { a.k.bad_checksum_once = true; });
    Session s;
    ASSERT_EQ(s.create(uri("?pack=0")), ECUIO_ERR_VENDOR_REFUSED)
        << "the corrupt echo is no answer, so the setup refuses";
}

TEST_F(DviSessionTest, TheUriIsCheckedBeforeThePortOpens)
{
    struct Row {
        std::string uri;
        const char* detail;
    };
    const Row rows[] = {
        {"dvi://", "needs a port"},
        {"dvi://obdx.local:23", "must be"},
        {"dvi://192.168.0.10:35000?serial=38400", "TCP address"},
        {uri("?baud=125000"), "500000 or 250000"},
        {uri("?serial=9"), "serial rate"},
        {uri("?flags=0"), "takes no query key"},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.uri);
        ecuio_session_t* s = nullptr;
        EXPECT_EQ(ecuio_session_create(r.uri.c_str(), &s), ECUIO_ERR_BAD_URI);
        EXPECT_NE(std::string(ecuio_last_error_detail()).find(r.detail),
                  std::string::npos)
            << ecuio_last_error_detail();
        ecuio_session_destroy(s);
    }
    EXPECT_EQ(fake([](fake_dvi::adapter& a) { return a.sent.size(); }), 0u)
        << "nothing was sent";
    EXPECT_EQ(fake_dvi::state().opens, 0u);
}
