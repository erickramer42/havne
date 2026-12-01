// File/layer: tests/test_condition_eval.cpp | C++17, Qt-free, every platform
// Testing: UNIT: ConditionEvalTest (test_signals)
//
// core/src/condition_eval.h, fed by hand: a condition file bound to
// obd2's set, then frames as a time and the values they carry, and
// changes of the link's state. No session and no clock, so every time is
// the test's own.

#include <gtest/gtest.h>
#include <ecuio/conditions.h>
#include <ecuio/signal_sets.h>
#include <ecuio/signals.h>
#include "condition_eval.h"

#include <cstdio>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr uint16_t kRpm = ECUIO_OBD2_SIG_RPM_ID;
constexpr uint16_t kCoolant = ECUIO_OBD2_SIG_COOLANT_TEMP_ID;
constexpr uint16_t kThrottle = ECUIO_OBD2_SIG_THROTTLE_ID;
constexpr uint16_t kSpeed = ECUIO_OBD2_SIG_SPEED_ID;
constexpr uint64_t kSecond = 1000000;

/* A term on engine speed, with more keys */
std::string rpm(const std::string& test)
{
    return R"({"signal":["obd2.rpm"],"unit":"RPM",)" + test + "}";
}

std::string throttle(const std::string& test)
{
    return R"({"signal":["obd2.throttle"],"unit":"%",)" + test + "}";
}

/* Condition "c<n>" around a when's JSON and what follows it */
std::string condition(int n, const std::string& when,
                      const std::string& rest = "")
{
    const std::string k = std::to_string(n);
    return R"({"key":"c)" + k + R"(","name":"C)" + k + R"(","when":)" + when +
           rest + "}";
}

struct Eval {
    std::unique_ptr<ecuio_condition_eval> e;

    /* One condition, or several separated by commas; link: bound as for a
     * session that judges its link */
    explicit Eval(const std::string& conditions, uint32_t generation = 1,
                  bool link = false)
    {
        const std::string json =
            R"({"havne_conditions":1,"conditions":[)" + conditions + "]}";
        ecuio_condition_set_t* set = nullptr;
        EXPECT_EQ(ecuio_condition_set_load(json.data(), json.size(), &set),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        if (set != nullptr) {
            e = ecuio_condition_eval::make(set, ecuio_obd2_signal_set(),
                                           nullptr, generation, link);
        }
        /* The evaluator keeps nothing of the set */
        ecuio_condition_set_free(set);
    }

    /* One frame at seconds, carrying these values: its events as text,
     * "<time us> c<condition> on|off [stale] [fired] [link] t<term>
     * v<value> [k<code>]", one per line; link for ECUIO_CONDITION_LINK,
     * the code where it isn't 0 */
    std::string
    at(double seconds,
       std::initializer_list<std::pair<uint16_t, double>> values = {})
    {
        std::vector<ecuio_value_t> batch;
        for (const auto& v : values) {
            ecuio_value_t x{};
            x.signal_id = v.first;
            x.kind = ECUIO_VALUE_UINT;
            x.value = v.second;
            batch.push_back(x);
        }
        const uint64_t t =
            static_cast<uint64_t>(seconds * 1e6 + (seconds < 0 ? -0.5 : 0.5));
        return text(
            e->judge(t, batch.data(), static_cast<uint32_t>(batch.size())));
    }

    /* A change of the link's state at seconds: its events, as at's */
    std::string link(double seconds, int32_t state)
    {
        return text(
            e->judge_link(static_cast<uint64_t>(seconds * 1e6 + 0.5), state));
    }

    std::string text(uint32_t n) const
    {
        EXPECT_EQ(e->dropped, 0u);
        std::string out;
        for (uint32_t i = 0; i < n; ++i) {
            const ecuio_condition_event_t& ev = e->events[i];
            EXPECT_EQ(ev.generation, e->generation);
            EXPECT_EQ(ev.arbitration_id, 0u);
            EXPECT_EQ(ev.reserved0, 0u);
            EXPECT_EQ(ev.reserved, 0u);
            char line[160];
            std::snprintf(
                line, sizeof line, "%s%llu c%u %s%s%s%s t%u v%g%s",
                i == 0 ? "" : "\n",
                static_cast<unsigned long long>(ev.timestamp_us), ev.condition,
                ev.state == ECUIO_CONDITION_ON ? "on" : "off",
                (ev.flags & ECUIO_CONDITION_STALE) != 0 ? " stale" : "",
                (ev.flags & ECUIO_CONDITION_FIRED) != 0 ? " fired" : "",
                (ev.flags & ECUIO_CONDITION_LINK) != 0 ? " link" : "", ev.term,
                ev.value, code_text(ev.code).c_str());
            out += line;
        }
        return out;
    }

    static std::string code_text(int32_t code)
    {
        switch (code) {
        case ECUIO_OK:
            return "";
        case ECUIO_ERR_VEHICLE_TIMEOUT:
            return " k_timeout";
        case ECUIO_ERR_REQUEST_FAILED:
            return " k_request";
        case ECUIO_ERR_TRANSPORT_HARD_FAILURE:
            return " k_hard";
        default:
            return " k" + std::to_string(code);
        }
    }
};

constexpr int32_t kHard = ECUIO_ERR_TRANSPORT_HARD_FAILURE;

std::string link_term(const char* state)
{
    return std::string(R"({"link":")") + state + R"("})";
}

} // namespace

TEST(ConditionEvalTest, HysteresisHoldsBetweenTheLevelAndItsClear)
{
    Eval above(condition(0, rpm(R"("above":100,"clear":90)")));
    EXPECT_EQ(above.at(1, {{kRpm, 95.0}}), "1000000 c0 off t0 v95")
        << "inside the band from nothing is false";
    EXPECT_EQ(above.at(2, {{kRpm, 101.0}}), "2000000 c0 on fired t0 v101");
    EXPECT_EQ(above.at(3, {{kRpm, 95.0}}), "") << "kept inside the band";
    EXPECT_EQ(above.at(4, {{kRpm, 90.5}}), "");
    EXPECT_EQ(above.at(5, {{kRpm, 90.0}}), "5000000 c0 off t0 v90")
        << "false at its clear";
    EXPECT_EQ(above.at(6, {{kRpm, 100.0}}), "")
        << "and not true again at the level";

    Eval below(condition(0, rpm(R"("below":10,"clear":12)")));
    EXPECT_EQ(below.at(1, {{kRpm, 9.0}}), "1000000 c0 on fired t0 v9");
    EXPECT_EQ(below.at(2, {{kRpm, 11.0}}), "");
    EXPECT_EQ(below.at(3, {{kRpm, 12.0}}), "3000000 c0 off t0 v12");
    EXPECT_EQ(below.at(4, {{kRpm, 10.0}}), "") << "at the level isn't below it";

    /* With no clear the level alone decides */
    Eval bare(condition(0, rpm(R"("below":10)")));
    EXPECT_EQ(bare.at(1, {{kRpm, 9.0}}), "1000000 c0 on fired t0 v9");
    EXPECT_EQ(bare.at(2, {{kRpm, 10.0}}), "2000000 c0 off t0 v10");
}

TEST(ConditionEvalTest, EqualsAndDiffersCompareTheNumber)
{
    Eval e(condition(0, rpm(R"("equals":2)")) + "," +
           condition(1, rpm(R"("differs":2)")));
    EXPECT_EQ(e.at(1, {{kRpm, 2.0}}),
              "1000000 c0 on fired t0 v2\n1000000 c1 off t0 v2");
    EXPECT_EQ(e.at(2, {{kRpm, 2.5}}),
              "2000000 c0 off t0 v2.5\n2000000 c1 on fired t0 v2.5");
}

TEST(ConditionEvalTest, AHoldUnderWayKeepsItsEndAndTheTermThatBeganIt)
{
    Eval e(condition(0,
                     R"({"any":[)" + rpm(R"("above":3000)") + "," +
                         throttle(R"("above":80)") + "]}",
                     R"(,"for":2)"));
    EXPECT_EQ(e.at(1, {{kRpm, 1000.0}, {kThrottle, 10.0}}),
              "1000000 c0 off t1 v10");
    EXPECT_EQ(e.at(2, {{kThrottle, 90.0}}), "") << "the hold begins on term 1";
    /* The other term turning true changes nothing the hold waits on */
    EXPECT_EQ(e.at(3, {{kRpm, 3500.0}}), "");
    EXPECT_EQ(e.at(4.5, {{kSpeed, 1.0}}), "4000000 c0 on fired t1 v90")
        << "two seconds from the hold's start, with the term that began it";
}

TEST(ConditionEvalTest, AHoldStartsOverAcrossAStaleStretch)
{
    Eval e(condition(0, rpm(R"("above":3000)"), R"(,"for":5)"));
    EXPECT_EQ(e.at(1, {{kRpm, 3500.0}}), "1000000 c0 off t0 v3500");
    /* The sample ages out at 4 s, a second before the hold would end */
    EXPECT_EQ(e.at(7, {{kRpm, 3500.0}}),
              "4000000 c0 off stale t0 v3500\n7000000 c0 off t0 v3500");
    EXPECT_EQ(e.at(9, {{kRpm, 3500.0}}), "") << "no ON at 6 s";
    EXPECT_EQ(e.at(11.5, {{kRpm, 3500.0}}), "");
    EXPECT_EQ(e.at(12.5, {{kRpm, 3500.0}}), "12000000 c0 on fired t0 v3500")
        << "five seconds from the judgment after the stale stretch";
}

TEST(ConditionEvalTest, ChangesAtOneTimeAreOneEvent)
{
    /* The hold's end and the age bound fall at 4 s: the hold first */
    Eval e(condition(0, rpm(R"("above":3000)"), R"(,"for":3)"));
    EXPECT_EQ(e.at(1, {{kRpm, 3500.0}}), "1000000 c0 off t0 v3500");
    EXPECT_EQ(e.at(30), "4000000 c0 on stale fired t0 v3500");
    EXPECT_EQ(e.e->state_of(0).fired, 1u);
}

TEST(ConditionEvalTest, EventsOfSeveralConditionsComeByTimeThenByIndex)
{
    Eval e(condition(0, rpm(R"("above":3000)"), R"(,"for":2)") + "," +
           condition(1, rpm(R"("above":3000)"), R"(,"for":1)") + "," +
           condition(2, rpm(R"("below":5000)")) + "," +
           condition(3, throttle(R"("above":50)")));
    EXPECT_EQ(e.at(1, {{kRpm, 3500.0}}),
              "1000000 c0 off t0 v3500\n1000000 c1 off t0 v3500\n"
              "1000000 c2 on fired t0 v3500");
    EXPECT_EQ(e.at(3.5, {{kThrottle, 60.0}, {kRpm, 6000.0}}),
              "2000000 c1 on fired t0 v3500\n3000000 c0 on fired t0 v3500\n"
              "3500000 c2 off t0 v6000\n3500000 c3 on fired t0 v60");
}

TEST(ConditionEvalTest, TextAndUnwatchedValuesAreSkipped)
{
    Eval e(condition(0, rpm(R"("above":3000)")));
    ecuio_value_t batch[3] = {};
    batch[0].signal_id = kRpm;
    batch[0].kind = ECUIO_VALUE_TEXT;
    batch[0].value = 9000.0;
    batch[1].signal_id = kRpm;
    batch[1].kind = ECUIO_VALUE_HEX;
    batch[1].value = 9000.0;
    batch[2].signal_id = kCoolant;
    batch[2].kind = ECUIO_VALUE_UINT;
    batch[2].value = 9000.0;
    EXPECT_EQ(e.e->judge(kSecond, batch, 3), 0u);
    EXPECT_EQ(e.e->state_of(0).flags, ECUIO_CONDITION_STALE);
    /* An enumeration's value is its raw number */
    batch[0].kind = ECUIO_VALUE_ENUM;
    EXPECT_EQ(e.e->judge(2 * kSecond, batch, 1), 1u);
    EXPECT_EQ(e.e->events[0].state, ECUIO_CONDITION_ON);
}

TEST(ConditionEvalTest, TheLargestSetJudgesWithinItsBuffer)
{
    std::string all;
    for (int i = 0; i < static_cast<int>(ECUIO_CONDITION_MAX_CONDITIONS); ++i) {
        const std::string four =
            rpm(R"("above":)" + std::to_string(1000 + i)) + "," +
            throttle(R"("above":)" + std::to_string(i)) + "," +
            rpm(R"("below":9000)") + "," + throttle(R"("differs":255)");
        all += std::string(i == 0 ? "" : ",") +
               condition(i, R"({"all":[)" + four + "]}", R"(,"for":1)");
    }
    Eval e(all);
    ASSERT_EQ(e.e->conditions.size(), size_t{ECUIO_CONDITION_MAX_CONDITIONS});
    EXPECT_EQ(e.e->terms.size(), size_t{256});
    EXPECT_EQ(e.e->events.size(), size_t{192});
    /* What a session holds for the largest set */
    EXPECT_LE(e.e->bytes(), size_t{48} * 1024);
    uint32_t most = 0;
    for (int f = 0; f < 4000; ++f) {
        const double t = 1.0 + f * 0.37;
        const double r = (f * 977) % 9000;
        const double th = (f * 31) % 100;
        if (f % 7 == 3) {
            e.at(t);
        } else if (f % 2 == 0) {
            e.at(t, {{kRpm, r}, {kThrottle, th}});
        } else {
            e.at(t, {{kRpm, r}});
        }
        most = e.e->event_count > most ? e.e->event_count : most;
    }
    EXPECT_GT(most, 64u) << "the run crosses many conditions in one frame";
    EXPECT_EQ(e.e->dropped, 0u);
}

TEST(ConditionEvalTest, AValueThatIsNoNumberIsNoSample)
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    Eval e(condition(0, rpm(R"("above":3000)")));
    EXPECT_EQ(e.at(1, {{kRpm, 3500.0}}), "1000000 c0 on fired t0 v3500");
    EXPECT_EQ(e.at(2, {{kRpm, nan}}), "");
    /* The age runs on from the number before it */
    EXPECT_EQ(e.at(4.5, {{kRpm, nan}}), "4000000 c0 on stale t0 v3500");
    /* And the next number is judged against the level as any other */
    EXPECT_EQ(e.at(5, {{kRpm, 100.0}}), "5000000 c0 off t0 v100");

    Eval never(condition(0, rpm(R"("above":3000)")));
    EXPECT_EQ(never.at(1, {{kRpm, nan}}), "");
    EXPECT_EQ(never.e->state_of(0).flags, ECUIO_CONDITION_STALE)
        << "nothing was judged";
    EXPECT_EQ(never.at(2, {{kRpm, 3500.0}}), "2000000 c0 on fired t0 v3500");

    /* An infinity is a number on one side of every level */
    Eval endless(condition(0, rpm(R"("above":3000)")));
    EXPECT_EQ(endless.at(1, {{kRpm, inf}}), "1000000 c0 on fired t0 vinf");
    EXPECT_EQ(endless.at(2, {{kRpm, -inf}}), "2000000 c0 off t0 v-inf");
    EXPECT_EQ(endless.at(3, {{kRpm, 3500.0}}), "3000000 c0 on fired t0 v3500");
}

TEST(ConditionEvalTest, ASetGivenTheLinksStateJudgesItAtTheNextCall)
{
    Eval e(condition(0, link_term("hard_failure")) + "," +
               condition(1, link_term("request_failed")),
           1, true);
    e.e->set_link(kHard);
    EXPECT_EQ(e.e->event_count, 0u) << "no event until a call";
    EXPECT_EQ(e.at(1), "1000000 c0 on fired t0 v0 k_hard\n"
                       "1000000 c1 off t0 v0 k_hard");
    EXPECT_EQ(e.link(2, kHard), "") << "the same state changes nothing";
}
