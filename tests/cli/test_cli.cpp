
#include "test_cli_support.h"

namespace {
std::string str(const char* s, size_t n = SIZE_MAX, size_t limit = SIZE_MAX)
{
    char buf[256];
    cli::Line l(buf, sizeof buf);
    l.string(s, n, limit);
    return std::string(l.data(), l.size());
}
} // namespace

TEST(CliLineTest, StringsEscapeQuotesBackslashesAndControlCharacters)
{
    EXPECT_EQ(str("plain"), "\"plain\"");
    EXPECT_EQ(str("a\"b\\c"), "\"a\\\"b\\\\c\"");
    EXPECT_EQ(str("\n\r\t\b\f"), "\"\\n\\r\\t\\b\\f\"");
    EXPECT_EQ(str("\x01\x1F"), "\"\\u0001\\u001F\"");
    EXPECT_EQ(str("\x7F"), "\"\x7F\"");
}

TEST(CliDiagnosticsTest, TheFullestReportFitsItsLine)
{
    ecuio_channel_diagnostics_t d{};
    d.rx_id = 0x18DAF110u;
    d.readiness = ECUIO_DIAG_ANSWERED;
    d.flags = ECUIO_DIAG_CYCLE | ECUIO_DIAG_FREEZE_FRAME;
    d.monitor_count = ECUIO_DIAG_MAX_MONITORS;
    for (ecuio_dtc_list_t& list : d.lists) {
        list.outcome = ECUIO_DIAG_ANSWERED;
        list.held = ECUIO_DIAG_MAX_DTCS;
        list.reported = 255;
        for (uint16_t& code : list.codes) {
            code = 0x0C1D;
        }
    }
    d.freeze = ECUIO_DIAG_ANSWERED;
    d.freeze_dtc = 0x0C1D;
    d.freeze_count = ECUIO_DIAG_MAX_FREEZE;
    for (ecuio_freeze_value_t& f : d.freeze_values) {
        f.def_id = 0x0C;
        f.value = -1.2345678901234567e-300;
    }
    std::vector<char> buf(cli::kDiagnosticsLineBytes);
    cli::Line l(buf.data(), buf.size());
    cli::diagnostics_line(l, d);
    EXPECT_FALSE(l.full());
    EXPECT_GT(l.size(), 8192u) << "past the room it had";
}

TEST(CliDiagnosticsTest, AnswersNameTheirCodesAndMonitors)
{
    ecuio_channel_diagnostics_t d{};
    d.flags = ECUIO_DIAG_ASKED | ECUIO_DIAG_COMPLETE | ECUIO_DIAG_READINESS |
              ECUIO_DIAG_COMPRESSION;
    d.rx_id = 0x7E8;
    d.generation = 9;
    d.readiness = ECUIO_DIAG_ANSWERED;
    d.dtc_count = 0;
    d.monitor_count = 1;
    d.monitors[0].id = 8;
    d.cycle = ECUIO_DIAG_UNSUPPORTED;
    for (ecuio_dtc_list_t& list : d.lists) {
        list.outcome = ECUIO_DIAG_ANSWERED;
    }
    d.lists[ECUIO_DIAG_PENDING].reported = 40;
    d.lists[ECUIO_DIAG_PENDING].held = 2;
    d.lists[ECUIO_DIAG_PENDING].codes[0] = 0x2002;
    d.lists[ECUIO_DIAG_PENDING].codes[1] = 0xC100;
    d.freeze = ECUIO_DIAG_ANSWERED;
    char buf[4096];
    cli::Line l(buf, sizeof buf);
    cli::diagnostics_line(l, d);
    EXPECT_EQ(
        std::string(l.data(), l.size()),
        "{\"type\":\"diagnostics\",\"rx\":\"0x7E8\",\"generation\":9,"
        "\"readiness\":{\"outcome\":\"answered\",\"mil\":false,"
        "\"dtc_count\":0,\"compression\":true,"
        "\"monitors\":[{\"name\":\"NMHC catalyst\",\"complete\":false}]},"
        "\"cycle\":{\"outcome\":\"unsupported\"},"
        "\"stored\":{\"outcome\":\"answered\",\"reported\":0,\"codes\":[],"
        "\"titles\":[]},"
        "\"pending\":{\"outcome\":\"answered\",\"reported\":40,"
        "\"codes\":[\"P2002\",\"U0100\"],"
        "\"titles\":[\"Particulate Filter Efficiency Below Threshold Bank 1\","
        "\"Lost Communication With ECM/PCM A\"]},"
        "\"permanent\":{\"outcome\":\"answered\",\"reported\":0,\"codes\":[],"
        "\"titles\":[]},"
        "\"freeze\":{\"outcome\":\"answered\",\"code\":null,\"values\":[]}}");
}

TEST(CliLineTest, KeysTakeCommasAndAFullLineIsRefused)
{
    char buf[64];
    cli::Line l(buf, sizeof buf);
    l.ch('{');
    l.key("a");
    l.u64(1);
    l.key("b");
    l.ch('[');
    l.u64(18446744073709551615ull);
    l.ch(']');
    l.ch('}');
    ASSERT_TRUE(l.finish());
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"a\":1,\"b\":[18446744073709551615]}\n");

    char small[8];
    cli::Line s(small, sizeof small);
    s.raw("{\"type\"");
    s.raw(":1}");
    EXPECT_TRUE(s.full());
    EXPECT_FALSE(s.finish());
}

TEST(CliRingTest, StopEndsAWaitAndDropsItsLine)
{
    cli::LineRing ring;
    ASSERT_TRUE(ring.init(64));
    const std::string l = std::string(40, 'x') + "\n";
    ASSERT_TRUE(ring.push(cli::LineKind::Frame, l.data(), l.size(), true));
    std::atomic<int> result{-1};
    std::thread worker([&] {
        result.store(
            ring.push(cli::LineKind::Values, l.data(), l.size(), true) ? 1 : 0);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    ring.stop();
    worker.join();
    EXPECT_EQ(result.load(), 0);
    EXPECT_EQ(ring.dropped_values(), 1u);
    EXPECT_FALSE(ring.push(cli::LineKind::Frame, l.data(), l.size(), true));
}

TEST(CliScanTest, AChangeIsWrittenOnceASecondAndTheEndAtOnce)
{
    ecuio_channel_support_t s{};
    s.scan_total = 4;
    cli::ScanSeen seen;
    EXPECT_TRUE(cli::scan_due(s, seen, 0)) << "the first read";
    EXPECT_FALSE(cli::scan_due(s, seen, 2000000)) << "nothing changed";
    s.scan_done = 1;
    EXPECT_TRUE(cli::scan_due(s, seen, 2000000));
    s.scan_done = 2;
    EXPECT_FALSE(cli::scan_due(s, seen, 2500000)) << "within the second";
    EXPECT_TRUE(cli::scan_due(s, seen, 2500000, true)) << "the last read";
    s.scan_done = 3;
    EXPECT_TRUE(cli::scan_due(s, seen, 3500001));
    s.scan_capped = 1;
    EXPECT_TRUE(cli::scan_due(s, seen, 4600000)) << "a DID given up on 78s";
    char buf[256];
    cli::Line l(buf, sizeof buf);
    cli::scan_line(l, s);
    ASSERT_TRUE(l.finish());
    EXPECT_NE(std::string(l.data(), l.size()).find("\"capped\":1"),
              std::string::npos);
    s.scan_done = 4;
    s.flags = ECUIO_SUPPORT_SCAN_COMPLETE;
    EXPECT_TRUE(cli::scan_due(s, seen, 3500002)) << "the end, at once";
    EXPECT_FALSE(cli::scan_due(s, seen, 9000000));

    ecuio_channel_support_t none{};
    cli::ScanSeen none_seen;
    EXPECT_FALSE(cli::scan_due(none, none_seen, 0));
    EXPECT_FALSE(cli::scan_due(none, none_seen, 0, true));
}

TEST(CliSessionTest, ASessionLineSaysWhatTheModuleReadsIn)
{
    ecuio_channel_support_t s{};
    s.rx_id = 0x7E9;
    s.generation = 1;
    s.session_asked = 0x03;
    s.session = 0x01;
    s.session_state = ECUIO_SESSION_STATE_REFUSED;
    s.session_nrc = 0x12;
    const auto line = [](const ecuio_channel_support_t& r) {
        char buf[512];
        cli::Line l(buf, sizeof buf);
        cli::session_line(l, r);
        EXPECT_TRUE(l.finish());
        return std::string(l.data(), l.size());
    };
    EXPECT_EQ(line(s),
              "{\"type\":\"session\",\"ecu\":\"0x7E9\",\"asked\":\"03\","
              "\"session\":\"01\",\"state\":\"refused\",\"nrc\":\"12\","
              "\"entries\":0,\"lost\":0,\"from\":\"none\","
              "\"idle\":\"none\"}\n");
    s.session = 0x03;
    s.session_state = ECUIO_SESSION_STATE_ENTERED;
    s.session_nrc = 0;
    s.session_entries = 2;
    s.session_lost = 1;
    s.session_source = ECUIO_SESSION_SOURCE_SET;
    s.session_idle = ECUIO_SESSION_IDLE_OBD_ITEM;
    EXPECT_EQ(line(s),
              "{\"type\":\"session\",\"ecu\":\"0x7E9\",\"asked\":\"03\","
              "\"session\":\"03\",\"state\":\"entered\",\"nrc\":null,"
              "\"entries\":2,\"lost\":1,\"from\":\"set\","
              "\"idle\":\"obd-item\"}\n");
    for (unsigned st :
         {ECUIO_SESSION_STATE_NOT_ASKED, ECUIO_SESSION_STATE_ENTERING,
          ECUIO_SESSION_STATE_UNANSWERED, ECUIO_SESSION_STATE_ABANDONED}) {
        s.session_state = static_cast<uint8_t>(st);
        EXPECT_NE(line(s).find(cli::session_state_word(s.session_state)),
                  std::string::npos);
    }
    EXPECT_STREQ(cli::session_state_word(6), "unknown");
    EXPECT_STREQ(cli::session_source_word(ECUIO_SESSION_SOURCE_URI), "uri");
    EXPECT_STREQ(cli::session_source_word(ECUIO_SESSION_SOURCE_CONVERSATION),
                 "conversation");
    EXPECT_STREQ(cli::session_source_word(9), "unknown");
    const char* const idle[] = {"none", "not-allowed", "default",  "standard",
                                "off",  "not-read",    "obd-item", "retry"};
    for (uint8_t i = 0; i < 8; ++i) {
        EXPECT_STREQ(cli::session_idle_word(i), idle[i]);
    }
    EXPECT_STREQ(cli::session_idle_word(8), "unknown");
}

TEST(CliCanTest, ALineSaysWhatAConnectIsJudgedOn)
{
    ecuio_can_interface_t c{};
    std::memcpy(c.name, "can0", 5);
    std::memcpy(c.kind, "can", 4);
    c.flags = ECUIO_CAN_UP | ECUIO_CAN_MODES_KNOWN;
    c.bitrate = 500000;
    c.state = ECUIO_CAN_STATE_ERROR_PASSIVE;
    c.modes = ECUIO_CAN_MODE_BERR_REPORTING;
    c.modes_supported = ECUIO_CAN_MODE_LOOPBACK | ECUIO_CAN_MODE_LISTEN_ONLY |
                        ECUIO_CAN_MODE_BERR_REPORTING | 0x2000u;
    char buf[512];
    cli::Line l(buf, sizeof buf);
    cli::can_line(l, c);
    EXPECT_EQ(std::string(l.data(), l.size()),
              "{\"type\":\"can\",\"name\":\"can0\",\"kind\":\"can\","
              "\"up\":true,\"listen_only\":false,\"fd\":false,"
              "\"bitrate\":500000,\"state\":\"error-passive\","
              "\"modes\":[\"berr-reporting\"],\"modes_supported\":"
              "[\"loopback\",\"listen-only\",\"berr-reporting\",\"0x2000\"],"
              "\"uri\":\"socketcan://can0\"}");

    c.flags = ECUIO_CAN_UP | ECUIO_CAN_LISTEN_ONLY;
    c.modes = ECUIO_CAN_MODE_LISTEN_ONLY;
    c.modes_supported = 0;
    cli::Line o(buf, sizeof buf);
    cli::can_line(o, c);
    const std::string older(o.data(), o.size());
    EXPECT_NE(
        older.find("\"modes\":[\"listen-only\"],\"modes_supported\":null"),
        std::string::npos)
        << older;

    ecuio_can_interface_t v{};
    std::memcpy(v.name, "vcan0", 6);
    std::memcpy(v.kind, "vcan", 5);
    v.flags = ECUIO_CAN_UP | ECUIO_CAN_FD;
    cli::Line w(buf, sizeof buf);
    cli::can_line(w, v);
    EXPECT_EQ(std::string(w.data(), w.size()),
              "{\"type\":\"can\",\"name\":\"vcan0\",\"kind\":\"vcan\","
              "\"up\":true,\"listen_only\":false,\"fd\":true,\"bitrate\":0,"
              "\"state\":null,\"modes\":[],\"modes_supported\":null,"
              "\"uri\":\"socketcan://vcan0\"}");
}

TEST(CliVinTest, ADecodeCarriesEachField)
{
    {
        char buf[512];
        cli::Line l(buf, sizeof buf);
        cli::vin_line(l, "1FAFAKE13Y0000001", 2027);
        const std::string source = ecuio_vin_source();
        EXPECT_EQ(
            std::string(l.data(), l.size()),
            "{\"type\":\"vin\",\"vin\":\"1FAFAKE13Y0000001\",\"decoded\":true,"
            "\"model_year\":2000,\"year_earlier\":true,\"make\":\"Ford\","
            "\"wmi\":\"1FA\",\"check_digit\":\"3\",\"check_matches\":true,"
            "\"source\":\"" +
                source + "\"}");

        cli::Line u(buf, sizeof buf);
        cli::vin_line(u, "ZZZFAKE18U0000001", 0);
        EXPECT_EQ(
            std::string(u.data(), u.size()),
            "{\"type\":\"vin\",\"vin\":\"ZZZFAKE18U0000001\",\"decoded\":true,"
            "\"model_year\":null,\"year_earlier\":false,\"make\":null,"
            "\"wmi\":\"ZZZ\",\"check_digit\":\"1\",\"check_matches\":false,"
            "\"source\":\"" +
                source + "\"}");
    }
    {
        char buf[512];
        cli::Line l(buf, sizeof buf);
        cli::vin_line(l, "FAKEJ2534VIN00001", 0);
        EXPECT_EQ(std::string(l.data(), l.size()),
                  "{\"type\":\"vin\",\"vin\":\"FAKEJ2534VIN00001\",\"decoded\":"
                  "false}");
    }
}

TEST(CliVinTest, AnIdentityLineCarriesItsItemsAndVin)
{
    ecuio_channel_identity_t id{};
    id.flags = ECUIO_IDENTITY_COMPLETE;
    id.rx_id = 0x7E8;
    id.generation = 4;
    id.items = 3;
    auto item = [&id](uint32_t i, uint8_t a, uint8_t b, uint8_t outcome,
                      const char* text, uint8_t nrc) {
        ecuio_identity_item_t& it = id.list[i];
        it.request[0] = a;
        it.request[1] = b;
        it.length = 2;
        it.outcome = outcome;
        it.nrc = nrc;
        std::snprintf(it.text, sizeof it.text, "%s", text);
        it.text_length = static_cast<uint8_t>(std::strlen(it.text));
    };
    item(0, 0x09, 0x02, ECUIO_IDENTITY_ANSWERED, "1FAFAKE10M0000001", 0);
    item(1, 0x09, 0x04, ECUIO_IDENTITY_REFUSED, "", 0x12);
    item(2, 0x09, 0x06, ECUIO_IDENTITY_UNANSWERED, "", 0);
    char buf[4096];
    cli::Line l(buf, sizeof buf);
    cli::identity_line(l, id, 2027);
    const std::string line(l.data(), l.size());
    EXPECT_EQ(
        line.substr(0, line.find(",\"source\":")),
        "{\"type\":\"identity\",\"rx\":\"0x7E8\",\"generation\":4,\"items\":["
        "{\"name\":\"VIN\",\"request\":\"09 02\",\"outcome\":\"answered\","
        "\"text\":\"1FAFAKE10M0000001\"},"
        "{\"name\":\"CALID\",\"request\":\"09 04\",\"outcome\":\"refused\","
        "\"reply\":\"7F 09 12\"},"
        "{\"name\":\"CVN\",\"request\":\"09 06\",\"outcome\":\"unanswered\"}],"
        "\"vin\":{\"vin\":\"1FAFAKE10M0000001\",\"decoded\":true,"
        "\"model_year\":2021,\"year_earlier\":false,\"make\":\"Ford\","
        "\"wmi\":\"1FA\",\"check_digit\":\"0\",\"check_matches\":true");
    EXPECT_EQ(line.substr(line.size() - 2), "}}");

    id.list[0].outcome = ECUIO_IDENTITY_UNANSWERED;
    cli::Line n(buf, sizeof buf);
    cli::identity_line(n, id, 2027);
    const std::string none(n.data(), n.size());
    EXPECT_EQ(none.substr(none.size() - 12), ",\"vin\":null}");

    {
        ecuio_channel_identity_t vid{};
        vid.rx_id = 0x7E8;
        vid.items = 2;
        auto add = [&vid](uint32_t i, uint8_t a, uint8_t b, uint8_t outcome,
                          const char* text) {
            ecuio_identity_item_t& it = vid.list[i];
            it.request[0] = a;
            it.request[1] = b;
            it.length = 2;
            it.outcome = outcome;
            std::snprintf(it.text, sizeof it.text, "%s", text);
            it.text_length = static_cast<uint8_t>(std::strlen(it.text));
        };
        add(0, 0x09, 0x02, ECUIO_IDENTITY_ANSWERED, "1FAFAKE10M0000001");
        add(1, 0x09, 0x04, ECUIO_IDENTITY_UNASKED, "");
        char seen[ECUIO_VIN_TEXT_LEN] = "";
        EXPECT_FALSE(cli::vehicle_due(vid, seen)) << "core hasn't flagged it";
        vid.flags = ECUIO_IDENTITY_VIN;
        EXPECT_TRUE(cli::vehicle_due(vid, seen));
        EXPECT_STREQ(seen, "1FAFAKE10M0000001");
        EXPECT_FALSE(cli::vehicle_due(vid, seen)) << "once per VIN";
        vid.flags |= ECUIO_IDENTITY_COMPLETE;
        EXPECT_FALSE(cli::vehicle_due(vid, seen)) << "nor again once complete";

        char vbuf[512];
        cli::Line vl(vbuf, sizeof vbuf);
        cli::vehicle_line(vl, vid, 2027);
        const std::string vehicle(vl.data(), vl.size());
        EXPECT_EQ(
            vehicle.substr(0, vehicle.find(",\"source\":")),
            "{\"type\":\"vehicle\",\"rx\":\"0x7E8\","
            "\"vin\":{\"vin\":\"1FAFAKE10M0000001\",\"decoded\":true,"
            "\"model_year\":2021,\"year_earlier\":false,\"make\":\"Ford\","
            "\"wmi\":\"1FA\",\"check_digit\":\"0\",\"check_matches\":true");
        EXPECT_EQ(vehicle.substr(vehicle.size() - 2), "}}");

        std::snprintf(vid.list[0].text, sizeof vid.list[0].text, "%s",
                      "1FAFAKE13Y0000001");
        EXPECT_TRUE(cli::vehicle_due(vid, seen)) << "another VIN is new";
        EXPECT_STREQ(seen, "1FAFAKE13Y0000001");
    }
}

