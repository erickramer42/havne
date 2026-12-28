#include <gtest/gtest.h>

#include "ecuio/core.h"
#include "ecuio/internal.h"
#include "ecuio/profile.h"
#include "transports/dvi_wire.h"
#include "../../fakes/fake_dvi.h"
#include "goes_quiet.h"
#include "serial_session_support.h"
#include "unpicked_support.h"

#include <string>
#include <vector>

using namespace ecuio_dvi;

namespace {

#ifdef _WIN32
constexpr char kPort[] = "COM7";
#else
constexpr char kPort[] = "/dev/fake-dvi";
#endif

std::string uri(const std::string& query = "")
{
    return std::string("dvi://") + kPort + query;
}

[[maybe_unused]] ::testing::Environment* const kLogRoot =
    ::testing::AddGlobalTestEnvironment(
        new LogRootEnvironment("havne-dvi-logs"));
}

TEST(DviWireTest, CommandsWritesAndFiltersAreTheReferencesFrames)
{
    uint8_t f[320];
    EXPECT_EQ(hex_of(f, dvi_reboot(f, sizeof f)), "25 00 DA");
    EXPECT_EQ(hex_of(f, dvi_set(DVI_CAN, 0x18, 1, f, sizeof f)),
              "34 02 18 01 B0");
    EXPECT_EQ(hex_of(f, dvi_get(DVI_CAN, DVI_SUB_CLEAR_FILTERS, f, sizeof f)),
              "34 01 24 A6");
    const uint8_t req[2] = {0x01, 0x00};
    EXPECT_EQ(hex_of(f, dvi_write_frame(0x7E0, req, sizeof req, f, sizeof f)),
              "10 06 00 00 07 E0 01 00 01")
        << "the reference's example: the adapter adds the PCI byte";

    const std::vector<uint8_t> big(300, 0x5A);
    ASSERT_EQ(dvi_write_frame(0x7E0, big.data(), big.size(), f, sizeof f),
              1u + 2 + 4 + 300 + 1);
    EXPECT_EQ(hex_of(f, 7), "11 01 30 00 00 07 E0");
    EXPECT_EQ(dvi_write_frame(0x7E0, big.data(), big.size(), f, 100), 0u)
        << "a buffer too small writes nothing";

    dvi_filter df;
    df.number = 2;
    df.kind = DVI_FILTER_FLOW;
    df.id = 0x7E8;
    df.mask = 0x7FF;
    df.flow = 0x7E0;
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

    uint8_t wide[] = {DVI_RX_LONG, 0x00, 0x0C, 0x00, 0x00, 0x07, 0xE8, 0x10,
                      0x0C,        1,    2,    3,    4,    5,    6,    0};
    wide[sizeof wide - 1] = dvi_checksum(wide, sizeof wide - 1);
    r.put(wide, sizeof wide);
    ASSERT_TRUE(r.take(&m)) << "two length bytes";
    ASSERT_TRUE(dvi_can_read(m, &can));
    EXPECT_EQ(can.len, 8u);
}

TEST(DviWireTest, AWrongChecksumOrAStalledFalseStartIsCountedAndTheScanGoesOn)
{
    uint8_t a[16];
    const uint8_t rx[] = {0x00, 0x00, 0x07, 0xE8, 0x03, 0x41, 0x05, 0x40};
    const size_t n = dvi_command(DVI_RX, rx, sizeof rx, a, sizeof a);
    dvi_message m;
    {
        dvi_reader r;
        a[n - 1] ^= 0x01;
        r.put(a, n);
        a[n - 1] ^= 0x01;
        r.put(a, n);
        ASSERT_TRUE(r.take(&m));
        EXPECT_EQ(m.len, sizeof rx);
        EXPECT_GE(r.bad, 1u);
        EXPECT_FALSE(r.take(&m));
    }
    const uint8_t false_start[2] = {DVI_RX, 0x3C};
    dvi_reader r;
    r.put(false_start, sizeof false_start);
    r.put(a, n);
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

template <typename Fn> auto fake(Fn&& fn)
{
    return fake_dvi::with(std::forward<Fn>(fn));
}

template <typename T> T fake_value(T fake_dvi::adapter::* member)
{
    return fake([&](fake_dvi::adapter& a) { return a.*member; });
}

void drop_while_running(Session& s)
{
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 10000));
    fake([](fake_dvi::adapter& a) { a.k.dropped = true; });
    ASSERT_TRUE(s.reaches(ECUIO_ERR_TRANSPORT_HARD_FAILURE, 10000));
}

class DviSessionTest : public ::testing::Test
{
protected:
    fake_dvi::installed fresh_;
};

}

TEST_F(DviSessionTest, AGivenSerialRateOpensThePort)
{
    Session s{uri("?serial=4000000")};
    std::lock_guard<std::mutex> g(fake_dvi::state().lock);
    EXPECT_EQ(fake_dvi::state().last_serial, 4000000u);
}

TEST_F(DviSessionTest, TheEntryAndTheSetupGoInOrder)
{
    Session s{uri()};
    const std::vector<std::string> all = fake_value(&fake_dvi::adapter::sent);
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
    const ecuio_session_info_t info = s.info();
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
    Session s{uri("?pack=0")};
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
    EXPECT_GT(fake_value(&fake_dvi::adapter::writes), 0u);
}

TEST_F(DviSessionTest, AMultiFrameReplyIsReassembledFromTheAdaptersFrames)
{
    const ModuleDids dids("7E8:F190=31 32 33 34 35 36 37 38 39 41 42 43");
    Session s{uri("?profile=uds-generic&did=F190&identify=0&"
                  "diagnose=0")};
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("62 F1 90") >= 1; }, 10000));
    Capture::Frame f{};
    ASSERT_TRUE(s.cap.find("62 F1 90", &f));
    EXPECT_EQ(f.data.size(), 15u);
    EXPECT_EQ(hex_of(f.data.data() + 3, 4), "31 32 33 34");
    EXPECT_GE(fake_value(&fake_dvi::adapter::flow_controls), 1u);
}

TEST_F(DviSessionTest, ASessionThatAsksNothingListensAndWritesNothing)
{
    Session s{uri("?profile=raw&filter=0x7E9")};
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
    EXPECT_EQ(fake_value(&fake_dvi::adapter::writes), 0u);
    const ecuio_session_info_t info = s.info();
    EXPECT_EQ(info.flags & ECUIO_SESSION_INFO_REQUESTS, 0u);
    EXPECT_NE(info.flags & ECUIO_SESSION_INFO_LISTEN_ONLY, 0u);
}

TEST_F(DviSessionTest, RawWithPollAsksTheEngineEcu)
{
    Session s{uri("?profile=raw&poll=0x0C")};
    s.start();
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 3; }, 10000));
    EXPECT_EQ(s.cap.count("41 0D"), 0u) << "only ?poll='s request";
    EXPECT_GT(fake_value(&fake_dvi::adapter::writes), 0u);
}

TEST_F(DviSessionTest, ABurstPastTheReadersFrameSizeLosesNoFrame)
{
    constexpr size_t kFrames = 12;
    static_assert(kFrames * 15 > DVI_READ_MAX * 2,
                  "one read holds several times a frame's most");
    Session s{uri("?profile=raw&filter=0x7E9")};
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

TEST_F(DviSessionTest, ARefusedEntryOrSetupSaysWhyAndClosesThePort)
{
    struct Row {
        const char* name;
        void (*set)(fake_dvi::knobs&);
        std::vector<std::string> said;
        size_t resets;
    };
    const std::string adapter = std::string("the adapter on ") + kPort;
    const Row rows[] = {
        {"no DVI",
         [](fake_dvi::knobs& k) { k.no_dvi = true; },
         {"DXDP1", "elm327://"},
         1},
        {"the answer, not the echo",
         [](fake_dvi::knobs& k) { k.dx_says = "BUSY"; },
         {adapter + " answered DXDP1 with 'BUSY', not OK"},
         1},
        {"a reset answered ?",
         [](fake_dvi::knobs& k) { k.atz_question = true; },
         {"speaks no DVI"},
         3},
        {"a reset answered STOPPED twice",
         [](fake_dvi::knobs& k) { k.stopped_atz = 2; },
         {adapter + " answered ATZ with 'STOPPED', not its banner"},
         2},
        {"a setup command refused",
         [](fake_dvi::knobs& k) { k.refuse_sub = DVI_SUB_BAUD; },
         {"34 02 15", "07"},
         1},
        {"a silent adapter",
         [](fake_dvi::knobs& k) { k.no_answer_to_settings = true; },
         {"didn't answer"},
         1},
        {"a corrupt echo",
         [](fake_dvi::knobs& k) { k.bad_checksum_once = true; },
         {},
         1},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.name);
        fake_dvi::installed fresh;
        fake([&](fake_dvi::adapter& a) { r.set(a.k); });
        Session s;
        EXPECT_EQ(s.create(uri()), ECUIO_ERR_VENDOR_REFUSED);
        const std::string why = ecuio_last_error_detail();
        for (const std::string& part : r.said) {
            EXPECT_NE(why.find(part), std::string::npos) << why;
        }
        EXPECT_FALSE(fake_dvi::state().open) << "the port is closed again";
        fake([&](fake_dvi::adapter& a) {
            EXPECT_EQ(a.count("ATZ"), r.resets);
            EXPECT_TRUE(!a.in_dvi || a.k.no_answer_to_settings)
                << "left in binary frames, ELM327's ATZ fails";
            EXPECT_EQ(a.count("DXDP1"), r.resets == 1 ? 1u : 0u);
        });
    }
}

TEST_F(DviSessionTest, AnAdapterLeftInDviIsRebootedIntoTheEntry)
{
    fake([](fake_dvi::adapter& a) { a.k.starts_in_dvi = true; });
    Session s{uri()};
    fake([](fake_dvi::adapter& a) {
        EXPECT_EQ(a.resets, 1u) << "25 00 DA took it out of DVI";
        EXPECT_EQ(a.entries, 1u);
        EXPECT_TRUE(a.in_dvi);
    });
    EXPECT_EQ(fake_value(&fake_dvi::adapter::sent)[0], "25 00");
}

TEST_F(DviSessionTest, AResetAnsweredStoppedIsSentOnceMoreBeforeDxdp1)
{
    fake([](fake_dvi::adapter& a) { a.k.stopped_atz = 1; });
    Session s{uri()};
    const std::vector<std::string> all = fake_value(&fake_dvi::adapter::sent);
    ASSERT_GE(all.size(), 4u);
    EXPECT_EQ(all[1], "ATZ");
    EXPECT_EQ(all[2], "ATZ") << "STOPPED is no banner";
    EXPECT_EQ(all[3], "DXDP1");
}

TEST_F(DviSessionTest, TheProbeJoinsEveryModuleThatAnswers)
{
    fake([](fake_dvi::adapter& a) { a.k.also_answers = 0x7E9; });
    Session s{uri()};
    const ecuio_session_info_t info = s.info();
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
    Session s{uri("?txid=0x7DF")};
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
    Session s{uri("?pack=0")};
    const ecuio_session_info_t info = s.info();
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

TEST_F(DviSessionTest, AProbeWriteTheAdapterRefusesIsLoggedAndTheSessionOpens)
{
    for (const bool heard : {false, true}) {
        SCOPED_TRACE(heard ? "after a module answered" : "nothing answered");
        fake_dvi::installed fresh;
        fake([&](fake_dvi::adapter& a) {
            a.k.write_error = true;
            a.k.answers_despite_error = heard;
        });
        const LogDir logs("probe-refused");
        {
            Session s{uri()};
            EXPECT_EQ(s.info().module_count, 1u);
        }
        const std::string text = logs.only_log();
        const auto says = [&](const char* what) {
            return text.find(what) != std::string::npos;
        };
        EXPECT_TRUE(says("the probe's write was refused (7F, code 05)"))
            << text;
        EXPECT_EQ(says("no answer, a write refused"), !heard) << text;
        EXPECT_EQ(says("no answer"), !heard) << text;
        EXPECT_EQ(says("answered by 7E8"), heard) << text;
    }
}

TEST_F(DviSessionTest, TheCloseTurnsTheNetworkOffAndLeavesDvi)
{
    {
        Session s{uri()};
        s.start();
        ASSERT_TRUE(wait_for(
            [&] { return fake_value(&fake_dvi::adapter::writes) > 1; }, 10000));
    }
    fake([](fake_dvi::adapter& a) {
        EXPECT_EQ(a.net_mode, DVI_MODE_OFF);
        EXPECT_FALSE(a.in_dvi) << "back in ELM327 mode";
    });
    const std::vector<std::string> all = fake_value(&fake_dvi::adapter::sent);
    ASSERT_GE(all.size(), 2u);
    EXPECT_EQ(all[all.size() - 2], "31 02 02 00");
    EXPECT_EQ(all[all.size() - 1], "31 02 06 00");
    EXPECT_FALSE(fake_dvi::state().open);
}

TEST_F(DviSessionTest, TheCloseReadsAPendingRequestsAnswerBeforeIts1001)
{
    {
        Session s{uri("?profile=uds-generic&did=1E1C&session=03&"
                      "identify=0&diagnose=0")};
        fake([](fake_dvi::adapter& a) {
            a.k.pending_sid = 0x22;
            a.k.pending_ms = 400;
        });
        s.start();
        ASSERT_TRUE(wait_for(
            [&] { return fake_value(&fake_dvi::adapter::held); }, 10000))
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
    Session s{uri("?pack=0")};
    fake([](fake_dvi::adapter& a) { a.k.write_error = true; });
    s.start();
    ASSERT_TRUE(s.reaches(ECUIO_ERR_REQUEST_FAILED, 5000));
    fake([](fake_dvi::adapter& a) { a.k.write_error = false; });
    ASSERT_TRUE(s.reaches(ECUIO_OK, 10000));
    EXPECT_TRUE(wait_for([&] { return s.cap.count("41 0C") >= 1; }, 10000));
}

TEST_F(DviSessionTest, ADroppedPortIsReopenedAndEnteredAgain)
{
    Session s{uri("?pack=0")};
    ASSERT_NO_FATAL_FAILURE(drop_while_running(s));
    const size_t before = s.cap.count("41 0C");
    fake([](fake_dvi::adapter& a) { a.k.dropped = false; });
    ASSERT_TRUE(s.reaches(ECUIO_OK, 10000));
    ASSERT_TRUE(wait_for([&] { return s.cap.count("41 0C") > before; }, 10000));
    EXPECT_EQ(fake_value(&fake_dvi::adapter::entries), 2u)
        << "the entry and the setup ran again on the reopened port";
}

TEST_F(DviSessionTest, AReopenedPortWhoseSetupFailsLeavesDviBeforeItCloses)
{
    Session s{uri("?pack=0")};
    ASSERT_NO_FATAL_FAILURE(drop_while_running(s));
    const uint32_t before = fake_value(&fake_dvi::adapter::closed_in_dvi);
    fake([](fake_dvi::adapter& a) {
        a.k.refuse_sub = DVI_SUB_BAUD;
        a.k.dropped = false;
    });
    ASSERT_TRUE(wait_for(
        [&] { return fake_value(&fake_dvi::adapter::entries) >= 3; }, 20000))
        << "the worker never retried the refused setup";
    EXPECT_EQ(fake_value(&fake_dvi::adapter::closed_in_dvi), before)
        << "a failed reconnect closed the port in binary frames";
}

TEST_F(DviSessionTest, ACloseDuringAFailedReconnectsLeaveStillLeavesDvi)
{
    Session s{uri("?pack=0")};
    ASSERT_NO_FATAL_FAILURE(drop_while_running(s));
    const uint32_t before = fake_value(&fake_dvi::adapter::closed_in_dvi);
    fake([](fake_dvi::adapter& a) {
        a.k.refuse_sub = DVI_SUB_BAUD;
        a.k.mute_exits = 1;
        a.k.dropped = false;
    });
    ASSERT_TRUE(wait_for(
        [&] { return fake_value(&fake_dvi::adapter::muted_exits) >= 1; },
        20000))
        << "the worker never left DVI after the refused setup";
    ecuio_session_destroy(s.s);
    s.s = nullptr;
    EXPECT_EQ(fake_value(&fake_dvi::adapter::closed_in_dvi), before)
        << "a close that cut the worker's leave short left the adapter in "
           "binary frames";
}

TEST_F(DviSessionTest, ACloseAfterTheAdapterLeftDviSendsNoFramesToItsText)
{
    Session s{uri("?pack=0")};
    ASSERT_NO_FATAL_FAILURE(drop_while_running(s));
    fake([](fake_dvi::adapter& a) {
        a.k.refuse_sub = DVI_SUB_BAUD;
        a.k.exit_echo_ms = 200;
        a.k.dropped = false;
    });
    ASSERT_TRUE(wait_for(
        [&] { return fake_value(&fake_dvi::adapter::delayed_exits) >= 1; },
        20000))
        << "the worker never left DVI after the refused setup";
    const uint32_t before = fake_value(&fake_dvi::adapter::text_bytes);
    ecuio_session_destroy(s.s);
    s.s = nullptr;
    EXPECT_EQ(fake_value(&fake_dvi::adapter::text_bytes), before)
        << "the close sent binary frames to an adapter already in text mode";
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
