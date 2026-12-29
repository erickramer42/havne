#include "session_flash_support.h"

#include "../../../core/src/operation/operation_journal.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

using namespace session_operation;
using namespace session_flash;

static const Bytes kStart = {0x31, 0x01, 0x02, 0x01};
static const Bytes kReset = {0x11, 0x81};

static ecuio_sim_flash_faults kf(ecuio_sim_flash_faults f = {})
{
    f.bare = true;
    f.helper = true;
    return f;
}

static void armed(Bench& b, const ecuio_sim_flash_faults& f,
                  const ecuio_sim_kernel_faults& k = {})
{
    arm(b, kf(f));
    b.node.s.kernel.on = true;
    b.node.s.kernel.faults = k;
}

static size_t first_of(const Bench& b, const Bytes& head, size_t from = 0)
{
    for (size_t i = from; i < b.sent.size(); ++i) {
        if (b.sent[i].size() >= head.size() &&
            std::equal(head.begin(), head.end(), b.sent[i].begin())) {
            return i;
        }
    }
    return b.sent.size();
}

static size_t resets(const Bench& b)
{
    return static_cast<size_t>(
        std::count_if(b.functional.begin(), b.functional.end(),
                      [](const std::pair<uint32_t, Bytes>& f) {
                          return f.second == kReset;
                      }));
}

static const Bytes kErase = {0x31, 0x01, 0xFF, 0x00};

static void quiet_first(const Bench& b)
{
    const auto q = std::find_if(b.functional.begin(), b.functional.end(),
                                [](const std::pair<uint32_t, Bytes>& f) {
                                    return f.second == Bytes{0x10, 0x82};
                                });
    ASSERT_NE(q, b.functional.end());
    const size_t at = b.functional_after[static_cast<size_t>(
        q - b.functional.begin())];
    EXPECT_LE(at, first_of(b, {0x10, 0x02}))
        << "the quiet goes before the session the helper needs";
    EXPECT_LT(first_of(b, {0x10, 0x02}), first_of(b, {0x27}));
    EXPECT_LT(first_of(b, {0x27}), first_of(b, {0x34}));
}

TEST(SessionFlashKernelTest,
     TheHelperRunsBeforeTheErasesAndTheLeaveIsAFunctionalReset)
{
    Bench b;
    armed(b, {});
    b.start(kernel_flash_made());
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    const size_t started = first_of(b, kStart);
    const size_t erased = first_of(b, kErase);
    ASSERT_LT(started, erased) << "the helper is started before the erase";
    EXPECT_LT(first_of(b, {0x34, 0x00, 0x44, 0x00, 0xF0}), started);
    EXPECT_EQ(b.sent[erased], (Bytes{0x31, 0x01, 0xFF, 0x00, 0x00, 0x08, 0x00,
                                     0x00, 0x00, 0x00, 0x10, 0x00}))
        << "the address and size alone";
    EXPECT_EQ(count_routine(b, 0x0201), 1u) << "one start for every sector";
    EXPECT_EQ(b.node.s.flash.erases, 2u);
    EXPECT_EQ(first_of(b, {0x11}), b.sent.size()) << "no physical reset";
    ASSERT_EQ(resets(b), 1u);
    quiet_first(b);
}

TEST(SessionFlashKernelTest, AHelperRefusedEndsBeforeTheFloorAndLeaves)
{
    Bench b;
    b.journals = true;
    ecuio_sim_kernel_faults k;
    k.refuse = true;
    armed(b, {}, k);
    b.start(kernel_flash_made());
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_REFUSED) << v.words;
    EXPECT_EQ(count_routine(b, 0xFF00), 0u);
    EXPECT_EQ(b.node.s.flash.erases, 0u);
    EXPECT_NE(journal_of(b), ecuio_operation::journal_found::unfinished)
        << "the journal never said writing";
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NONE);
    EXPECT_EQ(resets(b), 1u) << "the application is whole: the leave runs";
}

static void held_then_recovered(const Flash& f, bool boot_ident)
{
    ecuio_operation::journal_record j;
    {
        Bench b;
        b.journals = true;
        armed(b, silent());
        b.start(kernel_flash_made(f));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
        const size_t last = b.sent.size();
        const size_t heard = b.functional.size();
        for (int i = 0; i < 20; ++i) {
            b.pass();
        }
        EXPECT_EQ(resets(b), 0u) << "a held module gets no reset";
        const size_t erased = first_of(b, kErase);
        for (size_t i = erased; i < b.sent.size(); ++i) {
            const Bytes& q = b.sent[i];
            EXPECT_FALSE(q[0] == 0x34 && q.size() > 4 && q[4] == 0xF0)
                << "no helper download past the floor";
            EXPECT_NE(q, kStart);
        }
        EXPECT_EQ(b.sent.size(), last) << "nothing after the end";
        EXPECT_EQ(b.functional.size(), heard);
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
    }
    Bench b;
    b.journals = true;
    put_journal(b, j.head, j.mark);
    ecuio_sim_flash_faults boot = kf();
    boot.boot = true;
    boot.boot_erased = 0;
    boot.bootid = true;
    armed(b, boot);
    b.start(kernel_flash_made(f));
    ASSERT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    quiet_first(b);
    EXPECT_LT(first_of(b, kStart), first_of(b, kErase))
        << "the helper never survives a restart: it goes again";
    if (boot_ident) {
        EXPECT_LT(first_of(b, {0x27}), first_of(b, {0x22, 0xD2, 0x20}));
        EXPECT_LT(first_of(b, {0x22, 0xD2, 0x20}), first_of(b, {0x34}));
    }
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED);
}

TEST(SessionFlashKernelTest,
     AFaultPastTheEraseHoldsAndTheRecoveryReplaysTheHelper)
{
    ASSERT_NO_FATAL_FAILURE(held_then_recovered(kernel_flash(), false));
    SCOPED_TRACE("a boot ident: read after the burst, which locks again");
    Flash f = kernel_flash();
    f.op_extra = R"(, "leave": "functional_reset", )"
                 R"("ident": [{"did": "D220", "role": "hardware", )"
                 R"("boot": true}])";
    ASSERT_NO_FATAL_FAILURE(held_then_recovered(f, true));
}

static const Bytes kWake = {0x10, 0x01};
static const Bytes kClearAll = {0x14, 0xFF, 0xFF, 0xFF};

static conversation_test::Made closing_made()
{
    Flash f = kernel_flash();
    f.op_extra += R"(, "close": "ignition_off", )"
                  R"("closing": [{"request": "14 FF FF FF"}])";
    return kernel_flash_made(f);
}

static bool has_line(const Bench& b, const std::string& want)
{
    const std::vector<std::string> lines = closing_lines(b.s);
    return std::find(lines.begin(), lines.end(), want) != lines.end();
}

TEST(SessionFlashKernelTest, AWrittenFlashClosesWithTheIgnitionOffAfterItsReset)
{
    Bench b;
    armed(b, {});
    ecuio_sim_restart& r = b.node.s.boot.restart;
    r.on = true;
    r.keyoff = true;
    r.up_us = 300 * engine_talk_test::kMs;
    r.down_us = 600000 * engine_talk_test::kMs;
    bool asked = false;
    b.each_pass = [&asked](Bench& x) {
        asked = asked || x.state().phase == ECUIO_OPERATION_PHASE_IGNITION_OFF;
    };
    b.start(closing_made());
    ASSERT_EQ(start(b, nullptr, ECUIO_OPERATION_MAY_CLEAR), ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_TRUE(asked) << "the person was asked to turn the ignition off";
    ASSERT_EQ(resets(b), 1u);
    const auto reset = std::find_if(
        b.functional.begin(), b.functional.end(),
        [](const std::pair<uint32_t, Bytes>& f) { return f.second == kReset; });
    const size_t left =
        b.functional_after[static_cast<size_t>(reset - b.functional.begin())];
    const size_t cleared = first_of(b, kClearAll, left);
    ASSERT_LT(cleared, b.sent.size()) << "the clear goes after the 11 81";
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), kClearAll), 1);
    EXPECT_GE(std::count(b.sent.begin() + static_cast<std::ptrdiff_t>(left),
                         b.sent.begin() + static_cast<std::ptrdiff_t>(cleared),
                         kWake),
              3)
        << "polled until three in a row went unanswered";
    EXPECT_TRUE(has_line(
        b, "run closing  7E8  10 01  unanswered: the ignition is off"));
    const int64_t after = b.now + 3000 * engine_talk_test::kMs;
    for (int i = 0; i < 20000 && b.now < after; ++i) {
        b.pass();
    }
    EXPECT_EQ(first_of(b, {0x10}, cleared), b.sent.size())
        << "no session change after the key-off close";
    ecuio_request q{};
    EXPECT_FALSE(
        ecuio_engine_session_leave(b.e.get(), b.s->operation->channel, &q))
        << "no 10 01 at the session's close";
}

static void keys_off(Bench& b, bool* asked)
{
    ecuio_sim_restart& r = b.node.s.boot.restart;
    r.on = true;
    r.keyoff = true;
    r.up_us = 300 * engine_talk_test::kMs;
    r.down_us = 600000 * engine_talk_test::kMs;
    b.each_pass = [asked](Bench& x) {
        *asked =
            *asked || x.state().phase == ECUIO_OPERATION_PHASE_IGNITION_OFF;
    };
}

static void closed_keyed_off(const Bench& b, bool asked, size_t from)
{
    EXPECT_TRUE(asked) << "the person was asked to turn the ignition off";
    const size_t cleared = first_of(b, kClearAll, from);
    ASSERT_LT(cleared, b.sent.size());
    EXPECT_GE(std::count(b.sent.begin() + static_cast<std::ptrdiff_t>(from),
                         b.sent.begin() + static_cast<std::ptrdiff_t>(cleared),
                         kWake),
              3)
        << "polled until three in a row went unanswered";
    EXPECT_TRUE(has_line(
        b, "run closing  7E8  10 01  unanswered: the ignition is off"));
}

TEST(SessionFlashKernelTest, AWholeRecoveryOrRestoreClosesAsACleanFlashDoes)
{
    ecuio_operation::journal_record j;
    {
        Bench b;
        b.journals = true;
        armed(b, silent());
        b.start(closing_made());
        ASSERT_EQ(start(b, nullptr, ECUIO_OPERATION_MAY_CLEAR), ECUIO_OK)
            << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
    }
    {
        SCOPED_TRACE("a recovery");
        Bench b;
        b.journals = true;
        put_journal(b, j.head, j.mark);
        ecuio_sim_flash_faults boot = kf();
        boot.boot = true;
        boot.boot_erased = 0;
        armed(b, boot);
        bool asked = false;
        keys_off(b, &asked);
        b.start(closing_made());
        ASSERT_EQ(recover(b, nullptr, ECUIO_OPERATION_MAY_CLEAR), ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
        closed_keyed_off(b, asked, first_of(b, kErase));
    }
    SCOPED_TRACE("a restore");
    Bench b;
    armed(b, {});
    bool asked = false;
    keys_off(b, &asked);
    Flash f = kernel_flash();
    f.flash_extra = R"(, "restore": true)";
    f.op_extra += R"(, "close": "ignition_off", )"
                  R"("closing": [{"request": "14 FF FF FF"}])";
    b.start(kernel_flash_made(f));
    const std::string hw = ECUIO_SIM_HARDWARE_TEXT;
    const std::string copy = copy_of(
        b, b.region(kCode, 2 * kSector), [&hw](ecuio_dump_file::record& r) {
            r.idents = {{0xD220, ECUIO_DUMP_ROLE_HARDWARE,
                         Bytes(hw.begin(), hw.end())}};
        });
    ASSERT_EQ(restore(b, copy, nullptr, kFlags | ECUIO_OPERATION_MAY_CLEAR),
              ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    closed_keyed_off(b, asked, first_of(b, kErase));
}

TEST(SessionFlashKernelTest, AnEndPastTheBurstClosesUnlessTheModuleIsHeld)
{
    enum class End { left, closed, held, kept, written };
    struct Row {
        const char* name;
        std::function<bool(const Bench&)> at;
        bool silent;
        bool refuse;
        uint32_t end;
        End how;
        bool clean = false;
    };
    const auto key_sent = [](const Bench& x) {
        const Bytes& q = x.sent.back();
        return q.size() > 2 && q[0] == 0x27 && q[1] % 2 == 0;
    };
    const Row rows[] = {
        {"canceled before the burst",
         [](const Bench& x) { return !x.s->operation->burst_sent; }, false,
         false, ECUIO_OPERATION_END_CANCELED, End::left},
        {"canceled at the key's send", key_sent, false, false,
         ECUIO_OPERATION_END_CANCELED, End::closed},
        {"canceled at the helper's download",
         [](const Bench& x) {
             return x.sent.back()[0] == 0x36 && !x.s->operation->f.erase_sent;
         },
         false, false, ECUIO_OPERATION_END_CANCELED, End::closed},
        {"refused before the erase", nullptr, false, true,
         ECUIO_OPERATION_END_REFUSED, End::closed},
        {"a cancel past the first erase does nothing",
         [](const Bench& x) { return x.s->operation->f.erase_sent; }, false,
         false, ECUIO_OPERATION_END_WRITTEN, End::written},
        {"canceled after the write",
         [](const Bench& x) {
             return x.s->operation->f.result ==
                    ecuio_operation::flash_end::written;
         },
         false, false, ECUIO_OPERATION_END_WRITTEN, End::kept},
        {"a clean cancel at the ignition-off question",
         [](const Bench& x) {
             return x.state().phase == ECUIO_OPERATION_PHASE_IGNITION_OFF;
         },
         false, false, ECUIO_OPERATION_END_WRITTEN, End::kept, true},
        {"unanswered past the first erase", nullptr, true, false,
         ECUIO_OPERATION_END_RECOVERY_NEEDED, End::held},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        b.journals = true;
        ecuio_sim_kernel_faults k;
        k.refuse = row.refuse;
        armed(b, row.silent ? silent() : ecuio_sim_flash_faults{}, k);
        bool asked = false;
        keys_off(b, &asked);
        b.start(closing_made());
        bool canceled = false;
        b.while_out = [&](Bench& x) {
            if (row.at && !canceled && !x.sent.empty() && row.at(x)) {
                canceled = true;
                EXPECT_EQ(row.clean ? ecuio_session_operation_cancel_clean(x.s)
                                    : ecuio_session_operation_cancel(x.s),
                          row.how == End::written ? ECUIO_ERR_IN_USE
                                                  : ECUIO_OK);
            }
        };
        ASSERT_EQ(start(b, nullptr, ECUIO_OPERATION_MAY_CLEAR), ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(40000);
        ASSERT_EQ(canceled, row.at != nullptr);
        EXPECT_EQ(v.end, row.end) << v.words;
        if (row.how == End::closed) {
            closed_keyed_off(b, asked, 0);
            EXPECT_EQ(first_of(b, kErase), b.sent.size());
            continue;
        }
        if (row.how == End::written) {
            closed_keyed_off(b, asked, first_of(b, kErase));
            EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
            continue;
        }
        EXPECT_EQ(first_of(b, kClearAll), b.sent.size());
        if (row.how == End::kept) {
            EXPECT_TRUE(has_line(b, "run closing  7E8  10 01  canceled at the "
                                    "ignition-off prompt: nothing cleared"));
            continue;
        }
        EXPECT_FALSE(asked);
        EXPECT_TRUE(has_line(b, "run closing  7E8  10 01  the flash didn't "
                                "finish: no ignition-off close"));
        if (row.how == End::held) {
            EXPECT_EQ(resets(b), 0u);
            EXPECT_EQ(first_of(b, kWake, first_of(b, kErase)), b.sent.size())
                << "a held module gets no traffic";
        } else {
            EXPECT_EQ(first_of(b, {0x27}), b.sent.size())
                << "a cancel before the burst only leaves";
        }
    }
}

TEST(SessionFlashKernelTest, AFlashEndedWithItsBurstQueuedStillClosesIt)
{
    const Bytes burst = {0x10, 0x82};
    Bench b;
    b.journals = true;
    armed(b, {});
    bool asked = false;
    keys_off(b, &asked);
    b.start(closing_made());
    bool hold = true;
    int held = 0;
    b.functional_held = [&](const Bytes& f) {
        held += hold && f == burst ? 1 : 0;
        return hold && f == burst;
    };
    ASSERT_EQ(start(b, nullptr, ECUIO_OPERATION_MAY_CLEAR), ECUIO_OK)
        << ecuio_last_error_detail();
    for (int i = 0; i < 4000 && held < 4; ++i) {
        b.pass();
    }
    ASSERT_GE(held, 4) << "the burst waits behind another frame";
    ASSERT_FALSE(b.s->operation->burst_sent);
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    b.passes(4);
    EXPECT_EQ(b.state().end, ECUIO_OPERATION_END_NONE)
        << "the run doesn't end with its burst still to go";
    EXPECT_TRUE(b.functional.empty());
    hold = false;
    const ecuio_operation_state_t v = b.until_ended(40000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED) << v.words;
    ASSERT_FALSE(b.functional.empty());
    EXPECT_EQ(b.functional[0].second, burst);
    EXPECT_EQ(b.functional_after[0], first_of(b, kWake))
        << "the burst, then the wake";
    closed_keyed_off(b, asked, 0);
    EXPECT_EQ(first_of(b, {0x27}), b.sent.size());
    EXPECT_EQ(b.node.s.flash.erases, 0u);
    const size_t heard = b.functional.size();
    b.passes(20);
    EXPECT_EQ(b.functional.size(), heard) << "nothing goes after the end";
}

static const char kTwoEcus[] =
    R"([{"id": "pcm", "rx": "7E8"}, {"id": "m0", "rx": "608", "tx": "600"}])";

static conversation_test::Made two_modules(conversation_test::Made m)
{
    m.ecus = kTwoEcus;
    return m;
}

TEST(SessionFlashKernelTest,
     ARunThatAsksEveryModuleIsRefusedWhileAnotherModuleIsHeld)
{
    Flash resets_all = sim_flash();
    resets_all.op_extra = R"(, "leave": "functional_reset")";
    const struct {
        const char* name;
        conversation_test::Made made;
        bool flash;
        bool refused;
    } rows[] = {
        {"a helper flash: the burst, the keep-alive and the 11 81",
         kernel_flash_made(), true, true},
        {"a kernel read: the burst and the keep-alive",
         session_operation::kernel_made(sim_kernel()), false, true},
        {"a flash that leaves by the 11 81 alone", flash_made(resets_all),
         true, true},
        {"a flash that asks its own module alone", flash_made(), true, false},
        {"a read that asks its own module alone", made(), false, false},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        armed(b, {});
        b.beside.resize(1);
        ASSERT_NO_FATAL_FAILURE(b.start(two_modules(row.made)));
        b.s->part_written.fetch_or(1u << 1);
        const size_t sent = b.sent.size();
        const ecuio_status_t st = row.flash ? start(b) : b.begin();
        if (!row.refused) {
            EXPECT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
            continue;
        }
        EXPECT_EQ(st, ECUIO_ERR_IN_USE);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "a module was left part-written: this run's requests to "
                     "every module would reach it; recover it first");
        b.passes(8);
        EXPECT_TRUE(b.functional.empty()) << "nothing at 7DF";
        EXPECT_EQ(b.count(0x10, sent) + b.count(0x27, sent), 0u);
        EXPECT_EQ(b.state().end, ECUIO_OPERATION_END_NONE) << "no run";
    }
}

TEST(SessionFlashKernelTest,
     AJournalFoundAtConnectForAnotherModuleRefusesNoRunAndStaysOffered)
{
    ecuio_operation::journal_record j = record_after(silent());
    j.head.rx = 0x608;
    Bench b;
    b.journals = true;
    b.beside.resize(1);
    put_journal(b, j.head, j.mark, 0x608);
    armed(b, {});
    ASSERT_NO_FATAL_FAILURE(b.start(two_modules(kernel_flash_made())));
    ASSERT_EQ(recovery_of(b, 1).state, ECUIO_RECOVERY_NEEDED)
        << "the connect found the other module's journal";
    EXPECT_EQ(b.s->part_written.load(), 0u) << "and holds nothing for it";
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(resets(b), 1u) << "the functional 11 81 went";
    EXPECT_EQ(recovery_of(b, 1).state, ECUIO_RECOVERY_NEEDED)
        << "the other module's recovery is still offered";
}

TEST(SessionFlashKernelTest,
     AHeldModulesRecoveryStillRunsAndResetsWhileAnotherIsHeld)
{
    ecuio_operation::journal_record j;
    {
        Bench b;
        b.journals = true;
        b.beside.resize(1);
        armed(b, silent());
        ASSERT_NO_FATAL_FAILURE(b.start(two_modules(kernel_flash_made())));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
    }
    for (const bool by_flash : {false, true}) {
        SCOPED_TRACE(by_flash ? "a flash of the held module" : "its recovery");
        Bench b;
        b.journals = true;
        b.beside.resize(1);
        put_journal(b, j.head, j.mark);
        ecuio_sim_flash_faults boot = kf();
        boot.boot = true;
        boot.boot_erased = 0;
        boot.bootid = true;
        armed(b, boot);
        ASSERT_NO_FATAL_FAILURE(b.start(two_modules(kernel_flash_made())));
        ASSERT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
        b.s->part_written.fetch_or(3u);
        ASSERT_EQ(by_flash ? start(b) : recover(b), ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
        EXPECT_EQ(resets(b), 1u) << "the recovery's reset as its plan has it";
        EXPECT_EQ(b.s->part_written.load(), 1u << 1)
            << "the other module is still held";
    }
}

TEST(SessionFlashKernelTest,
     AModulesOwnVoltageReadingRefusesBeforeAnyEntryRequest)
{
    const struct {
        const char* name;
        conversation_test::Made made;
        uint8_t hi;
        uint32_t end;
    } rows[] = {
        {"a flash, 11.0 V", flash_made(), 0x2A, ECUIO_OPERATION_END_VOLTAGE_LOW},
        {"a helper flash, 11.0 V", kernel_flash_made(), 0x2A,
         ECUIO_OPERATION_END_VOLTAGE_LOW},
        {"a helper flash, 16.6 V", kernel_flash_made(), 0x41,
         ECUIO_OPERATION_END_VOLTAGE_HIGH},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        armed(b, {});
        b.start(row.made);
        size_t read_at = 0;
        const uint8_t hi = row.hi;
        b.script = [&b, &read_at, hi](const Bytes& q, size_t, Answer* out) {
            if (q != Bytes{0x01, 0x42}) {
                return false;
            }
            read_at = b.sent.size();
            out->frames = {Bytes{0x41, 0x42, hi, 0xF8}};
            return true;
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        b.battery_source = false;
        b.s->battery.source = false;
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, row.end) << v.words;
        ASSERT_NE(read_at, 0u) << "the module's own reading was taken";
        EXPECT_EQ(b.sent.size(), read_at)
            << "after the reading, request " << std::hex
            << (b.sent.size() > read_at ? int{b.sent[read_at][0]} : 0);
        EXPECT_TRUE(b.functional.empty()) << "no burst";
        EXPECT_EQ(b.node.s.flash.erases, 0u);
    }
}

TEST(SessionFlashKernelTest,
     ALateAnswerIsWaitedForAndTheKeepAliveGoesBetweenBlocks)
{
    Bench b;
    armed(b, {});
    b.steps_while_out = true;
    b.script = [&b](const Bytes& q, size_t, Answer* out) {
        const bool long_wait =
            q[0] == 0x37 ||
            (q.size() >= kErase.size() &&
             std::equal(kErase.begin(), kErase.end(), q.begin()));
        if (!b.s->operation || !b.s->operation->f.erase_sent) {
            return false;
        }
        out->frames = {b.node.ask(q)};
        out->first_us = 150 * engine_talk_test::kMs;
        out->timed = true;
        if (long_wait) {
            const Bytes wait = {0x7F, q[0], 0x78};
            out->frames.insert(out->frames.begin(), 2, wait);
            out->pending_us = 1900 * engine_talk_test::kMs;
        }
        return true;
    };
    b.while_out = [](Bench& x) {
        EXPECT_GT(ecuio_operation::wait_us(
                      x.s, x.e.get(), x.now + 3000 * engine_talk_test::kMs),
                  0)
            << "no spin while request " << x.sent.size() - 1 << " is out";
    };
    b.on_functional = [&b](const Bytes& f) {
        EXPECT_TRUE(f != (Bytes{0x3E, 0x80}) ||
                    b.e->chans[0].outstanding == ECUIO_ENGINE_NONE)
            << "a keep-alive while request " << b.sent.size() - 1 << " is out";
    };
    b.start(kernel_flash_made());
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(40000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    const size_t erased = first_of(b, kErase);
    size_t kept = 0;
    int64_t last = 0;
    for (size_t i = 0; i < b.functional.size(); ++i) {
        if (b.functional[i].second != Bytes{0x3E, 0x80}) {
            continue;
        }
        const size_t at = b.functional_after[i];
        EXPECT_TRUE(kept++ == 0 ||
                    b.functional_at[i] - last >= 1500 * engine_talk_test::kMs)
            << "no catching up after a long wait, at " << at;
        last = b.functional_at[i];
        ASSERT_TRUE(at > erased && at < b.sent.size())
            << "none before the erase";
        EXPECT_TRUE(b.sent[at - 1][0] == 0x36 && b.sent[at][0] == 0x36)
            << "a keep-alive after request " << at - 1;
    }
    EXPECT_GT(kept, 0u) << "kept between blocks";
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), Bytes{0x3E, 0x00}), 0)
        << "the functional 3E 80 alone keeps the run's session";
}

TEST(SessionFlashKernelTest, APauseBeforeTheFirstBlockIsKeptByTheFunctionalKeepAlive)
{
    Bench b;
    armed(b, {});
    Flash f = kernel_flash();
    f.op_extra += R"(, "step_pause_ms": 6000)";
    b.start(kernel_flash_made(f));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(40000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    const size_t key = first_of(b, {0x27, 0x02});
    const size_t erased = first_of(b, kErase, key);
    ASSERT_LT(erased, b.sent.size());
    size_t kept = 0;
    for (size_t i = 0; i < b.functional.size(); ++i) {
        kept += b.functional[i].second == Bytes{0x3E, 0x80} &&
                        b.functional_after[i] > key &&
                        b.functional_after[i] <= erased
                    ? 1u
                    : 0u;
    }
    EXPECT_GE(kept, 2u) << "the 6 s pause is kept, as S3 is 5 s";
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), Bytes{0x3E, 0x00}), 0);
}

TEST(SessionFlashKernelTest, AJournalFlushAfterTheLastExitIsKeptByTheFunctionalKeepAlive)
{
    Bench b;
    struct Release {
        ~Release() { ecuio_operation::journal_test_hold = false; }
    } release;
    armed(b, {});
    int64_t held_from = -1;
    int64_t released = -1;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (q[0] == 0x37 && b.s->operation->f.erase_sent && held_from < 0) {
            held_from = b.now;
            ecuio_operation::journal_test_hold = true;
        }
        return false;
    };
    size_t edges = 0;
    b.each_pass = [&](Bench& x) {
        const ecuio_operation::session_run* o = x.s->operation.get();
        if (o != nullptr && !o->out && o->p->has_flash &&
            !ecuio_operation::between_blocks(*o) &&
            o->f.result == ecuio_operation::flash_end::none) {
            const ecuio_engine_channel& ch = x.e->chans[o->channel];
            const int64_t every = int64_t{o->p->helper.keepalive_ms} * 1000;
            const int64_t due =
                (std::max)(ch.last_sent_us, ch.heard_us) + every;
            if (ch.outstanding == ECUIO_ENGINE_NONE &&
                !ecuio_key_window_open(ch.key, due - 1)) {
                ++edges;
                EXPECT_TRUE(ecuio_operation::flash_keep_held(*o, x.e.get(),
                                                             every, due - 1));
                EXPECT_FALSE(
                    ecuio_operation::flash_keep_held(*o, x.e.get(), every, due))
                    << "idle, so kept, at the period's exact end";
            }
        }
        if (held_from >= 0 && released < 0 &&
            x.now - held_from >= 6000 * engine_talk_test::kMs) {
            released = x.now;
            ecuio_operation::journal_test_hold = false;
        }
    };
    b.start(kernel_flash_made());
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(40000);
    ASSERT_GE(released, 0) << "the last exit was held";
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    size_t kept = 0;
    for (size_t i = 0; i < b.functional.size(); ++i) {
        kept += b.functional[i].second == Bytes{0x3E, 0x80} &&
                        b.functional_at[i] > held_from &&
                        b.functional_at[i] <= released
                    ? 1u
                    : 0u;
    }
    EXPECT_GE(kept, 2u) << "the 6 s flush is kept, as S3 is 5 s";
    EXPECT_GT(edges, 0u);
    EXPECT_EQ(std::count(b.sent.begin(), b.sent.end(), Bytes{0x3E, 0x00}), 0);
}
