#include "case_rows.h"
#include "session_flash_support.h"

#include "../core/src/operation_identity.h"
#include "../core/src/recovery_open.h"

#include <gtest/gtest.h>

#include <string>

namespace {

using namespace session_operation;
using namespace session_flash;

constexpr char kThis[] = "ZZZFAKE11M0000011";
constexpr char kOther[] = "ZZZFAKE11M0000012";

/* A flash that left the module part-written on a car, its session closed */
void left_part_written(Bench& first, const char* vin, const char* serial,
                       std::string* journal)
{
    first.car = vin;
    arm(first, silent());
    ASSERT_NO_FATAL_FAILURE(first.start(flash_made()));
    ASSERT_NO_FATAL_FAILURE(first.read_car(vin, serial));
    ASSERT_EQ(start(first), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(first.until_ended(20000).end,
              ECUIO_OPERATION_END_RECOVERY_NEEDED);
    ASSERT_EQ(ecuio_session_close(first.s), ECUIO_OK);
    *journal = journal_file(first);
}

/* The next session in that folder, its car read after the connect */
void connected(Bench& next, const std::string& journal, const char* vin,
               const char* serial)
{
    next.journals = true;
    next.car = vin;
    put_journal(next, journal);
    arm(next);
    ASSERT_NO_FATAL_FAILURE(next.start(flash_made()));
    ASSERT_NO_FATAL_FAILURE(next.read_car(vin, serial));
}

} // namespace

CASE_ROWS(journal_car, Bench);

CASE_ROW(journal_car, a_flash_is_refused_where_the_cars_vin_isnt_read, b)
{
    b.car = nullptr;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    EXPECT_EQ(start(b), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the car's VIN isn't read yet: a flash is kept against it, "
                 "so start the flash once the car's identification is in");
    EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
}

CASE_ROW(journal_car, the_journal_names_the_car_and_a_serial_the_module_gave, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_NO_FATAL_FAILURE(b.read_car(kThis, "00 00 12 34"));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    const std::string text = journal_file(b);
    EXPECT_NE(text.find("\"car\": {\"vin\": \"" + std::string(kThis) +
                        "\", \"serial\": \"00 00 12 34\"}"),
              std::string::npos)
        << text;
}

CASE_ROW(journal_car, an_all_zero_serial_is_no_serial, b)
{
    arm(b, silent());
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    ASSERT_NO_FATAL_FAILURE(
        b.read_car(kThis, "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00"));
    ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
    ASSERT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERY_NEEDED);
    const std::string text = journal_file(b);
    EXPECT_NE(text.find("\"car\": {\"vin\": \"" + std::string(kThis) + "\"}"),
              std::string::npos)
        << text;
}

CASE_ROW(journal_car, a_journal_of_another_car_holds_nothing_and_recovers_not,
         first)
{
    std::string journal;
    ASSERT_NO_FATAL_FAILURE(
        left_part_written(first, kOther, nullptr, &journal));
    Bench next;
    ASSERT_NO_FATAL_FAILURE(connected(next, journal, kThis, nullptr));
    EXPECT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NEEDED)
        << "held at the connect, the car not yet read";
    EXPECT_NE(next.s->part_written.load(), 0u);
    EXPECT_TRUE(ecuio_recovery_judge(next.s, 0));
    EXPECT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NONE);
    EXPECT_EQ(next.s->part_written.load(), 0u);
    EXPECT_FALSE(ecuio_recovery_judge(next.s, 0)) << "judged once";

    EXPECT_EQ(recover(next), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the unfinished flash in the folder was begun on another car "
                 "or module: recover it where it was begun");
    EXPECT_EQ(start(next), ECUIO_ERR_IN_USE)
        << "the file stays one a module: it isn't written over";
    EXPECT_EQ(journal_of(next), ecuio_operation::journal_found::unfinished);
}

CASE_ROW(journal_car, a_journal_of_this_car_keeps_the_hold_and_recovers, first)
{
    std::string journal;
    ASSERT_NO_FATAL_FAILURE(left_part_written(first, kThis, "SN-A", &journal));
    Bench next;
    ASSERT_NO_FATAL_FAILURE(connected(next, journal, kThis, "SN-A"));
    EXPECT_FALSE(ecuio_recovery_judge(next.s, 0));
    EXPECT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_NE(next.s->part_written.load(), 0u);
    next.node.s.flash.faults.silent = false;
    next.node.s.flash.dead = false;
    ASSERT_EQ(recover(next), ECUIO_OK) << ecuio_last_error_detail();
    EXPECT_EQ(next.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(journal_car, another_serial_on_the_same_car_is_another_module, first)
{
    std::string journal;
    ASSERT_NO_FATAL_FAILURE(left_part_written(first, kThis, "SN-A", &journal));
    Bench next;
    ASSERT_NO_FATAL_FAILURE(connected(next, journal, kThis, "SN-B"));
    EXPECT_TRUE(ecuio_recovery_judge(next.s, 0));
    EXPECT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NONE);
    EXPECT_EQ(next.s->part_written.load(), 0u);
}

CASE_ROW(journal_car, a_module_that_gives_no_serial_now_keeps_the_hold, first)
{
    std::string journal;
    ASSERT_NO_FATAL_FAILURE(left_part_written(first, kThis, "SN-A", &journal));
    Bench next;
    ASSERT_NO_FATAL_FAILURE(connected(next, journal, kThis, nullptr));
    EXPECT_FALSE(ecuio_recovery_judge(next.s, 0));
    EXPECT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NEEDED);
}

CASE_ROW(journal_car, a_recovery_waits_for_the_cars_identification, first)
{
    std::string journal;
    ASSERT_NO_FATAL_FAILURE(left_part_written(first, kThis, nullptr, &journal));
    Bench next;
    next.journals = true;
    next.car = nullptr;
    put_journal(next, journal);
    arm(next);
    ASSERT_NO_FATAL_FAILURE(next.start(flash_made()));
    EXPECT_FALSE(ecuio_recovery_judge(next.s, 0)) << "no VIN read: no verdict";
    EXPECT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(recover(next), ECUIO_ERR_NOT_IMPLEMENTED);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the car's identification isn't in yet, so the unfinished "
                 "flash can't be matched to this car: recover it once the "
                 "car's VIN is read");
}

TEST(SessionRecoveryTest, AJournalNamesItsCarAndAnotherCarsHoldsNothing)
{
    CASE_ROWS_RUN(journal_car);
}
