// File/layer: tests/test_core_values.cpp | GTest, UNIT tier, headless CI job
// Testing: UNIT: CoreTest (test_core)

#include "core_test_support.h"

using namespace core_test;


/* The frame callback's registration rules: a NULL argument refused, a
 * pair registered twice called once, unregister idempotent, no
 * registering on a closed session */
TEST(CoreTest, ValuesCallbackRegistersAsTheFrameCallbackDoes)
{
    ecuio_session_t* session = make_test_session();
    int batches = 0;
    EXPECT_EQ(
        ecuio_register_values_callback(nullptr, values_counting_cb, &batches),
        ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_register_values_callback(session, nullptr, &batches),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(
        ecuio_unregister_values_callback(nullptr, values_counting_cb, &batches),
        ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(
        ecuio_register_values_callback(session, values_counting_cb, &batches),
        ECUIO_OK);
    EXPECT_EQ(
        ecuio_register_values_callback(session, values_counting_cb, &batches),
        ECUIO_OK);

    /* The mock set's telemetry frame */
    const ecuio_signal_set_t* set = ecuio_session_signal_set(session);
    ASSERT_NE(set, nullptr);
    ecuio_frame_t f{};
    f.arbitration_id = set->defs[0].message_id;
    f.data_length = ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN;
    ecuio_session_dispatch_callbacks(session, &f);
    EXPECT_EQ(batches, 1) << "deduplicated";

    EXPECT_EQ(
        ecuio_unregister_values_callback(session, values_counting_cb, &batches),
        ECUIO_OK);
    EXPECT_EQ(
        ecuio_unregister_values_callback(session, values_counting_cb, &batches),
        ECUIO_OK);
    ecuio_session_dispatch_callbacks(session, &f);
    EXPECT_EQ(batches, 1) << "unregistered";

    EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
    EXPECT_EQ(
        ecuio_register_values_callback(session, values_counting_cb, &batches),
        ECUIO_ERR_SESSION_CLOSED);
    EXPECT_EQ(
        ecuio_unregister_values_callback(session, values_counting_cb, &batches),
        ECUIO_OK);
    ecuio_session_destroy(session);
}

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

/* As for the frame callbacks: a values callback removed mid-dispatch
 * still gets that frame's batch, one added doesn't, the next frame the
 * reverse, on a list that fits the stack and one that doesn't */
TEST(CoreTest, ValuesReachTheListAsItStoodWhenTheFrameArrived)
{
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

/* Every text value of a batch has bytes of its own (ADR-0024 section 4): an
 * unkeyed def, two defs sharing a one-byte key and one with a two-byte
 * key all match "ABCD", four text values at once; a def keyed on
 * another byte doesn't match. The next frame starts from the first slot
 * again */
TEST(CoreTest, ValuesGiveEachTextValueASlotOfItsOwn)
{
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
    ASSERT_EQ(ecuio_profile_register("test-text-slots", &set, &why), ECUIO_OK)
        << "code " << why.code << " at def " << why.index;

    ecuio_session_t* session = nullptr;
    ASSERT_EQ(
        ecuio_session_create("mock://t?profile=test-text-slots", &session),
        ECUIO_OK);
    ValuesCapture cap;
    EXPECT_EQ(ecuio_register_values_callback(session, values_capture_cb, &cap),
              ECUIO_OK);
    const ecuio_frame_t abcd = value_frame(0x123, {'A', 'B', 'C', 'D'});
    const ecuio_frame_t abef = value_frame(0x123, {'A', 'B', 'E', 'F'});
    ecuio_session_dispatch_callbacks(session, &abcd);
    ecuio_session_dispatch_callbacks(session, &abef);
    ASSERT_EQ(cap.batches.size(), 2u);

    const std::vector<SeenValue>& v = cap.batches[0].values;
    ASSERT_EQ(v.size(), 4u) << "a slot for every text value the frame decodes";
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


/* C3 fed by L3 alone works C2 and C1 out from the leaves at its frame:
 * C3 joins the batch, the two it read don't, since nothing fed them */
TEST(CoreTest, AChainFedThroughOneInputWorksOutTheOtherAtItsFrame)
{
    static ChainSet s;
    ASSERT_EQ(ecuio_profile_register("test-chain-fed", &s.set, nullptr),
              ECUIO_OK);
    {
        ChainRun r("test-chain-fed");
        r.send(2, 100, 0.0);
        r.send(1, 120, 0.1);
        EXPECT_EQ(r.send(3, 7, 0.5), (std::vector<uint16_t>{3, 13}));
        EXPECT_EQ(r.value(13), 47.0);
        r.send(1, 130, 0.6);
        EXPECT_EQ(r.send(3, 9, 0.7), (std::vector<uint16_t>{3, 13}));
        EXPECT_EQ(r.value(13), 69.0) << "(130 - 100) * 2 + 9, worked out at this frame";
    }
    EXPECT_EQ(ecuio_profile_unregister("test-chain-fed"), ECUIO_OK);
}

/* A leaf past the bound written beside it (C1's 1 s on L2) leaves C1 and
 * all above it without a value from that frame on, not later; a fresh
 * L2 brings them back */
TEST(CoreTest, AChainsLeafPastItsBoundLeavesNoValueAndNoLater)
{
    static ChainSet s;
    ASSERT_EQ(ecuio_profile_register("test-chain-age", &s.set, nullptr),
              ECUIO_OK);
    {
        ChainRun r("test-chain-age");
        r.send(2, 100, 0.0);
        r.send(1, 120, 0.0);
        EXPECT_EQ(r.send(3, 5, 1.0), (std::vector<uint16_t>{3, 13}))
            << "L2 exactly 1 s old: within its bound";
        EXPECT_EQ(r.value(13), 45.0);
        EXPECT_EQ(r.send(3, 5, 1.000001), std::vector<uint16_t>{3})
            << "L2 1 us past its bound";
        EXPECT_EQ(r.send(1, 120, 1.5), std::vector<uint16_t>{1});
        EXPECT_EQ(r.send(2, 90, 2.0), (std::vector<uint16_t>{2, 13, 12, 11}));
        EXPECT_EQ(r.value(11), 30.0);
        EXPECT_EQ(r.value(13), 65.0);
    }
    EXPECT_EQ(ecuio_profile_unregister("test-chain-age"), ECUIO_OK);
}

namespace {

/* A chain ECUIO_COMPUTED_MAX_DEPTH deep over one number (id 1, 0x123):
 * level k (id 100 + k) is the level below plus 1, listed top first */
struct DeepChain {
    ecuio_signal_def_t defs[1 + ECUIO_COMPUTED_MAX_DEPTH];
    ecuio_computed_t computed[ECUIO_COMPUTED_MAX_DEPTH];
    ecuio_signal_set_t set{};

    DeepChain()
    {
        defs[0] = value_def(1, ECUIO_VALUE_UINT, 0x123);
        defs[0].bit_length = 8;
        const uint32_t depth = ECUIO_COMPUTED_MAX_DEPTH;
        for (uint32_t k = 1; k <= depth; ++k) {
            const uint32_t at = depth - k; /* top first */
            ecuio_signal_def_t& d = defs[1 + at];
            d = value_def(static_cast<uint16_t>(100 + k), ECUIO_VALUE_UINT, 0);
            d.flags = ECUIO_DEF_FLAG_COMPUTED;
            d.table_first = static_cast<uint16_t>(at);
            ecuio_computed_t& c = computed[at];
            c = ecuio_computed_t{};
            c.input_ids[0] = k == 1 ? 1 : static_cast<uint16_t>(100 + k - 1);
            c.input_count = 1;
            c.constants[0] = 1.0;
            c.constant_count = 1;
            c.steps[0] = ECUIO_COMPUTED_PUSH_INPUT | 0u;
            c.steps[1] = ECUIO_COMPUTED_PUSH_CONSTANT | 0u;
            c.steps[2] = ECUIO_COMPUTED_ADD;
            c.step_count = 3;
        }
        set.layout_version = ECUIO_SIGNAL_SET_LAYOUT;
        set.count = 1 + depth;
        set.defs = defs;
        set.computed_count = depth;
        set.computed = computed;
    }
};

} // namespace

/* The deepest chain: every level once, the top the leaf plus 8, and the
 * worker allocating nothing for it */
TEST(CoreTest, TheDeepestChainComputesAndAllocatesNothing)
{
    static DeepChain s;
    ecuio_validation_t why{};
    ASSERT_EQ(ecuio_profile_register("test-chain-deep", &s.set, &why), ECUIO_OK)
        << "code " << why.code << " at " << why.index;
    {
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(
            ecuio_session_create("mock://t?profile=test-chain-deep", &session),
            ECUIO_OK);
        int batches = 0;
        ASSERT_EQ(ecuio_register_values_callback(session, values_counting_cb,
                                                 &batches),
                  ECUIO_OK);
        const ecuio_frame_t first = value_frame(0x123, {10}, 0);
        ecuio_session_dispatch_callbacks(session, &first);
        const unsigned long before = new_counter::on_this_thread();
        for (uint8_t k = 1; k <= 20; ++k) {
            const ecuio_frame_t f = value_frame(0x123, {k}, 50000u * k);
            ecuio_session_dispatch_callbacks(session, &f);
        }
        EXPECT_EQ(new_counter::on_this_thread() - before, 0u);
        EXPECT_EQ(batches, 21);
        ecuio_session_destroy(session);
    }
    {
        ChainRun r("test-chain-deep");
        r.send(1, 10, 0.0);
        const std::vector<uint16_t> ids = r.send(1, 50, 1.1);
        const std::vector<uint16_t> top_first = {1,   108, 107, 106, 105,
                                                 104, 103, 102, 101};
        EXPECT_EQ(ids, top_first);
        EXPECT_EQ(r.value(108), 58.0);
        EXPECT_EQ(r.value(101), 51.0);
    }
    EXPECT_EQ(ecuio_profile_unregister("test-chain-deep"), ECUIO_OK);
}

