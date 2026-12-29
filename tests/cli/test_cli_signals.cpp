
#include "test_cli_support.h"

#include "../../core/src/isotp.h"
#include "clear/clear_request.h"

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

TEST(CliRecordingSignalsTest, TheHeaderNamesTheMinSweepWithinItsBound)
{
    const auto us = [](const std::string& line) {
        cli::RecordedSignals r;
        r.take(line);
        return r.min_sweep_us;
    };
    EXPECT_EQ(us("min sweep  250 ms"), 250000U);
    EXPECT_EQ(us("min sweep  60000 ms\r"), 60000000U);
    EXPECT_EQ(us("min sweep  60001 ms"), 0U) << "past the bound";
    EXPECT_EQ(us("min sweep  99999999999999999999999 ms"), 0U);
    for (const char* bad : {"min sweep  ms", "min sweep  250", "min sweep  2x ms",
                            "min sweep  250 s", "min sweep 250 ms"}) {
        EXPECT_EQ(us(bad), 0U) << bad;
    }
    cli::RecordedSignals r;
    r.take("");
    r.take("min sweep  250 ms");
    EXPECT_EQ(r.min_sweep_us, 0U) << "past the header";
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

TEST(CliClearTest, OneModulesIdsAreCoresPairRule)
{
    const uint32_t ids[] = {0x241,       0x641,       0x700,       0x7DF,
                            0x7E0,       0x7E1,       0x7E7,       0x7E8,
                            0x7E9,       0x7EF,       0x7FE,       0x7FF,
                            0x800,       0x7C0,       0x7C8,       0x18DAF1C0u,
                            0x18DA10F1u, 0x18DAF110u, 0x18DAF111u, 0x18DB10F1u,
                            0x18DB10F2u, 0x18DB33F1u};
    for (const uint32_t rx : ids) {
        for (const uint32_t tx : ids) {
            EXPECT_EQ(cli::one_module_ids(rx, tx), isotp_physical_pair(rx, tx))
                << std::hex << rx << " " << tx;
        }
    }
}

TEST(CliClearTest, AClearSettlesPastItsGeneration)
{
    ecuio_channel_diagnostics_t d{};
    d.generation = 5;
    d.clear = ECUIO_CLEAR_CLEARED;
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
    d.generation = 8;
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
