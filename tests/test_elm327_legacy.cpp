#include "elm327_legacy.h"
#include "test_elm327_support.h"

#include <algorithm>
#include <cstring>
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

TEST(Elm327LegacyTest, CodeAndInformationLinesJoinIntoTheCanForm)
{
    elm327_legacy_join j;
    const char* const lines[] = {
        "48 6B 10 43 01 33 01 71 04 20 D0",
        "48 6B 10 43 03 00 00 00 00 00 09",
    };
    for (const char* line : lines) {
        elm327_legacy_line l;
        ASSERT_EQ(classify(line, '3', &l), elm327_line::frame) << line;
        ASSERT_TRUE(elm327_legacy_joins(l.data, l.len));
        ASSERT_TRUE(elm327_join_take(j, l));
    }
    std::vector<std::string> out;
    elm327_join_flush(j, [&](uint8_t source, const uint8_t* m, size_t n) {
        EXPECT_EQ(source, 0x10);
        out.push_back(hex_of(m, n));
    });
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0], "43 04 01 33 01 71 04 20 03 00");

    const char vin[] = "FAKEJ2534VIN00001";
    uint8_t padded[20] = {};
    memcpy(padded + 3, vin, 17);
    for (uint8_t seq = 5; seq >= 1; --seq) {
        elm327_legacy_line l;
        l.source = 0x10;
        l.len = 7;
        l.data[0] = 0x49;
        l.data[1] = 0x02;
        l.data[2] = seq;
        memcpy(l.data + 3, padded + (seq - 1) * 4, 4);
        ASSERT_TRUE(elm327_join_take(j, l));
    }
    std::vector<uint8_t> got;
    elm327_join_flush(
        j, [&](uint8_t, const uint8_t* m, size_t n) { got.assign(m, m + n); });
    ASSERT_EQ(got.size(), 23u);
    EXPECT_EQ(hex_of(got.data(), 3), "49 02 01");
    EXPECT_EQ(std::string(got.begin() + 6, got.end()), vin);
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
    ASSERT_EQ(s.create(uri("?protocol=iso9141&probe=0")), ECUIO_OK)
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
    EXPECT_STREQ(id.list[0].text, "FAKEJ2534VIN00001");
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
    ASSERT_EQ(ecuio_session_clear_diagnostics_with(
                  s.s, 0, d.generation,
                  ECUIO_CLEAR_ALLOW_RUNNING | ECUIO_CLEAR_ALLOW_MOVING),
              ECUIO_OK);
    ASSERT_TRUE(wait_for(
        [&] {
            return ecuio_session_get_channel_diagnostics(s.s, 0, &d) ==
                       ECUIO_OK &&
                   d.clear != ECUIO_CLEAR_NONE &&
                   (d.flags & ECUIO_DIAG_CLEARING) == 0;
        },
        15000));
    EXPECT_NE(d.clear, ECUIO_CLEAR_CLEARED);
    EXPECT_EQ(fake_count("04"), 0u) << "a legacy bus is read only";
    EXPECT_EQ(fake_ecu::diagnostics().clears.load(), 0u);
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
