
#include "test_obd2_support.h"

namespace {
ecuio_sim_ecu sim_of(ecuio_sim_values values)
{
    ecuio_sim_ecu e;
    e.config.values = values;
    std::memcpy(e.config.vin, ECUIO_SIM_DEFAULT_VIN,
                sizeof ECUIO_SIM_DEFAULT_VIN);
    return e;
}

} // namespace

TEST(SimEcuTest, IdentificationDiagnosticsAndRefusals)
{
    {
        SCOPED_TRACE("identification and refusals");
        ecuio_sim_ecu e = sim_of(ecuio_sim_values::drive);
        std::vector<uint8_t> vin = ask(e, {0x09, 0x02});
        ASSERT_EQ(vin.size(), 20u);
        EXPECT_EQ(std::string(vin.begin() + 3, vin.end()),
                  ECUIO_SIM_DEFAULT_VIN);
        EXPECT_EQ(vin[2], 0x01);
        const std::vector<uint8_t> name = ask(e, {0x09, 0x0A});
        ASSERT_EQ(name.size(), 23u);
        EXPECT_EQ(std::string(reinterpret_cast<const char*>(name.data()) + 3),
                  "ECM-HavneSim");
        EXPECT_EQ(ask(e, {0x09, 0x00}),
                  (std::vector<uint8_t>{0x49, 0x00, 0x40, 0x40, 0x00, 0x00}));
        EXPECT_EQ(ask(e, {0x09, 0x04}),
                  (std::vector<uint8_t>{0x7F, 0x09, 0x12}));
        EXPECT_EQ(ask(e, {0x22, 0xF1, 0x90}),
                  (std::vector<uint8_t>{0x7F, 0x22, 0x31}));
        EXPECT_EQ(ask(e, {0x10, 0x03}),
                  (std::vector<uint8_t>{0x7F, 0x10, 0x11}));
        EXPECT_EQ(ask(e, {0x01, 0x12}),
                  (std::vector<uint8_t>{0x7F, 0x01, 0x12}));
        EXPECT_TRUE(ask(e, {0x01, 0x12}, true).empty());
        EXPECT_TRUE(ask(e, {0x10, 0x03}, true).empty());
        EXPECT_EQ(ask(e, {0x01, 0x0D}, true).size(), 3u) << "a positive one is";
        ecuio_sim_config c;
        char why[256];
        ASSERT_EQ(ecuio_sim_parse_uri("mock://x?vin=1FAFAKE10M0000001", &c, why,
                                      sizeof why),
                  ecuio_sim_uri_result::ok);
        e.config = c;
        vin = ask(e, {0x09, 0x02});
        EXPECT_EQ(std::string(vin.begin() + 3, vin.end()), "1FAFAKE10M0000001");
    }
    {
        SCOPED_TRACE("the diagnostics are the mocks and a clear clears them");
        ecuio_sim_ecu e = sim_of(ecuio_sim_values::drive);
        EXPECT_EQ(ask(e, {0x03}),
                  (std::vector<uint8_t>{0x43, 0x03, 0x03, 0x01, 0x04, 0x20,
                                        0xC1, 0x00}));
        EXPECT_EQ(ask(e, {0x07}).size(), 8u);
        EXPECT_EQ(ask(e, {0x0A}),
                  (std::vector<uint8_t>{0x4A, 0x01, 0x04, 0x20}));
        EXPECT_EQ(ask(e, {0x01, 0x01}),
                  (std::vector<uint8_t>{0x41, 0x01, 0x83, 0x07, 0xE5, 0x00}));
        EXPECT_EQ(ask(e, {0x02, 0x02, 0x00}),
                  (std::vector<uint8_t>{0x42, 0x02, 0x00, 0x03, 0x01}));
        EXPECT_EQ(ask(e, {0x02, 0x0C, 0x01}),
                  (std::vector<uint8_t>{0x7F, 0x02, 0x12}));
        EXPECT_EQ(ask(e, {0x01, 0x31}),
                  (std::vector<uint8_t>{0x41, 0x31, 0x04, 0xD2}));
        EXPECT_EQ(ask(e, {0x04}), (std::vector<uint8_t>{0x44}));
        EXPECT_TRUE(e.cleared);
        EXPECT_EQ(ask(e, {0x03}), (std::vector<uint8_t>{0x43, 0x00}));
        EXPECT_EQ(ask(e, {0x0A}),
                  (std::vector<uint8_t>{0x4A, 0x01, 0x04, 0x20}))
            << "permanent codes stay";
        EXPECT_EQ(ask(e, {0x01, 0x01}),
                  (std::vector<uint8_t>{0x41, 0x01, 0x00, 0x07, 0xE5, 0xE5}));
        EXPECT_EQ(ask(e, {0x01, 0x31}),
                  (std::vector<uint8_t>{0x41, 0x31, 0, 0}));
        EXPECT_EQ(ask(e, {0x02, 0x0C, 0x00}),
                  (std::vector<uint8_t>{0x7F, 0x02, 0x12}));
    }
}

TEST(SimEcuTest, TheBitmapsListWhatEachModeAnswers)
{
    {
        SCOPED_TRACE("the bitmaps list what each mode answers");
        for (ecuio_sim_values values :
             {ecuio_sim_values::drive, ecuio_sim_values::canned}) {
            ecuio_sim_ecu e = sim_of(values);
            int listed = 0;
            for (unsigned base = 0; base <= 0xE0; base += 0x20) {
                const std::vector<uint8_t> b =
                    ask(e, {0x01, static_cast<uint8_t>(base)});
                if (b.size() != 6) {
                    EXPECT_EQ(b, (std::vector<uint8_t>{0x7F, 0x01, 0x12}))
                        << base;
                    continue;
                }
                for (unsigned k = 1; k <= 32 && base + k <= 0xFF; ++k) {
                    const uint8_t pid = static_cast<uint8_t>(base + k);
                    const bool bit =
                        (b[2 + (k - 1) / 8] & (0x80u >> ((k - 1) % 8))) != 0;
                    const std::vector<uint8_t> r = ask(e, {0x01, pid});
                    EXPECT_EQ(bit, r.size() >= 3 && r[0] == 0x41)
                        << int(values) << " PID " << std::hex << int(pid);
                    listed += (bit && pid % 0x20 != 0) ? 1 : 0;
                }
            }
            EXPECT_EQ(listed, values == ecuio_sim_values::drive ? 22 : 95);
        }
    }
    {
        SCOPED_TRACE("canned values are the fakes own");
        fake_ecu::reset_diagnostics();
        ecuio_sim_ecu e = sim_of(ecuio_sim_values::canned);
        for (unsigned pid = 0; pid <= 0xFF; ++pid) {
            const unsigned char req[2] = {0x01,
                                          static_cast<unsigned char>(pid)};
            unsigned char fake[fake_ecu::kReplyMax];
            size_t n = 0;
            ASSERT_TRUE(fake_ecu::answer(req, 2, -1, fake, &n));
            EXPECT_EQ(ask(e, {0x01, static_cast<uint8_t>(pid)}),
                      std::vector<uint8_t>(fake, fake + n))
                << std::hex << pid;
        }
        const unsigned char clear[1] = {0x04};
        unsigned char out[fake_ecu::kReplyMax];
        size_t n = 0;
        ASSERT_TRUE(fake_ecu::answer(clear, 1, -1, out, &n));
        EXPECT_EQ(ask(e, {0x04}), (std::vector<uint8_t>{0x44}));
        for (unsigned p : {0x01, 0x21, 0x30, 0x31, 0x41, 0x4D, 0x4E}) {
            const uint8_t pid = static_cast<uint8_t>(p);
            const unsigned char req[2] = {0x01, pid};
            ASSERT_TRUE(fake_ecu::answer(req, 2, -1, out, &n));
            EXPECT_EQ(ask(e, {0x01, pid}), std::vector<uint8_t>(out, out + n))
                << std::hex << int(pid);
        }
        fake_ecu::reset_diagnostics();
    }
    {
        SCOPED_TRACE("a pack answers each pid it has");
        ecuio_sim_ecu e = sim_of(ecuio_sim_values::canned);
        EXPECT_EQ(ask(e, {0x01, 0x0D, 0x12, 0x05, 0x0C}),
                  (std::vector<uint8_t>{0x41, 0x0D, 0x00, 0x05, 60, 0x0C, 0x1F,
                                        0x40}));
        EXPECT_TRUE(ask(e, {0x01, 0x12, 0x13}).empty());
        EXPECT_EQ(ask(e, {0x01, 0x7F, 0x0D}).size(), 1u + 14 + 2);
    }
}

TEST(SimEcuTest, TheUrisKeysAndRefusals)
{
    ecuio_sim_config c;
    char why[256] = {};
    ASSERT_EQ(ecuio_sim_parse_uri("mock://sim", &c, why, sizeof why),
              ecuio_sim_uri_result::ok);
    EXPECT_EQ(c.values, ecuio_sim_values::drive);
    EXPECT_STREQ(c.vin, ECUIO_SIM_DEFAULT_VIN);
    EXPECT_EQ(c.faults.silent + c.faults.late + c.faults.bad_sequence +
                  c.faults.stalled,
              0u);
    ASSERT_EQ(
        ecuio_sim_parse_uri("mock://sim?values=canned&faults=silent:5,late:7,"
                            "bad_sequence:3,stalled:11",
                            &c, why, sizeof why),
        ecuio_sim_uri_result::ok);
    EXPECT_EQ(c.values, ecuio_sim_values::canned);
    EXPECT_EQ(c.faults.silent, 5u);
    EXPECT_EQ(c.faults.late, 7u);
    EXPECT_EQ(c.faults.bad_sequence, 3u);
    EXPECT_EQ(c.faults.stalled, 11u);
    for (const char* bad :
         {"socketcan://vcan0", "mock://sim?did=1E1C", "mock://sim?values=x",
          "mock://sim?vin=1FAFAKE10M000000", "mock://sim?vin=1FAFAKEI0M0000001",
          "mock://sim?vin=1fafake10m0000001",
          "mock://sim?faults=", "mock://sim?faults=silent",
          "mock://sim?faults=silent:0", "mock://sim?faults=silent:10001",
          "mock://sim?faults=drop:5", "mock://sim?faults=silent:5,",
          "mock://sim?faults=silent:x", "mock://sim?values"}) {
        why[0] = '\0';
        EXPECT_EQ(ecuio_sim_parse_uri(bad, &c, why, sizeof why),
                  ecuio_sim_uri_result::bad)
            << bad;
        EXPECT_NE(why[0], '\0') << bad;
    }
#ifdef _WIN32
    const std::string abs = "C:/recordings/run 1";
#else
    const std::string abs = "/recordings/run 1";
#endif
    const std::string replay = "replay://" + abs;
    ASSERT_EQ(ecuio_sim_parse_uri(replay.c_str(), &c, why, sizeof why),
              ecuio_sim_uri_result::ok)
        << why;
    EXPECT_EQ(c.source, ecuio_sim_source::replay);
    EXPECT_EQ(std::string(c.path, c.path_len), abs);
    EXPECT_FALSE(c.loop);
    EXPECT_FALSE(c.vin_given);
    const std::string looped =
        replay + "?loop=1&vin=1FAFAKE10M0000001&faults=late:7";
    ASSERT_EQ(ecuio_sim_parse_uri(looped.c_str(), &c, why, sizeof why),
              ecuio_sim_uri_result::ok)
        << why;
    EXPECT_EQ(std::string(c.path, c.path_len), abs) << "the path ends at ?";
    EXPECT_TRUE(c.loop);
    EXPECT_TRUE(c.vin_given);
    EXPECT_STREQ(c.vin, "1FAFAKE10M0000001");
    EXPECT_EQ(c.faults.late, 7u);
    EXPECT_FALSE(c.stretch.given());
    const std::string stretched = replay + "?from=12.5&to=40";
    ASSERT_EQ(ecuio_sim_parse_uri(stretched.c_str(), &c, why, sizeof why),
              ecuio_sim_uri_result::ok)
        << why;
    EXPECT_EQ(c.stretch.from_us, 12500000u);
    EXPECT_EQ(c.stretch.to_us, 40000000u);
    for (const std::string& bad :
         {std::string("replay://"), std::string("replay://?loop=1"),
          std::string("replay://recordings/run"), replay + "?values=canned",
          replay + "?loop=2", replay + "?speed=2", replay + "?from=x",
          replay + "?to=1.2345", replay + "?from=5&to=5",
          std::string("mock://sim?from=1")}) {
        why[0] = '\0';
        EXPECT_EQ(ecuio_sim_parse_uri(bad.c_str(), &c, why, sizeof why),
                  ecuio_sim_uri_result::bad)
            << bad;
        EXPECT_NE(why[0], '\0') << bad;
    }
    EXPECT_EQ(ecuio_sim_parse_uri("mock://sim?loop=1", &c, why, sizeof why),
              ecuio_sim_uri_result::bad);
}

namespace {
std::vector<uint8_t> module_ask(std::initializer_list<uint8_t> req,
                                bool functional = false)
{
    const std::vector<uint8_t> q(req);
    uint8_t out[ECUIO_SIM_REPLY_MAX];
    const uint32_t n = ecuio_sim_module_answer(
        q.data(), static_cast<uint32_t>(q.size()), functional, out);
    return std::vector<uint8_t>(out, out + n);
}
} // namespace

TEST(SimEcuTest, TheSecondModuleAnswersItsOwnDidsAndRefusesTheRest)
{
    {
        SCOPED_TRACE(
            "the second module answers its own dids and refuses the rest");
        EXPECT_EQ(module_ask({0x22, 0xD1, 0x00}),
                  (std::vector<uint8_t>{0x62, 0xD1, 0x00, 0x82}));
        EXPECT_EQ(module_ask({0x22, 0xD1, 0x01}),
                  (std::vector<uint8_t>{0x62, 0xD1, 0x01, 0x03}));
        const std::vector<uint8_t> name = module_ask({0x22, 0xD1, 0x02});
        ASSERT_EQ(name.size(), 15u) << "past a Single Frame";
        EXPECT_EQ(std::string(name.begin() + 3, name.end()), "TCM-HavneSim");
        EXPECT_EQ(module_ask({0x22, 0xF1, 0x90}),
                  (std::vector<uint8_t>{0x7F, 0x22, 0x31}));
        EXPECT_EQ(module_ask({0x22, 0xD1}),
                  (std::vector<uint8_t>{0x7F, 0x22, 0x31}));
        EXPECT_EQ(module_ask({0x01, 0x0C}),
                  (std::vector<uint8_t>{0x7F, 0x01, 0x11}));
        EXPECT_EQ(module_ask({0x09, 0x02}),
                  (std::vector<uint8_t>{0x7F, 0x09, 0x11}));
        EXPECT_EQ(module_ask({0x22, 0xD1, 0x00}, true),
                  (std::vector<uint8_t>{0x62, 0xD1, 0x00, 0x82}))
            << "a positive reply to a functional request is said";
        EXPECT_TRUE(module_ask({0x01, 0x0C}, true).empty());
        EXPECT_TRUE(module_ask({0x22, 0xF1, 0x90}, true).empty());
        EXPECT_TRUE(module_ask({}).empty());

        ecuio_sim_config c;
        char why[256] = {};
        ASSERT_EQ(ecuio_sim_parse_uri("mock://sim", &c, why, sizeof why),
                  ecuio_sim_uri_result::ok);
        EXPECT_FALSE(c.second_module) << "one ECU by default";
        ASSERT_EQ(ecuio_sim_parse_uri("mock://sim?modules=2&values=canned", &c,
                                      why, sizeof why),
                  ecuio_sim_uri_result::ok)
            << why;
        EXPECT_TRUE(c.second_module);
        ASSERT_EQ(
            ecuio_sim_parse_uri("mock://sim?modules=1", &c, why, sizeof why),
            ecuio_sim_uri_result::ok);
        EXPECT_FALSE(c.second_module);
#ifdef _WIN32
        const std::string replay = "replay://C:/recordings/run?modules=2";
#else
        const std::string replay = "replay:///recordings/run?modules=2";
#endif
        for (const std::string& bad :
             {std::string("mock://sim?modules=3"),
              std::string("mock://sim?modules=0"),
              std::string("mock://sim?modules="), replay}) {
            why[0] = '\0';
            EXPECT_EQ(ecuio_sim_parse_uri(bad.c_str(), &c, why, sizeof why),
                      ecuio_sim_uri_result::bad)
                << bad;
            EXPECT_NE(why[0], '\0') << bad;
        }
    }
    {
        SCOPED_TRACE(
            "pending is every nth reply and each module counts its own");
        ecuio_sim_config c;
        char why[256] = {};
        ASSERT_EQ(ecuio_sim_parse_uri("mock://sim?faults=pending:3,late:5", &c,
                                      why, sizeof why),
                  ecuio_sim_uri_result::ok)
            << why;
        EXPECT_EQ(c.faults.pending, 3u);
        EXPECT_EQ(c.faults.late, 5u);
        EXPECT_EQ(ecuio_sim_parse_uri("mock://sim?faults=pending:0", &c, why,
                                      sizeof why),
                  ecuio_sim_uri_result::bad);
        ecuio_sim_faults f;
        f.pending = 3;
        ecuio_sim_counts e, m;
        const uint8_t pid[2] = {0x01, 0x0C};
        const uint8_t bitmap[4] = {0x01, 0x0C, 0x00, 0x40};
        const uint8_t did[3] = {0x22, 0xD1, 0x00};
        std::vector<ecuio_sim_fate> engine, module;
        for (int i = 0; i < 3; ++i) {
            EXPECT_EQ(ecuio_sim_next_fate(f, e, bitmap, 4, 14),
                      ecuio_sim_fate::intact);
            engine.push_back(ecuio_sim_next_fate(f, e, pid, 2, 4));
        }
        module.push_back(ecuio_sim_next_fate(f, m, did, 3, 4));
        module.push_back(ecuio_sim_next_fate(f, m, did, 3, 4));
        module.push_back(ecuio_sim_next_fate(f, m, did, 3, 4));
        const std::vector<ecuio_sim_fate> third = {ecuio_sim_fate::intact,
                                                   ecuio_sim_fate::intact,
                                                   ecuio_sim_fate::pending};
        EXPECT_EQ(engine, third);
        EXPECT_EQ(module, third) << "the module's own third reply, not the "
                                    "engine ECU's sixth";
        EXPECT_EQ(e.singles, 3u);
        EXPECT_EQ(m.singles, 3u);
    }
    {
        SCOPED_TRACE("a declared modules gate spares only identification");
        for (unsigned hi = 0; hi < 256; ++hi) {
            const uint8_t req[3] = {0x22, static_cast<uint8_t>(hi), 0x90};
            EXPECT_EQ(ecuio_sim_declared_gated(req, 3), hi != 0xF1) << hi;
        }
        const uint8_t pid[3] = {0x01, 0x0C, 0x00};
        const uint8_t did[3] = {0x22, 0xD1, 0x00};
        EXPECT_FALSE(ecuio_sim_declared_gated(pid, 3));
        EXPECT_FALSE(ecuio_sim_declared_gated(did, 2));
    }
}
