// File/layer: tests/test_core_demo_pids.cpp | GTest, UNIT tier, headless CI job
// Testing: UNIT: CoreTest (test_core)

#include "core_test_support.h"

using namespace core_test;

/* The values a callback saw of one signal, in order */
struct OneSignal {
    uint16_t id = 0;
    std::mutex m;
    std::vector<double> values;
};

void see_one(const ecuio_value_batch_t* batch, void* user)
{
    auto* one = static_cast<OneSignal*>(user);
    std::lock_guard<std::mutex> lock(one->m);
    for (uint32_t i = 0; i < batch->count; ++i) {
        if (batch->values[i].signal_id == one->id) {
            one->values.push_back(batch->values[i].value);
        }
    }
}

/* A clear on the demo car zeroes what it counts since a clear in its
 * Service 01 values, as its diagnostics report does: the distance with
 * the MIL on reads the fakes' 42 km before and 0 after */
TEST(CoreTest, TheDemoCarsCountsSinceAClearFollowTheClear)
{
    ecuio_session_t* s = nullptr;
    ASSERT_EQ(ecuio_session_create("mock://demo?profile=obd2", &s), ECUIO_OK);
    OneSignal mil;
    mil.id = static_cast<uint16_t>(ECUIO_OBD2_PID_SIG_ID(0x21, 0));
    ASSERT_EQ(ecuio_register_values_callback(s, see_one, &mil), ECUIO_OK);
    ecuio_channel_diagnostics_t d{};
    ASSERT_EQ(ecuio_session_get_channel_diagnostics(s, 0, &d), ECUIO_OK);
    ASSERT_EQ(ecuio_session_clear_diagnostics(s, 0, d.generation), ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(s), ECUIO_OK);
    EXPECT_TRUE(wait_for(
        [&] {
            std::lock_guard<std::mutex> lock(mil.m);
            return !mil.values.empty() && mil.values.back() == 0.0;
        },
        2000));
    ecuio_session_close(s);
    std::lock_guard<std::mutex> lock(mil.m);
    ASSERT_FALSE(mil.values.empty());
    EXPECT_EQ(mil.values.front(), 42.0) << "the first tick's, before the clear";
    EXPECT_EQ(mil.values.back(), 0.0);
    ecuio_session_destroy(s);
}

/* The demo car's ECU after a number of its drive cycle's ticks, and the
 * obd2 value each of its replies to the set's PIDs decodes to, by def id
 * (mock_pids.h, no session and no clock) */
struct DemoReplies {
    ecuio_sim_ecu ecu;
    ecuio_mock_pids pids;
    std::map<uint16_t, double> value;
    uint32_t replies = 0;

    explicit DemoReplies(int ticks, bool cleared = false)
    {
        for (int i = 0; i < ticks; ++i) {
            ecuio_sim_tick(ecu);
        }
        ecu.cleared = cleared;
        const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
        ecuio_mock_pids_of(set, ecu, &pids);
        auto frame = std::make_unique<ecuio_frame_t>();
        ecuio_mock_pid_replies(
            ecu, pids, 1234, frame.get(), [&](const ecuio_frame_t* f) {
                ++replies;
                EXPECT_EQ(f->arbitration_id, 0x7E8u);
                EXPECT_EQ(f->flags, ECUIO_FRAME_FLAG_REASSEMBLED);
                EXPECT_EQ(f->timestamp_us, 1234u);
                EXPECT_EQ(f->data[0], 0x41);
                for (uint32_t i = 0; i < set->count; ++i) {
                    const ecuio_signal_def_t& d = set->defs[i];
                    double v = 0.0;
                    if (ecuio_def_applies_to_frame(&d, f) &&
                        ecuio_decode_signal(&d, f->data, f->data_length, &v) ==
                            ECUIO_DECODE_OK) {
                        value[d.id] = v;
                    }
                }
            });
    }

    const ecuio_mock::DriveCycle& car() const { return ecu.car; }

    double at(uint16_t id) const
    {
        const auto it = value.find(id);
        EXPECT_NE(it, value.end()) << "no value for " << id;
        return it == value.end() ? std::nan("") : it->second;
    }
};

/* 60 s in: off the cold start, pulling through the gears */
constexpr int kDrivingTicks = 1200;

uint16_t pid_id(uint8_t pid, uint8_t field = 0)
{
    return static_cast<uint16_t>(ECUIO_OBD2_PID_SIG_ID(pid, field));
}

/* Diagnostics: the counts since a clear, the fakes' before one and 0
 * after, as the diagnostics report says */
TEST(MockPidsTest, TheDiagnosticsGroupFollowsAClear)
{
    const DemoReplies before(kDrivingTicks);
    EXPECT_EQ(before.at(pid_id(0x21)), 42.0);
    EXPECT_EQ(before.at(pid_id(0x30)), 20.0);
    EXPECT_EQ(before.at(pid_id(0x31)), 1234.0);
    EXPECT_EQ(before.at(pid_id(0x4D)), 60.0);
    EXPECT_EQ(before.at(pid_id(0x4E)), 3000.0);
    const DemoReplies after(kDrivingTicks, true);
    for (const uint8_t pid : {uint8_t{0x21}, uint8_t{0x30}, uint8_t{0x31},
                              uint8_t{0x4D}, uint8_t{0x4E}}) {
        EXPECT_EQ(after.at(pid_id(pid)), 0.0) << std::hex << int(pid);
    }
}

/* A profile with no Service 01 signal learns nothing and lists none:
 * the mock's own, raw, and uds-generic, whose DIDs the mock answers */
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

/* A computed signal with an absent input is absent with it, and leaves
 * the list when the input arrives: three replies to 01 0B with no data
 * byte make obd2's MAP absent, and Boost, which reads it */
TEST(CoreTest, AComputedSignalWithAnAbsentInputIsAbsentToo)
{
    const ecuio_signal_set_t* set = ecuio_obd2_signal_set();
    uint16_t map = 0;
    for (uint32_t i = 0; i < set->count; ++i) {
        if ((set->defs[i].flags & ECUIO_DEF_FLAG_COMPUTED) == 0 &&
            set->defs[i].mux_key == 0x410Bu) {
            map = set->defs[i].id;
        }
    }
    ASSERT_NE(map, 0u);
    const ecuio_frame_t none = value_frame(ECUIO_OBD2_ECU_ARB_ID, {0x41, 0x0B});
    const ecuio_frame_t one =
        value_frame(ECUIO_OBD2_ECU_ARB_ID, {0x41, 0x0B, 0x64});
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(
        ecuio_session_create("mock://a?profile=obd2&diagnose=0", &session),
        ECUIO_OK);
    ValuesCapture cap;
    ASSERT_EQ(ecuio_register_values_callback(session, values_capture_cb, &cap),
              ECUIO_OK);
    uint16_t ids[4] = {};
    uint32_t count = 99;
    for (uint32_t k = 1; k <= ECUIO_ABSENT_AFTER_FRAMES; ++k) {
        ecuio_session_dispatch_callbacks(session, &none);
        ASSERT_EQ(ecuio_session_get_absent_signals(session, ids, 4, &count),
                  ECUIO_OK);
        EXPECT_EQ(count, k < ECUIO_ABSENT_AFTER_FRAMES ? 0u : 2u)
            << "after " << k << " short replies";
    }
    EXPECT_EQ(ids[0], map);
    EXPECT_EQ(ids[1], ECUIO_OBD2_SIG_BOOST_ID) << "in the set's order";
    ecuio_session_dispatch_callbacks(session, &one);
    ASSERT_EQ(ecuio_session_get_absent_signals(session, ids, 4, &count),
              ECUIO_OK);
    EXPECT_EQ(count, 0u) << "a reply that carries MAP clears both";
    ecuio_session_destroy(session);
}


/* ADR-0039 Appendix A: a Service 01 reply carrying several PIDs decodes
 * record by record, each def once, in the order the ECU sent them; one
 * that won't split decodes its first record and is counted; a frame on
 * an ID no Service 01 def listens on is never split */
TEST(CoreTest, APackedReplyDecodesEachRecord)
{
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(
        ecuio_session_create("mock://p?profile=obd2&diagnose=0", &session),
        ECUIO_OK);
    ValuesCapture cap;
    ASSERT_EQ(ecuio_register_values_callback(session, values_capture_cb, &cap),
              ECUIO_OK);
    EXPECT_EQ(unsplit(session), 0u);

    const ecuio_frame_t packed = value_frame(
        ECUIO_OBD2_ECU_ARB_ID, {0x41, 0x0D, 0x32, 0x0C, 0x1A, 0xF8, 0x05, 0x5A});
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

/* A packed Service 01 reply splits into a record for each PID, all in one
 * frame's text slots: a hex def on 41 1C and one on 41 51 both decode
 * from 41 1C 06 51 01, each with bytes of its own */
TEST(CoreTest, APackedReplyGivesEachRecordsTextASlotOfItsOwn)
{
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
    ASSERT_EQ(ecuio_profile_register("test-packed-text", &set, &why), ECUIO_OK)
        << "code " << why.code << " at def " << why.index;

    ecuio_session_t* session = nullptr;
    ASSERT_EQ(
        ecuio_session_create("mock://t?profile=test-packed-text", &session),
        ECUIO_OK);
    ValuesCapture cap;
    EXPECT_EQ(ecuio_register_values_callback(session, values_capture_cb, &cap),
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
