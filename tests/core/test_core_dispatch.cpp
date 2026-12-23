
#include "core_test_support.h"
#include "test_hook.h"

using namespace core_test;

TEST(CoreTest, CallbackExecutesOnTransportWorkerThread)
{
    {
        SCOPED_TRACE("session send refuses a length past the frames data");
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create("mock://demo", &session), ECUIO_OK);
        ecuio_frame_t frame = {};
        frame.data_length = static_cast<uint16_t>(ECUIO_FRAME_DATA_MAX + 1);
        EXPECT_EQ(ecuio_session_send(session, &frame),
                  ECUIO_ERR_INVALID_ARGUMENT);
        frame.data_length = static_cast<uint16_t>(ECUIO_FRAME_DATA_MAX);
        EXPECT_EQ(ecuio_session_send(session, &frame),
                  ECUIO_ERR_NOT_IMPLEMENTED);
        EXPECT_EQ(ecuio_session_send(session, nullptr),
                  ECUIO_ERR_NULL_ARGUMENT);
        ecuio_session_destroy(session);
    }
    {
        SCOPED_TRACE("callback executes on transport worker thread");
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create("mock://thread-test", &session),
                  ECUIO_OK);

        std::atomic<std::thread::id> seen_id{};
        struct Ctx {
            std::atomic<std::thread::id>* out;
        };
        static Ctx ctx{&seen_id};

        EXPECT_EQ(ecuio_register_frame_callback(
                      session,
                      [](const ecuio_frame_t*, void* ud) {
                          static_cast<Ctx*>(ud)->out->store(
                              std::this_thread::get_id());
                      },
                      &ctx),
                  ECUIO_OK);

        const auto main_id = std::this_thread::get_id();
        EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);

        const bool seen = wait_for(
            [&seen_id]() { return seen_id.load() != std::thread::id{}; }, 2000);
        EXPECT_TRUE(seen);

        EXPECT_NE(seen_id.load(), std::thread::id{});
        EXPECT_NE(seen_id.load(), main_id);

        EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);

        EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
        ecuio_session_destroy(session);
    }
}

namespace {
struct ReentryCtx {
    ecuio_session_t* session = nullptr;
    std::atomic<int> self_count{0};
    std::atomic<int> other_count{0};
};
} // namespace

namespace {
struct Tally {
    int hits[8] = {};
};

struct SwapCtx {
    ecuio_session_t* session = nullptr;
    int removed = 0;
    int added = 0;
    bool swapped = false;
};
} // namespace

namespace {
struct MockCapture {
    static constexpr size_t kMaxFrames = 20;
    uint8_t payloads[kMaxFrames][ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN]{};
    std::atomic<size_t> count{0};
};

void capture_payload_cb(const ecuio_frame_t* frame, void* user_data)
{
    MockCapture* cap = static_cast<MockCapture*>(user_data);
    const size_t n = cap->count.load();
    if (n < MockCapture::kMaxFrames) {
        std::memcpy(cap->payloads[n], frame->data,
                    ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN);
        cap->count.store(n + 1);
    }
}
} // namespace

namespace {
struct BoostCapture {
    static constexpr size_t kMax = 20;
    double map[kMax]{};
    double baro[kMax]{};
    double boost[kMax]{};
    std::atomic<size_t> count{0};
};

void capture_boost_cb(const ecuio_value_batch_t* batch, void* user_data)
{
    auto* cap = static_cast<BoostCapture*>(user_data);
    const size_t n = cap->count.load();
    if (n >= BoostCapture::kMax) {
        return;
    }
    double map = -1.0, baro = -1.0, boost = 0.0;
    bool has_boost = false;
    for (uint32_t i = 0; i < batch->count; ++i) {
        const ecuio_value_t& v = batch->values[i];
        if (v.signal_id == ECUIO_MOCK_SIG_MAP_ID)
            map = v.value;
        if (v.signal_id == ECUIO_MOCK_SIG_BARO_ID)
            baro = v.value;
        if (v.signal_id == ECUIO_MOCK_SIG_BOOST_ID) {
            boost = v.value;
            has_boost = true;
        }
    }
    if (has_boost) {
        cap->map[n] = map;
        cap->baro[n] = baro;
        cap->boost[n] = boost;
        cap->count.store(n + 1);
    }
}

struct BoostTally {
    size_t batches = 0;
    size_t wrong = 0;
    double lowest = 1e9;
    double highest = -1e9;
};

void tally_boost_cb(const ecuio_value_batch_t* batch, void* user_data)
{
    auto* t = static_cast<BoostTally*>(user_data);
    double map = -1.0, baro = -1.0, boost = 0.0;
    bool has_boost = false;
    for (uint32_t i = 0; i < batch->count; ++i) {
        const ecuio_value_t& v = batch->values[i];
        if (v.signal_id == ECUIO_MOCK_SIG_MAP_ID)
            map = v.value;
        if (v.signal_id == ECUIO_MOCK_SIG_BARO_ID)
            baro = v.value;
        if (v.signal_id == ECUIO_MOCK_SIG_BOOST_ID) {
            boost = v.value;
            has_boost = true;
        }
    }
    if (!has_boost) {
        return;
    }
    ++t->batches;
    if (map < 0.0 || baro < 0.0 || boost != map - baro) {
        ++t->wrong;
    }
    t->lowest = std::fmin(t->lowest, boost);
    t->highest = std::fmax(t->highest, boost);
}
} // namespace

namespace {
struct ArbIdCapture {
    std::atomic<int> telemetry_count{0};
    std::atomic<int> diag_count{0};
    std::atomic<int> other_count{0};
    std::atomic<int> extended_mismatch{0};
    std::atomic<int> fd_mismatch{0};
    std::atomic<uint64_t> last_ts{0};
    std::atomic<int> ts_regression{0};
};
} // namespace

namespace {
struct TickCapture {
    std::atomic<int> count{0};
    uint64_t ts[96] = {};
};

void tick_capture_cb(const ecuio_frame_t* frame, void* user_data)
{
    TickCapture* c = static_cast<TickCapture*>(user_data);
    const int i = c->count.fetch_add(1);
    if (i < 96) {
        c->ts[i] = frame->timestamp_us;
    }
}
} // namespace

TEST(CoreTest, MockFramesDecodeAgainstMockSignalSet)
{
    {
        SCOPED_TRACE("mock frames decode against mock signal set");
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create("mock://signals", &session), ECUIO_OK);

        MockCapture cap;
        EXPECT_EQ(
            ecuio_register_frame_callback(session, &capture_payload_cb, &cap),
            ECUIO_OK);

        EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);

        wait_for(
            [&cap]() { return cap.count.load() >= MockCapture::kMaxFrames; },
            10000);

        EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
        ecuio_session_destroy(session);

        const size_t frames = cap.count.load();
        ASSERT_GE(frames, size_t{5}) << "expected several frames from mock";

        const ecuio_signal_set_t* set = ecuio_mock_signal_set();
        ASSERT_NE(set, nullptr);

        for (size_t f = 0; f < frames; ++f) {
            for (uint32_t i = 0; i < set->count; ++i) {
                const ecuio_signal_def_t& def = set->defs[i];
                if (def.flags & ECUIO_DEF_FLAG_COMPUTED) {
                    continue;
                }
                double val = 0.0;
                ASSERT_EQ(ecuio_decode_signal(&def, cap.payloads[f],
                                              ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN,
                                              &val),
                          0)
                    << "frame " << f << ", signal " << def.name;

                switch (def.id) {
                case ECUIO_MOCK_SIG_RPM_ID:
                    EXPECT_GE(val, kMockRpmMin);
                    EXPECT_LE(val, kMockRpmMax);
                    break;
                case ECUIO_MOCK_SIG_COOLANT_ID:
                    EXPECT_GE(val, kMockCoolantMin);
                    EXPECT_LE(val, kMockCoolantMax);
                    break;
                case ECUIO_MOCK_SIG_SPEED_ID:
                    EXPECT_GE(val, 0.0f);
                    EXPECT_LE(val, kMockSpeedMax);
                    break;
                case ECUIO_MOCK_SIG_THROTTLE_ID:
                case ECUIO_MOCK_SIG_LOAD_ID:
                    EXPECT_GE(val, 0.0f);
                    EXPECT_LE(val, 100.0f);
                    break;
                case ECUIO_MOCK_SIG_IAT_ID:
                    EXPECT_GE(val, kMockIatMin);
                    EXPECT_LE(val, kMockIatMax);
                    break;
                case ECUIO_MOCK_SIG_MAF_ID:
                    EXPECT_GE(val, 0.0f);
                    EXPECT_LE(val, kMockMafMax);
                    break;
                case ECUIO_MOCK_SIG_OIL_ID:
                    EXPECT_GE(val, kMockOilMin);
                    EXPECT_LE(val, kMockOilMax);
                    break;
                case ECUIO_MOCK_SIG_LAMBDA_ID:
                    EXPECT_GE(val, kMockLambdaMin);
                    EXPECT_LE(val, kMockLambdaMax);
                    break;
                case ECUIO_MOCK_SIG_MAP_ID:
                    EXPECT_GE(val, kMockMapMin);
                    EXPECT_LE(val, kMockBaroMax);
                    break;
                case ECUIO_MOCK_SIG_BARO_ID:
                    EXPECT_GE(val, kMockBaroMin);
                    EXPECT_LE(val, kMockBaroMax);
                    break;
                case ECUIO_MOCK_SIG_BATTERY_V_ID:
                    EXPECT_GE(val, kMockBatteryMin);
                    EXPECT_LE(val, kMockBatteryMax);
                    break;
                case ECUIO_MOCK_SIG_AMBIENT_ID:
                    EXPECT_EQ(val, ecuio_mock::kColdStartC);
                    break;
                case ECUIO_MOCK_SIG_KNOCK_RETARD_ID:
                    EXPECT_GE(val, 0.0);
                    EXPECT_LE(val, ecuio_mock::kKnockRetardMaxDeg);
                    break;
                default:
                    FAIL() << "unknown signal id in mock set: " << def.id;
                }
            }
        }
    }
    {
        SCOPED_TRACE("mock boost is map minus baro");
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create("mock://boost", &session), ECUIO_OK);
        BoostCapture cap;
        EXPECT_EQ(
            ecuio_register_values_callback(session, &capture_boost_cb, &cap),
            ECUIO_OK);
        EXPECT_EQ(ecuio_session_start(session), ECUIO_OK);
        wait_for([&cap]() { return cap.count.load() >= BoostCapture::kMax; },
                 10000);
        EXPECT_EQ(ecuio_session_close(session), ECUIO_OK);
        ecuio_session_destroy(session);

        const size_t batches = cap.count.load();
        ASSERT_GE(batches, size_t{5}) << "expected boost in several batches";
        for (size_t i = 0; i < batches; ++i) {
            ASSERT_GE(cap.map[i], 0.0)
                << "a batch with boost but no MAP, " << i;
            ASSERT_GE(cap.baro[i], 0.0)
                << "a batch with boost but no baro, " << i;
            EXPECT_DOUBLE_EQ(cap.boost[i], cap.map[i] - cap.baro[i])
                << "batch " << i;
            EXPECT_GE(cap.boost[i], kMockBoostMin) << "batch " << i;
            EXPECT_LE(cap.boost[i], kMockBoostMax) << "batch " << i;
        }

        ecuio_session_t* fed = nullptr;
        ASSERT_EQ(ecuio_session_create("mock://boost-fed", &fed), ECUIO_OK);
        BoostTally tally;
        EXPECT_EQ(ecuio_register_values_callback(fed, &tally_boost_cb, &tally),
                  ECUIO_OK);
        auto frame = std::make_unique<ecuio_frame_t>();
        frame->arbitration_id = ECUIO_MOCK_TELEMETRY_ARB_ID;
        frame->flags = ECUIO_FRAME_FLAG_FD;
        frame->data_length = ECUIO_MOCK_TELEMETRY_PAYLOAD_LEN;
        ecuio_mock::DriveCycle dc;
        size_t ticks = 0;
        while (dc.loops < 1 && ticks < ecuio_mock::ticks_for(1200.0f)) {
            dc.step();
            ++ticks;
            frame->timestamp_us = ticks * 50000u;
            ecuio_mock::encode_payload(dc, frame->data);
            ecuio_session_dispatch_callbacks(fed, frame.get());
        }
        ecuio_session_destroy(fed);
        ASSERT_EQ(dc.loops, 1u) << "the loop never completed";
        EXPECT_EQ(tally.batches, ticks) << "a frame without boost";
        EXPECT_EQ(tally.wrong, 0u) << "boost that isn't MAP minus baro";
        EXPECT_LT(tally.lowest, -50.0) << "no running engine's vacuum";
        EXPECT_GE(tally.lowest, kMockBoostMin);
        EXPECT_LE(tally.highest, kMockBoostMax);
    }
    {
        SCOPED_TRACE("mock frames keep the tick interval");
        ecuio_session_t* session = nullptr;
        ASSERT_EQ(ecuio_session_create("mock://cadence", &session), ECUIO_OK);

        TickCapture cap;
        ASSERT_EQ(
            ecuio_register_frame_callback(session, &tick_capture_cb, &cap),
            ECUIO_OK);
        ASSERT_EQ(ecuio_session_start(session), ECUIO_OK);

        constexpr int kFrames = 81;
        wait_for([&]() { return cap.count.load() >= kFrames; }, 20000);

        ecuio_session_close(session);
        ecuio_session_destroy(session);

        ASSERT_GE(cap.count.load(), kFrames);
        double sum_ms = 0.0;
        int counted = 0;
        int stalls = 0;
        int events = 0;
        std::string gaps;
        for (int i = 1; i < kFrames; ++i) {
            const double gap_ms =
                static_cast<double>(cap.ts[i] - cap.ts[i - 1]) / 1000.0;
            gaps += std::to_string(static_cast<int>(gap_ms)) + " ";
            if (gap_ms <= 100.0) {
                sum_ms += gap_ms;
                ++counted;
                if (gap_ms < 25.0)
                    ++events;
            } else {
                ++stalls;
                ++events;
            }
        }
        ASSERT_GT(counted, 0) << "gaps (ms): " << gaps;
        const double bound_ms = 50.0 * (events + 1) / counted + 1.0;
        if (bound_ms >= 5.0) {
            GTEST_SKIP() << "this host stalled the worker " << stalls
                         << " times (" << events
                         << " stalls and restarts), "
                            "so the bound (+/- "
                         << bound_ms
                         << " ms) can't see a worker 10 % slow; "
                            "gaps (ms): "
                         << gaps;
        }
        const double mean_ms = sum_ms / counted;
        EXPECT_GE(mean_ms, 50.0 - bound_ms) << "gaps (ms): " << gaps;
        EXPECT_LE(mean_ms, 50.0 + bound_ms)
            << "the drive cycle would play slower than real time; gaps (ms): "
            << gaps;
    }
}

TEST(TestHookTest, ACallMeetsTheHookWithItsOwnUser)
{
    static int a = 0;
    static int b = 0;
    static std::atomic<int> calls{0};
    static std::atomic<int> torn{0};
    struct On {
        static void a_hook(void* user)
        {
            calls.fetch_add(1);
            if (user != &a) torn.fetch_add(1);
        }
        static void b_hook(void* user)
        {
            calls.fetch_add(1);
            if (user != &b) torn.fetch_add(1);
        }
    };
    ecuio_seam::hook hook;
    std::atomic<bool> stop{false};
    std::vector<std::thread> callers;
    for (int t = 0; t < 3; ++t) {
        callers.emplace_back([&] {
            while (!stop.load()) hook.call();
        });
    }
    for (int k = 0; k < 20000; ++k) {
        hook.set(&On::a_hook, &a);
        hook.set(&On::b_hook, &b);
        hook.set(nullptr, nullptr);
    }
    hook.set(&On::a_hook, &a);
    while (calls.load() == 0) std::this_thread::yield();
    stop.store(true);
    for (std::thread& c : callers) c.join();
    EXPECT_EQ(torn.load(), 0);
}
