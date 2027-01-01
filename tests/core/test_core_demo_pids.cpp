
#include "case_rows.h"
#include "core_test_support.h"

#include <algorithm>
#include <set>
#include <string>

using namespace core_test;

TEST(CoreTest, TheMockDisclaimsNothingUnderAProfileWithNoPids)
{
    for (const char* uri :
         {"mock://demo", "mock://demo?profile=raw",
          "mock://demo?profile=uds-generic&did=1E1C,F190:text"}) {
        SCOPED_TRACE(uri);
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_channel_support_t s{};
        ASSERT_EQ(ecuio_session_get_channel_support(session, 0, &s), ECUIO_OK);
        EXPECT_EQ(s.generation, 0u);
        EXPECT_EQ(s.flags, 0u);
        EXPECT_EQ(s.requests, 0u);
        EXPECT_TRUE(unsupported_ids(session).empty());
        ecuio_session_destroy(session);
    }
}

TEST(CoreTest, AFuelTrimsSecondByteIsBankThreeOrFour)
{
    using Values = std::vector<std::pair<uint16_t, double>>;
    const auto sig = [](uint32_t pid, uint32_t field) {
        return static_cast<uint16_t>(ECUIO_OBD2_PID_SIG_ID(pid, field));
    };
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://p?profile=obd2&diagnose=0", &session),
              ECUIO_OK);
    ValuesCapture cap;
    ASSERT_EQ(ecuio_register_values_callback(session, values_capture_cb, &cap),
              ECUIO_OK);
    const auto reply = [&](std::initializer_list<uint8_t> bytes) {
        const ecuio_frame_t f = value_frame(ECUIO_OBD2_ECU_ARB_ID, bytes);
        ecuio_session_dispatch_callbacks(session, &f);
        return id_values(cap.batches.back());
    };

    EXPECT_EQ(reply({0x41, 0x06, 0x82, 0x7D}),
              (Values{{sig(0x06, 0), 1.5625}, {sig(0x06, 1), -2.34375}}));
    EXPECT_EQ(reply({0x41, 0x06, 0x82, 0x0C, 0x0D, 0x32}),
              (Values{{sig(0x06, 0), 1.5625},
                      {sig(0x06, 1), -90.625},
                      {ECUIO_OBD2_SIG_SPEED_ID, 50.0}}))
        << "a car seen answering both bytes keeps both in its pack";
    EXPECT_EQ(reply({0x41, 0x07, 0x7C, 0x83}),
              (Values{{sig(0x07, 0), -3.125}, {sig(0x07, 1), 2.34375}}));
    EXPECT_EQ(reply({0x41, 0x08, 0x81, 0x7B}),
              (Values{{sig(0x08, 0), 0.78125}, {sig(0x08, 1), -3.90625}}));
    EXPECT_EQ(reply({0x41, 0x09, 0x7E, 0x84}),
              (Values{{sig(0x09, 0), -1.5625}, {sig(0x09, 1), 3.125}}));

    EXPECT_EQ(reply({0x41, 0x06, 0x82}), (Values{{sig(0x06, 0), 1.5625}}))
        << "a car with two banks answers one byte";
    EXPECT_EQ(reply({0x41, 0x06, 0x82, 0x0D, 0x32}),
              (Values{{sig(0x06, 0), 1.5625}, {ECUIO_OBD2_SIG_SPEED_ID, 50.0}}))
        << "and its pack splits by the length it answered alone";
    EXPECT_EQ(unsplit(session), 0u);
    ecuio_session_destroy(session);
}

TEST(CoreTest, AStatusBitIsReadOnlyWhereItsSupportBitIsSet)
{
    using Values = std::vector<std::pair<uint16_t, double>>;
    const auto sig = [](uint32_t pid, uint32_t field) {
        return static_cast<uint16_t>(ECUIO_OBD2_PID_SIG_ID(pid, field));
    };
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://p?profile=obd2&diagnose=0", &session),
              ECUIO_OK);
    ValuesCapture cap;
    ASSERT_EQ(ecuio_register_values_callback(session, values_capture_cb, &cap),
              ECUIO_OK);
    const auto reply = [&](std::initializer_list<uint8_t> bytes) {
        const ecuio_frame_t f = value_frame(ECUIO_OBD2_ECU_ARB_ID, bytes);
        ecuio_session_dispatch_callbacks(session, &f);
        return id_values(cap.batches.back());
    };
    const auto absent = [&] {
        uint32_t n = 0;
        EXPECT_EQ(ecuio_session_get_absent_signals(session, nullptr, 0, &n),
                  ECUIO_OK);
        std::vector<uint16_t> ids(n);
        EXPECT_EQ(ecuio_session_get_absent_signals(session, ids.data(), n, &n),
                  ECUIO_OK);
        return ids;
    };

    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(reply({0x41, 0x65, 0x0B, 0x0E}),
                  (Values{{sig(0x65, 0), 0.0},
                          {sig(0x65, 1), 1.0},
                          {sig(0x65, 3), 1.0}}));
        const size_t before = cap.count();
        const ecuio_frame_t f = value_frame(
            ECUIO_OBD2_ECU_ARB_ID, {0x41, 0xA9, 0x00, 0x01, 0x00, 0x00});
        ecuio_session_dispatch_callbacks(session, &f);
        for (size_t b = before; b < cap.count(); ++b) {
            EXPECT_TRUE(cap.batches[b].values.empty());
        }
    }
    EXPECT_EQ(absent(), (std::vector<uint16_t>{sig(0x65, 2), sig(0x65, 4),
                                               sig(0xA9, 0)}))
        << "a bit never supported is hidden as a field never sent is";
    EXPECT_EQ(reply({0x41, 0x65, 0x04, 0x04}), (Values{{sig(0x65, 2), 1.0}}));
    EXPECT_EQ(reply({0x41, 0x65, 0x10, 0x5F}), (Values{{sig(0x65, 4), 5.0}}))
        << "the recommended gear is B's high four bits, where A's bit 4 is set";
    EXPECT_EQ(absent(), (std::vector<uint16_t>{sig(0xA9, 0)}));
    EXPECT_EQ(reply({0x41, 0x5F, 0x11}), (Values{{sig(0x5F, 0), 17.0}}));
    EXPECT_EQ(reply({0x41, 0xC8, 0x12}),
              (Values{{sig(0xC8, 0), 1.0},
                      {sig(0xC8, 1), 0.0},
                      {sig(0xC8, 2), 2.0}}));
    EXPECT_EQ(reply({0x41, 0xC8, 0xE1}),
              (Values{{sig(0xC8, 0), 2.0},
                      {sig(0xC8, 1), 0.0},
                      {sig(0xC8, 2), 1.0}}));
    EXPECT_EQ(reply({0x41, 0xA9, 0x01, 0x01, 0x00, 0x00}),
              (Values{{sig(0xA9, 0), 1.0}}));
    EXPECT_EQ(reply({0x41, 0xA9, 0x01, 0xFE, 0xFF, 0xFF}),
              (Values{{sig(0xA9, 0), 0.0}}))
        << "no other bit is read";

    EXPECT_EQ(reply({0x41, 0x5F, 0x10}), (Values{{sig(0x5F, 0), 16.0}}));
    EXPECT_EQ(reply({0x41, 0x7D, 0xFA}),
              (Values{{sig(0x7D, 0), 0.0},
                      {sig(0x7D, 1), 1.0},
                      {sig(0x7D, 2), 0.0},
                      {sig(0x7D, 3), 1.0}}));
    EXPECT_EQ(reply({0x41, 0x7E, 0x05}),
              (Values{{sig(0x7E, 0), 1.0},
                      {sig(0x7E, 1), 0.0},
                      {sig(0x7E, 2), 1.0},
                      {sig(0x7E, 3), 0.0}}));
    EXPECT_EQ(unsplit(session), 0u);
    ecuio_session_destroy(session);
}

TEST(CoreTest, AReadingJ1979MarksUnusedIsListedAbsent)
{
    using Values = std::vector<std::pair<uint16_t, double>>;
    const auto sig = [](uint32_t pid, uint32_t field) {
        return static_cast<uint16_t>(ECUIO_OBD2_PID_SIG_ID(pid, field));
    };
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://p?profile=obd2&diagnose=0", &session),
              ECUIO_OK);
    ValuesCapture cap;
    ASSERT_EQ(ecuio_register_values_callback(session, values_capture_cb, &cap),
              ECUIO_OK);
    const auto reply = [&](std::initializer_list<uint8_t> bytes) {
        const ecuio_frame_t f = value_frame(ECUIO_OBD2_ECU_ARB_ID, bytes);
        ecuio_session_dispatch_callbacks(session, &f);
        return id_values(cap.batches.back());
    };
    const auto absent = [&] {
        uint32_t n = 0;
        EXPECT_EQ(ecuio_session_get_absent_signals(session, nullptr, 0, &n),
                  ECUIO_OK);
        std::vector<uint16_t> ids(n);
        EXPECT_EQ(ecuio_session_get_absent_signals(session, ids.data(), n, &n),
                  ECUIO_OK);
        return ids;
    };

    EXPECT_EQ(reply({0x41, 0x06, 0x82, 0x0C, 0x1A, 0xF8}),
              (Values{{sig(0x06, 0), 1.5625}, {ECUIO_OBD2_SIG_RPM_ID, 1726.0}}))
        << "a one-byte trim splits from its pack with nothing learned";
    EXPECT_EQ(unsplit(session), 0u);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(reply({0x41, 0x14, 0x80, 0xFF}).size(), 1u);
        EXPECT_EQ(reply({0x41, 0x67, 0x01, 0x5A, 0x64}).size(), 1u);
        EXPECT_EQ(reply({0x41, 0x66, 0x02, 0x00, 0x10, 0x00, 0x20}).size(), 1u);
    }
    EXPECT_EQ(absent(), (std::vector<uint16_t>{sig(0x14, 1), sig(0x66, 0),
                                               sig(0x67, 1)}));
    EXPECT_EQ(reply({0x41, 0x14, 0x80, 0x80}).size(), 2u);
    EXPECT_EQ(absent(), (std::vector<uint16_t>{sig(0x66, 0), sig(0x67, 1)}))
        << "a trim read once is carried";
    ecuio_session_destroy(session);
}

TEST(CoreTest, AnotherDefOfAGatedPidsBytesDecodesWhateverTheSupportByteSays)
{
    using Values = std::vector<std::pair<uint16_t, double>>;
    const auto sig = [](uint32_t pid, uint32_t field) {
        return static_cast<uint16_t>(ECUIO_OBD2_PID_SIG_ID(pid, field));
    };
    const ecuio_signal_set_t* obd2 = ecuio_obd2_signal_set();
    static std::vector<ecuio_signal_def_t> defs;
    defs.clear();
    for (uint32_t i = 0; i < obd2->count; ++i) {
        const uint32_t key = obd2->defs[i].mux_key;
        if (key == 0x4165u || key == 0x4166u || key == 0x41A9u) {
            defs.push_back(obd2->defs[i]);
        }
    }
    ASSERT_EQ(defs.size(), 8u);
    const auto raw = [](uint16_t id, uint32_t pid, uint16_t start) {
        ecuio_signal_def_t d =
            value_def(id, ECUIO_VALUE_UINT, ECUIO_OBD2_ECU_ARB_ID);
        d.mux_length = 2;
        d.mux_key = 0x4100u | pid;
        d.start_byte = start;
        d.bit_length = 8;
        return d;
    };
    defs.push_back(raw(1, 0x65, 3));
    defs.push_back(raw(2, 0xA9, 3));
    for (uint16_t k = 0; k < 4; ++k) {
        defs.push_back(raw(static_cast<uint16_t>(3 + k), 0x66,
                           static_cast<uint16_t>(3 + k)));
    }
    static ecuio_signal_set_t set{};
    set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
    set.count = static_cast<uint32_t>(defs.size());
    set.defs = defs.data();
    set.enum_count = obd2->enum_count;
    set.enums = obd2->enums;
    ecuio_validation_t why{};
    ASSERT_EQ(ecuio_profile_register("test-own-defs", &set, &why), ECUIO_OK)
        << "code " << why.code << " at def " << why.index;

    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://t?profile=test-own-defs", &session),
              ECUIO_OK);
    ValuesCapture cap;
    ASSERT_EQ(ecuio_register_values_callback(session, values_capture_cb, &cap),
              ECUIO_OK);
    const auto reply = [&](std::initializer_list<uint8_t> bytes) {
        const ecuio_frame_t f = value_frame(ECUIO_OBD2_ECU_ARB_ID, bytes);
        ecuio_session_dispatch_callbacks(session, &f);
        return id_values(cap.batches.back());
    };
    const auto absent = [&] {
        uint32_t n = 0;
        EXPECT_EQ(ecuio_session_get_absent_signals(session, nullptr, 0, &n),
                  ECUIO_OK);
        std::vector<uint16_t> ids(n);
        EXPECT_EQ(ecuio_session_get_absent_signals(session, ids.data(), n, &n),
                  ECUIO_OK);
        return ids;
    };
    const Values bytes_of_66 = {{3, 0.0}, {4, 16.0}, {5, 0.0}, {6, 32.0}};
    const auto with = [&](Values own) {
        own.insert(own.end(), bytes_of_66.begin(), bytes_of_66.end());
        return own;
    };

    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(reply({0x41, 0x65, 0x00, 0x5A}), (Values{{1, 90.0}}));
        EXPECT_EQ(reply({0x41, 0xA9, 0x00, 0x01, 0x00, 0x00}),
                  (Values{{2, 1.0}}));
        EXPECT_EQ(reply({0x41, 0x66, 0x00, 0x00, 0x10, 0x00, 0x20}), with({}));
    }
    EXPECT_EQ(absent(),
              (std::vector<uint16_t>{sig(0x65, 0), sig(0x65, 1), sig(0x65, 2),
                                     sig(0x65, 3), sig(0x65, 4), sig(0x66, 0),
                                     sig(0x66, 1), sig(0xA9, 0)}))
        << "the set's own fields follow the support byte, the raw bytes don't";
    EXPECT_EQ(reply({0x41, 0x66, 0x01, 0x00, 0x10, 0x00, 0x20}),
              with({{sig(0x66, 0), 0.5}}));
    EXPECT_EQ(reply({0x41, 0x66, 0x02, 0x00, 0x10, 0x00, 0x20}),
              with({{sig(0x66, 1), 1.0}}));
    EXPECT_EQ(reply({0x41, 0x66, 0x03, 0x00, 0x10, 0x00, 0x20}),
              with({{sig(0x66, 0), 0.5}, {sig(0x66, 1), 1.0}}));
    EXPECT_EQ(reply({0x41, 0x65, 0x01, 0x5B}),
              (Values{{sig(0x65, 0), 1.0}, {1, 91.0}}));
    EXPECT_EQ(reply({0x41, 0xA9, 0x01, 0x01, 0x00, 0x00}),
              (Values{{sig(0xA9, 0), 1.0}, {2, 1.0}}));
    EXPECT_EQ(absent(),
              (std::vector<uint16_t>{sig(0x65, 1), sig(0x65, 2), sig(0x65, 3),
                                     sig(0x65, 4)}));
    ecuio_session_destroy(session);
    EXPECT_EQ(ecuio_profile_unregister("test-own-defs"), ECUIO_OK);
}

TEST(CoreTest, AFieldJ1979MarksAsNoReadingHasNoValue)
{
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(
        ecuio_session_create("mock://p?profile=obd2&diagnose=0", &session),
        ECUIO_OK);
    ValuesCapture cap;
    ASSERT_EQ(ecuio_register_values_callback(session, values_capture_cb, &cap),
              ECUIO_OK);
    using Pairs = std::vector<std::pair<uint16_t, double>>;
    const struct {
        std::vector<uint8_t> reply;
        Pairs want;
    } cases[] = {
        {{0x41, 0x14, 0x80, 0xFF}, {{ECUIO_OBD2_PID_SIG_ID(0x14, 0), 0.64}}},
        {{0x41, 0x1B, 0x80, 0x80},
         {{ECUIO_OBD2_PID_SIG_ID(0x1B, 0), 0.64},
          {ECUIO_OBD2_PID_SIG_ID(0x1B, 1), 0.0}}},
        {{0x41, 0x67, 0x01, 0x5A, 0x64},
         {{ECUIO_OBD2_PID_SIG_ID(0x67, 0), 50.0}}},
        {{0x41, 0x68, 0x02, 0x5A, 0x64, 0, 0, 0, 0},
         {{ECUIO_OBD2_PID_SIG_ID(0x68, 1), 60.0}}},
        {{0x41, 0x66, 0x02, 0x00, 0x10, 0x00, 0x20},
         {{ECUIO_OBD2_PID_SIG_ID(0x66, 1), 1.0}}},
        {{0x41, 0x66, 0x03, 0x00, 0x10, 0x00, 0x20},
         {{ECUIO_OBD2_PID_SIG_ID(0x66, 0), 0.5},
          {ECUIO_OBD2_PID_SIG_ID(0x66, 1), 1.0}}},
        {{0x41, 0x55, 0x80, 0x0C, 0x1A, 0xF8},
         {{ECUIO_OBD2_PID_SIG_ID(0x55, 0), 0.0},
          {ECUIO_OBD2_SIG_RPM_ID, 1726.0}}},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(::testing::PrintToString(c.reply));
        const size_t before = cap.count();
        ecuio_frame_t frame = value_frame(ECUIO_OBD2_ECU_ARB_ID, {});
        for (const uint8_t b : c.reply) {
            frame.data[frame.data_length++] = b;
        }
        ecuio_session_dispatch_callbacks(session, &frame);
        ASSERT_EQ(cap.count(), before + 1);
        const Pairs got = id_values(cap.batches.back());
        ASSERT_EQ(got.size(), c.want.size());
        for (size_t k = 0; k < got.size(); ++k) {
            EXPECT_EQ(got[k].first, c.want[k].first) << k;
            EXPECT_NEAR(got[k].second, c.want[k].second, 1e-9) << k;
        }
    }
    EXPECT_EQ(unsplit(session), 0u)
        << "a packed reply with a record shorter than J1979's splits";
    ecuio_session_destroy(session);
}

TEST(CoreTest, APackedReplyDecodesEachRecord)
{
    {
        SCOPED_TRACE("a packed reply decodes each record");
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(
            ecuio_session_create("mock://p?profile=obd2&diagnose=0", &session),
            ECUIO_OK);
        ValuesCapture cap;
        ASSERT_EQ(
            ecuio_register_values_callback(session, values_capture_cb, &cap),
            ECUIO_OK);
        EXPECT_EQ(unsplit(session), 0u);

        const ecuio_frame_t packed =
            value_frame(ECUIO_OBD2_ECU_ARB_ID,
                        {0x41, 0x0D, 0x32, 0x0C, 0x1A, 0xF8, 0x05, 0x5A});
        ecuio_session_dispatch_callbacks(session, &packed);
        ASSERT_EQ(cap.count(), 1u);
        EXPECT_EQ(id_values(cap.batches[0]),
                  (std::vector<std::pair<uint16_t, double>>{
                      {ECUIO_OBD2_SIG_SPEED_ID, 50.0},
                      {ECUIO_OBD2_SIG_RPM_ID, 1726.0},
                      {ECUIO_OBD2_SIG_COOLANT_TEMP_ID, 50.0}}));
        EXPECT_EQ(cap.batches[0].arbitration_id, ECUIO_OBD2_ECU_ARB_ID);
        EXPECT_EQ(unsplit(session), 0u);

        const ecuio_frame_t stuck = value_frame(
            ECUIO_OBD2_ECU_ARB_ID, {0x41, 0x0C, 0x1A, 0xF8, 0xB0, 0x01});
        ecuio_session_dispatch_callbacks(session, &stuck);
        ASSERT_EQ(cap.count(), 2u);
        EXPECT_EQ(id_values(cap.batches[1]),
                  (std::vector<std::pair<uint16_t, double>>{
                      {ECUIO_OBD2_SIG_RPM_ID, 1726.0}}))
            << "its first record alone";
        EXPECT_EQ(unsplit(session), 1u);

        const ecuio_frame_t elsewhere =
            value_frame(0x7E9, {0x41, 0x0D, 0x32, 0x0C, 0x1A, 0xF8});
        ecuio_session_dispatch_callbacks(session, &elsewhere);
        EXPECT_EQ(cap.count(), 2u) << "no def listens on 0x7E9";
        EXPECT_EQ(unsplit(session), 1u);

        ecuio_session_close(session);
        EXPECT_EQ(unsplit(session), 1u) << "readable after close";
        uint64_t n = 0;
        EXPECT_EQ(ecuio_session_get_unsplit_replies(nullptr, &n),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_session_get_unsplit_replies(session, nullptr),
                  ECUIO_ERR_NULL_ARGUMENT);
        ecuio_session_destroy(session);
    }
    {
        SCOPED_TRACE(
            "a packed reply gives each records text a slot of its own");
        static ecuio_signal_def_t defs[2];
        defs[0] = text_value_def(1, ECUIO_VALUE_HEX, 2, 0x411C, 2, 1);
        defs[1] = text_value_def(2, ECUIO_VALUE_HEX, 2, 0x4151, 2, 1);
        for (ecuio_signal_def_t& d : defs) {
            d.message_id = ECUIO_OBD2_ECU_ARB_ID;
        }
        static ecuio_signal_set_t set{};
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = 2;
        set.defs = defs;
        ecuio_validation_t why{};
        ASSERT_EQ(ecuio_profile_register("test-packed-text", &set, &why),
                  ECUIO_OK)
            << "code " << why.code << " at def " << why.index;

        ecuio_session_t* session = nullptr;
        ASSERT_EQ(
            ecuio_session_create("mock://t?profile=test-packed-text", &session),
            ECUIO_OK);
        ValuesCapture cap;
        EXPECT_EQ(
            ecuio_register_values_callback(session, values_capture_cb, &cap),
            ECUIO_OK);
        const ecuio_frame_t packed =
            value_frame(ECUIO_OBD2_ECU_ARB_ID, {0x41, 0x1C, 0x06, 0x51, 0x01});
        ecuio_session_dispatch_callbacks(session, &packed);
        ASSERT_EQ(cap.batches.size(), 1u);
        const std::vector<SeenValue>& v = cap.batches[0].values;
        ASSERT_EQ(v.size(), 2u) << "a slot for each record's text";
        EXPECT_EQ(v[0].id, 1);
        EXPECT_EQ(v[0].text, "06");
        EXPECT_EQ(v[1].id, 2);
        EXPECT_EQ(v[1].text, "01");
        EXPECT_GE(std::abs(v[1].text_at - v[0].text_at),
                  static_cast<std::ptrdiff_t>(ECUIO_DECODE_TEXT_MAX))
            << "the two records' texts share bytes";
        EXPECT_EQ(unsplit(session), 0u);
        ecuio_session_destroy(session);
    }
}

namespace {

const std::vector<std::string> kRealUnsent = {
    "Fuel Pressure",           "Timing Advance",
    "Fuel Rail Pressure (Gauge)", "Commanded EGR",
    "Commanded Evap Purge",    "Short Term Fuel Trim B1",
    "Long Term Fuel Trim B1"};

uint16_t real_id_named(const ecuio_signal_set_t* set, const std::string& name)
{
    for (uint32_t i = 0; i < set->count; ++i) {
        if (name == set->defs[i].name) {
            return set->defs[i].id;
        }
    }
    ADD_FAILURE() << name << " is not in the set";
    return 0;
}

}

TEST(CoreTest, TheRealDemoIsASetOfItsOwnThatPassesTheValidator)
{
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo?real=1", &session), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    ASSERT_NE(set, nullptr);
    EXPECT_NE(set, ecuio_mock_signal_set());
    ecuio_validation_t why{};
    EXPECT_EQ(ecuio_validate_signal_set(set, &why), ECUIO_OK)
        << "code " << why.code << " at def " << why.index;
    std::set<uint16_t> ids;
    std::set<std::string> names;
    for (uint32_t i = 0; i < set->count; ++i) {
        EXPECT_TRUE(ids.insert(set->defs[i].id).second) << set->defs[i].name;
        EXPECT_TRUE(names.insert(set->defs[i].name).second) << set->defs[i].name;
    }
    const ecuio_signal_set_t* mock = ecuio_mock_signal_set();
    for (uint32_t i = 0; i < mock->count; ++i) {
        EXPECT_EQ(ids.count(mock->defs[i].id), 1u)
            << mock->defs[i].name << " stays in the demo as a car has it";
    }
    EXPECT_GE(set->count, mock->count + 10);
    ecuio_session_destroy(session);
}

TEST(CoreTest, ThePlainDemoKeepsTheMocksSetAndRealZeroIsThePlainDemo)
{
    for (const char* uri : {"mock://demo", "mock://demo?real=0"}) {
        SCOPED_TRACE(uri);
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create(uri, &session), ECUIO_OK);
        EXPECT_EQ(ecuio_session_signal_set(session), ecuio_mock_signal_set());
        EXPECT_TRUE(unsupported_ids(session).empty());
        ecuio_session_destroy(session);
    }
}

TEST(CoreTest, TheRealDemoListsWhatItsEcuLacksAndRefuses)
{
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo?real=1", &session), ECUIO_OK);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);

    std::vector<uint16_t> unsent;
    for (const std::string& name : kRealUnsent) {
        unsent.push_back(real_id_named(set, name));
    }
    std::vector<uint16_t> listed = unsupported_ids(session);
    std::sort(listed.begin(), listed.end());
    std::sort(unsent.begin(), unsent.end());
    EXPECT_EQ(listed, unsent) << "the PIDs the ECU's bitmaps leave out";
    EXPECT_EQ(std::count(listed.begin(), listed.end(),
                         real_id_named(set, "Run Time Since Start")),
              0)
        << "and not the one it answers";

    ecuio_channel_support_t support{};
    ASSERT_EQ(ecuio_session_get_channel_support(session, 0, &support), ECUIO_OK);
    EXPECT_GT(support.requests, support.dropped)
        << "something is left to ask, so the link isn't judged empty";
    ecuio_refused_signal_t refused[8] = {};
    uint32_t n = 0;
    ASSERT_EQ(ecuio_refused_signals(set, &support, 1, refused, 8, &n), ECUIO_OK);
    ASSERT_EQ(n, 1u);
    EXPECT_EQ(refused[0].id, real_id_named(set, "Cam Phase Intake B1"));
    EXPECT_EQ(refused[0].request[0], 0x22);
    EXPECT_EQ(refused[0].nrc, 0x31);
    ecuio_session_destroy(session);
}

TEST(CoreTest, TheRealDemoRefusesAWrongValueAndAnotherProfile)
{
    ecuio_session_t* session = nullptr;
    EXPECT_EQ(ecuio_session_create("mock://demo?real=2", &session),
              ECUIO_ERR_BAD_URI);
    EXPECT_EQ(ecuio_session_create("mock://demo?real=1&profile=obd2", &session),
              ECUIO_ERR_BAD_URI);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "?real=1 is the mock profile's set: it takes no ?profile=obd2");
    EXPECT_EQ(session, nullptr);
}
