#include "../plugin/plugin_kernel_support.h"
#include "request/request_operation_keyoff.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using engine_talk_test::Bytes;
using session_operation::Answer;
using session_operation::Bench;
using session_operation::Beside;
using session_operation::closing_lines;
using session_operation::sim_kernel;

const Bytes kWake = {0x10, 0x01};
const Bytes kRoutine = {0x31, 0x01, 0x02, 0x00};
const Bytes kObdClear = {0x04};
const Bytes kClearAll = {0x14, 0xFF, 0xFF, 0xFF};
constexpr uint32_t kMayClear =
    ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR;
constexpr int64_t kMs = engine_talk_test::kMs;

conversation_test::Made keyoff_made(bool burst = false)
{
    kernel_test::Kernel k = sim_kernel();
    if (burst) {
        k.functional =
            R"([{"request": "10 82", "every_ms": 100, "for_ms": 300},)"
            R"( {"request": "3E 80", "every_ms": 2000}])";
    }
    k.plan_extra =
        R"(, "leave": "routine", "close": "ignition_off", "closing": [)"
        R"({"request": "31 01 02 00"}, {"request": "04", "functional": true},)"
        R"( {"request": "04", "to": "m0"},)"
        R"( {"request": "14 FF FF FF", "each": true}])";
    conversation_test::Made m = session_operation::kernel_made(k);
    m.ecus = R"([{"id": "pcm", "rx": "7E8"}, {"id": "m0", "rx": "608", )"
             R"("tx": "600"}, {"id": "m1", "rx": "618", "tx": "610"}, )"
             R"({"id": "m2", "rx": "628", "tx": "620", "reads": false}])";
    return m;
}

bool has_line(const std::vector<std::string>& lines, const std::string& want)
{
    return std::find(lines.begin(), lines.end(), want) != lines.end();
}

bool has_prefix(const std::vector<std::string>& lines, const std::string& head)
{
    return std::any_of(lines.begin(), lines.end(), [&head](const auto& l) {
        return l.compare(0, head.size(), head) == 0;
    });
}

size_t last_of(const std::vector<Bytes>& v, const Bytes& q)
{
    const auto at = std::find(v.rbegin(), v.rend(), q);
    return at == v.rend() ? v.size() : static_cast<size_t>(v.rend() - at) - 1u;
}

int64_t heard_at(const Beside& m, const Bytes& q)
{
    const size_t at = last_of(m.heard, q);
    return at < m.heard.size() ? m.heard_at[at] : -1;
}

void key_off_after(Bench& b, int64_t up_us)
{
    b.node.s.kernel.on = true;
    ecuio_sim_restart& r = b.node.s.boot.restart;
    r.on = true;
    r.routine = up_us < 0 ? 0x0200 : 0;
    r.keyoff = up_us >= 0;
    r.up_us = up_us;
    r.down_us = 600000 * kMs;
    r.never = up_us < 0;
    b.beside.resize(3);
    b.beside[2].no_reads = true;
}

TEST(SessionOperationTest, AnIgnitionOffCloseAsksWaitsForSilenceThenClears)
{
    Bench b;
    key_off_after(b, 300 * kMs);
    bool asked = false;
    b.each_pass = [&asked](Bench& x) {
        asked = asked || x.state().phase == ECUIO_OPERATION_PHASE_IGNITION_OFF;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made()));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_TRUE(asked) << "the person was asked to turn the ignition off";

    const size_t routine = last_of(b.sent, kRoutine);
    const size_t polled = last_of(b.sent, kWake);
    ASSERT_LT(routine, polled);
    EXPECT_GT(std::count(b.sent.begin() + static_cast<std::ptrdiff_t>(routine),
                         b.sent.end(), kWake),
              2)
        << "polled while it answered, until it went silent";
    const auto obd =
        std::find_if(b.functional.begin(), b.functional.end(),
                     [](const auto& f) { return f.second == kObdClear; });
    ASSERT_NE(obd, b.functional.end());
    EXPECT_GT(
        b.functional_after[static_cast<size_t>(obd - b.functional.begin())],
        polled)
        << "the functional 04 only after the unanswered poll";

    const size_t own = last_of(b.sent, kClearAll);
    ASSERT_LT(own, b.sent.size()) << "the silent module is cleared too";
    const int64_t to_m0 = heard_at(b.beside[0], kObdClear);
    const int64_t m0 = heard_at(b.beside[0], kClearAll);
    const int64_t m1 = heard_at(b.beside[1], kClearAll);
    ASSERT_GE(to_m0, 0);
    ASSERT_GE(m0, 0);
    ASSERT_GE(m1, 0);
    EXPECT_LE(to_m0, b.sent_at[own]) << "the 04 to its module first";
    EXPECT_LE(b.sent_at[own], m0) << "then the manifest's order";
    EXPECT_LE(m0, m1);

    const std::vector<std::string> lines = closing_lines(b.s);
    EXPECT_TRUE(has_line(
        lines, "run closing  7E8  10 01  unanswered: the ignition is off"));
    EXPECT_TRUE(has_line(lines, "run closing  7E8  14 FF FF FF  unanswered"));
    const char* const rx[] = {"608", "618", "628"};
    for (size_t i = 0; i < b.beside.size(); ++i) {
        const std::string head =
            std::string("run closing  ") + rx[i] + "  14 FF FF FF  ";
        EXPECT_TRUE(has_line(lines, head + "answered") ||
                    has_prefix(lines, head + "skipped"))
            << rx[i] << ": every manifest module's 14, reads or not";
        EXPECT_TRUE(heard_at(b.beside[i], kClearAll) >= 0 ||
                    has_prefix(lines, head + "skipped"))
            << rx[i] << ": sent on its own channel";
        EXPECT_LE(std::count(b.beside[i].heard.begin(), b.beside[i].heard.end(),
                             kClearAll),
                  1)
            << rx[i] << ": one clear per module";
    }
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), kClearAll), 1);
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_CODES_LEFT, 0u);
}

TEST(SessionOperationTest, APlanClearToAnotherModuleIsThatModulesOneClear)
{
    struct Row {
        const char* closing;
        uint32_t cleared;
    };
    for (const Row& w :
         {Row{R"({"request": "14 FF FF FF", "to": "m0"})", 0x2u},
          Row{R"({"request": "14 FF FF FF", "each": true})", 0xFu}}) {
        SCOPED_TRACE(w.closing);
        Bench b;
        key_off_after(b, 300 * kMs);
        kernel_test::Kernel k = sim_kernel();
        k.plan_extra =
            std::string(R"(, "close": "ignition_off", "closing": [)") +
            w.closing + "]";
        conversation_test::Made m = session_operation::kernel_made(k);
        m.ecus = keyoff_made().ecus;
        ASSERT_NO_FATAL_FAILURE(b.start(m));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        const ecuio_operation::session_run* o = b.s->operation.get();
        ASSERT_NE(o, nullptr);
        for (uint32_t c = 0; c <= b.beside.size(); ++c) {
            const std::vector<Bytes>& heard =
                c == 0 ? b.sent : b.beside[c - 1].heard;
            const bool one = ((w.cleared >> c) & 1u) != 0;
            EXPECT_EQ(std::count(heard.begin(), heard.end(), kClearAll),
                      one ? 1 : 0)
                << "channel " << c;
            EXPECT_EQ(o->cmods[c].plan_cleared, one)
                << "channel " << c << ": the module the 14 went to";
        }
    }
}

TEST(SessionOperationTest, KeyOffNeedsThreeUnansweredPollsInARow)
{
    struct Drops {
        uint32_t mask;
        bool off;
        bool counted;
    };
    for (const Drops d :
         {Drops{0x2u, false, true}, Drops{0x36u, false, true},
          Drops{0x7u, false, false}, Drops{0xFFFFFFFFu, false, false},
          Drops{0xEu, true, true}}) {
        SCOPED_TRACE(d.mask);
        Bench b;
        key_off_after(b, -1);
        uint32_t polls = 0;
        std::vector<int64_t> at;
        b.script = [&b, &polls, &at, d](const Bytes& q, size_t, Answer*) {
            if (q != kWake ||
                b.state().phase != ECUIO_OPERATION_PHASE_IGNITION_OFF ||
                polls >= 32u) {
                return false;
            }
            at.push_back(b.now);
            return ((d.mask >> polls++) & 1u) != 0;
        };
        ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made()));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        if (d.off) {
            const ecuio_operation_state_t v = b.until_ended(20000);
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
            EXPECT_LT(last_of(b.sent, kClearAll), b.sent.size());
            ASSERT_EQ(polls, 4u);
            EXPECT_GE(at[2] - at[1], 500 * kMs)
                << "an unanswered poll is asked again after the close's wait";
            EXPECT_GE(at[3] - at[2], 500 * kMs);
            EXPECT_LT(at[3] - at[2], 1000 * kMs);
            continue;
        }
        b.until_phase(ECUIO_OPERATION_PHASE_IGNITION_OFF, 20000);
        for (int i = 0; i < 20000 && polls < 8u; ++i) {
            b.passes(1);
        }
        ASSERT_GE(polls, 8u);
        EXPECT_EQ(b.state().phase, ECUIO_OPERATION_PHASE_IGNITION_OFF)
            << "an answer after a dropped poll keeps the question";
        EXPECT_EQ(last_of(b.sent, kClearAll), b.sent.size());
        for (const auto& f : b.functional) {
            EXPECT_NE(f.second, kObdClear) << "no clear at a live car";
        }
        EXPECT_EQ(has_line(closing_lines(b.s),
                           "run closing  7E8  10 01  unanswered: asked again"),
                  d.counted)
            << "silence before the first answer is a restart, not counted";
        ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED)
            << "a cancel at the prompt keeps the saved copy: " << v.words;
    }
}

TEST(SessionOperationTest, AModuleQuietWhileItsApplicationStartsIsNotTheKeyOff)
{
    Bench b;
    key_off_after(b, -1);
    uint32_t polls = 0;
    int64_t quiet_from = -1;
    std::vector<int64_t> dropped;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (q != kWake ||
            b.state().phase != ECUIO_OPERATION_PHASE_IGNITION_OFF) {
            return false;
        }
        if (++polls == 1) {
            return false;
        }
        quiet_from = quiet_from < 0 ? b.now : quiet_from;
        if (b.now - quiet_from >= 1000 * kMs) {
            return false;
        }
        dropped.push_back(b.now);
        return true;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made()));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    b.until_phase(ECUIO_OPERATION_PHASE_IGNITION_OFF, 20000);
    for (int i = 0; i < 20000 && polls < 6u; ++i) {
        b.passes(1);
    }
    ASSERT_GE(polls, 6u);
    ASSERT_EQ(dropped.size(), 2u)
        << "a second of silence holds two polls, not three";
    EXPECT_GE(dropped[1] - dropped[0], 500 * kMs);
    EXPECT_EQ(b.state().phase, ECUIO_OPERATION_PHASE_IGNITION_OFF);
    const std::vector<std::string> lines = closing_lines(b.s);
    EXPECT_FALSE(has_line(
        lines, "run closing  7E8  10 01  unanswered: the ignition is off"));
    EXPECT_TRUE(
        has_line(lines, "run closing  7E8  10 01  unanswered: asked again"));
    EXPECT_EQ(last_of(b.sent, kClearAll), b.sent.size());
    for (const auto& f : b.functional) {
        EXPECT_NE(f.second, kObdClear) << "no clear with the key on";
    }
    for (uint32_t c = 0; c <= b.beside.size(); ++c) {
        EXPECT_FALSE(b.e->chans[c].keyed_off) << "channel " << c;
    }
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
}

TEST(SessionOperationTest, AnUnsentClosingRoutineStopsTheClearsPastThePolls)
{
    Bench b;
    key_off_after(b, -1);
    b.unsent = [](const Bytes& q) { return q == kRoutine; };
    uint32_t polls = 0;
    b.script = [&b, &polls](const Bytes& q, size_t, Answer*) {
        return q == kWake &&
               b.state().phase == ECUIO_OPERATION_PHASE_IGNITION_OFF &&
               polls++ > 0;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made()));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_NE(v.end, ECUIO_OPERATION_END_NONE) << v.words;
    ASSERT_GE(polls, 2u) << "polls settled after the routine";
    EXPECT_EQ(last_of(b.sent, kClearAll), b.sent.size());
    for (const auto& f : b.functional) {
        EXPECT_NE(f.second, kObdClear);
    }
    for (const Beside& m : b.beside) {
        EXPECT_EQ(last_of(m.heard, kClearAll), m.heard.size());
        EXPECT_EQ(last_of(m.heard, kObdClear), m.heard.size());
    }
    const std::vector<std::string> lines = closing_lines(b.s);
    EXPECT_TRUE(has_line(lines, "run closing  7E8  31 01 02 00  unsent"));
    EXPECT_TRUE(has_line(lines, "run closing  7E8  14 FF FF FF  skipped: a "
                                "closing request wasn't sent"));
}

void until_burst_sent(Bench& b)
{
    for (int i = 0; i < 20000 && !b.s->operation->burst_sent; ++i) {
        b.pass();
    }
    ASSERT_TRUE(b.s->operation->burst_sent) << "the burst is written";
}

conversation_test::Made routine_made()
{
    session_operation::PlanShape p;
    p.upload = false;
    p.ident = false;
    p.extra = R"("close": "ignition_off", "closing": [{"request": )"
              R"("31 01 02 00"}, {"request": "14 FF FF FF"}], )";
    session_operation::GuestShape g;
    g.begin = 0;
    return session_operation::made(g, p);
}

TEST(SessionOperationTest, AnEndPastTheBurstRunsTheIgnitionOffClose)
{
    for (const bool refused : {false, true}) {
        SCOPED_TRACE(refused ? "refused" : "canceled");
        Bench b;
        key_off_after(b, 300 * kMs);
        ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made(true)));
        if (refused) {
            b.script = [&b](const Bytes& q, size_t, Answer* out) {
                out->frames = {Bytes{0x7F, 0x35, 0x31}};
                return q[0] == 0x35 && b.s->operation->burst_sent;
            };
        }
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_NO_FATAL_FAILURE(until_burst_sent(b));
        if (!refused) {
            ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        }
        const ecuio_operation_state_t v = b.until_ended(40000);
        EXPECT_EQ(v.end, refused ? ECUIO_OPERATION_END_REFUSED
                                 : ECUIO_OPERATION_END_CANCELED)
            << v.words;
        EXPECT_LT(last_of(b.sent, kClearAll), b.sent.size())
            << "the end's close clears as a clean dump's does";
        EXPECT_TRUE(has_line(
            closing_lines(b.s),
            "run closing  7E8  10 01  unanswered: the ignition is off"));
        EXPECT_FALSE(
            has_prefix(closing_lines(b.s),
                       "run closing  7E8  10 01  the read didn't finish"));
    }
}

TEST(SessionOperationTest, ACancelDuringACompleteRunsCloseIsKept)
{
    for (const bool burst : {false, true}) {
        SCOPED_TRACE(burst ? "past a burst" : "no burst");
        Bench b;
        key_off_after(b, -1);
        ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made(burst)));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        using ecuio_operation::run_end;
        for (int i = 0;
             i < 20000 && b.s->operation->r.result != run_end::complete; ++i) {
            b.pass();
        }
        ASSERT_TRUE(b.s->operation->r.result == run_end::complete);
        ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_EQ(last_of(b.sent, kClearAll), b.sent.size());
        EXPECT_TRUE(has_line(closing_lines(b.s),
                             "run closing  7E8  10 01  canceled at the "
                             "ignition-off prompt: nothing cleared"));
    }
}

TEST(SessionOperationTest, ACancelAfterAnAbortStillEndsTheIgnitionOffQuestion)
{
    Bench b;
    key_off_after(b, -1);
    ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made(true)));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_NO_FATAL_FAILURE(until_burst_sent(b));
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    b.until_phase(ECUIO_OPERATION_PHASE_IGNITION_OFF, 40000);
    ASSERT_EQ(b.state().phase, ECUIO_OPERATION_PHASE_IGNITION_OFF)
        << "the abort's close asks, it doesn't skip the question";
    b.passes(20);
    EXPECT_EQ(b.state().phase, ECUIO_OPERATION_PHASE_IGNITION_OFF);
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    EXPECT_EQ(last_of(b.sent, kClearAll), b.sent.size());
}

TEST(SessionOperationTest, AClosingRoutinesRestartIsNotTakenForTheKeyOff)
{
    Bench b;
    int64_t restarted = -1;
    uint32_t before = 0, silent = 0, back = 0, off = 0;
    uint32_t back_at_clear = 0, off_at_clear = 0;
    bool asked = false;
    b.each_pass = [&asked](Bench& x) {
        asked = asked || x.state().phase == ECUIO_OPERATION_PHASE_IGNITION_OFF;
    };
    b.script = [&](const Bytes& q, size_t, Answer* a) {
        if (q == kRoutine) {
            a->frames = {Bytes{0x71, 0x01, 0x02, 0x00}};
            restarted = b.now;
            return true;
        }
        if (q == kClearAll) {
            back_at_clear = back;
            off_at_clear = off;
            return true;
        }
        if (q != kWake || restarted < 0) {
            return false;
        }
        const int64_t t = b.now - restarted;
        const bool answered =
            t < 300 * kMs || (t >= 3300 * kMs && t < 4300 * kMs);
        ++(t < 300 * kMs ? before
                         : (t < 3300 * kMs ? silent : (answered ? back : off)));
        if (answered) {
            a->frames = {Bytes{0x50, 0x01, 0x00, 0x32, 0x01, 0xF4}};
        }
        return true;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(routine_made()));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(40000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_TRUE(asked) << "the person was asked to turn the ignition off";
    EXPECT_GE(before, 1u) << "a poll answered before the restart's silence";
    EXPECT_GE(silent, 3u) << "three polls unanswered in the restart";
    ASSERT_LT(last_of(b.sent, kClearAll), b.sent.size());
    EXPECT_GE(back_at_clear, 1u) << "no clear before the module came back";
    EXPECT_GE(off_at_clear, 3u)
        << "the clear only after three unanswered polls after an answer";
    EXPECT_TRUE(
        has_line(closing_lines(b.s),
                 "run closing  7E8  10 01  unanswered: the ignition is off"));
}

TEST(SessionOperationTest, AnUnfinishedReadSendsNoClosingRoutine)
{
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start(routine_made()));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    b.until_phase(ECUIO_OPERATION_PHASE_READING, 20000);
    ASSERT_EQ(b.state().phase, ECUIO_OPERATION_PHASE_READING);
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    b.until_ended(20000);
    EXPECT_EQ(last_of(b.sent, kRoutine), b.sent.size())
        << "a read that didn't finish asks nothing";
    EXPECT_EQ(last_of(b.sent, kClearAll), b.sent.size());
    EXPECT_TRUE(has_line(closing_lines(b.s),
                         "run closing  7E8  10 01  the read didn't finish: no "
                         "ignition-off close"));
}

TEST(SessionOperationTest, AKeyOffPollThatNeverWentIsNeitherAnswerNorSilence)
{
    for (const ecuio_talk_end end :
         {ecuio_talk_end::lapsed, ecuio_talk_end::unsent}) {
        ecuio_operation::session_run o;
        o.keyoff = ecuio_operation::keyoff_step::asking;
        o.keyoff_heard = true;
        o.keyoff_silent = 2;
        ecuio_talk_result r{};
        r.end = end;
        ecuio_operation::keyoff_told(
            nullptr, o, ecuio_operation::closing_ask::keyoff, r, 0);
        EXPECT_EQ(o.keyoff_silent, 2u) << "the count is kept";
        EXPECT_EQ(o.keyoff, ecuio_operation::keyoff_step::asking);
    }
}

TEST(SessionOperationTest, AModulesUnaskedFloodIsNoAnswerToAKeyOffPoll)
{
    Bench b;
    key_off_after(b, 300 * kMs);
    b.node.s.boot.restart.keyoff = false;
    int polls = 0;
    b.script = [&b, &polls](const Bytes& q, size_t, Answer* out) {
        if (q != kWake ||
            b.s->operation->keyoff != ecuio_operation::keyoff_step::asking) {
            return false;
        }
        out->frames = {Bytes{0x41, 0x05, 0x3E}, Bytes{0x41, 0x05, 0x3E}};
        if (polls++ == 0) {
            out->frames.push_back({0x50, 0x01, 0x00, 0x32, 0x01, 0xF4});
        }
        return true;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made()));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    EXPECT_EQ(polls, 4) << "one answered, then three flooded and unanswered";
    EXPECT_LT(last_of(b.sent, kClearAll), b.sent.size());
    EXPECT_TRUE(
        has_line(closing_lines(b.s),
                 "run closing  7E8  10 01  unanswered: the ignition is off"));
}

TEST(SessionOperationTest, AKeyOffEndsEveryModulesSessionChanges)
{
    Bench b;
    key_off_after(b, 300 * kMs);
    const Bytes extended = {0x10, 0x03};
    b.beside[0].answer = [&extended](const Bytes& q, Answer* a) {
        if (q != extended) {
            return false;
        }
        a->frames = {Bytes{0x50, 0x03, 0x00, 0x32, 0x01, 0xF4}};
        return true;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made()));
    ASSERT_TRUE(ecuio_engine_session_enter(b.e.get(), 1));
    for (int i = 0;
         i < 200 && b.e->chans[1].session_step != ECUIO_SESSION_STATE_ENTERED;
         ++i) {
        b.pass();
    }
    ASSERT_EQ(b.e->chans[1].session_step, ECUIO_SESSION_STATE_ENTERED);
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    const size_t ended = b.beside[0].heard.size();
    EXPECT_FALSE(ecuio_engine_session_enter(b.e.get(), 1))
        << "a conversation step enters no module judged off";
    const int64_t after = b.now + 3000 * kMs;
    for (int i = 0; i < 20000 && b.now < after; ++i) {
        b.pass();
    }
    const std::vector<Bytes> late(b.beside[0].heard.begin() +
                                      static_cast<std::ptrdiff_t>(ended),
                                  b.beside[0].heard.end());
    EXPECT_EQ(std::count(late.begin(), late.end(), extended), 0)
        << "no 10 03 to the module beside after the key off";
    ecuio_request q{};
    EXPECT_FALSE(ecuio_engine_session_leave(b.e.get(), 1, &q))
        << "no 10 01 to the module beside at the session's close";
}

TEST(SessionOperationTest, ACancelAtTheIgnitionOffQuestionKeepsTheCopy)
{
    Bench b;
    key_off_after(b, -1);
    ASSERT_NO_FATAL_FAILURE(b.start(keyoff_made()));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    b.until_phase(ECUIO_OPERATION_PHASE_IGNITION_OFF, 20000);
    ASSERT_EQ(b.state().phase, ECUIO_OPERATION_PHASE_IGNITION_OFF);
    b.passes(20);
    EXPECT_EQ(b.state().phase, ECUIO_OPERATION_PHASE_IGNITION_OFF)
        << "no timer ends the question while the module answers";
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(last_of(b.sent, kClearAll), b.sent.size());
    for (const auto& f : b.functional) {
        EXPECT_NE(f.second, kObdClear);
    }
    EXPECT_TRUE(b.beside[0].heard.empty() ||
                last_of(b.beside[0].heard, kClearAll) ==
                    b.beside[0].heard.size());
}

}
