// File/layer: tests/test_core_values.cpp | GTest, UNIT tier, headless CI job
// Testing: UNIT: CoreTest (test_core)

#include "core_test_support.h"

using namespace core_test;

namespace {

/* The frame callbacks' count when each values callback ran, and a
 * values callback the first frame callback registers */
struct OrderCtx {
    ecuio_session_t* session = nullptr;
    int frames = 0;
    std::vector<int> frames_at_values;
    int late_batches = 0;
};

} // namespace

namespace {

/* The first values callback unregisters the second and registers a
 * third, on the first batch only */
struct ValuesSwap {
    ecuio_session_t* session = nullptr;
    int removed = 0;
    int added = 0;
    bool swapped = false;
};

void values_removed_cb(const ecuio_value_batch_t*, void* user_data)
{
    ++static_cast<ValuesSwap*>(user_data)->removed;
}

void values_added_cb(const ecuio_value_batch_t*, void* user_data)
{
    ++static_cast<ValuesSwap*>(user_data)->added;
}

void values_swapping_cb(const ecuio_value_batch_t*, void* user_data)
{
    auto* c = static_cast<ValuesSwap*>(user_data);
    if (!c->swapped) {
        c->swapped = true;
        ecuio_unregister_values_callback(c->session, values_removed_cb, c);
        ecuio_register_values_callback(c->session, values_added_cb, c);
    }
}

} // namespace

TEST(CoreTest, ValuesReachTheListAsItStoodWhenTheFrameArrived)
{
    {
        SCOPED_TRACE("values callback registers as the frame callback does");
        ecuio_session_t* session = make_test_session();
        int batches = 0;
        EXPECT_EQ(ecuio_register_values_callback(nullptr, values_counting_cb,
                                                 &batches),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_register_values_callback(session, nullptr, &batches),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_unregister_values_callback(nullptr, values_counting_cb,
                                                   &batches),
                  ECUIO_ERR_NULL_ARGUMENT);
        EXPECT_EQ(ecuio_register_values_callback(session, values_counting_cb,
                                                 &batches),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_register_values_callback(session, values_counting_cb,
                                                 &batches),
                  ECUIO_OK);

        const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
        ASSERT_NE(set, nullptr);
        ecuio_frame_t f{};
        f.arbitration_id = set->defs[0].message_id;
        f.data_length = ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN;
        ecuio_session_dispatch_callbacks(session, &f);
        EXPECT_EQ(batches, 1) << "deduplicated";

        EXPECT_EQ(ecuio_unregister_values_callback(session, values_counting_cb,
                                                   &batches),
                  ECUIO_OK);
        EXPECT_EQ(ecuio_unregister_values_callback(session, values_counting_cb,
                                                   &batches),
                  ECUIO_OK);
        ecuio_session_dispatch_callbacks(session, &f);
        EXPECT_EQ(batches, 1) << "unregistered";

        EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
        EXPECT_EQ(ecuio_register_values_callback(session, values_counting_cb,
                                                 &batches),
                  ECUIO_ERR_SESSION_CLOSED);
        EXPECT_EQ(ecuio_unregister_values_callback(session, values_counting_cb,
                                                   &batches),
                  ECUIO_OK);
        ecuio_session_destroy(session);
    }
    {
        SCOPED_TRACE(
            "values reach the list as it stood when the frame arrived");
        for (int fillers : {0, 4}) {
            SCOPED_TRACE(fillers);
            ecuio_session_t* session = make_test_session();
            ValuesSwap c;
            c.session = session;
            int filler_batches[4] = {};
            EXPECT_EQ(
                ecuio_register_values_callback(session, values_swapping_cb, &c),
                ECUIO_OK);
            EXPECT_EQ(
                ecuio_register_values_callback(session, values_removed_cb, &c),
                ECUIO_OK);
            for (int i = 0; i < fillers; ++i) {
                EXPECT_EQ(ecuio_register_values_callback(
                              session, values_counting_cb, &filler_batches[i]),
                          ECUIO_OK);
            }
            const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
            ASSERT_NE(set, nullptr);
            ecuio_frame_t f{};
            f.arbitration_id = set->defs[0].message_id;
            f.data_length = ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN;
            ecuio_session_dispatch_callbacks(session, &f);
            EXPECT_EQ(c.removed, 1) << "in the snapshot";
            EXPECT_EQ(c.added, 0) << "not in it";
            ecuio_session_dispatch_callbacks(session, &f);
            EXPECT_EQ(c.removed, 1);
            EXPECT_EQ(c.added, 1);
            for (int i = 0; i < fillers; ++i) {
                EXPECT_EQ(filler_batches[i], 2) << "filler " << i;
            }
            ecuio_session_destroy(session);
        }
    }
    {
        SCOPED_TRACE("values give each text value a slot of its own");
        static ecuio_signal_def_t defs[5];
        defs[0] = text_value_def(1, ECUIO_VALUE_HEX, 0, 0, 0, 2);
        defs[1] = text_value_def(2, ECUIO_VALUE_TEXT, 1, 0x41, 2, 1);
        defs[2] = text_value_def(3, ECUIO_VALUE_TEXT, 1, 0x41, 3, 1);
        defs[3] = text_value_def(4, ECUIO_VALUE_TEXT, 2, 0x4142, 2, 2);
        defs[4] = text_value_def(5, ECUIO_VALUE_TEXT, 1, 0x5A, 1, 1);
        static ecuio_signal_set_t set{};
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = 5;
        set.defs = defs;
        ecuio_validation_t why{};
        ASSERT_EQ(ecuio_profile_register("test-text-slots", &set, &why),
                  ECUIO_OK)
            << "code " << why.code << " at def " << why.index;

        ecuio_session_t* session = nullptr;
        ASSERT_EQ(
            ecuio_session_create("mock://t?profile=test-text-slots", &session),
            ECUIO_OK);
        ValuesCapture cap;
        EXPECT_EQ(
            ecuio_register_values_callback(session, values_capture_cb, &cap),
            ECUIO_OK);
        const ecuio_frame_t abcd = value_frame(0x123, {'A', 'B', 'C', 'D'});
        const ecuio_frame_t abef = value_frame(0x123, {'A', 'B', 'E', 'F'});
        ecuio_session_dispatch_callbacks(session, &abcd);
        ecuio_session_dispatch_callbacks(session, &abef);
        ASSERT_EQ(cap.batches.size(), 2u);

        const std::vector<SeenValue>& v = cap.batches[0].values;
        ASSERT_EQ(v.size(), 4u)
            << "a slot for every text value the frame decodes";
        const char* const expected[] = {"41 42", "C", "D", "CD"};
        for (size_t i = 0; i < 4; ++i) {
            EXPECT_EQ(v[i].id, i + 1);
            EXPECT_EQ(v[i].text, expected[i]) << "value " << i;
            EXPECT_EQ(v[i].text_len, std::strlen(expected[i]));
            EXPECT_EQ(v[i].value, 0.0);
            for (size_t j = 0; j < i; ++j) {
                const std::ptrdiff_t apart = v[i].text_at - v[j].text_at;
                EXPECT_GE(std::abs(apart),
                          static_cast<std::ptrdiff_t>(ECUIO_DECODE_TEXT_MAX))
                    << "values " << j << " and " << i << " share bytes";
            }
        }
        const std::vector<SeenValue>& next = cap.batches[1].values;
        ASSERT_EQ(next.size(), 4u);
        EXPECT_EQ(next[1].text, "E");
        EXPECT_EQ(next[3].text, "EF");
        EXPECT_EQ(next[0].text_at, v[0].text_at) << "the slots start again";
        ecuio_session_destroy(session);
        EXPECT_EQ(ecuio_profile_unregister("test-text-slots"), ECUIO_OK);
    }
}

/* Computing allocates nothing on the worker, as decoding doesn't
 * (CoreTest.WorkersAllocateNothingPerFrame's rule) */
TEST(CoreTest, ComputingValuesAllocatesNothing)
{
    static ComputedSet s;
    ASSERT_EQ(ecuio_profile_register("test-computed-new", &s.set, nullptr),
              ECUIO_OK);
    ecuio_session_t* session = nullptr;
    ASSERT_EQ(
        ecuio_session_create("mock://t?profile=test-computed-new", &session),
        ECUIO_OK);
    int batches = 0;
    ASSERT_EQ(ecuio_register_values_callback(session, values_counting_cb, &batches),
              ECUIO_OK);
    const ecuio_frame_t map = value_frame(0x123, {120, 2}, 1000000);
    const ecuio_frame_t baro = value_frame(0x124, {100}, 1100000);
    ecuio_session_dispatch_callbacks(session, &map);
    const unsigned long before = new_counter::on_this_thread();
    ecuio_session_dispatch_callbacks(session, &baro);
    ecuio_session_dispatch_callbacks(session, &map);
    EXPECT_EQ(new_counter::on_this_thread() - before, 0u);
    EXPECT_EQ(batches, 3);
    ecuio_session_destroy(session);
    EXPECT_EQ(ecuio_profile_unregister("test-computed-new"), ECUIO_OK);
}

namespace {

} // namespace

