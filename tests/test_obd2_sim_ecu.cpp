// File/layer: tests/test_obd2_sim_ecu.cpp | GTest, UNIT tier, headless, all
//             platforms (pure data + decoder + request engine: no
//             transport)
// Testing: UNIT (test_obd2): this file's suites

#include "case_rows.h"
#include "test_obd2_support.h"

namespace {

/* A list reply's DTCs, after checking its count */
std::vector<std::string> dtcs(const std::vector<uint8_t>& reply)
{
    std::vector<std::string> out;
    if (reply.size() < 2 || reply.size() != 2u + 2u * reply[1]) {
        ADD_FAILURE() << "a list reply of " << reply.size() << " bytes";
        return out;
    }
    for (size_t i = 2; i + 1 < reply.size(); i += 2) {
        out.push_back(dtc(reply[i], reply[i + 1]));
    }
    return out;
}

using Codes = std::vector<std::string>;

CASE_ROWS(clear_empties, DiagnosticsFx);

CASE_ROW(clear_empties, the_dtc_lists_and_the_mil_before_a_clear, fixture)
{
    const Bytes stored = ecu({0x03});
    ASSERT_EQ(stored.size(), 8u);
    EXPECT_EQ(stored[0], 0x43);
    EXPECT_EQ(dtcs(stored), (Codes{"P0301", "P0420", "U0100"}));
    const Bytes pending = ecu({0x07});
    ASSERT_FALSE(pending.empty());
    EXPECT_EQ(pending[0], 0x47);
    EXPECT_EQ(dtcs(pending), (Codes{"P0171", "C0035", "B1001"}));
    const Bytes permanent = ecu({0x0A});
    ASSERT_FALSE(permanent.empty());
    EXPECT_EQ(permanent[0], 0x4A);
    EXPECT_EQ(dtcs(permanent), (Codes{"P0420"}));

    EXPECT_EQ(ecu({0x01, 0x01}), (Bytes{0x41, 0x01, 0x83, 0x07, 0xE5, 0x00}))
        << "MIL on, 3 DTCs; every monitor complete";
    EXPECT_EQ(ecu({0x01, 0x41}), (Bytes{0x41, 0x41, 0x00, 0x07, 0xE5, 0x00}));
    EXPECT_EQ(ecu({0x01, 0x21}), (Bytes{0x41, 0x21, 0x00, 0x2A}));
    EXPECT_EQ(ecu({0x01, 0x30}), (Bytes{0x41, 0x30, 20}));
    EXPECT_EQ(ecu({0x01, 0x31}), (Bytes{0x41, 0x31, 0x04, 0xD2}));
    EXPECT_EQ(ecu({0x01, 0x4D}), (Bytes{0x41, 0x4D, 0x00, 0x3C}));
    EXPECT_EQ(ecu({0x01, 0x4E}), (Bytes{0x41, 0x4E, 0x0B, 0xB8}));
}

CASE_ROW(clear_empties, a_clear_empties_the_lists_and_resets_the_monitors,
         fixture)
{
    EXPECT_EQ(ecu({0x04}), (Bytes{0x44}));
    EXPECT_EQ(fake_ecu::diagnostics().clears.load(), 1u);
    EXPECT_EQ(ecu({0x03}), (Bytes{0x43, 0x00}));
    EXPECT_EQ(ecu({0x07}), (Bytes{0x47, 0x00}));
    EXPECT_EQ(dtcs(ecu({0x0A})), (Codes{"P0420"}));
    EXPECT_EQ(ecu({0x01, 0x01}), (Bytes{0x41, 0x01, 0x00, 0x07, 0xE5, 0xE5}))
        << "MIL off; C's monitors incomplete";
    EXPECT_EQ(ecu({0x01, 0x41}), (Bytes{0x41, 0x41, 0x00, 0x07, 0xE5, 0xE5}));
    EXPECT_EQ(ecu({0x01, 0x21}), (Bytes{0x41, 0x21, 0x00, 0x00}));
    EXPECT_EQ(ecu({0x01, 0x30}), (Bytes{0x41, 0x30, 0x00}));
    EXPECT_EQ(ecu({0x01, 0x31}), (Bytes{0x41, 0x31, 0x00, 0x00}));
    EXPECT_EQ(ecu({0x01, 0x4D}), (Bytes{0x41, 0x4D, 0x00, 0x00}));
    EXPECT_EQ(ecu({0x01, 0x4E}), (Bytes{0x41, 0x4E, 0x00, 0x00}));
    EXPECT_EQ(ecu({0x02, 0x00, 0x00}),
              (Bytes{0x42, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00}));
    EXPECT_EQ(ecu({0x02, 0x02, 0x00}), (Bytes{0x42, 0x02, 0x00, 0x00, 0x00}))
        << "J1979: 00 00 when no freeze frame is stored";
    EXPECT_EQ(ecu({0x02, 0x0C, 0x00}), (Bytes{0x7F, 0x02, 0x12}));
    EXPECT_EQ(ecu({0x01, 0x0C}), (Bytes{0x41, 0x0C, 0x1F, 0x40}))
        << "live data stays";
}

CASE_ROW(clear_empties, a_refused_clear_changes_nothing, fixture)
{
    fake_ecu::diagnostics().clear_nrc = 0x22; /* conditionsNotCorrect */
    EXPECT_EQ(ecu({0x04}), (Bytes{0x7F, 0x04, 0x22}));
    EXPECT_FALSE(fake_ecu::diagnostics().cleared.load());
    EXPECT_EQ(fake_ecu::diagnostics().clears.load(), 0u);
    EXPECT_EQ(dtcs(ecu({0x03})).size(), 3u);
}

} // namespace

TEST(FakeEcuTest, AClearEmptiesTheListsAndResetsTheMonitors)
{
    CASE_ROWS_RUN(clear_empties);
}

/* ---------- the simulated ECU's answers (ADR-0046) ---------- */

namespace {

ecuio_sim_ecu sim_of(ecuio_sim_values values)
{
    ecuio_sim_ecu e;
    e.config.values = values;
    std::memcpy(e.config.vin, ECUIO_SIM_DEFAULT_VIN,
                sizeof ECUIO_SIM_DEFAULT_VIN);
    return e;
}

/* A Service 01 reply decoded by the obd2 def id */
double drive_value(const std::vector<uint8_t>& reply, uint16_t id)
{
    const ecuio_signal_def_t* d = find_def(ecuio_obd2_signal_set(), id);
    EXPECT_NE(d, nullptr);
    const ecuio_frame_t f =
        make_obd2_frame(reply.data(), static_cast<uint8_t>(reply.size()));
    double v = -1.0;
    EXPECT_TRUE(ecuio_def_applies_to_frame(d, &f)) << id;
    EXPECT_EQ(decode(d, f, &v), ECUIO_DECODE_OK) << id;
    return v;
}

} // namespace

TEST(SimEcuTest, DriveValuesAreTheDriveCyclesThroughTheObd2Defs)
{
    {
        SCOPED_TRACE("drive values are the drive cycles through the obd2 defs");
        ecuio_sim_ecu e = sim_of(ecuio_sim_values::drive);
        for (int i = 0; i < 1200; ++i) {
            ecuio_sim_tick(e);
        }
        const ecuio_mock::DriveCycle& car = e.car;
        ASSERT_TRUE(car.running);
        ASSERT_GT(car.speed_kmh, 1.0f);
        EXPECT_NEAR(drive_value(ask(e, {0x01, 0x0C}), ECUIO_OBD2_SIG_RPM_ID),
                    car.rpm, 0.25);
        EXPECT_NEAR(drive_value(ask(e, {0x01, 0x0D}), ECUIO_OBD2_SIG_SPEED_ID),
                    car.speed_kmh, 0.5);
        EXPECT_NEAR(
            drive_value(ask(e, {0x01, 0x04}), ECUIO_OBD2_SIG_ENGINE_LOAD_ID),
            car.load_pct, 0.2);
        EXPECT_NEAR(
            drive_value(ask(e, {0x01, 0x05}), ECUIO_OBD2_SIG_COOLANT_TEMP_ID),
            car.coolant_c, 0.5);
        EXPECT_NEAR(drive_value(ask(e, {0x01, 0x0F}), ECUIO_OBD2_SIG_IAT_ID),
                    car.iat_c, 0.5);
        EXPECT_NEAR(drive_value(ask(e, {0x01, 0x10}), ECUIO_OBD2_SIG_MAF_ID),
                    car.maf_gs, 0.005);
        EXPECT_NEAR(
            drive_value(ask(e, {0x01, 0x11}), ECUIO_OBD2_SIG_THROTTLE_ID),
            car.throttle_pct, 0.2);
        EXPECT_NEAR(
            drive_value(ask(e, {0x01, 0x5C}), ECUIO_OBD2_SIG_OIL_TEMP_ID),
            car.oil_c, 0.5);
        EXPECT_NEAR(
            drive_value(ask(e, {0x01, 0x42}), ECUIO_OBD2_SIG_BATTERY_V_ID),
            car.battery_v, 0.001);
        EXPECT_GT(car.battery_v, 13.5f) << "charging";
        EXPECT_NEAR(
            drive_value(ask(e, {0x01, 0x0B}), ECUIO_OBD2_PID_SIG_ID(0x0B, 0)),
            car.map_kpa, 0.5);
        EXPECT_NEAR(
            drive_value(ask(e, {0x01, 0x44}), ECUIO_OBD2_PID_SIG_ID(0x44, 0)),
            car.commanded_lambda, 0.0001);
        EXPECT_NEAR(
            drive_value(ask(e, {0x01, 0x33}), ECUIO_OBD2_PID_SIG_ID(0x33, 0)),
            car.baro_kpa, 0.5);
        const std::vector<uint8_t> run = ask(e, {0x01, 0x1F});
        ASSERT_EQ(run.size(), 4u);
        EXPECT_NEAR((run[2] << 8) | run[3], e.engine_s, 1.0);
        EXPECT_GT(e.engine_s, 30.0f);
        const std::vector<uint8_t> lambda = ask(e, {0x01, 0x24});
        ASSERT_EQ(lambda.size(), 6u);
        EXPECT_NEAR(((lambda[2] << 8) | lambda[3]) * 2.0 / 65536.0, car.lambda,
                    0.0001);
        EXPECT_EQ(ask(e, {0x01, 0x46}), (std::vector<uint8_t>{0x41, 0x46, 60}));
        const double before =
            drive_value(ask(e, {0x01, 0x0C}), ECUIO_OBD2_SIG_RPM_ID);
        for (int i = 0; i < 100; ++i) {
            ecuio_sim_tick(e);
        }
        EXPECT_NE(drive_value(ask(e, {0x01, 0x0C}), ECUIO_OBD2_SIG_RPM_ID),
                  before);
    }
    {
        SCOPED_TRACE("the key on with the engine stopped");
        ecuio_sim_ecu e = sim_of(ecuio_sim_values::drive);
        ecuio_sim_tick(e);
        EXPECT_EQ(ask(e, {0x01, 0x0C}),
                  (std::vector<uint8_t>{0x41, 0x0C, 0, 0}));
        const uint16_t mv = ecuio_mock::clamp_u16(e.car.battery_v * 1000.0f);
        EXPECT_EQ(
            ask(e, {0x01, 0x42}),
            (std::vector<uint8_t>{0x41, 0x42, static_cast<uint8_t>(mv >> 8),
                                  static_cast<uint8_t>(mv)}));
        EXPECT_LT(e.car.battery_v, 13.0f) << "the battery's own";
        EXPECT_EQ(ask(e, {0x01, 0x1F}),
                  (std::vector<uint8_t>{0x41, 0x1F, 0, 0}));
    }
}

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
    // replay://: an absolute path, its own keys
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
    // and mock:// never takes replay's key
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

/* ---------- Diagnostic sessions (ADR-0060) ---------- */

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
        const uint8_t bitmap[2] = {0x01, 0x20};
        const uint8_t packed[4] = {0x01, 0x0C, 0x00, 0x40};
        const uint8_t did[3] = {0x22, 0xD1, 0x00};
        std::vector<ecuio_sim_fate> engine, module;
        for (int i = 0; i < 3; ++i) {
            EXPECT_EQ(ecuio_sim_next_fate(f, e, bitmap, 2, 6),
                      ecuio_sim_fate::intact);
            EXPECT_EQ(ecuio_sim_next_fate(f, e, packed, 4, 14),
                      ecuio_sim_fate::intact)
                << "a bitmap asked packed";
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
        EXPECT_EQ(e.segmented, 0u);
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
