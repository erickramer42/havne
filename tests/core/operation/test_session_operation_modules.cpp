#include "../case_rows.h"
#include "../plugin/plugin_kernel_support.h"
#include "session_operation_support.h"
#include "session_flash_support.h"
#include "../request/session_modules_support.h"

#include "../../../core/src/request/request_setup.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {
using engine_talk_test::Bytes;
using session_operation::Answer;
using session_operation::Bench;

using namespace session_modules;

CASE_ROWS(all_modules, Bench);

CASE_ROW(all_modules, every_end_stops_the_functional_requests_at_the_leave,
         fixture)
{
    const char* const burst =
        R"([{"request": "10 82", "every_ms": 100, "for_ms": 300},)"
        R"( {"request": "3E 80", "every_ms": 2000}])";
    const char* const routine = R"([{"request": "31 01 02 00"}])";
    enum class end {
        saved,
        cancel_burst,
        refused,
        no_closing,
        slow_leave,
        cancel_settle
    };
    const end rows[] = {end::saved,      end::cancel_burst, end::refused,
                        end::no_closing, end::slow_leave,   end::cancel_settle};
    for (const end row : rows) {
        const int at = static_cast<int>(row);
        Bench b;
        b.node.s.kernel.on = true;
        b.beside.resize(2);
        for (session_operation::Beside& m : b.beside) {
            m.no_reads = true;
        }
        b.functional_a_step_late = row == end::cancel_burst;
        b.script = [row](const Bytes& q, size_t, Answer* a) {
            if (row == end::refused && q == Bytes{0x10, 0x02}) {
                a->frames = {Bytes{0x7F, 0x10, 0x22}};
            } else if (row == end::slow_leave && q == kRoutine) {
                a->frames = {Bytes{0x7F, 0x31, 0x78},
                             Bytes{0x71, 0x01, 0x02, 0x00}};
                a->pending_us = 3000 * kMs;
            } else if (row == end::slow_leave && q == kWake) {
                a->frames = {Bytes{0x7F, 0x10, 0x78},
                             Bytes{0x50, 0x01, 0x00, 0x32, 0x01, 0xF4}};
                a->pending_us = 3000 * kMs;
            }
            return !a->frames.empty();
        };
        ASSERT_NO_FATAL_FAILURE(b.start(made_of(
            2, true, row == end::no_closing ? "" : routine, burst,
            row == end::cancel_settle ? R"(, "settle_ms": 3000)" : "")));
        ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
        int64_t canceled = INT64_MAX;
        if (row == end::cancel_burst) {
            for (int i = 0; i < 200 && !b.e->aside_due; ++i) {
                b.pass();
            }
            ASSERT_TRUE(b.e->aside_due);
            canceled = b.now;
            ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        }
        if (row == end::cancel_settle) {
            const ecuio_operation::session_run& o = *b.s->operation;
            for (int i = 0; i < 400 && o.pause_until_us <= b.now + 1000 * kMs;
                 ++i) {
                b.pass();
            }
            ASSERT_GT(o.pause_until_us, b.now) << "inside the settle";
            ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
        }
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, row == end::saved || row == end::slow_leave ||
                                 row == end::no_closing
                             ? ECUIO_OPERATION_END_SAVED
                         : row == end::refused ? ECUIO_OPERATION_END_REFUSED
                                               : ECUIO_OPERATION_END_CANCELED)
            << at << ": " << v.words;
        const int64_t after = b.now + 2000 * kMs;
        for (int i = 0; i < 20000 && b.now < after; ++i) {
            b.pass();
        }
        size_t late = 0;
        for (size_t i = 0; i < b.functional.size(); ++i) {
            const Bytes& q = b.functional[i].second;
            late += b.functional_at[i] > canceled && q == kQuiet ? 1u : 0u;
            EXPECT_FALSE(b.functional_after_leave[i] &&
                         (q == kQuiet || q == kKeep))
                << "nothing functional of the run's on the wire after the "
                   "leave "
                << at;
        }
        EXPECT_LE(late, row == end::cancel_burst ? 1u : 0u)
            << "the burst ends at the cancel, the one queued before it "
               "written "
            << at;
        bool back = false;
        for (size_t i = 0; i < b.sent.size(); ++i) {
            back = back || (b.sent_at[i] >= b.ended_at &&
                            b.sent[i] == engine_talk_test::kRow);
        }
        EXPECT_TRUE(back) << "the engine's rotation after the end " << at;
    }
}

CASE_ROW(all_modules, a_module_that_reads_false_is_neither_asked_nor_opened, b)
{
    b.node.s.kernel.on = true;
    conversation_test::Made m = made_of(0, false, "");
    m.ecus = R"([{"id": "pcm", "rx": "7E8"}, {"id": "m0", "rx": "608", )"
             R"("tx": "600", "reads": false}, {"id": "m1", "rx": "618", )"
             R"("tx": "610"}])";
    ASSERT_NO_FATAL_FAILURE(b.start(m, ECUIO_ENGINE_PDU_MAX, nullptr, false));
    ASSERT_EQ(b.s->module_rx.size(), 3u);
    const ecuio_signal_set_t* set = ecuio_session_signal_set(b.s);
    request_params params;
    auto e = std::make_unique<ecuio_request_engine>();
    bool probe = false, identify = false;
    ASSERT_EQ(ecuio_build_requests(b.s, set, params, b.s->module_rx.data(),
                                   b.s->module_tx.data(), 3, e.get(), &probe,
                                   &identify),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_TRUE(e->chans[1].no_reads);
    EXPECT_FALSE(e->chans[2].no_reads);
    EXPECT_EQ(e->chans[1].ident_count, 0u);
    EXPECT_EQ(e->chans[1].diag_count, 0u);
    EXPECT_GT(e->chans[2].ident_count, 0u);
    b.s->module_range = 0x7u;
    ecuio_modules_seen seen;
    (void)ecuio_take_modules(b.s, e.get(), seen, 0);
    EXPECT_EQ(e->chans[1].module_state, ECUIO_MODULE_STATE_CLOSED);
    EXPECT_EQ(e->chans[2].module_state, ECUIO_MODULE_STATE_OPEN);
    for (int64_t now = 0; now < 2000 * kMs; now += 50 * kMs) {
        EXPECT_EQ(ecuio_engine_due(e.get(), 1, now), ECUIO_ENGINE_NONE);
    }
}

CASE_ROW(all_modules, a_closed_module_pending_on_the_functional_clear_waits, b)
{
    b.node.s.kernel.on = true;
    b.beside.resize(1);
    int64_t pending_at = -1, answer_at = -1, answered_at = -1, cleared_at = -1;
    b.on_functional = [&](const Bytes& q) {
        if (q == kObdClear) {
            cleared_at = b.now;
            pending_at = b.now + ECUIO_ENGINE_GAP_US;
            answer_at = b.now + 1000 * kMs;
        }
    };
    b.each_pass = [&](Bench& x) {
        const bool pend = pending_at >= 0 && x.now >= pending_at;
        const bool answer = answer_at >= 0 && x.now >= answer_at;
        if (pend || answer) {
            uint8_t& state = x.e->chans[1].module_state;
            const uint8_t was = state;
            state = ECUIO_MODULE_STATE_CLOSED;
            const Bytes f = pend ? Bytes{0x7F, 0x04, 0x78} : Bytes{0x44};
            (void)ecuio_engine_on_frame(x.e.get(), 1, f.data(),
                                        static_cast<uint16_t>(f.size()), x.now,
                                        nullptr);
            state = was;
            answered_at = pend ? answered_at : x.now;
            (pend ? pending_at : answer_at) = -1;
        }
    };
    ASSERT_NO_FATAL_FAILURE(b.start(made_of(
        1, false,
        R"([{"request": "31 01 02 00"}, {"request": "04", "functional": true}])")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    ASSERT_GE(answered_at, 0);
    const std::vector<int64_t>& at = b.beside[0].heard_at;
    const auto next = std::find_if(at.begin(), at.end(),
                                   [&](int64_t t) { return t > cleared_at; });
    ASSERT_NE(next, at.end()) << "read after the clear";
    EXPECT_GE(*next, answered_at) << "asked while its 04 was pending";
}

CASE_ROW(all_modules, a_plans_own_clear_and_the_sweep_send_each_module_one, b)
{
    b.node.s.kernel.on = true;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(
        b.start(made_of(1, false, R"([{"request": "14 FF FF FF"}])")));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), kClear), 1)
        << "the run's module";
    EXPECT_EQ(count_of(b.beside[0], kClear), 1u) << "the module beside";
}

CASE_ROW(all_modules, a_functional_plan_clear_is_each_modules_one, b)
{
    b.node.s.kernel.on = true;
    b.beside.resize(2);
    conversation_test::Made m = made_of(
        1, false, R"([{"request": "14 FF FF FF", "functional": true}])");
    m.ecus.pop_back();
    m.ecus += R"(, {"id": "tcm", "rx": "7E9", "tx": "7E1"}])";
    ASSERT_NO_FATAL_FAILURE(b.start(m));
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    size_t functional = 0;
    for (const auto& f : b.functional) {
        functional += f.second == kClear ? 1u : 0u;
    }
    EXPECT_EQ(functional, 1u);
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), kClear), 0)
        << "the run's module";
    EXPECT_EQ(count_of(b.beside[0], kClear), 1u)
        << "a module at 600 may not hear 7DF: the sweep clears it";
    EXPECT_EQ(count_of(b.beside[1], kClear), 0u) << "the module at 7E1";
}

CASE_ROW(all_modules, a_part_written_module_is_neither_swept_nor_hangs_the_end,
         b)
{
    b.node.s.kernel.on = true;
    b.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(
        b.start(made_of(1, false, R"([{"request": "14 FF FF FF"}])", "")));
    b.s->part_written.fetch_or(1u << 1);
    ASSERT_EQ(b.begin(kMayClear), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_SAVED) << v.words;
    EXPECT_TRUE(b.beside[0].heard.empty())
        << "the module beside is sent nothing: " << heard_of(b.beside[0]);
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), kClear), 1)
        << "the run's own module still gets its one clear";
}

CASE_ROW(all_modules, a_clear_to_every_module_meets_a_part_written_one_at_start,
         b)
{
    const char* const rows[] = {R"([{"request": "14 FF FF FF", "each": true}])",
                                R"([{"request": "14 FF FF FF", "to": "m0"}])"};
    for (const char* closing : rows) {
        SCOPED_TRACE(closing);
        Bench x;
        x.node.s.kernel.on = true;
        x.beside.resize(1);
        ASSERT_NO_FATAL_FAILURE(x.start(made_of(1, false, closing, "",
                                          R"(, "leave": "routine", "close": "ignition_off")")));
        x.s->part_written.fetch_or(1u << 1);
        EXPECT_EQ(x.begin(kMayClear), ECUIO_ERR_IN_USE);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "a module was left part-written: a clear sent to every "
                     "module would reach it; recover it first");
        EXPECT_EQ(count_of(x.beside[0], kClear), 0u);
        EXPECT_EQ(std::count(x.sent.begin(), x.sent.end(), kClear), 0);
    }
}

CASE_ROW(all_modules, a_held_flash_asks_the_modules_beside_nothing, b)
{
    b.beside.resize(1);
    ecuio_sim_flash_faults f = session_flash::silent();
    f.bare = true;
    f.helper = true;
    session_flash::arm(b, f);
    b.node.s.kernel.on = true;
    session_flash::Flash k = session_flash::kernel_flash();
    k.op_extra += R"(, "closing": [{"request": "14 FF FF FF"}])";
    conversation_test::Made m = session_flash::kernel_flash_made(k);
    m.ecus = made_of(1, false, "").ecus;
    ASSERT_NO_FATAL_FAILURE(b.start(m));
    ASSERT_EQ(session_flash::start(b, nullptr, kMayClear), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    const int64_t after = b.now + 3000 * kMs;
    for (int i = 0; i < 20000 && b.now < after; ++i) {
        b.pass();
    }
    const auto erase =
        std::find_if(b.sent.begin(), b.sent.end(), [](const Bytes& q) {
            return q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x00;
        });
    ASSERT_NE(erase, b.sent.end());
    const int64_t held_from =
        b.sent_at[static_cast<size_t>(erase - b.sent.begin())];
    const Beside& beside = b.beside[0];
    ASSERT_NE(count_of(beside, kRead), 0u) << "read before the run";
    for (size_t i = 0; i < beside.heard.size(); ++i) {
        const Bytes& q = beside.heard[i];
        EXPECT_FALSE(beside.heard_at[i] > held_from &&
                     (q == kWake || q == kRead || q == kClear))
            << "a held end sends the modules beside nothing: "
            << heard_of(beside);
    }
}

TEST(SessionOperationTest, TheClosingKeepsTheModulesAndTheQuietToTheirRules)
{
    CASE_ROWS_RUN(all_modules);
}
} // namespace
