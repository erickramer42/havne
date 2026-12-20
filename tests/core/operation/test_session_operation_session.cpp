#include "../case_rows.h"
#include "session_flash_support.h"
#include "session_operation_support.h"

#include <ecuio/dump.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {
using engine_talk_test::Bytes;
using session_operation::Answer;
using session_operation::Bench;
using session_operation::from_default;
using session_operation::made;
using session_operation::PlanShape;
using sim_memory_test::nrc;

constexpr uint32_t kCodeAt = ECUIO_SIM_MEMORY_CODE_ADDRESS;
constexpr uint32_t kCodeBytes = 2048;

PlanShape programming_plan(const std::string& extra = "")
{
    PlanShape p;
    p.session = "programming";
    p.address = "00080000";
    p.upload = false;
    p.extra = extra;
    return p;
}

bool has(const std::vector<Bytes>& sent, const Bytes& q)
{
    for (const Bytes& s : sent) {
        if (s == q) {
            return true;
        }
    }
    return false;
}

Bytes last_session(const std::vector<Bytes>& sent)
{
    for (auto i = sent.rbegin(); i != sent.rend(); ++i) {
        if (!i->empty() && ((*i)[0] == 0x10 || (*i)[0] == 0x11)) {
            return *i;
        }
    }
    return {};
}

CASE_ROWS(programming_entry, Bench);

CASE_ROW(programming_entry, a_programming_plan_from_default_never_sends_1003, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start(from_default(programming_plan())));
    EXPECT_FALSE(b.node.s.extended);
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_FALSE(has(b.sent, Bytes{0x10, 0x03}))
        << "the plan's steps decide the path: 10 02 straight from default";
    EXPECT_TRUE(has(b.sent, Bytes{0x10, 0x02}));
    EXPECT_EQ(last_session(b.sent), (Bytes{0x10, 0x01}));
    EXPECT_FALSE(b.node.s.programming) << "the run left its session";
    EXPECT_FALSE(b.node.s.extended);

    const std::vector<uint8_t> image =
        session_operation::image_at(b.folder.at(v.name));
    EXPECT_EQ(image, b.region(kCodeAt, kCodeBytes));
    const dump_file_test::Dump copy =
        dump_file_test::open_dump(b.folder.at(v.name));
    ASSERT_NE(copy, nullptr);
    ecuio_dump_range_t g{};
    g.struct_size = sizeof g;
    ASSERT_EQ(ecuio_dump_get_range(copy.get(), 0, &g), ECUIO_OK);
    EXPECT_EQ(g.session, ECUIO_DUMP_SESSION_PROGRAMMING)
        << "each range keeps its step's session";
}

CASE_ROW(programming_entry, a_programming_plan_leaves_by_the_reset_it_names, b)
{
    ASSERT_NO_FATAL_FAILURE(
        b.start(from_default(programming_plan(R"("leave": "reset", )"))));
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    const auto reset =
        std::find(b.sent.begin(), b.sent.end(), Bytes{0x11, 0x01});
    ASSERT_NE(reset, b.sent.end());
    EXPECT_EQ(std::find(b.sent.begin(), reset, Bytes{0x10, 0x01}), reset)
        << "no 10 01 leave before it";
    EXPECT_FALSE(b.node.s.programming);
}

CASE_ROW(programming_entry, a_cancel_in_the_programming_session_leaves_it, b)
{
    PlanShape plan = programming_plan();
    plan.ident = false;
    ASSERT_NO_FATAL_FAILURE(b.start(from_default(plan)));
    for (uint16_t did = 0xD300; did < 0xD308; ++did) {
        ASSERT_TRUE(ecuio_engine_scan_add(b.e.get(), 0, did));
    }
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    b.until_phase(ECUIO_OPERATION_PHASE_READING);
    ASSERT_TRUE(b.node.s.programming);
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    const size_t canceled = b.sent.size();
    b.until_phase(ECUIO_OPERATION_PHASE_LEAVING);
    EXPECT_EQ(b.state().phase, ECUIO_OPERATION_PHASE_LEAVING);
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    EXPECT_EQ(last_session(b.sent), (Bytes{0x10, 0x01}));
    for (size_t i = canceled; i < b.sent.size(); ++i) {
        if (b.sent[i] == Bytes{0x10, 0x01}) {
            break;
        }
        EXPECT_TRUE(b.sent[i][0] == 0x23 || b.sent[i][0] == 0x3E)
            << "the hold stands until the session is left: "
            << static_cast<int>(b.sent[i][0]);
    }
    EXPECT_FALSE(b.node.s.programming);
    EXPECT_EQ(b.files(), std::vector<std::string>{});
}

CASE_ROW(programming_entry, a_programming_session_lost_is_never_entered_again,
         b)
{
    ASSERT_NO_FATAL_FAILURE(b.start(from_default(programming_plan())));
    size_t reads = 0;
    b.script = [&reads](const Bytes& q, size_t, Answer* a) {
        if (q[0] == 0x23 && ++reads == 2) {
            a->frames = {nrc(0x23, 0x7F)};
            return true;
        }
        return false;
    };
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SESSION_LOST) << v.words;
    b.passes(8);
    EXPECT_FALSE(has(b.sent, Bytes{0x10, 0x03}))
        << "the engine enters nothing of its own into a run's session";
    EXPECT_EQ(b.count(0x10), 2u) << "10 02, then the leave's 10 01";
    EXPECT_EQ(b.files(), std::vector<std::string>{});
}

CASE_ROW(programming_entry, an_entry_refused_or_unanswered_ends_in_its_words,
         fixture)
{
    const struct {
        uint8_t entry;
        bool silent;
        uint32_t end;
        uint8_t nrc;
    } rows[] = {
        {0x02, false, ECUIO_OPERATION_END_REFUSED, 0x22},
        {0x02, true, ECUIO_OPERATION_END_NO_ANSWER, 0},
        {0x03, false, ECUIO_OPERATION_END_REFUSED, 0x22},
        {0x03, true, ECUIO_OPERATION_END_NO_ANSWER, 0},
    };
    for (const auto& row : rows) {
        const bool programming = row.entry == 0x02;
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start(
            from_default(programming ? programming_plan() : PlanShape{})));
        b.node.s.boot.entry_unanswered = programming && row.silent ? 1 : 0;
        b.script = [&row, programming](const Bytes& q, size_t, Answer* a) {
            const bool mine = q == Bytes{0x10, row.entry} &&
                              !(programming && row.silent);
            if (mine && !row.silent) {
                a->frames = {nrc(0x10, 0x22)};
            }
            return mine;
        };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended();
        EXPECT_EQ(v.end, row.end) << +row.entry << ": " << v.words;
        EXPECT_EQ(v.nrc, row.nrc) << +row.entry;
        EXPECT_TRUE(has(b.sent, Bytes{0x10, row.entry}));
        EXPECT_EQ(b.count(0x27) + b.count(0x23), 0u)
            << "never a 27 into an unproven session";
        EXPECT_EQ(b.files(), std::vector<std::string>{});
        if (programming) {
            EXPECT_EQ(last_session(b.sent), (Bytes{0x10, 0x01}));
            EXPECT_EQ(b.count(0x10), 2u) << "10 02, then the plan's leave";
            EXPECT_FALSE(b.node.s.programming) << row.silent;
        }
    }
}

CASE_ROW(programming_entry, a_programming_plan_unlocks_in_its_own_session, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start(made({}, programming_plan())));
    ecuio_bound_channel* bound = ecuio_bound_channel_of(b.s, 0);
    ecuio_security::module_access& access = bound->conversation.access;
    const uint32_t k = ecuio_security::find_level(access, 0x01);
    ASSERT_LT(k, access.count);
    access.levels[k].unlocked = true;
    bound->conversation.report.level = 0x01;
    bound->conversation.report.unlock = ecuio_unlock_state::unlocked;
    bound->published = bound->conversation.report;
    b.node.s.security.unlocked = 0x01;
    EXPECT_EQ(b.begin(0), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "level 01 is unlocked in the programming session the run "
                 "enters: start it with the unlock allowed");
    const size_t from = b.sent.size();
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(b.count(0x27, from), 2u) << "the seed and the key, in 02";
    const dump_file_test::Dump copy =
        dump_file_test::open_dump(b.folder.at(v.name));
    ASSERT_NE(copy, nullptr);
    ecuio_dump_info_t info{};
    info.struct_size = sizeof info;
    ASSERT_EQ(ecuio_dump_get_info(copy.get(), &info), ECUIO_OK);
    EXPECT_EQ(info.unlocks, 1u);
}

CASE_ROW(programming_entry,
         an_extended_conversation_stays_where_the_leave_put_it, b)
{
    ASSERT_NO_FATAL_FAILURE(b.start(made({}, programming_plan())));
    ASSERT_TRUE(b.node.s.extended);
    ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended();
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    b.passes(8);
    ASSERT_EQ(last_session(b.sent), (Bytes{0x10, 0x01}));
    EXPECT_FALSE(b.node.s.extended) << "no 10 03 the plan doesn't hold";
    ecuio_request close{};
    EXPECT_FALSE(ecuio_engine_session_leave(b.e.get(), 0, &close))
        << "the close sends no second 10 01";

    b.script = [&b](const Bytes& q, size_t, Answer* a) {
        if (q == engine_talk_test::kRow && !b.node.s.extended) {
            a->frames = {nrc(0x22, 0x31)};
            return true;
        }
        return false;
    };
    b.passes(8);
    EXPECT_EQ(last_session(b.sent), (Bytes{0x10, 0x03}))
        << "a row refused outside the session enters it";
    EXPECT_TRUE(b.node.s.extended);
    EXPECT_TRUE(ecuio_engine_session_leave(b.e.get(), 0, &close));
}

TEST(SessionOperationTest, AProgrammingEntryRefusedOrUnansweredEndsAndLeaves)
{
    CASE_ROWS_RUN(programming_entry);
}

TEST(SessionOperationTest, AnEntryHeldForOBDItemsGoesOutUnderTheRunsHold)
{
    for (const bool declared : {false, true}) {
        SCOPED_TRACE(declared ? "a declared module's own items" : "listed");
        Bench b;
        ASSERT_NO_FATAL_FAILURE(b.start(from_default(PlanShape{})));
        ASSERT_FALSE(b.node.s.extended);
        ecuio_engine_channel& ch = b.e->chans[0];
        ecuio_engine_diag_list(ch);
        if (declared) {
            ch.session_declared = true;
            ch.session_source = ECUIO_SESSION_SOURCE_SET;
            ch.obd_leave = true;
            ecuio_engine_session_step(ch, ECUIO_SESSION_STATE_ENTERING);
            ASSERT_TRUE(ecuio_engine_obd_holds(ch));
        }
        uint8_t idle = ECUIO_SESSION_IDLE_OBD_ITEM;
        bool armed = false;
        b.each_pass = [&](Bench& x) {
            if (!armed && x.e->chans[0].run_entry) {
                armed = true;
                ecuio_engine_channel seen = x.e->chans[0];
                seen.session_declared = true;
                idle = ecuio_engine_session_idle(seen);
            }
        };
        ASSERT_EQ(b.begin(), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
        EXPECT_GT(b.count(0x27), 0u);
        ASSERT_TRUE(armed);
        EXPECT_EQ(idle, ECUIO_SESSION_IDLE_NONE)
            << "nothing holds the run's entry: its items wait behind it";
        for (int i = 0; i < 400 && ch.diag_pending > 0; ++i) {
            b.pass();
        }
        EXPECT_EQ(ch.diag_pending, 0u) << "the items go out once the hold ends";
    }
}

TEST(SessionOperationTest, AConversationsEntryAfterARunWaitsForTheOBDItems)
{
    Bench b;
    session_flash::arm(b);
    session_operation::GuestShape from_default;
    from_default.begin = 0;
    ASSERT_NO_FATAL_FAILURE(b.start(
        session_flash::flash_made(session_flash::sim_flash(), from_default)));
    ASSERT_FALSE(b.node.s.extended);
    bool canceled = false;
    b.while_out = [&](Bench& x) {
        if (!canceled && x.sent.back() == Bytes{0x10, 0x03}) {
            canceled = true;
            ASSERT_EQ(ecuio_session_operation_cancel(x.s), ECUIO_OK);
        }
    };
    ASSERT_EQ(session_flash::start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_TRUE(canceled);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    b.while_out = nullptr;
    ecuio_engine_channel& ch = b.e->chans[0];
    ecuio_request leave{};
    (void)ecuio_engine_session_leave(b.e.get(), 0, &leave);
    b.passes(8);
    ecuio_engine_diag_list(ch);
    const size_t from = b.sent.size();
    ASSERT_TRUE(ecuio_engine_session_enter(b.e.get(), 0));
    for (int i = 0;
         i < 400 && (ch.session_step != ECUIO_SESSION_STATE_ENTERED ||
                     ch.diag_pending > 0);
         ++i) {
        b.pass();
    }
    size_t entry = 0;
    size_t last_obd = 0;
    for (size_t i = from; i < b.sent.size(); ++i) {
        const Bytes& q = b.sent[i];
        entry = entry == 0 && q == Bytes{0x10, 0x03} ? i + 1 : entry;
        last_obd =
            !q.empty() && ecuio_engine_obd_service(q[0]) ? i + 1 : last_obd;
    }
    ASSERT_NE(entry, 0u);
    ASSERT_NE(last_obd, 0u);
    EXPECT_GT(entry, last_obd) << "no OBD item inside the extended session";
}

TEST(SessionOperationTest,
     AnOBDItemOutWhenTheRunBeginsHoldsItsEntryTillAnswered)
{
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start(from_default(PlanShape{})));
    ecuio_engine_diag_list(b.e->chans[0]);
    size_t item = 0;
    bool owed = false;
    b.while_out = [&](Bench& x) {
        const Bytes& q = x.sent.back();
        if (item != 0 || q.empty() || !ecuio_engine_obd_service(q[0])) {
            return;
        }
        item = x.sent.size();
        ASSERT_EQ(x.begin(), ECUIO_OK) << ecuio_last_error_detail();
        x.serve_battery();
        x.step();
        const ecuio_engine_channel& ch = x.e->chans[0];
        owed = ch.outstanding != ECUIO_ENGINE_NONE && !ch.sessioning;
    };
    for (int i = 0; i < 400 && item == 0; ++i) {
        b.pass();
    }
    ASSERT_NE(item, 0u);
    EXPECT_TRUE(owed) << "the begin keeps the item's answer owed";
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    size_t entry = 0;
    for (size_t i = 0; i < b.sent.size() && entry == 0; ++i) {
        entry = b.sent[i] == Bytes{0x10, 0x03} ? i + 1 : 0;
    }
    EXPECT_GT(entry, item) << "the run's entry follows the item's answer";
}
} // namespace
