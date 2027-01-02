#include "test_obd2_support.h"
#include "../../test_paths.h"

#include <algorithm>
#include <cmath>

namespace {

std::vector<uint8_t> did_ask(const ecuio_signal_set_t& set, uint32_t rx,
                             std::initializer_list<uint8_t> req,
                             const std::vector<double>& values,
                             bool functional = false)
{
    const std::vector<uint8_t> q(req);
    uint8_t out[ECUIO_SIM_REPLY_MAX];
    const uint32_t n = ecuio_sim_did_answer(
        set, rx, q.data(), static_cast<uint32_t>(q.size()), functional,
        [&values](uint32_t i) { return values[i]; }, out, sizeof out);
    return std::vector<uint8_t>(out, out + n);
}
} // namespace

TEST(SimDidsTest, EachFieldDecodesToTheValueItWasGiven)
{
    const std::vector<ecuio_signal_def_t> defs = {
        did_def(1, 0x7E9, 0x1234, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 3, 0,
                16, 1.0, -40.0, "Fluid"),
        did_def(2, 0x7E9, 0x1234, ECUIO_VALUE_INT, ECUIO_BYTE_ORDER_LE, 5, 4,
                12, 0.5, 0.0, "Torque"),
        did_def(3, 0x7E9, 0x1234, ECUIO_VALUE_FLOAT, ECUIO_BYTE_ORDER_BE, 7, 0,
                32, 1.0, 0.0, "Ratio"),
        did_def(4, 0x7E9, 0x1234, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 5, 0,
                1, 1.0, 0.0, "Lockup"),
        did_def(5, 0x7E9, 0x1235, ECUIO_VALUE_TEXT, ECUIO_BYTE_ORDER_LE, 3, 0,
                0, 1.0, 0.0, "TCM-Sim"),
    };
    const std::vector<ecuio_channel_decl_t> channels = {
        {0x7E9, 0x7E1, 0, 0, {}}};
    const ecuio_signal_set_t set = set_of(defs, channels);
    ASSERT_EQ(ecuio_validate_signal_set(&set, nullptr), 0)
        << "defs a session would take";
    const std::vector<double> values = {90.0, -100.5, 1.25, 1.0, 0.0};
    const std::vector<uint8_t> r =
        did_ask(set, 0x7E9, {0x22, 0x12, 0x34}, values);
    ASSERT_EQ(r.size(), 11u)
        << "62 12 34, then the fields to the binary32's end";
    EXPECT_EQ(r[0], 0x62);
    EXPECT_EQ(r[3], 0x00);
    EXPECT_EQ(r[4], 0x82) << "90 + 40 = 130, big-endian";
    for (size_t i = 0; i < 4; ++i) {
        double v = -1.0;
        ASSERT_EQ(ecuio_decode_signal(&defs[i], r.data(),
                                      static_cast<uint16_t>(r.size()), &v),
                  ECUIO_DECODE_OK)
            << defs[i].name;
        EXPECT_EQ(v, values[i]) << defs[i].name;
    }
    const std::vector<uint8_t> t =
        did_ask(set, 0x7E9, {0x22, 0x12, 0x35}, values);
    char text[ECUIO_DECODE_TEXT_MAX] = {};
    ASSERT_EQ(ecuio_decode_text(&defs[4], t.data(),
                                static_cast<uint16_t>(t.size()), text,
                                sizeof text),
              ECUIO_DECODE_OK);
    EXPECT_STREQ(text, "TCM-Sim");
}

TEST(SimDidsTest, AFieldsRangeIsWhatItAnswers)
{
    uint64_t raw = 0;
    const ecuio_signal_def_t u8 =
        did_def(1, 0x7E8, 1, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 3, 0, 8,
                1.0, -40.0, "u8");
    EXPECT_TRUE(ecuio_sim_raw_for(u8, -40.0, &raw));
    EXPECT_EQ(raw, 0u);
    EXPECT_TRUE(ecuio_sim_raw_for(u8, 215.0, &raw));
    EXPECT_EQ(raw, 255u);
    EXPECT_FALSE(ecuio_sim_raw_for(u8, 216.0, &raw));
    EXPECT_FALSE(ecuio_sim_raw_for(u8, -41.0, &raw));
    const ecuio_signal_def_t s8 =
        did_def(2, 0x7E8, 1, ECUIO_VALUE_INT, ECUIO_BYTE_ORDER_BE, 3, 0, 8, 1.0,
                0.0, "s8");
    EXPECT_TRUE(ecuio_sim_raw_for(s8, -128.0, &raw));
    EXPECT_EQ(raw, 0x80u);
    EXPECT_TRUE(ecuio_sim_raw_for(s8, 127.0, &raw));
    EXPECT_FALSE(ecuio_sim_raw_for(s8, 128.0, &raw));
    EXPECT_FALSE(ecuio_sim_raw_for(s8, -129.0, &raw));
    const ecuio_signal_def_t tenth =
        did_def(3, 0x7E8, 1, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 3, 0, 16,
                0.1, 0.0, "tenth");
    EXPECT_TRUE(ecuio_sim_raw_for(tenth, 1.04, &raw));
    EXPECT_EQ(raw, 10u) << "the nearest step";
    EXPECT_FALSE(ecuio_sim_raw_for(tenth, std::nan(""), &raw));
    const ecuio_signal_def_t text =
        did_def(4, 0x7E8, 1, ECUIO_VALUE_TEXT, ECUIO_BYTE_ORDER_LE, 3, 0, 0,
                1.0, 0.0, "text");
    EXPECT_FALSE(ecuio_sim_raw_for(text, 0.0, &raw));
    const ecuio_signal_def_t flat =
        did_def(5, 0x7E8, 1, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 3, 0, 8,
                0.0, 7.0, "flat");
    EXPECT_TRUE(ecuio_sim_raw_for(flat, 7.0, &raw));
    EXPECT_FALSE(ecuio_sim_raw_for(flat, 8.0, &raw));
}

TEST(SimDidsTest, AWideFieldAndABitRunDecodeBackWithinHalfAStep)
{
    struct Row {
        const char* why;
        uint8_t kind;
        uint8_t order;
        uint8_t bit_offset;
        uint8_t bits;
        double scale;
        double value;
        uint32_t end;
    };
    const Row rows[] = {
        {"uint 40", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 3, 40, 0.5,
         123456789012.0, 3 + 6},
        {"uint 48 BE", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 0, 48, 0.001,
         281474976710.655, 3 + 6},
        {"uint 53 LE", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_LE, 0, 53, 1.0,
         9007199254740991.0, 3 + 7},
        {"uint 64", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 0, 64, 1.0,
         1.8446744073709550e19, 3 + 8},
        {"int 64", ECUIO_VALUE_INT, ECUIO_BYTE_ORDER_LE, 0, 64, 1.0,
         -4611686018427387904.0, 3 + 8},
        {"int 40", ECUIO_VALUE_INT, ECUIO_BYTE_ORDER_LE, 5, 40, 1.0,
         -549755813888.0, 3 + 6},
        {"run of 12 from bit 3", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 3,
         12, 1.0, 2748.0, 3 + 2},
        {"run of 12 from bit 0", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 0,
         12, 0.5, 1500.5, 3 + 3},
        {"signed run", ECUIO_VALUE_INT, ECUIO_BYTE_ORDER_BE_BITS, 5, 10, 1.0,
         -300.0, 3 + 2},
        {"run of 40", ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 6, 40, 1.0,
         1099511627775.0, 3 + 6},
    };
    for (const Row& r : rows) {
        SCOPED_TRACE(r.why);
        const ecuio_signal_def_t d =
            did_def(1, 0x7E8, 0x1234, r.kind, r.order, 3, r.bit_offset, r.bits,
                    r.scale, 0.0, "wide");
        ASSERT_EQ(ecuio_validate_signal(&d), ECUIO_VALIDATE_OK);
        EXPECT_EQ(ecuio_sim_field_end(d), r.end);
        const std::vector<ecuio_signal_def_t> defs = {d};
        const ecuio_signal_set_t set = set_of(defs);
        const std::vector<uint8_t> reply =
            did_ask(set, 0x7E8, {0x22, 0x12, 0x34}, {r.value});
        ASSERT_EQ(reply.size(), size_t{r.end});
        double back = 0.0;
        ASSERT_EQ(ecuio_decode_signal(&d, reply.data(),
                                      static_cast<uint16_t>(reply.size()),
                                      &back),
                  ECUIO_DECODE_OK);
        const double step = std::fabs(r.scale);
        const double rounding = std::ldexp(std::fabs(r.value), -52);
        EXPECT_LE(std::fabs(back - r.value), std::max(step / 2, rounding));
    }
}

TEST(SimDidsTest, AWideFieldsRangeStopsBeforeThePowerOfTwo)
{
    uint64_t raw = 0;
    const ecuio_signal_def_t u64 =
        did_def(1, 0x7E8, 1, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 3, 0, 64,
                1.0, 0.0, "u64");
    EXPECT_TRUE(ecuio_sim_raw_for(u64, 0.0, &raw));
    EXPECT_EQ(raw, 0u);
    EXPECT_TRUE(ecuio_sim_raw_for(u64, 9007199254740992.0, &raw));
    EXPECT_EQ(raw, 9007199254740992ull);
    EXPECT_FALSE(ecuio_sim_raw_for(u64, 18446744073709551616.0, &raw))
        << "2^64 is no 64-bit raw, and its cast has no defined result";
    EXPECT_FALSE(ecuio_sim_raw_for(u64, -1.0, &raw));
    const ecuio_signal_def_t s64 =
        did_def(2, 0x7E8, 1, ECUIO_VALUE_INT, ECUIO_BYTE_ORDER_BE, 3, 0, 64,
                1.0, 0.0, "s64");
    EXPECT_TRUE(ecuio_sim_raw_for(s64, -9223372036854775808.0, &raw));
    EXPECT_EQ(raw, 0x8000000000000000ull);
    EXPECT_FALSE(ecuio_sim_raw_for(s64, 9223372036854775808.0, &raw))
        << "2^63 is past the signed top";
    EXPECT_FALSE(ecuio_sim_raw_for(s64, -9223372036854777856.0, &raw));
    const ecuio_signal_def_t e33 =
        did_def(3, 0x7E8, 1, ECUIO_VALUE_ENUM, ECUIO_BYTE_ORDER_LE, 3, 0, 33,
                1.0, 0.0, "e33");
    EXPECT_FALSE(ecuio_sim_raw_for(e33, 1.0, &raw)) << "an enum stops at 32";
    const ecuio_signal_def_t run =
        did_def(4, 0x7E8, 1, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE_BITS, 3, 3,
                12, 1.0, 0.0, "run");
    EXPECT_TRUE(ecuio_sim_raw_for(run, 4095.0, &raw));
    EXPECT_EQ(raw, 4095u);
    EXPECT_FALSE(ecuio_sim_raw_for(run, 4096.0, &raw));
}

TEST(SimDidsTest, WhatTheSetDoesntReadIsRefused)
{
    const std::vector<ecuio_signal_def_t> defs = {
        did_def(1, 0x7E9, 0x1234, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 3, 0,
                8, 1.0, 0.0, "a"),
        did_def(2, 0x7EA, 0x5678, ECUIO_VALUE_UINT, ECUIO_BYTE_ORDER_BE, 3, 0,
                8, 1.0, 0.0, "b"),
    };
    const ecuio_signal_set_t set = set_of(defs);
    const std::vector<double> values = {7.0, 9.0};
    const std::vector<uint8_t> no = {0x7F, 0x22, 0x31};
    EXPECT_EQ(did_ask(set, 0x7E9, {0x22, 0x12, 0x34}, values),
              (std::vector<uint8_t>{0x62, 0x12, 0x34, 0x07}));
    EXPECT_EQ(did_ask(set, 0x7E9, {0x22, 0xF1, 0x90}, values), no);
    EXPECT_EQ(did_ask(set, 0x7E9, {0x22, 0x56, 0x78}, values), no)
        << "0x7EA's DID";
    EXPECT_EQ(did_ask(set, 0x7EA, {0x22, 0x56, 0x78}, values),
              (std::vector<uint8_t>{0x62, 0x56, 0x78, 0x09}));
    EXPECT_EQ(did_ask(set, 0x7E9, {0x22, 0x12, 0x34, 0x56, 0x78}, values), no);
    EXPECT_EQ(did_ask(set, 0x7E9, {0x01, 0x0C}, values),
              (std::vector<uint8_t>{0x7F, 0x01, 0x11}));
    EXPECT_TRUE(did_ask(set, 0x7E9, {0x22, 0xF1, 0x90}, values, true).empty());
    EXPECT_TRUE(did_ask(set, 0x7E9, {0x01, 0x0C}, values, true).empty());
    EXPECT_EQ(did_ask(set, 0x7E9, {0x22, 0x12, 0x34}, values, true).size(), 4u);
    EXPECT_TRUE(did_ask(set, 0x7E9, {}, values).empty());
}

TEST(SimDidsTest, TheModulesAreTheSetsChannels)
{
    ecuio_sim_module_plan plan;
    char why[256] = {};
    const ecuio_signal_set_t none = set_of({});
    ASSERT_TRUE(ecuio_sim_plan_modules(none, &plan, why, sizeof why));
    EXPECT_TRUE(plan.engine);
    EXPECT_EQ(plan.count, 0u);
    const std::vector<ecuio_channel_decl_t> two = {{0x7E8, 0x7E0, 0, 0, {}},
                                                   {0x7EA, 0x7E2, 0, 0, {}}};
    ASSERT_TRUE(
        ecuio_sim_plan_modules(set_of({}, two), &plan, why, sizeof why));
    EXPECT_TRUE(plan.engine);
    ASSERT_EQ(plan.count, 1u);
    EXPECT_EQ(plan.tx[0], 0x7E2u);
    EXPECT_EQ(plan.rx[0], 0x7EAu);
    const std::vector<ecuio_channel_decl_t> module = {{0x7E9, 0x7E1, 0, 0, {}}};
    ASSERT_TRUE(
        ecuio_sim_plan_modules(set_of({}, module), &plan, why, sizeof why));
    EXPECT_FALSE(plan.engine) << "the engine ECU answers no DID of the set";
    for (const std::vector<ecuio_channel_decl_t>& bad :
         {std::vector<ecuio_channel_decl_t>{{0x18DAF110, 0x18DA10F1, 0, 0, {}}},
          std::vector<ecuio_channel_decl_t>{{0x7E9, 0x7DF, 0, 0, {}}},
          std::vector<ecuio_channel_decl_t>{{0x7EA, 0x7E0, 0, 0, {}}},
          std::vector<ecuio_channel_decl_t>{{0x7E8, 0x7E2, 0, 0, {}}}}) {
        why[0] = '\0';
        EXPECT_FALSE(
            ecuio_sim_plan_modules(set_of({}, bad), &plan, why, sizeof why))
            << std::hex << bad[0].rx_id;
        EXPECT_NE(std::strstr(why, "channel 0"), nullptr) << why;
    }
}

TEST(SimDidsTest, TheUrisProfile)
{
    ecuio_sim_config c;
    char why[256] = {};
    ASSERT_EQ(ecuio_sim_parse_uri("mock://sim?profile=user.daily-extras_2", &c,
                                  why, sizeof why),
              ecuio_sim_uri_result::ok)
        << why;
    EXPECT_EQ(std::string(c.profile, c.profile_len), "user.daily-extras_2");
    ASSERT_EQ(ecuio_sim_parse_uri("mock://sim", &c, why, sizeof why),
              ecuio_sim_uri_result::ok);
    EXPECT_EQ(c.profile_len, 0u);
#ifdef _WIN32
    const std::string replay = "replay://C:/recordings/run?profile=obd2";
#else
    const std::string replay = "replay:///recordings/run?profile=obd2";
#endif
    for (const std::string& bad :
         {std::string("mock://sim?profile="),
          std::string("mock://sim?profile=Obd2"),
          std::string("mock://sim?profile=") + std::string(64, 'a'),
          std::string("mock://sim?profile=obd2&modules=2"), replay}) {
        why[0] = '\0';
        EXPECT_EQ(ecuio_sim_parse_uri(bad.c_str(), &c, why, sizeof why),
                  ecuio_sim_uri_result::bad)
            << bad;
        EXPECT_NE(why[0], '\0') << bad;
    }
}

namespace {

void take(ecuio_sim_recording& r, int64_t at_us,
          std::initializer_list<uint8_t> data, uint32_t id = 0x7E8,
          uint32_t flags = 0)
{
    std::unique_ptr<ecuio_frame_t> f(new ecuio_frame_t());
    f->arbitration_id = id;
    f->flags = flags;
    f->data_length = static_cast<uint16_t>(data.size());
    std::copy(data.begin(), data.end(), f->data);
    ecuio_sim_recording_take(r, at_us, *f);
}

std::vector<uint8_t> rask(const ecuio_sim_recording& r, int64_t now_us,
                          std::initializer_list<uint8_t> req,
                          const char* vin = nullptr)
{
    const std::vector<uint8_t> q(req);
    std::vector<uint8_t> out(ECUIO_SIM_RECORDING_REPLY_MAX);
    const uint32_t n = ecuio_sim_recording_answer(
        r, now_us, q.data(), static_cast<uint32_t>(q.size()), vin, out.data());
    out.resize(n);
    return out;
}

struct ScratchCsv {
    std::string path;
    explicit ScratchCsv(const char* name, const std::string& text)
    {
        const char* dir = std::getenv("TEMP");
        if (dir == nullptr) {
            dir = std::getenv("TMPDIR");
        }
        path = std::string(dir != nullptr ? dir : "/tmp") + "/" +
               temp_name(std::string("ecuio-") + name) + ".csv";
        FILE* f = std::fopen(path.c_str(), "wb");
        EXPECT_NE(f, nullptr) << path;
        if (f != nullptr) {
            std::fwrite(text.data(), 1, text.size(), f);
            std::fclose(f);
        }
    }
    ~ScratchCsv() { std::remove(path.c_str()); }
};
} // namespace

TEST(SimRecordingTest, KeepsEachReplyUnderTheRequestItAnswers)
{
    ecuio_sim_recording r;
    take(r, 0, {0x41, 0x0C, 0x1A, 0xF8});
    take(r, 0, {0x42, 0x0C, 0x00, 0x2E, 0xE0});
    take(r, 0, {0x43, 0x01, 0x03, 0x01});
    take(r, 0, {0x47, 0x00});
    take(r, 0, {0x4A, 0x00});
    take(r, 0, {0x49, 0x0A, 0x01, 'E', 'C', 'M'});
    take(r, 0, {0x62, 0x1E, 0x05, 0x55});
    take(r, 0, {0x7F, 0x22, 0x31});
    take(r, 0, {0x44});
    take(r, 0, {0x41, 0x0D, 0x32}, 0x7E9);
    take(r, 0, {0x41, 0x05, 0x7B}, 0x7E8, ECUIO_FRAME_FLAG_ERROR);
    take(r, 0, {0x41, 0x0F, 0x50}, 0x7E8, ECUIO_FRAME_FLAG_EXTENDED);
    take(r, 0, {0x41, 0x10, 0x01}, 0x7E8, ECUIO_FRAME_FLAG_TRUNCATED);
    EXPECT_EQ(r.replies.size(), 7u);
    EXPECT_EQ(rask(r, 0, {0x01, 0x0C}), (Bytes{0x41, 0x0C, 0x1A, 0xF8}));
    EXPECT_EQ(rask(r, 0, {0x02, 0x0C, 0x00}),
              (Bytes{0x42, 0x0C, 0x00, 0x2E, 0xE0}));
    EXPECT_EQ(rask(r, 0, {0x03}), (Bytes{0x43, 0x01, 0x03, 0x01}));
    EXPECT_EQ(rask(r, 0, {0x07}), (Bytes{0x47, 0x00}));
    EXPECT_EQ(rask(r, 0, {0x0A}), (Bytes{0x4A, 0x00}));
    EXPECT_EQ(rask(r, 0, {0x09, 0x0A}),
              (Bytes{0x49, 0x0A, 0x01, 'E', 'C', 'M'}));
    EXPECT_EQ(rask(r, 0, {0x22, 0x1E, 0x05}), (Bytes{0x62, 0x1E, 0x05, 0x55}));
    for (uint8_t pid : std::initializer_list<uint8_t>{0x0D, 0x05, 0x0F, 0x10}) {
        EXPECT_EQ(rask(r, 0, {0x01, pid}), (Bytes{0x7F, 0x01, 0x12}))
            << "not kept: " << int(pid);
    }
}

TEST(SimRecordingTest, PacksAreSplitAndPutTogether)
{
    ecuio_sim_recording r;
    take(r, 0, {0x41, 0x0C, 0x1A, 0xF8, 0x0D, 0x32, 0x05, 0x7B});
    take(r, 2 * kSecond, {0x41, 0x0D, 0x40});
    EXPECT_EQ(rask(r, 0, {0x01, 0x0D}), (Bytes{0x41, 0x0D, 0x32}));
    EXPECT_EQ(rask(r, 0, {0x01, 0x05}), (Bytes{0x41, 0x05, 0x7B}));
    EXPECT_EQ(rask(r, 3 * kSecond, {0x01, 0x05, 0x0D, 0x0C}),
              (Bytes{0x41, 0x05, 0x7B, 0x0D, 0x40, 0x0C, 0x1A, 0xF8}))
        << "in the order asked, each PID's newest";
    EXPECT_EQ(rask(r, 0, {0x01, 0x0C, 0x11}), (Bytes{0x41, 0x0C, 0x1A, 0xF8}))
        << "a PID it doesn't hold left out";
    EXPECT_TRUE(rask(r, 0, {0x01, 0x11, 0x0F}).empty()) << "none: silence";
    {
        ecuio_sim_recording r;
        take(r, 1 * kSecond, {0x41, 0x0D, 10});
        take(r, 3 * kSecond, {0x41, 0x0D, 30});
        take(r, 5 * kSecond, {0x41, 0x0D, 50});
        EXPECT_EQ(r.span_us, 5 * kSecond);
        const auto speed = [&](int64_t at) {
            return rask(r, at, {0x01, 0x0D})[2];
        };
        EXPECT_EQ(speed(0), 10);
        EXPECT_EQ(speed(2 * kSecond), 10);
        EXPECT_EQ(speed(3 * kSecond), 30);
        EXPECT_EQ(speed(5 * kSecond - 1), 30);
        EXPECT_EQ(speed(5 * kSecond), 50);
        EXPECT_EQ(speed(60 * kSecond), 50) << "held after the end";
        r.loop = true;
        EXPECT_EQ(speed(6 * kSecond), 10) << "6 s is 1 s into the second lap";
        EXPECT_EQ(speed(8 * kSecond), 30);
        EXPECT_EQ(speed(14 * kSecond), 30);
    }
}

TEST(SimRecordingTest, TheBitmapsAreTheCarsOrWorkedOut)
{
    ecuio_sim_recording car;
    take(car, 0, {0x41, 0x00, 0xBE, 0x3E, 0xB8, 0x11});
    take(car, 0, {0x41, 0x0C, 0x1A, 0xF8});
    take(car, 0, {0x41, 0x2F, 0x80});
    EXPECT_TRUE(car.bitmaps);
    EXPECT_EQ(rask(car, 0, {0x01, 0x00}),
              (Bytes{0x41, 0x00, 0xBE, 0x3E, 0xB8, 0x11}));
    EXPECT_EQ(rask(car, 0, {0x01, 0x20}), (Bytes{0x7F, 0x01, 0x12}))
        << "the car's chain, not one worked out";

    ecuio_sim_recording none;
    for (uint8_t pid :
         std::initializer_list<uint8_t>{0x05, 0x0C, 0x0D, 0x2F, 0x42}) {
        take(none, 0, {0x41, pid, 0x00, 0x00});
    }
    EXPECT_FALSE(none.bitmaps);
    EXPECT_EQ(rask(none, 0, {0x01, 0x00}),
              (Bytes{0x41, 0x00, 0x08, 0x18, 0x00, 0x01}));
    EXPECT_EQ(rask(none, 0, {0x01, 0x20}),
              (Bytes{0x41, 0x20, 0x00, 0x02, 0x00, 0x01}));
    EXPECT_EQ(rask(none, 0, {0x01, 0x40}),
              (Bytes{0x41, 0x40, 0x40, 0x00, 0x00, 0x00}));
    EXPECT_EQ(rask(none, 0, {0x01, 0x60}), (Bytes{0x7F, 0x01, 0x12}))
        << "nothing past 0x40";
}

TEST(SimRecordingTest, TheEcuAnswersFromItsRecording)
{
    ecuio_sim_recording r;
    take(r, 0, {0x41, 0x0D, 10});
    take(r, 3 * kSecond, {0x41, 0x0D, 30});
    ecuio_sim_ecu e;
    e.recording = &r;
    EXPECT_EQ(ask(e, {0x01, 0x0D}), (Bytes{0x41, 0x0D, 10}));
    for (int i = 0; i < 60; ++i) {
        ecuio_sim_tick(e);
    }
    EXPECT_EQ(e.time_us, 3 * kSecond);
    EXPECT_EQ(ask(e, {0x01, 0x0D}), (Bytes{0x41, 0x0D, 30}));
    EXPECT_EQ(ask(e, {0x01, 0x05}), (Bytes{0x7F, 0x01, 0x12}));
    EXPECT_TRUE(ask(e, {0x01, 0x05}, true).empty()) << "functional: silence";
    EXPECT_EQ(ask(e, {0x09, 0x02}), (Bytes{0x7F, 0x09, 0x12}));
    std::memcpy(e.config.vin, "1FAFAKE10M0000001", 18);
    e.config.vin_given = true;
    EXPECT_EQ(ask(e, {0x09, 0x02}).size(), 20u);
    EXPECT_EQ(ask(e, {0x04}), (Bytes{0x7F, 0x04, 0x22})) << "never clears";
    {
        ecuio_sim_recording r;
        take(r, 0, {0x49, 0x02, 0x01, 'Z', 'Z', 'Z', 'F', 'A', 'K', 'E',
                    '1',  '1',  'M',  '0', '0', '0', '0', '0', '0', '1'});
        take(r, 0, {0x41, 0x0C, 0x1A, 0xF8});
        EXPECT_EQ(rask(r, 0, {0x09, 0x02})[3], 'Z') << "the recording's";
        const Bytes given = rask(r, 0, {0x09, 0x02}, "1FAFAKE10M0000001");
        ASSERT_EQ(given.size(), 20u);
        EXPECT_EQ(std::string(given.begin() + 3, given.end()),
                  "1FAFAKE10M0000001");
        EXPECT_EQ(rask(r, 0, {0x09, 0x04}), (Bytes{0x7F, 0x09, 0x12}));
        EXPECT_EQ(rask(r, 0, {0x01, 0x05}), (Bytes{0x7F, 0x01, 0x12}));
        EXPECT_EQ(rask(r, 0, {0x03}), (Bytes{0x7F, 0x03, 0x12}));
        EXPECT_EQ(rask(r, 0, {0x02, 0x0C, 0x00}), (Bytes{0x7F, 0x02, 0x12}));
        EXPECT_EQ(rask(r, 0, {0x22, 0xF1, 0x90}), (Bytes{0x7F, 0x22, 0x31}));
        EXPECT_EQ(rask(r, 0, {0x22, 0xF1, 0x90, 0xF1, 0x8C}),
                  (Bytes{0x7F, 0x22, 0x13}));
        EXPECT_EQ(rask(r, 0, {0x04}), (Bytes{0x7F, 0x04, 0x22}));
        EXPECT_EQ(rask(r, 0, {0x10, 0x03}), (Bytes{0x7F, 0x10, 0x11}));
    }
}

TEST(SimRecordingTest, AStretchAnswersFromItsOwnRows)
{
    ScratchCsv csv("sim-stretch", "host_us,timestamp_us,id,flags,data\n"
                                  "0,500,0x7E8,0x0,41 0D 0A\n"
                                  "1000000,1000500,0x7E8,0x0,41 0D 14\n"
                                  "2000000,1500500,0x7E8,0x0,41 0D 1E\n"
                                  "3000000,2000500,0x7E9,0x0,41 0D 28\n"
                                  "4000000,2500500,0x7E8,0x0,41 0D 32\n");
    ecuio_stretch::stretch s;
    s.from_us = 900000;
    s.to_us = 2000000;
    ecuio_sim_recording r;
    ASSERT_EQ(ecuio_sim_load_recording(csv.path, &r, s), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(rask(r, 0, {0x01, 0x0D}), (Bytes{0x41, 0x0D, 0x14}))
        << "the stretch's first row at 0";
    EXPECT_EQ(rask(r, 499999, {0x01, 0x0D}), (Bytes{0x41, 0x0D, 0x14}));
    EXPECT_EQ(rask(r, 500000, {0x01, 0x0D}), (Bytes{0x41, 0x0D, 0x1E}))
        << "its next by the session time between them";
    EXPECT_EQ(r.span_us, 500000);
    EXPECT_EQ(rask(r, 10 * kSecond, {0x01, 0x0D}), (Bytes{0x41, 0x0D, 0x1E}))
        << "held past its end: row 5 isn't in it";

    s.from_us = 2500000;
    s.to_us = 3500000;
    EXPECT_EQ(ecuio_sim_load_recording(csv.path, &r, s), ECUIO_ERR_LOAD_FAILED)
        << "0x7E9's row alone";
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the stretch holds no reply from the engine ECU (0x7E8) to "
                 "answer with");
    s.from_us = 5000000;
    s.to_us = ecuio_stretch::kOpen;
    EXPECT_EQ(ecuio_sim_load_recording(csv.path, &r, s), ECUIO_ERR_LOAD_FAILED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the recording holds no frames from 5 s on: its frames run "
                 "from 0 s to 4 s");
}

TEST(SimRecordingTest, TheLoaderRefusesAndLeavesATornLastRowOut)
{
    {
        ScratchCsv torn("sim-torn", "host_us,timestamp_us,id,flags,data\n"
                                    "1,1,0x7E8,0x0,41 0C 1A F8\n"
                                    "2,2,0x7E8,0x0,41 0D 20");
        ecuio_sim_recording t;
        ASSERT_EQ(ecuio_sim_load_recording(torn.path, &t), ECUIO_OK)
            << ecuio_last_error_detail();
        EXPECT_EQ(t.replies.size(), 1u) << "only 41 0C's reply";
    }
    const std::string header = "host_us,timestamp_us,id,flags,data\n";
    struct Case {
        const char* name;
        std::string text;
        const char* says;
    };
    const Case cases[] = {
        {"sim-not-frames", "time,value\n1,2\n", "header row"},
        {"sim-bad-row", header + "1,1,0x7E8,0x0,41 0C 1A F8\n2,2,7E8,0x0,41\n",
         "frames.csv line 3"},
        {"sim-no-ecu", header + "1,1,0x7E9,0x0,41 0C 1A F8\n",
         "no reply from the engine ECU"},
        {"sim-empty", "", "empty"},
    };
    for (const Case& c : cases) {
        ScratchCsv csv(c.name, c.text);
        ecuio_sim_recording r;
        EXPECT_EQ(ecuio_sim_load_recording(csv.path, &r), ECUIO_ERR_LOAD_FAILED)
            << c.name;
        const std::string detail = ecuio_last_error_detail();
        EXPECT_NE(detail.find(c.says), std::string::npos) << detail;
        EXPECT_EQ(detail.find("ecuio-"), std::string::npos) << detail;
    }
    ecuio_sim_recording r;
    EXPECT_EQ(ecuio_sim_load_recording(std::string(ECUIO_REPLAY_FIXTURES) +
                                           "/no-such-recording",
                                       &r),
              ECUIO_ERR_LOAD_FAILED);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("couldn't open"),
              std::string::npos);
    ecuio_sim_recording capped;
    capped.bytes_max = 8;
    take(capped, 0, {0x41, 0x0D, 10});
    take(capped, 1, {0x41, 0x0C, 1, 2});
    EXPECT_FALSE(capped.full);
    take(capped, 2, {0x41, 0x05, 7});
    EXPECT_TRUE(capped.full);
    EXPECT_EQ(capped.bytes.size(), 7u);
    EXPECT_EQ(rask(capped, 0, {0x01, 0x0D}), (Bytes{0x41, 0x0D, 10}));
    EXPECT_EQ(rask(capped, 0, {0x01, 0x05}), (Bytes{0x7F, 0x01, 0x12}));
}
