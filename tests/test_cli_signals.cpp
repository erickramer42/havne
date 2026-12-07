
#include "test_cli_support.h"

TEST(CliPluginTest, AFormat2FileWantsTheCoreThatReadsIt)
{
    struct Version {
        uint16_t part[3];
    };
    const auto older = [](Version v, bool uses_format2) {
        return cli::format2_needs_newer_core(v.part, uses_format2);
    };
    EXPECT_FALSE(older({{0, 8, 0}}, true));
    EXPECT_FALSE(older({{0, 8, 1}}, true));
    EXPECT_FALSE(older({{1, 0, 0}}, true));
    EXPECT_TRUE(older({{0, 7, 9}}, true));
    EXPECT_TRUE(older({{0, 1, 0}}, true));
    EXPECT_FALSE(older({{0, 1, 0}}, false));

    char buf[1024];
    cli::Line l(buf, sizeof buf);
    const uint16_t declared[3] = {0, 7, 3};
    cli::requires_core_line(l, declared, cli::kFormat2Core,
                            "\"havne_signals\": 2");
    EXPECT_EQ(text_of(l),
              "{\"type\":\"requires_core\",\"declared\":\"0.7.3\",\"needs\":"
              "\"0.8.0\",\"warning\":\"the data files use "
              "\\\"havne_signals\\\": 2, which core reads from 0.8.0 on: "
              "raise the manifest's \\\"requires\\\" core to 0.8.0, so an "
              "older Havne names that version instead of refusing a signal "
              "file\"}\n");
}

TEST(CliRecordingSignalsTest, TheHeaderNamesTheConditionsCopy)
{
    const std::string sha(64, 'c');
    cli::RecordedSignals r;
    r.take("ecuio session recording, format 3 (ADR-0049)");
    r.take("profile  obd2");
    r.take("conditions  conditions.json," + sha + "\r");
    EXPECT_EQ(r.conditions_sha256, sha);
    EXPECT_EQ(r.sha256, "") << "no signal file named";
    EXPECT_FALSE(r.names_file());
    r.take("");
    r.take("conditions  conditions.json," + std::string(64, 'd'));
    EXPECT_EQ(r.conditions_sha256, sha) << "past the header";

    const std::string bad[] = {
        "conditions  conditions.json," + std::string(64, 'C'),
        "conditions  conditions.json," + std::string(63, 'c'),
        "conditions  conditions.json," + std::string(65, 'c'),
        "conditions  other.json," + sha,
        "conditions  conditions.json " + sha,
    };
    for (const std::string& line : bad) {
        cli::RecordedSignals b;
        b.take(line);
        EXPECT_EQ(b.conditions_sha256, "") << line;
    }
}

namespace {
ecuio_signal_def_t keyed(uint16_t id, uint32_t rx, uint8_t length, uint32_t key)
{
    ecuio_signal_def_t d{};
    d.id = id;
    d.message_id = rx;
    d.mux_offset = 0;
    d.mux_length = length;
    d.mux_key = key;
    return d;
}

std::vector<uint16_t> ids_of(const std::vector<cli::RefusedSignal>& r)
{
    std::vector<uint16_t> ids;
    for (const cli::RefusedSignal& s : r) {
        ids.push_back(s.id);
    }
    return ids;
}

} // namespace

TEST(CliRefusedTest, ARefusedRequestIsItsOwnSignalsAlone)
{
    std::vector<ecuio_signal_def_t> defs = {
        keyed(1, 0x7E8, 3, 0x62F1FE), // refused
        keyed(2, 0x7E8, 3, 0x621E1C), // answered
        keyed(3, 0x7E9, 3, 0x62F1FE), // the same DID on another ECU
        keyed(4, 0x7E8, 2, 0x410C),   // refused by its bitmap
        keyed(5, 0x7E8, 0, 0),        // unkeyed on the ID
        keyed(6, 0x7E8, 3, 0x62F1FE), // a second field of the refused reply
        keyed(7, 0x7E8, 2, 0x410D),   // refused by a negative reply
        keyed(8, 0x7E8, 3, 0x62F1FF), // refused for its access
    };
    ecuio_signal_def_t computed = keyed(9, 0, 0, 0);
    computed.flags = ECUIO_DEF_FLAG_COMPUTED;
    defs.push_back(computed);
    ecuio_signal_set_t set{};
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = static_cast<uint32_t>(defs.size());
    set.defs = defs.data();
    const ecuio_channel_support_t reports[2] = {
        report(0x7E8, {dropped(0x22, 0xF1FE, 3, ECUIO_DROP_NOT_SUPPORTED, 0x31),
                       dropped(0x01, 0x0C, 2, ECUIO_DROP_BITMAP, 0),
                       dropped(0x01, 0x0D, 2, ECUIO_DROP_SERVICE, 0x11),
                       dropped(0x22, 0xF1FF, 3, ECUIO_DROP_ACCESS, 0x33)}),
        report(0x7E9, {}),
    };
    const std::vector<cli::RefusedSignal> r =
        cli::refused_signals(&set, reports, 2);
    EXPECT_EQ(ids_of(r), (std::vector<uint16_t>{1, 6, 7, 8}));
    ASSERT_EQ(r.size(), 4u);
    EXPECT_EQ(r[0].request[0], 0x22);
    EXPECT_EQ(r[0].request[1], 0xF1);
    EXPECT_EQ(r[0].request[2], 0xFE);
    EXPECT_EQ(r[0].length, 3);
    EXPECT_EQ(r[0].nrc, 0x31);
    EXPECT_EQ(r[2].nrc, 0x11);
    EXPECT_EQ(r[3].nrc, 0x33);
    EXPECT_EQ(ids_of(cli::refused_signals(&set, reports, 1)),
              (std::vector<uint16_t>{1, 6, 7, 8}))
        << "the channels counted";
    EXPECT_EQ(ids_of(cli::refused_signals(&set, reports + 1, 1)),
              std::vector<uint16_t>{})
        << "the other ECU refused nothing";
}

namespace {
struct MockSession {
    ecuio_session_t* s = nullptr;
    explicit MockSession(const char* uri)
    {
        EXPECT_EQ(ecuio_session_create(uri, &s), ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(ecuio_session_start(s), ECUIO_OK);
    }
    ~MockSession() { ecuio_session_destroy(s); }
    MockSession(const MockSession&) = delete;
    MockSession& operator=(const MockSession&) = delete;
};

} // namespace

TEST(CliClearTest, AModulesClearLineNamesItsServiceAndGroup)
{
    ecuio_module_codes_t r{};
    r.rx_id = 0x7E9;
    r.clear = ECUIO_CLEAR_REFUSED;
    r.clear_nrc = 0x22;
    r.clear_rpm = 812;
    r.flags = ECUIO_MODULE_CODES_CLEAR_RPM;
    const auto text = [&](uint32_t group, const char* word) {
        char buf[512];
        cli::Line l(buf, sizeof buf);
        cli::module_clear_line(l, r, group, word);
        return std::string(l.data(), l.size());
    };
    EXPECT_EQ(text(0x012800, nullptr),
              "{\"type\":\"clear\",\"rx\":\"0x7E9\",\"service\":\"14\","
              "\"group\":\"01 28 00\",\"outcome\":\"refused\","
              "\"reply\":\"7F 14 22\",\"rpm\":812,\"kmh\":null}");
    r.clear = ECUIO_CLEAR_NO_VEHICLE_SPEED;
    r.clear_nrc = 0x31;
    r.clear_kmh = 30;
    r.flags = ECUIO_MODULE_CODES_CLEAR_KMH;
    EXPECT_EQ(text(ECUIO_MODULE_CLEAR_ALL, nullptr),
              "{\"type\":\"clear\",\"rx\":\"0x7E9\",\"service\":\"14\","
              "\"group\":\"FF FF FF\",\"outcome\":\"no-vehicle-speed\","
              "\"reply\":\"7F 01 31\",\"rpm\":null,\"kmh\":30}");
    EXPECT_EQ(text(ECUIO_MODULE_CLEAR_ALL, "not-confirmed"),
              "{\"type\":\"clear\",\"rx\":\"0x7E9\",\"service\":\"14\","
              "\"group\":\"FF FF FF\",\"outcome\":\"not-confirmed\","
              "\"rpm\":null,\"kmh\":null}");
}

TEST(CliClearTest, AClearSettlesPastItsGeneration)
{
    ecuio_channel_diagnostics_t d{};
    d.generation = 5;
    d.clear = ECUIO_CLEAR_CLEARED; /* an earlier clear's */
    EXPECT_FALSE(cli::clear_settled(d, 5)) << "not taken yet";
    d.generation = 6;
    d.clear = ECUIO_CLEAR_NONE;
    d.flags = ECUIO_DIAG_CLEARING;
    EXPECT_FALSE(cli::clear_settled(d, 5)) << "under way";
    d.generation = 7;
    d.flags = 0;
    EXPECT_FALSE(cli::clear_settled(d, 5)) << "no outcome";
    d.clear = ECUIO_CLEAR_ENGINE_RUNNING;
    EXPECT_TRUE(cli::clear_settled(d, 5));
    d.clear = ECUIO_CLEAR_CLEARED;
    d.generation = 8; /* the read after, started */
    EXPECT_TRUE(cli::clear_settled(d, 5));

    {
        MockSession m("mock://clear");
        ASSERT_NE(m.s, nullptr);
        Written w;
        const cli::ClearResult r =
            cli::run_clear(m.s, 1, 0, w.io(), std::chrono::seconds(10));
        EXPECT_STREQ(r.reason, "cleared");
        EXPECT_EQ(r.cleared, 1u);
        EXPECT_EQ(r.not_cleared, 0u);
        ASSERT_EQ(w.types(), (std::vector<std::string>{"diagnostics", "clear",
                                                       "diagnostics"}));
        EXPECT_NE(w.lines[0].find("\"P0301\""), std::string::npos)
            << w.lines[0];
        EXPECT_EQ(w.lines[1],
                  "{\"type\":\"clear\",\"rx\":\"0x7E8\","
                  "\"outcome\":\"cleared\",\"rpm\":0,\"kmh\":null}");
        EXPECT_EQ(w.lines[2].find("\"P0301\""), std::string::npos)
            << w.lines[2];
        EXPECT_GE(w.flushes, 1);
    }

    {
        MockSession m("mock://clear");
        ASSERT_NE(m.s, nullptr);
        ecuio_channel_diagnostics_t before{};
        ASSERT_EQ(ecuio_session_get_channel_diagnostics(m.s, 0, &before),
                  ECUIO_OK);
        Written w;
        w.flush_ok = false;
        const cli::ClearResult r =
            cli::run_clear(m.s, 1, 0, w.io(), std::chrono::seconds(10));
        EXPECT_STREQ(r.reason, "output-failed");
        EXPECT_EQ(r.cleared, 0u);
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        ecuio_channel_diagnostics_t after{};
        ASSERT_EQ(ecuio_session_get_channel_diagnostics(m.s, 0, &after),
                  ECUIO_OK);
        EXPECT_EQ(after.generation, before.generation) << "no clear was taken";
        EXPECT_EQ(after.clear, ECUIO_CLEAR_NONE);
        EXPECT_EQ(w.types(), (std::vector<std::string>{"diagnostics"}));
    }

    {
        MockSession m("mock://clear?diagnose=0");
        ASSERT_NE(m.s, nullptr);
        Written w;
        const cli::ClearResult r =
            cli::run_clear(m.s, 1, 0, w.io(), std::chrono::milliseconds(300));
        EXPECT_STREQ(r.reason, "nothing-read");
        EXPECT_EQ(r.not_cleared, 1u);
        ASSERT_EQ(w.lines.size(), 1u);
        EXPECT_NE(w.lines[0].find("\"outcome\":\"not-read\""),
                  std::string::npos);
    }
}
