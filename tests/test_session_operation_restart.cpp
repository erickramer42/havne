#include "plugin_kernel_support.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace {

using engine_talk_test::Bytes;
using session_operation::Bench;
using session_operation::Beside;
using session_operation::closing_lines;
using session_operation::sim_kernel;

const Bytes kWake = {0x10, 0x01};
const Bytes kReset = {0x11, 0x01};
const Bytes kRoutine = {0x31, 0x01, 0x02, 0x00};
const Bytes kKeep = {0x3E, 0x80};
constexpr uint32_t kMayClear =
    ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR;
constexpr int64_t kMs = engine_talk_test::kMs;
const char* const kRoutineThenModules =
    R"([{"request": "31 01 02 00"}, {"request": "14 FF FF FF", "modules": "all"}])";
const char* const kModulesOnly =
    R"([{"request": "14 FF FF FF", "modules": "all"}])";

conversation_test::Made made_of(uint32_t beside, const std::string& closing,
                                const char* leave, bool burst = true)
{
    kernel_test::Kernel k = sim_kernel();
    if (!burst) {
        k.functional.clear();
    }
    k.plan_extra =
        R"(, "closing": )" + closing +
        (leave == nullptr ? std::string()
                          : R"(, "leave": ")" + std::string(leave) + "\"");
    conversation_test::Made m = session_operation::kernel_made(k);
    std::string ecus = R"([{"id": "pcm", "rx": "7E8"})";
    for (uint32_t i = 0; i < beside; ++i) {
        char rx[12], tx[12];
        std::snprintf(rx, sizeof rx, "%X", 0x608u + 0x10u * i);
        std::snprintf(tx, sizeof tx, "%X", 0x600u + 0x10u * i);
        ecus += R"(, {"id": "m)" + std::to_string(i) + R"(", "rx": ")" + rx +
                R"(", "tx": ")" + tx + "\"}";
    }
    m.ecus = ecus + "]";
    return m;
}

size_t routine_at(const Bench& b)
{
    return static_cast<size_t>(
        std::find(b.sent.begin(), b.sent.end(), kRoutine) - b.sent.begin());
}

std::vector<int64_t> wakes_after_routine(const Bench& b)
{
    std::vector<int64_t> out;
    for (size_t i = routine_at(b) + 1; i < b.sent.size(); ++i) {
        if (b.sent[i] == kWake) {
            out.push_back(b.sent_at[i]);
        }
    }
    return out;
}

std::string joined(const std::vector<std::string>& lines)
{
    std::string out;
    for (const std::string& l : lines) {
        out += l + '\n';
    }
    return out;
}

TEST(SessionOperationTest, TheDefaultAndResetLeavesFollowARoutineAtOnce)
{
    struct Row {
        const char* leave;
        Bytes sent;
    };
    const Row rows[] = {
        {nullptr, kWake}, {"default", kWake}, {"reset", kReset}};
    for (const Row& row : rows) {
        SCOPED_TRACE(row.leave == nullptr ? "(none)" : row.leave);
        Bench b;
        b.node.s.kernel.on = true;
        b.node.s.boot.restart.on = true;
        b.node.s.boot.restart.never = true;
        ASSERT_NO_FATAL_FAILURE(
            b.start(made_of(0, R"([{"request": "31 01 02 00"}])", row.leave)));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
        const size_t at = routine_at(b);
        ASSERT_LT(at + 1, b.sent.size());
        EXPECT_GE(b.node.s.boot.restart.answered_us, 0) << "answered 71";
        EXPECT_EQ(b.sent[at + 1], row.sent);
        EXPECT_LT(b.sent_at[at + 1] - b.node.s.boot.restart.answered_us,
                  100 * kMs);
    }
}

TEST(SessionOperationTest, TheFirstAnswerWakesADefaultLeave)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.node.s.boot.restart.on = true;
    b.node.s.boot.restart.never = true;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, kRoutineThenModules, nullptr)));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    size_t polls_at_back = 0;
    for (int i = 0; i < 20000 && b.state().end == ECUIO_OPERATION_END_NONE;
         ++i) {
        b.pass();
        const ecuio_operation::session_run& o = *b.s->operation;
        if (polls_at_back == 0 && o.closing_left_us != 0 &&
            o.mods[o.channel].back) {
            polls_at_back = wakes_after_routine(b).size();
        }
    }
    EXPECT_EQ(b.state().end, ECUIO_OPERATION_END_SAVED);
    EXPECT_EQ(polls_at_back, 2u) << "the leave, then its first poll";
    EXPECT_EQ(b.node.s.boot.restart.restarts, 0u);
}

TEST(SessionOperationTest, ARoutineLeaveLetsTheModuleRestart)
{
    Bench b;
    b.node.s.kernel.on = true;
    ecuio_sim_restart& r = b.node.s.boot.restart;
    r.on = true;
    r.short_us = 300 * kMs;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(
        b.start(made_of(1, kRoutineThenModules, "routine")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(r.short_restarts, 0u) << "no 10 01 inside the short window";
    EXPECT_EQ(r.restarts, 1u) << "the routine's own restart";
    const std::vector<int64_t> wakes = wakes_after_routine(b);
    ASSERT_FALSE(wakes.empty());
    EXPECT_GE(wakes.front() - r.answered_us, 500 * kMs)
        << "the first poll one interval after the routine's answer";
    bool gone = false;
    for (const int64_t at : wakes) {
        gone = gone || ecuio_sim_restart_gone(r, at);
    }
    EXPECT_TRUE(gone) << "a poll the restart left unanswered";
    EXPECT_EQ(joined(closing_lines(b.s)).find("never came back"),
              std::string::npos);
}

TEST(SessionOperationTest, TheModulesBesideLeaveTheBurstsSessionAtTheRestart)
{
    struct Row {
        const char* name;
        bool burst;
        size_t unsent; /* the module beside whose 10 01 the adapter drops */
        size_t own;    /* the module beside in its own declared session */
        size_t closed; /* the module beside no filter holds open */
        size_t shut;   /* the module beside no filter can open */
        const char* line;
    };
    constexpr size_t kNone = 3;
    const Row rows[] = {
        {"a burst held them", true, kNone, kNone, kNone, kNone,
         "restarted: 3 of 3 modules beside"},
        {"no burst", false, kNone, kNone, kNone, kNone, nullptr},
        {"one 10 01 unsent", true, 1, kNone, kNone, kNone,
         "restarted: 2 of 2 modules beside"},
        {"one in its own session", true, kNone, 2, kNone, kNone,
         "restarted: 2 of 2 modules beside"},
        {"one closed", true, kNone, kNone, 0, kNone,
         "restarted: 3 of 3 modules beside"},
        {"one never opened", true, kNone, kNone, kNone, 0,
         "restarted: 2 of 2 modules beside"},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        b.node.s.kernel.on = true;
        const ecuio_sim_restart& r = b.node.s.boot.restart;
        b.node.s.boot.restart.on = true;
        b.beside.resize(3);
        b.filters = row.closed != kNone ? 8 : row.shut != kNone ? 1 : 2;
        for (const size_t i : {row.closed, row.shut}) {
            if (i != kNone) {
                b.beside[i].no_reads = true;
            }
        }
        if (row.unsent != kNone) {
            b.beside[row.unsent].unsent = [](const Bytes& q) {
                return q == kWake;
            };
        }
        ASSERT_NO_FATAL_FAILURE(
            b.start(made_of(3, kRoutineThenModules, "routine", row.burst)));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation::session_run& o = *b.s->operation;
        for (int i = 0; i < 20000 && o.closing_left_us == 0; ++i) {
            b.pass();
        }
        if (row.own != kNone) {
            b.e->chans[row.own + 1].session_step = ECUIO_SESSION_STATE_ENTERED;
        }
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        ASSERT_EQ(r.restarts, 1u);
        for (size_t i = 0; i < b.beside.size(); ++i) {
            const Beside& m = b.beside[i];
            EXPECT_EQ(std::count(m.heard.begin(), m.heard.end(), kWake),
                      row.burst && i != row.own && i != row.shut ? 1 : 0)
                << "one 10 01 each, only to a module a burst held";
            if (row.burst && i != row.unsent && i != row.own && i != row.shut) {
                EXPECT_GE(m.default_us, r.back_us)
                    << "a 10 01 at the restart, not before";
            }
        }
        if (row.burst && row.unsent == kNone && row.own == kNone &&
            row.shut == kNone) {
            EXPECT_LT(b.beside_held_after_return(), 2500 * kMs)
                << "the run's module ran alone past the vehicle's 2.5 s";
        }
        if (row.closed != kNone) {
            const auto wake_at = [&b](size_t i) {
                const Beside& m = b.beside[i];
                const auto at =
                    std::find(m.heard.begin(), m.heard.end(), kWake);
                return at == m.heard.end() ? int64_t{-1}
                                           : m.heard_at[static_cast<size_t>(
                                                 at - m.heard.begin())];
            };
            for (size_t i = 0; i < b.beside.size(); ++i) {
                if (i != row.closed) {
                    EXPECT_LT(wake_at(i), wake_at(row.closed))
                        << "the open modules first, not behind a visit";
                }
            }
        }
        const std::string lines = joined(closing_lines(b.s));
        EXPECT_EQ(lines.find(row.line != nullptr ? row.line : "restarted:") !=
                      std::string::npos,
                  row.line != nullptr)
            << lines;
    }
}

TEST(SessionOperationTest, ARoutineLeavesModuleThatNeverRestartsIsSaid)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.node.s.boot.restart.on = true;
    b.node.s.boot.restart.never = true;
    b.beside.resize(1);
    size_t unsent = 0;
    b.unsent = [&b, &unsent](const Bytes& q) {
        const bool drop =
            q == kWake && !b.sent.empty() && b.sent.back() == kRoutine;
        unsent += drop ? 1u : 0u;
        return drop;
    };
    ASSERT_NO_FATAL_FAILURE(
        b.start(made_of(1, kRoutineThenModules, "routine")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    ASSERT_GT(unsent, 0u);
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_NOT_RESTARTED, 0u);
    EXPECT_NE(std::string(v.words).find(
                  "the closing: 7E8 didn't restart: turn the ignition off "
                  "and on"),
              std::string::npos)
        << v.words;
    const std::vector<int64_t> wakes = wakes_after_routine(b);
    const std::string polls = std::to_string(wakes.size() - unsent);
    EXPECT_NE(joined(closing_lines(b.s))
                  .find("run closing  7E8  10 01  answered " + polls + " of " +
                        polls + " polls: it didn't restart"),
              std::string::npos)
        << joined(closing_lines(b.s));
    EXPECT_FALSE(b.beside[0].lost) << "the read and the clears still go";
}

TEST(SessionOperationTest, ACanceledRunReturnsTheModulesBesideOnlyAtTheRestart)
{
    struct Row {
        const char* name;
        const char* leave;
        bool gone;  /* canceled while the run's module is gone, else at once */
        bool never; /* the run's module never restarts */
    };
    const Row rows[] = {
        {"canceled before its module drops out", "routine", false, false},
        {"canceled while its module is gone", "routine", true, false},
        {"canceled and it never restarts", "routine", false, true},
        {"a reset leave canceled", "reset", false, false}};
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        b.node.s.kernel.on = true;
        const ecuio_sim_restart& r = b.node.s.boot.restart;
        b.node.s.boot.restart.on = true;
        b.node.s.boot.restart.never = row.never;
        b.beside.resize(1);
        const bool routine = std::string(row.leave) == "routine";
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(
            1, routine ? kRoutineThenModules : kModulesOnly, row.leave)));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation::session_run& o = *b.s->operation;
        const auto due = [&o, &row] {
            return row.gone ? o.mods[o.channel].gone : o.closing_left_us != 0;
        };
        for (int i = 0; i < 20000 && !due(); ++i) {
            b.pass();
        }
        ASSERT_TRUE(due());
        ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_NE(v.end, ECUIO_OPERATION_END_NONE);
        const Beside& m = b.beside[0];
        const std::string lines = joined(closing_lines(b.s));
        EXPECT_FALSE(b.beside_live_in_silence())
            << "never back in default while the run's module is silent";
        if (!routine) {
            EXPECT_EQ(std::count(m.heard.begin(), m.heard.end(), kWake), 0)
                << "no restart to wait for: they leave by S3";
            continue;
        }
        if (row.never) {
            EXPECT_EQ(std::count(m.heard.begin(), m.heard.end(), kWake), 0)
                << "no restart, so no return";
            EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_NOT_RESTARTED, 0u);
            EXPECT_NE(lines.find("polls: it didn't restart"), std::string::npos)
                << lines;
            continue;
        }
        ASSERT_EQ(r.restarts, 1u);
        const size_t wake = static_cast<size_t>(
            std::find(m.heard.begin(), m.heard.end(), kWake) - m.heard.begin());
        ASSERT_LT(wake, m.heard.size()) << "returned at the restart";
        EXPECT_EQ(std::count(m.heard.begin(), m.heard.end(), kWake), 1);
        EXPECT_GE(m.heard_at[wake], r.back_us)
            << "not while the run's module is silent";
        EXPECT_NE(lines.find("10 01  restarted: 1 of 1 modules beside"),
                  std::string::npos)
            << lines;
    }
}

TEST(SessionOperationTest, TheClosingIsNotDoneWhileAReturnIsOwed)
{
    const ecuio_operation::plan p;
    ecuio_operation::session_run o;
    o.p = &p;
    ASSERT_TRUE(ecuio_operation::closing_done(o));
    o.closing_restarted_us = 1;
    o.burst_sent = true;
    EXPECT_FALSE(ecuio_operation::closing_done(o))
        << "a closed module's return still owed holds the run's end";
    o.closing_returned = true;
    EXPECT_TRUE(ecuio_operation::closing_done(o));
}

TEST(SessionOperationTest, TheRestartWordsLeaveRoomForEveryModuleNamed)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.beside.resize(9);
    ASSERT_NO_FATAL_FAILURE(
        b.start(made_of(9, kRoutineThenModules, "routine")));
    ecuio_operation::session_run o;
    o.closing_unrestarted = true;
    for (uint32_t m = 1; m <= 9; ++m) {
        o.mods[m].ended = true;
        o.mods[m].kind = ecuio_operation::closing_kind::unanswered;
    }
    char words[sizeof o.view.words];
    ecuio_operation::closing_summary(b.s, o, words, sizeof words);
    EXPECT_NE(std::string(words).find("never answered: 608, "),
              std::string::npos)
        << words;
    EXPECT_NE(std::string(words).find(", 688"), std::string::npos)
        << "the last module named, not cut: " << words;
}

TEST(SessionOperationTest, ACancelSendsTheRoutineWithoutTheS3Wait)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.node.s.boot.restart.on = true;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(
        b.start(made_of(1, kRoutineThenModules, "routine")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation::session_run& o = *b.s->operation;
    for (int i = 0; i < 20000 && o.r.at != ecuio_operation::run_stage::leave;
         ++i) {
        b.pass();
    }
    ASSERT_TRUE(o.r.at == ecuio_operation::run_stage::leave);
    ASSERT_EQ(routine_at(b), b.sent.size()) << "the routine waits S3";
    const int64_t kept = o.kept_last_us;
    ASSERT_NE(kept, 0);
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    for (int i = 0; i < 20000 && routine_at(b) == b.sent.size(); ++i) {
        b.pass();
    }
    ASSERT_LT(routine_at(b), b.sent.size());
    EXPECT_LT(b.sent_at[routine_at(b)] - kept, ECUIO_ENGINE_S3_US)
        << "a cancel ends the wait for S3";
    EXPECT_NE(b.until_ended(20000).end, ECUIO_OPERATION_END_NONE);
}

TEST(SessionOperationTest, NoModuleIsHeldWhileTheRunsModuleRestarts)
{
    Bench b;
    b.node.s.kernel.on = true;
    ecuio_sim_restart& r = b.node.s.boot.restart;
    r.on = true;
    r.up_us = 500 * kMs;
    r.down_us = 1000 * kMs;
    b.beside.resize(1);
    b.beside[0].stores = true;
    ASSERT_NO_FATAL_FAILURE(
        b.start(made_of(1, kRoutineThenModules, "routine")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
    EXPECT_EQ(r.restarts, 1u);
    EXPECT_FALSE(b.beside[0].stored)
        << "the run's module came back while the burst's session held it";
    const size_t routine = routine_at(b);
    ASSERT_LT(routine, b.sent.size());
    int64_t kept = -1;
    for (size_t i = 0; i < b.functional.size(); ++i) {
        if (b.functional[i].second == kKeep &&
            b.functional_at[i] <= b.sent_at[routine]) {
            kept = b.functional_at[i];
        }
    }
    EXPECT_GE(b.sent_at[routine] - kept, ECUIO_SIM_S3_US)
        << "the routine goes S3 after the last functional keep-alive";
    const Beside& m = b.beside[0];
    const size_t clear =
        static_cast<size_t>(std::find(m.heard.begin(), m.heard.end(),
                                      Bytes{0x14, 0xFF, 0xFF, 0xFF}) -
                            m.heard.begin());
    ASSERT_LT(clear, m.heard.size());
    EXPECT_GE(m.heard_at[clear] - kept, Beside::kS3Us)
        << "the floor counts from the last functional keep-alive";
    EXPECT_LT(m.heard_at[clear] - b.sent_at[routine], Beside::kS3Us)
        << "not from the leave";
}

TEST(SessionOperationTest, ARoutineWithNoAnswerIsFollowedByTheLeave)
{
    struct Row {
        const char* name;
        std::vector<Bytes> frames;
    };
    const Row rows[] = {{"refused", {Bytes{0x7F, 0x31, 0x22}}}, {"silent", {}}};
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        b.node.s.kernel.on = true;
        b.beside.resize(1);
        b.script = [&row](const Bytes& q, size_t,
                          session_operation::Answer* a) {
            a->frames = row.frames;
            return q == kRoutine;
        };
        ASSERT_NO_FATAL_FAILURE(
            b.start(made_of(1, kRoutineThenModules, "routine")));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        size_t polls_at_back = 0;
        for (int i = 0; i < 20000 && b.state().end == ECUIO_OPERATION_END_NONE;
             ++i) {
            b.pass();
            const ecuio_operation::session_run& o = *b.s->operation;
            if (polls_at_back == 0 && o.closing_left_us != 0 &&
                o.mods[o.channel].back) {
                polls_at_back = wakes_after_routine(b).size();
            }
        }
        const ecuio_operation_state_t v = b.state();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        const size_t at = routine_at(b);
        ASSERT_LT(at + 1, b.sent.size());
        EXPECT_EQ(b.sent[at + 1], kWake) << "the 10 01 leave";
        EXPECT_EQ(polls_at_back, 2u) << "the leave, then its first poll";
        const Beside& m = b.beside[0];
        const size_t clear =
            static_cast<size_t>(std::find(m.heard.begin(), m.heard.end(),
                                          Bytes{0x14, 0xFF, 0xFF, 0xFF}) -
                                m.heard.begin());
        ASSERT_LT(clear, m.heard.size());
        EXPECT_GE(m.heard_at[clear] - b.sent_at[at + 1], Beside::kS3Us)
            << "the floor counts from the 10 01 leave, as a default leave's";
        EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_NOT_RESTARTED, 0u);
    }
}

TEST(SessionOperationTest, OneDroppedPollIsNoRestart)
{
    struct Row {
        const char* name;
        int64_t down_ms; /* the short way's silence from the first poll */
        size_t unsent;   /* the poll after the routine the adapter drops */
        size_t dropped;  /* sent polls the silence leaves unanswered */
    };
    constexpr size_t kNone = 99;
    const Row rows[] = {
        {"one unanswered poll", 600, kNone, 1},
        {"two unanswered, an unsent one between", 1700, 2, 2},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        b.node.s.kernel.on = true;
        ecuio_sim_restart& r = b.node.s.boot.restart;
        r.on = true;
        r.never = true;
        r.short_us = 1000 * kMs;
        r.short_down_us = row.down_ms * kMs;
        b.beside.resize(1);
        b.unsent = [&b, &row](const Bytes& q) {
            return q == kWake && wakes_after_routine(b).size() == row.unsent &&
                   routine_at(b) < b.sent.size();
        };
        ASSERT_NO_FATAL_FAILURE(
            b.start(made_of(1, kRoutineThenModules, "routine")));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_EQ(r.short_restarts, 1u)
            << "the first poll sent it the short way";
        const std::vector<int64_t> wakes = wakes_after_routine(b);
        size_t dropped = 0;
        for (size_t i = 0; i < wakes.size(); ++i) {
            dropped += i != row.unsent && ecuio_sim_restart_gone(r, wakes[i])
                           ? 1u
                           : 0u;
        }
        EXPECT_EQ(dropped, row.dropped);
        EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_NOT_RESTARTED, 0u);
        EXPECT_NE(joined(closing_lines(b.s)).find("polls: it didn't restart"),
                  std::string::npos)
            << joined(closing_lines(b.s));
    }
}

TEST(SessionOperationTest, ARoutineLeavesModuleThatStaysGoneNeverCameBack)
{
    Bench b;
    b.node.s.kernel.on = true;
    ecuio_sim_restart& r = b.node.s.boot.restart;
    r.on = true;
    r.down_us = 60000 * kMs;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(
        b.start(made_of(1, kRoutineThenModules, "routine")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_NOT_RESTARTED, 0u);
    EXPECT_NE(std::string(v.words).find("7E8 never came back"),
              std::string::npos)
        << v.words;
}

TEST(SessionOperationTest, ARoutineLeaveWaitsForTheModuleWithNoClear)
{
    Bench b;
    b.node.s.kernel.on = true;
    b.node.s.boot.restart.on = true;
    b.node.s.boot.restart.never = true;
    ASSERT_NO_FATAL_FAILURE(
        b.start(made_of(0, R"([{"request": "31 01 02 00"}])", "routine")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_NOT_RESTARTED, 0u);
    const std::vector<int64_t> wakes = wakes_after_routine(b);
    ASSERT_FALSE(wakes.empty());
    EXPECT_GE(wakes.front() - b.node.s.boot.restart.answered_us, 500 * kMs);
}

TEST(SessionOperationTest, AModuleTheClosingHearsIsNeverAnsweredNotSilent)
{
    struct Row {
        const char* heard;
        const char* leave;
    };
    const Row rows[] = {{"the read before the clear", nullptr},
                        {"the restart's 10 01", "routine"}};
    for (const Row& row : rows) {
        SCOPED_TRACE(row.heard);
        const bool restarts = row.leave != nullptr;
        Bench b;
        b.node.s.kernel.on = true;
        b.node.s.boot.restart.on = restarts;
        b.beside.resize(1);
        size_t reads = 0;
        b.beside[0].answer = [&reads, restarts](const Bytes& q,
                                                session_operation::Answer* a) {
            const bool read = q == session_operation::kCodesRead;
            reads += read ? 1u : 0u;
            if (read && reads > 1 && !restarts) {
                a->frames = {Bytes{0x59, 0x02, 0xFF}};
            }
            return !(restarts && q == kWake);
        };
        ASSERT_NO_FATAL_FAILURE(
            b.start(made_of(1, kRoutineThenModules, row.leave)));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
        const std::string lines = joined(closing_lines(b.s));
        EXPECT_EQ(lines.find("restarted: 1 of 1 modules beside answered") !=
                      std::string::npos,
                  restarts)
            << lines;
        EXPECT_NE(lines.find("run closing  608  14 FF FF FF  never answered"),
                  std::string::npos)
            << lines;
        EXPECT_NE(std::string(v.words).find("never answered: 608"),
                  std::string::npos)
            << v.words;
    }
}

} // namespace
