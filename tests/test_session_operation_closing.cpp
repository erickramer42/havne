#include "session_flash_support.h"
#include "session_operation_support.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace {

using engine_talk_test::Bytes;
using session_operation::Bench;
using session_operation::made;
using session_operation::PlanShape;

const Bytes kRoutine = {0x31, 0x01, 0xFF, 0x02};
const Bytes kLeave = {0x10, 0x01};
const Bytes kClear = {0x14, 0xFF, 0xFF, 0xFF};
const Bytes kObdClear = {0x04};

const char* const kClosing = R"("closing": [{"request": "31 01 FF 02"},)"
                             R"( {"request": "04", "functional": true},)"
                             R"( {"request": "14 FF FF FF"}], )";

PlanShape plan_of(const char* session, const std::string& extra)
{
    PlanShape p;
    p.session = session;
    if (std::string(session) == "programming") {
        p.address = "00080000";
    }
    p.upload = false;
    p.ident = false;
    p.extra = extra;
    return p;
}

conversation_test::Made made_of(const PlanShape& plan)
{
    session_operation::GuestShape g;
    g.begin = 0;
    return made(g, plan);
}

size_t at_of(const std::vector<Bytes>& sent, const Bytes& q)
{
    for (size_t i = 0; i < sent.size(); ++i) {
        if (sent[i] == q) {
            return i;
        }
    }
    return sent.size();
}

std::vector<std::string> closing_lines(const ecuio_session_t* s)
{
    std::vector<std::string> out;
    for (uint32_t i = 0; i < s->run_lines.count; ++i) {
        const std::string line = s->run_lines.text[i];
        if (line.rfind("run closing", 0) == 0) {
            out.push_back(line);
        }
    }
    return out;
}

} // namespace

/* The routine goes in the run's session before its leave, the clears
 * after it, every module's as a functional request; each answer is
 * logged, none judged */
TEST(SessionOperationTest, AClosingRoutineGoesBeforeTheLeaveAndItsClearsAfter)
{
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(plan_of("programming", kClosing))));
    ASSERT_EQ(b.begin(ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    const size_t routine = at_of(b.sent, kRoutine);
    const size_t leave = at_of(b.sent, kLeave);
    const size_t clear = at_of(b.sent, kClear);
    ASSERT_LT(clear, b.sent.size());
    EXPECT_LT(routine, leave);
    EXPECT_LT(leave, clear);
    size_t obd = b.functional.size();
    for (size_t i = 0; i < b.functional.size(); ++i) {
        obd = b.functional[i].second == kObdClear ? i : obd;
    }
    ASSERT_LT(obd, b.functional.size()) << "every module's clear";
    EXPECT_GT(b.functional_after[obd], leave);
    EXPECT_LE(b.functional_after[obd], clear);
    const size_t read = at_of(b.sent, Bytes{0x19, 0x02, 0xAF});
    EXPECT_LT(leave, read);
    EXPECT_LE(read + 1, b.functional_after[obd]) << "read before any clear";
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 4u);
    EXPECT_EQ(lines[0].rfind("run closing  7E8  31 01 FF 02  ", 0), 0u)
        << lines[0];
    EXPECT_EQ(lines[1], "run closing  7E8  19 02 AF  before the clear: no codes");
    EXPECT_EQ(lines[2], "run closing  7E8  04  sent to every module");
    EXPECT_EQ(lines[3].rfind("run closing  7E8  14 FF FF FF  ", 0), 0u)
        << lines[3];
}

/* A clear among the closing steps needs the person's word at the start */
TEST(SessionOperationTest, AClosingClearNeedsItsConfirmation)
{
    const struct {
        const char* closing;
        const char* words;
    } rows[] = {
        {R"("closing": [{"request": "14 FF FF FF"}], )",
         "the plan ends by clearing the module's trouble codes: confirm the "
         "clear first"},
        {R"("closing": [{"request": "04", "functional": true}], )",
         "the plan ends by clearing every module's trouble codes: confirm the "
         "clear first"},
        {R"("closing": [{"request": "31 01 FF 02"}], )", nullptr},
    };
    for (const auto& row : rows) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            b.start(made_of(plan_of("programming", row.closing))));
        const ecuio_status_t s = b.begin();
        if (row.words == nullptr) {
            EXPECT_EQ(s, ECUIO_OK) << ecuio_last_error_detail();
            b.until_ended();
        } else {
            EXPECT_EQ(s, ECUIO_ERR_INVALID_ARGUMENT) << row.closing;
            EXPECT_STREQ(ecuio_last_error_detail(), row.words);
        }
    }

    Bench other;
    ASSERT_NO_FATAL_FAILURE(
        other.start(made_of(plan_of("programming", kClosing))));
    other.s->part_written.fetch_or(1u << 1);
    EXPECT_EQ(
        other.begin(ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR),
        ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a module was left part-written: a clear sent to every "
                 "module would reach it; reconnect to recover it");
}

/* A run that never entered its session sends no routine, its clears
 * still after the leave; an extended run closes in its own session */
TEST(SessionOperationTest, AClosingRoutineIsSkippedOutsideTheRunsSession)
{
    Bench b;
    b.node.s.boot.entry_unanswered = 1;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(plan_of("programming", kClosing))));
    ASSERT_EQ(b.begin(ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_NO_ANSWER);
    EXPECT_EQ(at_of(b.sent, kRoutine), b.sent.size());
    const size_t leave = at_of(b.sent, kLeave);
    EXPECT_LT(leave, at_of(b.sent, kClear));
    EXPECT_LT(at_of(b.sent, kClear), b.sent.size());
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_FALSE(lines.empty());
    EXPECT_EQ(lines[0], "run closing  7E8  31 01 FF 02  skipped: the run's "
                        "session wasn't entered");

    Bench x;
    ASSERT_NO_FATAL_FAILURE(x.start(made_of(plan_of("extended", kClosing))));
    ASSERT_EQ(x.begin(ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(x.until_ended().end, ECUIO_OPERATION_END_SAVED);
    const size_t routine = at_of(x.sent, kRoutine);
    EXPECT_LT(routine, at_of(x.sent, kClear)) << "in the extended session";
}

/* A closing answer is logged and never judged: a 21 sends nothing
 * again, a 7E loses no session and no copy; a step the adapter didn't
 * send stops the rest */
TEST(SessionOperationTest,
     AClosingStepsAnswerIsLoggedAndAnUnsentOneStopsTheRest)
{
    for (const uint8_t nrc : {uint8_t{0x21}, uint8_t{0x7E}}) {
        Bench b;
        b.script = [nrc](const Bytes& q, size_t,
                         session_operation::Answer* out) {
            if (q != kRoutine) {
                return false;
            }
            out->frames = {{0x7F, 0x31, nrc}};
            return true;
        };
        ASSERT_NO_FATAL_FAILURE(
            b.start(made_of(plan_of("programming", kClosing))));
        ASSERT_EQ(
            b.begin(ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR),
            ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << int{nrc} << v.words;
        EXPECT_NE(v.name[0], '\0') << int{nrc};
        EXPECT_EQ(b.count(0x31), 1u) << int{nrc};
        EXPECT_LT(at_of(b.sent, kClear), b.sent.size());
        const std::vector<std::string> refused = closing_lines(b.s);
        ASSERT_FALSE(refused.empty());
        char want[64];
        std::snprintf(want, sizeof want,
                      "run closing  7E8  31 01 FF 02  refused %02X",
                      static_cast<unsigned>(nrc));
        EXPECT_EQ(refused[0], want);
    }
    Bench u;
    u.unsent = [](const Bytes& q) { return q == kRoutine; };
    ASSERT_NO_FATAL_FAILURE(u.start(made_of(plan_of("programming", kClosing))));
    ASSERT_EQ(u.begin(ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR),
              ECUIO_OK)
        << ecuio_last_error_detail();
    u.until_ended();
    EXPECT_EQ(at_of(u.sent, kClear), u.sent.size());
    EXPECT_TRUE(u.functional.empty() ||
                u.functional.back().second != kObdClear);
    const std::vector<std::string> lines = closing_lines(u.s);
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0], "run closing  7E8  31 01 FF 02  unsent");
    EXPECT_EQ(lines[1],
              "run closing  7E8  04  skipped: a closing request wasn't sent");
}

/* A module left part-written is asked nothing more: no routine, no clear */
TEST(SessionOperationTest, APartWrittenModuleGetsNoClosingStep)
{
    Bench b;
    ecuio_sim_flash_faults f;
    f.silent = true;
    session_flash::arm(b, f);
    session_flash::Flash flash = session_flash::sim_flash();
    flash.op_extra = R"(, "closing": [{"request": "31 01 FF 02"},)"
                     R"( {"request": "14 FF FF FF"}])";
    ASSERT_NO_FATAL_FAILURE(b.start(session_flash::flash_made(flash)));
    const ecuio_operation_request_t q = session_operation::request(
        session_flash::kFlags | ECUIO_OPERATION_OWN_RESTORE |
        ECUIO_OPERATION_MAY_CLEAR);
    ASSERT_EQ(ecuio_session_operation_start_from(
                  b.s, &q, b.folder.str().c_str(), nullptr),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_EQ(at_of(b.sent, kRoutine), b.sent.size());
    EXPECT_EQ(at_of(b.sent, kClear), b.sent.size());
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_FALSE(lines.empty());
    EXPECT_EQ(lines.back(), "run closing  7E8  14 FF FF FF  skipped: the "
                            "module was left part-written");
}

/* Each run closes from its first step, the module asked nothing else
 * while its steps go */
TEST(SessionOperationTest, EachRunClosesFromItsFirstStepUnderTheHold)
{
    session_operation::GuestShape g;
    g.begin = 0;
    g.polls = true;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start(made(g, plan_of("extended", kClosing))));
    const Bytes poll = {0x22, 0xD2, 0x10};
    for (int run = 0; run < 2; ++run) {
        const size_t from = b.sent.size();
        ASSERT_EQ(
            b.begin(ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR),
            ECUIO_OK)
            << run << ": " << ecuio_last_error_detail();
        b.until_ended();
        const std::vector<Bytes> sent(b.sent.begin() + from, b.sent.end());
        const size_t routine = at_of(sent, kRoutine);
        const size_t clear = at_of(sent, kClear);
        ASSERT_LT(clear, sent.size()) << "run " << run;
        for (size_t i = routine; i < clear; ++i) {
            EXPECT_NE(sent[i], poll) << "run " << run << " at " << i;
        }
    }
}

/* A recovery whose erase is refused before the floor leaves the module
 * held: no routine goes to its half image */
TEST(SessionOperationTest, ARecoveryThatEndsHeldSendsNoRoutine)
{
    Bench b;
    ecuio_sim_flash_faults f;
    f.silent = true;
    session_flash::arm(b, f);
    session_flash::Flash flash = session_flash::sim_flash();
    flash.op_extra = R"(, "closing": [{"request": "31 01 FF 02"},)"
                     R"( {"request": "14 FF FF FF"}])";
    ASSERT_NO_FATAL_FAILURE(b.start(session_flash::flash_made(flash)));
    const auto start = [&b](uint32_t flags) {
        const ecuio_operation_request_t q = session_operation::request(
            session_flash::kFlags | ECUIO_OPERATION_MAY_CLEAR | flags);
        return ecuio_session_operation_start_from(
            b.s, &q, b.folder.str().c_str(), nullptr);
    };
    ASSERT_EQ(start(ECUIO_OPERATION_OWN_RESTORE), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.faults.erase = true;
    b.node.s.flash.dead = false;
    const size_t from = b.sent.size();
    ASSERT_EQ(start(ECUIO_OPERATION_RECOVER), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_REFUSED);
    const std::vector<Bytes> sent(b.sent.begin() + from, b.sent.end());
    EXPECT_EQ(at_of(sent, kRoutine), sent.size());
    EXPECT_EQ(at_of(sent, kClear), sent.size());
}

/* A run under way refuses a clear, the 04's and the 14's, and a clear
 * running refuses a run's start */
TEST(SessionOperationTest, ARunAndAClearShutEachOtherOut)
{
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(plan_of("extended", ""))));
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_module_clear_t own = {0, 0, ECUIO_MODULE_CLEAR_ALL, 0};
    EXPECT_EQ(ecuio_session_clear_diagnostics(b.s, 0, 0), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a run is under way in this session");
    EXPECT_EQ(ecuio_session_clear_module_codes(b.s, &own, 1, 0),
              ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a run is under way in this session");
    b.until_ended();

    Bench c;
    ASSERT_NO_FATAL_FAILURE(c.start(made_of(plan_of("extended", ""))));
    {
        const std::lock_guard<std::mutex> lock(c.s->clear_mutex);
        ++c.s->clear_requests;
    }
    EXPECT_EQ(c.begin(), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a clear of trouble codes is under way in this session");
    const std::lock_guard<std::mutex> lock(c.s->clear_mutex);
    c.s->clear_ended = c.s->clear_requests;
}
