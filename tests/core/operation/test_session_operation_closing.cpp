#include "../case_rows.h"
#include "../request/raw_request_support.h"
#include "session_flash_support.h"
#include "session_operation_support.h"

#include "request/request_raw.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

namespace {

using engine_talk_test::Bytes;
using session_operation::Bench;
using session_operation::closing_lines;
using session_operation::conversation_of;
using session_operation::made;
using session_operation::PlanShape;

const Bytes kRoutine = {0x31, 0x01, 0xFF, 0x02};
const Bytes kLeave = {0x10, 0x01};
const Bytes kClear = {0x14, 0xFF, 0xFF, 0xFF};
const Bytes kObdClear = {0x04};
constexpr uint32_t kMayClear =
    ECUIO_OPERATION_MAY_UNLOCK | ECUIO_OPERATION_MAY_CLEAR;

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

CASE_ROWS(closing_step, Bench);

CASE_ROW(closing_step,
         a_closing_routine_goes_before_the_leave_and_its_clears_after, b)
{
    std::vector<bool> by_codes;
    b.script = [&](const Bytes&, size_t, session_operation::Answer*) {
        if (b.s->operation != nullptr) {
            by_codes.push_back(b.s->operation->clear_by_codes);
        }
        return false;
    };
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(plan_of("programming", kClosing))));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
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
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0].rfind("run closing  7E8  31 01 FF 02  ", 0), 0u)
        << lines[0];
    EXPECT_EQ(lines[1], "run closing  7E8  04  sent to every module");
    EXPECT_EQ(lines[2].rfind("run closing  7E8  14 FF FF FF  ", 0), 0u)
        << lines[2];
    EXPECT_FALSE(by_codes.empty());
    EXPECT_EQ(std::count(by_codes.begin(), by_codes.end(), true), 0)
        << "a closing step's clear is not the codes stage's";
}

CASE_ROW(closing_step, a_clear_answer_with_nothing_open_is_logged_as_closing, b)
{
    bool stray = false;
    b.each_pass = [&](Bench& x) {
        const ecuio_operation::session_run* o = x.s->operation.get();
        if (!stray && o != nullptr && !o->out &&
            o->stage.load() == ecuio_operation::kStageRunning) {
            stray = true;
            x.frame(Bytes{0x54});
        }
    };
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(plan_of("programming", kClosing))));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_FALSE(b.s->operation->clear_by_codes) << "armed for no stage yet";
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    ASSERT_TRUE(stray);
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_FALSE(lines.empty());
    EXPECT_EQ(lines[0], "run closing  7E8  54  late: no request open");
}

CASE_ROW(closing_step,
         a_module_pending_on_the_functional_clear_is_asked_after_its_answer,
         fixture)
{
    const struct {
        const char* closing;
        uint16_t star;
        int64_t answer_ms;
    } rows[] = {
        {kClosing, 0, 1000},
        {R"("closing": [{"request": "31 01 FF 02"},)"
         R"( {"request": "04", "functional": true}], )",
         0, 1000},
        {R"("closing": [{"request": "04", "functional": true},)"
         R"( {"request": "14 FF FF FF", "functional": true}], )",
         0, 1000},
        {kClosing, 800, 6500},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.closing);
        Bench b;
        int64_t pending_at = -1;
        int64_t answer_at = -1;
        int64_t answered_at = -1;
        b.on_functional = [&](const Bytes& q) {
            if (q == kObdClear) {
                pending_at = b.now + ECUIO_ENGINE_GAP_US;
                answer_at = b.now + row.answer_ms * engine_talk_test::kMs;
            }
        };
        b.script = [&](const Bytes& q, size_t, session_operation::Answer* a) {
            if (row.star == 0 || q != Bytes{0x10, 0x02}) {
                return false;
            }
            (void)b.node.ask(q);
            a->frames = {{0x50, 0x02, 0x00, 0x32,
                          static_cast<uint8_t>(row.star >> 8),
                          static_cast<uint8_t>(row.star & 0xFF)}};
            return true;
        };
        b.each_pass = [&](Bench& x) {
            if (pending_at >= 0 && x.now >= pending_at) {
                pending_at = -1;
                x.frame(sim_memory_test::nrc(0x04, 0x78));
            }
            if (answer_at >= 0 && x.now >= answer_at) {
                answer_at = -1;
                answered_at = x.now;
                x.frame(Bytes{0x44});
            }
        };
        ASSERT_NO_FATAL_FAILURE(
            b.start(made_of(plan_of("programming", row.closing))));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        size_t obd = b.functional.size();
        for (size_t i = 0; i < b.functional.size(); ++i) {
            obd = b.functional[i].second == kObdClear ? i : obd;
        }
        ASSERT_LT(obd, b.functional.size());
        const size_t next = b.functional_after[obd];
        ASSERT_LT(next, b.sent.size());
        ASSERT_GE(answered_at, 0);
        EXPECT_GE(b.sent_at[next], answered_at)
            << "asked while its 04 was pending";
        if (obd + 1 < b.functional.size()) {
            EXPECT_GE(b.functional_at[obd + 1], answered_at)
                << "a functional request while the 04 was pending";
        }
    }
}

CASE_ROW(closing_step, a_closing_clear_needs_its_confirmation, fixture)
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
    EXPECT_EQ(other.begin(kMayClear), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a module was left part-written: a clear sent to every "
                 "module would reach it; recover it first");
}

CASE_ROW(closing_step, a_closing_routine_is_skipped_outside_the_runs_session, b)
{
    b.node.s.boot.entry_unanswered = 1;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(plan_of("programming", kClosing))));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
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
    ASSERT_EQ(x.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(x.until_ended().end, ECUIO_OPERATION_END_SAVED);
    const size_t routine = at_of(x.sent, kRoutine);
    EXPECT_LT(routine, at_of(x.sent, kClear)) << "in the extended session";
}

CASE_ROW(closing_step, a_functional_clear_the_adapter_refused_is_logged_unsent,
         b)
{
    b.functional_clear_refused = true;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(plan_of("programming", kClosing))));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    b.until_ended();
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_GE(lines.size(), 3u);
    EXPECT_EQ(lines[1], "run closing  7E8  04  unsent");
    for (const std::string& l : lines) {
        EXPECT_EQ(l.find("sent to every module"), std::string::npos) << l;
    }
}

CASE_ROW(closing_step,
         a_closing_steps_answer_is_logged_and_an_unsent_one_stops_the_rest,
         fixture)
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
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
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
    ASSERT_EQ(u.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    u.until_ended();
    EXPECT_TRUE(u.functional.empty() ||
                u.functional.back().second != kObdClear);
    const std::vector<std::string> lines = closing_lines(u.s);
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0], "run closing  7E8  31 01 FF 02  unsent");
    EXPECT_EQ(lines[1],
              "run closing  7E8  04  skipped: a closing request wasn't sent");
    EXPECT_EQ(lines[2], "run closing  7E8  14 FF FF FF  skipped: a closing "
                        "request wasn't sent");
}

CASE_ROW(closing_step, a_part_written_module_gets_no_closing_step, b)
{
    session_flash::arm(b, session_flash::silent());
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
    EXPECT_EQ(at_of(b.sent, kRoutine), b.sent.size());
    EXPECT_EQ(at_of(b.sent, kClear), b.sent.size());
    const std::vector<std::string> lines = closing_lines(b.s);
    ASSERT_FALSE(lines.empty());
    EXPECT_EQ(lines.back(), "run closing  7E8  14 FF FF FF  skipped: the "
                            "module was left part-written");

    b.node.s.flash.faults.silent = false;
    b.node.s.flash.faults.erase = true;
    b.node.s.flash.dead = false;
    const size_t from = b.sent.size();
    ASSERT_EQ(start(ECUIO_OPERATION_RECOVER), ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    const std::vector<Bytes> sent(b.sent.begin() + from, b.sent.end());
    EXPECT_EQ(at_of(sent, kRoutine), sent.size())
        << "a recovery that ends held sends no routine";
    EXPECT_EQ(at_of(sent, kClear), sent.size());
}

CASE_ROW(closing_step, each_run_closes_from_its_first_step_under_the_hold,
         fixture)
{
    session_operation::GuestShape g;
    g.begin = 0;
    g.polls = true;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start(made(g, plan_of("extended", kClosing))));
    const Bytes poll = {0x22, 0xD2, 0x10};
    for (int run = 0; run < 2; ++run) {
        const size_t from = b.sent.size();
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK)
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

TEST(SessionOperationTest, AClosingStepKeepsToItsRulesAndItsWord)
{
    CASE_ROWS_RUN(closing_step);
}

TEST(SessionOperationTest, ARunAndAClearShutEachOtherOut)
{
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(plan_of("extended", ""))));
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_module_clear_t own = {0, 0, ECUIO_MODULE_CLEAR_ALL, 0};
    const uint32_t gen = conversation_of(b.s).generation;
    const std::function<ecuio_status_t()> calls[] = {
        [&] { return ecuio_session_clear_diagnostics(b.s, 0, 0); },
        [&] { return ecuio_session_clear_module_codes(b.s, &own, 1, 0); },
        [&] { return ecuio_session_security_unlock(b.s, 0, 1, gen, nullptr); }};
    for (const auto& call : calls) {
        EXPECT_EQ(call(), ECUIO_ERR_IN_USE);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "a run is under way in this session");
    }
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

uint32_t raw_state(ecuio_session_t* s, uint32_t id)
{
    ecuio_raw_answer_t a{};
    EXPECT_EQ(ecuio_session_get_raw_answer(s, id, &a), ECUIO_OK);
    return a.state;
}

TEST(SessionOperationTest, NoRawRequestGoesOutWhileARunIsUnderWay)
{
    const Bytes raw = {0x19, 0x02, 0xFF};
    const auto q = raw_request_test::request_of(0x7E0, 0x7E8, raw);
    Bench b;
    b.each_pass = [](Bench& x) { ecuio_take_raw(x.s, x.e.get(), x.now); };
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(plan_of("extended", ""))));
    uint32_t queued = 0;
    ASSERT_EQ(ecuio_session_request(b.s, q.get(), &queued), ECUIO_OK)
        << ecuio_last_error_detail();
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    uint32_t id = 0;
    EXPECT_EQ(ecuio_session_request(b.s, q.get(), &id), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a run is under way in this session");
    b.until_ended();
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), raw), 0)
        << "queued before the start, taken once the run was armed";
    ecuio_raw_answer_t a{};
    ASSERT_EQ(ecuio_session_get_raw_answer(b.s, queued, &a), ECUIO_OK);
    EXPECT_EQ(a.state, static_cast<uint32_t>(ECUIO_RAW_BUSY));
    EXPECT_EQ(a.p2star_ms, 5000u);

    b.each_pass = nullptr;
    {
        const std::lock_guard<std::mutex> lock(b.s->clear_mutex);
        b.s->operation_starting = true;
    }
    EXPECT_EQ(ecuio_session_request(b.s, q.get(), &id), ECUIO_ERR_IN_USE)
        << "a run's start under way";
    {
        const std::lock_guard<std::mutex> lock(b.s->clear_mutex);
        b.s->operation_starting = false;
    }
    std::atomic<uint8_t>& stage = b.s->operation->stage;
    const uint8_t ended = stage.load();
    const auto taken_under = [&](uint8_t at, bool hold) {
        EXPECT_EQ(ecuio_session_request(b.s, q.get(), &id), ECUIO_OK)
            << ecuio_last_error_detail();
        stage.store(at);
        b.e->operation_hold = hold;
        ecuio_take_raw(b.s, b.e.get(), b.now);
        stage.store(ended);
        b.e->operation_hold = false;
        return raw_state(b.s, id);
    };
    const uint32_t busy = ECUIO_RAW_BUSY;
    EXPECT_EQ(taken_under(ecuio_operation::kStageArmed, false), busy);
    EXPECT_EQ(taken_under(ecuio_operation::kStageRunning, false), busy);
    EXPECT_EQ(taken_under(ended, true), busy) << "the engine's hold alone";
    const uint8_t step = b.e->chans[0].session_step;
    b.e->chans[0].session_step = ECUIO_SESSION_STATE_NOT_ASKED;
    const auto relock = raw_request_test::request_of(0x7E0, 0x7E8, {0x10, 0x01});
    ASSERT_EQ(ecuio_session_request(b.s, relock.get(), &id), ECUIO_OK);
    ecuio_take_raw(b.s, b.e.get(), b.now);
    b.e->chans[0].session_step = step;
    EXPECT_EQ(raw_state(b.s, id), busy) << "a conversation is bound on it";
    b.e->chans[0].key.until_us = b.now + 1000000;
    EXPECT_EQ(taken_under(ended, false), busy) << "a key's window is open";
    b.e->chans[0].key.until_us = 0;

    EXPECT_EQ(taken_under(ended, false), static_cast<uint32_t>(ECUIO_RAW_WAITING))
        << "with no run, it is offered";
    for (int i = 0; i < 50 && std::count(b.sent.begin(), b.sent.end(), raw) == 0;
         ++i) {
        b.pass();
    }
    ecuio_raw_end(b.s, b.e.get());
    ASSERT_EQ(ecuio_session_get_raw_answer(b.s, id, &a), ECUIO_OK);
    EXPECT_EQ(a.state, static_cast<uint32_t>(ECUIO_RAW_ANSWERED))
        << "answered before the worker's end, not yet taken";
    EXPECT_EQ(Bytes(a.reply, a.reply + a.reply_length),
              (Bytes{0x59, 0x02, 0xFF}));
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), raw), 1);
}
} // namespace
