#include "../case_rows.h"
#include "session_flash_support.h"

#include "../../../core/src/operation/operation_journal.h"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>

std::size_t fail_new_of_on_this_thread(std::size_t at_least);

namespace {

using namespace session_operation;
using namespace session_flash;

CASE_ROWS(close_after, Bench);

bool until_out(Bench& b, const std::function<bool(const Bytes&)>& stop,
               bool answered,
               const std::function<bool(const Bench&)>& early = {})
{
    for (int i = 0; i < 20000; ++i) {
        if (early && early(b)) {
            return true;
        }
        b.serve_battery();
        ecuio_step_conversations(b.s, b.e.get(), b.now);
        b.serve_functional();
        const int32_t r = ecuio_engine_due(b.e.get(), 0, b.now);
        if (r == ECUIO_ENGINE_NONE) {
            b.now += ECUIO_ENGINE_GAP_US;
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        const Bytes q = engine_talk_test::wire(b.e.get(), 0, r);
        ecuio_engine_sent(b.e.get(), 0, r, true, b.now);
        b.sent.push_back(q);
        const bool last = stop(q);
        if (last && !answered) {
            return true;
        }
        const Answer a = b.answer(q);
        for (size_t k = 0; k < a.frames.size(); ++k) {
            b.now += k == 0 ? (a.first_us != 0 ? a.first_us
                                               : 4 * engine_talk_test::kMs)
                            : a.pending_us;
            b.frame(a.frames[k]);
        }
        if (last) {
            return true;
        }
        while (b.e->chans[0].outstanding != ECUIO_ENGINE_NONE) {
            b.now = b.e->chans[0].deadline_us;
            (void)ecuio_engine_expire(b.e.get(), 0, b.now);
        }
        b.now += ECUIO_ENGINE_GAP_US;
    }
    return false;
}

CASE_ROW(close_after, a_close_sends_a_held_module_no_1001, no_fixture)
{
    const char* const steps[] = {"the flash ended held", "a close mid-write",
                                 "a recovery closed before its floor"};
    for (int at = 0; at < 3; ++at) {
        SCOPED_TRACE(steps[at]);
        Bench b;
        arm(b, at != 1 ? silent() : ecuio_sim_flash_faults{});
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        if (at != 1) {
            ASSERT_EQ(b.until_ended(20000).end,
                      ECUIO_OPERATION_END_RECOVERY_NEEDED);
        }
        if (at == 1) {
            ASSERT_TRUE(until_out(
                b, [](const Bytes& q) { return !q.empty() && q[0] == 0x36; },
                true));
        } else if (at == 2) {
            b.node.s.flash.faults.silent = false;
            b.node.s.flash.dead = false;
            ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
            ASSERT_TRUE(until_out(
                b, [](const Bytes& q) { return q == Bytes{0x10, 0x02}; },
                true));
        }
        ASSERT_TRUE(b.e->chans[0].handed || b.e->chans[0].session_entries > 0);
        ecuio_conversations_end(b.s, b.e.get());
        ecuio_request leave{};
        EXPECT_FALSE(ecuio_engine_session_leave(b.e.get(), 0, &leave))
            << "the close leaves the part-written module as it is";
    }
}

CASE_ROW(close_after, a_recovery_ended_before_its_floor_sends_no_leave,
         no_fixture)
{
    Bench b;
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    const size_t before = b.sent.size();
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_TRUE(until_out(
        b, [](const Bytes& q) { return q == Bytes{0x10, 0x02}; }, true));
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_NE(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    for (size_t i = before; i < b.sent.size(); ++i) {
        EXPECT_NE(b.sent[i], (Bytes{0x10, 0x01}))
            << "a part-written module is left as it is";
        EXPECT_NE(b.sent[i], (Bytes{0x11, 0x01}));
    }
}

CASE_ROW(close_after, a_close_after_a_whole_write_with_a_failed_journal_says_so,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    b.script = [](const Bytes& q, size_t, Answer*) {
        if (q.size() >= 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x01) {
            ecuio_operation::journal_test_fail_at = 1;
        }
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_TRUE(until_out(
        b,
        [&](const Bytes& q) {
            return b.s->operation->f.result ==
                       ecuio_operation::flash_end::written &&
                   q.size() == 2 &&
                   (q[0] == 0x11 || (q[0] == 0x10 && q[1] == 0x01));
        },
        false));
    ecuio_operation::journal_test_fail_at = 1;
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    EXPECT_EQ(ecuio_operation::journal_test_fail_at.exchange(0), 0)
        << "the close tried the last mark once more";
    const ecuio_operation_state_t v = b.state();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(std::string(v.words).rfind("the flash was written, not read "
                                         "back, but the flash journal can't be "
                                         "written: ",
                                         0),
              0u)
        << v.words;
    EXPECT_NE(std::string(v.words).find(": the journal still says writing"),
              std::string::npos)
        << v.words;
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
}

CASE_ROW(close_after, a_flash_closed_under_way_before_its_floor_wrote_nothing,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_TRUE(until_out(
        b, [](const Bytes& q) { return q == Bytes{0x10, 0x02}; }, true));
    ecuio_conversations_end(b.s, b.e.get());
    EXPECT_FALSE(b.e->chans[0].part_written);
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    const ecuio_operation_state_t v = b.state();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    EXPECT_STREQ(v.words, "the session closed before the flash began "
                          "writing: nothing was written");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

CASE_ROW(close_after, a_flash_closed_mid_write_places_its_journal_by_the_vin, b)
{
    constexpr char kCar[] = "ZZZFAKE11M0000001";
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_TRUE(until_out(
        b, [](const Bytes& q) { return !q.empty() && q[0] == 0x36; }, true));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCar));
    ecuio_conversations_end(b.s, b.e.get());
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    EXPECT_EQ(b.state().end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_EQ(journal_file(b), "");
    EXPECT_NE(journal_file(b, kCar).find("\"state\": \"writing\""),
              std::string::npos);
}

CASE_ROW(close_after, a_channel_that_cant_be_placed_leaves_the_others_placed, b)
{
    constexpr char kCar[] = "ZZZFAKE11M0000001";
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_TRUE(until_out(
        b, [](const Bytes& q) { return !q.empty() && q[0] == 0x36; }, true));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCar));
    ecuio_conversations_end(b.s, b.e.get());
    const size_t past = b.s->module_rx.size();
    ASSERT_LT(past, size_t{ECUIO_MAX_CHANNELS});
    ecuio_recovery_slot& slot = b.s->recovery[past].emplace_back();
    slot.past_floor.utc = 1;
    slot.run_folder = "no-such-folder";
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    EXPECT_NE(journal_file(b, kCar).find("\"state\": \"writing\""),
              std::string::npos);
}

CASE_ROW(close_after, a_channel_whose_placing_cant_be_copied_leaves_the_others,
         b)
{
    constexpr char kCar[] = "ZZZFAKE11M0000001";
    constexpr size_t kHuge = size_t{1} << 20;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_TRUE(until_out(
        b, [](const Bytes& q) { return !q.empty() && q[0] == 0x36; }, true));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCar));
    ecuio_conversations_end(b.s, b.e.get());
    const size_t other = b.s->module_rx.size();
    ASSERT_LT(other, size_t{ECUIO_MAX_CHANNELS});
    b.s->module_rx.push_back(0x7E9);
    b.s->module_tx.push_back(0x7E1);
    ecuio_recovery_slot& slot = b.s->recovery[other].emplace_back();
    slot.past_floor.utc = 1;
    slot.run_folder.assign(kHuge, 'x');
    (void)fail_new_of_on_this_thread(kHuge);
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    EXPECT_EQ(fail_new_of_on_this_thread(0), 0u) << "the copy never failed";
    EXPECT_NE(journal_file(b, kCar).find("\"state\": \"writing\""),
              std::string::npos)
        << "a failed channel left the others unplaced";
}

CASE_ROW(close_after, a_close_after_a_whole_write_keeps_its_end, no_fixture)
{
    const auto written = [](const Bench& b) {
        return b.s->operation->f.result == ecuio_operation::flash_end::written;
    };
    const auto leave = [&](const Bench& b, const Bytes& q) {
        return written(b) && q.size() == 2 &&
               (q[0] == 0x11 || (q[0] == 0x10 && q[1] == 0x01));
    };
    const auto closing = [&](const Bench& b, const Bytes& q) {
        return written(b) && q == Bytes{0x31, 0x01, 0xFF, 0x02};
    };
    const auto check = [](const Bench&, const Bytes& q) {
        return q == Bytes{0x31, 0x01, 0xFF, 0x01};
    };
    struct Row {
        const char* step;
        std::function<bool(const Bench&, const Bytes&)> stop;
        bool recover;
        bool answered;
        uint32_t end;
    };
    const Row rows[] = {
        {"leave", leave, false, false, ECUIO_OPERATION_END_WRITTEN},
        {"closing", closing, false, false, ECUIO_OPERATION_END_WRITTEN},
        {"leave", leave, true, false, ECUIO_OPERATION_END_RECOVERED},
        {"closing", closing, true, false, ECUIO_OPERATION_END_RECOVERED},
        {"check answered, journal unmarked", check, false, true,
         ECUIO_OPERATION_END_RECOVERY_NEEDED},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(std::string(row.step) + (row.recover ? " recovery" : ""));
        Bench b;
        Flash f = sim_flash();
        f.op_extra = R"(, "closing": [{"request": "31 01 FF 02"},)"
                     R"( {"request": "31 01 FF 03"}])";
        arm(b, row.recover ? silent() : ecuio_sim_flash_faults{});
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
        if (row.recover) {
            ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
            ASSERT_EQ(b.until_ended(20000).end,
                      ECUIO_OPERATION_END_RECOVERY_NEEDED);
            b.node.s.flash.faults.silent = false;
            b.node.s.flash.dead = false;
        }
        ASSERT_EQ(row.recover ? recover(b) : start(b), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_TRUE(until_out(
            b, [&](const Bytes& q) { return row.stop(b, q); }, row.answered));
        ASSERT_EQ(b.state().end, ECUIO_OPERATION_END_NONE);
        ecuio_conversations_end(b.s, b.e.get());
        EXPECT_EQ(b.e->chans[0].part_written,
                  row.end == ECUIO_OPERATION_END_RECOVERY_NEEDED)
            << "a whole write holds no module";
        ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
        const ecuio_operation_state_t v = b.state();
        EXPECT_EQ(v.end, row.end) << v.words;
        if (row.end == ECUIO_OPERATION_END_RECOVERY_NEEDED) {
            EXPECT_EQ(journal_of(b),
                      ecuio_operation::journal_found::unfinished);
            continue;
        }
        EXPECT_EQ(std::string(v.words),
                  std::string("the ") + (row.recover ? "recovery" : "flash") +
                      " was written, not read back; the session closed "
                      "before its leave and closing steps ended");
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none)
            << "the journal says done: nothing to recover";
    }
}

struct JournalHeld {
    JournalHeld() { ecuio_operation::journal_test_hold = true; }
    ~JournalHeld() { ecuio_operation::journal_test_hold = false; }
    JournalHeld(const JournalHeld&) = delete;
    JournalHeld& operator=(const JournalHeld&) = delete;
};

bool until_marked(Bench& b)
{
    return until_out(
        b, [](const Bytes&) { return false; }, false,
        [](const Bench& at) {
            const ecuio_operation::session_run& o = *at.s->operation;
            return o.journal.posted() != 0 && !o.f.asked;
        });
}

CASE_ROW(close_after,
         a_recovery_with_another_file_ended_before_its_floor_keeps_the_journal,
         no_fixture)
{
    enum class End { close, cancel_flushed, cancel_posted, refused, unwritten };
    for (const End end : {End::close, End::cancel_flushed, End::cancel_posted,
                          End::refused, End::unwritten}) {
        SCOPED_TRACE(static_cast<int>(end));
        Bench b;
        arm(b, silent());
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        b.node.s.flash.faults.silent = false;
        b.node.s.flash.dead = false;
        ecuio_operation::journal_record was;
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &was, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
        const ecuio_module_recovery_t told = recovery_of(b);
        Bytes other = image_two_sectors();
        other[0] ^= 0xFF;
        const JournalHeld held;
        ASSERT_EQ(restore(b, raw_of(b, other), nullptr,
                          kFlags | ECUIO_OPERATION_RAW_IMAGE |
                              ECUIO_OPERATION_RECOVER),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_TRUE(until_marked(b));
        const ecuio_operation::session_run& o = *b.s->operation;
        ASSERT_NE(o.journal.flushed(), o.journal.posted());
        if (end == End::cancel_flushed || end == End::unwritten) {
            ecuio_operation::journal_test_hold = false;
            b.journal_idle();
            ASSERT_EQ(o.journal.flushed(), o.journal.posted());
        }
        if (end == End::close) {
            ecuio_operation::journal_test_hold = false;
            ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
            EXPECT_EQ(b.state().end, ECUIO_OPERATION_END_CANCELED);
        } else {
            if (end == End::refused) {
                b.e->write_max = 0;
            } else {
                ecuio_operation::journal_test_fail_at =
                    end == End::unwritten ? 1 : 0;
                ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
            }
            ecuio_operation::journal_test_hold = false;
            const ecuio_operation_state_t v = b.until_ended(20000);
            EXPECT_NE(v.end, ECUIO_OPERATION_END_NONE);
            EXPECT_NE(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
            const ecuio_module_recovery_t r = recovery_of(b);
            EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED);
            EXPECT_EQ(std::string(r.image) == told.image, end != End::unwritten)
                << "the report names the file the disk's journal names";
            EXPECT_EQ(r.sectors_written, 0u);
            EXPECT_EQ(std::string(v.words).find(
                          "recover now (the journal can't be put back to the "
                          "one before)") != std::string::npos,
                      end == End::unwritten)
                << v.words;
        }
        ecuio_operation::journal_record now;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &now, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
        EXPECT_EQ(now.head.images == was.head.images, end != End::unwritten)
            << "the file that failed, as the journal named it before the "
               "attempt, on the disk as in the report";
        EXPECT_EQ(now.head.restore.empty(), end != End::unwritten);
        EXPECT_EQ(now.head.recoveries, was.head.recoveries + 1);
    }
}

CASE_ROW(close_after, a_whole_journals_recovery_closed_late_keeps_done,
         no_fixture)
{
    Flash f = sim_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    f.op_extra = R"(, "closing": [{"request": "31 01 FF 02"},)"
                 R"( {"request": "31 01 FF 03"}])";
    ecuio_operation::journal_record j;
    {
        Bench r;
        arm(r, silent());
        ASSERT_NO_FATAL_FAILURE(r.start(flash_made(f)));
        ASSERT_EQ(start(r), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(r.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(r.folder.str(), 0x7E8, &j, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
    }
    j.mark.written = 2;
    j.mark.erased = 2;
    for (const bool in_leave : {true, false}) {
        SCOPED_TRACE(in_leave ? "leave" : "closing");
        Bench b;
        b.journals = true;
        put_journal(b, j.head, j.mark);
        ecuio_sim_flash_faults boot;
        boot.boot = true;
        boot.boot_erased = ECUIO_SIM_FLASH_SECTORS;
        arm(b, boot);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
        ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
        const auto stop = [&](const Bytes& q) {
            if (b.s->operation->f.result !=
                ecuio_operation::flash_end::written) {
                return false;
            }
            return in_leave ? q.size() == 2 && (q[0] == 0x11 ||
                                                (q[0] == 0x10 && q[1] == 0x01))
                            : q == Bytes{0x31, 0x01, 0xFF, 0x02};
        };
        ASSERT_TRUE(until_out(b, stop, false));
        ASSERT_EQ(count_routine(b, 0xFF00), 2u)
            << "a journal naming every sector written ended at a failed "
               "check: every one is written again";
        ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
        const ecuio_operation_state_t v = b.state();
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none)
            << "the done journal stays: the earlier writing one isn't put back";
    }
}

TEST(SessionRecoveryTest, ACloseAfterAWholeWriteOrAHeldModuleKeepsItsEnd)
{
    CASE_ROWS_RUN(close_after);
}

} // namespace
