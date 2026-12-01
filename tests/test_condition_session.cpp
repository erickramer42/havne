// File/layer: tests/test_condition_session.cpp | test_core, Qt-free, C++17
// Testing: UNIT: ConditionSessionTest (test_core)
//
// Conditions attached to a session (ADR-0063 sections 3 and 6): the
// attach and its swap, the states, the callback's place after the values
// callback, the pull queue's third kind, link terms. Most cases never
// start the session and feed it frames through
// ecuio_session_dispatch_callbacks and link changes through
// ecuio_session_dispatch_link, so each case is the worker and every time
// is its own; the swap under a running worker, the recorder and the
// replay run the mock for real. A mock session judges no link: the link
// cases set session.h's judges_link as a transport's attach does.

#include "test_condition_session_support.h"

namespace {

/* ecuio_session_test_after_conditions_handover for a scope */
struct AfterHandover {
    AfterHandover(void (*hook)(void*), void* user)
    {
        ecuio_session_test_after_conditions_handover(hook, user);
    }
    ~AfterHandover()
    {
        ecuio_session_test_after_conditions_handover(nullptr, nullptr);
    }
    AfterHandover(const AfterHandover&) = delete;
    AfterHandover& operator=(const AfterHandover&) = delete;
};

} // namespace

TEST(ConditionSessionTest, AnAttachBindsTheSetAndPublishesItsStates)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    uint32_t count = 99;
    EXPECT_EQ(ecuio_session_get_condition_states(s.s, nullptr, 0, &count),
              ECUIO_OK);
    EXPECT_EQ(count, 0u) << "no set attached";

    ASSERT_EQ(
        attach(s.s, condition(0, rpm(R"("above":3000)")) + "," +
                        condition(1, R"({"link":"not_ok"})") + "," +
                        condition(2, R"({"check":"gap"})") + "," +
                        condition(3, R"({"signal":["id:1001"],"equals":1})")),
        ECUIO_OK);
    std::vector<ecuio_condition_state_t> st = states_of(s.s);
    ASSERT_EQ(st.size(), size_t{4});
    EXPECT_EQ(st[0].state, ECUIO_CONDITION_OFF);
    EXPECT_EQ(st[0].flags, ECUIO_CONDITION_STALE)
        << "OFF and stale before a frame";
    EXPECT_EQ(st[0].generation, 1u);
    EXPECT_EQ(st[0].since_us, 0u);
    EXPECT_EQ(st[0].reserved[0], 0u);
    EXPECT_EQ(st[0].reserved[1], 0u);
    EXPECT_EQ(st[1].flags, ECUIO_CONDITION_UNAVAILABLE);
    EXPECT_EQ(st[1].why, ECUIO_CONDITION_WHY_NO_LINK);
    EXPECT_EQ(st[2].why, ECUIO_CONDITION_WHY_NO_CHECK);
    EXPECT_EQ(st[3].why, ECUIO_CONDITION_WHY_NO_SIGNAL)
        << "the mock's id, on obd2";

    /* The serial ports' contract: all counted, the first capacity copied */
    ecuio_condition_state_t two[2];
    std::memset(two, 0x5A, sizeof two);
    EXPECT_EQ(ecuio_session_get_condition_states(s.s, two, 1, &count),
              ECUIO_OK);
    EXPECT_EQ(count, 4u);
    EXPECT_EQ(two[0].generation, 1u);
    EXPECT_EQ(two[1].generation, 0x5A5A5A5Au)
        << "past the capacity is untouched";

    /* A frame changes the one it judges */
    engine_speed(s.s, 1, 3500);
    st = states_of(s.s);
    EXPECT_EQ(st[0].state, ECUIO_CONDITION_ON);
    EXPECT_EQ(st[0].flags, 0u);
    EXPECT_EQ(st[0].since_us, kSecond);
    EXPECT_EQ(st[0].fired, 1u);
    EXPECT_EQ(st[0].value, 3500.0);
    EXPECT_EQ(st[1].flags, ECUIO_CONDITION_UNAVAILABLE);

    /* A NULL set takes the conditions away, and is a generation too */
    EXPECT_EQ(ecuio_session_set_conditions(s.s, nullptr, nullptr), ECUIO_OK);
    EXPECT_EQ(states_of(s.s).size(), size_t{0});
    ASSERT_EQ(attach(s.s, condition(0, rpm(R"("above":3000)"))), ECUIO_OK);
    EXPECT_EQ(states_of(s.s)[0].generation, 3u);

    /* Refusals leave what is attached alone */
    EXPECT_EQ(ecuio_session_set_conditions(nullptr, nullptr, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_condition_states(nullptr, nullptr, 0, &count),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_condition_states(s.s, nullptr, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_condition_states(s.s, nullptr, 1, &count),
              ECUIO_ERR_NULL_ARGUMENT);
    const std::string file_json =
        R"({"havne_signals":1,"name":"Other set","source":{"name":"t"},)"
        R"("ecus":[{"id":"pcm","rx":"7E8"}],"signals":[{"key":"a","name":"A",)"
        R"("read":{"service":"22","number":"D100"},"field":{"byte":0}}]})";
    ecuio_signal_file_t* file = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(file_json.data(), file_json.size(), &file),
              ECUIO_OK);
    EXPECT_EQ(attach(s.s, condition(0, rpm(R"("above":1)")), file),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_NE(std::string(ecuio_last_error_detail()).find("signal file"),
              std::string::npos);
    ecuio_signal_file_free(file);
    EXPECT_EQ(states_of(s.s)[0].generation, 3u);

    /* After the close the states still read; a new set is refused */
    EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    EXPECT_EQ(attach(s.s, condition(0, rpm(R"("above":1)"))),
              ECUIO_ERR_SESSION_CLOSED);
    EXPECT_EQ(states_of(s.s).size(), size_t{1});
    /* A callback isn't taken after the close; taking one away still is */
    Seen seen;
    EXPECT_EQ(ecuio_register_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_ERR_SESSION_CLOSED);
    EXPECT_EQ(ecuio_unregister_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_OK);
}

TEST(ConditionSessionTest, AFramesEventsFollowItsValuesInOneCall)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Seen seen;
    ASSERT_EQ(ecuio_register_frame_callback(s.s, on_frame, &seen), ECUIO_OK);
    ASSERT_EQ(ecuio_register_values_callback(s.s, on_values, &seen), ECUIO_OK);
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_OK);
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_OK)
        << "the same pair twice is one";
    ASSERT_EQ(attach(s.s, condition(0, rpm(R"("above":3000)"), R"(,"for":1)") +
                              "," + condition(1, rpm(R"("below":9000)"))),
              ECUIO_OK);
    engine_speed(s.s, 1, 3500);
    EXPECT_EQ(seen.text(), "frame 1000000\nvalues 1000000\n"
                           "events [1000000 g1 c0 off t0 v3500] "
                           "[1000000 g1 c1 on fired t0 v3500]");
    /* A frame with nothing for the conditions: no call */
    reply(s.s, 1.5, 0x0D, 50);
    EXPECT_EQ(seen.text(), "frame 1500000\nvalues 1500000");
    /* A deadline's event comes after the values of the frame that
     * settled it, stamped earlier than them, with that frame's own */
    engine_speed(s.s, 5.5, 9500);
    EXPECT_EQ(seen.text(), "frame 5500000\nvalues 5500000\n"
                           "events [2000000 g1 c0 on fired t0 v3500] "
                           "[4000000 g1 c0 on stale t0 v3500] "
                           "[4000000 g1 c1 on stale t0 v3500] "
                           "[5500000 g1 c0 on t0 v9500] "
                           "[5500000 g1 c1 off t0 v9500]");
    /* A frame that decodes nothing still settles what is due: engine
     * speed's 4.5 s gap bounds its sample at 13.5 s, to 19 s */
    static ecuio_frame_t other;
    std::memset(&other, 0, sizeof other);
    other.arbitration_id = 0x123;
    other.timestamp_us = 19500000;
    other.data_length = 2;
    ecuio_session_dispatch_callbacks(s.s, &other);
    EXPECT_EQ(seen.text(), "frame 19500000\n"
                           "events [19000000 g1 c0 on stale t0 v9500] "
                           "[19000000 g1 c1 off stale t0 v9500]");

    EXPECT_EQ(ecuio_unregister_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_OK);
    EXPECT_EQ(ecuio_unregister_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_OK)
        << "idempotent";
    engine_speed(s.s, 20, 100);
    EXPECT_EQ(seen.text(), "frame 20000000\nvalues 20000000");
    EXPECT_EQ(states_of(s.s)[0].state, ECUIO_CONDITION_OFF)
        << "judged with no callback";
    EXPECT_EQ(ecuio_register_conditions_callback(nullptr, on_conditions, &seen),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_register_conditions_callback(s.s, nullptr, &seen),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(
        ecuio_unregister_conditions_callback(nullptr, on_conditions, &seen),
        ECUIO_ERR_NULL_ARGUMENT);
}

TEST(ConditionSessionTest, AConditionsQueueTakesEachEvent)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    ecuio_queue_t* none = nullptr;
    EXPECT_EQ(ecuio_queue_open(s.s, ECUIO_QUEUE_CONDITIONS, 0, &none),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_queue_open(s.s, ECUIO_QUEUE_CONDITIONS,
                               ECUIO_QUEUE_MAX_CONDITIONS + 1, &none),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_queue_open(s.s, 4, 8, &none), ECUIO_ERR_INVALID_ARGUMENT);
    ecuio_queue_t* q = nullptr;
    ASSERT_EQ(ecuio_queue_open(s.s, ECUIO_QUEUE_CONDITIONS, 3, &q), ECUIO_OK);
    ecuio_queue_t* frames = nullptr;
    ASSERT_EQ(ecuio_queue_open(s.s, ECUIO_QUEUE_FRAMES, 4, &frames), ECUIO_OK);

    ecuio_condition_event_t got[8];
    uint32_t count = 99;
    uint64_t dropped = 99;
    EXPECT_EQ(ecuio_queue_read_conditions(q, got, 8, &count, &dropped, 0),
              ECUIO_OK);
    EXPECT_EQ(count, 0u);
    EXPECT_EQ(dropped, 0u);
    /* The kind is the queue's own */
    ecuio_frame_t* frame_out = nullptr;
    static ecuio_frame_t one_frame;
    frame_out = &one_frame;
    EXPECT_EQ(ecuio_queue_read_frames(q, frame_out, 1, &count, &dropped, 0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_queue_read_conditions(frames, got, 8, &count, &dropped, 0),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_queue_read_conditions(nullptr, got, 8, &count, &dropped, 0),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_queue_read_conditions(q, nullptr, 8, &count, &dropped, 0),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_queue_read_conditions(q, got, 8, nullptr, &dropped, 0),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_queue_read_conditions(q, got, 8, &count, nullptr, 0),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_queue_read_conditions(q, got, 0, &count, &dropped, 0),
              ECUIO_ERR_INVALID_ARGUMENT);

    ASSERT_EQ(attach(s.s, condition(0, rpm(R"("above":3000)"))), ECUIO_OK);
    engine_speed(s.s, 1, 100);
    engine_speed(s.s, 2, 3500);
    ASSERT_EQ(ecuio_queue_read_conditions(q, got, 8, &count, &dropped, 0),
              ECUIO_OK);
    ASSERT_EQ(count, 2u);
    EXPECT_EQ(event_text(got[0]), "1000000 g1 c0 off t0 v100");
    EXPECT_EQ(event_text(got[1]), "2000000 g1 c0 on fired t0 v3500");
    EXPECT_EQ(got[1].reserved, 0u);

    /* A full queue drops its oldest and counts it */
    for (int i = 0; i < 5; ++i) {
        engine_speed(s.s, 3 + i, i % 2 == 0 ? 100 : 3500);
    }
    ASSERT_EQ(ecuio_queue_read_conditions(q, got, 8, &count, &dropped, 0),
              ECUIO_OK);
    ASSERT_EQ(count, 3u);
    EXPECT_EQ(dropped, 2u);
    EXPECT_EQ(event_text(got[0]), "5000000 g1 c0 off t0 v100");
    EXPECT_EQ(event_text(got[2]), "7000000 g1 c0 off t0 v100");

    /* What waits at the close is still read, then the queue has ended */
    engine_speed(s.s, 9, 3500);
    EXPECT_EQ(ecuio_session_close(s.s), ECUIO_OK);
    ASSERT_EQ(ecuio_queue_read_conditions(q, got, 8, &count, &dropped, 0),
              ECUIO_OK);
    EXPECT_EQ(count, 1u);
    EXPECT_EQ(ecuio_queue_read_conditions(q, got, 8, &count, &dropped, 0),
              ECUIO_ERR_SESSION_CLOSED);
    ecuio_queue_close(q);
    ecuio_queue_close(frames);
}

/* Fuel pressure (PID 0A), which the mock under obd2 lists unsupported */
std::string fuel_pressure()
{
    return R"({"signal":["obd2.pid_0a"],"unit":"kPa","above":1})";
}

/* The states once the running session has marked condition 0, within 5 s */
std::vector<ecuio_condition_state_t> marked(ecuio_session_t* s)
{
    std::vector<ecuio_condition_state_t> st;
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do {
        st = states_of(s);
        if (st[0].flags == ECUIO_CONDITION_UNAVAILABLE) {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    } while (std::chrono::steady_clock::now() < deadline);
    return st;
}

bool not_received(const ecuio_condition_state_t& st)
{
    return st.flags == ECUIO_CONDITION_UNAVAILABLE &&
           st.why == ECUIO_CONDITION_WHY_NOT_RECEIVED;
}

/* Timing advance (PID 0E), which the demo car never sends and the test
 * can still feed */
std::string timing_advance()
{
    return R"({"signal":["obd2.pid_0e"],"unit":"\u00b0","above":30})";
}

/* An all with a term on a signal the session doesn't get can't turn ON,
 * whatever its other terms read: marked while engine speed reads below
 * its level (OFF), above it (the join unjudged) and below again. A sample
 * of the disclaimed signal itself, with no event (the all stays OFF),
 * ends it: the worker publishes a first sample whether or not it changes
 * a state. */
TEST(ConditionSessionTest,
     AnAllWithATermNeverSampledSaysSoWhateverItsOthersRead)
{
    WorkerHold hold;
    Session s("mock://x?profile=obd2");
    WorkerHold::Release unhold{hold};
    ASSERT_NE(s.s, nullptr);
    ASSERT_EQ(hold.attach(s.s), ECUIO_OK);
    ASSERT_EQ(attach(s.s, condition(0, R"({"all":[)" + rpm(R"("above":3000)") +
                                           "," + fuel_pressure() + "]}")),
              ECUIO_OK);
    ASSERT_EQ(ecuio_session_start(s.s), ECUIO_OK);
    EXPECT_TRUE(not_received(marked(s.s)[0]));
    Seen seen;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_OK);
    ASSERT_TRUE(hold.hold(5000));
    engine_speed(s.s, 1, 800);
    const ecuio_condition_state_t off = states_of(s.s)[0];
    engine_speed(s.s, 2, 3500);
    const ecuio_condition_state_t unjudged = states_of(s.s)[0];
    engine_speed(s.s, 3, 800);
    const std::string before = seen.text();
    reply(s.s, 4, 0x0A, 50); /* 150 kPa */
    const std::string at_sample = seen.text();
    hold.release();
    ASSERT_EQ(ecuio_unregister_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_OK);
    EXPECT_TRUE(not_received(off)) << "judged OFF by engine speed";
    EXPECT_NE(off.since_us, 0u);
    EXPECT_TRUE(not_received(unjudged)) << "engine speed above its level";
    EXPECT_NE(before, "");
    EXPECT_EQ(at_sample, "") << "the sample changed no state";
    const ecuio_condition_state_t sampled = states_of(s.s)[0];
    EXPECT_EQ(sampled.flags & ECUIO_CONDITION_UNAVAILABLE, 0u);
    EXPECT_EQ(sampled.why, ECUIO_CONDITION_WHY_NONE);
}

/* ecuio_session_test_after_dispatch_takes for a scope */
struct AfterTakes {
    AfterTakes(void (*hook)(void*), void* user)
    {
        ecuio_session_test_after_dispatch_takes(hook, user);
    }
    ~AfterTakes() { ecuio_session_test_after_dispatch_takes(nullptr, nullptr); }
    AfterTakes(const AfterTakes&) = delete;
    AfterTakes& operator=(const AfterTakes&) = delete;
};

/* Attaches a set whose condition 0 reads fuel pressure, once */
struct AttachFuel {
    ecuio_session_t* s = nullptr;
    ecuio_status_t status = ECUIO_ERR_INVALID_ARGUMENT;
    bool done = false;
    static void run(void* user)
    {
        auto* a = static_cast<AttachFuel*>(user);
        if (!a->done) {
            a->done = true;
            a->status = attach(a->s, condition(0, fuel_pressure()));
        }
    }
};

/* The worker may take a set and judge a frame before the attach has
 * returned: the states that frame changed are the ones read afterward */
TEST(ConditionSessionTest, AFrameJudgedBeforeTheAttachReturnsShowsInTheStates)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Seen seen;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_OK);
    {
        const AfterHandover hook(
            [](void* user) {
                engine_speed(static_cast<ecuio_session_t*>(user), 1, 3500);
            },
            s.s);
        ASSERT_EQ(attach(s.s, condition(0, rpm(R"("above":3000)")) + "," +
                                  condition(1, rpm(R"("below":500)"))),
                  ECUIO_OK);
    }
    EXPECT_EQ(seen.text(), "events [1000000 g1 c0 on fired t0 v3500] "
                           "[1000000 g1 c1 off t0 v3500]");
    const std::vector<ecuio_condition_state_t> states = states_of(s.s);
    ASSERT_EQ(states.size(), size_t{2});
    EXPECT_EQ(states[0].state, ECUIO_CONDITION_ON);
    EXPECT_EQ(states[0].flags, 0u);
    EXPECT_EQ(states[0].since_us, kSecond);
    EXPECT_EQ(states[0].fired, 1u);
    EXPECT_EQ(states[0].value, 3500.0);
    EXPECT_EQ(states[0].generation, 1u);
    EXPECT_EQ(states[1].state, ECUIO_CONDITION_OFF);
    EXPECT_EQ(states[1].flags, 0u) << "judged, so no longer stale";
    EXPECT_EQ(states[1].generation, 1u);

    /* The same for a set that replaces one: the frame is judged by the
     * new set, and the states are its own */
    {
        const AfterHandover hook(
            [](void* user) {
                engine_speed(static_cast<ecuio_session_t*>(user), 2, 3500);
            },
            s.s);
        ASSERT_EQ(attach(s.s, condition(0, rpm(R"("above":4000)"))), ECUIO_OK);
    }
    EXPECT_EQ(seen.text(), "events [2000000 g2 c0 off t0 v3500]");
    const std::vector<ecuio_condition_state_t> next = states_of(s.s);
    ASSERT_EQ(next.size(), size_t{1});
    EXPECT_EQ(next[0].state, ECUIO_CONDITION_OFF);
    EXPECT_EQ(next[0].flags, 0u);
    EXPECT_EQ(next[0].since_us, 2 * kSecond);
    EXPECT_EQ(next[0].generation, 2u);
}
