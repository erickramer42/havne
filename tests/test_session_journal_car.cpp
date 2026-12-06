#include "case_rows.h"
#include "session_flash_support.h"

#include "../core/src/operation_identity.h"
#include "../core/src/recovery_open.h"
#include "../core/src/security_store.h"

#include <gtest/gtest.h>

#include <mutex>
#include <string>

namespace {

using namespace session_operation;
using namespace session_flash;

constexpr char kThis[] = "ZZZFAKE11M0000011";
constexpr char kOther[] = "ZZZFAKE11M0000012";

/* A flash that left the module part-written on a car, its session closed */
void left_part_written(Bench& first, const char* vin, const char* serial,
                       std::string* journal,
                       const conversation_test::Made& m = flash_made())
{
    first.car = vin;
    arm(first, silent());
    ASSERT_NO_FATAL_FAILURE(first.start(m));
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

/* Module c's identification as the next session has it: its VIN
 * answered, or with none its VIN and serial still unasked, as a held
 * module's stay */
void identify(Bench& b, uint32_t c, const char* vin)
{
    const std::lock_guard<std::mutex> lock(b.s->support_mutex);
    ASSERT_GT(b.s->support_count, c);
    ecuio_channel_identity_t& id = b.s->identity[c];
    const uint32_t rx = id.rx_id;
    id = ecuio_channel_identity_t{};
    id.rx_id = rx;
    id.items = 2;
    const uint8_t outcome =
        vin != nullptr ? ECUIO_IDENTITY_ANSWERED : ECUIO_IDENTITY_UNASKED;
    id.list[0].request[0] = 0x09;
    id.list[0].request[1] = 0x02;
    id.list[0].length = 2;
    id.list[0].outcome = outcome;
    std::snprintf(id.list[0].text, sizeof id.list[0].text, "%s",
                  vin != nullptr ? vin : "");
    id.list[0].text_length = static_cast<uint8_t>(std::strlen(id.list[0].text));
    id.list[1].request[0] = 0x22;
    id.list[1].request[1] = 0xF1;
    id.list[1].request[2] = 0x8C;
    id.list[1].length = 3;
    id.list[1].outcome =
        vin != nullptr ? ECUIO_IDENTITY_REFUSED : ECUIO_IDENTITY_UNASKED;
}

/* The next session after a flash of this car left 7E8 part-written: the
 * held module asked nothing, the next module's VIN as given */
void held(Bench& first, Bench& next, const char* beside_vin,
          const char* store = nullptr)
{
    conversation_test::Made two = flash_made();
    two.ecus = R"([{"id": "pcm", "rx": "7E8"}, )"
               R"({"id": "m0", "rx": "608", "tx": "600"}])";
    first.beside.resize(1);
    std::string journal;
    ASSERT_NO_FATAL_FAILURE(
        left_part_written(first, kThis, "SN-A", &journal, two));
    next.journals = true;
    next.car = nullptr;
    put_journal(next, journal);
    arm(next);
    next.beside.resize(1);
    ASSERT_NO_FATAL_FAILURE(next.start(two, ECUIO_ENGINE_PDU_MAX, store));
    ASSERT_NO_FATAL_FAILURE(identify(next, 0, nullptr));
    ASSERT_NO_FATAL_FAILURE(identify(next, 1, beside_vin));
    ASSERT_NE(next.s->part_written.load() & 1u, 0u);
}

/* As held(), and the next module answers no VIN: none is left to come */
void held_alone(Bench& first, Bench& next, const char* store = nullptr)
{
    ASSERT_NO_FATAL_FAILURE(held(first, next, nullptr, store));
    const std::lock_guard<std::mutex> lock(next.s->support_mutex);
    next.s->identity[1].list[0].outcome = ECUIO_IDENTITY_REFUSED;
}

/* The recovery run to its end: what its start judged of the car (the
 * run's own hardware-id verdict apart) */
uint32_t car_checked(Bench& b)
{
    const ecuio_status_t st = recover(b);
    EXPECT_EQ(st, ECUIO_OK) << ecuio_last_error_detail();
    if (st != ECUIO_OK) {
        return ~0u;
    }
    const uint32_t checks =
        b.s->operation->src.checks & ECUIO_OPERATION_CHECK_IDENT_UNCHECKED;
    const ecuio_operation_state_t v = b.until_ended(20000);
    EXPECT_EQ(v.end, ECUIO_OPERATION_END_RECOVERED) << v.words;
    return checks;
}

} // namespace

CASE_ROWS(journal_car, Bench);

CASE_ROW(journal_car, a_flash_waits_for_the_cars_vin, b)
{
    b.car = nullptr;
    arm(b);
    ASSERT_NO_FATAL_FAILURE(b.start(flash_made()));
    EXPECT_EQ(start(b), ECUIO_ERR_TOO_SOON);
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

CASE_ROW(journal_car, a_recovery_waits_while_another_module_may_give_the_vin,
         first)
{
    Bench next;
    ASSERT_NO_FATAL_FAILURE(held(first, next, nullptr));
    EXPECT_FALSE(ecuio_recovery_judge(next.s, 0)) << "no VIN read: no verdict";
    EXPECT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(recover(next), ECUIO_ERR_TOO_SOON);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the car's identification isn't in yet, so the unfinished "
                 "flash can't be matched to this car: recover it once the "
                 "car's VIN is read");
}

CASE_ROW(journal_car, a_held_module_alone_recovers_unchecked_on_the_confirm,
         first)
{
    Bench next;
    const std::string store = next.folder.str() + "/security.json";
    ASSERT_NO_FATAL_FAILURE(held_alone(first, next, store.c_str()));
    EXPECT_FALSE(ecuio_recovery_judge(next.s, 0));
    EXPECT_EQ(start(next), ECUIO_ERR_IN_USE) << "a flash, not a recovery";
    EXPECT_EQ(car_checked(next), ECUIO_OPERATION_CHECK_IDENT_UNCHECKED);
    EXPECT_EQ(ecuio_bound_channel_of(next.s, 0)->vehicle,
              ecuio_security::store_vehicle_of("serial:SN-A"))
        << "the key the flash's unlock took, from its journal";
}

CASE_ROW(journal_car, a_copy_naming_a_vin_none_can_give_recovers_unchecked,
         first)
{
    Bench next;
    ASSERT_NO_FATAL_FAILURE(held_alone(first, next));
    const std::string copy =
        copy_of(next, Bytes(2 * kSector, 0x5A),
                [](ecuio_dump_file::record& r) { r.vin = kThis; });
    const CarLink car(next);
    ASSERT_EQ(restore(next, copy, nullptr, kFlags | ECUIO_OPERATION_RECOVER),
              ECUIO_OK)
        << ecuio_last_error_detail();
    EXPECT_NE(next.s->operation->src.checks &
                  ECUIO_OPERATION_CHECK_IDENT_UNCHECKED,
              0u);
    EXPECT_EQ(next.until_ended(20000).end, ECUIO_OPERATION_END_RECOVERED);
}

CASE_ROW(journal_car, another_modules_vin_checks_the_recovery, first)
{
    Bench next;
    ASSERT_NO_FATAL_FAILURE(held(first, next, kThis));
    EXPECT_FALSE(ecuio_recovery_judge(next.s, 0));
    EXPECT_EQ(recovery_of(next).state, ECUIO_RECOVERY_NEEDED);
    EXPECT_EQ(car_checked(next), 0u);
}

CASE_ROW(journal_car, another_modules_other_vin_refuses_the_recovery, first)
{
    Bench next;
    ASSERT_NO_FATAL_FAILURE(held(first, next, kOther));
    EXPECT_EQ(recover(next), ECUIO_ERR_INVALID_ARGUMENT);
    EXPECT_STREQ(ecuio_last_error_detail(),
                 "the unfinished flash in the folder was begun on another car "
                 "or module: recover it where it was begun");
}

TEST(SessionRecoveryTest, AJournalNamesItsCarAndAnotherCarsHoldsNothing)
{
    CASE_ROWS_RUN(journal_car);
}
