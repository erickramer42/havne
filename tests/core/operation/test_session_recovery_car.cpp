#include "../case_rows.h"
#include "session_flash_support.h"

#include "../../../core/src/operation/operation_journal.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <string>

namespace {
using namespace session_operation;
using namespace session_flash;

constexpr char kCarA[] = "ZZZFAKE11M0000001";
constexpr char kCarB[] = "ZZZFAKE11M0000002";
constexpr char kNothing[] =
    "the folder holds no unfinished flash of this module: there is nothing to "
    "recover";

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
    ecuio_operation::journal_record unnamed = record_after(silent(), f);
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
        b.node.s.flash.boot = false;
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        EXPECT_EQ(b.state().sectors, 2u)
            << "every sector, none taken as written";
        EXPECT_EQ(b.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED)
            << "a flash takes the unread VIN's journal as its recovery";
        EXPECT_EQ(journal_of(b), ecuio_operation::journal_found::none);
        EXPECT_EQ(journal_file(b, kCarA), "") << "no journal of its own";
    }
    Flash listed = f;
    listed.map.values = R"(["4841564E4553494D2D53572D30303032"])";
    ecuio_operation::journal_record other = unnamed;
    for (uint32_t k = 0; k < other.mark.ident_count; ++k) {
        ecuio_operation::journal_ident& d = other.mark.idents[k];
        if (d.did == 0xD221 && d.size > 0) {
            d.value[d.size - 1] = '2';
        }
    }
    for (const bool answers : {true, false}) {
        Bench b;
        ASSERT_NO_FATAL_FAILURE(
            reconnect(b, answers ? other : unnamed, 1, {}, answers ? listed : f));
        ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
        b.node.s.flash.boot = !answers;
        const CarLink car(b);
        const size_t before = b.sent.size();
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        const ecuio_operation_state_t v = b.until_ended(20000);
        EXPECT_EQ(v.end, ECUIO_OPERATION_END_IDENTITY_UNMATCHED)
            << "the module's own id binds the flash, not the journal's: "
            << v.words;
        EXPECT_NE(std::string(v.words).find(answers ? "is none the plan lists"
                                                    : "didn't answer"),
                  std::string::npos)
            << v.words;
        EXPECT_EQ(b.count(0x31, before), 0u) << "nothing erased";
    }
}

CASE_ROW(car_vin, a_flash_bound_by_the_modules_id_journals_that_id, no_fixture)
{
    const ecuio_operation::journal_record answered = record_after(silent());
    ecuio_operation::journal_record unlisted = answered;
    unlisted.mark.written = 1;
    unlisted.mark.erased = 2;
    const ecuio_operation::journal_ident* id = nullptr;
    for (uint32_t k = 0; k < answered.mark.ident_count; ++k) {
        if (answered.mark.idents[k].did == 0xD221) {
            id = &answered.mark.idents[k];
            unlisted.mark.idents[k].value[id->size - 1] = '2';
        }
    }
    ASSERT_NE(id, nullptr);
    Bench b;
    ASSERT_NO_FATAL_FAILURE(reconnect(b, unlisted, 1, silent()));
    ASSERT_NO_FATAL_FAILURE(identified(b, kCarA));
    b.node.s.flash.boot = false;
    {
        const CarLink car(b);
        ASSERT_EQ(start(b), ECUIO_OK) << ecuio_last_error_detail();
        ASSERT_EQ(b.until_ended(20000).end,
                  ECUIO_OPERATION_END_RECOVERY_NEEDED);
    }
    ecuio_operation::journal_record j;
    std::string why;
    ASSERT_EQ(ecuio_operation::journal_load(b.folder.str(), 0x7E8, &j, &why,
                                            ecuio_operation::journal_key("")),
              ecuio_operation::journal_found::unfinished)
        << why;
    ASSERT_EQ(j.mark.ident_count, 1u);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(j.mark.idents[0].value),
                          j.mark.idents[0].size),
              std::string(reinterpret_cast<const char*>(id->value), id->size))
        << "the id the module answered, not the journal's before it";
    b.node.s.flash.faults.silent = false;
    b.node.s.flash.dead = false;
    b.node.s.flash.boot = true;
    const CarLink car(b);
    ASSERT_EQ(recover(b), ECUIO_OK) << ecuio_last_error_detail();
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED)
        << "a silent bootloader's recovery matches by that journal: "
        << v.words;
}

TEST(SessionRecoveryTest, AJournalIsItsCarsOwn)
{
    CASE_ROWS_RUN(car_vin);
}
}
