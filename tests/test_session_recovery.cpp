#include "case_rows.h"
#include "session_flash_support.h"

#include "../core/src/folder_files.h"
#include "../core/src/operation_journal.h"
#include "../core/src/security_store.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <thread>
#include <utility>
#include <vector>

/* test_core.cpp's, over tests/new_counter.h */
void fail_new_on_this_thread(unsigned long n);

namespace {

using namespace session_operation;
using namespace session_flash;
using ecuio_operation::journal_head;
using ecuio_operation::journal_mark;
using ecuio_operation::journal_state;

constexpr char kHeld[] =
    "the module's software was left part-written: recover it first";

journal_head head_of()
{
    journal_head h;
    h.operation = "flash-code";
    h.fingerprint = std::string(64, 'a');
    h.rx = 0x7E8;
    h.images = {std::string(64, 'b')};
    h.sectors = {{kCode, kSector}, {kCode + kSector, kSector}};
    h.utc = 1795000000;
    return h;
}

journal_mark writing(uint32_t erased, uint32_t written)
{
    journal_mark m;
    m.state = journal_state::writing;
    m.erased = erased;
    m.written = written;
    return m;
}

CASE_ROWS(close_after, Bench);

CASE_ROW(close_after, an_unfinished_journal_holds_the_module_from_the_start, b)
{
    b.journals = true;
    put_journal(b, head_of(), writing(2, 1));
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(r.flags, 0u);
    EXPECT_EQ(r.attempts, 0u);
    EXPECT_EQ(r.operation, 0u);
    EXPECT_EQ(r.sectors, 2u);
    EXPECT_EQ(r.sectors_written, 1u);
    EXPECT_STREQ(r.words, "a flash of this module didn't finish: recover it "
                          "before it runs");
    EXPECT_TRUE(b.sent.empty()) << "nothing is asked of a held module";
    (void)ecuio_session_read_diagnostics(b.s);
    (void)ecuio_session_read_diagnostics_channel(b.s, 0);
    (void)ecuio_session_read_module_codes(b.s, 0, 0, nullptr);
    (void)ecuio_session_keep_awake(b.s, ECUIO_AWAKE_SYSTEM, "a flash");
    b.now += 10 * 1000000;
    b.passes(50);
    EXPECT_TRUE(b.sent.empty())
        << "no read, codes, diagnostics or keep-alive asked of it";
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kHeld);
    uint32_t wait_ms = 0;
    EXPECT_EQ(ecuio_session_security_unlock(b.s, 0, 0x01, 0, &wait_ms),
              ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kHeld);
    EXPECT_EQ(ecuio_session_clear_diagnostics(b.s, 0, 0), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kHeld);
}

CASE_ROW(close_after, a_journal_with_no_erase_marked_says_likely_intact, b)
{
    b.journals = true;
    journal_head h = head_of();
    h.copy = "copy.havnedump";
    put_journal(b, h, writing(0, 0));
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED) << "still offered";
    EXPECT_EQ(r.flags,
              ECUIO_RECOVERY_NOTHING_ERASED | ECUIO_RECOVERY_COPY_PINNED);
    EXPECT_STREQ(r.words, "the flash stopped before anything was erased; the "
                          "module is likely intact: recovering it is still "
                          "offered");
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE) << "and held as any other";
}

CASE_ROW(close_after, a_restores_journal_says_it_is_recovered_by_its_image,
         copy)
{
    copy.journals = true;
    journal_head h = head_of();
    h.copy = "current.havnedump";
    h.restore = "copy.havnedump";
    put_journal(copy, h, writing(2, 1));
    ASSERT_NO_FATAL_FAILURE(copy.start(flash_made()));
    EXPECT_EQ(recovery_of(copy).flags, ECUIO_RECOVERY_RESTORE);

    Bench raw;
    raw.journals = true;
    h.copy.clear();
    h.restore = std::string(64, 'c');
    h.raw = true;
    put_journal(raw, h, writing(2, 1));
    ASSERT_NO_FATAL_FAILURE(raw.start(flash_made()));
    EXPECT_EQ(recovery_of(raw).flags,
              ECUIO_RECOVERY_RESTORE | ECUIO_RECOVERY_RESTORE_RAW);
}

CASE_ROW(close_after, an_erase_marked_sent_gets_no_intact_words, fixture)
{
    std::string t = ecuio_operation::journal_text(head_of(), writing(0, 0));
    const std::string field = ",\n  \"erased\": 0";
    ASSERT_NE(t.find(field), std::string::npos);
    t.erase(t.find(field), field.size());
    for (const std::string& text :
         {ecuio_operation::journal_text(head_of(), writing(1, 0)), t}) {
        Bench b;
        b.journals = true;
        put_journal(b, text);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED);
        EXPECT_EQ(r.flags & ECUIO_RECOVERY_NOTHING_ERASED, 0u)
            << "no erase count reads as erased too";
    }
}

CASE_ROW(close_after, a_journal_that_doesnt_read_holds_the_module_in_its_words,
         b)
{
    b.journals = true;
    put_journal(b, R"({"havne_journal": 1, "state": "writing"})");
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_UNREADABLE);
    constexpr const char* kWords = "the flash journal 000007E8.havnejournal "
                                   "isn't one this Havne reads: the module "
                                   "may be mid-flash";
    EXPECT_STREQ(r.words, kWords);
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
}

CASE_ROWS(recovery_writes, case_rows::None);

CASE_ROW(recovery_writes, a_finished_journal_or_no_folder_holds_nothing,
         no_fixture)
{
    for (const journal_state state :
         {journal_state::ready, journal_state::done}) {
        Bench b;
        b.journals = true;
        journal_mark m;
        m.state = state;
        put_journal(b, head_of(), m);
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NONE);
        EXPECT_STREQ(recovery_of(b).words, "");
        EXPECT_FALSE(b.sent.empty()) << "the module is asked as ever";
    }
    Bench unnamed;
    put_journal(unnamed, head_of(), writing(2, 1));
    ASSERT_NO_FATAL_FAILURE(unnamed.start(flash_made()));
    EXPECT_EQ(recovery_of(unnamed).state, ECUIO_RECOVERY_NONE)
        << "no folder named: no journal read";
}

TEST(SessionRecoveryTest, TheCallsRefuseWhatTheyDontTake)
{
    Bench b;
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    EXPECT_EQ(ecuio_session_journal_folder(b.s, "x"),
              ECUIO_ERR_INVALID_ARGUMENT)
        << "after start";
    EXPECT_EQ(ecuio_session_journal_folder(nullptr, "x"),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_journal_folder(b.s, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    ecuio_module_recovery_t r{};
    r.struct_size = sizeof r;
    EXPECT_EQ(ecuio_session_get_module_recovery(nullptr, 0, &r),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_module_recovery(b.s, 0, nullptr),
              ECUIO_ERR_NULL_ARGUMENT);
    EXPECT_EQ(ecuio_session_get_module_recovery(b.s, 1, &r),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), "the session has no module 1");
    r.struct_size = sizeof r - 1;
    r.state = 77;
    EXPECT_EQ(ecuio_session_get_module_recovery(b.s, 0, &r),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(r.state, 77u) << "nothing written";
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the recovery's struct_size is smaller than the struct");
    r.struct_size = sizeof r;
    EXPECT_EQ(ecuio_session_get_module_recovery(b.s, 0, &r), ECUIO_OK);
    EXPECT_STREQ(ecuio_last_error_detail(), "") << "cleared on entry";
}

/* The journal a flash on the bench left, as the next connect reads it */
ecuio_operation::journal_record
record_after(const ecuio_sim_flash_faults& faults, const Flash& f = sim_flash())
{
    Bench b;
    arm(b, faults);
    b.start(flash_made(f));
    EXPECT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    ecuio_operation::journal_record j;
    std::string why;
    EXPECT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why),
              ecuio_operation::journal_found::unfinished)
        << why;
    return j;
}

ecuio_operation::journal_record silent_record(const Flash& f = sim_flash())
{
    return record_after(silent(), f);
}

/* A bench that connects to a module left part-written, its journal put
 * and the sector at erased left erased. A record is made before the bench:
 * a bench's end closes the consent door every bench shares. */
void reconnect(Bench& b, const ecuio_operation::journal_record& j,
               uint32_t erased, ecuio_sim_flash_faults faults = {},
               const Flash& f = sim_flash(), const char* store = nullptr)
{
    b.journals = true;
    put_journal(b, j.head, j.mark);
    faults.boot = true;
    faults.boot_erased = erased;
    arm(b, faults);
    b.start(flash_made(f), ECUIO_ENGINE_PDU_MAX, store);
}

ecuio_status_t recover(Bench& b, const char* copy = nullptr)
{
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER);
    return ecuio_session_operation_start_from(b.s, &q, b.folder.str().c_str(),
                                              copy);
}

size_t keys_sent(const Bench& b)
{
    size_t n = 0;
    for (const Bytes& q : b.sent) {
        n += q.size() >= 2 && q[0] == 0x27 && (q[1] & 0x01) == 0 ? 1u : 0u;
    }
    return n;
}

CASE_ROW(recovery_writes, a_recovery_writes_every_journal_sector_again,
         no_fixture)
{
    ecuio_operation::journal_record j = silent_record();
    j.mark.written = 1;
    j.mark.erased = 2;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 1));
    ASSERT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(recovery_of(b).attempts, 1u);
    EXPECT_NE(journal_file(b).find("\"recoveries\": 1"), std::string::npos)
        << "counted before anything is sent";
    EXPECT_NE(journal_file(b).find("\"state\": \"writing\""),
              std::string::npos);
    EXPECT_EQ(b.state().sectors, 2u);
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_STREQ(v.words, "");
    EXPECT_EQ(count_routine(b, 0xFF00), 2u) << "the erase included, each";
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_RECOVERED);
    EXPECT_EQ(r.sectors_written, 2u);
    EXPECT_NE(ecuio_session_clear_diagnostics(b.s, 0, 0), ECUIO_ERR_IN_USE)
        << "the hold is lifted";
}

CASE_ROW(recovery_writes, an_overwrite_safe_plan_skips_the_sectors_written,
         no_fixture)
{
    Flash f = sim_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    for (const bool fails : {false, true}) {
        ecuio_operation::journal_record j = silent_record(f);
        j.mark.written = 1;
        j.mark.erased = 2;
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            reconnect(b, j, 1, fails ? silent() : ecuio_sim_flash_faults{}, f));
        ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.state().sectors, 1u);
        const ecuio_operation_state_t v = b.until_ended(20000);
        if (!fails) {
            ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
            EXPECT_EQ(count_routine(b, 0xFF00), 1u) << "the second sector alone";
            EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
            continue;
        }
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED);
        EXPECT_EQ(r.sectors, 2u);
        EXPECT_EQ(r.sectors_written, 1u) << "the first, written before";
        ecuio_operation::journal_record after;
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &after, &why),
            ecuio_operation::journal_found::unfinished);
        EXPECT_EQ(after.mark.written, 1u);
        EXPECT_EQ(after.mark.erased, 2u);
    }
}

CASE_ROW(recovery_writes, the_journals_pins_must_be_the_sessions, no_fixture)
{
    const ecuio_operation::journal_record base = silent_record();
    struct Case {
        const char* words;
        void (*change)(ecuio_operation::journal_head&);
    };
    const Case cases[] = {
        {"the flash was begun by another plugin: recover the module with "
         "the plugin that began it",
         [](ecuio_operation::journal_head& h) {
             h.fingerprint = std::string(64, 'c');
         }},
        {"the flash was begun by another plan: recover the module with the "
         "plan that began it",
         [](ecuio_operation::journal_head& h) { h.operation = "other"; }},
        {"the journal's sectors aren't this plan's",
         [](ecuio_operation::journal_head& h) {
             h.sectors[0].address = 0x00010000;
         }},
        {"the journal's sectors aren't this plan's",
         [](ecuio_operation::journal_head& h) { h.sectors[0].bytes = 8192; }},
        {"the journal's sectors aren't this plan's",
         [](ecuio_operation::journal_head& h) { h.sectors[0].address += 16; }},
        {"the journal's sectors aren't this plan's",
         [](ecuio_operation::journal_head& h) { h.sectors[1] = h.sectors[0]; }},
        {"the journal's sectors aren't this plan's",
         [](ecuio_operation::journal_head& h) {
             std::swap(h.sectors[0], h.sectors[1]);
         }},
    };
    for (const Case& c : cases) {
        ecuio_operation::journal_record j = base;
        c.change(j.head);
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0));
        EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT) << c.words;
        EXPECT_STREQ(ecuio_last_error_detail(), c.words);
        EXPECT_EQ(recovery_of(b).attempts, 0u) << "nothing counted";
        EXPECT_EQ(journal_file(b).find("recoveries"), std::string::npos);
    }
}

CASE_ROW(recovery_writes, a_recovery_is_a_flashs_with_no_copy_and_a_journal,
         no_fixture)
{
    const ecuio_operation::journal_record j = silent_record();
    {
        Bench none;
        arm(none);
        ASSERT_NO_FATAL_FAILURE(none.start(flash_made()));
        EXPECT_EQ(recover(none), ECUIO_ERR_INVALID_ARGUMENT);
        EXPECT_STREQ(ecuio_last_error_detail(),
                     "the folder holds no unfinished flash of this module: "
                     "there is nothing to recover");
    }
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0));
    EXPECT_EQ(recover(b, "copy.havnedump"), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "a recovery is a flash's, with no copy");
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE) << "no flash but a recovery";
}

CASE_ROW(recovery_writes,
         another_file_ended_before_its_floor_leaves_the_journal_as_it_was,
         no_fixture)
{
    ecuio_operation::journal_record j = silent_record();
    j.mark.erased = 0;
    Bytes other = image_two_sectors();
    other[kSector] ^= 0xFF;
    for (const bool locked : {true, false}) {
        const char* at = locked ? "unlock refused" : "erase refused";
        ecuio_sim_flash_faults faults;
        faults.locked = locked;
        faults.erase = !locked;
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0, faults));
        const ecuio_module_recovery_t at_connect = recovery_of(b);
        ASSERT_NE(at_connect.flags & ECUIO_RECOVERY_NOTHING_ERASED, 0u);
        ASSERT_EQ(restore(b, raw_of(b, other), nullptr,
                          kFlags | ECUIO_OPERATION_RECOVER |
                              ECUIO_OPERATION_RAW_IMAGE),
                  ECUIO_OK)
            << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_NE(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << at;
        EXPECT_EQ(count_routine(b, 0xFF00), locked ? 0u : 1u) << at;
        ecuio_operation::journal_record now;
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &now, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
        EXPECT_EQ(now.head.images, j.head.images) << at;
        EXPECT_EQ(now.head.restore, "") << at;
        EXPECT_EQ(now.mark.written, j.mark.written) << at;
        EXPECT_EQ(now.head.recoveries, j.head.recoveries + 1) << at;
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.flags, at_connect.flags & ~ECUIO_RECOVERY_FILE_AT_HAND)
            << at << ": the connect's report, the start's check aside";
        EXPECT_STREQ(r.words, at_connect.words) << at;
        EXPECT_EQ(r.sectors_written, j.mark.written) << at;
    }
}

CASE_ROW(recovery_writes,
         a_locked_bootloader_ends_with_no_key_and_keeps_the_count, no_fixture)
{
    const ecuio_operation::journal_record j = silent_record();
    ecuio_sim_flash_faults locked;
    locked.locked = true;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0, locked));
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_UNLOCK_REFUSED) << v.words;
    EXPECT_EQ(v.nrc, 0x36);
    EXPECT_EQ(b.count(0x27), 1u) << "one seed asked, never again";
    EXPECT_EQ(keys_sent(b), 0u);
    EXPECT_EQ(count_routine(b, 0xFF00), 0u);
    EXPECT_NE(std::string(v.words).find("still part-written"),
              std::string::npos)
        << v.words;
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(r.attempts, 1u);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE) << "still held";
    EXPECT_EQ(recover(b), ECUIO_ERR_TOO_SOON) << "the lockout's delay runs";
    EXPECT_EQ(recovery_of(b).attempts, 1u) << "a refused start counts none";
    EXPECT_NE(journal_file(b).find("\"recoveries\": 1,"), std::string::npos)
        << journal_file(b);

    ecuio_operation::journal_record again;
    std::string why;
    ASSERT_EQ(
        ecuio_operation::journal_load(b.folder.str(), 0x7E8, &again, &why),
        ecuio_operation::journal_found::unfinished);
    Bench next;
    ASSERT_NO_FATAL_FAILURE(reconnect(next, again, 0));
    EXPECT_EQ(recovery_of(next).attempts, 1u) << "kept across the reconnect";
    ASSERT_EQ(recover(next), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(recovery_of(next).attempts, 2u);
    EXPECT_EQ(next.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(recovery_writes,
         a_storm_before_the_floor_ends_cleanly_and_keeps_the_hold, no_fixture)
{
    const ecuio_operation::journal_record j = silent_record();
    ecuio_sim_flash_faults storm;
    storm.pending_ms = ECUIO_SIM_FLASH_PENDING_MOST_MS;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0, storm));
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_NE(v.end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_NE(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED) << v.words;
    EXPECT_EQ(count_routine(b, 0xFF00), 0u);
    EXPECT_NE(std::string(v.words).find("still part-written"),
              std::string::npos)
        << v.words;
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
}

CASE_ROW(recovery_writes, a_recovery_lost_or_closed_keeps_the_journal,
         no_fixture)
{
    const ecuio_operation::journal_record j = silent_record();
    for (const bool closed : {false, true}) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            reconnect(b, j, 0, closed ? ecuio_sim_flash_faults{} : silent()));
        ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
        if (closed) {
            ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
            const ecuio_operation_state_t v = b.state();
            EXPECT_EQ(v.end, ECUIO_OPERATION_END_CANCELED);
            EXPECT_STREQ(v.words, "the session closed before the recovery "
                                  "began writing: the module is still "
                                  "part-written");
        } else {
            EXPECT_EQ(b.until_ended(20000).end,
                      ECUIO_OPERATION_END_RECOVERY_NEEDED);
            EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
            EXPECT_EQ(recovery_of(b).attempts, 1u) << "a lost one needs another";
            EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
        }
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    }
}

CASE_ROW(close_after, a_flash_failed_in_the_session_is_recovered_in_it, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(r.sectors, 2u);
    EXPECT_EQ(r.attempts, 0u);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED);
}

CASE_ROW(recovery_writes,
         a_host_killed_at_each_step_is_recovered_from_its_journal, no_fixture)
{
    struct Left {
        std::string at;
        std::string journal;
        bool held;
        uint32_t erased; /* the sim's sector left erased */
    };
    std::vector<Left> left;
    {
        Bench b;
        arm(b);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        uint32_t erases = 0;
        b.script = [&](const Bytes& q, size_t, Answer*) {
            if (q.size() > 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x00) {
                left.push_back({"erase " + std::to_string(erases),
                                journal_file(b), true, erases});
                ++erases;
            } else if (q.size() == 4 && q[0] == 0x31 && q[2] == 0xFF &&
                       q[3] == 0x01) {
                left.push_back(
                    {"check", journal_file(b), true, ECUIO_SIM_FLASH_SECTORS});
            }
            return false;
        };
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        left.insert(left.begin(), {"opened", journal_file(b), false, 0});
        ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
        left.push_back({"done", journal_file(b), false, 0});
    }
    ASSERT_EQ(left.size(), 5u);
    for (const Left& l : left) {
        SCOPED_TRACE(l.at);
        Bench b;
        b.journals = true;
        put_journal(b, l.journal);
        ecuio_sim_flash_faults f;
        f.boot = l.held;
        f.boot_erased = l.erased;
        arm(b, f);
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
        const ecuio_module_recovery_t r = recovery_of(b);
        if (!l.held) {
            EXPECT_EQ(r.state, ECUIO_RECOVERY_NONE);
            continue;
        }
        EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED) << "a blank module is held";
        EXPECT_EQ(r.flags & ECUIO_RECOVERY_NOTHING_ERASED, 0u);
        ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
        EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
        EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED);
    }
}

CASE_ROW(recovery_writes, a_flash_or_recovery_in_another_folder_is_refused,
         no_fixture)
{
    const ecuio_operation::journal_record j = silent_record();
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0));
    dump_file_test::Folder other("-other");
    constexpr const char* kWords = "this session keeps its flash journals in "
                                   "another folder: flash and recover in "
                                   "that one";
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER);
    EXPECT_EQ(ecuio_session_operation_start_from(b.s, &q, other.str().c_str(),
                                                 nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
    const ecuio_operation_request_t plain = request(kFlags);
    EXPECT_EQ(ecuio_session_operation_start_from(b.s, &plain,
                                                 other.str().c_str(), nullptr),
              ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
    const std::string same = b.folder.str() + "/";
    EXPECT_EQ(
        ecuio_session_operation_start_from(b.s, &q, same.c_str(), nullptr),
        ECUIO_OK)
        << "the same folder, written another way: "
        << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(recovery_writes, a_mark_that_cant_be_saved_counts_no_attempt,
         no_fixture)
{
    const ecuio_operation::journal_record j = silent_record();
    Bench b;
    const std::string store = b.folder.str() + "/security.json";
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0, {}, sim_flash(), store.c_str()));
    const std::string before = journal_file(b);
    ecuio_security::store_test_fail_at = 1;
    EXPECT_EQ(recover(b), ECUIO_ERR_LOAD_FAILED) << ecuio_last_error_detail();
    ecuio_security::store_test_fail_at = 0;
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(journal_file(b), before) << "put back as it was";
    EXPECT_EQ(recovery_of(b).attempts, 0u);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(recovery_of(b).attempts, 1u);
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(recovery_writes, a_recovery_whose_journal_cant_close_says_so,
         no_fixture)
{
    const ecuio_operation::journal_record j = silent_record();
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0));
    b.script = [&](const Bytes& q, size_t, Answer*) {
        if (q.size() == 4 && q[0] == 0x31 && q[2] == 0xFF && q[3] == 0x01) {
            ecuio_operation::journal_test_fail_at = 1;
        }
        return false;
    };
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(std::string(v.words).rfind(
                  "recovered and checked, but the flash journal can't be "
                  "written: ",
                  0),
              0u)
        << v.words;
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
}

CASE_ROW(recovery_writes, a_second_session_cant_write_a_journal_another_holds,
         no_fixture)
{
    const ecuio_operation::journal_record j = silent_record();
    Bench a;
    ASSERT_NO_FATAL_FAILURE(reconnect(a, j, 0));
    Bench b;
    b.folder.path = a.folder.path;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0));
    ASSERT_EQ(recover(a), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(recover(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "another session is flashing or recovering this module "
                 "from this folder");
    EXPECT_EQ(recovery_of(b).attempts, 0u);
    ASSERT_EQ(ecuio_session_close(a.s), ECUIO_OK);
    ASSERT_EQ(recover(b), ECUIO_OK)
        << "a's close lets the claim go: " << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

template <typename Refused>
void out_of_memory_until_started(Bench& b, uint32_t flags, Refused refused)
{
    const std::string folder = b.folder.str();
    const std::string lock = folder + "/000007E8.havnejournal.lock";
    const ecuio_operation_request_t q = request(kFlags | flags);
    unsigned long out = 0;
    ecuio_status_t st = ECUIO_ERR_OUT_OF_MEMORY;
    for (unsigned long n = 1; n < 4000 && st != ECUIO_OK; ++n) {
        fail_new_on_this_thread(n);
        st = ecuio_session_operation_start_from(b.s, &q, folder.c_str(),
                                                nullptr);
        fail_new_on_this_thread(0);
        out += st == ECUIO_ERR_OUT_OF_MEMORY ? 1u : 0u;
        ecuio_files::file_lock other;
        std::string why;
        ASSERT_EQ(ecuio_files::lock_file(lock, 0, &other, &why),
                  st == ECUIO_OK ? ecuio_files::lock_got::busy
                                 : ecuio_files::lock_got::locked)
            << n << ": the claim outlived the refused start: " << why;
        if (st != ECUIO_OK) {
            ASSERT_NO_FATAL_FAILURE(refused(n));
        }
    }
    ASSERT_EQ(st, ECUIO_OK);
    EXPECT_GT(out, 0u);
}

CASE_ROW(recovery_writes, a_recovery_out_of_memory_leaves_its_journal_and_claim,
         no_fixture)
{
    const ecuio_operation::journal_record j = silent_record();
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0));
    const std::string kept = journal_file(b);
    ASSERT_NO_FATAL_FAILURE(out_of_memory_until_started(
        b, ECUIO_OPERATION_RECOVER,
        [&](unsigned long n) { ASSERT_EQ(journal_file(b), kept) << n; }));
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(recovery_writes, a_flash_out_of_memory_leaves_no_journal_or_claim,
         no_fixture)
{
    Bench b;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const std::string journal =
        ecuio_operation::journal_path(b.folder.str(), 0x7E8);
    ASSERT_NO_FATAL_FAILURE(out_of_memory_until_started(
        b, ECUIO_OPERATION_OWN_RESTORE, [&](unsigned long n) {
            ASSERT_FALSE(std::ifstream(journal).good()) << n;
        }));
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
}

CASE_ROW(close_after, a_close_after_the_flash_began_writing_says_recover, b)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    bool writing = false;
    b.script = [&](const Bytes& q, size_t, Answer*) {
        writing = writing || (!q.empty() && q[0] == 0x36);
        return false;
    };
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    for (int i = 0; i < 5000 && !writing; ++i) {
        b.pass();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(writing);
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    const ecuio_operation_state_t v = b.state();
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    EXPECT_STREQ(v.words, "the session closed after the flash began "
                          "writing: recover the module before it runs");
}

bool until_out(Bench& b, const std::function<bool(const Bytes&)>& stop,
               bool answered)
{
    for (int i = 0; i < 20000; ++i) {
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
                      " was written and checked; the session closed before "
                      "its leave and closing steps ended");
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none)
            << "the journal says done: nothing to recover";
    }
}

TEST(SessionRecoveryTest, ARecoveryWritesEveryJournalSectorAgain)
{
    CASE_ROWS_RUN(recovery_writes);
}

CASE_ROW(close_after, a_recovery_reads_no_identifier_and_keeps_the_journals, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(identified_flash())));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ASSERT_NE(journal_file(b).find(hardware_line()), std::string::npos);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    const size_t from = b.sent.size();
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    for (size_t i = from; i < b.sent.size(); ++i) {
        EXPECT_FALSE(b.sent[i].size() == 3 && b.sent[i][0] == 0x22 &&
                     b.sent[i][1] == 0xD2)
            << "request " << i;
    }
    EXPECT_NE(journal_file(b).find(hardware_line()), std::string::npos)
        << journal_file(b);
}

CASE_ROW(close_after,
         a_recovery_holds_the_bootloaders_hardware_id_to_the_journal, b)
{
    Flash f = sim_flash();
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D220", "role": "hardware", "boot": true}, )"
                 R"({"did": "D221", "role": "software"}])";
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    b.node.s.flash.faults.bootid = true;
    const std::string journaled = journal_file(b);
    std::string other = hardware_line();
    other[other.size() - 3] = '2';
    std::string edited = journaled;
    const size_t at = edited.find(hardware_line());
    ASSERT_NE(at, std::string::npos) << journaled;
    edited.replace(at, other.size(), other);
    put_journal(b, edited);
    size_t from = b.sent.size();
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED);
    EXPECT_STREQ(v.words, "this module's hardware id isn't the one the journal "
                          "began on: connect the module it was flashing");
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    for (size_t i = from; i < b.sent.size(); ++i) {
        EXPECT_NE(b.sent[i][0], 0x31) << "nothing erased, request " << i;
    }

    put_journal(b, journaled);
    from = b.sent.size();
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_NE(v.checks & ECUIO_OPERATION_CHECK_IDENT_MATCHED, 0u)
        << "its boot id read and equal";
    EXPECT_EQ(journal_file(b).find("\"identity\""), std::string::npos)
        << "the journal's verdict stays the flash's: " << journal_file(b);
    const auto at_of = [&](const Bytes& q) {
        for (size_t i = from; i < b.sent.size(); ++i) {
            if (b.sent[i] == q) {
                return i;
            }
        }
        return b.sent.size();
    };
    EXPECT_LT(at_of(Bytes{0x10, 0x02}), at_of(Bytes{0x22, 0xD2, 0x20}));
    EXPECT_LT(at_of(Bytes{0x22, 0xD2, 0x20}), b.sent.size());
    EXPECT_EQ(at_of(Bytes{0x22, 0xD2, 0x21}), b.sent.size())
        << "only what the bootloader answers";
}

CASE_ROW(close_after, a_boot_id_the_bootloader_leaves_unread_refuses_nothing, b)
{
    Flash f = sim_flash();
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D220", "role": "hardware", "boot": true}])";
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    const size_t from = b.sent.size();
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
    EXPECT_NE(std::find(b.sent.begin() + static_cast<std::ptrdiff_t>(from),
                        b.sent.end(), Bytes{0x22, 0xD2, 0x20}),
              b.sent.end())
        << "asked, refused, and the recovery went on";
}

TEST(SessionRecoveryTest, ACloseAfterTheFlashBeganWritingSaysRecover)
{
    CASE_ROWS_RUN(close_after);
}

} // namespace
