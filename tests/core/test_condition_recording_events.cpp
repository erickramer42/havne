
#include "test_condition_recording_support.h"

namespace {
std::vector<std::string> lost_lines(const fs::path& folder)
{
    std::vector<std::string> out;
    for (const std::string& l : kind_lines(folder, "drop")) {
        if (l.rfind("the recording lost ", 0) == 0) {
            out.push_back(l);
        }
    }
    return out;
}

std::string lost_line(uint64_t n)
{
    return "the recording lost " + std::to_string(n) +
           (n == 1 ? " condition event" : " condition events") +
           ": the disk fell behind";
}

uint64_t events_lost_read(const fs::path& folder)
{
    ecuio_recording_t* rec = nullptr;
    EXPECT_EQ(ecuio_recording_open(folder.generic_u8string().c_str(), nullptr,
                                   nullptr, &rec),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_recording_conditions_t c{};
    EXPECT_EQ(ecuio_recording_get_conditions(rec, &c), ECUIO_OK);
    ecuio_recording_close(rec);
    return c.events_lost;
}
} // namespace

TEST(ConditionRecordingTest, ChangesPastTheCarryAreCountedLost)
{
    for (const bool through_the_ring : {true, false}) {
        SCOPED_TRACE(through_the_ring ? "through the ring" : "at the close");
        Recorded r(set_of(on_rpm("flip", R"("above":2000)")), 4096);
        ASSERT_NE(r.recorder, nullptr);
        r.record();
        ecuio_recorder_test_hold(r.recorder, 1);
        constexpr int kFrames = 600;
        for (int i = 0; i < kFrames; ++i) {
            engine_speed(r.session.s, 1000000 + i * 10000u,
                         i % 2 == 0 ? 3000 : 1000);
        }
        const uint64_t lost = r.state().conditions_lost;
        EXPECT_GT(lost, 0u);
        if (through_the_ring) {
            ecuio_recorder_test_hold(r.recorder, 0);
            for (int i = 0; i < 4; ++i) {
                r.drained();
                engine_speed(r.session.s, 8000000 + i * 10000u,
                             i % 2 == 0 ? 3000 : 1000);
            }
            r.drained();
            EXPECT_EQ(r.state().conditions_lost, lost) << "nothing more lost";
        }
        r.close();

        const std::vector<Cond> lines = cond_lines(r.folder);
        EXPECT_EQ(lines.size() + lost, r.events.all.size());
        EXPECT_GE(lines.size(), 256u) << "the carry, and what the ring held";
        EXPECT_EQ(lost_lines(r.folder),
                  std::vector<std::string>{lost_line(lost)});
        EXPECT_EQ(events_lost_read(r.folder), lost)
            << "the reader counts what the recorder said";
        size_t at = 0;
        for (const Cond& c : lines) {
            while (at < r.events.all.size() &&
                   r.events.all[at].timestamp_us != c.t_us) {
                ++at;
            }
            ASSERT_LT(at, r.events.all.size())
                << "a line at " << c.t_us
                << " the session never gave, or out of order";
        }
    }
}

TEST(ConditionRecordingTest, ALinkTransitionFollowsTheEventsCarriedBeforeIt)
{
    Recorded r(set_of(on_rpm("flip", R"("above":2000)")), 4096);
    ASSERT_NE(r.recorder, nullptr);
    r.record();
    ecuio_recorder_test_hold(r.recorder, 1);
    for (int i = 0; i < 200; ++i) {
        engine_speed(r.session.s, 1000000 + i * 10000u,
                     i % 2 == 0 ? 3000 : 1000);
    }
    ecuio_recorder_test_hold(r.recorder, 0);
    r.drained();
    ecuio_record_link_state(r.session.s->record_link.get(),
                            ECUIO_ERR_VEHICLE_TIMEOUT, 0);
    r.close();

    size_t last_cond = 0;
    size_t link = 0;
    const std::vector<std::string> log = lines_of(r.folder / "events.log");
    for (size_t i = 0; i < log.size(); ++i) {
        const size_t at = log[i].find("  cond  ");
        last_cond = at != std::string::npos && at < 24 ? i : last_cond;
        link =
            log[i].find("  link  vehicle not responding") != std::string::npos
                ? i
                : link;
    }
    ASSERT_NE(link, 0u) << "the transition is written";
    EXPECT_EQ(cond_lines(r.folder).size(), r.events.all.size());
    EXPECT_GT(link, last_cond)
        << "a cond line carried from before the transition comes after it";
}

TEST(ConditionRecordingTest, TheReaderGivesEachEventTheSessionGave)
{
    const std::string json =
        set_of(R"({"key":"high","name":"High revs","mark":true,)"
               R"("when":{"signal":["obd2.rpm"],"unit":"RPM",)"
               R"("above":2000}},)" +
               on_rpm("low", R"("below":1500)"));
    Recorded r(json);
    ASSERT_NE(r.recorder, nullptr);
    engine_speed(r.session.s, 1000000, 3000);
    r.record();
    engine_speed(r.session.s, 2000000, 3100);
    engine_speed(r.session.s, 3000000, 1000);
    engine_speed(r.session.s, 4000000, 3200);
    r.close();

    std::vector<ecuio_condition_event_t> given;
    for (const ecuio_condition_event_t& e : r.events.all) {
        if (e.timestamp_us >= 2000000) {
            given.push_back(e);
        }
    }
    ASSERT_EQ(given.size(), 4u) << "two changes at 3 s and two at 4 s";
    const std::vector<Cond> lines = cond_lines(r.folder);
    ASSERT_EQ(lines.size(), given.size() + 1) << "a held line first";
    const std::string folder = r.folder.generic_u8string();

    for (int frames = 0; frames < 2; ++frames) {
        ecuio_recording_t* rec = nullptr;
        ASSERT_EQ(frames == 0 ? ecuio_recording_open(folder.c_str(), nullptr,
                                                     nullptr, &rec)
                              : ecuio_recording_open_frames(
                                    folder.c_str(), ecuio_obd2_signal_set(),
                                    nullptr, nullptr, &rec),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        ecuio_recording_info_t info{};
        ASSERT_EQ(ecuio_recording_get_info(rec, &info), ECUIO_OK);
        EXPECT_EQ(info.condition_events, lines.size()) << frames;
        ecuio_recording_conditions_t c{};
        ASSERT_EQ(ecuio_recording_get_conditions(rec, &c), ECUIO_OK);
        EXPECT_EQ(c.flags, ECUIO_RECORDING_CONDITIONS_NAMED |
                               ECUIO_RECORDING_CONDITIONS_PRESENT |
                               ECUIO_RECORDING_CONDITIONS_MATCH)
            << frames;
        EXPECT_EQ(c.length, json.size());
        EXPECT_EQ(std::string(c.sha256),
                  ecuio_sha256::hex_of(json.data(), json.size()));
        EXPECT_EQ(c.lines_skipped, 0u);

        ecuio_recording_condition_event_t e{};
        ASSERT_EQ(ecuio_recording_get_condition_event(rec, 0, &e), ECUIO_OK);
        EXPECT_STREQ(e.key, "high");
        EXPECT_EQ(e.state, ECUIO_CONDITION_ON);
        EXPECT_EQ(e.flags, ECUIO_CONDITION_HELD);
        EXPECT_EQ(e.timestamp_us, 2000000u);
        EXPECT_EQ(e.host_us, lines[0].host_us);
        for (size_t i = 0; i < given.size(); ++i) {
            const ecuio_condition_event_t& g = given[i];
            ASSERT_EQ(ecuio_recording_get_condition_event(rec, i + 1, &e),
                      ECUIO_OK);
            EXPECT_STREQ(e.key, g.condition == 0 ? "high" : "low") << i;
            EXPECT_EQ(e.state, g.state) << i;
            EXPECT_EQ(e.flags, g.flags) << i;
            EXPECT_EQ(std::memcmp(&e.value, &g.value, sizeof e.value), 0)
                << "the value's bits, " << i;
            EXPECT_EQ(e.term, g.term) << i;
            EXPECT_EQ(e.timestamp_us, g.timestamp_us) << i;
            EXPECT_EQ(e.host_us, lines[i + 1].host_us) << i;
        }
        EXPECT_EQ(ecuio_recording_get_condition_event(rec, lines.size(), &e),
                  ECUIO_ERR_INVALID_ARGUMENT);
        ecuio_recording_close(rec);
    }
}


namespace {
int keep_event(void* user, const ecuio_condition_event_t* e)
{
    static_cast<std::vector<ecuio_condition_event_t>*>(user)->push_back(*e);
    return 0;
}

int stop_at_first(void* user, const ecuio_condition_event_t*)
{
    ++*static_cast<int*>(user);
    return 1;
}
}

TEST(ConditionRecordingTest, ASetJudgedOverTheRecordingGivesTheSessionsEvents)
{
    const std::string json = set_of(on_rpm("high", R"("above":2000)") + "," +
                                    on_rpm("low", R"("below":1500)"));
    Recorded r(json);
    ASSERT_NE(r.recorder, nullptr);
    engine_speed(r.session.s, 1000000, 3000);
    r.record();
    engine_speed(r.session.s, 2000000, 3100);
    engine_speed(r.session.s, 3000000, 1000);
    engine_speed(r.session.s, 4000000, 3200);
    engine_speed(r.session.s, 5000000, 1800);
    r.close();
    std::vector<ecuio_condition_event_t> given;
    for (const ecuio_condition_event_t& e : r.events.all) {
        if (e.timestamp_us >= 3000000) {
            given.push_back(e);
        }
    }
    ASSERT_EQ(given.size(), 5u);
    const std::string folder = r.folder.generic_u8string();
    ecuio_condition_set_t* set = nullptr;
    ASSERT_EQ(ecuio_condition_set_load(json.data(), json.size(), &set),
              ECUIO_OK);

    std::vector<ecuio_condition_event_t> got;
    ecuio_recording_evaluation_t sum{};
    sum.rows = 99;
    ASSERT_EQ(ecuio_recording_evaluate(folder.c_str(), set,
                                       ecuio_obd2_signal_set(), nullptr,
                                       keep_event, &got, &sum),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(sum.rows, 4u) << "the frames recorded: 2 s to 5 s";
    EXPECT_EQ(sum.torn_rows, 0u);
    ASSERT_EQ(got.size(), 7u);
    EXPECT_EQ(sum.events, 7u);
    EXPECT_EQ(sum.fired, 3u) << "high at 2 s and 4 s, low at 3 s";
    EXPECT_EQ(got[0].timestamp_us, 2000000u);
    EXPECT_EQ(got[0].condition, 0u);
    EXPECT_EQ(got[0].state, ECUIO_CONDITION_ON);
    EXPECT_EQ(got[0].flags, ECUIO_CONDITION_FIRED);
    EXPECT_EQ(got[1].condition, 1u);
    EXPECT_EQ(got[1].state, ECUIO_CONDITION_OFF);
    EXPECT_EQ(got[1].flags, 0u);
    for (size_t i = 0; i < given.size(); ++i) {
        const ecuio_condition_event_t& g = given[i];
        const ecuio_condition_event_t& e = got[i + 2];
        EXPECT_EQ(e.timestamp_us, g.timestamp_us) << i;
        EXPECT_EQ(e.condition, g.condition) << i;
        EXPECT_EQ(e.state, g.state) << i;
        EXPECT_EQ(e.flags, g.flags) << i;
        EXPECT_EQ(e.term, g.term) << i;
        EXPECT_EQ(e.value, g.value) << i;
        EXPECT_EQ(e.generation, 0u) << i;
    }

    ecuio_recording_evaluation_t counted{};
    EXPECT_EQ(ecuio_recording_evaluate(folder.c_str(), set,
                                       ecuio_obd2_signal_set(), nullptr,
                                       nullptr, nullptr, &counted),
              ECUIO_OK);
    EXPECT_EQ(counted.events, 7u);
    EXPECT_EQ(counted.fired, 3u);
    int calls = 0;
    ecuio_recording_evaluation_t stopped{};
    EXPECT_EQ(ecuio_recording_evaluate(folder.c_str(), set,
                                       ecuio_obd2_signal_set(), nullptr,
                                       stop_at_first, &calls, &stopped),
              ECUIO_ERR_CANCELED);
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(stopped.events, 1u);
    EXPECT_EQ(ecuio_recording_evaluate(nullptr, set, ecuio_obd2_signal_set(),
                                       nullptr, nullptr, nullptr, &sum),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(sum.rows, 0u) << "zeroed whatever the outcome";
    EXPECT_EQ(ecuio_recording_evaluate(folder.c_str(), nullptr,
                                       ecuio_obd2_signal_set(), nullptr,
                                       nullptr, nullptr, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_evaluate(folder.c_str(), set, nullptr, nullptr,
                                       nullptr, nullptr, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_recording_evaluate((folder + "/none").c_str(), set,
                                       ecuio_obd2_signal_set(), nullptr,
                                       nullptr, nullptr, nullptr),
              ECUIO_ERR_LOAD_FAILED);
    ASSERT_STRNE(ecuio_last_error_detail(), "");
    ecuio_signal_def_t bad = ecuio_obd2_signal_set()->defs[0];
    bad.reserved0 = 1;
    ecuio_signal_set_t refused = *ecuio_obd2_signal_set();
    refused.defs = &bad;
    refused.count = 1;
    EXPECT_EQ(ecuio_recording_evaluate(folder.c_str(), set, &refused, nullptr,
                                       nullptr, nullptr, nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), "")
        << "no earlier call's words on the refusal";
    static const char kFile[] =
        R"({"havne_signals":1,"name":"Own","source":{"name":"t"},)"
        R"("ecus":[{"id":"pcm","rx":"7E8"}],)"
        R"("signals":[{"key":"rpm","name":"Engine RPM","ecu":"pcm",)"
        R"("read":{"service":"01","number":"0C"},)"
        R"("field":{"byte":0,"bits":16,"order":"be"}}]})";
    ecuio_signal_file_t* file = nullptr;
    ASSERT_EQ(ecuio_signal_file_load(kFile, sizeof kFile - 1, &file), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(ecuio_recording_evaluate(folder.c_str(), set,
                                       ecuio_obd2_signal_set(), file, nullptr,
                                       nullptr, nullptr),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a file whose set isn't the signal set";
    ecuio_signal_file_free(file);
    ecuio_condition_set_free(set);
}
