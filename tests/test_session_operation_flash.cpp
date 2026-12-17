#include "case_rows.h"
#include "session_flash_support.h"

#include "../core/src/error_detail.h"
#include "../core/src/operation_journal.h"
#include "../core/src/recovery_open.h"
#include "../core/src/sha256.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <functional>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace session_operation;
using namespace session_flash;

std::string held(const char* why)
{
    return std::string(kEcuioHeldWords) + why;
}

void journal_at_erase(Bench& b, std::string* out)
{
    b.script = [&b, out](const Bytes& q, size_t, Answer*) {
        if (out->empty() && q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF &&
            q[3] == 0x00) {
            *out = journal_file(b);
        }
        return false;
    };
}

CASE_ROWS(flash_erases, Bench);

CASE_ROW(flash_erases, a_flash_erases_writes_checks_and_resets, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    std::vector<ecuio_operation::journal_found> at_erase;
    std::vector<uint32_t> ran;
    constexpr uint32_t kRan =
        ECUIO_OPERATION_CHECK_ERASED | ECUIO_OPERATION_CHECK_WROTE;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x00) {
            at_erase.push_back(journal_of(b));
            ran.push_back(b.state().checks & kRan);
        }
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u);
    EXPECT_EQ(b.state().bytes_total, 2u * kSector);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none)
        << "ready: nothing written yet";
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_STREQ(v.words, "");
    EXPECT_EQ(v.sectors_done, 2u);
    EXPECT_EQ(v.bytes_done, 2u * kSector);
    EXPECT_EQ(v.checks & kRan, kRan)
        << "a poll past the phases still learns each ran";
    EXPECT_EQ(ran, (std::vector<uint32_t>{0u, kRan})) << "sticky";
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(count_routine(b, 0xFF00), 2u);
    EXPECT_EQ(count_routine(b, 0xFF01), 1u);
    EXPECT_EQ(b.count(0x34), 2u);
    EXPECT_EQ(b.count(0x37), 2u);
    EXPECT_EQ(leave_of(b), (Bytes{0x11, 0x01})) << "the flash's leave";
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
    EXPECT_EQ(at_erase, (std::vector<ecuio_operation::journal_found>{
                            ecuio_operation::journal_found::unfinished,
                            ecuio_operation::journal_found::unfinished}))
        << "on the disk before each erase reaches the module";
    EXPECT_EQ(b.s->operation->journal.posted(), 4u)
        << "the start of writing, each sector's end, the end: never a block";
}

CASE_ROW(flash_erases, a_refused_erase_holds_the_module_and_keeps_its_journal,
         b)
{
    ecuio_sim_flash_faults f;
    f.erase = true;
    arm(b, f);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    EXPECT_EQ(v.nrc, 0x22);
    EXPECT_EQ(v.checks &
                  (ECUIO_OPERATION_CHECK_ERASED | ECUIO_OPERATION_CHECK_WROTE),
              0u)
        << "nothing was answered erased or written";
    EXPECT_EQ(v.words, held(" (the module refused a request, code 22)"));
    EXPECT_EQ(b.count(0x11), 0u) << "a module that may have erased is held";
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE) << "a recovery, not a flash";
}

TEST(SessionOperationTest, AFlashCancelSaysWhatReachedTheModule)
{
    struct Row {
        const char* name;
        std::function<bool(const Bytes&)> at;
        uint32_t end;
        bool held;
    };
    const Row rows[] = {
        {"at the key's send",
         [](const Bytes& q) {
             return q.size() > 2 && q[0] == 0x27 && q[1] % 2 == 0;
         },
         ECUIO_OPERATION_END_CANCELED, false},
        {"past the floor", [](const Bytes& q) { return q[0] == 0x36; },
         ECUIO_OPERATION_END_RECOVERY_NEEDED, true},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        bool asked = false;
        b.while_out = [&](Bench& x) {
            if (!asked && row.at(x.sent.back())) {
                asked = true;
                EXPECT_EQ(ecuio_session_operation_cancel(x.s), ECUIO_OK);
            }
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_TRUE(asked);
        EXPECT_EQ(v.end, row.end) << v.words;
        EXPECT_EQ(std::string(v.words).find("nothing was kept"),
                  std::string::npos)
            << v.words;
        EXPECT_EQ(v.checks & (ECUIO_OPERATION_CHECK_ERASED |
                              ECUIO_OPERATION_CHECK_WROTE),
                  row.held ? ECUIO_OPERATION_CHECK_ERASED |
                                 ECUIO_OPERATION_CHECK_WROTE
                           : 0u)
            << "the module took the block the cancel waited on";
        if (row.held) {
            EXPECT_EQ(std::string(v.words).find(kEcuioHeldWords), 0u)
                << v.words;
        } else {
            EXPECT_STREQ(v.words, "the run was stopped: nothing was written");
        }
    }
}

TEST(SessionOperationTest, ACleanCancelActsOnlyBeforeTheFirstErase)
{
    enum class Ask { clean, gate_only };
    struct Row {
        const char* name;
        Ask ask;
        std::function<bool(const Bytes&)> at;
        ecuio_status_t status;
        uint32_t end;
    };
    const auto erase = [](const Bytes& q) {
        return q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x00;
    };
    const Row rows[] = {
        {"before the floor", Ask::clean,
         [](const Bytes& q) {
             return q.size() == 2 && q[0] == 0x10 && q[1] == 0x02;
         },
         ECUIO_OK, ECUIO_OPERATION_END_CANCELED},
        {"the worker's refusal at the erase", Ask::gate_only,
         [](const Bytes& q) {
             return q.size() > 2 && q[0] == 0x27 && q[1] % 2 == 0;
         },
         ECUIO_OK, ECUIO_OPERATION_END_CANCELED},
        {"racing the first erase", Ask::clean, erase, ECUIO_ERR_IN_USE,
         ECUIO_OPERATION_END_WRITTEN},
        {"past the floor", Ask::clean,
         [](const Bytes& q) { return q[0] == 0x36; }, ECUIO_ERR_IN_USE,
         ECUIO_OPERATION_END_WRITTEN},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.name);
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const Bytes before = b.region(kCode, 2 * kSector);
        bool asked = false;
        ecuio_status_t got = ECUIO_ERR_NOT_IMPLEMENTED;
        std::string words;
        b.while_out = [&](Bench& x) {
            if (asked || !row.at(x.sent.back())) {
                return;
            }
            asked = true;
            if (row.ask == Ask::gate_only) {
                x.s->operation->gate.store(ecuio_operation::kGateCanceled);
                got = ECUIO_OK;
                return;
            }
            ecuio_detail_set("an earlier call's");
            got = ecuio_session_operation_cancel_clean(x.s);
            words = ecuio_last_error_detail();
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_TRUE(asked);
        EXPECT_EQ(got, row.status);
        EXPECT_EQ(v.end, row.end) << v.words;
        if (row.status == ECUIO_OK) {
            EXPECT_EQ(words, "");
            EXPECT_EQ(count_routine(b, 0xFF00), 0u);
            EXPECT_EQ(b.region(kCode, 2 * kSector), before);
            EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
        } else {
            EXPECT_EQ(words, "the flash's first erase has gone: a cancel "
                             "now would leave the module part-written");
            EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
        }
    }
}

CASE_ROWS(module_lost, Bench);

CASE_ROW(module_lost, a_module_lost_past_the_floor_needs_the_flash_again, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_EQ(v.words, held(" (the module stopped answering)"));
    EXPECT_EQ(recovery_of(b).words, "a flash of this module didn't finish: " +
                                        std::string(kEcuioHeldWords));
    EXPECT_EQ(b.count(0x11), 0u) << "no reset of a half-written module";
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    const size_t ended_at = b.sent.size();
    b.now += 30 * 1000000;
    b.passes(400);
    EXPECT_EQ(b.sent.size(), ended_at)
        << "nothing more is asked of it: no poll, keep-alive or entry";
    constexpr const char* kWords = "the module's software was left "
                                   "part-written: recover it first";
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
    uint32_t wait_ms = 0;
    EXPECT_EQ(ecuio_session_security_unlock(b.s, 0, 0x01, 0, &wait_ms),
              ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
    EXPECT_EQ(ecuio_session_clear_diagnostics(b.s, 0, 0), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
}

CASE_ROW(module_lost, an_unfinished_journal_refuses_the_flash, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ecuio_operation::journal_head h;
    h.fingerprint = std::string(64, 'a');
    h.rx = 0x7E8;
    ecuio_operation::journal_mark m;
    m.state = ecuio_operation::journal_state::writing;
    put_journal(b, h, m);
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the flash journal 000007E8.havnejournal says a flash of "
                 "this module didn't finish: the module may be mid-flash");
    EXPECT_EQ(b.count(0x10), 1u) << "only the bench's own entry; nothing sent";
}

CASE_ROW(flash_erases, hardware_the_plan_doesnt_list_is_never_erased, b)
{
    arm(b);
    Flash f = sim_flash();
    bound(f, "D220", "4841564E4553494D2D48572D30303032");
    f.ident = R"("ident": [{"did": "D220", "role": "hardware"}])";
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
    EXPECT_STREQ(v.words, "the module's hardware id D220 is none the plan "
                          "lists: its boot ranges are for other hardware: "
                          "nothing was written");
    EXPECT_EQ(count_routine(b, 0xFF00), 0u);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

CASE_ROW(flash_erases, a_failed_check_ends_in_its_own_words, b)
{
    ecuio_sim_flash_faults f;
    f.check = true;
    arm(b, f);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CHECK_FAILED);
    EXPECT_EQ(v.words,
              held(" (the module's own check of what was written failed)"));
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(b.count(0x11), 0u) << "ResetAfterCheck: no reset";
    EXPECT_FALSE(b.node.s.flash.boot_struck);
}

CASE_ROW(flash_erases, a_block_answered_busy_is_sent_again_as_it_was, fixture)
{
    for (const bool counter : {false, true}) {
        Bench b;
        ecuio_sim_flash_faults f;
        f.counter = counter;
        arm(b, f);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        bool busy = counter;
        b.script = [&](const Bytes& q, size_t, Answer* a) {
            if (q[0] == 0x36 && q[1] == 0x02 && !busy) {
                busy = true;
                a->frames = {sim_memory_test::nrc(0x36, 0x21)};
                return true;
            }
            return false;
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
        EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
        EXPECT_EQ(b.count(0x36), 9u)
            << "eight blocks and the one sent again";
        for (size_t i = 0; !counter && i + 1 < b.sent.size(); ++i) {
            if (b.sent[i].size() > 1 && b.sent[i][0] == 0x36 &&
                b.sent[i][1] == 0x02) {
                EXPECT_EQ(b.sent[i + 1], b.sent[i])
                    << "its counter unchanged";
                break;
            }
        }
    }
}

CASE_ROW(flash_erases, a_block_busy_past_its_ceiling_is_refused, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    b.script = [](const Bytes& q, size_t, Answer* a) {
        if (q[0] == 0x36 && q[1] == 0x02) {
            a->frames = {sim_memory_test::nrc(0x36, 0x21)};
            return true;
        }
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    EXPECT_EQ(v.nrc, 0x21);
    EXPECT_GT(b.count(0x36), 2u) << "the block sent again before the end";
    EXPECT_EQ(b.count(0x11), 0u) << "a module that may have erased is held";
}

CASE_ROW(flash_erases, a_pending_erase_marks_the_floor_before_its_refusal, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    b.script = [](const Bytes& q, size_t, Answer* a) {
        if (q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x00) {
            a->frames = {sim_memory_test::nrc(0x31, 0x78),
                         sim_memory_test::nrc(0x31, 0x22)};
            return true;
        }
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    EXPECT_EQ(v.nrc, 0x22);
    EXPECT_TRUE(b.s->operation->f.floor);
}

CASE_ROW(flash_erases, a_flashs_start_is_refused_in_words, elm)
{
    elm.uri = "elm327://bench";
    ASSERT_NO_FATAL_FAILURE(elm.start(flash_made()));
    EXPECT_EQ(start(elm), ECUIO_ERR_NOT_IMPLEMENTED);

    Bench narrow;
    narrow.write_max = 12;
    ASSERT_NO_FATAL_FAILURE(narrow.start(flash_made()));
    EXPECT_EQ(start(narrow), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the flash's erase is asked in 13 bytes: this adapter "
                 "carries no write that long");

    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    EXPECT_EQ(start(b, "copy.havnedump"), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a flash writes every sector of its plan and takes no copy: "
                 "only your own restore file may be named");
    EXPECT_TRUE(b.files().empty()) << "a refusal leaves no journal";

    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_OWN_RESTORE);
    EXPECT_EQ(b.s->battery.source, true);
    b.s->battery.source = false;
    EXPECT_EQ(ecuio_session_operation_start_from(
                  b.s, &q, b.folder.str().c_str(), nullptr),
              ECUIO_ERR_NOT_IMPLEMENTED)
        << "no voltage source: no flash";
    b.s->battery.source = true;
    EXPECT_EQ(ecuio_session_operation_start_from(nullptr, &q, "", nullptr),
              ECUIO_ERR_NULL_ARGUMENT);

    Bench dump;
    ASSERT_NO_FATAL_FAILURE(dump.start());
    const ecuio_operation_request_t d = request(ECUIO_OPERATION_MAY_UNLOCK);
    EXPECT_EQ(ecuio_session_operation_start_from(
                  dump.s, &d, dump.folder.str().c_str(), "x.havnedump"),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "only a flash takes a file: your own restore's");

    Bench restorer;
    arm(restorer);
    ASSERT_NO_FATAL_FAILURE(restorer.start(restore_made(false)));
    EXPECT_EQ(start(restorer), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "this plan carries no image: it only restores a copy");
    EXPECT_TRUE(restorer.files().empty());
}

TEST(SessionOperationTest, AFlashErasesWritesChecksAndResets)
{
    CASE_ROWS_RUN(flash_erases);
}

TEST(SessionOperationTest, AFlashTakesNoCopyAndJournalsTheOwnRestore)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const std::string folder = b.folder.str();
    const auto from = [&](uint32_t flags, const char* copy) {
        const ecuio_operation_request_t q = request(kFlags | flags);
        return ecuio_session_operation_start_from(b.s, &q, folder.c_str(),
                                                  copy);
    };
    EXPECT_EQ(from(ECUIO_OPERATION_OWN_RESTORE, "copy.havnedump"),
              ECUIO_ERR_NOT_IMPLEMENTED)
        << "a copy's name, own restore or not";
    EXPECT_EQ(from(ECUIO_OPERATION_RAW_IMAGE, "copy.havnedump"),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "a raw image without own restore, a file named";
    EXPECT_EQ(
        from(ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RECOVER, nullptr),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "only a flash runs on your own restore");
    EXPECT_EQ(
        from(ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE, nullptr),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a raw image names your restore file, and none was given");
    const std::string raw = folder + "/own.bin";
    std::ofstream(raw, std::ios::binary) << std::string(kSector, 'x');
    EXPECT_EQ(from(ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE,
                   raw.c_str()),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "your restore file holds fewer bytes than this plan's ranges (" +
                  std::to_string(2 * kSector) + ")");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);

    std::string at_erase;
    journal_at_erase(b, &at_erase);
    ASSERT_EQ(from(ECUIO_OPERATION_OWN_RESTORE, nullptr), ECUIO_OK)
        << ecuio_last_error_detail();
    ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_OWN_RESTORE, 0u);
    EXPECT_NE(at_erase.find(",\n  \"own\": {},"), std::string::npos)
        << at_erase;
    ASSERT_EQ(from(0, nullptr), ECUIO_OK) << "the confirm's line is the word";
    EXPECT_EQ(b.until_ended(20000).checks & ECUIO_OPERATION_CHECK_OWN_RESTORE,
              0u);

    const Bytes mine = b.region(kCode, 2 * kSector);
    std::ofstream(raw, std::ios::binary)
        .write(reinterpret_cast<const char*>(mine.data()),
               static_cast<std::streamsize>(mine.size()));
    at_erase.clear();
    ASSERT_EQ(from(ECUIO_OPERATION_OWN_RESTORE | ECUIO_OPERATION_RAW_IMAGE,
                   raw.c_str()),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 2u) << "a file Havne didn't read judges none";
    v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_OWN_RESTORE, 0u);
    const std::string sha = ecuio_sha256::hex_of(mine.data(), mine.size());
    EXPECT_NE(at_erase.find("\"own\": {\"sha256\": \"" + sha + "\"}"),
              std::string::npos)
        << at_erase;
    EXPECT_NE(at_erase.find("\"copy\": null"), std::string::npos);

    Bench dump;
    arm(dump);
    ASSERT_NO_FATAL_FAILURE(dump.start(made()));
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_OWN_RESTORE);
    EXPECT_EQ(
        ecuio_session_operation_start(dump.s, &q, dump.folder.str().c_str()),
        ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "only a flash runs on your own restore");
}

CASE_ROW(module_lost, a_journal_that_cant_be_written_refuses_the_start, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ecuio_operation::journal_test_fail_at = 1;
    EXPECT_EQ(start(b), ECUIO_ERR_LOAD_FAILED);
    EXPECT_EQ(std::string(ecuio_last_error_detail())
                  .rfind("the flash journal can't be written: ", 0),
              0u)
        << ecuio_last_error_detail();
    EXPECT_TRUE(b.files().empty());
    EXPECT_EQ(b.count(0x31), 0u) << "nothing sent";
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_CANCELED);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

TEST(SessionOperationTest, AJournalThatFailsPastTheFloorLeavesItUnfinished)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    bool struck = false;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (!struck && q[0] == 0x34) {
            struck = true;
            ecuio_operation::journal_test_fail_at = 1;
        }
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN)
        << "past the floor the write goes on: " << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished)
        << "the journal says what it last could";
}

CASE_ROW(module_lost, a_flash_closed_with_its_erase_out_needs_the_flash_again,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ecuio_operation_state_t v{};
    v.struct_size = sizeof v;
    b.while_out = [&](Bench& x) {
        const Bytes& q = x.sent.back();
        if (v.end == ECUIO_OPERATION_END_NONE && q.size() > 4 && q[0] == 0x31 &&
            q[2] == 0xFF && q[3] == 0x00) {
            ecuio_session_close(x.s);
            (void)ecuio_session_get_operation(x.s, &v);
        }
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    for (int i = 0;
         i < 4000 && v.end == ECUIO_OPERATION_END_NONE && !b.s->closed.load();
         ++i) {
        b.pass();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
}

CASE_ROW(module_lost, a_flash_closed_before_it_writes_says_nothing_was_written,
         b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_session_close(b.s);
    const ecuio_operation_state_t v = b.state();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED);
    EXPECT_STREQ(v.words, "the session closed before the flash began "
                          "writing: nothing was written");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

CASE_ROW(module_lost, a_written_flash_whose_journal_cant_close_says_so, fixture)
{
    const std::string read =
        R"(, {"id": "dump-code", "kind": "dump", "title": "The code", )"
        R"("ecu": "pcm", "level": "01", "steps": [{"step": "upload", )"
        R"("name": "code", "session": "programming", "address": "00080000", )"
        R"("bytes": 8192, "address_bytes": 4, "size_bytes": 4, )"
        R"("dfi": "00"}]}])";
    for (const bool read_back : {false, true}) {
        Bench b;
        conversation_test::Made m = flash_made();
        if (read_back) {
            m.operations.replace(m.operations.size() - 1, 1, read);
        }
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(m));
        b.script = [&](const Bytes& q, size_t, Answer*) {
            if (q.size() >= 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x01) {
                ecuio_operation::journal_test_fail_at = 1;
            }
            return false;
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
        EXPECT_EQ((v.checks & ECUIO_OPERATION_CHECK_READ_BACK) != 0, read_back);
        EXPECT_EQ(std::string(v.words).rfind(
                      std::string(read_back ? "written and checked"
                                            : "written, not read back") +
                          ", but the flash journal can't be written: ",
                      0),
                  0u)
            << v.words;
        EXPECT_NE(std::string(v.words).find(": the next flash of this module "
                                            "is refused while it says writing"),
                  std::string::npos)
            << v.words;
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    }
}

CASE_ROW(module_lost, a_dump_after_a_flash_counts_no_sectors, fixture)
{
    conversation_test::Made m = flash_made();
    const std::string dump = made().operations;
    m.operations =
        m.operations.substr(0, m.operations.size() - 1) + ", " + dump.substr(1);
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(m));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    ecuio_operation_request_t q = request(ECUIO_OPERATION_MAY_UNLOCK);
    q.operation = 1;
    ASSERT_EQ(ecuio_session_operation_start(b.s, &q, b.folder.str().c_str()),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_EQ(b.state().sectors, 0u);
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_CANCELED);
}

CASE_ROW(module_lost,
         a_flash_reads_its_identifiers_in_extended_before_its_session, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    std::string at_erase;
    journal_at_erase(b, &at_erase);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
    EXPECT_EQ(v.checks & ECUIO_OPERATION_CHECK_IDENT_UNREAD, 0u);
    const auto at = [&](const Bytes& q) {
        return std::find(b.sent.begin(), b.sent.end(), q) - b.sent.begin();
    };
    const auto programming = at(Bytes{0x10, 0x02});
    EXPECT_LT(at(Bytes{0x22, 0xD2, 0x20}), programming);
    EXPECT_LT(at(Bytes{0x22, 0xD2, 0xFF}), programming)
        << "an identifier the module refuses goes unread";
    EXPECT_LT(programming, static_cast<std::ptrdiff_t>(b.sent.size()));
    EXPECT_NE(at_erase.find(hardware_line()), std::string::npos) << at_erase;
    EXPECT_EQ(at_erase.find("D2FF"), std::string::npos) << at_erase;
}

TEST(SessionOperationTest, AModuleLostPastTheFloorNeedsTheFlashAgain)
{
    CASE_ROWS_RUN(module_lost);
}
} // namespace
