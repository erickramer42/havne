#include "transports/elm327_legacy.h"
#include "talk_support.h"
#include "test_elm327_support.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <string>
#include <vector>

namespace {

elm327_line classify(const char* line, char protocol,
                     elm327_legacy_line* out = nullptr)
{
    return elm327_classify_legacy(line, strlen(line), false, protocol, out);
}

struct BusRow {
    const char* name;
    char protocol;
    const char* header;
    uint32_t pt;
    uint32_t baud;
};

constexpr BusRow kBuses[] = {
    {"j1850pwm", '1', "ATSH616AF1", 2, 41600},
    {"j1850vpw", '2', "ATSH686AF1", 1, 10400},
    {"iso9141", '3', "ATSH686AF1", 3, 10400},
    {"kwp5baud", '4', "ATSHC133F1", 4, 10400},
    {"kwpfast", '5', "ATSHC133F1", 4, 10400},
};

bool engine_speed(Session& s)
{
    return wait_for([&] { return s.cap.count("41 0C") > 0; }, 8000);
}

constexpr char kNotARead[] = "04 is not a read: a legacy bus is read only but "
                             "for Clear codes' own 04, so it is never sent";

std::string legacy_uri(const char* protocol)
{
    return uri(std::string("?protocol=") + protocol +
               "&probe=0&identify=0&gap=0");
}

bool settled_as(Session& s, ecuio_channel_diagnostics_t* d, uint8_t want,
                int ms)
{
    return wait_for(
        [&] {
            return ecuio_session_get_channel_diagnostics(s.s, 0, d) ==
                       ECUIO_OK &&
                   d->clear == want && (d->flags & ECUIO_DIAG_CLEARING) == 0;
        },
        ms);
}

uint32_t fake_requests()
{
    return on_fake<uint32_t>(
        [](fake_elm327::adapter& a) { return a.requests; });
}

bool asks_on(uint32_t more)
{
    const uint32_t from = fake_requests();
    return wait_for([&] { return fake_requests() >= from + more; }, 5000);
}

bool ended_on(Session& s, uint32_t c, ecuio_channel_diagnostics_t* d,
              uint8_t want, bool read, int ms = 15000)
{
    return wait_for(
        [&] {
            return ecuio_session_get_channel_diagnostics(s.s, c, d) ==
                       ECUIO_OK &&
                   d->clear == want &&
                   (!read || (d->flags & ECUIO_DIAG_COMPLETE) != 0) &&
                   (d->flags & ECUIO_DIAG_CLEARING) == 0;
        },
        ms);
}

bool cleared_and_read(Session& s, ecuio_channel_diagnostics_t* d, int ms)
{
    return ended_on(s, 0, d, ECUIO_CLEAR_CLEARED, true, ms);
}

std::string two_modules(char second_04, uint16_t second_after = 0)
{
    fake_ecu::reset_diagnostics();
    fake_ecu::diagnostics().engine_off = true;
    fake_elm327::with([&](fake_elm327::adapter& a) {
        a.clear();
        a.k.bus = '3';
        a.k.second = 0x11;
        a.k.second_04 = second_04;
        a.k.second_after = second_after;
    });
    return legacy_uri("iso9141") + "&profile=uds-generic&did=1E1C,7E9:D801";
}

bool both_read(Session& s, ecuio_channel_diagnostics_t (&d)[2])
{
    return s.diagnosed(0, &d[0], 15000) && s.diagnosed(1, &d[1], 15000);
}

ecuio_status_t clear_both(Session& s, const ecuio_channel_diagnostics_t (&d)[2],
                          uint32_t behind = 0)
{
    fake_elm327::with([](fake_elm327::adapter& a) { a.commands = 0; });
    const ecuio_clear_target_t t[2] = {{0, d[0].generation, {0, 0}},
                                       {1, d[1].generation + behind, {0, 0}}};
    return ecuio_session_clear_diagnostics_set(s.s, t, 2, 0);
}

std::vector<std::string> typed_since_the_record()
{
    std::vector<std::string> out;
    for (const std::string& c : fake_commands()) {
        if (c.rfind("AT", 0) != 0) {
            out.push_back(c);
        }
    }
    return out;
}

}

TEST(Elm327LegacyTest, RecordedStyleLinesParsePerBus)
{
    struct Row {
        const char* line;
        char protocol;
        const char* data;
    };
    const Row rows[] = {
        {"41 6B 10 41 0C 1A F8 3D", '1', "41 0C 1A F8"},
        {"48 6B 10 41 0C 1A F8 B2", '2', "41 0C 1A F8"},
        {"486B1041 0D3243", '3', "41 0D 32"},
        {"84 F1 10 41 0C 1A F8 E4", '4', "41 0C 1A F8"},
        {"84f110410c1af8e4", '5', "41 0C 1A F8"},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.line);
        elm327_legacy_line l;
        ASSERT_EQ(classify(r.line, r.protocol, &l), elm327_line::frame);
        EXPECT_EQ(l.source, 0x10);
        EXPECT_EQ(hex_of(l.data, l.len), r.data);
        EXPECT_EQ(elm327_legacy_reply_id(l.source), 0x7E8u);
    }
    EXPECT_EQ(classify("48 6B 10 41 0C 1A F8 B3", '2'), elm327_line::malformed);
    EXPECT_EQ(classify("85 F1 10 41 0C 1A F8 E5", '4'), elm327_line::malformed)
        << "the format byte's length must match";
    EXPECT_EQ(classify("BUS INIT: ...ERROR", '3'), elm327_line::no_bus);
    EXPECT_EQ(classify("BUS INIT: ...OK", '4'), elm327_line::text);
    EXPECT_EQ(classify("NO DATA", '1'), elm327_line::no_data);
    const uint8_t check[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    EXPECT_EQ(elm327_j1850_crc(check, sizeof check), 0x4B)
        << "SAE J1850's CRC-8 check value";
}

TEST(Elm327LegacyTest, ProtocolNamesAndSearchAnswers)
{
    char p = 'x';
    EXPECT_TRUE(elm327_protocol_named("kwpfast", 7, &p));
    EXPECT_EQ(p, '5');
    EXPECT_TRUE(elm327_protocol_named("can", 3, &p));
    EXPECT_EQ(p, 0);
    EXPECT_FALSE(elm327_protocol_named("kwp", 3, &p));
    EXPECT_EQ(elm327_dpn_protocol("A3", 2), '3');
    EXPECT_EQ(elm327_dpn_protocol("5", 1), '5');
    EXPECT_EQ(elm327_dpn_protocol("A0", 2), 0);
    EXPECT_EQ(elm327_legacy_reply_id(0x0F), 0x0Fu);
    EXPECT_EQ(elm327_legacy_reply_id(0x18), 0x18u);
}

TEST_F(Elm327SessionTest, EachLegacyBusReadsThroughItsHeaderWithNoCountDigit)
{
    for (const BusRow& b : kBuses) {
        SCOPED_TRACE(b.name);
        fake_elm327::with([&](fake_elm327::adapter& a) {
            a.clear();
            a.k.bus = b.protocol;
        });
        Session s;
        ASSERT_EQ(s.create(uri(std::string("?protocol=") + b.name +
                               "&identify=0&diagnose=0")),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        s.start();
        ASSERT_TRUE(engine_speed(s));
        Capture::Frame f{};
        ASSERT_TRUE(s.cap.find("41 0C", &f));
        EXPECT_EQ(f.id, 0x7E8u);
        ecuio_session_info_t info{};
        ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
        EXPECT_EQ(info.protocol_id, b.pt);
        EXPECT_EQ(info.baud, b.baud);
        EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
        const std::vector<std::string> sent = fake_commands();
        const auto has = [&](const std::string& c) {
            return std::find(sent.begin(), sent.end(), c) != sent.end();
        };
        EXPECT_TRUE(has(std::string("ATSP") + b.protocol));
        EXPECT_TRUE(has(b.header));
        EXPECT_TRUE(has("010C"));
        EXPECT_FALSE(has("010C1"))
            << "several ECUs may answer a functional ask";
        EXPECT_EQ(std::count_if(sent.begin(), sent.end(),
                                [](const std::string& c) {
                                    return c.rfind("ATCRA", 0) == 0 ||
                                           (c.rfind("ATCF", 0) == 0 &&
                                            c.rfind("ATCFC", 0) != 0);
                                }),
                  0)
            << "no CAN receive filter on a legacy bus";
    }
}

TEST_F(Elm327SessionTest, AutoSearchFindsTheLegacyBusOnceAndRefusesCan)
{
    set_knobs([](fake_elm327::knobs& k) { k.bus = '4'; });
    {
        Session s;
        ASSERT_EQ(s.create(uri("?protocol=auto&identify=0&diagnose=0")),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        s.start();
        ASSERT_TRUE(engine_speed(s));
        ecuio_session_info_t info{};
        ASSERT_EQ(ecuio_session_get_info(s.s, &info), ECUIO_OK);
        EXPECT_EQ(info.protocol_id, 4u);
        EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
        const std::vector<std::string> sent = fake_commands();
        const auto at = [&](const char* c) {
            return std::find(sent.begin(), sent.end(), c) - sent.begin();
        };
        EXPECT_LT(at("ATSP0"), at("ATDPN"));
        EXPECT_LT(at("0100"), at("ATDPN"));
        EXPECT_LT(at("ATDPN"), at("ATSHC133F1"));
        EXPECT_EQ(fake_count("ATDPN"), 1u);
    }
    fake_elm327::with([](fake_elm327::adapter& a) { a.clear(); });
    Session can;
    EXPECT_EQ(can.create(uri("?protocol=auto")), ECUIO_ERR_VENDOR_REFUSED);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("CAN"),
              std::string::npos)
        << ecuio_last_error_detail();
}

TEST_F(Elm327SessionTest, LegacyIdentityAndCodesJoinTheirLines)
{
    fake_ecu::reset_diagnostics();
    set_knobs([](fake_elm327::knobs& k) { k.bus = '3'; });
    Session s;
    ASSERT_EQ(s.create(uri("?protocol=iso9141&probe=0&gap=0")), ECUIO_OK)
        << ecuio_last_error_detail();
    s.start();
    ecuio_channel_identity_t id{};
    ASSERT_TRUE(wait_for(
        [&] {
            return ecuio_session_get_channel_identity(s.s, 0, &id) ==
                       ECUIO_OK &&
                   (id.flags & ECUIO_IDENTITY_COMPLETE) != 0;
        },
        15000));
    EXPECT_EQ(id.list[0].outcome, ECUIO_IDENTITY_ANSWERED);
    EXPECT_STREQ(id.list[0].text, "ZZZFAKE11M0000001");
    ecuio_channel_diagnostics_t d{};
    ASSERT_TRUE(wait_for(
        [&] {
            return ecuio_session_get_channel_diagnostics(s.s, 0, &d) ==
                       ECUIO_OK &&
                   (d.flags & ECUIO_DIAG_COMPLETE) != 0;
        },
        15000));
    ASSERT_EQ(d.lists[ECUIO_DIAG_STORED].held, 3u);
    EXPECT_EQ(d.lists[ECUIO_DIAG_STORED].codes[0], 0x0301);
    EXPECT_EQ(d.lists[ECUIO_DIAG_STORED].codes[2], 0xC100);
    fake_ecu::reset_diagnostics();
}

TEST(Elm327LegacyTest, OlderMonitorLinesJoinBySourceAndTestIdAndDropWrongLengths)
{
    elm327_legacy_join j;
    const auto take = [&](uint8_t source, std::vector<uint8_t> d) {
        elm327_legacy_line l;
        l.source = source;
        l.len = static_cast<uint8_t>(d.size());
        memcpy(l.data, d.data(), d.size());
        ASSERT_TRUE(elm327_legacy_joins(l.data, l.len));
        ASSERT_TRUE(elm327_join_take(j, l));
    };
    take(0x10, {0x46, 0x00, 0xC0, 0x00, 0x00, 0x01});
    take(0x18, {0x46, 0x00, 0xFF, 0x80, 0x00, 0x00, 0x00});
    take(0x1A, {0x46, 0x00, 0x80, 0x00, 0x00});
    take(0x1A, {0x46, 0x00, 0xFF, 0x80, 0x00, 0x00, 0x00, 0x00});
    take(0x10, {0x46, 0x01, 0x81, 0x01, 0x00, 0x00, 0x80});
    take(0x10, {0x46, 0x01, 0x01, 0x01, 0x00, 0x00});
    take(0x10, {0x46, 0x02, 0x01, 0x00, 0x10, 0x00, 0x20});
    take(0x10, {0x46, 0x01, 0x02, 0x00, 0x01, 0x00, 0x02});
    std::vector<std::string> out;
    elm327_join_flush(j, [&](uint8_t source, const uint8_t* m, size_t n) {
        char at[8];
        snprintf(at, sizeof at, "%02X: ", source);
        out.push_back(at + hex_of(m, n));
    });
    EXPECT_EQ(out, (std::vector<std::string>{
                       "10: 46 00 00 C0 00 00 01",
                       "18: 46 00 00 80 00 00 00",
                       "1A: 46 00 02",
                       "10: 46 01 01 81 01 00 00 80 02 00 01 00 02",
                       "10: 46 02 00 01 00 10 00 20",
                   }))
        << "a bitmap with or without its filler; 5 and 8 bytes refused; each "
           "test ID and source its own, a short line dropped and counted";
    const uint8_t bare[] = {0x46, 0x01};
    EXPECT_FALSE(elm327_legacy_joins(bare, 1));
    EXPECT_TRUE(elm327_legacy_joins(bare, 2)) << "dropped by its join";
    for (uint8_t k = 0; k < 13; ++k) {
        take(0x10, {0x46, 0x03, k, 0x00, 0x01, 0x00, 0x02});
    }
    std::vector<size_t> sizes;
    elm327_join_flush(j, [&](uint8_t, const uint8_t* m, size_t n) {
        sizes.push_back(n);
        EXPECT_EQ(m[2], 1) << "the thirteenth line is past the room";
    });
    EXPECT_EQ(sizes, std::vector<size_t>{3u + 12u * 5u});
}

TEST_F(Elm327SessionTest, LegacyMonitorsReadTheOlderLayoutOnEveryBus)
{
    for (size_t i = 0; i < std::size(kBuses); ++i) {
        const BusRow& b = kBuses[i];
        SCOPED_TRACE(b.name);
        const bool filler = i % 2 == 1;
        const bool cut = i == 2;
        fake_elm327::with([&](fake_elm327::adapter& a) {
            a.clear();
            a.k.bus = b.protocol;
            a.k.monitor_filler = filler;
            a.k.monitor_cut = cut;
        });
        Session s{legacy_uri(b.name)};
        s.start();
        uint32_t id = 0;
        ASSERT_EQ(ecuio_session_read_monitors(s.s, 0, &id), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_monitor_report_t r{};
        r.struct_size = sizeof r;
        ASSERT_TRUE(wait_for(
            [&] {
                return ecuio_session_get_monitors(s.s, &r) == ECUIO_OK &&
                       r.state == ECUIO_MONITOR_READ_DONE;
            },
            15000));
        EXPECT_EQ(r.outcome, ECUIO_MONITOR_OK) << "filler " << filler;
        EXPECT_EQ(r.mids_listed, 2);
        EXPECT_EQ(r.mids_read, 2);
        EXPECT_EQ(r.flags, cut ? ECUIO_MONITORS_PARTIAL : 0u)
            << "a cut line is dropped, counted, and never decoded";
        ASSERT_EQ(r.count, 3);
        struct Want {
            uint8_t test, component, verdict;
            uint16_t value, min, max;
            uint16_t flags;
        };
        constexpr uint16_t kOlder = ECUIO_MONITOR_TEST_OLDER;
        const Want want[] = {
            {1, 1, ECUIO_MONITOR_VERDICT_PASS, 0x100, 0, 0x200,
             kOlder | ECUIO_MONITOR_TEST_NO_MIN},
            {1, 1, ECUIO_MONITOR_VERDICT_PASS, 0x100, 0x80, 0,
             kOlder | ECUIO_MONITOR_TEST_NO_MAX},
            {2, 2, ECUIO_MONITOR_VERDICT_FAIL, 0x10, 0x20, 0,
             kOlder | ECUIO_MONITOR_TEST_NO_MAX},
        };
        for (int k = 0; k < 3; ++k) {
            const ecuio_monitor_test_t& t = r.tests[k];
            EXPECT_EQ(t.mid, want[k].test) << k;
            EXPECT_EQ(t.tid, want[k].component) << k;
            EXPECT_EQ(t.uas_id, 0) << k;
            EXPECT_EQ(t.verdict, want[k].verdict) << k;
            EXPECT_EQ(t.value, want[k].value) << k;
            EXPECT_EQ(t.min, want[k].min) << k;
            EXPECT_EQ(t.max, want[k].max) << k;
            EXPECT_EQ(t.flags, want[k].flags) << k;
            EXPECT_EQ(t.unit[0], '\0') << k;
        }
        EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
        const std::vector<std::string> sent = fake_commands();
        for (const char* c : {"0600", "0601", "0602"}) {
            EXPECT_EQ(std::count(sent.begin(), sent.end(), c), 1) << c;
        }
    }
}

TEST_F(Elm327SessionTest, LegacyClearSends04AfterTheEngineAskOnEveryBus)
{
    for (const BusRow& b : kBuses) {
        SCOPED_TRACE(b.name);
        fake_ecu::reset_diagnostics();
        fake_ecu::diagnostics().engine_off = true;
        fake_elm327::with([&](fake_elm327::adapter& a) {
            a.clear();
            a.k.bus = b.protocol;
        });
        Session s{legacy_uri(b.name)};
        s.start();
        ecuio_channel_diagnostics_t d{};
        ASSERT_TRUE(s.diagnosed(0, &d, 15000));
        ASSERT_EQ(d.lists[ECUIO_DIAG_STORED].held, 3u);
        ASSERT_EQ(fake_value(&fake_elm327::adapter::service04), 0u);
        ASSERT_EQ(ecuio_session_clear_diagnostics(s.s, 0, d.generation),
                  ECUIO_OK);
        ASSERT_TRUE(cleared_and_read(s, &d, 15000)) << "clear " << int{d.clear};
        EXPECT_EQ(fake_value(&fake_elm327::adapter::service04), 1u);
        EXPECT_EQ(fake_value(&fake_elm327::adapter::exact04), 1u)
            << "04 alone, no count digit";
        EXPECT_GT(fake_value(&fake_elm327::adapter::speed_before_04), 0u);
        EXPECT_EQ(fake_ecu::diagnostics().clears.load(), 1u)
            << "the fake answered 44";
        EXPECT_EQ(d.lists[ECUIO_DIAG_STORED].held, 0u) << "read again";
        EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    }
    fake_ecu::reset_diagnostics();
}

TEST_F(Elm327SessionTest, LegacyClearKeepsTheEngineAndSpeedAsks)
{
    struct Row {
        const char* name;
        uint32_t flags;
        uint8_t clear;
        uint32_t fours;
    };
    const Row rows[] = {
        {"running", 0, ECUIO_CLEAR_ENGINE_RUNNING, 0},
        {"moving", ECUIO_CLEAR_ALLOW_RUNNING, ECUIO_CLEAR_MOVING, 0},
        {"moving, the caller's word",
         ECUIO_CLEAR_ALLOW_RUNNING | ECUIO_CLEAR_ALLOW_MOVING,
         ECUIO_CLEAR_CLEARED, 1},
    };
    fake_ecu::reset_diagnostics();
    fake_ecu::diagnostics().speed_kmh = 48;
    set_knobs([](fake_elm327::knobs& k) { k.bus = '3'; });
    Session s{legacy_uri("iso9141")};
    s.start();
    for (const Row& r : rows) {
        SCOPED_TRACE(r.name);
        ecuio_channel_diagnostics_t d{};
        ASSERT_TRUE(s.diagnosed(0, &d, 15000));
        ASSERT_EQ(ecuio_session_clear_diagnostics_with(s.s, 0, d.generation,
                                                       r.flags),
                  ECUIO_OK);
        ASSERT_TRUE(settled_as(s, &d, r.clear, 15000))
            << "clear " << int{d.clear};
        EXPECT_EQ(fake_value(&fake_elm327::adapter::service04), r.fours);
        EXPECT_EQ(fake_ecu::diagnostics().clears.load(), r.fours);
        if ((r.flags & ECUIO_CLEAR_ALLOW_RUNNING) != 0) {
            EXPECT_GT(fake_count("010D"), 0u);
            EXPECT_EQ(d.clear_kmh, 48u);
        }
    }
    EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    fake_ecu::reset_diagnostics();
}

TEST_F(Elm327SessionTest, LegacyClearOfAMovedReportOrARefusalSendsNoMore)
{
    fake_ecu::reset_diagnostics();
    fake_ecu::diagnostics().engine_off = true;
    set_knobs([](fake_elm327::knobs& k) { k.bus = '5'; });
    Session s{legacy_uri("kwpfast")};
    s.start();
    ecuio_channel_diagnostics_t d{};
    ASSERT_TRUE(s.diagnosed(0, &d, 15000));
    EXPECT_EQ(ecuio_session_clear_diagnostics(s.s, 0, d.generation + 7),
              ECUIO_ERR_REPORT_CHANGED);
    fake_ecu::diagnostics().clear_nrc = 0x22;
    ASSERT_EQ(ecuio_session_clear_diagnostics(s.s, 0, d.generation),
              ECUIO_OK);
    ASSERT_TRUE(settled_as(s, &d, ECUIO_CLEAR_REFUSED, 15000))
        << "clear " << int{d.clear};
    EXPECT_EQ(d.clear_nrc, 0x22);
    ASSERT_TRUE(asks_on(8));
    EXPECT_EQ(fake_value(&fake_elm327::adapter::service04), 1u)
        << "a report not saved is no clear, and a refused 04 is never "
           "asked again";
    EXPECT_EQ(fake_ecu::diagnostics().clears.load(), 0u);
    EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    fake_ecu::reset_diagnostics();
}

TEST_F(Elm327SessionTest, LegacyFourOutsideClearCodesIsNeverTyped)
{
    const LogDir logs("elm327-legacy-gate");
    fake_ecu::reset_diagnostics();
    fake_ecu::diagnostics().engine_off = true;
    set_knobs([](fake_elm327::knobs& k) { k.bus = '2'; });
    {
        Session s{legacy_uri("j1850vpw")};
        s.start();
        ecuio_channel_diagnostics_t d{};
        ASSERT_TRUE(s.diagnosed(0, &d, 15000));
        ecuio_channel_decl_t m{};
        ASSERT_EQ(ecuio_session_get_module(s.s, 0, &m), ECUIO_OK);
        ecuio_raw_request_t q{};
        q.tx_id = m.tx_id;
        q.rx_id = m.rx_id;
        q.length = 1;
        q.payload[0] = 0x04;
        uint32_t id = 0;
        ASSERT_EQ(ecuio_session_request(s.s, &q, &id), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_raw_answer_t a{};
        ASSERT_TRUE(wait_for(
            [&] {
                return ecuio_session_get_raw_answer(s.s, id, &a) == ECUIO_OK &&
                       a.state != static_cast<uint32_t>(ECUIO_RAW_WAITING);
            },
            3000));
        EXPECT_EQ(a.state, static_cast<uint32_t>(ECUIO_RAW_NOT_ALLOWED))
            << "the raw ceiling refuses a 04";
        ecuio_module_codes_t r{};
        (void)ecuio_session_get_module_codes(s.s, 0, &r);
        const ecuio_module_clear_t own = {0, r.generation,
                                          ECUIO_MODULE_CLEAR_ALL, 0};
        EXPECT_EQ(ecuio_session_clear_module_codes(
                      s.s, &own, 1,
                      ECUIO_CLEAR_ALLOW_RUNNING | ECUIO_CLEAR_ALLOW_MOVING),
                  ECUIO_ERR_REPORT_CHANGED)
            << "a module's clear is refused before the engine: no "
               "module-codes report is complete on a legacy bus";
        const uint8_t four[1] = {0x04};
        ASSERT_EQ(ecuio_session_test_talk_waiting(s.s, 0, four, 1, 1,
                                                  talk_test::kClosing, 0, 0),
                  ECUIO_OK);
        talk_test::Ended e;
        ASSERT_TRUE(
            wait_for([&] { return talk_test::talk_result(s.s, &e); }, 10000));
        EXPECT_EQ(e.offer, talk_test::kTaken)
            << "the engine takes a plan's closing 04";
        EXPECT_EQ(e.end, talk_test::kUnanswered)
            << "the worker never types it, so its wait runs out";
        EXPECT_EQ(fake_count("14"), 0u) << "a module's 14 is no OBD-II clear";
        EXPECT_EQ(fake_value(&fake_elm327::adapter::service04), 0u)
            << "04 leaves only through the Clear codes path";
        EXPECT_EQ(fake_ecu::diagnostics().clears.load(), 0u);
        EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    }
    const std::string log = logs.only_log();
    EXPECT_NE(log.find(kNotARead), std::string::npos) << log;
    fake_ecu::reset_diagnostics();
}

TEST_F(Elm327SessionTest, LegacyRequestsKeepTheirPace)
{
    set_knobs([](fake_elm327::knobs& k) { k.bus = '5'; });
    Session s;
    ASSERT_EQ(s.create(uri("?protocol=kwpfast&identify=0&diagnose=0&probe=0")),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const uint32_t from =
        on_fake<uint32_t>([](fake_elm327::adapter& a) { return a.requests; });
    s.start();
    ASSERT_TRUE(wait_for(
        [&] {
            return on_fake<uint32_t>([](fake_elm327::adapter& a) {
                       return a.requests;
                   }) >= from + 12;
        },
        10000));
    EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    std::vector<int64_t> gaps;
    fake_elm327::with([&](fake_elm327::adapter& a) {
        for (uint32_t i = from + 1; i < from + 12 && i < a.kRecordDepth; ++i) {
            gaps.push_back(a.request_us[i] - a.request_us[i - 1]);
        }
    });
    ASSERT_FALSE(gaps.empty());
    std::sort(gaps.begin(), gaps.end());
    const int64_t median = gaps[gaps.size() / 2];
    EXPECT_GE(median, 95000) << "one channel: 10 requests a second at most";
    EXPECT_LE(median, 400000);
}

TEST_F(Elm327SessionTest, LegacyUrisRefuseWhatTheBusCantCarry)
{
    struct Row {
        const char* query;
        ecuio_status_t want;
    };
    const Row rows[] = {
        {"?protocol=kwp", ECUIO_ERR_BAD_URI},
        {"?protocol=iso9141&baud=500000", ECUIO_ERR_BAD_URI},
        {"?protocol=iso9141&session=03&profile=uds-generic", ECUIO_ERR_BAD_URI},
        {"?protocol=iso9141&filter=0x7E0", ECUIO_ERR_BAD_URI},
        {"?protocol=iso9141&profile=raw", ECUIO_ERR_NOT_IMPLEMENTED},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.query);
        Session s;
        EXPECT_EQ(s.create(uri(r.query)), r.want) << ecuio_last_error_detail();
    }
}

TEST_F(Elm327SessionTest, LegacyClearOfEveryModuleSendsOne04AfterOne010C)
{
    Session s{two_modules('4')};
    s.start();
    ecuio_channel_diagnostics_t d[2]{};
    ASSERT_TRUE(both_read(s, d));
    ASSERT_EQ(clear_both(s, d), ECUIO_OK) << ecuio_last_error_detail();
    for (uint32_t c = 0; c < 2; ++c) {
        ASSERT_TRUE(ended_on(s, c, &d[c], ECUIO_CLEAR_CLEARED, true))
            << c << " clear " << int{d[c].clear};
        EXPECT_EQ(d[c].lists[ECUIO_DIAG_STORED].held, 0u) << c << " read again";
    }
    const std::vector<std::string> t = typed_since_the_record();
    const auto four = std::find(t.begin(), t.end(), "04");
    ASSERT_NE(four, t.end());
    EXPECT_EQ(std::count(t.begin(), t.end(), "04"), 1) << "one 04 for the bus";
    EXPECT_EQ(std::count(t.begin(), four, "010C"), 1)
        << "the engine ask, once, between the request and the 04";
    EXPECT_EQ(std::count(four, t.end(), "010C"), 0)
        << "no poll types 01 0C, so the one before the 04 is the ask";
    EXPECT_EQ(fake_value(&fake_elm327::adapter::second04), 1u);
    EXPECT_EQ(fake_ecu::diagnostics().clears.load(), 1u);
    EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    fake_ecu::reset_diagnostics();
}

TEST_F(Elm327SessionTest, LegacyClearLeavingAModuleOutSendsNothing)
{
    Session s{two_modules('4')};
    s.start();
    ecuio_channel_diagnostics_t d[2]{};
    ASSERT_TRUE(both_read(s, d));
    EXPECT_EQ(ecuio_session_clear_diagnostics(s.s, 0, d[0].generation),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a clear on this bus reaches every module, and 0x7E9 "
                 "answered but is left out: nothing was sent; clear every "
                 "module that answered, each report read to the end");
    EXPECT_EQ(clear_both(s, d, 7), ECUIO_ERR_REPORT_CHANGED)
        << "the second's report isn't the one saved";
    ASSERT_TRUE(asks_on(8));
    EXPECT_EQ(fake_value(&fake_elm327::adapter::service04), 0u);
    EXPECT_EQ(fake_ecu::diagnostics().clears.load(), 0u);
    EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    fake_ecu::reset_diagnostics();
}

TEST_F(Elm327SessionTest, LegacyClearSettlesEachModuleOnItsOwnAnswer)
{
    struct Row {
        char second_04;
        uint8_t second;
        bool read;
    };
    const Row rows[] = {{'F', ECUIO_CLEAR_REFUSED, false},
                        {'s', ECUIO_CLEAR_UNANSWERED, true}};
    for (const Row& r : rows) {
        SCOPED_TRACE(r.second_04);
        Session s{two_modules(r.second_04)};
        s.start();
        ecuio_channel_diagnostics_t d[2]{};
        ASSERT_TRUE(both_read(s, d));
        ASSERT_EQ(clear_both(s, d), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_TRUE(ended_on(s, 0, &d[0], ECUIO_CLEAR_CLEARED, true))
            << "clear " << int{d[0].clear};
        ASSERT_TRUE(ended_on(s, 1, &d[1], r.second, r.read))
            << "clear " << int{d[1].clear};
        EXPECT_EQ(d[1].clear_nrc, r.read ? 0u : 0x22u);
        ASSERT_TRUE(asks_on(8));
        EXPECT_EQ(fake_value(&fake_elm327::adapter::service04), 1u)
            << "no second 04";
        EXPECT_EQ(fake_value(&fake_elm327::adapter::second04), 1u);
        EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    }
    fake_ecu::reset_diagnostics();
}

TEST_F(Elm327SessionTest, LegacyClearEndsUnsentWhenAModuleFirstAnswersTheAsk)
{
    const LogDir logs("elm327-legacy-late-module");
    {
        Session s{two_modules('4', 0x010C)};
        s.start();
        ecuio_channel_diagnostics_t d{};
        ASSERT_TRUE(s.diagnosed(0, &d, 15000));
        fake_elm327::with([](fake_elm327::adapter& a) { a.commands = 0; });
        ASSERT_EQ(ecuio_session_clear_diagnostics(s.s, 0, d.generation),
                  ECUIO_OK)
            << "0x7E9 hasn't answered yet";
        ASSERT_TRUE(ended_on(s, 0, &d, ECUIO_CLEAR_REPORT_CHANGED, false))
            << "clear " << int{d.clear};
        ASSERT_TRUE(asks_on(8));
        EXPECT_EQ(fake_count("010C"), 1u) << "0x7E9 first answered it";
        EXPECT_EQ(fake_value(&fake_elm327::adapter::service04), 0u);
        EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    }
    const std::string log = logs.only_log();
    EXPECT_NE(log.find("04 not sent: a module that answered on this bus "
                       "isn't a target with its report read"),
              std::string::npos)
        << log;
    fake_ecu::reset_diagnostics();
}
