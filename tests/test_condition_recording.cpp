// File/layer: tests/test_condition_recording.cpp | test_core, Qt-free, C++17
// Testing: UNIT: ConditionRecordingTest (test_core)
//
// A session's conditions and its recording (ADR-0063 section 8): the set
// copied beside the recording, a cond line for each event, the states held
// when a recording begins mid-session, the carry past a full ring, the
// markers, a set that never changes under a recorder that is attaching
// or attached, the reader giving the events back and a folder export
// keeping them. Sessions are never started, so each case is the worker
// and every session time its own.

#include "test_condition_recording_support.h"

namespace {

/* A set of one condition on engine speed, keyed key */
ecuio_status_t attach(ecuio_session_t* s, const std::string& key)
{
    return attach_json(s, set_of(on_rpm(key, R"("above":2000)")));
}

uint32_t generation_of(ecuio_session_t* s)
{
    ecuio_condition_state_t state{};
    uint32_t count = 0;
    EXPECT_EQ(ecuio_session_get_condition_states(s, &state, 1, &count),
              ECUIO_OK);
    EXPECT_EQ(count, 1u);
    return state.generation;
}

/* frames.csv's host_us by each row's session time */
std::map<uint64_t, uint64_t> frame_hosts(const fs::path& folder)
{
    std::map<uint64_t, uint64_t> out;
    for (const std::string& l : lines_of(folder / "frames.csv")) {
        const size_t a = l.find(',');
        const size_t b = l.find(',', a + 1);
        if (a == std::string::npos || b == std::string::npos ||
            l.compare(0, a, "host_us") == 0) {
            continue;
        }
        out[std::stoull(l.substr(a + 1, b - a - 1))] =
            std::stoull(l.substr(0, a));
    }
    return out;
}

/* ecuio_session_test_before_record_attach for a scope */
struct BeforeAttach {
    BeforeAttach(void (*hook)(void*), void* user)
    {
        ecuio_session_test_before_record_attach(hook, user);
    }
    ~BeforeAttach()
    {
        ecuio_session_test_before_record_attach(nullptr, nullptr);
    }
    BeforeAttach(const BeforeAttach&) = delete;
    BeforeAttach& operator=(const BeforeAttach&) = delete;
};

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

/* A set attached from another thread while the recorder attaches */
struct Rival {
    ecuio_session_t* session = nullptr;
    std::thread thread;
    std::atomic<int> rc{-1};
    std::atomic<bool> returned_in_the_hook{false};
};

void attach_from_a_rival(void* user)
{
    Rival* r = static_cast<Rival*>(user);
    r->thread = std::thread([r] { r->rc.store(attach(r->session, "b")); });
    /* Long enough for an attach that doesn't wait to return many times
     * over; one that waits for the link's mutex is still waiting. A check
     * that nothing happens can't poll: under load the mutant may pass. */
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    r->returned_in_the_hook.store(r->rc.load() != -1);
}

} // namespace

TEST(ConditionRecordingTest, ASetAttachedDuringARecordersAttachIsRefused)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    ASSERT_EQ(attach(s.s, "a"), ECUIO_OK);
    ASSERT_EQ(generation_of(s.s), 1u);

    Root root;
    ecuio_recorder_t* recorder = open_recorder(root);
    ASSERT_NE(recorder, nullptr);
    Rival rival;
    rival.session = s.s;
    {
        BeforeAttach hook(attach_from_a_rival, &rival);
        EXPECT_EQ(ecuio_session_record(s.s, recorder), ECUIO_OK)
            << ecuio_last_error_detail();
    }
    rival.thread.join();
    EXPECT_FALSE(rival.returned_in_the_hook.load())
        << "the set's attach didn't wait for the recorder's";
    EXPECT_EQ(rival.rc.load(), ECUIO_ERR_IN_USE)
        << "a set changed under an attaching recorder";
    EXPECT_EQ(generation_of(s.s), 1u)
        << "the session judges another set than the recording's";
    EXPECT_EQ(ecuio_recorder_close(recorder, "done"), ECUIO_OK);
}

TEST(ConditionRecordingTest, ASessionWithNoSetRecordsNoConditions)
{
    for (const bool removed : {false, true}) {
        Recorded r(removed ? set_of(on_rpm("high", R"("above":2000)")) : "");
        ASSERT_NE(r.recorder, nullptr);
        if (removed) {
            ASSERT_EQ(
                ecuio_session_set_conditions(r.session.s, nullptr, nullptr),
                ECUIO_OK);
        }
        r.record();
        engine_speed(r.session.s, 1000000, 3000);
        r.close();
        EXPECT_FALSE(fs::exists(r.folder / "conditions.json")) << removed;
        for (const std::string& l : lines_of(r.folder / "events.log")) {
            EXPECT_NE(l.rfind("conditions  ", 0), 0u) << removed;
        }
        EXPECT_TRUE(kind_lines(r.folder, "cond").empty()) << removed;
    }
}

namespace {

/* Attaches set b and a recorder from inside a frame that took set a */
struct Overtaken {
    ecuio_session_t* session = nullptr;
    ecuio_recorder_t* recorder = nullptr;
    bool done = false;
    ecuio_status_t set_rc = ECUIO_OK;
    ecuio_status_t record_rc = ECUIO_OK;
};

void attach_b_and_a_recorder(void* user)
{
    Overtaken* o = static_cast<Overtaken*>(user);
    if (o->done) {
        return;
    }
    o->done = true;
    o->set_rc = attach(o->session, "b");
    o->record_rc = ecuio_session_record(o->session, o->recorder);
}

} // namespace

TEST(ConditionRecordingTest,
     AFrameJudgedByTheSetBeforeWritesNothingIntoTheRecording)
{
    Recorded r(set_of(on_rpm("a", R"("above":2000)")));
    ASSERT_NE(r.recorder, nullptr);
    Overtaken o;
    o.session = r.session.s;
    o.recorder = r.recorder;
    {
        AfterTakes hook(attach_b_and_a_recorder, &o);
        engine_speed(r.session.s, 1000000, 3000);
    }
    ASSERT_TRUE(o.done);
    ASSERT_EQ(o.set_rc, ECUIO_OK);
    ASSERT_EQ(o.record_rc, ECUIO_OK);
    ASSERT_EQ(r.events.all.size(), 1u) << "set a judged the frame";
    EXPECT_EQ(r.events.all[0].generation, 1u);
    engine_speed(r.session.s, 2000000, 3000);
    r.close();

    const std::vector<Cond> lines = cond_lines(r.folder);
    ASSERT_EQ(lines.size(), 1u)
        << "only the frame set b judged is in b's recording";
    EXPECT_EQ(lines[0].key, "b");
    EXPECT_EQ(lines[0].t_us, 2000000u);
    EXPECT_EQ(lines[0].flags, "fired");
}

TEST(ConditionRecordingTest,
     AnEventFasterThanRealTimeIsNeverBeforeTheFrameBefore)
{
    Recorded r(set_of(on_rpm("high", R"("above":2000)")));
    ASSERT_NE(r.recorder, nullptr);
    r.record();
    /* Host time past the attach, so the frame's time can't read 0 */
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    engine_speed(r.session.s, 1000000, 3000);
    /* A minute of session time at once, as a replay at max: the stale
     * event at 4 s lies far further back than the host time since */
    engine_speed(r.session.s, 61000000, 3000);
    r.close();

    const std::vector<Cond> lines = cond_lines(r.folder);
    const std::map<uint64_t, uint64_t> hosts = frame_hosts(r.folder);
    ASSERT_EQ(hosts.count(1000000), 1u);
    ASSERT_GE(hosts.at(1000000), 50000u);
    ASSERT_EQ(lines.size(), 3u) << "fired, stale, then judged again";
    EXPECT_EQ(lines[1].t_us, 4000000u) << "stale at the sample's bound";
    EXPECT_NE(lines[1].flags.find("stale"), std::string::npos);
    EXPECT_EQ(lines[1].host_us, hosts.at(1000000))
        << "no earlier than the frame before it, not 0";
    for (size_t i = 1; i < lines.size(); ++i) {
        EXPECT_GE(lines[i].host_us, lines[i - 1].host_us) << i;
    }
}
