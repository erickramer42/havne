#include "case_rows.h"
#include "session_flash_support.h"

#include "../core/src/security_store.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <ctime>
#include <fstream>
#include <iterator>
#include <string>

namespace {

using namespace session_operation;
using namespace session_flash;
using ecuio_operation::journal_head;
using ecuio_operation::journal_mark;
using ecuio_operation::journal_path;
using ecuio_operation::journal_state;
using ecuio_operation::journal_vehicle_of;

constexpr char kThisCar[] = "ZZZFAKE11M0000001";
constexpr char kOtherCar[] = "ZZZFAKE11M0000002";
constexpr char kAnother[] = "the folder's unfinished flash of the module at "
                            "this address is another car's (";

journal_head head_for(const char* vin)
{
    journal_head h;
    h.operation = "flash-code";
    h.fingerprint = std::string(64, 'a');
    h.rx = 0x7E8;
    h.vehicle = journal_vehicle_of(vin);
    h.images = {std::string(64, 'b')};
    h.sectors = {{kCode, kSector}, {kCode + kSector, kSector}};
    h.utc = 1795000000;
    return h;
}

journal_mark writing()
{
    journal_mark m;
    m.state = journal_state::writing;
    m.erased = 2;
    m.written = 1;
    return m;
}

ecuio_status_t recover(Bench& b)
{
    const ecuio_operation_request_t q =
        request(kFlags | ECUIO_OPERATION_RECOVER);
    return ecuio_session_operation_start_from(b.s, &q, b.folder.str().c_str(),
                                              nullptr);
}

std::string file_at(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

void held_from_the_start(Bench& b, const journal_head& h)
{
    b.journals = true;
    put_journal(b, h, writing());
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED)
        << "before a VIN is in, no journal at the address is ruled out";
    ASSERT_TRUE(b.sent.empty());
    ASSERT_NO_FATAL_FAILURE(identified(b, kThisCar));
    b.passes(8);
}

void reported_for_the_vin(Bench& b, const char* mine_vin)
{
    b.journals = true;
    put_journal(b, head_for(kOtherCar), writing());
    journal_head mine = head_for(mine_vin);
    mine.copy = "mine.havnedump";
    put_journal(b, mine, writing());
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(recovery_of(b).state, ECUIO_RECOVERY_UNREADABLE);
    ASSERT_NO_FATAL_FAILURE(identified(b, kThisCar));
    b.passes(8);
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NEEDED) << r.words;
    EXPECT_EQ(r.flags, ECUIO_RECOVERY_COPY_PINNED);
    EXPECT_STREQ(r.image, "mine.havnedump");
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE) << "the module is still held";
}

std::string copy_read(Bench& b, int64_t seconds_ago)
{
    const auto utc = static_cast<uint64_t>(std::time(nullptr) - seconds_ago);
    return copy_of(b, b.region(kCode, 2 * kSector),
                   [utc](ecuio_dump_file::record& r) { r.utc = utc; });
}

void flashed(Bench& b, const char* store = nullptr)
{
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made(), ECUIO_ENGINE_PDU_MAX, store));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    ASSERT_EQ(v.end, ECUIO_OPERATION_END_WRITTEN) << v.words;
}

void judged_by_the_last_flash(Bench& b, const std::string& stale)
{
    ASSERT_EQ(start(b, stale.c_str()), ECUIO_ERR_INVALID_ARGUMENT)
        << "a copy read before the last whole flash started";
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              "the copy " + stale +
                  " is older than this module's last flash: copy its memory "
                  "again");
    const std::string fresh = copy_read(b, 0);
    ASSERT_EQ(start(b, fresh.c_str()), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_CANCELED);
}

} // namespace

CASE_ROWS(last_flash, Bench);

CASE_ROW(last_flash, a_flash_refused_before_the_floor_keeps_the_last_flash, b)
{
    ASSERT_NO_FATAL_FAILURE(flashed(b));
    const std::string stale = copy_read(b, 100);
    b.node.s.flash.faults.erase = true;
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_REFUSED);
    ASSERT_EQ(b.region(kCode, 2 * kSector), image_two_sectors());
    b.node.s.flash.faults.erase = false;
    judged_by_the_last_flash(b, stale);
}

CASE_ROW(last_flash, a_flash_whose_mark_cant_be_saved_keeps_the_last_flash, b)
{
    const std::string store = b.folder.str() + "/security.json";
    ASSERT_NO_FATAL_FAILURE(flashed(b, store.c_str()));
    const std::string stale = copy_read(b, 100);
    ASSERT_NO_FATAL_FAILURE(identified(b, kThisCar));
    ecuio_security::store_test_fail_at = 1;
    const ecuio_status_t marked = start(b);
    ecuio_security::store_test_fail_at = 0;
    ASSERT_EQ(marked, ECUIO_ERR_LOAD_FAILED) << ecuio_last_error_detail();
    const std::string own =
        journal_path(b.folder.str(), 0x7E8, journal_vehicle_of(kThisCar));
    EXPECT_FALSE(std::ifstream(own).good())
        << "the car's journal it began carrying the no-car one's flash";
    judged_by_the_last_flash(b, stale);
}

CASE_ROW(last_flash, a_flash_closed_before_the_floor_keeps_the_last_flash, b)
{
    Bench next;
    same_folder(next, b);
    ASSERT_NO_FATAL_FAILURE(flashed(b));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    ASSERT_EQ(b.state().end, ECUIO_OPERATION_END_CANCELED);
    arm(next);
    ASSERT_NO_FATAL_FAILURE(next.start(flash_made()));
    ASSERT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NONE);
    judged_by_the_last_flash(next, copy_read(next, 100));
}

CASE_ROWS(one_cars, Bench);

CASE_ROW(one_cars, another_cars_journal_holds_nothing_once_the_vin_is_in, b)
{
    const journal_head h = head_for(kOtherCar);
    ASSERT_NO_FATAL_FAILURE(held_from_the_start(b, h));
    const std::string folder = b.folder.str();
    const std::string theirs = file_at(journal_path(folder, 0x7E8, h.vehicle));
    const std::string whose = ecuio_operation::journal_car(h.vehicle);
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_NONE);
    EXPECT_EQ(std::string(r.words),
              kAnother + whose + "): this car's module isn't held");
    EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_EQ(std::string(ecuio_last_error_detail()),
              kAnother + whose + "): this car's module has nothing to recover");
    b.now += 10 * 1000000;
    b.passes(50);
    EXPECT_FALSE(b.sent.empty()) << "the module is asked as any other";
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_WRITTEN);
    EXPECT_EQ(file_at(journal_path(folder, 0x7E8, h.vehicle)), theirs)
        << "the other car's journal is as it was";
    const std::string own =
        file_at(journal_path(folder, 0x7E8, journal_vehicle_of(kThisCar)));
    EXPECT_NE(own.find("\"state\": \"done\""), std::string::npos) << own;
    EXPECT_EQ(own.find(kThisCar), std::string::npos)
        << "a journal holds no VIN";
}

CASE_ROW(one_cars, another_cars_unreadable_journal_holds_nothing_either, b)
{
    const uint64_t theirs = journal_vehicle_of(kOtherCar);
    b.journals = true;
    put_journal(b, "{", theirs);
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_EQ(recovery_of(b).state, ECUIO_RECOVERY_UNREADABLE);
    ASSERT_NO_FATAL_FAILURE(identified(b, kThisCar));
    b.passes(8);
    EXPECT_EQ(std::string(recovery_of(b).words),
              kAnother + ecuio_operation::journal_car(theirs) +
                  "): this car's module isn't held");
    b.now += 10 * 1000000;
    b.passes(50);
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(ecuio_session_operation_cancel(b.s), ECUIO_OK);
    EXPECT_EQ(b.until_ended().end, ECUIO_OPERATION_END_CANCELED);
}

CASE_ROW(one_cars, the_vin_picks_its_own_of_two_cars_journals_to_report, b)
{
    reported_for_the_vin(b, kThisCar);
}

CASE_ROW(one_cars, the_vin_reports_a_no_car_journal_beside_another_cars, b)
{
    reported_for_the_vin(b, "");
}

CASE_ROW(one_cars, the_cars_own_journal_holds_it_with_the_vin_in, b)
{
    ASSERT_NO_FATAL_FAILURE(held_from_the_start(b, head_for(kThisCar)));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    b.now += 10 * 1000000;
    b.passes(50);
    EXPECT_TRUE(b.sent.empty());
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
}

CASE_ROW(one_cars, a_journal_of_no_named_car_holds_every_car, b)
{
    ASSERT_NO_FATAL_FAILURE(held_from_the_start(b, head_for("")));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
}

CASE_ROW(one_cars, an_older_havnes_unfinished_journal_holds_in_its_words, b)
{
    b.journals = true;
    std::ofstream(b.folder.str() + "/000007E8.havnejournal", std::ios::binary)
        << R"({"havne_journal": 1, "state": "writing"})";
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_NO_FATAL_FAILURE(identified(b, kThisCar));
    b.passes(8);
    constexpr const char* kWords =
        "the flash journal 000007E8.havnejournal is an older Havne's and "
        "names no car: recover the module with the Havne that wrote it";
    const ecuio_module_recovery_t r = recovery_of(b);
    EXPECT_EQ(r.state, ECUIO_RECOVERY_UNREADABLE);
    EXPECT_STREQ(r.words, kWords);
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
    EXPECT_EQ(recover(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(), kWords);
}

CASE_ROW(one_cars, an_older_havnes_journal_at_rest_refuses_the_next_flash, b)
{
    b.journals = true;
    std::ofstream(b.folder.str() + "/000007E8.havnejournal", std::ios::binary)
        << R"({"havne_journal": 1, "state": "done", "utc": 1795000000})";
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    EXPECT_EQ(recovery_of(b).state, ECUIO_RECOVERY_NONE);
    EXPECT_EQ(start(b), ECUIO_ERR_IN_USE);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the flash journal 000007E8.havnejournal is an older "
                 "Havne's and names no car: remove it, then copy the "
                 "module's memory again");
    EXPECT_EQ(recover(b), ECUIO_ERR_INVALID_ARGUMENT)
        << "nothing of it is recovered";
}

CASE_ROW(one_cars, the_next_session_on_the_same_car_recovers_the_flash, b)
{
    Bench next;
    same_folder(next, b);
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_NO_FATAL_FAILURE(identified(b, kThisCar));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ASSERT_EQ(ecuio_session_close(b.s), ECUIO_OK);
    ecuio_sim_flash_faults boot;
    boot.boot = true;
    arm(next, boot);
    ASSERT_NO_FATAL_FAILURE(next.start(flash_made()));
    EXPECT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_TRUE(next.sent.empty()) << "nothing is asked of a held module";
    ASSERT_NO_FATAL_FAILURE(identified(next, kThisCar));
    ASSERT_EQ(recover(next), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(next.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

TEST(SessionRecoveryTest, AJournalIsOneCarsAndKeepsItsLastFlash)
{
    CASE_ROWS_RUN(last_flash);
    CASE_ROWS_RUN(one_cars);
}
