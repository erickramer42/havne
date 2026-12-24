#include "../case_rows.h"
#include "session_flash_support.h"

#include "../../../core/src/folder_files.h"
#include "../../../core/src/operation/operation_journal.h"
#include "../../../core/src/security_store.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <utility>
#include <vector>

void fail_new_on_this_thread(unsigned long n);

namespace {
using namespace session_operation;
using namespace session_flash;
using ecuio_operation::journal_head;
using ecuio_operation::journal_mark;
using ecuio_operation::journal_state;

constexpr char kCarA[] = "ZZZFAKE11M0000001";
constexpr char kCarB[] = "ZZZFAKE11M0000002";
constexpr char kNothing[] =
    "the folder holds no unfinished flash of this module: there is nothing to "
    "recover";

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

CASE_ROW(close_after, an_unfinished_journal_is_a_notice_from_the_start, b)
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
    EXPECT_STREQ(r.words, "a flash of this module didn't finish: keep the "
                          "ignition on, don't disconnect the adapter or "
                          "battery, don't start the engine: recover now");
}

CASE_ROW(close_after, a_journal_with_no_erase_marked_says_likely_intact, b)
{
    b.journals = true;
    put_journal(b, head_of(), writing(0, 0));
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED) << "still offered";
    EXPECT_EQ(r.flags, ECUIO_RECOVERY_NOTHING_ERASED);
    EXPECT_STREQ(r.words, "the flash stopped before anything was erased; the "
                          "module is likely intact: recovering it is still "
                          "offered");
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

CASE_ROW(close_after, a_journal_that_doesnt_read_refuses_a_flash_in_its_words,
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

ecuio_operation::journal_record silent_record(const Flash& f = sim_flash())
{
    return record_after(silent(), f);
}

size_t keys_sent(const Bench& b)
{
    size_t n = 0;
    for (const Bytes& q : b.sent) {
        n += q.size() >= 2 && q[0] == 0x27 && (q[1] & 0x01) == 0 ? 1u : 0u;
    }
    return n;
}

CASE_ROWS(car_vin, case_rows::None);

CASE_ROW(car_vin, another_cars_journal_is_kept_and_its_flash_goes_ahead,
         no_fixture)
{
    const ecuio_operation::journal_record j =
        record_after(silent(), sim_flash(), kCarA);
    Bench b;
    b.journals = true;
    put_journal(b, j.head, j.mark);
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarB));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NONE)
        << "car A's journal is no notice on car B";
    const CarLink car(b);
    EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(), kNothing);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_NE(journal_file(b, kCarA).find("\"state\": \"writing\""),
              std::string::npos)
        << "car A's journal is kept for its recovery";
    EXPECT_NE(journal_file(b, kCarB).find("\"state\": \"done\""),
              std::string::npos);
    EXPECT_EQ(journal_file(b), "") << "neither went under the unknown name";
}

CASE_ROW(car_vin, a_car_recovers_its_own_journal_only, no_fixture)
{
    const ecuio_operation::journal_record j =
        record_after(silent(), sim_flash(), kCarA);
    EXPECT_EQ(j.head.vin, kCarA) << "journaled as the flash began";
    ecuio_operation::journal_record other = j;
    other.head.vin = kCarB;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 0));
    put_journal(b, other.head, other.mark);
    {
        const CarLink car(b);
        EXPECT_EQ(recover(b), ECUIO_ERR_TOO_SOON)
            << "the car's VIN names its journal";
    }
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    const CarLink car(b);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_RECOVERED);
    EXPECT_NE(journal_file(b, kCarB).find("\"state\": \"writing\""),
              std::string::npos)
        << "car B's journal is untouched";
}

CASE_ROW(car_vin, a_read_vin_recovers_an_unread_vins_journal_only_pinned,
         no_fixture)
{
    Flash f = sim_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    ecuio_operation::journal_record unnamed = silent_record(f);
    EXPECT_EQ(unnamed.head.vin, "");
    unnamed.mark.written = 1;
    unnamed.mark.erased = 2;
    for (const bool by_flash : {false, true}) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, unnamed, 1, {}, f));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED)
            << "a journal named as before VINs is read as one of an unread "
               "VIN";
        const CarLink car(b);
        if (!by_flash) {
            const size_t before = b.sent.size();
            EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT);
            EXPECT_STREQ(ecuio_last_error_detail(),
                         "the journal holds none of the ids the plan says the "
                         "bootloader answers, so it can't be matched to this "
                         "module: a journal the car's VIN can't place is "
                         "recovered only on a match");
            EXPECT_EQ(b.count(0x31, before), 0u) << "nothing sent";
            continue;
        }
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.state().sectors, 2u)
            << "every sector, none taken as written";
        EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED)
            << "a flash takes the unread VIN's journal as its recovery";
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
        EXPECT_EQ(journal_file(b, kCarA), "") << "no journal of its own";
    }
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

CASE_ROW(recovery_writes,
         a_journal_sector_its_plan_no_longer_holds_sends_nothing, no_fixture)
{
    ecuio_operation::journal_record j = silent_record();
    j.mark.written = 1;
    j.mark.erased = 2;
    j.head.sectors[1].address = kCode + 2 * kSector;
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 1));
    ASSERT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    const size_t before = b.sent.size();
    EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the journal's sectors aren't this plan's");
    for (int i = 0; i < 20; ++i) {
        b.pass();
    }
    for (const uint8_t sid : {0x10, 0x11, 0x27, 0x31, 0x34, 0x36}) {
        EXPECT_EQ(b.count(sid, before), 0u) << "service " << int{sid};
    }
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED)
        << "the module is still part-written";
}

CASE_ROW(recovery_writes, an_overwrite_safe_plan_skips_the_sectors_written,
         no_fixture)
{
    Flash f = sim_flash();
    f.flash_extra = R"(, "overwrite_safe": true)";
    ecuio_sim_flash_faults check;
    check.check = true;
    struct Case {
        const char* at;
        ecuio_sim_flash_faults faults;
        uint32_t end;
        uint32_t written;
        bool by_flash;
        uint32_t before;
    };
    const Case cases[] = {
        {"whole", {}, ECUIO_OPERATION_END_RECOVERED, 2, false, 1},
        {"whole, by a flash of the plan",
         {},
         ECUIO_OPERATION_END_RECOVERED,
         2,
         true,
         1},
        {"silent mid-sector", silent(), ECUIO_OPERATION_END_RECOVERY_NEEDED, 1,
         false, 1},
        {"check failed", check, ECUIO_OPERATION_END_CHECK_FAILED, 2, false, 1},
        {"every sector written, the check after them failed",
         {},
         ECUIO_OPERATION_END_RECOVERED,
         2,
         false,
         2},
    };
    const ecuio_operation::journal_record own =
        record_after(silent(), f, kCarA);
    for (const Case& c : cases) {
        ecuio_operation::journal_record j = own;
        j.mark.written = c.before;
        j.mark.erased = 2;
        Bench b;
        ASSERT_NO_FATAL_FAILURE(reconnect(b, j, 1, c.faults, f));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        const CarLink car(b);
        ASSERT_EQ(c.by_flash ? start(b) : recover(b), ECUIO_OK)
            << ecuio_last_error_detail();
        const uint32_t sent = c.before == 2 ? 2u : 1u;
        EXPECT_EQ(b.state().sectors, sent) << c.at;
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, c.end) << c.at << ": " << v.words;
        EXPECT_EQ(count_routine(b, 0xFF00), sent)
            << c.at << ": the second sector alone, or every one again";
        const std::string text = journal_file(b, kCarA);
        size_t marked = 0;
        for (size_t at = text.find("\"written\": true");
             at != std::string::npos;
             at = text.find("\"written\": true", at + 1)) {
            ++marked;
        }
        EXPECT_EQ(marked, c.written)
            << c.at << ": the journal's count, the run's sectors on the first";
        if (c.end == ECUIO_OPERATION_END_RECOVERED) {
            EXPECT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
            continue;
        }
        const ecuio_module_recovery_t r = recovery_of(b);
        EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED) << c.at;
        EXPECT_EQ(r.sectors, 2u) << c.at;
        EXPECT_EQ(r.sectors_written, c.written) << c.at;
        ecuio_operation::journal_record after;
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &after, &why,
                                          ecuio_operation::journal_key(kCarA)),
            ecuio_operation::journal_found::unfinished)
            << c.at;
        EXPECT_EQ(after.mark.written, c.written) << c.at;
        EXPECT_EQ(after.mark.erased, 2u) << c.at;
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
}

CASE_ROW(recovery_writes,
         another_file_leaves_the_journal_as_it_was_until_an_erase_goes_out,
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
        EXPECT_EQ(v.end == ECUIO_OPERATION_END_RECOVERY_NEEDED, !locked)
            << at << ": " << v.words;
        EXPECT_EQ(count_routine(b, 0xFF00), locked ? 0u : 1u) << at;
        ecuio_operation::journal_record now;
        std::string why;
        ASSERT_EQ(
            ecuio_operation::journal_load(b.folder.str(), 0x7E8, &now, &why),
            ecuio_operation::journal_found::unfinished)
            << why;
        if (!locked) {
            EXPECT_NE(now.head.images, j.head.images)
                << "a refused erase may have erased: its journal stays";
            EXPECT_NE(now.mark.erased, 0u);
            EXPECT_EQ(recovery_of(b).flags & ECUIO_RECOVERY_NOTHING_ERASED, 0u);
            continue;
        }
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
    EXPECT_EQ(std::string(v.words).find(kEcuioHeldWords), 0u) << v.words;
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(r.attempts, 1u);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
    EXPECT_EQ(start(b), ECUIO_ERR_TOO_SOON)
        << "a flash over it is its recovery: the lockout's delay runs";
    EXPECT_EQ(recover(b), ECUIO_ERR_TOO_SOON);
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
    EXPECT_EQ(std::string(v.words).find(kEcuioHeldWords), 0u) << v.words;
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::unfinished);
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
        uint32_t erased;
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
                  "recovered, not read back, but the flash journal can't be "
                  "written: ",
                  0),
              0u)
        << v.words;
    EXPECT_NE(std::string(v.words).find(": the next connect holds this module "
                                        "while it says writing"),
              std::string::npos)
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

TEST(SessionRecoveryTest, ARecoveryWritesEveryJournalSectorAgain)
{
    CASE_ROWS_RUN(recovery_writes);
}

TEST(SessionRecoveryTest, AJournalIsItsCarsOwn)
{
    CASE_ROWS_RUN(car_vin);
}

CASE_ROW(close_after, a_recovery_reads_no_identifier_and_keeps_the_journals,
         fixture)
{
    const struct {
        const char* did;
        const char* value;
        const char* line;
        bool edited;
        uint32_t end;
    } rows[] = {
        {"D220", "4841564E4553494D2D48572D30303031", "\"role\": \"hardware\"",
         false, ECUIO_OPERATION_END_RECOVERED},
        {"D221", "4841564E4553494D2D53572D30303031",
         R"({"did": "D221", "role": "software", "hex": )"
         R"("4841564E4553494D2D53572D30303031"})",
         false, ECUIO_OPERATION_END_RECOVERED},
        {"D221", "4841564E4553494D2D53572D30303031",
         R"({"did": "D221", "role": "software", "hex": )"
         R"("4841564E4553494D2D53572D30303031"})",
         true, ECUIO_OPERATION_END_IDENTITY_UNMATCHED},
    };
    for (const auto& row : rows) {
        SCOPED_TRACE(std::string(row.did) + (row.edited ? " edited" : ""));
        Bench b;
        Flash f = sim_flash();
        bound(f, row.did, row.value);
        f.op_extra = R"(, "leave": "reset", "ident": [)"
                     R"({"did": "D220", "role": "hardware"}, )"
                     R"({"did": "D221", "role": "software"}])";
        arm(b, silent());
        ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
        ASSERT_NE(journal_file(b).find(hardware_line()), std::string::npos);
        ASSERT_NE(journal_file(b).find(row.line), std::string::npos)
            << "every identifier read is journaled with its role";
        b.node.s.flash.faults.silent = false;
        b.node.s.flash.dead = false;
        if (row.edited) {
            std::string journal = journal_file(b);
            journal[journal.find(row.line) + std::strlen(row.line) - 3] = '2';
            put_journal(b, journal);
        }
        const size_t from = b.sent.size();
        ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        ASSERT_EQ(v.end, row.end)
            << "a journaled hardware id or the map's id places it, by a "
               "value the plan lists: "
            << v.words;
        for (size_t i = from; i < b.sent.size(); ++i) {
            EXPECT_FALSE(b.sent[i].size() == 3 && b.sent[i][0] == 0x22 &&
                         b.sent[i][1] == 0xD2)
                << "request " << i;
        }
        EXPECT_NE(journal_file(b).find(hardware_line()), std::string::npos)
            << journal_file(b);
    }
}

CASE_ROW(close_after,
         a_recovery_holds_the_bootloaders_hardware_id_to_the_journal, b)
{
    Flash f = sim_flash();
    bound(f);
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
    bound(f);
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

CASE_ROW(close_after, a_raw_file_is_bound_by_the_module_the_journal_matched,
         b)
{
    Flash f = sim_flash();
    bound(f);
    f.op_extra = R"(, "leave": "reset", "ident": [)"
                 R"({"did": "D220", "role": "hardware", "boot": true}])";
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(f)));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    b.node.s.flash.faults.bootid = true;
    ASSERT_EQ(
        restore(b, raw_of(b, image_two_sectors()), nullptr,
                kFlags | ECUIO_OPERATION_RAW_IMAGE | ECUIO_OPERATION_RECOVER),
        ECUIO_OK)
        << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    EXPECT_EQ(ident_of(v), ECUIO_OPERATION_CHECK_IDENT_MATCHED)
        << "the module is the journal's, and its id was compared: no "
           "unchecked warning for the file";
}

TEST(SessionRecoveryTest, ACloseAfterTheFlashBeganWritingSaysRecover)
{
    CASE_ROWS_RUN(close_after);
}
} // namespace
