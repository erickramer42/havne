// File/layer: tests/test_condition_session_link.cpp | test_core, Qt-free, C++17
// Testing: UNIT: ConditionSessionTest (test_core)

#include "test_condition_session_support.h"

/* ---- Link terms (ADR-0063 step 6) ---- */

namespace {

std::string link_term(const char* state)
{
    return std::string(R"({"link":")") + state + R"("})";
}

/* A change of the link as link_set_state makes it: the state published,
 * then judged at a session time */
void link_change(ecuio_session_t* s, double seconds, int32_t state)
{
    s->last_error.store(state);
    ecuio_session_dispatch_link(s, state,
                                static_cast<uint64_t>(seconds * 1e6 + 0.5));
}

const std::string kTimeout = " k" + std::to_string(ECUIO_ERR_VEHICLE_TIMEOUT);

} // namespace

namespace {

} // namespace

/* Judging link changes allocates nothing: the largest set, half its
 * terms on the link, with frames and link changes in turn and a
 * recording taking their events */
TEST(ConditionSessionTest, JudgingLinkChangesAllocatesNothing)
{
    std::string all;
    for (int i = 0; i < static_cast<int>(ECUIO_CONDITION_MAX_CONDITIONS); ++i) {
        const std::string level =
            rpm(R"("above":)" + std::to_string(1000 + 50 * i));
        const std::string four =
            i % 2 == 0 ? R"({"all":[)" + level + "," + link_term("not_ok") +
                             "," + rpm(R"("below":9000,"clear":9100)") + "," +
                             rpm(R"("differs":1)") + "]}"
                       : R"({"any":[)" + level + "," + link_term("timeout") +
                             "," + link_term("hard_failure") + "," +
                             rpm(R"("below":0)") + "]}";
        all += std::string(i == 0 ? "" : ",") +
               condition(i, four, R"(,"for":0.1,"clear_for":0.1,"mark":true)");
    }
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    s.s->judges_link = true;
    const auto count_only = [](const ecuio_condition_event_t*, uint32_t count,
                               void* user) {
        static_cast<std::atomic<uint32_t>*>(user)->fetch_add(count);
    };
    std::atomic<uint32_t> events{0};
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, count_only, &events),
              ECUIO_OK);
    ecuio_queue_t* q = nullptr;
    ASSERT_EQ(ecuio_queue_open(s.s, ECUIO_QUEUE_CONDITIONS, 64, &q), ECUIO_OK);
    ASSERT_EQ(attach(s.s, all), ECUIO_OK);
    Root root;
    ecuio_recorder_t* recorder = open_recorder(root, nullptr);
    ASSERT_NE(recorder, nullptr);
    ASSERT_EQ(ecuio_session_record(s.s, recorder), ECUIO_OK);
    const int32_t states[] = {ECUIO_OK, ECUIO_ERR_VEHICLE_TIMEOUT, ECUIO_OK,
                              ECUIO_ERR_TRANSPORT_HARD_FAILURE,
                              ECUIO_ERR_REQUEST_FAILED};
    /* The first frame takes the set and the recorder's held states, both
     * before the count */
    engine_speed(s.s, 0.5, 900);
    link_change(s.s, 0.6, ECUIO_OK);
    const unsigned long before = news_on_this_thread();
    for (int f = 0; f < 2000; ++f) {
        const double t = 1 + f * 0.11;
        if (f % 4 == 3) {
            link_change(s.s, t, states[(f / 4) % 5]);
        } else {
            engine_speed(s.s, t, static_cast<unsigned>(f * 977 % 9000));
        }
    }
    EXPECT_EQ(news_on_this_thread() - before, 0ul);
    EXPECT_GT(events.load(), 1000u) << "the changes cross many levels";
    EXPECT_EQ(ecuio_recorder_close(recorder, "the test ended"), ECUIO_OK);
    ecuio_queue_close(q);
}

/* A recording begun while a link condition is ON holds that state at its
 * first judgment, a link change's as a frame's */
TEST(ConditionSessionTest,
     ARecordingBegunWithALinkConditionOnHoldsItAtTheNextChange)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    s.s->judges_link = true;
    ASSERT_EQ(attach(s.s, condition(0, link_term("not_ok"))), ECUIO_OK);
    link_change(s.s, 1, ECUIO_ERR_VEHICLE_TIMEOUT);
    ASSERT_EQ(states_of(s.s)[0].state, ECUIO_CONDITION_ON);
    Root root;
    std::string folder;
    ecuio_recorder_t* recorder = open_recorder(root, &folder);
    ASSERT_NE(recorder, nullptr);
    ASSERT_EQ(ecuio_session_record(s.s, recorder), ECUIO_OK);
    link_change(s.s, 2, ECUIO_OK);
    EXPECT_EQ(ecuio_recorder_close(recorder, "the test ended"), ECUIO_OK);
    std::vector<std::string> conds;
    std::ifstream log(fs::u8path(folder) / "events.log");
    std::string line;
    while (std::getline(log, line)) {
        const size_t at = line.find("  cond  ");
        if (at != std::string::npos) {
            const std::string f = line.substr(at + 8);
            conds.push_back(f.substr(0, f.find(',', f.find(',', 3) + 1)));
        }
    }
    const std::vector<std::string> want = {"c0,on,held", "c0,off,"};
    EXPECT_EQ(conds, want);
}

/* A transport that counts its frames on the adapter's clock gives link
 * health its last frame's times: a change is stamped on that clock, the
 * last frame's time plus the host's since it came */
TEST(ConditionSessionTest, ALinkChangeIsStampedOnTheFramesClock)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    s.s->judges_link = true;
    Seen seen;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, on_conditions, &seen),
              ECUIO_OK);
    ASSERT_EQ(attach(s.s, condition(0, link_term("hard_failure"))), ECUIO_OK);
    const host_clock::time_point epoch = host_clock::now();
    const uint64_t frame_us = 50 * kSecond; /* the adapter's clock, ahead */
    const uint64_t frame_host_us = 0;       /* came at the epoch */
    link_health h(s.s->last_error, s.s->error_count, s.s->record_link.get(),
                  s.s, epoch, &frame_us, &frame_host_us);
    link_on_read(h, true, false, false);
    const uint64_t since = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            host_clock::now() - epoch)
            .count());
    std::lock_guard<std::mutex> lock(seen.m);
    ASSERT_EQ(seen.events.size(), 1u);
    EXPECT_GE(seen.events[0].timestamp_us, frame_us);
    EXPECT_LE(seen.events[0].timestamp_us, frame_us + since);
}

/* A deadline a link change settles goes in a recording no earlier than
 * the link line it follows, though its own time is before it */
TEST(ConditionSessionTest, ADeadlineALinkChangeSettlesFollowsTheLinksLine)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    s.s->judges_link = true;
    ASSERT_EQ(
        attach(s.s, condition(0, rpm(R"("above":3000)"), R"(,"for":0.02)") +
                        "," + condition(1, link_term("hard_failure"))),
        ECUIO_OK);
    Root root;
    std::string folder;
    ecuio_recorder_t* recorder = open_recorder(root, &folder);
    ASSERT_NE(recorder, nullptr);
    ASSERT_EQ(ecuio_session_record(s.s, recorder), ECUIO_OK);
    /* The session's clock 1 s ahead of the host's since its epoch */
    const host_clock::time_point epoch = host_clock::now();
    const uint64_t frame_us = kSecond;
    const uint64_t frame_host_us = 0;
    link_health h(s.s->last_error, s.s->error_count, s.s->record_link.get(),
                  s.s, epoch, &frame_us, &frame_host_us);
    engine_speed(s.s, 1, 3500);
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    link_on_read(h, true, false, false);
    EXPECT_EQ(ecuio_recorder_close(recorder, "the test ended"), ECUIO_OK);
    std::vector<std::pair<double, std::string>> lines;
    std::ifstream log(fs::u8path(folder) / "events.log");
    std::string line;
    bool body = false;
    while (std::getline(log, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            body = true;
            continue;
        }
        /* "<clock>  +<seconds>  <kind>  <text>" */
        const size_t at = line.find("  +");
        const size_t gap =
            at == std::string::npos ? at : line.find("  ", at + 3);
        if (!body || gap == std::string::npos) {
            continue;
        }
        const std::string kind = line.substr(gap + 2, 4);
        if (kind == "link" || kind == "cond") {
            lines.emplace_back(
                std::stod(line.substr(at + 3, gap - at - 3)),
                kind + (line.find("c0,on,") != std::string::npos ? " c0" : ""));
        }
    }
    ASSERT_GE(lines.size(), 2u);
    bool c0 = false;
    for (size_t i = 1; i < lines.size(); ++i) {
        EXPECT_GE(lines[i].first, lines[i - 1].first)
            << lines[i].second << " before the line ahead of it";
        c0 = c0 || lines[i].second == "cond c0";
    }
    EXPECT_TRUE(c0) << "the hold's deadline settled at the change";
}
