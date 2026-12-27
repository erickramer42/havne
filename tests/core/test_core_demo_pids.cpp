
#include "case_rows.h"
#include "core_test_support.h"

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
