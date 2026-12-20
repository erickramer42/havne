#include "../plugin/plugin_kernel_support.h"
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
const Bytes kFree = {0x10, 0x81};
const Bytes kRead = {0x19, 0x02, 0xAF};
const Bytes kRoutine = {0x31, 0x01, 0x02, 0x00};
constexpr uint32_t kMayClear =
    ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR;
constexpr int64_t kMs = engine_talk_test::kMs;
const char* const kRoutineOnly = R"([{"request": "31 01 02 00"}])";

conversation_test::Made made_of(uint32_t beside, const char* leave,
                                bool burst = true)
{
    kernel_test::Kernel k = sim_kernel();
    if (!burst) {
        k.functional.clear();
    }
    k.plan_extra =
        R"(, "closing": )" + std::string(kRoutineOnly) +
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

size_t at_of(const Bench& b, const Bytes& q)
{
    return static_cast<size_t>(std::find(b.sent.begin(), b.sent.end(), q) -
                               b.sent.begin());
}

int64_t first_after(const Beside& m, const Bytes& q, int64_t from)
{
    for (size_t i = 0; i < m.heard.size(); ++i) {
        if (m.heard[i] == q && m.heard_at[i] >= from) {
            return m.heard_at[i];
        }
    }
    return -1;
}

std::string joined(const std::vector<std::string>& lines)
{
    std::string out;
    for (const std::string& l : lines) {
        out += l + '\n';
    }
    return out;
}

TEST(SessionOperationTest, TheLeaveFollowsTheClosingRoutineAtOnce)
{
    struct Row {
        const char* leave;
        Bytes sent;
    };
    const Row rows[] = {{nullptr, kWake},
                        {"default", kWake},
                        {"reset", kReset},
                        {"routine", kWake}};
    for (const Row& row : rows) {
        SCOPED_TRACE(row.leave == nullptr ? "(none)" : row.leave);
        Bench b;
        b.node.s.kernel.on = true;
        b.node.s.boot.restart.on = true;
        b.node.s.boot.restart.never = true;
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(0, row.leave)));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_SAVED);
        const size_t at = at_of(b, kRoutine);
        ASSERT_LT(at + 1, b.sent.size());
        EXPECT_EQ(b.sent[at + 1], row.sent);
    }
}

TEST(SessionOperationTest, AResetModuleIsWaitedForByItsAnswer)
{
    Bench b;
    b.node.s.kernel.on = true;
    ecuio_sim_restart& r = b.node.s.boot.restart;
    r.on = true;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, "reset")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(r.restarts, 1u);
    size_t polls = 0;
    for (size_t i = at_of(b, kReset); i < b.sent.size(); ++i) {
        polls += b.sent[i] == kWake ? 1u : 0u;
    }
    EXPECT_GT(polls, 1u) << "asked again while the reset left it silent";
    const size_t read = static_cast<size_t>(
        std::find(b.sent.begin() +
                      static_cast<std::ptrdiff_t>(at_of(b, kReset)),
                  b.sent.end(), kRead) -
        b.sent.begin());
    ASSERT_LT(read, b.sent.size());
    EXPECT_GE(b.sent_at[read], r.back_us) << "its codes once it answered";
    EXPECT_GE(first_after(b.beside[0], kRead, r.answered_us), r.back_us)
        << "the modules beside after it too";
}

TEST(SessionOperationTest, ARoutineLeaveWaitsForTheRestartItsRoutineBegan)
{
    struct Row {
        const char* name;
        uint16_t routine;
        bool restarts;
    };
    const Row rows[] = {{"answered", 0x0200, true}, {"refused", 0, false}};
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        b.node.s.kernel.on = true;
        ecuio_sim_restart& r = b.node.s.boot.restart;
        r.on = true;
        r.routine = row.routine;
        r.up_us = 300 * kMs;
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(0, "routine")));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_EQ(r.restarts, row.restarts ? 1u : 0u);
        const size_t routine = at_of(b, kRoutine);
        const auto read = static_cast<size_t>(
            std::find(b.sent.begin() + static_cast<std::ptrdiff_t>(routine),
                      b.sent.end(), kRead) -
            b.sent.begin());
        ASSERT_LT(read, b.sent.size());
        const auto polls = static_cast<size_t>(std::count(
            b.sent.begin() + static_cast<std::ptrdiff_t>(routine),
            b.sent.begin() + static_cast<std::ptrdiff_t>(read), kWake));
        if (!row.restarts) {
            EXPECT_EQ(polls, 1u) << "the leave's answer is its return";
            continue;
        }
        EXPECT_GT(polls, 2u) << "asked through its answers and its silence";
        EXPECT_GE(b.sent_at[read], r.back_us) << "its codes once it is back";
        ecuio_request close{};
        EXPECT_TRUE(ecuio_engine_session_leave(b.e.get(), 0, &close))
            << "the close's own 10 01 still goes after a restart";
    }
}

TEST(SessionOperationTest, TheModulesBesideLeaveTheBurstsSessionAtTheRestart)
{
    struct Row {
        const char* name;
        bool burst;
        size_t unsent;
        size_t own;
        size_t closed;
        size_t shut;
        size_t silent;
        const char* line;
    };
    constexpr size_t kNone = 3;
    const Row rows[] = {
        {"a burst held them", true, kNone, kNone, kNone, kNone, kNone,
         "restarted: 3 of 3 modules beside"},
        {"no burst", false, kNone, kNone, kNone, kNone, kNone, nullptr},
        {"one 10 01 unsent", true, 1, kNone, kNone, kNone, kNone,
         "restarted: 2 of 2 modules beside"},
        {"one in its own session", true, kNone, 2, kNone, kNone, kNone,
         "restarted: 2 of 2 modules beside"},
        {"one closed", true, kNone, kNone, 0, kNone, kNone,
         "restarted: 3 of 3 modules beside"},
        {"one never opened", true, kNone, kNone, kNone, 0, kNone,
         "restarted: 2 of 2 modules beside"},
        {"one silent before the run", true, kNone, kNone, kNone, kNone, 1,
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
        if (row.silent != kNone) {
            b.beside[row.silent].answer =
                [](const Bytes&, session_operation::Answer*) { return true; };
        }
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(3, "reset", row.burst)));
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
                      row.burst && i != row.own && i != row.shut &&
                              i != row.silent
                          ? 1
                          : 0)
                << "one 10 01 each, only to a module a burst held";
            if (row.burst && i != row.own) {
                EXPECT_GE(m.default_us, r.back_us)
                    << "back at the restart, not before";
            }
        }
        std::vector<int64_t> frees;
        for (size_t i = 0; i < b.functional.size(); ++i) {
            if (b.functional[i].second == kFree) {
                frees.push_back(b.functional_at[i]);
            }
        }
        ASSERT_EQ(frees.size(), row.burst ? 1u : 0u)
            << "one functional 10 81, for the modules no 10 01 reaches";
        if (row.burst) {
            EXPECT_GE(frees[0], r.back_us) << "at the restart, not before";
            for (const Beside& m : b.beside) {
                EXPECT_EQ(first_after(m, kWake, 0) != -1 &&
                              first_after(m, kWake, 0) < frees[0],
                          false)
                    << "the functional 10 81 first";
            }
            EXPECT_LT(b.beside_held_after_return(), 2500 * kMs)
                << "the run's module ran alone past the vehicle's 2.5 s";
        }
        if (row.closed != kNone) {
            const auto wake_at = [&b](size_t i) {
                return first_after(b.beside[i], kWake, 0);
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

TEST(SessionOperationTest, ACanceledRunReturnsTheModulesBesideOnlyAtTheRestart)
{
    struct Row {
        const char* name;
        enum { closing, burst, unentered } at;
        bool never;
    };
    const Row rows[] = {{"canceled in the closing", Row::closing, false},
                        {"canceled in the burst", Row::burst, false},
                        {"canceled before its entry", Row::unentered, false},
                        {"canceled, the reset ignored", Row::closing, true}};
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        b.node.s.kernel.on = true;
        const ecuio_sim_restart& r = b.node.s.boot.restart;
        b.node.s.boot.restart.on = true;
        b.node.s.boot.restart.never = row.never;
        b.beside.resize(1);
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, "reset")));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation::session_run& o = *b.s->operation;
        const auto due = [&o, &row] {
            return row.at == Row::closing ? o.closing_left_us != 0
                   : row.at == Row::burst ? o.burst_sent
                                          : o.kept_out;
        };
        for (int i = 0; i < 20000 && !due(); ++i) {
            b.pass();
        }
        ASSERT_TRUE(due());
        ASSERT_TRUE(row.at != Row::unentered ||
                    o.own == ecuio_operation::own_step::none);
        ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_NE(v.end, ECUIO_OPERATION_END_NONE);
        const Beside& m = b.beside[0];
        EXPECT_EQ(std::count(m.heard.begin(), m.heard.end(), kWake),
                  row.never ? 0 : 1)
            << "returned once, and never with no restart seen";
        const size_t wake = at_of(b, kWake);
        if (row.at == Row::unentered) {
            ASSERT_LT(wake, b.sent.size()) << "the run's module asked first";
            EXPECT_GT(m.default_us, b.sent_at[wake])
                << "not before the run's module, held by the burst, answered";
        } else if (!row.never) {
            ASSERT_EQ(r.restarts, 1u);
            EXPECT_GE(m.default_us, r.back_us)
                << "not while the run's module is silent";
        }
    }
}

TEST(SessionOperationTest, AModuleSilentPastTheCeilingStopsTheClosing)
{
    Bench b;
    b.node.s.kernel.on = true;
    ecuio_sim_restart& r = b.node.s.boot.restart;
    r.on = true;
    r.down_us = 60000 * kMs;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, "reset")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED);
    EXPECT_NE(std::string(v.words).find("7E8 never came back"),
              std::string::npos)
        << v.words;
    const Beside& m = b.beside[0];
    EXPECT_EQ(first_after(m, kWake, 0), -1) << "never returned in silence";
    EXPECT_EQ(first_after(m, kRead, r.answered_us), -1)
        << "nothing read or cleared";
    EXPECT_NE(joined(closing_lines(b.s))
                  .find("10 01  never came back: nothing read or cleared"),
              std::string::npos)
        << joined(closing_lines(b.s));
}

TEST(SessionOperationTest, TheRestartIsAnAnswerAfterASilence)
{
    const struct {
        const char* what;
        int64_t up_us;
        bool never;
        int64_t down_us;
    } rows[] = {
        {"answers 400 ms before it restarts", 400 * kMs, false, 6000 * kMs},
        {"answers, then never again", 400 * kMs, false, 60000 * kMs},
        {"answers throughout", 0, true, 0}};
    for (const auto& row : rows) {
        SCOPED_TRACE(row.what);
        Bench b;
        b.node.s.kernel.on = true;
        ecuio_sim_restart& r = b.node.s.boot.restart;
        r.on = true;
        r.up_us = row.up_us;
        r.never = row.never;
        r.down_us = row.down_us;
        b.beside.resize(1);
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, "reset")));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        const Beside& m = b.beside[0];
        const std::string lines = joined(closing_lines(b.s));
        if (row.down_us > 30000 * kMs) {
            EXPECT_NE(std::string(v.words).find("7E8 never came back"),
                      std::string::npos)
                << v.words;
            EXPECT_EQ(first_after(m, kWake, 0), -1);
            continue;
        }
        if (!row.never) {
            ASSERT_EQ(r.restarts, 1u);
            EXPECT_GE(first_after(m, kWake, 0), r.back_us)
                << "an answer before the restart returns no module beside";
            continue;
        }
        EXPECT_EQ(first_after(m, kWake, 0), -1) << "left to fall back at S3";
        EXPECT_NE(first_after(m, kRead, r.answered_us), -1)
            << "the codes after still judge the car";
        EXPECT_NE(std::string(v.words).find("restart was not seen"),
                  std::string::npos)
            << v.words;
        EXPECT_NE(lines.find("answered throughout, its restart not seen"),
                  std::string::npos)
            << lines;
        EXPECT_EQ(lines.find("never came back"), std::string::npos) << lines;
    }
}

TEST(SessionOperationTest, AModuleBesideBusyOrSilentIsAskedAgainUntilItAnswers)
{
    for (const bool busy : {true, false}) {
        SCOPED_TRACE(busy ? "busy" : "silent");
        Bench b;
        b.node.s.kernel.on = true;
        b.node.s.boot.restart.on = true;
        b.beside.resize(1);
        Beside& m = b.beside[0];
        m.answer = [&m, busy](const Bytes& q, session_operation::Answer* a) {
            if (q == kWake &&
                std::count(m.heard.begin(), m.heard.end(), kWake) == 1) {
                a->frames.assign(busy ? 1 : 0, Bytes{0x7F, 0x10, 0x21});
                return true;
            }
            return false;
        };
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(1, "reset")));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_EQ(std::count(m.heard.begin(), m.heard.end(), kWake), 2);
        EXPECT_NE(joined(closing_lines(b.s))
                      .find("restarted: 1 of 1 modules beside answered"),
                  std::string::npos)
            << joined(closing_lines(b.s));
    }
}

TEST(SessionOperationTest, TheClosingIsNotDoneWhileAReturnIsOwed)
{
    const ecuio_operation::plan p;
    ecuio_operation::session_run o;
    o.p = &p;
    EXPECT_FALSE(ecuio_operation::closing_done(o))
        << "the return still owed holds the run's end";
    o.closing_returned = true;
    EXPECT_TRUE(ecuio_operation::closing_done(o));
}

} // namespace
