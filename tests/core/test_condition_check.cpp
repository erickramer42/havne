#include "test_condition_session_support.h"

#include <algorithm>

namespace {

void frame_at(ecuio_session_t* s, uint64_t t_us, uint32_t id,
              uint32_t flags = 0)
{
    static ecuio_frame_t f;
    std::memset(&f, 0, sizeof f);
    f.arbitration_id = id;
    f.timestamp_us = t_us;
    f.flags = flags;
    f.data_length = 1;
    ecuio_session_dispatch_callbacks(s, &f);
}

void two_ids(ecuio_session_t* s, uint64_t a_end, uint64_t b_end,
             uint64_t from = 0)
{
    for (uint64_t t = from; t <= (std::max)(a_end, b_end); t += 10000) {
        if (t <= a_end) {
            frame_at(s, t, 0x100);
        }
        if (t + 5000 <= b_end) {
            frame_at(s, t + 5000, 0x200);
        }
    }
}

struct Calls {
    std::mutex m;
    std::vector<std::string> lines;

    static void on(const ecuio_condition_event_t* events, uint32_t count,
                   void* user)
    {
        auto* c = static_cast<Calls*>(user);
        std::string line;
        for (uint32_t i = 0; i < count; ++i) {
            const ecuio_condition_event_t& e = events[i];
            char one[128];
            std::snprintf(
                one, sizeof one, "%s%llu c%u %s%s id%X k%d f%u",
                i == 0 ? "" : " | ",
                static_cast<unsigned long long>(e.timestamp_us), e.condition,
                e.state == ECUIO_CONDITION_ON ? "on" : "off",
                (e.flags & ECUIO_CONDITION_FIRED) != 0 ? " fired" : "",
                e.arbitration_id, e.code, e.reserved0);
            line += one;
        }
        std::lock_guard<std::mutex> lock(c->m);
        c->lines.push_back(line);
    }
};

std::string check_condition(int n, const char* kind)
{
    return condition(n, std::string(R"({"check":")") + kind + R"("})");
}

struct Findings {
    std::vector<ecuio_check_finding_t> found;
    static void on(const ecuio_check_finding_t* f, uint32_t count, void* user)
    {
        auto* self = static_cast<Findings*>(user);
        self->found.insert(self->found.end(), f, f + count);
    }
};

}

TEST(ConditionCheckTest, ARateDropTermIsOnWhileAnIdsDropIsOpen)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Calls calls;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, Calls::on, &calls),
              ECUIO_OK);
    ASSERT_EQ(attach(s.s, check_condition(0, "rate_drop")), ECUIO_OK);
    for (uint64_t t = 0; t <= 2100000; t += 10000) {
        frame_at(s.s, t, 0x100);
        if (t + 5000 <= 1005000 || t + 5000 >= 2005000) {
            frame_at(s.s, t + 5000, 0x200);
        }
    }
    const std::vector<std::string> want = {
        "0 c0 off id0 k2 f0",
        "1105001 c0 on fired id200 k2 f0",
        "2015000 c0 off id200 k2 f0",
    };
    EXPECT_EQ(calls.lines, want);
}

TEST(ConditionCheckTest, AGapTermsOnAndOffComeTogetherAtTheFrameEndingIt)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Calls calls;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, Calls::on, &calls),
              ECUIO_OK);
    ASSERT_EQ(attach(s.s, check_condition(0, "gap") + "," +
                              check_condition(1, "rate_drop")),
              ECUIO_OK);
    two_ids(s.s, 1000000, 1005000);
    two_ids(s.s, 2600000, 2605000, 2500000);
    const std::vector<std::string> want = {
        "0 c0 off id0 k1 f0 | 0 c1 off id0 k2 f0",
        "2005000 c0 on fired id0 k1 f1 | 2500000 c0 off id0 k1 f1",
    };
    EXPECT_EQ(calls.lines, want);
}

TEST(ConditionCheckTest, ASetWithTheSameChecksTakenAtALinkChangeMidGapIsOn)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Calls calls;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, Calls::on, &calls),
              ECUIO_OK);
    ASSERT_EQ(attach(s.s, check_condition(0, "gap")), ECUIO_OK);
    two_ids(s.s, 1000000, 0);
    ecuio_session_dispatch_link(s.s, ECUIO_OK, 2100000);
    ASSERT_EQ(attach(s.s, check_condition(0, "gap")), ECUIO_OK);
    ecuio_session_dispatch_link(s.s, ECUIO_OK, 2200000);
    const uint16_t ids[] = {7001};
    ASSERT_EQ(ecuio_session_set_focus(s.s, ids, 1), ECUIO_OK);
    frame_at(s.s, 2300000, 0x100);
    const std::vector<std::string> want = {
        "0 c0 off id0 k1 f0",
        "2000000 c0 on fired id0 k1 f1",
        "2200000 c0 on fired id0 k1 f1",
        "2300000 c0 off id0 k1 f1",
    };
    EXPECT_EQ(calls.lines, want);
}

TEST(ConditionCheckTest, ASetTakenWhileADropIsOpenIsOnOnEitherPath)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Calls calls;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, Calls::on, &calls),
              ECUIO_OK);
    ASSERT_EQ(attach(s.s, check_condition(0, "rate_drop")), ECUIO_OK);
    two_ids(s.s, 1500000, 1005000);
    ASSERT_EQ(attach(s.s, check_condition(0, "rate_drop")), ECUIO_OK);
    ecuio_session_dispatch_link(s.s, ECUIO_OK, 1505000);
    ASSERT_EQ(attach(s.s, check_condition(0, "rate_drop")), ECUIO_OK);
    frame_at(s.s, 1510000, 0x100);
    two_ids(s.s, 1600000, 1605000, 1520000);
    ASSERT_EQ(attach(s.s, check_condition(0, "rate_drop")), ECUIO_OK);
    frame_at(s.s, 1610000, 0x100);
    const std::vector<std::string> want = {
        "0 c0 off id0 k2 f0",
        "1105001 c0 on fired id200 k2 f0",
        "1505000 c0 on fired id200 k2 f0",
        "1510000 c0 on fired id200 k2 f0",
        "1535000 c0 off id200 k2 f0",
        "1610000 c0 off id0 k2 f0",
    };
    EXPECT_EQ(calls.lines, want);
}

TEST(ConditionCheckTest, ADropDueInAQuietWaitsForTheQuietsEndPastALinkChange)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Calls calls;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, Calls::on, &calls),
              ECUIO_OK);
    ASSERT_EQ(attach(s.s, check_condition(0, "rate_drop")), ECUIO_OK);
    two_ids(s.s, 1000000, 1005000);
    ecuio_session_dispatch_link(s.s, ECUIO_OK, 1500000);
    EXPECT_EQ(calls.lines.size(), 1u);
    two_ids(s.s, 1700000, 0, 1600000);
    ASSERT_GE(calls.lines.size(), 2u);
    EXPECT_EQ(calls.lines[1], "1500000 c0 on fired id100 k2 f0");
}

TEST(ConditionCheckTest, AFrameUnderWayAcrossASwapCountsOnlyTheNewDetector)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    struct Swap {
        ecuio_session_t* s;
        const ecuio_check_options_t* to;
        static void run(void* user)
        {
            ecuio_session_test_after_dispatch_takes(nullptr, nullptr);
            auto* w = static_cast<Swap*>(user);
            (void)ecuio_session_set_checks(w->s, w->to);
        }
    };
    ecuio_check_options_t first{};
    ecuio_check_options_t second{};
    second.gap_us = 2000000;
    ASSERT_EQ(ecuio_session_set_checks(s.s, &first), ECUIO_OK);
    frame_at(s.s, 0, 0x100);
    const auto frames_after = [&](uint64_t t, const ecuio_check_options_t* to) {
        Swap w{s.s, to};
        ecuio_session_test_after_dispatch_takes(Swap::run, &w);
        frame_at(s.s, t, 0x100);
        ecuio_session_test_after_dispatch_takes(nullptr, nullptr);
        ecuio_check_summary_t sum{};
        EXPECT_EQ(ecuio_session_get_check_summary(s.s, &sum), ECUIO_OK);
        const uint64_t under_way = sum.frames;
        frame_at(s.s, t + 10000, 0x100);
        EXPECT_EQ(ecuio_session_get_check_summary(s.s, &sum), ECUIO_OK);
        return std::make_pair(under_way, sum.frames);
    };
    EXPECT_EQ(frames_after(10000, &second),
              std::make_pair(uint64_t{0}, uint64_t{1}));
    EXPECT_EQ(frames_after(30000, nullptr),
              std::make_pair(uint64_t{0}, uint64_t{0}));
}

TEST(ConditionCheckTest, AFullTableOpensAndSettlesEveryDropInOneFrame)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Findings found;
    ASSERT_EQ(ecuio_register_checks_callback(s.s, Findings::on, &found),
              ECUIO_OK);
    ecuio_check_options_t o{};
    ASSERT_EQ(ecuio_session_set_checks(s.s, &o), ECUIO_OK);
    const uint32_t ids = ECUIO_CHECK_SESSION_IDS;
    uint64_t t = 0;
    for (int tick = 0; tick < 20; ++tick, t += 10000) {
        for (uint32_t i = 0; i < ids; ++i) {
            frame_at(s.s, t + i, 0x100 + i);
        }
    }
    for (; t < 400000; t += 10000) {
        frame_at(s.s, t, 0x100);
    }
    const auto count = [&](bool open) {
        return std::count_if(found.found.begin(), found.found.end(),
                             [&](const ecuio_check_finding_t& f) {
                                 return f.kind == ECUIO_CHECK_RATE_DROP &&
                                        ((f.flags & ECUIO_CHECK_FINDING_OPEN) !=
                                         0) == open;
                             });
    };
    EXPECT_EQ(count(true), ids - 1);
    const uint16_t pick[] = {7001};
    ASSERT_EQ(ecuio_session_set_focus(s.s, pick, 1), ECUIO_OK);
    frame_at(s.s, t, 0x100);
    EXPECT_EQ(count(false), ids - 1);
}

TEST(ConditionCheckTest, AnInstantHoldsItsTermASecond)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Calls calls;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, Calls::on, &calls),
              ECUIO_OK);
    ASSERT_EQ(attach(s.s, check_condition(0, "late_id")), ECUIO_OK);
    for (uint64_t t = 0; t <= 4600000; t += 10000) {
        frame_at(s.s, t, 0x100);
        if (t == 3000000 || t == 3500000) {
            frame_at(s.s, t + 1, t == 3000000 ? 0x300 : 0x301);
        }
    }
    const std::vector<std::string> want = {
        "0 c0 off id0 k3 f0",
        "3000001 c0 on fired id300 k3 f0",
        "4500001 c0 off id301 k3 f0",
    };
    EXPECT_EQ(calls.lines, want);
}

TEST(ConditionCheckTest, IsotpBindsOnlyOnFramesAsTheyCrossedTheBus)
{
    for (const bool wire : {false, true}) {
        Session s("mock://x?profile=obd2");
        ASSERT_NE(s.s, nullptr);
        s.s->wire_frames = wire;
        ASSERT_EQ(attach(s.s, check_condition(0, "isotp") + "," +
                                  check_condition(1, "overflow")),
                  ECUIO_OK);
        const std::vector<ecuio_condition_state_t> st = states_of(s.s);
        ASSERT_EQ(st.size(), 2u);
        EXPECT_EQ((st[0].flags & ECUIO_CONDITION_UNAVAILABLE) != 0, !wire);
        EXPECT_EQ(st[0].why, wire ? ECUIO_CONDITION_WHY_NONE
                                  : ECUIO_CONDITION_WHY_NO_CHECK);
        EXPECT_EQ(st[1].flags & ECUIO_CONDITION_UNAVAILABLE, 0u);
    }
}

TEST(ConditionCheckTest, AnOverflowTermHoldsFromTheFlaggedFrameToTheNext)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Calls calls;
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, Calls::on, &calls),
              ECUIO_OK);
    ASSERT_EQ(attach(s.s, check_condition(0, "overflow")), ECUIO_OK);
    frame_at(s.s, 0, 0x100);
    frame_at(s.s, 10000, 0x100, ECUIO_FRAME_FLAG_OVERFLOW);
    frame_at(s.s, 20000, 0x100, ECUIO_FRAME_FLAG_OVERFLOW);
    frame_at(s.s, 30000, 0x100);
    const std::vector<std::string> want = {
        "0 c0 off id0 k4 f0",
        "10000 c0 on fired id0 k4 f1",
        "30000 c0 off id0 k4 f1",
    };
    EXPECT_EQ(calls.lines, want);
}

TEST(ConditionCheckTest, FindingsComeWithNoSetAndTheSummaryCountsThem)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Findings found;
    ASSERT_EQ(ecuio_register_checks_callback(s.s, Findings::on, &found),
              ECUIO_OK);
    ecuio_queue_t* q = nullptr;
    ASSERT_EQ(ecuio_queue_open(s.s, ECUIO_QUEUE_CHECKS, 16, &q), ECUIO_OK);
    two_ids(s.s, 300000, 0);
    EXPECT_TRUE(found.found.empty());
    ecuio_check_options_t o{};
    ASSERT_EQ(ecuio_session_set_checks(s.s, &o), ECUIO_OK);
    two_ids(s.s, 3000000, 1005000, 400000);
    ASSERT_EQ(found.found.size(), 1u);
    EXPECT_EQ(found.found[0].kind, ECUIO_CHECK_RATE_DROP);
    EXPECT_EQ(found.found[0].flags, ECUIO_CHECK_FINDING_OPEN);
    EXPECT_EQ(found.found[0].arbitration_id, 0x200u);
    EXPECT_EQ(found.found[0].at_us, 1005000u);
    ecuio_check_finding_t read[16];
    uint32_t count = 0;
    uint64_t dropped = 0;
    ASSERT_EQ(ecuio_queue_read_checks(q, read, 16, &count, &dropped, 0),
              ECUIO_OK);
    ASSERT_EQ(count, 1u);
    EXPECT_EQ(std::memcmp(&read[0], &found.found[0], sizeof read[0]), 0);
    ecuio_check_summary_t sum{};
    ASSERT_EQ(ecuio_session_get_check_summary(s.s, &sum), ECUIO_OK);
    EXPECT_EQ(sum.ids, 2u);
    EXPECT_EQ(sum.counts[ECUIO_CHECK_RATE_DROP], 0u);
    EXPECT_EQ(sum.duration_us, 3000000u);
    ASSERT_EQ(ecuio_session_set_checks(s.s, nullptr), ECUIO_OK);
    ASSERT_EQ(ecuio_session_get_check_summary(s.s, &sum), ECUIO_OK);
    EXPECT_EQ(sum.frames, 0u);
    EXPECT_EQ(sum.ids, 0u);
    found.found.clear();
    two_ids(s.s, 6000000, 0, 3010000);
    EXPECT_TRUE(found.found.empty());
    ASSERT_EQ(ecuio_session_get_check_summary(s.s, &sum), ECUIO_OK);
    EXPECT_EQ(sum.frames, 0u);
    ecuio_queue_close(q);
}

TEST(ConditionCheckTest, ANewDetectorShowsNoneOfTheRetiredOnesSummary)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    ecuio_check_options_t first{};
    ecuio_check_options_t second{};
    second.gap_us = 2000000;
    const auto zeroed = [&] {
        ecuio_check_summary_t sum{};
        EXPECT_EQ(ecuio_session_get_check_summary(s.s, &sum), ECUIO_OK);
        const ecuio_check_summary_t none{};
        return std::memcmp(&sum, &none, sizeof sum) == 0;
    };
    ASSERT_EQ(ecuio_session_set_checks(s.s, &first), ECUIO_OK);
    two_ids(s.s, 300000, 0);
    EXPECT_FALSE(zeroed());
    ASSERT_EQ(ecuio_session_set_checks(s.s, &second), ECUIO_OK);
    EXPECT_TRUE(zeroed());
    two_ids(s.s, 600000, 0, 310000);
    EXPECT_FALSE(zeroed());
    ecuio_session_dispatch_link(s.s, ECUIO_OK, 700000);
    EXPECT_FALSE(zeroed());
    ASSERT_EQ(ecuio_session_set_checks(s.s, nullptr), ECUIO_OK);
    ASSERT_EQ(ecuio_session_set_checks(s.s, &second), ECUIO_OK);
    EXPECT_TRUE(zeroed());
}

TEST(ConditionCheckTest, SetChecksJudgesItsOptionsAsTheRecordingCheck)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    ecuio_check_options_t o{};
    o.rate_drop_x100 = 100;
    EXPECT_EQ(ecuio_session_set_checks(s.s, &o), ECUIO_ERR_INVALID_ARGUMENT);
    o.rate_drop_x100 = 0;
    o.flags = 1;
    EXPECT_EQ(ecuio_session_set_checks(s.s, &o), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(ecuio_session_set_checks(nullptr, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    ecuio_check_summary_t sum{};
    EXPECT_EQ(ecuio_session_get_check_summary(s.s, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    ASSERT_EQ(ecuio_session_get_check_summary(s.s, &sum), ECUIO_OK);
    EXPECT_EQ(sum.frames, 0u);
}

TEST(ConditionCheckTest, TheSetsThresholdsRuleWhileItHasACheckTerm)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Findings found;
    ASSERT_EQ(ecuio_register_checks_callback(s.s, Findings::on, &found),
              ECUIO_OK);
    ecuio_check_options_t o{};
    o.gap_us = 5000000;
    ASSERT_EQ(ecuio_session_set_checks(s.s, &o), ECUIO_OK);
    const std::string json =
        R"({"havne_conditions":1,"checks":{"gap":0.5},"conditions":[)" +
        check_condition(0, "gap") + "]}";
    ecuio_condition_set_t* set = nullptr;
    ASSERT_EQ(ecuio_condition_set_load(json.data(), json.size(), &set),
              ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_set_conditions(s.s, set, nullptr), ECUIO_OK);
    ecuio_condition_set_free(set);
    frame_at(s.s, 0, 0x100);
    frame_at(s.s, 800000, 0x100);
    ASSERT_EQ(found.found.size(), 2u);
    EXPECT_EQ(found.found[1].kind, ECUIO_CHECK_GAP);
    EXPECT_EQ(found.found[1].length_us, 800000u);
    ASSERT_EQ(ecuio_session_set_conditions(s.s, nullptr, nullptr), ECUIO_OK);
    found.found.clear();
    frame_at(s.s, 900000, 0x100);
    frame_at(s.s, 1700000, 0x100);
    EXPECT_TRUE(found.found.empty());
}

TEST(ConditionCheckTest, ASleepInAQuietIsNoGap)
{
    for (const bool slept : {false, true}) {
        Session s("mock://x?profile=obd2");
        ASSERT_NE(s.s, nullptr);
        Findings found;
        ASSERT_EQ(ecuio_register_checks_callback(s.s, Findings::on, &found),
                  ECUIO_OK);
        ecuio_check_options_t o{};
        ASSERT_EQ(ecuio_session_set_checks(s.s, &o), ECUIO_OK);
        two_ids(s.s, 500000, 505000);
        if (slept) {
            ecuio_session_test_add_slept(s.s, 2000000);
        }
        two_ids(s.s, 3100000, 3105000, 3000000);
        EXPECT_EQ(found.found.size(), slept ? 0u : 2u);
    }
}

TEST(ConditionCheckTest, IdsPastTheTableFlagTheStatesOfCheckTerms)
{
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    ASSERT_EQ(attach(s.s, check_condition(0, "late_id") + "," +
                              condition(1, rpm(R"("above":3000)"))),
              ECUIO_OK);
    for (uint32_t id = 0; id <= ECUIO_CHECK_SESSION_IDS; ++id) {
        frame_at(s.s, 1000 + id, 0x400 + id);
    }
    const std::vector<ecuio_condition_state_t> st = states_of(s.s);
    ASSERT_EQ(st.size(), 2u);
    EXPECT_NE(st[0].flags & ECUIO_CONDITION_IDS_FULL, 0u);
    EXPECT_EQ(st[1].flags & ECUIO_CONDITION_IDS_FULL, 0u);
    ASSERT_EQ(attach(s.s, condition(0, rpm(R"("above":3000)"))), ECUIO_OK);
    ASSERT_EQ(attach(s.s, check_condition(0, "late_id")), ECUIO_OK);
    const std::vector<ecuio_condition_state_t> fresh = states_of(s.s);
    ASSERT_EQ(fresh.size(), 1u);
    EXPECT_EQ(fresh[0].flags & ECUIO_CONDITION_IDS_FULL, 0u);
}

TEST(ConditionCheckTest, JudgingCheckTermsAllocatesNothing)
{
    std::string all;
    const char* kinds[] = {"gap", "rate_drop", "late_id", "overflow"};
    for (int i = 0; i < static_cast<int>(ECUIO_CONDITION_MAX_CONDITIONS); ++i) {
        const std::string level =
            rpm(R"("above":)" + std::to_string(1000 + 50 * i));
        const std::string when = R"({"any":[)" + level + R"(,{"check":")" +
                                 kinds[i % 4] + R"("},{"check":")" +
                                 kinds[(i + 1) % 4] + R"("}]})";
        all += std::string(i == 0 ? "" : ",") +
               condition(i, when, R"(,"for":0.1,"clear_for":0.1)");
    }
    Session s("mock://x?profile=obd2");
    ASSERT_NE(s.s, nullptr);
    Findings found;
    found.found.reserve(4096);
    ASSERT_EQ(ecuio_register_checks_callback(s.s, Findings::on, &found),
              ECUIO_OK);
    const auto count_only = [](const ecuio_condition_event_t*, uint32_t count,
                               void* user) {
        static_cast<std::atomic<uint32_t>*>(user)->fetch_add(count);
    };
    std::atomic<uint32_t> events{0};
    ASSERT_EQ(ecuio_register_conditions_callback(s.s, count_only, &events),
              ECUIO_OK);
    ASSERT_EQ(attach(s.s, all), ECUIO_OK);
    two_ids(s.s, 300000, 305000);
    const unsigned long before = news_on_this_thread();
    for (int round = 0; round < 6; ++round) {
        const uint64_t base = 1000000 + round * 4000000ull;
        two_ids(s.s, base + 1000000, base + 400000, base);
        frame_at(s.s, base + 1100000, 0x500 + round,
                 round % 2 == 0 ? ECUIO_FRAME_FLAG_OVERFLOW : 0u);
        engine_speed(s.s, (base + 1200000) / 1e6, 900 + 300 * round);
    }
    EXPECT_EQ(news_on_this_thread(), before);
    EXPECT_GT(events.load(), 0u);
}
